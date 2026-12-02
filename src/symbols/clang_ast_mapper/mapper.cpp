#include "symbols/layout_extractor.hpp"
#include "core/json.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace sculpt::symbols {

namespace {

std::string trim(const std::string& s) {
    std::size_t a = 0;
    while (a < s.size() && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    std::size_t b = s.size();
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::string strip_record_prefix(std::string s) {
    s = trim(s);
    for (const char* pfx : {"struct ", "class ", "union "}) {
        const std::size_t len = std::char_traits<char>::length(pfx);
        if (s.rfind(pfx, 0) == 0) {
            return trim(s.substr(len));
        }
    }
    return s;
}

std::filesystem::path find_clang_cl() {
#ifdef _WIN32
    char buf[MAX_PATH]{};
    if (SearchPathA(nullptr, "clang-cl.exe", nullptr, MAX_PATH, buf, nullptr) > 0) {
        return buf;
    }
    if (const char* up = std::getenv("USERPROFILE")) {
        auto p = std::filesystem::path(up) / ".local" / "llvm" / "bin" / "clang-cl.exe";
        if (std::filesystem::exists(p)) return p;
    }
    if (std::filesystem::exists("C:/Program Files/LLVM/bin/clang-cl.exe")) {
        return "C:/Program Files/LLVM/bin/clang-cl.exe";
    }
    return "clang-cl.exe";
#else
    return "clang++";
#endif
}

#ifdef _WIN32
std::filesystem::path find_vsdevcmd() {
    const char* candidates[] = {
        "C:/Program Files/Microsoft Visual Studio/2026/BuildTools/Common7/Tools/VsDevCmd.bat",
        "C:/Program Files/Microsoft Visual Studio/2022/BuildTools/Common7/Tools/VsDevCmd.bat",
        "C:/Program Files/Microsoft Visual Studio/2022/Community/Common7/Tools/VsDevCmd.bat"
    };
    for (const char* c : candidates) {
        if (std::filesystem::exists(c)) return c;
    }
    return {};
}
#endif

std::filesystem::path find_compile_commands(const std::filesystem::path& dir_hint) {
    if (!dir_hint.empty()) {
        if (std::filesystem::is_regular_file(dir_hint)) return dir_hint;
        auto p = dir_hint / "compile_commands.json";
        if (std::filesystem::exists(p)) return p;
    }
    const char* defaults[] = {
        "build/windows-clang23-release/compile_commands.json",
        "build/windows-clang23-trace/compile_commands.json",
        "build/wsl-sw-sim/compile_commands.json",
        "compile_commands.json"
    };
    for (const char* d : defaults) {
        if (std::filesystem::exists(d)) return d;
    }
    return {};
}

std::vector<std::string> extract_flags_from_compile_commands(
    const std::filesystem::path& cc_path,
    const std::filesystem::path& source_path) {
    std::vector<std::string> flags;
    if (cc_path.empty() || !std::filesystem::exists(cc_path)) return flags;

    std::ifstream ifs(cc_path);
    std::ostringstream ss;
    ss << ifs.rdbuf();
    auto parsed = core::parse_json(ss.str());
    if (!parsed || !parsed->as_array()) return flags;

    std::error_code ec;
    const auto target_canon = std::filesystem::weakly_canonical(source_path, ec);
    const std::string target_fname = source_path.filename().string();

    for (const auto& entry : *parsed->as_array()) {
        const auto* obj = entry.as_object();
        if (!obj) continue;
        auto it_file = obj->find("file");
        auto it_cmd = obj->find("command");
        if (it_file == obj->end() || it_cmd == obj->end()) continue;
        const auto* fstr = it_file->second.as_string();
        const auto* cstr = it_cmd->second.as_string();
        if (!fstr || !cstr) continue;

        const std::filesystem::path ep(*fstr);
        if (std::filesystem::weakly_canonical(ep, ec) != target_canon &&
            ep.filename().string() != target_fname) {
            continue;
        }

        // Tokenize command preserving quotes, keep -I, /I, -D, /D, /EH*, -std:*, -clang:-std=*
        std::vector<std::string> toks;
        std::string cur;
        bool in_q = false;
        for (char ch : *cstr) {
            if (ch == '"') {
                in_q = !in_q;
            } else if (!in_q && std::isspace(static_cast<unsigned char>(ch))) {
                if (!cur.empty()) {
                    toks.push_back(std::move(cur));
                    cur.clear();
                }
            } else {
                cur.push_back(ch);
            }
        }
        if (!cur.empty()) toks.push_back(std::move(cur));

        for (std::size_t i = 0; i < toks.size(); ++i) {
            const auto& t = toks[i];
            if (t.rfind("-I", 0) == 0 || t.rfind("/I", 0) == 0 ||
                t.rfind("-D", 0) == 0 || t.rfind("/D", 0) == 0 ||
                t.rfind("/EH", 0) == 0 || t.rfind("-clang:-std=", 0) == 0 ||
                t.rfind("-std=", 0) == 0 || t.rfind("/std:", 0) == 0) {
                flags.push_back(t);
            }
        }
        break;
    }
    return flags;
}

std::size_t infer_field_size(const std::string& type_str,
                             const std::map<std::string, std::size_t>& struct_sizes) {
    const std::string clean = strip_record_prefix(type_str);
    // Array T[N]
    const auto lb = clean.rfind('[');
    const auto rb = clean.rfind(']');
    if (lb != std::string::npos && rb != std::string::npos && rb > lb + 1) {
        try {
            const std::size_t count = std::stoull(clean.substr(lb + 1, rb - lb - 1));
            const std::string elem = trim(clean.substr(0, lb));
            return count * infer_field_size(elem, struct_sizes);
        } catch (...) {}
    }

    if (auto it = struct_sizes.find(clean); it != struct_sizes.end()) {
        return it->second;
    }
    if (clean.find('*') != std::string::npos || clean.find('&') != std::string::npos) return 8;
    if (clean.find("unsigned long long") != std::string::npos ||
        clean.find("long long") != std::string::npos ||
        clean.find("uint64_t") != std::string::npos ||
        clean.find("int64_t") != std::string::npos ||
        clean.find("double") != std::string::npos ||
        clean.find("size_t") != std::string::npos) return 8;
    if (clean.find("unsigned short") != std::string::npos ||
        clean.find("short") != std::string::npos ||
        clean.find("uint16_t") != std::string::npos ||
        clean.find("int16_t") != std::string::npos) return 2;
    if (clean.find("unsigned char") != std::string::npos ||
        clean.find("signed char") != std::string::npos ||
        clean.find("char") != std::string::npos ||
        clean.find("bool") != std::string::npos ||
        clean.find("_Bool") != std::string::npos ||
        clean.find("uint8_t") != std::string::npos ||
        clean.find("int8_t") != std::string::npos) return 1;
    if (clean.find("unsigned int") != std::string::npos ||
        clean.find("int") != std::string::npos ||
        clean.find("float") != std::string::npos ||
        clean.find("uint32_t") != std::string::npos ||
        clean.find("int32_t") != std::string::npos) return 4;
    return 8;
}

std::map<std::string, std::uint32_t> scan_struct_lines(const std::filesystem::path& source_path) {
    std::map<std::string, std::uint32_t> lines;
    std::ifstream ifs(source_path);
    std::string line;
    std::uint32_t ln = 0;
    while (std::getline(ifs, line)) {
        ++ln;
        const std::string t = trim(line);
        for (const char* kw : {"struct ", "class ", "union "}) {
            const std::size_t kwlen = std::char_traits<char>::length(kw);
            if (t.rfind(kw, 0) == 0) {
                std::size_t pos = kwlen;
                while (pos < t.size() && std::isspace(static_cast<unsigned char>(t[pos]))) ++pos;
                std::size_t end = pos;
                while (end < t.size() && (std::isalnum(static_cast<unsigned char>(t[end])) || t[end] == '_')) ++end;
                if (end > pos) {
                    lines[t.substr(pos, end - pos)] = ln;
                }
            }
        }
    }
    return lines;
}

} // namespace

std::expected<std::vector<sculpt::memory::StructLayout>, SymbolError>
extract_layouts_from_source(const std::filesystem::path& source_path,
                            const std::filesystem::path& compile_commands_dir) {
    if (!std::filesystem::exists(source_path)) {
        return std::unexpected(SymbolError{1, "Cannot open source file: " + source_path.string()});
    }

    const auto clang = find_clang_cl();
    const auto cc_path = find_compile_commands(compile_commands_dir);
    auto flags = extract_flags_from_compile_commands(cc_path, source_path);

    std::ostringstream cmd;
#ifdef _WIN32
    const bool has_include_env = (std::getenv("INCLUDE") != nullptr && *std::getenv("INCLUDE") != '\0');
    const auto vsdev = find_vsdevcmd();
    cmd << "\"";
    if (!has_include_env && !vsdev.empty()) {
        cmd << "\"" << vsdev.string() << "\" -arch=amd64 -host_arch=amd64 >nul && ";
    }
    cmd << "\"" << clang.string() << "\" /nologo";
    if (flags.empty()) {
        cmd << " /EHsc -clang:-std=c++23 -Iinclude";
    } else {
        for (const auto& f : flags) {
            if (f.find(' ') != std::string::npos) {
                cmd << " \"" << f << "\"";
            } else {
                cmd << " " << f;
            }
        }
    }
    cmd << " -Xclang -fdump-record-layouts -fsyntax-only \"" << source_path.string() << "\" 2>&1\"";
    FILE* pipe = _popen(cmd.str().c_str(), "r");
#else
    cmd << "\"" << clang.string() << "\" -std=c++23 -Iinclude -Xclang -fdump-record-layouts -fsyntax-only \""
        << source_path.string() << "\" 2>&1";
    FILE* pipe = popen(cmd.str().c_str(), "r");
#endif
    if (!pipe) {
        return std::unexpected(SymbolError{1, "Failed to invoke clang for AST layout dump"});
    }

    std::vector<std::string> output_lines;
    char buf[4096];
    while (std::fgets(buf, sizeof(buf), pipe)) {
        std::string s(buf);
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
        output_lines.push_back(std::move(s));
    }
#ifdef _WIN32
    const int rc = _pclose(pipe);
#else
    const int rc = pclose(pipe);
#endif
    if (rc != 0) {
        std::ostringstream err;
        err << "clang AST layout dump failed (exit " << rc << ")";
        for (std::size_t i = 0; i < output_lines.size() && i < 10; ++i) {
            err << "\n  " << output_lines[i];
        }
        return std::unexpected(SymbolError{1, err.str()});
    }

    const auto src_lines = scan_struct_lines(source_path);
    std::vector<sculpt::memory::StructLayout> layouts;
    std::map<std::string, std::size_t> struct_sizes;

    struct RawField {
        std::string type;
        std::string name;
        std::size_t offset{0};
    };

    bool in_block = false;
    bool saw_header = false;
    sculpt::memory::StructLayout cur;
    std::vector<RawField> cur_fields;

    auto finish_block = [&]() {
        if (!in_block || !saw_header || cur.name.empty()) {
            in_block = false;
            saw_header = false;
            cur_fields.clear();
            return;
        }
        // Filter out STL / compiler / Windows SDK internals / lambdas / anonymous
        if (cur.name.rfind("std::", 0) == 0 ||
            cur.name.rfind("_", 0) == 0 ||
            cur.name.find("(lambda at ") != std::string::npos ||
            cur.name.find("(unnamed") != std::string::npos ||
            cur.name.find("(anonymous") != std::string::npos ||
            cur.name.rfind("sculpt::", 0) == 0) {
            in_block = false;
            saw_header = false;
            cur_fields.clear();
            return;
        }

        for (std::size_t i = 0; i < cur_fields.size(); ++i) {
            const std::size_t next_off = (i + 1 < cur_fields.size()) ? cur_fields[i + 1].offset : cur.size;
            std::size_t fsize = infer_field_size(cur_fields[i].type, struct_sizes);
            if (next_off > cur_fields[i].offset && fsize > next_off - cur_fields[i].offset) {
                fsize = next_off - cur_fields[i].offset;
            }
            if (fsize == 0 && next_off > cur_fields[i].offset) {
                fsize = next_off - cur_fields[i].offset;
            }
            sculpt::memory::FieldLayout fl;
            fl.name = cur_fields[i].name;
            fl.offset = cur_fields[i].offset;
            fl.size = fsize;
            cur.fields.push_back(std::move(fl));
        }

        if (auto it = src_lines.find(cur.name); it != src_lines.end()) {
            cur.line = it->second;
        }
        struct_sizes[cur.name] = cur.size;
        layouts.push_back(std::move(cur));
        in_block = false;
        saw_header = false;
        cur_fields.clear();
    };

    for (const auto& line : output_lines) {
        if (line.find("*** Dumping AST Record Layout") != std::string::npos) {
            finish_block();
            in_block = true;
            saw_header = false;
            cur = sculpt::memory::StructLayout{};
            cur.file = source_path.generic_string();
            cur_fields.clear();
            continue;
        }
        if (!in_block) continue;

        const auto bar = line.find('|');
        if (bar == std::string::npos) continue;
        const std::string lhs = trim(line.substr(0, bar));
        const std::string rhs = line.substr(bar + 1);

        // Check closing [sizeof=..., align=...]
        const auto sz_pos = rhs.find("[sizeof=");
        if (sz_pos != std::string::npos) {
            const auto al_pos = rhs.find("align=", sz_pos);
            try {
                cur.size = std::stoull(rhs.substr(sz_pos + 8));
                if (al_pos != std::string::npos) {
                    cur.align = std::stoull(rhs.substr(al_pos + 6));
                }
            } catch (...) {}
            finish_block();
            continue;
        }

        if (!saw_header) {
            std::string h = trim(rhs);
            // Remove trailing "(empty)"
            if (h.size() > 8 && h.rfind("(empty)") == h.size() - 7) {
                h = trim(h.substr(0, h.size() - 7));
            }
            if (h.rfind("union ", 0) == 0) {
                cur.has_union = true;
                cur.is_standard_layout = false;
            }
            cur.name = strip_record_prefix(h);
            if (cur.name.find('<') != std::string::npos) {
                cur.is_template = true;
            }
            saw_header = true;
            continue;
        }

        // Count leading spaces after '|'
        std::size_t spaces = 0;
        while (spaces < rhs.size() && rhs[spaces] == ' ') ++spaces;
        const std::string content = trim(rhs);
        if (content.empty()) continue;

        if (content.find("vftable pointer") != std::string::npos ||
            content.find("vtable pointer") != std::string::npos ||
            content.find("vbptr") != std::string::npos ||
            content.find("(vbase)") != std::string::npos) {
            cur.has_virtual = true;
            cur.is_standard_layout = false;
            continue;
        }

        // Top-level members of this record have exactly 3 spaces after '|' ("|   ")
        if (spaces != 3) continue;

        if (content.find("(base)") != std::string::npos) {
            // Base class: non-standard-layout if both base and derived have fields,
            // or record flag conservatively if needed.
            continue;
        }

        // Bitfield check: lhs contains ':' e.g. "0:0-3"
        if (lhs.find(':') != std::string::npos) {
            cur.has_bitfield = true;
            continue;
        }

        std::size_t offset = 0;
        try {
            offset = std::stoull(lhs);
        } catch (...) {
            continue;
        }

        if (content.rfind("union ", 0) == 0) {
            cur.has_union = true;
        }

        // Split content into "<type> <field_name>"
        const auto last_sp = content.rfind(' ');
        if (last_sp == std::string::npos) continue;
        std::string ftype = trim(content.substr(0, last_sp));
        std::string fname = trim(content.substr(last_sp + 1));
        if (fname.empty()) continue;

        cur_fields.push_back(RawField{std::move(ftype), std::move(fname), offset});
    }
    finish_block();

    return layouts;
}

} // namespace sculpt::symbols

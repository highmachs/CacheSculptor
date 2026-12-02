#include "symbols/layout_extractor.hpp"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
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

std::filesystem::path find_llvm_pdbutil() {
#ifdef _WIN32
    char buf[MAX_PATH]{};
    if (SearchPathA(nullptr, "llvm-pdbutil.exe", nullptr, MAX_PATH, buf, nullptr) > 0) {
        return buf;
    }
    if (const char* up = std::getenv("USERPROFILE")) {
        auto p = std::filesystem::path(up) / ".local" / "llvm" / "bin" / "llvm-pdbutil.exe";
        if (std::filesystem::exists(p)) return p;
    }
    if (std::filesystem::exists("C:/Program Files/LLVM/bin/llvm-pdbutil.exe")) {
        return "C:/Program Files/LLVM/bin/llvm-pdbutil.exe";
    }
    return "llvm-pdbutil.exe";
#else
    return "llvm-pdbutil";
#endif
}

struct PdbRecord {
    std::size_t size{0};
    std::map<std::string, std::size_t> field_offsets;
};

std::string extract_backtick(const std::string& s, std::size_t start = 0) {
    const auto a = s.find('`', start);
    if (a == std::string::npos) return {};
    const auto b = s.find('`', a + 1);
    if (b == std::string::npos) return {};
    return s.substr(a + 1, b - a - 1);
}

} // namespace

std::expected<void, SymbolError>
cross_check_pdb(const std::filesystem::path& pdb_path,
                const std::vector<sculpt::memory::StructLayout>& layouts) {
    if (!std::filesystem::exists(pdb_path)) {
        return std::unexpected(SymbolError{1, "PDB file not found: " + pdb_path.string()});
    }

    const auto tool = find_llvm_pdbutil();
    std::ostringstream cmd;
#ifdef _WIN32
    cmd << "\"\"" << tool.string() << "\" dump -types \"" << pdb_path.string() << "\" 2>&1\"";
    FILE* pipe = _popen(cmd.str().c_str(), "r");
#else
    cmd << "\"" << tool.string() << "\" dump -types \"" << pdb_path.string() << "\" 2>&1";
    FILE* pipe = popen(cmd.str().c_str(), "r");
#endif
    if (!pipe) {
        return std::unexpected(SymbolError{1, "Failed to invoke llvm-pdbutil"});
    }

    std::map<std::string, std::map<std::string, std::size_t>> field_lists;
    std::map<std::string, PdbRecord> pdb_records;

    std::string cur_id;
    bool in_fieldlist = false;
    bool in_record = false;
    std::string cur_rec_name;
    std::string cur_rec_fl;
    std::size_t cur_rec_size = 0;
    bool cur_rec_fwd = false;

    auto finish_record = [&]() {
        if (in_record && !cur_rec_fwd && !cur_rec_name.empty()) {
            PdbRecord rec;
            rec.size = cur_rec_size;
            if (auto it = field_lists.find(cur_rec_fl); it != field_lists.end()) {
                rec.field_offsets = it->second;
            }
            pdb_records[cur_rec_name] = std::move(rec);
        }
        in_record = false;
        in_fieldlist = false;
        cur_rec_name.clear();
        cur_rec_fl.clear();
        cur_rec_size = 0;
        cur_rec_fwd = false;
    };

    char buf[4096];
    while (std::fgets(buf, sizeof(buf), pipe)) {
        std::string line(buf);
        while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.pop_back();

        const auto bar = line.find('|');
        if (bar != std::string::npos) {
            finish_record();
            const std::string lhs = line.substr(0, bar);
            const std::string rhs = line.substr(bar + 1);
            // Parse hex type id like 0x1357
            const auto ox = lhs.find("0x");
            if (ox != std::string::npos) {
                std::size_t end = ox + 2;
                while (end < lhs.size() && std::isxdigit(static_cast<unsigned char>(lhs[end]))) ++end;
                cur_id = lhs.substr(ox, end - ox);
            } else {
                cur_id.clear();
            }

            if (rhs.find("LF_FIELDLIST") != std::string::npos) {
                in_fieldlist = true;
            } else if (rhs.find("LF_STRUCTURE") != std::string::npos ||
                       rhs.find("LF_CLASS") != std::string::npos) {
                in_record = true;
                cur_rec_name = extract_backtick(rhs);
            }
            continue;
        }

        if (in_fieldlist && !cur_id.empty()) {
            if (line.find("LF_MEMBER") != std::string::npos) {
                const auto name_pos = line.find("name = `");
                const auto off_pos = line.find("offset = ");
                if (name_pos != std::string::npos && off_pos != std::string::npos) {
                    const std::string fname = extract_backtick(line, name_pos);
                    try {
                        const std::size_t off = std::stoull(line.substr(off_pos + 9));
                        field_lists[cur_id][fname] = off;
                    } catch (...) {}
                }
            }
        } else if (in_record) {
            if (line.find("forward ref") != std::string::npos) {
                cur_rec_fwd = true;
            }
            if (const auto fl_pos = line.find("field list:"); fl_pos != std::string::npos) {
                const auto ox = line.find("0x", fl_pos);
                if (ox != std::string::npos) {
                    std::size_t end = ox + 2;
                    while (end < line.size() && std::isxdigit(static_cast<unsigned char>(line[end]))) ++end;
                    cur_rec_fl = line.substr(ox, end - ox);
                }
            }
            if (const auto sz_pos = line.find("sizeof "); sz_pos != std::string::npos) {
                try {
                    cur_rec_size = std::stoull(line.substr(sz_pos + 7));
                } catch (...) {}
            }
        }
    }
    finish_record();

#ifdef _WIN32
    const int rc = _pclose(pipe);
#else
    const int rc = pclose(pipe);
#endif
    if (rc != 0) {
        return std::unexpected(SymbolError{1, "llvm-pdbutil failed on " + pdb_path.string()});
    }

    for (const auto& s : layouts) {
        if (s.size == 0) {
            return std::unexpected(SymbolError{1, "Invalid zero-sized struct in layout: " + s.name});
        }
        auto it = pdb_records.find(s.name);
        if (it == pdb_records.end()) {
            // Check basic sanity even if struct wasn't emitted in this PDB
            for (const auto& f : s.fields) {
                if (f.offset + f.size > s.size) {
                    return std::unexpected(SymbolError{
                        1, "PDB cross-check failed: field " + s.name + "::" + f.name + " exceeds struct size"});
                }
            }
            continue;
        }

        const auto& rec = it->second;
        if (rec.size == 0) {
            continue;
        }
        if (rec.size != s.size) {
            return std::unexpected(SymbolError{
                1, "PDB cross-check mismatch on " + s.name + " sizeof: AST=" +
                       std::to_string(s.size) + " PDB=" + std::to_string(rec.size)});
        }
        for (const auto& f : s.fields) {
            if (f.offset + f.size > s.size) {
                return std::unexpected(SymbolError{
                    1, "PDB cross-check failed: field " + s.name + "::" + f.name + " exceeds struct size"});
            }
            auto fit = rec.field_offsets.find(f.name);
            if (fit != rec.field_offsets.end() && fit->second != f.offset) {
                return std::unexpected(SymbolError{
                    1, "PDB cross-check mismatch on " + s.name + "::" + f.name +
                           " offset: AST=" + std::to_string(f.offset) +
                           " PDB=" + std::to_string(fit->second)});
            }
        }
    }
    return {};
}

} // namespace sculpt::symbols

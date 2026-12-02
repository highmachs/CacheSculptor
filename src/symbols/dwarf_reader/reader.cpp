#include "symbols/layout_extractor.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <sstream>
#include <string>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace sculpt::symbols {

namespace {

std::filesystem::path find_llvm_dwarfdump() {
#ifdef _WIN32
    char buf[MAX_PATH]{};
    if (SearchPathA(nullptr, "llvm-dwarfdump.exe", nullptr, MAX_PATH, buf, nullptr) > 0) {
        return buf;
    }
    if (const char* up = std::getenv("USERPROFILE")) {
        auto p = std::filesystem::path(up) / ".local" / "llvm" / "bin" / "llvm-dwarfdump.exe";
        if (std::filesystem::exists(p)) return p;
    }
    if (std::filesystem::exists("C:/Program Files/LLVM/bin/llvm-dwarfdump.exe")) {
        return "C:/Program Files/LLVM/bin/llvm-dwarfdump.exe";
    }
    return "llvm-dwarfdump.exe";
#else
    return "llvm-dwarfdump";
#endif
}

struct DwarfRecord {
    std::size_t size{0};
    std::map<std::string, std::size_t> field_offsets;
};

std::string extract_quoted(const std::string& s) {
    const auto a = s.find('"');
    if (a == std::string::npos) return {};
    const auto b = s.find('"', a + 1);
    if (b == std::string::npos) return {};
    return s.substr(a + 1, b - a - 1);
}

std::size_t extract_paren_uint(const std::string& s) {
    const auto a = s.find('(');
    if (a == std::string::npos) return 0;
    const auto b = s.find(')', a + 1);
    if (b == std::string::npos) return 0;
    const std::string inner = s.substr(a + 1, b - a - 1);
    try {
        return std::stoull(inner, nullptr, 0);
    } catch (...) {
        return 0;
    }
}

} // namespace

std::expected<void, SymbolError>
cross_check_dwarf(const std::filesystem::path& binary_path,
                  const std::vector<sculpt::memory::StructLayout>& layouts) {
    if (!std::filesystem::exists(binary_path)) {
        return std::unexpected(SymbolError{1, "Binary for DWARF check not found: " + binary_path.string()});
    }

    const auto tool = find_llvm_dwarfdump();
    std::ostringstream cmd;
#ifdef _WIN32
    cmd << "\"\"" << tool.string() << "\" --debug-info \"" << binary_path.string() << "\" 2>&1\"";
    FILE* pipe = _popen(cmd.str().c_str(), "r");
#else
    cmd << "\"" << tool.string() << "\" --debug-info \"" << binary_path.string() << "\" 2>&1";
    FILE* pipe = popen(cmd.str().c_str(), "r");
#endif
    if (!pipe) {
        return std::unexpected(SymbolError{1, "Failed to invoke llvm-dwarfdump"});
    }

    std::map<std::string, DwarfRecord> dwarf_records;
    std::string cur_struct;
    DwarfRecord cur_rec;
    bool in_struct = false;
    bool in_member = false;
    std::string cur_member_name;
    std::size_t cur_member_off = 0;
    bool has_member_off = false;

    auto finish_member = [&]() {
        if (in_struct && in_member && !cur_member_name.empty() && has_member_off) {
            cur_rec.field_offsets[cur_member_name] = cur_member_off;
        }
        in_member = false;
        cur_member_name.clear();
        cur_member_off = 0;
        has_member_off = false;
    };

    auto finish_struct = [&]() {
        finish_member();
        if (in_struct && !cur_struct.empty() && cur_rec.size > 0) {
            dwarf_records[cur_struct] = std::move(cur_rec);
        }
        in_struct = false;
        cur_struct.clear();
        cur_rec = DwarfRecord{};
    };

    char buf[4096];
    while (std::fgets(buf, sizeof(buf), pipe)) {
        std::string line(buf);
        while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.pop_back();

        if (line.find("DW_TAG_structure_type") != std::string::npos ||
            line.find("DW_TAG_class_type") != std::string::npos) {
            finish_struct();
            in_struct = true;
            continue;
        }
        if (line.find("DW_TAG_member") != std::string::npos) {
            finish_member();
            in_member = true;
            continue;
        }
        if (line.find("DW_TAG_") != std::string::npos) {
            finish_member();
            if (line.find("NULL") != std::string::npos) {
                finish_struct();
            }
            continue;
        }

        if (in_member) {
            if (line.find("DW_AT_name") != std::string::npos) {
                cur_member_name = extract_quoted(line);
            } else if (line.find("DW_AT_data_member_location") != std::string::npos) {
                cur_member_off = extract_paren_uint(line);
                has_member_off = true;
            }
        } else if (in_struct) {
            if (line.find("DW_AT_name") != std::string::npos) {
                cur_struct = extract_quoted(line);
            } else if (line.find("DW_AT_byte_size") != std::string::npos) {
                cur_rec.size = extract_paren_uint(line);
            }
        }
    }
    finish_struct();

#ifdef _WIN32
    const int rc = _pclose(pipe);
#else
    const int rc = pclose(pipe);
#endif
    if (rc != 0) {
        return std::unexpected(SymbolError{1, "llvm-dwarfdump failed on " + binary_path.string()});
    }

    for (const auto& s : layouts) {
        if (s.size == 0) {
            return std::unexpected(SymbolError{1, "Invalid zero-sized struct in DWARF layout: " + s.name});
        }
        auto it = dwarf_records.find(s.name);
        if (it == dwarf_records.end()) {
            for (const auto& f : s.fields) {
                if (f.offset + f.size > s.size) {
                    return std::unexpected(SymbolError{
                        1, "DWARF cross-check failed: field " + s.name + "::" + f.name + " exceeds struct size"});
                }
            }
            continue;
        }
        const auto& rec = it->second;
        if (rec.size != s.size) {
            return std::unexpected(SymbolError{
                1, "DWARF cross-check mismatch on " + s.name + " sizeof: AST=" +
                       std::to_string(s.size) + " DWARF=" + std::to_string(rec.size)});
        }
        for (const auto& f : s.fields) {
            if (f.offset + f.size > s.size) {
                return std::unexpected(SymbolError{
                    1, "DWARF cross-check failed: field " + s.name + "::" + f.name + " exceeds struct size"});
            }
            auto fit = rec.field_offsets.find(f.name);
            if (fit != rec.field_offsets.end() && fit->second != f.offset) {
                return std::unexpected(SymbolError{
                    1, "DWARF cross-check mismatch on " + s.name + "::" + f.name +
                           " offset: AST=" + std::to_string(f.offset) +
                           " DWARF=" + std::to_string(fit->second)});
            }
        }
    }
    return {};
}

} // namespace sculpt::symbols

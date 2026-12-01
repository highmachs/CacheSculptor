#include "symbols/layout_extractor.hpp"

#include <fstream>
#include <regex>
#include <sstream>

namespace sculpt::symbols {

namespace {

std::size_t type_size_guess(const std::string& type_str) {
    if (type_str.find("uint64_t") != std::string::npos || type_str.find("int64_t") != std::string::npos ||
        type_str.find("double") != std::string::npos) return 8;
    if (type_str.find("uint32_t") != std::string::npos || type_str.find("int32_t") != std::string::npos ||
        type_str.find("float") != std::string::npos || type_str.find("int") != std::string::npos) return 4;
    if (type_str.find("uint16_t") != std::string::npos || type_str.find("int16_t") != std::string::npos) return 2;
    if (type_str.find("uint8_t") != std::string::npos || type_str.find("int8_t") != std::string::npos ||
        type_str.find("char") != std::string::npos || type_str.find("bool") != std::string::npos) return 1;
    return 8;
}

} // namespace

std::expected<std::vector<sculpt::memory::StructLayout>, SymbolError>
extract_layouts_from_source(const std::filesystem::path& source_path,
                            const std::filesystem::path& /*compile_commands_dir*/) {
    std::ifstream ifs(source_path);
    if (!ifs) {
        return std::unexpected(SymbolError{1, "Cannot open source file: " + source_path.string()});
    }

    std::vector<sculpt::memory::StructLayout> layouts;
    std::string line;
    std::uint32_t line_no = 0;
    bool in_struct = false;
    sculpt::memory::StructLayout current;
    std::size_t cur_offset = 0;
    std::size_t max_align = 1;

    std::regex struct_re(R"(^\s*struct\s+([A-Za-z_][A-Za-z0-9_]*)\s*\{?)");
    std::regex field_re(R"(^\s*(?:alignas\((\d+)\)\s+)?(?:volatile\s+)?([A-Za-z0-9_:<>]+)\s+([A-Za-z_][A-Za-z0-9_]*)\s*(?:\{[^}]*\})?\s*;)");

    while (std::getline(ifs, line)) {
        ++line_no;
        std::smatch m;
        if (!in_struct) {
            if (std::regex_search(line, m, struct_re)) {
                in_struct = true;
                current = sculpt::memory::StructLayout{};
                current.name = m[1].str();
                current.file = source_path.generic_string();
                current.line = line_no;
                cur_offset = 0;
                max_align = 1;
            }
        } else {
            if (line.find("};") != std::string::npos) {
                std::size_t rem = cur_offset % max_align;
                current.size = rem == 0 ? cur_offset : cur_offset + (max_align - rem);
                current.align = max_align;
                layouts.push_back(std::move(current));
                in_struct = false;
            } else if (std::regex_search(line, m, field_re)) {
                std::size_t explicit_align = m[1].matched ? std::stoull(m[1].str()) : 0;
                std::size_t fsize = type_size_guess(m[2].str());
                std::size_t falign = explicit_align > fsize ? explicit_align : fsize;
                if (falign > max_align) max_align = falign;
                std::size_t rem = cur_offset % falign;
                if (rem != 0) cur_offset += (falign - rem);

                sculpt::memory::FieldLayout fl;
                fl.name = m[3].str();
                fl.offset = cur_offset;
                fl.size = fsize;
                current.fields.push_back(std::move(fl));
                cur_offset += fsize;
            }
        }
    }
    return layouts;
}

} // namespace sculpt::symbols

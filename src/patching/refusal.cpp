#include "patching/patching.hpp"
#include "core/json.hpp"

#include <cctype>
#include <fstream>
#include <sstream>

namespace sculpt::patching {

RefusalResult check_refusal(
    const sculpt::memory::StructLayout& layout,
    const std::string& source_text) {
    if (layout.is_template) {
        return {true, "template_struct"};
    }
    if (!layout.is_standard_layout) {
        return {true, "non_standard_layout"};
    }
    if (layout.has_virtual) {
        return {true, "virtual_function_or_base"};
    }
    if (layout.has_union) {
        return {true, "union_member"};
    }
    if (layout.has_bitfield) {
        return {true, "bitfield_member"};
    }
    if (source_text.find("reinterpret_cast") != std::string::npos ||
        source_text.find("std::bit_cast") != std::string::npos) {
        return {true, "aliasing_cast"};
    }
    if (source_text.find("offsetof(") != std::string::npos ||
        source_text.find("static_assert(sizeof(") != std::string::npos ||
        source_text.find("#pragma pack") != std::string::npos) {
        return {true, "layout_assertion_or_packed"};
    }
    if (source_text.find("memcpy(") != std::string::npos ||
        source_text.find("std::memcpy(") != std::string::npos) {
        return {true, "raw_serialization"};
    }
    if (source_text.find("__declspec(dllexport)") != std::string::npos ||
        source_text.find("__attribute__((visibility") != std::string::npos) {
        return {true, "exported_abi_type"};
    }
    // Check for designated or non-empty positional aggregate initialization of this struct
    if (!layout.name.empty()) {
        std::size_t pos = 0;
        while ((pos = source_text.find(layout.name, pos)) != std::string::npos) {
            const std::size_t after = pos + layout.name.size();
            if (after < source_text.size()) {
                bool is_decl = (pos >= 7 && source_text.substr(pos - 7, 7) == "struct ") ||
                               (pos >= 6 && source_text.substr(pos - 6, 6) == "class ");
                if (!is_decl) {
                    std::size_t p = after;
                    while (p < source_text.size() && (source_text[p] == ' ' || source_text[p] == '\t')) ++p;
                    // Optional variable identifier (e.g., "Counters c{1, 2};")
                    if (p < source_text.size() && (std::isalpha(static_cast<unsigned char>(source_text[p])) || source_text[p] == '_')) {
                        while (p < source_text.size() && (std::isalnum(static_cast<unsigned char>(source_text[p])) || source_text[p] == '_')) ++p;
                        while (p < source_text.size() && (source_text[p] == ' ' || source_text[p] == '\t')) ++p;
                    }
                    if (p < source_text.size() && source_text[p] == '{') {
                        const std::size_t close = source_text.find('}', p + 1);
                        if (close != std::string::npos) {
                            const std::string inner = source_text.substr(p + 1, close - p - 1);
                            bool non_empty = false;
                            for (char ch : inner) {
                                if (ch != ' ' && ch != '\t' && ch != '\r' && ch != '\n') {
                                    non_empty = true;
                                    break;
                                }
                            }
                            if (non_empty) {
                                return {true, "aggregate_initialization"};
                            }
                        }
                    }
                }
            }
            pos = after;
        }
    }
    return {false, ""};
}

RefusalResult check_compile_commands_coverage(
    const std::filesystem::path& source_path,
    const std::filesystem::path& compile_commands_path) {
    if (compile_commands_path.empty() || !std::filesystem::exists(compile_commands_path)) {
        return {false, ""};
    }
    std::ifstream ifs(compile_commands_path);
    std::ostringstream ss;
    ss << ifs.rdbuf();
    auto parsed = core::parse_json(ss.str());
    if (!parsed || !parsed->as_array()) {
        return {false, ""};
    }
    std::error_code ec;
    const auto target_canon = std::filesystem::weakly_canonical(source_path, ec);
    const std::string target_fname = source_path.filename().string();
    for (const auto& entry : *parsed->as_array()) {
        const auto* obj = entry.as_object();
        if (!obj) continue;
        auto it = obj->find("file");
        if (it == obj->end() || !it->second.as_string()) continue;
        const std::filesystem::path ep(*it->second.as_string());
        if (std::filesystem::weakly_canonical(ep, ec) == target_canon ||
            ep.filename().string() == target_fname) {
            return {false, ""};
        }
    }
    return {true, "use_site_outside_compile_commands"};
}

} // namespace sculpt::patching

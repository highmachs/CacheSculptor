#include "patching/patching.hpp"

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

} // namespace sculpt::patching

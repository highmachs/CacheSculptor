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
    return {false, ""};
}

} // namespace sculpt::patching

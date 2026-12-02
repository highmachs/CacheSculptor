#pragma once

#include "analysis/analyzer.hpp"
#include "memory/layout_metadata.hpp"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <string>
#include <vector>

namespace sculpt::patching {

struct PatchOperation {
    std::string op; // "align_field", "split_hot_cold", "aos_to_soa"
    std::vector<std::string> fields;
    std::uint32_t alignment{0}; // 64 or 128 for align_field, 0 otherwise
};

struct PatchPlan {
    int schema_version{1};
    std::string target_struct;
    std::vector<std::uint32_t> evidence_ids;
    std::vector<PatchOperation> operations;
};

struct RefusalResult {
    bool refused{false};
    std::string reason;
};

RefusalResult check_refusal(
    const sculpt::memory::StructLayout& layout,
    const std::string& source_text);

RefusalResult check_compile_commands_coverage(
    const std::filesystem::path& source_path,
    const std::filesystem::path& compile_commands_path);

std::expected<PatchPlan, std::string> plan_from_finding(
    const sculpt::analysis::Finding& finding,
    std::uint32_t alignment = 64);

std::expected<std::string, std::string> rewrite_struct_source(
    const std::string& source_text,
    const PatchPlan& plan);

} // namespace sculpt::patching

#include "patching/patching.hpp"

namespace sculpt::patching {

std::expected<PatchPlan, std::string> plan_from_finding(
    const sculpt::analysis::Finding& finding,
    std::uint32_t alignment) {
    if (finding.action == "report_only" || finding.action == "refused") {
        return std::unexpected("Finding is not patchable: " + finding.action);
    }
    PatchPlan plan{};
    plan.schema_version = 1;
    plan.target_struct = finding.struct_name;
    plan.evidence_ids.push_back(finding.id);

    PatchOperation op{};
    for (const auto& f : finding.fields) {
        op.fields.push_back(f.name);
    }
    if (op.fields.empty()) {
        return std::unexpected("Finding has no fields to patch");
    }

    if (finding.kind == "false_sharing") {
        op.op = "align_field";
        op.alignment = (alignment == 128) ? 128 : 64;
    } else if (finding.kind == "hot_cold") {
        op.op = "split_hot_cold";
    } else if (finding.kind == "aos_soa") {
        op.op = "aos_to_soa";
    } else {
        return std::unexpected("Unsupported finding kind: " + finding.kind);
    }

    plan.operations.push_back(std::move(op));
    return plan;
}

} // namespace sculpt::patching

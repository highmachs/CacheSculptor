#pragma once

#include "core/sample_record.hpp"
#include "memory/layout_metadata.hpp"
#include "memory/object_registry.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace sculpt::analysis {

struct FieldStats {
    std::string name;
    std::size_t offset{0};
    std::size_t size{0};
    std::uint64_t reads{0};
    std::uint64_t writes{0};
    std::vector<std::uint32_t> threads;
};

struct Finding {
    std::uint32_t id{0};
    std::string kind; // "false_sharing", "true_sharing", "hot_cold", "aos_soa"
    std::string struct_name;
    std::string file;
    std::uint32_t line{0};
    std::size_t cache_line{0};
    std::vector<FieldStats> fields;
    std::uint64_t ownership_changes{0};
    double access_share{0.0};
    std::string action; // "patchable", "report_only", "refused"
    std::string refusal_reason;
};

std::vector<Finding> detect_false_and_true_sharing(
    const std::vector<sculpt::core::Sample>& samples,
    const sculpt::memory::ObjectRegistry& registry,
    const std::vector<sculpt::memory::StructLayout>& layouts);

std::vector<Finding> detect_hot_cold(
    const std::vector<sculpt::core::Sample>& samples,
    const sculpt::memory::ObjectRegistry& registry,
    const std::vector<sculpt::memory::StructLayout>& layouts);

std::vector<Finding> detect_aos_soa(
    const std::vector<sculpt::core::Sample>& samples,
    const sculpt::memory::ObjectRegistry& registry,
    const std::vector<sculpt::memory::StructLayout>& layouts,
    bool has_escaping_element_address = false);

std::vector<Finding> run_all_analyzers(
    const std::vector<sculpt::core::Sample>& samples,
    const sculpt::memory::ObjectRegistry& registry,
    const std::vector<sculpt::memory::StructLayout>& layouts,
    bool has_escaping_element_address = false);

} // namespace sculpt::analysis

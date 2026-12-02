#include "analysis/analyzer.hpp"

#include <algorithm>
#include <map>

namespace sculpt::analysis {

std::vector<Finding> detect_hot_cold(
    const std::vector<sculpt::core::Sample>& samples,
    const sculpt::memory::ObjectRegistry& registry,
    const std::vector<sculpt::memory::StructLayout>& layouts) {
    std::vector<Finding> findings;

    std::map<std::string, std::map<std::string, std::uint64_t>> field_counts;
    std::map<std::string, std::uint64_t> struct_totals;

    for (const auto& s : samples) {
        const auto inst = registry.lookup(s.data_address, s.timestamp_ns);
        if (!inst) continue;
        for (const auto& layout : layouts) {
            if (layout.name != inst->type_name) continue;
            const auto attr = registry.attribute(s.data_address, s.timestamp_ns, layout);
            if (!attr) continue;
            field_counts[layout.name][attr->field_name] += 1;
            struct_totals[layout.name] += 1;
            break;
        }
    }

    for (const auto& layout : layouts) {
        if (layout.size < 128) continue;
        const std::uint64_t total = struct_totals[layout.name];
        if (total == 0) continue;

        struct FCount {
            sculpt::memory::FieldLayout field;
            std::uint64_t count;
        };
        std::vector<FCount> sorted;
        for (const auto& fl : layout.fields) {
            sorted.push_back(FCount{fl, field_counts[layout.name][fl.name]});
        }
        std::ranges::sort(sorted, [](const FCount& a, const FCount& b) {
            return a.count > b.count;
        });

        std::uint64_t covered = 0;
        std::size_t hot_bytes = 0;
        std::vector<FieldStats> hot_fields;
        for (const auto& fc : sorted) {
            if (fc.count == 0) continue;
            covered += fc.count;
            hot_bytes += fc.field.size;
            FieldStats fs{};
            fs.name = fc.field.name;
            fs.offset = fc.field.offset;
            fs.size = fc.field.size;
            fs.reads = fc.count;
            hot_fields.push_back(std::move(fs));
            if (static_cast<double>(covered) / static_cast<double>(total) >= 0.90) {
                break;
            }
        }

        if (!hot_fields.empty() && hot_bytes <= 32 && hot_fields.size() < layout.fields.size()) {
            Finding f{};
            f.kind = "hot_cold";
            f.struct_name = layout.name;
            f.file = layout.file;
            f.line = layout.line;
            f.fields = std::move(hot_fields);
            f.access_share = static_cast<double>(covered) / static_cast<double>(total);
            f.action = "patchable";
            findings.push_back(std::move(f));
        }
    }

    return findings;
}

} // namespace sculpt::analysis

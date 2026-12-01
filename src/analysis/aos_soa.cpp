#include "analysis/analyzer.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <unordered_map>

namespace sculpt::analysis {

std::vector<Finding> detect_aos_soa(
    const std::vector<sculpt::core::Sample>& samples,
    const sculpt::memory::ObjectRegistry& registry,
    const std::vector<sculpt::memory::StructLayout>& layouts,
    bool has_escaping_element_address) {

    std::unordered_map<std::string, const sculpt::memory::StructLayout*> layout_map;
    for (const auto& l : layouts) {
        layout_map[l.name] = &l;
    }

    struct ObjectTouched {
        std::string type;
        std::size_t element_count{0};
        std::set<std::size_t> touched_offsets;
        std::map<std::size_t, std::pair<std::uint64_t, std::uint64_t>> field_rw;
        std::uint64_t total_accesses{0};
    };

    std::unordered_map<std::uint64_t, ObjectTouched> per_obj;

    for (const auto& s : samples) {
        if (s.event_kind != sculpt::core::EventKind::SW_LOAD &&
            s.event_kind != sculpt::core::EventKind::SW_STORE) {
            continue;
        }
        auto obj = registry.lookup(s.data_address, s.timestamp_ns);
        if (!obj) continue;

        auto it_l = layout_map.find(obj->type_name);
        if (it_l == layout_map.end() || it_l->second->size == 0) continue;
        const auto* layout = it_l->second;

        std::size_t elem_count = obj->size / layout->size;
        if (elem_count < 10'000) continue;

        auto& ot = per_obj[obj->alloc_id];
        ot.type = obj->type_name;
        ot.element_count = elem_count;
        ot.total_accesses++;

        std::size_t rel = static_cast<std::size_t>(s.data_address - obj->base) % layout->size;
        for (std::size_t b = 0; b < s.access_size && (rel + b) < layout->size; ++b) {
            ot.touched_offsets.insert(rel + b);
        }
        for (const auto& f : layout->fields) {
            if (rel >= f.offset && rel < f.offset + f.size) {
                auto& rw = ot.field_rw[f.offset];
                if (s.event_kind == sculpt::core::EventKind::SW_STORE) rw.second++;
                else rw.first++;
                break;
            }
        }
    }

    std::vector<Finding> out;
    for (const auto& [alloc_id, ot] : per_obj) {
        const auto* layout = layout_map[ot.type];
        double ratio = static_cast<double>(ot.touched_offsets.size()) / static_cast<double>(layout->size);
        if (ratio >= 0.35) continue;

        Finding f;
        f.kind = "aos_soa";
        f.struct_name = layout->name;
        f.file = layout->file;
        f.line = layout->line;
        f.cache_line = 0;
        f.ownership_changes = 0;
        f.access_share = 1.0 - ratio;
        if (has_escaping_element_address) {
            f.action = "refused";
            f.refusal_reason = "escaping_element_address";
        } else {
            f.action = "patchable";
        }
        for (const auto& lf : layout->fields) {
            FieldStats fs;
            fs.name = lf.name;
            fs.offset = lf.offset;
            fs.size = lf.size;
            auto it_rw = ot.field_rw.find(lf.offset);
            if (it_rw != ot.field_rw.end()) {
                fs.reads = it_rw->second.first;
                fs.writes = it_rw->second.second;
            }
            f.fields.push_back(std::move(fs));
        }
        out.push_back(std::move(f));
    }
    return out;
}

std::vector<Finding> run_all_analyzers(
    const std::vector<sculpt::core::Sample>& samples,
    const sculpt::memory::ObjectRegistry& registry,
    const std::vector<sculpt::memory::StructLayout>& layouts,
    bool has_escaping_element_address) {

    auto all = detect_false_and_true_sharing(samples, registry, layouts);
    auto hc = detect_hot_cold(samples, registry, layouts);
    auto aos = detect_aos_soa(samples, registry, layouts, has_escaping_element_address);
    all.insert(all.end(), std::make_move_iterator(hc.begin()), std::make_move_iterator(hc.end()));
    all.insert(all.end(), std::make_move_iterator(aos.begin()), std::make_move_iterator(aos.end()));

    std::sort(all.begin(), all.end(), [](const Finding& a, const Finding& b) {
        if (a.ownership_changes != b.ownership_changes) {
            return a.ownership_changes > b.ownership_changes;
        }
        return a.access_share > b.access_share;
    });

    for (std::size_t i = 0; i < all.size(); ++i) {
        all[i].id = static_cast<std::uint32_t>(i + 1);
    }
    return all;
}

} // namespace sculpt::analysis

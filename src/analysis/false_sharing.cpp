#include "analysis/analyzer.hpp"

#include <algorithm>
#include <map>
#include <set>

namespace sculpt::analysis {

namespace {

bool is_write(sculpt::core::EventKind k) noexcept {
    return k == sculpt::core::EventKind::SW_STORE ||
           k == sculpt::core::EventKind::SW_WRITE_WRITE_CONTENTION ||
           k == sculpt::core::EventKind::SW_READ_WRITE_CONTENTION;
}

const sculpt::memory::StructLayout* find_layout(
    const std::vector<sculpt::memory::StructLayout>& layouts,
    const std::string& name) {
    for (const auto& l : layouts) {
        if (l.name == name) return &l;
    }
    return nullptr;
}

} // namespace

std::vector<Finding> detect_false_and_true_sharing(
    const std::vector<sculpt::core::Sample>& samples,
    const sculpt::memory::ObjectRegistry& registry,
    const std::vector<sculpt::memory::StructLayout>& layouts) {
    std::vector<Finding> findings;

    struct LineState {
        std::uint64_t total_accesses{0};
        std::uint64_t ownership_changes{0};
        std::uint32_t last_writer_tid{0};
        bool has_writer{false};
        std::set<std::uint32_t> threads;
        std::map<std::string, FieldStats> field_stats;
        // Track per-byte thread access counts to check if any byte is genuinely shared across threads
        std::map<std::size_t, std::map<std::uint32_t, std::uint64_t>> byte_thread_counts;
    };

    // Key: (struct_name, cache_line)
    std::map<std::pair<std::string, std::size_t>, LineState> lines;
    std::map<std::string, std::uint64_t> struct_total_accesses;

    for (const auto& s : samples) {
        const auto inst = registry.lookup(s.data_address, s.timestamp_ns);
        if (!inst) continue;
        const auto* layout = find_layout(layouts, inst->type_name);
        if (!layout) continue;
        const auto attr = registry.attribute(s.data_address, s.timestamp_ns, *layout);
        if (!attr) continue;

        struct_total_accesses[layout->name] += 1;
        auto& ls = lines[{layout->name, attr->cache_line}];
        ls.total_accesses += 1;
        ls.threads.insert(s.tid);

        if (is_write(s.event_kind)) {
            if (ls.has_writer && ls.last_writer_tid != s.tid) {
                ls.ownership_changes += 1;
            }
            ls.last_writer_tid = s.tid;
            ls.has_writer = true;
        }

        auto& fs = ls.field_stats[attr->field_name];
        if (fs.name.empty()) {
            fs.name = attr->field_name;
            for (const auto& f : layout->fields) {
                if (f.name == attr->field_name) {
                    fs.offset = f.offset;
                    fs.size = f.size;
                    break;
                }
            }
        }
        if (is_write(s.event_kind)) {
            fs.writes += 1;
        } else {
            fs.reads += 1;
        }
        if (std::ranges::find(fs.threads, s.tid) == fs.threads.end()) {
            fs.threads.push_back(s.tid);
        }

        for (std::uint8_t b = 0; b < s.access_size; ++b) {
            const std::size_t line_byte = static_cast<std::size_t>((s.data_address + b) % 64);
            ls.byte_thread_counts[line_byte][s.tid] += 1;
        }
    }

    for (const auto& [key, ls] : lines) {
        const auto& [sname, line_idx] = key;
        const std::uint64_t total_obj = struct_total_accesses[sname];
        const double share = total_obj > 0 ? static_cast<double>(ls.total_accesses) / static_cast<double>(total_obj) : 0.0;

        if (ls.threads.size() < 2 || !ls.has_writer || ls.ownership_changes < 1000 || share < 0.05) {
            continue;
        }

        bool bytes_overlap = false;
        for (const auto& [off, tcounts] : ls.byte_thread_counts) {
            (void)off;
            std::size_t active_threads = 0;
            for (const auto& [tid, cnt] : tcounts) {
                (void)tid;
                if (cnt >= 10) {
                    ++active_threads;
                }
            }
            if (active_threads >= 2) {
                bytes_overlap = true;
                break;
            }
        }

        const auto* layout = find_layout(layouts, sname);
        Finding f{};
        f.kind = bytes_overlap ? "true_sharing" : "false_sharing";
        f.struct_name = sname;
        if (layout) {
            f.file = layout->file;
            f.line = layout->line;
        }
        f.cache_line = line_idx;
        f.ownership_changes = ls.ownership_changes;
        f.access_share = share;
        f.action = bytes_overlap ? "report_only" : "patchable";
        for (const auto& [fn, fst] : ls.field_stats) {
            (void)fn;
            f.fields.push_back(fst);
        }
        findings.push_back(std::move(f));
    }

    return findings;
}

} // namespace sculpt::analysis

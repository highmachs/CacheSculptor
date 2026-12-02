#include "core/json.hpp"
#include "core/sample_record.hpp"
#include "core/sha256.hpp"
#include "core/topology.hpp"
#include "profiler/backend.hpp"
#include "validation/patch_validator.hpp"
#include "validation/stats.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace sculpt::cli {

namespace {

std::uint64_t measure_sw_contention(const std::filesystem::path& trace_exe, const std::string& cpus_csv) {
    if (trace_exe.empty() || !std::filesystem::exists(trace_exe)) return 0;
    auto sw = profiler::select_backend("sw");
    if (!sw) return 0;

    const auto tmp_dir = std::filesystem::temp_directory_path() /
        ("sculpt_cont_" + trace_exe.stem().string());
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);

    std::vector<std::string> args = {"--warmup", "1000", "--ops", "20000"};
    if (!cpus_csv.empty()) {
        args.push_back("--cpus");
        args.push_back(cpus_csv);
    }
    auto res = (*sw)->collect(profiler::CollectRequest{trace_exe, args, tmp_dir});
    if (!res) {
        std::filesystem::remove_all(tmp_dir, ec);
        return 0;
    }

    std::uint64_t ownership_changes = 0;
    const auto samples_path = tmp_dir / "samples.bin";
    std::ifstream sf(samples_path, std::ios::binary);
    core::FileHeader hdr{};
    if (sf.read(reinterpret_cast<char*>(&hdr), sizeof(hdr)) && hdr.record_count > 0) {
        std::vector<core::Sample> samples(hdr.record_count);
        sf.read(reinterpret_cast<char*>(samples.data()),
                static_cast<std::streamsize>(hdr.record_count * sizeof(core::Sample)));
        std::map<std::uint64_t, std::pair<bool, std::uint32_t>> line_writer;
        for (const auto& s : samples) {
            if (s.event_kind != core::EventKind::SW_STORE &&
                s.event_kind != core::EventKind::SW_WRITE_WRITE_CONTENTION &&
                s.event_kind != core::EventKind::SW_READ_WRITE_CONTENTION) {
                continue;
            }
            const std::uint64_t line = s.data_address / 64;
            auto& lw = line_writer[line];
            if (lw.first && lw.second != s.tid) {
                ++ownership_changes;
            }
            lw.first = true;
            lw.second = s.tid;
        }
    }
    std::filesystem::remove_all(tmp_dir, ec);
    return ownership_changes;
}

std::filesystem::path find_trace_counterpart(const std::filesystem::path& exe) {
    const auto fname = exe.filename();
#ifdef _WIN32
    auto p = std::filesystem::path("build/windows-clang23-trace") / fname;
#else
    auto p = std::filesystem::path("build/wsl-sw-sim") / fname;
#endif
    if (std::filesystem::exists(p)) return p;
    return {};
}

} // namespace

int cmd_compare(const std::vector<std::string>& args) {
    std::filesystem::path baseline;
    std::filesystem::path candidate;
    std::filesystem::path trace_baseline;
    std::filesystem::path trace_candidate;
    std::filesystem::path out_file = "evidence.json";
    std::uint32_t pairs = 30;
    std::uint64_t seed = 20261201;
    std::uint64_t warmup = 100'000;
    std::uint64_t ops = 1'000'000;
    std::uint32_t pause_ms = 5'000;
    bool is_false_sharing = false;

    for (std::size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--baseline" && i + 1 < args.size()) {
            baseline = args[++i];
        } else if (args[i] == "--candidate" && i + 1 < args.size()) {
            candidate = args[++i];
        } else if (args[i] == "--trace-baseline" && i + 1 < args.size()) {
            trace_baseline = args[++i];
        } else if (args[i] == "--trace-candidate" && i + 1 < args.size()) {
            trace_candidate = args[++i];
        } else if (args[i] == "--pairs" && i + 1 < args.size()) {
            pairs = static_cast<std::uint32_t>(std::strtoul(args[++i].c_str(), nullptr, 10));
        } else if (args[i] == "--seed" && i + 1 < args.size()) {
            seed = std::strtoull(args[++i].c_str(), nullptr, 10);
        } else if (args[i] == "--warmup" && i + 1 < args.size()) {
            warmup = std::strtoull(args[++i].c_str(), nullptr, 10);
        } else if (args[i] == "--ops" && i + 1 < args.size()) {
            ops = std::strtoull(args[++i].c_str(), nullptr, 10);
        } else if (args[i] == "--pause-ms" && i + 1 < args.size()) {
            pause_ms = static_cast<std::uint32_t>(std::strtoul(args[++i].c_str(), nullptr, 10));
        } else if (args[i] == "--out" && i + 1 < args.size()) {
            out_file = args[++i];
        } else if (args[i] == "--false-sharing") {
            is_false_sharing = true;
        } else {
            std::fprintf(stderr, "Unknown argument for compare: %s\n", args[i].c_str());
            return 4;
        }
    }

    if (baseline.empty() || candidate.empty()) {
        std::fprintf(stderr, "compare requires --baseline <exe> --candidate <exe>\n");
        return 4;
    }

    std::string power_reason;
    if (!validation::check_ac_power_and_performance_mode(power_reason)) {
        std::fprintf(stderr, "Invalid run: %s\n", power_reason.c_str());
        return 4;
    }

    std::string p_cpus;
    if (const auto topo = core::detect_topology()) {
        std::vector<std::pair<std::uint16_t, std::uint8_t>> seen_cores;
        for (const auto& c : topo->cpus) {
            if (c.core_class == core::CoreClass::PCore) {
                const std::pair<std::uint16_t, std::uint8_t> key{c.group, c.core_index};
                bool already = false;
                for (const auto& sc : seen_cores) {
                    if (sc == key) { already = true; break; }
                }
                if (!already) {
                    seen_cores.push_back(key);
                    if (!p_cpus.empty()) p_cpus += ",";
                    p_cpus += std::to_string(c.cpu_id);
                }
            }
        }
    }
    if (p_cpus.empty()) p_cpus = "0,2";

    // 1. Automatic 10-pair A/A gate inside Windows Job Object sandbox
    auto aa = validation::run_paired_benchmark(baseline, baseline, 10, seed, p_cpus, pause_ms, warmup, ops);
    if (!aa) {
        std::fprintf(stderr, "A/A gate error: %s\n", aa.error().message.c_str());
        return 4;
    }
    if (aa->any_migrated) {
        std::fprintf(stderr, "Invalid A/A run: thread migration detected\n");
        return 4;
    }
    if (!validation::check_aa_gate(aa->p99_ratio)) {
        std::fprintf(stderr, "A/A gate failed: p99 ratio=%.4f [%.4f, %.4f]\n",
                     aa->p99_ratio.estimate, aa->p99_ratio.lower, aa->p99_ratio.upper);
        return 4;
    }

    // 2. Paired A/B benchmark inside sandbox
    auto ab = validation::run_paired_benchmark(baseline, candidate, pairs, seed, p_cpus, pause_ms, warmup, ops);
    if (!ab) {
        std::fprintf(stderr, "A/B run failed: %s\n", ab.error().message.c_str());
        return 4;
    }
    if (ab->any_migrated) {
        std::fprintf(stderr, "Invalid run: thread migration detected\n");
        return 4;
    }
    if (!ab->equivalence_ok) {
        std::fprintf(stderr, "Equivalence failure: digest mismatch\n");
        return 1;
    }

    // 3. Real sw_cache_sim contention measurement if trace binaries are available
    if (trace_baseline.empty()) trace_baseline = find_trace_counterpart(baseline);
    if (trace_candidate.empty()) trace_candidate = find_trace_counterpart(candidate);
    validation::RatioInterval r_cont{1.0, 1.0, 1.0};
    if (!trace_baseline.empty() && !trace_candidate.empty()) {
        const auto base_cont = measure_sw_contention(trace_baseline, p_cpus);
        const auto cand_cont = measure_sw_contention(trace_candidate, p_cpus);
        if (base_cont > 0) {
            const double ratio = static_cast<double>(cand_cont) / static_cast<double>(base_cont);
            r_cont = validation::RatioInterval{ratio, ratio, ratio};
        }
    }

    bool accepted = validation::check_accept_gate(ab->p99_ratio, ab->throughput_ratio, r_cont, is_false_sharing);
    std::string reason = accepted ? "passed" : "p99_bound";
    if (!accepted && ab->throughput_ratio.lower < 0.98) {
        reason = "throughput_bound";
    } else if (!accepted && is_false_sharing && r_cont.upper > 0.70) {
        reason = "contention_bound";
    }

    // 4. Confirmation run on winning candidate (fresh seed)
    if (accepted) {
        auto conf = validation::run_paired_benchmark(baseline, candidate, pairs, seed + 1, p_cpus, pause_ms, warmup, ops);
        if (!conf || conf->any_migrated || !conf->equivalence_ok ||
            !validation::check_accept_gate(conf->p99_ratio, conf->throughput_ratio, r_cont, is_false_sharing)) {
            accepted = false;
            reason = "confirmation";
        }
    }

    core::JsonArray pair_arr;
    for (const auto& pm : ab->pairs) {
        pair_arr.emplace_back(core::JsonObject{
            {"order", pm.order},
            {"baseline", core::JsonObject{{"p99_ns", pm.baseline_p99_ns}, {"ops_per_s", pm.baseline_ops_per_s}, {"digest", pm.baseline_digest}}},
            {"candidate", core::JsonObject{{"p99_ns", pm.candidate_p99_ns}, {"ops_per_s", pm.candidate_ops_per_s}, {"digest", pm.candidate_digest}}}
        });
    }

    core::JsonObject ev;
    ev["schema_version"] = 1;
    ev["decision"] = accepted ? "accepted" : "rejected";
    ev["reason"] = reason;
    ev["baseline_sha256"] = core::sha256_file(baseline).value_or("");
    ev["candidate_sha256"] = core::sha256_file(candidate).value_or("");
    ev["seed"] = static_cast<std::int64_t>(seed);
    ev["pairs"] = std::move(pair_arr);
    ev["ratios"] = core::JsonObject{
        {"p99", core::JsonArray{ab->p99_ratio.estimate, ab->p99_ratio.lower, ab->p99_ratio.upper}},
        {"throughput", core::JsonArray{ab->throughput_ratio.estimate, ab->throughput_ratio.lower, ab->throughput_ratio.upper}},
        {"contention", core::JsonArray{r_cont.estimate, r_cont.lower, r_cont.upper}}
    };

    if (!out_file.parent_path().empty()) {
        std::filesystem::create_directories(out_file.parent_path());
    }
    std::ofstream out(out_file, std::ios::trunc);
    out << core::dump_json(core::JsonValue(std::move(ev)), 2) << "\n";
    return accepted ? 0 : 1;
}

} // namespace sculpt::cli

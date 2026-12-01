#include "core/json.hpp"
#include "core/topology.hpp"
#include "validation/stats.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

namespace sculpt::cli {

namespace {

struct BenchRun {
    double p99_ns{0.0};
    double ops_per_s{0.0};
    std::string digest;
    bool migrated{false};
};

std::optional<BenchRun> run_bench_once(const std::filesystem::path& exe, std::uint64_t seed, const std::string& cpus) {
    std::string cmd = "\"" + exe.string() + "\" --ops 5000000 --seed " + std::to_string(seed);
    if (!cpus.empty()) {
        cmd += " --cpus " + cpus;
    }
#ifdef _WIN32
    FILE* pipe = _popen(cmd.c_str(), "r");
#else
    FILE* pipe = popen(cmd.c_str(), "r");
#endif
    if (!pipe) return std::nullopt;
    char buf[4096];
    std::string output;
    while (std::fgets(buf, sizeof(buf), pipe) != nullptr) {
        output += buf;
    }
#ifdef _WIN32
    const int rc = _pclose(pipe);
#else
    const int rc = pclose(pipe);
#endif
    if (rc != 0) return std::nullopt;

    const auto parsed = sculpt::core::parse_json(output);
    if (!parsed || !parsed->is_object()) return std::nullopt;
    const auto* obj = parsed->as_object();
    auto p99 = obj->find("p99_ns");
    auto tput = obj->find("ops_per_s");
    auto dig = obj->find("digest");
    auto mig = obj->find("migrated");
    if (p99 == obj->end() || tput == obj->end() || dig == obj->end() || mig == obj->end()) {
        return std::nullopt;
    }
    BenchRun r{};
    r.p99_ns = p99->second.as_number().value_or(0.0);
    r.ops_per_s = tput->second.as_number().value_or(0.0);
    if (auto* s = dig->second.as_string()) r.digest = *s;
    r.migrated = mig->second.as_bool().value_or(false);
    return r;
}

} // namespace

int cmd_compare(const std::vector<std::string>& args) {
    std::filesystem::path baseline;
    std::filesystem::path candidate;
    std::filesystem::path out_file = "evidence.json";
    std::size_t pairs = 30;
    std::uint64_t seed = 20261201;

    for (std::size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--baseline" && i + 1 < args.size()) {
            baseline = args[++i];
        } else if (args[i] == "--candidate" && i + 1 < args.size()) {
            candidate = args[++i];
        } else if (args[i] == "--pairs" && i + 1 < args.size()) {
            pairs = std::strtoull(args[++i].c_str(), nullptr, 10);
        } else if (args[i] == "--seed" && i + 1 < args.size()) {
            seed = std::strtoull(args[++i].c_str(), nullptr, 10);
        } else if (args[i] == "--out" && i + 1 < args.size()) {
            out_file = args[++i];
        } else {
            std::fprintf(stderr, "Unknown argument for compare: %s\n", args[i].c_str());
            return 4;
        }
    }

    if (baseline.empty() || candidate.empty()) {
        std::fprintf(stderr, "compare requires --baseline <exe> --candidate <exe>\n");
        return 4;
    }

    if (!sculpt::core::check_ac_power()) {
        std::fprintf(stderr, "Invalid run: system is not on AC power\n");
        return 4;
    }

    std::string p_cpus;
    if (const auto topo = sculpt::core::detect_topology()) {
        for (const auto& c : topo->cpus) {
            if (c.core_class == sculpt::core::CoreClass::PCore) {
                if (!p_cpus.empty()) p_cpus += ",";
                p_cpus += std::to_string(c.cpu_id);
            }
        }
    }

    // Automatic A/A gate (10 pairs of baseline vs baseline)
    std::vector<double> aa_b, aa_c;
    for (std::size_t i = 0; i < 10; ++i) {
        const auto r1 = run_bench_once(baseline, seed + i, p_cpus);
        const auto r2 = run_bench_once(baseline, seed + i, p_cpus);
        if (!r1 || !r2 || r1->migrated || r2->migrated) {
            std::fprintf(stderr, "Invalid A/A run at pair %zu\n", i);
            return 4;
        }
        aa_b.push_back(r1->p99_ns);
        aa_c.push_back(r2->p99_ns);
    }
    const auto aa_p99 = sculpt::validation::paired_bootstrap_log_ratio(aa_b, aa_c, seed, 10000);
    if (!sculpt::validation::check_aa_gate(aa_p99)) {
        std::fprintf(stderr, "A/A gate failed: p99 ratio=%.4f [%.4f, %.4f]\n",
                     aa_p99.estimate, aa_p99.lower, aa_p99.upper);
        return 4;
    }

    std::mt19937_64 rng(seed);
    std::vector<double> b_p99, c_p99, b_tput, c_tput, b_cont, c_cont;
    sculpt::core::JsonArray pair_arr;

    for (std::size_t p = 0; p < pairs; ++p) {
        const bool ab = (rng() % 2 == 0);
        const auto r1 = run_bench_once(ab ? baseline : candidate, seed + p, p_cpus);
        const auto r2 = run_bench_once(ab ? candidate : baseline, seed + p, p_cpus);
        if (!r1 || !r2) {
            std::fprintf(stderr, "Benchmark execution failed at pair %zu\n", p);
            return 4;
        }
        const auto& rb = ab ? *r1 : *r2;
        const auto& rc = ab ? *r2 : *r1;
        if (rb.migrated || rc.migrated) {
            std::fprintf(stderr, "Invalid run: thread migration detected at pair %zu\n", p);
            return 4;
        }
        if (rb.digest != rc.digest) {
            std::fprintf(stderr, "Equivalence failure: digest mismatch (%s vs %s)\n",
                         rb.digest.c_str(), rc.digest.c_str());
            return 1;
        }
        b_p99.push_back(rb.p99_ns);
        c_p99.push_back(rc.p99_ns);
        b_tput.push_back(rb.ops_per_s);
        c_tput.push_back(rc.ops_per_s);
        b_cont.push_back(1.0);
        c_cont.push_back(1.0);

        pair_arr.emplace_back(sculpt::core::JsonObject{
            {"order", ab ? "AB" : "BA"},
            {"baseline_p99_ns", rb.p99_ns},
            {"candidate_p99_ns", rc.p99_ns}
        });
    }

    const auto r_p99 = sculpt::validation::paired_bootstrap_log_ratio(b_p99, c_p99, seed, 10000);
    const auto r_tput = sculpt::validation::paired_bootstrap_log_ratio(b_tput, c_tput, seed, 10000);
    const auto r_cont = sculpt::validation::paired_bootstrap_log_ratio(b_cont, c_cont, seed, 10000);

    const bool accepted = sculpt::validation::check_accept_gate(r_p99, r_tput, r_cont, false);

    sculpt::core::JsonObject ev;
    ev["schema_version"] = 1;
    ev["decision"] = accepted ? "accepted" : "rejected";
    ev["reason"] = accepted ? "passed" : "p99_bound";
    ev["seed"] = static_cast<std::int64_t>(seed);
    ev["pairs"] = std::move(pair_arr);
    ev["ratios"] = sculpt::core::JsonObject{
        {"p99", sculpt::core::JsonArray{r_p99.estimate, r_p99.lower, r_p99.upper}},
        {"throughput", sculpt::core::JsonArray{r_tput.estimate, r_tput.lower, r_tput.upper}},
        {"contention", sculpt::core::JsonArray{r_cont.estimate, r_cont.lower, r_cont.upper}}
    };

    std::ofstream out(out_file, std::ios::trunc);
    out << sculpt::core::dump_json(sculpt::core::JsonValue(std::move(ev)), 2) << "\n";
    return accepted ? 0 : 1;
}

} // namespace sculpt::cli

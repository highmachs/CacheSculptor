#include "core/json.hpp"
#include "validation/patch_validator.hpp"

#include <chrono>
#include <random>
#include <thread>

namespace sculpt::validation {

std::expected<BenchmarkSuiteResult, ValidationError> run_paired_benchmark(
    const std::filesystem::path& baseline_exe,
    const std::filesystem::path& candidate_exe,
    std::uint32_t pairs,
    std::uint64_t seed,
    const std::string& cpus_csv,
    std::uint32_t pause_ms,
    std::uint64_t warmup,
    std::uint64_t ops) {

    std::string power_reason;
    if (!check_ac_power_and_performance_mode(power_reason)) {
        return std::unexpected(ValidationError{4, "Power check failed: " + power_reason});
    }

    std::mt19937_64 rng(seed);
    std::uniform_int_distribution<int> coin(0, 1);

    BenchmarkSuiteResult suite;
    std::vector<double> base_p99;
    std::vector<double> cand_p99;
    std::vector<double> base_tput;
    std::vector<double> cand_tput;

    for (std::uint32_t i = 0; i < pairs; ++i) {
        const bool ab = (coin(rng) == 0);
        const std::vector<std::string> args = {
            "--warmup", std::to_string(warmup),
            "--ops", std::to_string(ops),
            "--seed", std::to_string(seed + i),
            "--cpus", cpus_csv
        };

        auto run_one = [&](const std::filesystem::path& exe)
            -> std::expected<sculpt::core::JsonValue, ValidationError> {
            auto res = run_in_sandbox(exe, args, 60'000);
            if (!res) return std::unexpected(res.error());
            if (res->exit_code != 0) {
                return std::unexpected(ValidationError{res->exit_code, "Benchmark exited non-zero"});
            }
            auto parsed = sculpt::core::parse_json(res->stdout_text);
            if (!parsed) {
                return std::unexpected(ValidationError{4, "Invalid benchmark JSON: " + parsed.error()});
            }
            return *parsed;
        };

        auto first = run_one(ab ? baseline_exe : candidate_exe);
        if (!first) return std::unexpected(first.error());
        auto second = run_one(ab ? candidate_exe : baseline_exe);
        if (!second) return std::unexpected(second.error());

        const auto& b_json = ab ? *first : *second;
        const auto& c_json = ab ? *second : *first;

        PairRunMetrics pm;
        pm.order = ab ? "AB" : "BA";
        pm.baseline_p99_ns = b_json.at("p99_ns").as_double();
        pm.candidate_p99_ns = c_json.at("p99_ns").as_double();
        pm.baseline_ops_per_s = b_json.at("ops_per_s").as_double();
        pm.candidate_ops_per_s = c_json.at("ops_per_s").as_double();
        pm.baseline_digest = b_json.at("digest").as_string();
        pm.candidate_digest = c_json.at("digest").as_string();
        pm.migrated = b_json.at("migrated").as_bool() || c_json.at("migrated").as_bool();

        if (pm.baseline_digest != pm.candidate_digest) suite.equivalence_ok = false;
        if (pm.migrated) suite.any_migrated = true;

        base_p99.push_back(pm.baseline_p99_ns);
        cand_p99.push_back(pm.candidate_p99_ns);
        base_tput.push_back(pm.baseline_ops_per_s);
        cand_tput.push_back(pm.candidate_ops_per_s);
        suite.pairs.push_back(std::move(pm));

        if (pause_ms > 0 && i + 1 < pairs) {
            std::this_thread::sleep_for(std::chrono::milliseconds(pause_ms));
        }
    }

    suite.p99_ratio = paired_bootstrap_log_ratios(base_p99, cand_p99, 10'000, seed);
    suite.throughput_ratio = paired_bootstrap_log_ratios(base_tput, cand_tput, 10'000, seed);
    return suite;
}

} // namespace sculpt::validation

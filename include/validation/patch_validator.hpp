#pragma once

#include "validation/stats.hpp"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <string>
#include <vector>

namespace sculpt::validation {

struct ValidationError {
    int exit_code{1};
    std::string message;
};

struct SandboxResult {
    int exit_code{0};
    std::string stdout_text;
    bool timed_out{false};
};

class WorktreeManager {
public:
    explicit WorktreeManager(std::filesystem::path repo_root);

    std::expected<std::filesystem::path, ValidationError> prepare_slot(std::uint32_t slot_id);
    void cleanup_slot(std::uint32_t slot_id);
    std::expected<void, ValidationError> apply_patch_checked(
        const std::filesystem::path& slot_dir,
        const std::filesystem::path& patch_file,
        const std::vector<std::string>& allowed_files);

private:
    std::filesystem::path repo_root_;
};

std::expected<SandboxResult, ValidationError> run_in_sandbox(
    const std::filesystem::path& executable,
    const std::vector<std::string>& args,
    std::uint32_t timeout_ms = 60'000);

bool check_ac_power_and_performance_mode(std::string& reason);

struct PairRunMetrics {
    std::string order; // "AB" or "BA"
    double baseline_p99_ns{0.0};
    double candidate_p99_ns{0.0};
    double baseline_ops_per_s{0.0};
    double candidate_ops_per_s{0.0};
    std::string baseline_digest;
    std::string candidate_digest;
    bool migrated{false};
};

struct BenchmarkSuiteResult {
    std::vector<PairRunMetrics> pairs;
    BootstrapResult p99_ratio;
    BootstrapResult throughput_ratio;
    bool equivalence_ok{true};
    bool any_migrated{false};
};

std::expected<BenchmarkSuiteResult, ValidationError> run_paired_benchmark(
    const std::filesystem::path& baseline_exe,
    const std::filesystem::path& candidate_exe,
    std::uint32_t pairs,
    std::uint64_t seed,
    const std::string& cpus_csv,
    std::uint32_t pause_ms = 5'000,
    std::uint64_t warmup = 100'000,
    std::uint64_t ops = 1'000'000);

} // namespace sculpt::validation

#include "validation/stats.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <random>

namespace sculpt::validation {

RatioInterval paired_bootstrap_log_ratio(
    const std::vector<double>& baseline,
    const std::vector<double>& candidate,
    std::uint64_t seed,
    std::size_t resamples) {
    if (baseline.empty() || baseline.size() != candidate.size()) {
        return {1.0, 1.0, 1.0};
    }
    const std::size_t n = baseline.size();
    std::vector<double> log_ratios(n);
    for (std::size_t i = 0; i < n; ++i) {
        const double b = std::max(baseline[i], 1e-12);
        const double c = std::max(candidate[i], 1e-12);
        log_ratios[i] = std::log(c / b);
    }

    const double mean_lr = std::accumulate(log_ratios.begin(), log_ratios.end(), 0.0) / static_cast<double>(n);
    const double point_est = std::exp(mean_lr);

    std::mt19937_64 rng(seed);
    std::uniform_int_distribution<std::size_t> dist(0, n - 1);
    std::vector<double> boot_means(resamples);

    for (std::size_t r = 0; r < resamples; ++r) {
        double sum = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            sum += log_ratios[dist(rng)];
        }
        boot_means[r] = std::exp(sum / static_cast<double>(n));
    }
    std::ranges::sort(boot_means);

    const std::size_t lo_idx = static_cast<std::size_t>(0.025 * static_cast<double>(resamples));
    const std::size_t hi_idx = std::min(resamples - 1, static_cast<std::size_t>(0.975 * static_cast<double>(resamples)));
    return {point_est, boot_means[lo_idx], boot_means[hi_idx]};
}

bool check_aa_gate(const RatioInterval& p99_ratio) noexcept {
    return p99_ratio.estimate >= 0.97 &&
           p99_ratio.estimate <= 1.03 &&
           p99_ratio.lower <= 1.0 &&
           p99_ratio.upper >= 1.0;
}

bool check_accept_gate(
    const RatioInterval& p99_ratio,
    const RatioInterval& throughput_ratio,
    const RatioInterval& contention_ratio,
    bool is_false_sharing) noexcept {
    if (p99_ratio.upper > 0.90) return false;
    if (throughput_ratio.lower < 0.98) return false;
    if (is_false_sharing && contention_ratio.upper > 0.70) return false;
    return true;
}

} // namespace sculpt::validation

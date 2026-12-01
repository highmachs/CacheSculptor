#pragma once

#include <cstdint>
#include <vector>

namespace sculpt::validation {

struct RatioInterval {
    double estimate{1.0};
    double lower{1.0};
    double upper{1.0};
};
using BootstrapResult = RatioInterval;

RatioInterval paired_bootstrap_log_ratio(
    const std::vector<double>& baseline,
    const std::vector<double>& candidate,
    std::uint64_t seed = 20261201,
    std::size_t resamples = 10000);

bool check_aa_gate(const RatioInterval& p99_ratio) noexcept;

bool check_accept_gate(
    const RatioInterval& p99_ratio,
    const RatioInterval& throughput_ratio,
    const RatioInterval& contention_ratio,
    bool is_false_sharing) noexcept;

} // namespace sculpt::validation

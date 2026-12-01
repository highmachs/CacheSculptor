#include "validation/stats.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#define TEST_CHECK(cond)                                                     \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::fprintf(stderr, "CHECK FAILED: %s (%s:%d)\n", #cond,        \
                         __FILE__, __LINE__);                                \
            std::abort();                                                    \
        }                                                                    \
    } while (0)

int main() {
    using namespace sculpt::validation;

    // 1. A/A gate on identical / noisy 1.0x data
    std::vector<double> aa_base(30, 100.0);
    std::vector<double> aa_cand(30, 100.0);
    for (std::size_t i = 0; i < 30; ++i) {
        aa_cand[i] = (i % 2 == 0) ? 101.0 : 99.0;
    }
    const auto aa_ratio = paired_bootstrap_log_ratio(aa_base, aa_cand, 20261201, 10000);
    TEST_CHECK(check_aa_gate(aa_ratio));

    // 2. Known 0.5x p99 speedup, 1.05x throughput, 0.2x contention
    std::vector<double> b_p99(30, 200.0);
    std::vector<double> c_p99(30, 100.0);
    std::vector<double> b_tput(30, 1'000'000.0);
    std::vector<double> c_tput(30, 1'050'000.0);
    std::vector<double> b_cont(30, 10'000.0);
    std::vector<double> c_cont(30, 2'000.0);

    const auto r_p99 = paired_bootstrap_log_ratio(b_p99, c_p99);
    const auto r_tput = paired_bootstrap_log_ratio(b_tput, c_tput);
    const auto r_cont = paired_bootstrap_log_ratio(b_cont, c_cont);

    TEST_CHECK(std::abs(r_p99.estimate - 0.5) < 1e-6);
    TEST_CHECK(check_accept_gate(r_p99, r_tput, r_cont, true));

    std::printf("v3_stats_test PASSED\n");
    return 0;
}

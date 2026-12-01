#include "validation/stats.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <vector>

#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::cerr << "CHECK failed: " << #cond << " at line " << __LINE__ << "\n"; \
            std::exit(1);                                                              \
        }                                                                              \
    } while (false)

namespace {

void test_bootstrap_recovers_known_effect() {
    std::vector<double> baseline(30, 100.0);
    std::vector<double> candidate(30, 50.0);
    auto res = sculpt::validation::paired_bootstrap_log_ratio(baseline, candidate, 20261201ULL, 1000);
    CHECK(std::abs(res.estimate - 0.5) < 1e-6);
    CHECK(res.upper <= 0.51);
}

void test_aa_gate() {
    sculpt::validation::RatioInterval good{1.005, 0.98, 1.02};
    CHECK(sculpt::validation::check_aa_gate(good));

    sculpt::validation::RatioInterval bad{0.92, 0.90, 0.95};
    CHECK(!sculpt::validation::check_aa_gate(bad));
}

void test_accept_gate() {
    sculpt::validation::RatioInterval p99{0.75, 0.70, 0.80};
    sculpt::validation::RatioInterval tput{1.20, 1.10, 1.30};
    sculpt::validation::RatioInterval cont{0.20, 0.15, 0.25};
    CHECK(sculpt::validation::check_accept_gate(p99, tput, cont, true));

    sculpt::validation::RatioInterval bad_cont{0.20, 0.15, 0.85};
    CHECK(!sculpt::validation::check_accept_gate(p99, tput, bad_cont, true));
}

} // namespace

int main() {
    test_bootstrap_recovers_known_effect();
    test_aa_gate();
    test_accept_gate();
    std::cout << "All V3 validation & statistics tests passed.\n";
    return 0;
}

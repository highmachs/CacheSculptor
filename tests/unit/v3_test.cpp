#include "validation/patch_validator.hpp"
#include "validation/stats.hpp"

#include <cassert>
#include <cmath>
#include <iostream>
#include <vector>

namespace {

void test_bootstrap_recovers_known_effect() {
    std::vector<double> baseline(30, 100.0);
    std::vector<double> candidate(30, 50.0);
    auto res = sculpt::validation::paired_bootstrap_log_ratios(baseline, candidate, 1000, 20261201ULL);
    assert(std::abs(res.estimate - 0.5) < 1e-6);
    assert(res.ci_high <= 0.51);
}

void test_aa_gate() {
    sculpt::validation::BootstrapResult good{1.005, 0.98, 1.02};
    assert(sculpt::validation::aa_gate_passes(good));

    sculpt::validation::BootstrapResult bad{0.92, 0.90, 0.95};
    assert(!sculpt::validation::aa_gate_passes(bad));
}

void test_accept_gate() {
    sculpt::validation::BootstrapResult p99{0.75, 0.70, 0.80};
    sculpt::validation::BootstrapResult tput{1.20, 1.10, 1.30};
    sculpt::validation::BootstrapResult cont{0.20, 0.15, 0.25};
    assert(sculpt::validation::accept_gate_passes(p99, tput, cont, true));

    sculpt::validation::BootstrapResult bad_cont{0.20, 0.15, 0.85};
    assert(!sculpt::validation::accept_gate_passes(p99, tput, bad_cont, true));
}

} // namespace

int main() {
    test_bootstrap_recovers_known_effect();
    test_aa_gate();
    test_accept_gate();
    std::cout << "All V3 validation & statistics tests passed.\n";
    return 0;
}

#include "analysis/analyzer.hpp"
#include "memory/object_registry.hpp"

#include <cstdio>
#include <cstdlib>

#define TEST_CHECK(cond)                                                     \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::fprintf(stderr, "CHECK FAILED: %s (%s:%d)\n", #cond,        \
                         __FILE__, __LINE__);                                \
            std::abort();                                                    \
        }                                                                    \
    } while (0)

int main() {
    using namespace sculpt::memory;
    using namespace sculpt::analysis;
    using namespace sculpt::core;

    StructLayout counters{
        "Counters", 16, 8, "fixtures/false_sharing/adjacent.cpp", 7,
        {
            FieldLayout{"bid_updates", 0, 8},
            FieldLayout{"ask_updates", 8, 8}
        }
    };

    // 1. Address reuse test
    ObjectRegistry reg;
    reg.add_instance(ObjectInstance{1, "Counters", 0x1000, 16, 100, 200});
    reg.add_instance(ObjectInstance{2, "Counters", 0x1000, 16, 300, std::nullopt});

    const auto a1 = reg.attribute(0x1008, 150, counters);
    TEST_CHECK(a1.has_value());
    TEST_CHECK(a1->alloc_id == 1);
    TEST_CHECK(a1->field_name == "ask_updates");

    const auto a2 = reg.attribute(0x1000, 350, counters);
    TEST_CHECK(a2.has_value());
    TEST_CHECK(a2->alloc_id == 2);
    TEST_CHECK(a2->field_name == "bid_updates");

    TEST_CHECK(!reg.attribute(0x1000, 250, counters).has_value());

    // 2. False sharing detection test (2 threads, non-overlapping bytes, >= 1000 ownership changes)
    std::vector<Sample> samples;
    for (int i = 0; i < 1200; ++i) {
        Sample s1{};
        s1.data_address = 0x1000; // bid_updates
        s1.timestamp_ns = 310 + static_cast<std::uint64_t>(i * 2);
        s1.tid = 1;
        s1.access_size = 8;
        s1.event_kind = EventKind::SW_STORE;
        samples.push_back(s1);

        Sample s2{};
        s2.data_address = 0x1008; // ask_updates
        s2.timestamp_ns = 311 + static_cast<std::uint64_t>(i * 2);
        s2.tid = 2;
        s2.access_size = 8;
        s2.event_kind = EventKind::SW_STORE;
        samples.push_back(s2);
    }

    const auto findings = run_all_analyzers(samples, reg, {counters});
    TEST_CHECK(findings.size() == 1);
    TEST_CHECK(findings[0].kind == "false_sharing");
    TEST_CHECK(findings[0].action == "patchable");
    TEST_CHECK(findings[0].ownership_changes >= 1000);

    std::printf("attribution_test PASSED\n");
    return 0;
}

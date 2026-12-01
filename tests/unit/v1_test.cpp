#include "analysis/analyzer.hpp"
#include "analysis/chrome_trace.hpp"
#include "memory/object_registry.hpp"
#include "memory/spsc_ring.hpp"
#include "symbols/layout_extractor.hpp"

#include <cassert>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>
#include <vector>

namespace {

void test_object_registry_address_reuse() {
    sculpt::memory::ObjectRegistry reg;
    reg.add_instance({1, "StructA", 0x1000, 64, 100, 200});
    reg.add_instance({2, "StructB", 0x1000, 64, 300, std::nullopt});

    auto r1 = reg.lookup(0x1010, 150);
    assert(r1.has_value() && r1->alloc_id == 1 && r1->type_name == "StructA");

    auto r_dead = reg.lookup(0x1010, 250);
    assert(!r_dead.has_value());

    auto r2 = reg.lookup(0x1010, 350);
    assert(r2.has_value() && r2->alloc_id == 2 && r2->type_name == "StructB");
}

void test_false_sharing_and_true_sharing() {
    sculpt::memory::ObjectRegistry reg;
    reg.add_instance({1, "Counters", 0x2000, 16, 10, std::nullopt});

    sculpt::memory::StructLayout layout;
    layout.name = "Counters";
    layout.file = "fixtures/false_sharing/adjacent.cpp";
    layout.line = 10;
    layout.size = 16;
    layout.align = 8;
    layout.fields = {{"bid", 0, 8}, {"ask", 8, 8}};

    std::vector<sculpt::core::Sample> samples;
    for (int i = 0; i < 1200; ++i) {
        sculpt::core::Sample s1{};
        s1.data_address = 0x2000;
        s1.timestamp_ns = static_cast<std::uint64_t>(20 + i * 2);
        s1.tid = 1;
        s1.access_size = 8;
        s1.event_kind = sculpt::core::EventKind::SW_STORE;
        samples.push_back(s1);

        sculpt::core::Sample s2{};
        s2.data_address = 0x2008;
        s2.timestamp_ns = static_cast<std::uint64_t>(21 + i * 2);
        s2.tid = 2;
        s2.access_size = 8;
        s2.event_kind = sculpt::core::EventKind::SW_STORE;
        samples.push_back(s2);
    }

    auto findings = sculpt::analysis::detect_false_and_true_sharing(samples, reg, {layout});
    assert(!findings.empty());
    assert(findings[0].kind == "false_sharing");
    assert(findings[0].action == "patchable");
    assert(findings[0].ownership_changes >= 1000);
}

void test_aos_soa_detection_and_refusal() {
    sculpt::memory::ObjectRegistry reg;
    reg.add_instance({1, "Particle", 0x4000, 64 * 10000, 10, std::nullopt});

    sculpt::memory::StructLayout layout;
    layout.name = "Particle";
    layout.file = "fixtures/aos_soa/bench.cpp";
    layout.line = 5;
    layout.size = 64;
    layout.align = 8;
    layout.fields = {{"x", 0, 8}, {"y", 8, 8}, {"pad", 16, 48}};

    std::vector<sculpt::core::Sample> samples;
    for (int i = 0; i < 100; ++i) {
        sculpt::core::Sample s{};
        s.data_address = 0x4000 + static_cast<std::uint64_t>(i * 64);
        s.timestamp_ns = static_cast<std::uint64_t>(20 + i);
        s.tid = 1;
        s.access_size = 8;
        s.event_kind = sculpt::core::EventKind::SW_LOAD;
        samples.push_back(s);
    }

    auto ok = sculpt::analysis::detect_aos_soa(samples, reg, {layout}, false);
    assert(ok.size() == 1 && ok[0].kind == "aos_soa" && ok[0].action == "patchable");

    auto refused = sculpt::analysis::detect_aos_soa(samples, reg, {layout}, true);
    assert(refused.size() == 1 && refused[0].action == "refused");
}

void test_spsc_ring_and_chrome_trace() {
    sculpt::memory::SpscRingBuffer<int, 1024> ring;
    std::uint64_t sum = 0;
    std::thread prod([&] {
        for (int i = 1; i <= 500; ++i) {
            while (!ring.try_push(i)) {}
        }
    });
    std::thread cons([&] {
        int count = 0;
        while (count < 500) {
            if (auto v = ring.try_pop()) {
                sum += static_cast<std::uint64_t>(*v);
                ++count;
            }
        }
    });
    prod.join();
    cons.join();
    assert(sum == 500ULL * 501ULL / 2ULL);

    sculpt::core::Sample s{};
    s.data_address = 0x1000;
    s.timestamp_ns = 123456;
    s.pid = 1;
    s.tid = 2;
    s.access_size = 8;
    s.event_kind = sculpt::core::EventKind::SW_STORE;
    auto tmp = std::filesystem::temp_directory_path() / "sculpt_chrome_trace_test.json";
    auto exp = sculpt::analysis::export_chrome_trace({s}, tmp);
    assert(exp.has_value());
    std::ifstream ifs(tmp);
    std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    ifs.close();
    assert(content.find("\"traceEvents\"") != std::string::npos);
    assert(content.find("SW_STORE") != std::string::npos);
    std::error_code ec;
    std::filesystem::remove(tmp, ec);
}

} // namespace

int main() {
    test_object_registry_address_reuse();
    test_false_sharing_and_true_sharing();
    test_aos_soa_detection_and_refusal();
    test_spsc_ring_and_chrome_trace();
    std::cout << "All V1 attribution & analysis tests passed.\n";
    return 0;
}

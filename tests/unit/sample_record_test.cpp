#include "core/clock.hpp"
#include "core/json.hpp"
#include "core/sample_record.hpp"
#include "core/topology.hpp"

#include <cstdio>
#include <cstdlib>
#include <thread>

#define TEST_CHECK(cond)                                                     \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::fprintf(stderr, "CHECK FAILED: %s (%s:%d)\n", #cond,        \
                         __FILE__, __LINE__);                                \
            std::abort();                                                    \
        }                                                                    \
    } while (0)

int main() {
    using namespace sculpt::core;

    // 1. Sample & FileHeader layout
    static_assert(sizeof(Sample) == 64);
    static_assert(sizeof(FileHeader) == 64);
    const auto hdr = make_file_header(10, 0, clock_frequency_hz());
    TEST_CHECK(hdr.version == 1);
    TEST_CHECK(hdr.record_size == 64);
    TEST_CHECK(hdr.record_count == 10);
    TEST_CHECK(hdr.dropped_count == 0);

    // 2. Clock ordering
    const auto t1 = now_ns();
    std::this_thread::yield();
    const auto t2 = now_ns();
    TEST_CHECK(t2 >= t1);

    // 3. Topology detection & pinning
    const auto topo = detect_topology();
    TEST_CHECK(topo.has_value());
    TEST_CHECK(!topo->cpus.empty());
    TEST_CHECK(topo->physical_core_count > 0);
    std::printf("Topology: %zu logical CPUs, %u physical cores (%u P, %u E)\n",
                topo->cpus.size(), topo->physical_core_count,
                topo->p_core_count, topo->e_core_count);

    const auto pin_res = pin_current_thread(topo->cpus[0].cpu_id);
    TEST_CHECK(pin_res.has_value());
    TEST_CHECK(current_cpu_id() == topo->cpus[0].cpu_id);

    // 4. JSON round-trip and strict key validation
    const auto parsed = parse_json(R"({"schema_version":1,"name":"test","ok":true})");
    TEST_CHECK(parsed.has_value());
    TEST_CHECK(parsed->is_object());
    const auto* obj = parsed->as_object();
    TEST_CHECK(validate_required_and_known_keys(*obj, {"schema_version", "name"}, {"ok"}).has_value());
    TEST_CHECK(!validate_required_and_known_keys(*obj, {"schema_version", "missing"}, {"ok"}).has_value());
    TEST_CHECK(!validate_required_and_known_keys(*obj, {"schema_version"}, {}).has_value());

    const std::string dumped = dump_json(*parsed, 0);
    const auto reparsed = parse_json(dumped);
    TEST_CHECK(reparsed.has_value());

    std::printf("sample_record_test PASSED\n");
    return 0;
}

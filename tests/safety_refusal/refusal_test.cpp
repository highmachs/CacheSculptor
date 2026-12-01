#include "patching/patching.hpp"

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
    using namespace sculpt::patching;
    using namespace sculpt::analysis;

    StructLayout clean{"Counters", 16, 8, "adjacent.cpp", 7, {{"bid_updates", 0, 8}, {"ask_updates", 8, 8}}};

    // 1. All refusal rules must trigger
    {
        auto l = clean; l.has_virtual = true;
        TEST_CHECK(check_refusal(l, "").refused);
    }
    {
        auto l = clean; l.has_union = true;
        TEST_CHECK(check_refusal(l, "").refused);
    }
    {
        auto l = clean; l.has_bitfield = true;
        TEST_CHECK(check_refusal(l, "").refused);
    }
    {
        auto l = clean; l.is_template = true;
        TEST_CHECK(check_refusal(l, "").refused);
    }
    TEST_CHECK(check_refusal(clean, "auto p = reinterpret_cast<char*>(&c);").refused);
    TEST_CHECK(check_refusal(clean, "static_assert(sizeof(Counters) == 16);").refused);
    TEST_CHECK(check_refusal(clean, "std::memcpy(buf, &c, sizeof(c));").refused);
    TEST_CHECK(check_refusal(clean, "struct __declspec(dllexport) Counters {};").refused);

    // 2. Clean struct is not refused
    const std::string src =
        "struct Counters {\n"
        "    std::atomic<std::uint64_t> bid_updates{0};\n"
        "    std::atomic<std::uint64_t> ask_updates{0};\n"
        "};\n";
    TEST_CHECK(!check_refusal(clean, src).refused);

    // 3. Deterministic template plan + byte-identical rewrite
    Finding f{};
    f.id = 1;
    f.kind = "false_sharing";
    f.struct_name = "Counters";
    f.action = "patchable";
    f.fields = {{"bid_updates", 0, 8, 0, 1000, {1}}, {"ask_updates", 8, 8, 0, 1000, {2}}};

    const auto plan = plan_from_finding(f, 64);
    TEST_CHECK(plan.has_value());
    const auto rw1 = rewrite_struct_source(src, *plan);
    const auto rw2 = rewrite_struct_source(src, *plan);
    TEST_CHECK(rw1.has_value());
    TEST_CHECK(rw2.has_value());
    TEST_CHECK(*rw1 == *rw2);
    TEST_CHECK(rw1->find("alignas(64) std::atomic<std::uint64_t> bid_updates") != std::string::npos);

    std::printf("refusal_test PASSED\n");
    return 0;
}

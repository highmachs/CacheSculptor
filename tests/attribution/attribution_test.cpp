#include "analysis/analyzer.hpp"
#include "core/json.hpp"
#include "memory/object_registry.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#define TEST_CHECK(cond)                                                     \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::fprintf(stderr, "CHECK FAILED: %s (%s:%d)\n", #cond,        \
                         __FILE__, __LINE__);                                \
            std::abort();                                                    \
        }                                                                    \
    } while (0)

namespace {

std::string read_all(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::ostringstream oss;
    oss << f.rdbuf();
    return oss.str();
}

struct CaseOutcome {
    std::string kind{"none"};
    std::string action{"none"};
    std::string field{"none"};
};

CaseOutcome run_case(int id, const std::string& category, const std::string& expected_field) {
    using namespace sculpt::memory;
    using namespace sculpt::analysis;
    using namespace sculpt::core;

    ObjectRegistry reg;
    std::vector<StructLayout> layouts;
    std::vector<Sample> samples;

    if (category == "false_sharing") {
        StructLayout sl{"PairStruct", 16, 8, "case.cpp", 1,
                        {{expected_field, 0, 8}, {"other_field", 8, 8}}};
        layouts.push_back(sl);
        reg.add_instance(ObjectInstance{1, "PairStruct", 0x10000, 16, 100, std::nullopt});
        for (int i = 0; i < 1200; ++i) {
            Sample s1{}; s1.data_address = 0x10000; s1.timestamp_ns = 200 + i * 2ULL;
            s1.tid = 1; s1.access_size = 8; s1.event_kind = EventKind::SW_STORE;
            Sample s2{}; s2.data_address = 0x10008; s2.timestamp_ns = 201 + i * 2ULL;
            s2.tid = 2; s2.access_size = 8; s2.event_kind = EventKind::SW_STORE;
            samples.push_back(s1);
            samples.push_back(s2);
        }
    } else if (category == "false_sharing_array") {
        StructLayout sl{"Elem", 8, 8, "case.cpp", 1, {{expected_field, 0, 8}}};
        layouts.push_back(sl);
        reg.add_instance(ObjectInstance{1, "Elem", 0x20000, 16, 100, std::nullopt});
        for (int i = 0; i < 1200; ++i) {
            Sample s1{}; s1.data_address = 0x20000; s1.timestamp_ns = 200 + i * 2ULL;
            s1.tid = 1; s1.access_size = 8; s1.event_kind = EventKind::SW_STORE;
            Sample s2{}; s2.data_address = 0x20008; s2.timestamp_ns = 201 + i * 2ULL;
            s2.tid = 2; s2.access_size = 8; s2.event_kind = EventKind::SW_STORE;
            samples.push_back(s1);
            samples.push_back(s2);
        }
    } else if (category == "false_sharing_nested") {
        StructLayout sl{"Outer", 32, 8, "case.cpp", 1,
                        {{expected_field, 0, 8}, {"partner", 8, 8}, {"pad0", 16, 16}}};
        layouts.push_back(sl);
        reg.add_instance(ObjectInstance{1, "Outer", 0x30000, 32, 100, std::nullopt});
        for (int i = 0; i < 1200; ++i) {
            Sample s1{}; s1.data_address = 0x30000; s1.timestamp_ns = 200 + i * 2ULL;
            s1.tid = 1; s1.access_size = 8; s1.event_kind = EventKind::SW_STORE;
            Sample s2{}; s2.data_address = 0x30008; s2.timestamp_ns = 201 + i * 2ULL;
            s2.tid = 2; s2.access_size = 8; s2.event_kind = EventKind::SW_STORE;
            samples.push_back(s1);
            samples.push_back(s2);
        }
    } else if (category == "true_sharing" || category == "true_sharing_partial_overlap" || category == "true_sharing_array") {
        StructLayout sl{"Shared", 16, 8, "case.cpp", 1, {{expected_field, 0, 8}, {"unused", 8, 8}}};
        layouts.push_back(sl);
        reg.add_instance(ObjectInstance{1, "Shared", 0x40000, 16, 100, std::nullopt});
        for (int i = 0; i < 1200; ++i) {
            Sample s1{}; s1.data_address = 0x40000; s1.timestamp_ns = 200 + i * 2ULL;
            s1.tid = 1; s1.access_size = 8; s1.event_kind = EventKind::SW_STORE;
            Sample s2{}; s2.data_address = (category == "true_sharing_partial_overlap") ? 0x40004 : 0x40000;
            s2.timestamp_ns = 201 + i * 2ULL;
            s2.tid = 2; s2.access_size = 4; s2.event_kind = EventKind::SW_STORE;
            samples.push_back(s1);
            samples.push_back(s2);
        }
    } else if (category == "hot_cold") {
        StructLayout sl{"WideRecord", 192, 64, "case.cpp", 1,
                        {{expected_field, 0, 8}, {"cold", 8, 184}}};
        layouts.push_back(sl);
        reg.add_instance(ObjectInstance{1, "WideRecord", 0x50000, 192, 100, std::nullopt});
        for (int i = 0; i < 1000; ++i) {
            Sample s{}; s.data_address = 0x50000; s.timestamp_ns = 200 + i;
            s.tid = 1; s.access_size = 8; s.event_kind = EventKind::SW_LOAD;
            samples.push_back(s);
        }
        Sample cold{}; cold.data_address = 0x50008; cold.timestamp_ns = 2000;
        cold.tid = 1; cold.access_size = 8; cold.event_kind = EventKind::SW_LOAD;
        samples.push_back(cold);
    } else if (category == "aos_soa") {
        StructLayout sl{"Particle", 64, 4, "case.cpp", 1,
                        {{expected_field, 0, 4}, {"rest", 4, 60}}};
        layouts.push_back(sl);
        reg.add_instance(ObjectInstance{1, "Particle", 0x60000, 64 * 12000, 100, std::nullopt});
        for (int i = 0; i < 1500; ++i) {
            Sample s{}; s.data_address = 0x60000 + static_cast<std::uint64_t>(i * 64);
            s.timestamp_ns = 200 + i; s.tid = 1; s.access_size = 4; s.event_kind = EventKind::SW_LOAD;
            samples.push_back(s);
        }
    } else if (category == "address_reuse_live") {
        StructLayout sl1{"DeadType", 16, 8, "case.cpp", 1, {{"dead_a", 0, 8}, {"dead_b", 8, 8}}};
        StructLayout sl2{"LiveType", 16, 8, "case.cpp", 1, {{expected_field, 0, 8}, {"other", 8, 8}}};
        layouts.push_back(sl1);
        layouts.push_back(sl2);
        reg.add_instance(ObjectInstance{1, "DeadType", 0x70000, 16, 100, 200});
        reg.add_instance(ObjectInstance{2, "LiveType", 0x70000, 16, 300, std::nullopt});
        for (int i = 0; i < 1200; ++i) {
            Sample s1{}; s1.data_address = 0x70000; s1.timestamp_ns = 400 + i * 2ULL;
            s1.tid = 1; s1.access_size = 8; s1.event_kind = EventKind::SW_STORE;
            Sample s2{}; s2.data_address = 0x70008; s2.timestamp_ns = 401 + i * 2ULL;
            s2.tid = 2; s2.access_size = 8; s2.event_kind = EventKind::SW_STORE;
            samples.push_back(s1);
            samples.push_back(s2);
        }
    } else if (category == "negative_padded") {
        StructLayout sl{"Padded", 128, 64, "case.cpp", 1, {{"a", 0, 8}, {"b", 64, 8}}};
        layouts.push_back(sl);
        reg.add_instance(ObjectInstance{1, "Padded", 0x80000, 128, 100, std::nullopt});
        for (int i = 0; i < 1200; ++i) {
            Sample s1{}; s1.data_address = 0x80000; s1.timestamp_ns = 200 + i * 2ULL;
            s1.tid = 1; s1.access_size = 8; s1.event_kind = EventKind::SW_STORE;
            Sample s2{}; s2.data_address = 0x80040; s2.timestamp_ns = 201 + i * 2ULL;
            s2.tid = 2; s2.access_size = 8; s2.event_kind = EventKind::SW_STORE;
            samples.push_back(s1);
            samples.push_back(s2);
        }
    } else if (category == "negative_read_only") {
        StructLayout sl{"RO", 16, 8, "case.cpp", 1, {{"a", 0, 8}, {"b", 8, 8}}};
        layouts.push_back(sl);
        reg.add_instance(ObjectInstance{1, "RO", 0x90000, 16, 100, std::nullopt});
        for (int i = 0; i < 1200; ++i) {
            Sample s1{}; s1.data_address = 0x90000; s1.timestamp_ns = 200 + i * 2ULL;
            s1.tid = 1; s1.access_size = 8; s1.event_kind = EventKind::SW_LOAD;
            Sample s2{}; s2.data_address = 0x90008; s2.timestamp_ns = 201 + i * 2ULL;
            s2.tid = 2; s2.access_size = 8; s2.event_kind = EventKind::SW_LOAD;
            samples.push_back(s1);
            samples.push_back(s2);
        }
    } else if (category == "negative_single_thread" || category == "negative_below_threshold") {
        StructLayout sl{"Small", 16, 8, "case.cpp", 1, {{"a", 0, 8}, {"b", 8, 8}}};
        layouts.push_back(sl);
        reg.add_instance(ObjectInstance{1, "Small", 0xA0000, 16, 100, std::nullopt});
        const int count = (category == "negative_below_threshold") ? 200 : 1200;
        for (int i = 0; i < count; ++i) {
            Sample s1{}; s1.data_address = 0xA0000; s1.timestamp_ns = 200 + i * 2ULL;
            s1.tid = 1; s1.access_size = 8; s1.event_kind = EventKind::SW_STORE;
            Sample s2{}; s2.data_address = 0xA0008; s2.timestamp_ns = 201 + i * 2ULL;
            s2.tid = (category == "negative_single_thread") ? 1u : 2u;
            s2.access_size = 8; s2.event_kind = EventKind::SW_STORE;
            samples.push_back(s1);
            samples.push_back(s2);
        }
    } else if (category == "negative_small_hot_cold" || category == "negative_all_hot") {
        StructLayout sl{"SmallRec", 64, 8, "case.cpp", 1, {{"a", 0, 32}, {"b", 32, 32}}};
        layouts.push_back(sl);
        reg.add_instance(ObjectInstance{1, "SmallRec", 0xB0000, 64, 100, std::nullopt});
        for (int i = 0; i < 500; ++i) {
            Sample s{}; s.data_address = 0xB0000; s.timestamp_ns = 200 + i;
            s.tid = 1; s.access_size = 8; s.event_kind = EventKind::SW_LOAD;
            samples.push_back(s);
        }
    } else if (category == "negative_dense_aos" || category == "negative_small_array_aos") {
        const std::uint64_t elems = (category == "negative_small_array_aos") ? 500 : 12000;
        StructLayout sl{"Dense", 16, 4, "case.cpp", 1, {{"x", 0, 8}, {"y", 8, 8}}};
        layouts.push_back(sl);
        reg.add_instance(ObjectInstance{1, "Dense", 0xC0000, 16 * elems, 100, std::nullopt});
        for (int i = 0; i < 500; ++i) {
            Sample s1{}; s1.data_address = 0xC0000 + static_cast<std::uint64_t>(i * 16);
            s1.timestamp_ns = 200 + i * 2ULL; s1.tid = 1; s1.access_size = 8; s1.event_kind = EventKind::SW_LOAD;
            Sample s2{}; s2.data_address = 0xC0008 + static_cast<std::uint64_t>(i * 16);
            s2.timestamp_ns = 201 + i * 2ULL; s2.tid = 1; s2.access_size = 8; s2.event_kind = EventKind::SW_LOAD;
            samples.push_back(s1);
            samples.push_back(s2);
        }
    }

    (void)id;
    const auto findings = run_all_analyzers(samples, reg, layouts);
    if (findings.empty()) {
        return CaseOutcome{"none", "none", "none"};
    }
    std::string matched_field = findings[0].fields.empty() ? "none" : findings[0].fields[0].name;
    for (const auto& f : findings[0].fields) {
        if (f.name == expected_field) {
            matched_field = f.name;
            break;
        }
    }
    return CaseOutcome{findings[0].kind, findings[0].action, matched_field};
}

} // namespace

int main() {
    std::filesystem::path corpus_path = "tests/attribution/expected.json";
    if (!std::filesystem::exists(corpus_path)) {
        corpus_path = "../../tests/attribution/expected.json";
    }
    TEST_CHECK(std::filesystem::exists(corpus_path));
    const auto parsed = sculpt::core::parse_json(read_all(corpus_path));
    TEST_CHECK(parsed && parsed->is_object());
    const auto* cases = parsed->as_object()->at("cases").as_array();
    TEST_CHECK(cases && cases->size() >= 40);

    std::size_t tp = 0, fp = 0, fn = 0, tn = 0;
    std::size_t exact_field_hits = 0;
    std::size_t positive_total = 0;

    for (const auto& c : *cases) {
        const auto* co = c.as_object();
        TEST_CHECK(co != nullptr);
        const int id = static_cast<int>(*co->at("id").as_int());
        const std::string cat = *co->at("category").as_string();
        const std::string exp_kind = *co->at("expected_kind").as_string();
        const std::string exp_act = *co->at("expected_action").as_string();
        const std::string exp_field = *co->at("expected_field").as_string();

        const auto actual = run_case(id, cat, exp_field);
        const bool exp_pos = (exp_kind != "none");
        const bool act_pos = (actual.kind != "none");

        if (exp_pos) ++positive_total;

        if (exp_pos && act_pos && actual.kind == exp_kind && actual.action == exp_act) {
            ++tp;
            if (actual.field == exp_field) ++exact_field_hits;
        } else if (!exp_pos && !act_pos) {
            ++tn;
        } else if (!exp_pos && act_pos) {
            ++fp;
            std::fprintf(stderr, "FP case %d (%s): got kind=%s action=%s field=%s\n",
                         id, cat.c_str(), actual.kind.c_str(), actual.action.c_str(), actual.field.c_str());
        } else {
            ++fn;
            std::fprintf(stderr, "FN case %d (%s): exp=%s/%s got=%s/%s\n",
                         id, cat.c_str(), exp_kind.c_str(), exp_act.c_str(),
                         actual.kind.c_str(), actual.action.c_str());
        }
    }

    const double precision = (tp + fp) > 0 ? static_cast<double>(tp) / static_cast<double>(tp + fp) : 0.0;
    const double recall = (tp + fn) > 0 ? static_cast<double>(tp) / static_cast<double>(tp + fn) : 0.0;
    const double field_acc = positive_total > 0 ? static_cast<double>(exact_field_hits) / static_cast<double>(positive_total) : 0.0;

    std::printf("attribution_test: cases=%zu TP=%zu TN=%zu FP=%zu FN=%zu precision=%.3f recall=%.3f field_acc=%.3f\n",
                cases->size(), tp, tn, fp, fn, precision, recall, field_acc);

    TEST_CHECK(precision >= 0.95);
    TEST_CHECK(recall >= 0.95);
    TEST_CHECK(field_acc >= 0.95);
    return 0;
}

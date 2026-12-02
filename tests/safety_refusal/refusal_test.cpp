#include "core/json.hpp"
#include "patching/patching.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#define TEST_CHECK(cond)                                                     \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::fprintf(stderr, "CHECK FAILED: %s (%s:%d)\n", #cond,        \
                         __FILE__, __LINE__);                                \
            std::abort();                                                    \
        }                                                                    \
    } while (0)

namespace {

int run_optimize_exit_code(const std::filesystem::path& sculpt_exe,
                           const std::filesystem::path& run_dir) {
    std::ostringstream cmd;
    cmd << "\"" << sculpt_exe.string() << "\" optimize --run \"" << run_dir.string() << "\" --finding 1";
#ifdef _WIN32
    std::string cmdline = cmd.str();
    STARTUPINFOA si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessA(sculpt_exe.string().c_str(), cmdline.data(),
                        nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        return -1;
    }
    WaitForSingleObject(pi.hProcess, 30000);
    DWORD ec = 255;
    GetExitCodeProcess(pi.hProcess, &ec);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return static_cast<int>(ec);
#else
    const int status = std::system(cmd.str().c_str());
    return WEXITSTATUS(status);
#endif
}

} // namespace

int main(int argc, char** argv) {
    (void)argc;
    using namespace sculpt::memory;
    using namespace sculpt::patching;
    using namespace sculpt::analysis;

    StructLayout clean{"Counters", 16, 8, "adjacent.cpp", 7, {{"bid_updates", 0, 8}, {"ask_updates", 8, 8}}};

    // 1. Unit refusal checks
    { auto l = clean; l.has_virtual = true; TEST_CHECK(check_refusal(l, "").refused); }
    { auto l = clean; l.has_union = true; TEST_CHECK(check_refusal(l, "").refused); }
    { auto l = clean; l.has_bitfield = true; TEST_CHECK(check_refusal(l, "").refused); }
    { auto l = clean; l.is_template = true; TEST_CHECK(check_refusal(l, "").refused); }
    TEST_CHECK(check_refusal(clean, "auto p = reinterpret_cast<char*>(&c);").refused);
    TEST_CHECK(check_refusal(clean, "static_assert(sizeof(Counters) == 16);").refused);
    TEST_CHECK(check_refusal(clean, "std::memcpy(buf, &c, sizeof(c));").refused);
    TEST_CHECK(check_refusal(clean, "struct __declspec(dllexport) Counters {};").refused);
    TEST_CHECK(check_refusal(clean, "Counters c{1, 2};").refused);

    // 2. Clean struct is not refused
    const std::string src =
        "struct Counters {\n"
        "    std::atomic<std::uint64_t> bid_updates{0};\n"
        "    std::atomic<std::uint64_t> ask_updates{0};\n"
        "};\n";
    TEST_CHECK(!check_refusal(clean, src).refused);

    // 3. Deterministic template plan + byte-identical rewrite (align_field, split_hot_cold, aos_to_soa)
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
    TEST_CHECK(rw1.has_value() && rw2.has_value() && *rw1 == *rw2);
    TEST_CHECK(rw1->find("alignas(64) std::atomic<std::uint64_t> bid_updates") != std::string::npos);

    PatchPlan hc_plan{1, "OrderRecord", {1}, {{"split_hot_cold", {"price"}, 0}}};
    const std::string hc_src = "struct OrderRecord {\n    std::uint64_t id{0};\n    std::uint64_t price{0};\n};\n";
    const auto hc_rw = rewrite_struct_source(hc_src, hc_plan);
    TEST_CHECK(hc_rw.has_value() && hc_rw->find("struct OrderRecordHot") != std::string::npos &&
               hc_rw->find("struct OrderRecordCold") != std::string::npos);

    PatchPlan soa_plan{1, "Particle", {1}, {{"aos_to_soa", {"x", "y"}, 0}}};
    const std::string soa_src = "struct Particle {\n    float x{1.0f};\n    float y{2.0f};\n};\n";
    const auto soa_rw = rewrite_struct_source(soa_src, soa_plan);
    TEST_CHECK(soa_rw.has_value() && soa_rw->find("struct ParticleSoA") != std::string::npos &&
               soa_rw->find("std::vector<float> x;") != std::string::npos);

    // 4. End-to-end CLI safety_refusal corpus: every failing .cpp must cause `sculpt optimize` to exit 2
    std::filesystem::path self_dir = std::filesystem::path(argv[0]).parent_path();
#ifdef _WIN32
    std::filesystem::path sculpt_exe = self_dir / "sculpt.exe";
#else
    std::filesystem::path sculpt_exe = self_dir / "sculpt";
#endif
    std::filesystem::path cases_dir = "tests/safety_refusal/cases";
    if (!std::filesystem::exists(cases_dir)) {
        cases_dir = "../../tests/safety_refusal/cases";
    }
    if (std::filesystem::exists(sculpt_exe) && std::filesystem::exists(cases_dir)) {
        const std::vector<std::string> files = {
            "virtuals.cpp", "union_member.cpp", "bitfield.cpp",
            "offsetof_size.cpp", "memcpy_serial.cpp", "aliasing_cast.cpp",
            "aggregate_init.cpp", "exported_abi.cpp", "template_struct.cpp"
        };
        const auto tmp_run = std::filesystem::temp_directory_path() / "sculpt_refusal_e2e";
        std::filesystem::create_directories(tmp_run);
        for (const auto& fn : files) {
            const auto cpp_path = std::filesystem::canonical(cases_dir / fn);
            sculpt::core::JsonObject fobj;
            fobj["id"] = 1;
            fobj["kind"] = "false_sharing";
            fobj["struct"] = "RefusalTarget";
            fobj["file"] = cpp_path.generic_string();
            fobj["line"] = 2;
            fobj["cache_line"] = 0;
            fobj["fields"] = sculpt::core::JsonArray{
                sculpt::core::JsonObject{{"name", "a"}, {"offset", 0}, {"size", 8}},
                sculpt::core::JsonObject{{"name", "b"}, {"offset", 8}, {"size", 8}}
            };
            fobj["ownership_changes"] = 2000;
            fobj["access_share"] = 1.0;
            fobj["action"] = "patchable";
            fobj["refusal_reason"] = nullptr;

            sculpt::core::JsonObject root;
            root["schema_version"] = 1;
            root["run_id"] = "refusal_e2e";
            root["findings"] = sculpt::core::JsonArray{sculpt::core::JsonValue(std::move(fobj))};

            {
                std::ofstream ofs(tmp_run / "findings.json", std::ios::trunc);
                ofs << sculpt::core::dump_json(sculpt::core::JsonValue(std::move(root)), 2) << "\n";
            }
            const int rc = run_optimize_exit_code(sculpt_exe, tmp_run);
            if (rc != 2) {
                std::fprintf(stderr, "Safety refusal FAILED for %s: expected exit 2, got %d\n", fn.c_str(), rc);
                std::abort();
            }
            std::printf("  refusal_e2e %s -> exit 2 (OK)\n", fn.c_str());
        }
        std::error_code ec;
        std::filesystem::remove_all(tmp_run, ec);
    }

    std::printf("refusal_test PASSED\n");
    return 0;
}

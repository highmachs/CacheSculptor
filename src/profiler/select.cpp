#include "profiler/backend.hpp"
#include "core/json.hpp"
#include "core/sample_record.hpp"
#include "core/sha256.hpp"

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace sculpt::profiler {

namespace vtune {
std::unique_ptr<ProfilerBackend> make_vtune_backend();
}
namespace win_etw {
std::unique_ptr<ProfilerBackend> make_win_etw_backend();
}
namespace linux_perf {
std::unique_ptr<ProfilerBackend> make_linux_perf_backend();
}

namespace {

class SwBackend final : public ProfilerBackend {
public:
    std::string name() const override { return "sw"; }
    std::string evidence_tag() const override { return "SW_CONTENTION"; }

    Capability probe() override {
        return Capability{true, true, "1.0.0", "Software SanitizerCoverage tracer"};
    }

    std::expected<std::filesystem::path, BackendError> collect(const CollectRequest& req) override {
        if (!std::filesystem::exists(req.target)) {
            return std::unexpected(BackendError{4, "Target executable not found: " + req.target.string()});
        }
        std::filesystem::create_directories(req.out_dir);

        const auto bin_hash = core::sha256_file(req.target);
        if (!bin_hash) {
            return std::unexpected(BackendError{4, bin_hash.error()});
        }

        const auto samples_path = std::filesystem::absolute(req.out_dir / "samples.bin");
        const auto objects_path = std::filesystem::absolute(req.out_dir / "objects.json");

        struct EnvGuard {
            EnvGuard(const std::string& s, const std::string& o) {
#ifdef _WIN32
                _putenv_s("SCULPT_TRACE_OUT", s.c_str());
                _putenv_s("SCULPT_OBJECTS_OUT", o.c_str());
#else
                setenv("SCULPT_TRACE_OUT", s.c_str(), 1);
                setenv("SCULPT_OBJECTS_OUT", o.c_str(), 1);
#endif
            }
            ~EnvGuard() {
#ifdef _WIN32
                _putenv_s("SCULPT_TRACE_OUT", "");
                _putenv_s("SCULPT_OBJECTS_OUT", "");
#else
                unsetenv("SCULPT_TRACE_OUT");
                unsetenv("SCULPT_OBJECTS_OUT");
#endif
            }
        } env_guard(samples_path.string(), objects_path.string());

        auto target_cmd = std::filesystem::absolute(req.target);
        target_cmd.make_preferred();
        std::ostringstream cmd;
        cmd << "\"" << target_cmd.string() << "\"";
        for (const auto& a : req.args) {
            cmd << " \"" << a << "\"";
        }
        int rc = -1;
#ifdef _WIN32
        {
            std::string cmdline = cmd.str();
            STARTUPINFOA si{};
            si.cb = sizeof(si);
            PROCESS_INFORMATION pi{};
            if (!CreateProcessA(
                    target_cmd.string().c_str(),
                    cmdline.data(),
                    nullptr,
                    nullptr,
                    FALSE,
                    0,
                    nullptr,
                    nullptr,
                    &si,
                    &pi)) {
                return std::unexpected(BackendError{4, "CreateProcessA failed for " + target_cmd.string()});
            }
            WaitForSingleObject(pi.hProcess, INFINITE);
            DWORD exit_code = 1;
            GetExitCodeProcess(pi.hProcess, &exit_code);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            rc = static_cast<int>(exit_code);
        }
#else
        rc = std::system(cmd.str().c_str());
#endif
        if (rc != 0) {
            return std::unexpected(BackendError{4, "Target execution exited with code " + std::to_string(rc)});
        }

        if (!std::filesystem::exists(samples_path)) {
            return std::unexpected(BackendError{4, "samples.bin was not produced at " + samples_path.string()});
        }

        core::FileHeader hdr{};
        {
            std::ifstream ifs(samples_path, std::ios::binary);
            if (!ifs || !ifs.read(reinterpret_cast<char*>(&hdr), sizeof(hdr))) {
                return std::unexpected(BackendError{4, "Failed to read samples.bin header"});
            }
        }
        if (std::memcmp(hdr.magic, "SCLPSMP1", 8) != 0 || hdr.version != 1 || hdr.record_size != sizeof(core::Sample)) {
            return std::unexpected(BackendError{4, "Invalid samples.bin header"});
        }
        if (hdr.dropped_count > 0) {
            return std::unexpected(BackendError{4, "Trace dropped " + std::to_string(hdr.dropped_count) + " records"});
        }

        const auto run_json_path = req.out_dir / "run.json";
        core::JsonObject run_obj;
        run_obj["schema_version"] = 1;
        run_obj["run_id"] = req.out_dir.filename().string();
        run_obj["target"] = req.target.stem().string();
        run_obj["binary_sha256"] = *bin_hash;
        run_obj["backend"] = "sw";
        run_obj["evidence_tag"] = "SW_CONTENTION";
        core::JsonObject tv;
        tv["sculpt"] = "0.1.0";
        run_obj["tool_versions"] = std::move(tv);
        core::JsonArray unavail;
        unavail.emplace_back("HW_HITM_LOCAL");
        run_obj["unavailable_events"] = std::move(unavail);
        run_obj["samples_file"] = "samples.bin";
        run_obj["objects_file"] = "objects.json";
        run_obj["record_count"] = static_cast<std::int64_t>(hdr.record_count);
        run_obj["dropped_count"] = static_cast<std::int64_t>(hdr.dropped_count);

        std::ofstream ofs(run_json_path, std::ios::trunc);
        ofs << core::dump_json(core::JsonValue(std::move(run_obj)), 2) << "\n";
        return run_json_path;
    }
};

class AbsentBackend final : public ProfilerBackend {
public:
    AbsentBackend(std::string n, std::string tag) : name_(std::move(n)), tag_(std::move(tag)) {}
    std::string name() const override { return name_; }
    std::string evidence_tag() const override { return tag_; }
    Capability probe() override {
        return Capability{false, false, "", name_ + " backend is absent on this platform"};
    }
    std::expected<std::filesystem::path, BackendError> collect(const CollectRequest&) override {
        return std::unexpected(BackendError{3, name_ + " backend is absent"});
    }
private:
    std::string name_;
    std::string tag_;
};

} // namespace

std::expected<std::unique_ptr<ProfilerBackend>, BackendError> select_backend(const std::string& name) {
    if (name == "sw") return std::make_unique<SwBackend>();
    if (name == "vtune") return vtune::make_vtune_backend();
    if (name == "uprof") return std::make_unique<AbsentBackend>("uprof", "HW_AMD_IBS");
    if (name == "etw") return win_etw::make_win_etw_backend();
    if (name == "perf") return linux_perf::make_linux_perf_backend();
    return std::unexpected(BackendError{4, "Unknown backend: " + name});
}

} // namespace sculpt::profiler

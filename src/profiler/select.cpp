#include "profiler/backend.hpp"
#include "core/json.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace sculpt::profiler {

namespace vtune {
std::unique_ptr<ProfilerBackend> make_vtune_backend();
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

        std::ostringstream cmd;
        cmd << "\"" << req.target.string() << "\"";
        for (const auto& a : req.args) {
            cmd << " \"" << a << "\"";
        }
        const int rc = std::system(cmd.str().c_str());
        if (rc != 0) {
            return std::unexpected(BackendError{4, "Target execution exited with code " + std::to_string(rc)});
        }

        const auto run_json_path = req.out_dir / "run.json";
        core::JsonObject run_obj;
        run_obj["schema_version"] = 1;
        run_obj["run_id"] = req.out_dir.filename().string();
        run_obj["target"] = req.target.stem().string();
        run_obj["binary_sha256"] = "0000000000000000000000000000000000000000000000000000000000000000";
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
        run_obj["record_count"] = 0;
        run_obj["dropped_count"] = 0;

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
    if (name == "etw") return std::make_unique<AbsentBackend>("etw", "HW_WIN_ETW");
    if (name == "perf") return std::make_unique<AbsentBackend>("perf", "HW_LINUX_PERF");
    return std::unexpected(BackendError{4, "Unknown backend: " + name});
}

} // namespace sculpt::profiler

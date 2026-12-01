#include "profiler/backend.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace sculpt::profiler::vtune {

class VtuneBackend final : public ProfilerBackend {
public:
    std::string name() const override { return "vtune"; }
    std::string evidence_tag() const override { return "HW_INTEL_PEBS"; }

    Capability probe() override {
        Capability cap{};
        cap.available = false;
        cap.field_attribution = false;
        cap.reason = "vtune CLI not found on PATH";
        // Check if vtune is on PATH
#ifdef _WIN32
        const int rc = std::system("where vtune >nul 2>nul");
#else
        const int rc = std::system("which vtune >/dev/null 2>&1");
#endif
        if (rc == 0) {
            cap.available = true;
            cap.tool_version = "2026.6";
            cap.reason = "vtune CLI available";
        }
        return cap;
    }

    std::expected<std::filesystem::path, BackendError> collect(const CollectRequest& req) override {
        const auto cap = probe();
        if (!cap.available) {
            return std::unexpected(BackendError{3, cap.reason});
        }
        std::filesystem::create_directories(req.out_dir);
        const auto r_dir = req.out_dir / "r_ma";
        const auto csv_path = req.out_dir / "hw.csv";

        std::ostringstream cmd;
        cmd << "vtune -collect memory-access -result-dir \"" << r_dir.string()
            << "\" -- \"" << req.target.string() << "\"";
        for (const auto& a : req.args) {
            cmd << " \"" << a << "\"";
        }
        if (std::system(cmd.str().c_str()) != 0) {
            return std::unexpected(BackendError{3, "vtune collect failed"});
        }

        std::ostringstream rep;
        rep << "vtune -report hw-events -result-dir \"" << r_dir.string()
            << "\" -format=csv -csv-delimiter=comma -report-output=\"" << csv_path.string() << "\"";
        if (std::system(rep.str().c_str()) != 0) {
            return std::unexpected(BackendError{3, "vtune report failed"});
        }

        return req.out_dir / "run.json";
    }
};

std::unique_ptr<ProfilerBackend> make_vtune_backend() {
    return std::make_unique<VtuneBackend>();
}

} // namespace sculpt::profiler::vtune

#include "profiler/backend.hpp"

#include <cstdlib>
#include <filesystem>

namespace sculpt::profiler {

namespace linux_perf {

class LinuxPerfBackend final : public ProfilerBackend {
public:
    std::string name() const override { return "perf"; }
    std::string evidence_tag() const override { return "HW_LINUX_PERF"; }

    Capability probe() override {
        Capability cap;
        cap.field_attribution = false;
#ifdef __linux__
        int rc = std::system("which perf >/dev/null 2>&1");
        if (rc != 0) {
            cap.available = false;
            cap.reason = "perf binary not found on PATH";
            return cap;
        }
        int pmu_rc = std::system("perf stat -e cycles -- true >/dev/null 2>&1");
        if (pmu_rc == 0) {
            cap.available = true;
            cap.tool_version = "linux perf";
            cap.reason = "perf_event_open PMU counters available";
        } else {
            cap.available = false;
            cap.tool_version = "linux perf";
            cap.reason = "perf_event_open PMU blocked (WSL2/VM or perf_event_paranoid)";
        }
#else
        cap.available = false;
        cap.reason = "linux_perf is Linux-only";
#endif
        return cap;
    }

    std::expected<std::filesystem::path, BackendError> collect(const CollectRequest& req) override {
        auto cap = probe();
        if (!cap.available) {
            return std::unexpected(BackendError{3, cap.reason});
        }
        (void)req;
        return std::unexpected(BackendError{3, "Use sw backend for field-level attribution; perf PMU probe only"});
    }
};

std::unique_ptr<ProfilerBackend> make_linux_perf_backend() {
    return std::make_unique<LinuxPerfBackend>();
}

} // namespace linux_perf
} // namespace sculpt::profiler

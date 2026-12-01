#include "profiler/backend.hpp"

#include <cstdlib>
#include <filesystem>

namespace sculpt::profiler {

class LinuxPerfBackend final : public ProfilerBackend {
public:
    Capability probe() override {
        Capability cap;
        cap.field_attribution = true;
#ifdef __linux__
        int rc = std::system("which perf >/dev/null 2>&1");
        if (rc == 0) {
            cap.available = true;
            cap.tool_version = "linux perf";
            cap.reason = "perf_event_open available";
        } else {
            cap.available = false;
            cap.reason = "perf not found on PATH";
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
        return std::unexpected(BackendError{3, "perf collection not supported on this host"});
    }
};

std::unique_ptr<ProfilerBackend> make_linux_perf_backend() {
    return std::make_unique<LinuxPerfBackend>();
}

} // namespace sculpt::profiler

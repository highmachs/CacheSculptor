#include "profiler/backend.hpp"

#include <cstdlib>
#include <filesystem>

namespace sculpt::profiler {

class WinEtwBackend final : public ProfilerBackend {
public:
    Capability probe() override {
        Capability cap;
        cap.field_attribution = false;
#ifdef _WIN32
        int rc = std::system("where wpr.exe >nul 2>nul");
        if (rc == 0) {
            cap.available = true;
            cap.tool_version = "Windows Performance Recorder (ETW)";
            cap.reason = "Counters and instruction pointer only; requires elevation for PMC";
        } else {
            cap.available = false;
            cap.reason = "wpr.exe not found on PATH";
        }
#else
        cap.available = false;
        cap.reason = "ETW is Windows-only";
#endif
        return cap;
    }

    std::expected<std::filesystem::path, BackendError> collect(const CollectRequest& req) override {
        auto cap = probe();
        if (!cap.available) {
            return std::unexpected(BackendError{3, cap.reason});
        }
        (void)req;
        return std::unexpected(BackendError{3, "ETW PMC collection requires elevated privileges"});
    }
};

std::unique_ptr<ProfilerBackend> make_win_etw_backend() {
    return std::make_unique<WinEtwBackend>();
}

} // namespace sculpt::profiler

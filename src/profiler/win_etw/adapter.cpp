#include "profiler/backend.hpp"

#include <cstdlib>
#include <filesystem>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace sculpt::profiler {

namespace win_etw {

namespace {
#ifdef _WIN32
bool is_process_elevated() noexcept {
    HANDLE tok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return false;
    TOKEN_ELEVATION elev{};
    DWORD sz = sizeof(elev);
    bool ok = GetTokenInformation(tok, TokenElevation, &elev, sizeof(elev), &sz) != 0;
    CloseHandle(tok);
    return ok && elev.TokenIsElevated != 0;
}
#endif
} // namespace

class WinEtwBackend final : public ProfilerBackend {
public:
    std::string name() const override { return "etw"; }
    std::string evidence_tag() const override { return "HW_WIN_ETW"; }

    Capability probe() override {
        Capability cap;
        cap.field_attribution = false;
#ifdef _WIN32
        char buf[MAX_PATH]{};
        if (SearchPathA(nullptr, "wpr.exe", nullptr, MAX_PATH, buf, nullptr) == 0) {
            cap.available = false;
            cap.reason = "wpr.exe not found on PATH";
            return cap;
        }
        cap.tool_version = "Windows Performance Recorder (ETW)";
        if (!is_process_elevated()) {
            cap.available = false;
            cap.reason = "ETW PMC requires elevated Administrator privileges (counters/IP only)";
            return cap;
        }
        cap.available = true;
        cap.reason = "wpr.exe available (counters and instruction pointer only)";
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
        return std::unexpected(BackendError{3, "ETW reports counters/IP only; use sw backend for field attribution"});
    }
};

std::unique_ptr<ProfilerBackend> make_win_etw_backend() {
    return std::make_unique<WinEtwBackend>();
}

} // namespace win_etw
} // namespace sculpt::profiler

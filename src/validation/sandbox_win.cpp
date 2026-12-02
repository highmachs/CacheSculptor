#include "validation/patch_validator.hpp"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <powrprof.h>
#endif

#include <array>
#include <sstream>

namespace sculpt::validation {

bool check_ac_power_and_performance_mode(std::string& reason) {
#ifdef _WIN32
    SYSTEM_POWER_STATUS sps{};
    if (!GetSystemPowerStatus(&sps)) {
        reason = "GetSystemPowerStatus failed";
        return false;
    }
    if (sps.ACLineStatus != 1) {
        reason = "AC power not connected (ACLineStatus=" + std::to_string(sps.ACLineStatus) + ")";
        return false;
    }
    GUID* active_scheme = nullptr;
    if (PowerGetActiveScheme(nullptr, &active_scheme) == ERROR_SUCCESS && active_scheme) {
        if (IsEqualGUID(*active_scheme, GUID_MAX_POWER_SAVINGS)) {
            LocalFree(active_scheme);
            reason = "Windows power mode is Power Saver (requires Balanced/Best Performance)";
            return false;
        }
        LocalFree(active_scheme);
    }
    return true;
#else
    reason.clear();
    return true;
#endif
}

std::expected<SandboxResult, ValidationError> run_in_sandbox(
    const std::filesystem::path& executable,
    const std::vector<std::string>& args,
    std::uint32_t timeout_ms) {

    if (!std::filesystem::exists(executable)) {
        return std::unexpected(ValidationError{1, "Executable not found: " + executable.string()});
    }

#ifdef _WIN32
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (!job) {
        return std::unexpected(ValidationError{1, "CreateJobObjectW failed"});
    }

    JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli{};
    jeli.BasicLimitInformation.LimitFlags =
        JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE |
        JOB_OBJECT_LIMIT_PROCESS_MEMORY |
        JOB_OBJECT_LIMIT_ACTIVE_PROCESS;
    jeli.ProcessMemoryLimit = 4ULL * 1024ULL * 1024ULL * 1024ULL;
    jeli.BasicLimitInformation.ActiveProcessLimit = 16;

    if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli))) {
        CloseHandle(job);
        return std::unexpected(ValidationError{1, "SetInformationJobObject failed"});
    }

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE read_pipe = nullptr;
    HANDLE write_pipe = nullptr;
    if (!CreatePipe(&read_pipe, &write_pipe, &sa, 0)) {
        CloseHandle(job);
        return std::unexpected(ValidationError{1, "CreatePipe failed"});
    }
    SetHandleInformation(read_pipe, HANDLE_FLAG_INHERIT, 0);

    std::ostringstream cmd;
    cmd << "\"" << executable.string() << "\"";
    for (const auto& a : args) {
        cmd << " \"" << a << "\"";
    }
    std::string cmd_str = cmd.str();

    STARTUPINFOA si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = write_pipe;
    si.hStdError = write_pipe;

    PROCESS_INFORMATION pi{};
    BOOL ok = FALSE;

    // Strip all non-essential privileges using CreateRestrictedToken when permitted
    HANDLE cur_tok = nullptr;
    HANDLE restricted_tok = nullptr;
    if (OpenProcessToken(GetCurrentProcess(),
                         TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY | TOKEN_QUERY,
                         &cur_tok)) {
        if (CreateRestrictedToken(cur_tok, DISABLE_MAX_PRIVILEGE, 0, nullptr, 0, nullptr, 0, nullptr, &restricted_tok)) {
            ok = CreateProcessAsUserA(
                restricted_tok,
                nullptr,
                cmd_str.data(),
                nullptr,
                nullptr,
                TRUE,
                CREATE_SUSPENDED | CREATE_NO_WINDOW,
                nullptr,
                nullptr,
                &si,
                &pi);
            CloseHandle(restricted_tok);
        }
        CloseHandle(cur_tok);
    }
    if (!ok) {
        ok = CreateProcessA(
            nullptr,
            cmd_str.data(),
            nullptr,
            nullptr,
            TRUE,
            CREATE_SUSPENDED | CREATE_NO_WINDOW,
            nullptr,
            nullptr,
            &si,
            &pi);
    }
    CloseHandle(write_pipe);

    if (!ok) {
        CloseHandle(read_pipe);
        CloseHandle(job);
        return std::unexpected(ValidationError{1, "CreateProcess failed"});
    }

    AssignProcessToJobObject(job, pi.hProcess);
    ResumeThread(pi.hThread);

    DWORD wait_res = WaitForSingleObject(pi.hProcess, timeout_ms);
    SandboxResult res;
    if (wait_res == WAIT_TIMEOUT) {
        res.timed_out = true;
        TerminateJobObject(job, 124);
        res.exit_code = 124;
    } else {
        DWORD ec = 0;
        GetExitCodeProcess(pi.hProcess, &ec);
        res.exit_code = static_cast<int>(ec);
    }

    std::array<char, 4096> buf{};
    DWORD bytes_read = 0;
    while (ReadFile(read_pipe, buf.data(), static_cast<DWORD>(buf.size()), &bytes_read, nullptr) &&
           bytes_read > 0) {
        res.stdout_text.append(buf.data(), bytes_read);
    }

    CloseHandle(read_pipe);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    CloseHandle(job);
    return res;
#else
    (void)timeout_ms;
    return SandboxResult{0, "", false};
#endif
}

} // namespace sculpt::validation

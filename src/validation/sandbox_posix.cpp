#include "validation/patch_validator.hpp"

#include <array>
#include <cstdio>
#include <sstream>
#include <sys/wait.h>

namespace sculpt::validation {

bool check_ac_power_and_performance_mode(std::string& reason) {
    reason.clear();
    return true;
}

std::expected<SandboxResult, ValidationError> run_in_sandbox(
    const std::filesystem::path& executable,
    const std::vector<std::string>& args,
    std::uint32_t timeout_ms) {
    (void)timeout_ms;
    if (!std::filesystem::exists(executable)) {
        return std::unexpected(ValidationError{1, "Executable not found: " + executable.string()});
    }
    std::ostringstream cmd;
    cmd << "\"" << executable.string() << "\"";
    for (const auto& a : args) {
        cmd << " \"" << a << "\"";
    }
    FILE* pipe = popen(cmd.str().c_str(), "r");
    if (!pipe) {
        return std::unexpected(ValidationError{1, "popen failed"});
    }
    SandboxResult res;
    std::array<char, 4096> buf{};
    while (std::fgets(buf.data(), static_cast<int>(buf.size()), pipe)) {
        res.stdout_text += buf.data();
    }
    const int status = pclose(pipe);
    res.exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : 1;
    return res;
}

} // namespace sculpt::validation

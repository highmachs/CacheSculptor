#pragma once

#include <expected>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace sculpt::profiler {

struct Capability {
    bool available{false};
    bool field_attribution{false};
    std::string tool_version;
    std::string reason;
};

struct CollectRequest {
    std::filesystem::path target;
    std::vector<std::string> args;
    std::filesystem::path out_dir;
};

struct BackendError {
    int exit_code{1};
    std::string message;
};

class ProfilerBackend {
public:
    virtual ~ProfilerBackend() = default;
    virtual std::string name() const = 0;
    virtual std::string evidence_tag() const = 0;
    virtual Capability probe() = 0;
    virtual std::expected<std::filesystem::path, BackendError> collect(const CollectRequest&) = 0;
};

std::expected<std::unique_ptr<ProfilerBackend>, BackendError> select_backend(const std::string& name);

} // namespace sculpt::profiler

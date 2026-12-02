#include "profiler/backend.hpp"

#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

namespace sculpt::cli {

namespace {

std::string utc_timestamp_compact() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tm_utc{};
#ifdef _WIN32
    gmtime_s(&tm_utc, &t);
#else
    gmtime_r(&t, &tm_utc);
#endif
    std::ostringstream oss;
    oss << std::put_time(&tm_utc, "%Y%m%dT%H%M%SZ");
    return oss.str();
}

} // namespace

int cmd_profile(const std::vector<std::string>& args) {
    std::string target;
    std::string backend_name = "sw";
    std::string out_dir;

    std::vector<std::string> target_args;
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--") {
            for (std::size_t j = i + 1; j < args.size(); ++j) {
                target_args.push_back(args[j]);
            }
            break;
        } else if (args[i] == "--target" && i + 1 < args.size()) {
            target = args[++i];
        } else if (args[i] == "--backend" && i + 1 < args.size()) {
            backend_name = args[++i];
        } else if (args[i] == "--out" && i + 1 < args.size()) {
            out_dir = args[++i];
        } else {
            std::fprintf(stderr, "Unknown argument to profile: %s\n", args[i].c_str());
            return 4;
        }
    }

    if (target.empty()) {
        std::fprintf(stderr, "profile requires --target <exe>\n");
        return 4;
    }
    if (out_dir.empty()) {
        out_dir = "runs/" + utc_timestamp_compact();
    }

    auto backend = profiler::select_backend(backend_name);
    if (!backend) {
        std::fprintf(stderr, "%s\n", backend.error().message.c_str());
        return backend.error().exit_code;
    }

    profiler::CollectRequest req{target, std::move(target_args), out_dir};
    auto res = (*backend)->collect(req);
    if (!res) {
        std::fprintf(stderr, "%s\n", res.error().message.c_str());
        return res.error().exit_code;
    }

    std::printf("%s\n", res->string().c_str());
    return 0;
}

} // namespace sculpt::cli

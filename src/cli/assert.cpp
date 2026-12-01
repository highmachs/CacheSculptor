#include "core/json.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace sculpt::cli {

namespace {
std::string read_all(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::ostringstream oss;
    oss << f.rdbuf();
    return oss.str();
}
} // namespace

int cmd_assert(const std::vector<std::string>& args) {
    std::filesystem::path run_dir;
    std::filesystem::path lock_file = "layout.lock.json";

    for (std::size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--run" && i + 1 < args.size()) {
            run_dir = args[++i];
        } else if (args[i] == "--lock" && i + 1 < args.size()) {
            lock_file = args[++i];
        } else {
            std::fprintf(stderr, "Unknown argument for assert: %s\n", args[i].c_str());
            return 4;
        }
    }

    if (run_dir.empty() || !std::filesystem::exists(lock_file)) {
        std::fprintf(stderr, "assert requires --run <dir> and existing --lock <layout.lock.json>\n");
        return 4;
    }

    const auto lock_json = sculpt::core::parse_json(read_all(lock_file));
    if (!lock_json || !lock_json->is_object()) {
        std::fprintf(stderr, "Invalid layout.lock.json\n");
        return 4;
    }

    const auto findings_path = run_dir / "findings.json";
    if (!std::filesystem::exists(findings_path)) {
        std::fprintf(stderr, "Missing findings.json in %s\n", run_dir.string().c_str());
        return 4;
    }

    const auto f_json = sculpt::core::parse_json(read_all(findings_path));
    if (!f_json || !f_json->is_object()) {
        std::fprintf(stderr, "Invalid findings.json\n");
        return 4;
    }

    if (const auto* arr = f_json->as_object()->at("findings").as_array()) {
        for (const auto& item : *arr) {
            const auto* fo = item.as_object();
            if (!fo) continue;
            const auto* kind = fo->at("kind").as_string();
            if (kind && *kind == "false_sharing") {
                std::fprintf(stderr, "assert failed: false_sharing finding present\n");
                return 1;
            }
        }
    }

    std::printf("assert PASSED: no unlisted shared lines\n");
    return 0;
}

} // namespace sculpt::cli

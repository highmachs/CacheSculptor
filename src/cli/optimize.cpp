#include "core/json.hpp"
#include "patching/patching.hpp"

#include <cstdio>
#include <cstdlib>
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

int cmd_optimize(const std::vector<std::string>& args) {
    std::filesystem::path run_dir;
    std::uint32_t finding_id = 0;
    std::string planner = "template";

    for (std::size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--run" && i + 1 < args.size()) {
            run_dir = args[++i];
        } else if (args[i] == "--finding" && i + 1 < args.size()) {
            finding_id = static_cast<std::uint32_t>(std::strtoul(args[++i].c_str(), nullptr, 10));
        } else if (args[i] == "--planner" && i + 1 < args.size()) {
            planner = args[++i];
        } else {
            std::fprintf(stderr, "Unknown argument for optimize: %s\n", args[i].c_str());
            return 4;
        }
    }

    if (run_dir.empty() || finding_id == 0) {
        std::fprintf(stderr, "optimize requires --run <dir> --finding <id>\n");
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

    const auto* arr = f_json->as_object()->at("findings").as_array();
    if (!arr) return 4;

    for (const auto& item : *arr) {
        const auto* fo = item.as_object();
        if (!fo) continue;
        if (static_cast<std::uint32_t>(*fo->at("id").as_int()) != finding_id) continue;

        sculpt::analysis::Finding f{};
        f.id = finding_id;
        f.kind = *fo->at("kind").as_string();
        f.struct_name = *fo->at("struct").as_string();
        f.file = *fo->at("file").as_string();
        f.action = *fo->at("action").as_string();
        if (f.action == "refused") return 2;
        if (f.action == "report_only") return 1;

        if (const auto* fields = fo->at("fields").as_array()) {
            for (const auto& fi : *fields) {
                const auto* fobj = fi.as_object();
                if (!fobj) continue;
                sculpt::analysis::FieldStats fs{};
                fs.name = *fobj->at("name").as_string();
                f.fields.push_back(std::move(fs));
            }
        }

        const auto plan = sculpt::patching::plan_from_finding(f, 64);
        if (!plan) {
            std::fprintf(stderr, "Planning failed: %s\n", plan.error().c_str());
            return 1;
        }
        if (!std::filesystem::exists(f.file)) {
            std::fprintf(stderr, "Target source file not found: %s\n", f.file.c_str());
            return 4;
        }
        const auto rewritten = sculpt::patching::rewrite_struct_source(read_all(f.file), *plan);
        if (!rewritten) {
            std::fprintf(stderr, "Rewrite failed: %s\n", rewritten.error().c_str());
            return 1;
        }
        std::printf("%s", rewritten->c_str());
        return 0;
    }

    std::fprintf(stderr, "Finding id %u not found\n", finding_id);
    return 4;
}

} // namespace sculpt::cli

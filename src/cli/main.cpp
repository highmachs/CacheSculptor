#include <cstdio>
#include <string>
#include <vector>

namespace sculpt::cli {
int cmd_doctor(const std::vector<std::string>& args);
int cmd_build(const std::vector<std::string>& args);
int cmd_profile(const std::vector<std::string>& args);
int cmd_analyze(const std::vector<std::string>& args);
int cmd_optimize(const std::vector<std::string>& args);
int cmd_compare(const std::vector<std::string>& args);
int cmd_assert(const std::vector<std::string>& args);
} // namespace sculpt::cli

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "Usage: sculpt <doctor|build|profile|analyze|optimize|compare|assert> [options]\n");
        return 4;
    }

    const std::string subcmd = argv[1];
    std::vector<std::string> args;
    for (int i = 2; i < argc; ++i) {
        args.emplace_back(argv[i]);
    }

    if (subcmd == "doctor") return sculpt::cli::cmd_doctor(args);
    if (subcmd == "build") return sculpt::cli::cmd_build(args);
    if (subcmd == "profile") return sculpt::cli::cmd_profile(args);
    if (subcmd == "analyze") return sculpt::cli::cmd_analyze(args);
    if (subcmd == "optimize") return sculpt::cli::cmd_optimize(args);
    if (subcmd == "compare") return sculpt::cli::cmd_compare(args);
    if (subcmd == "assert") return sculpt::cli::cmd_assert(args);

    std::fprintf(stderr, "Unknown subcommand: %s\n", subcmd.c_str());
    return 4;
}

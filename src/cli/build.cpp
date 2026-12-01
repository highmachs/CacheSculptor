#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace sculpt::cli {

int cmd_build(const std::vector<std::string>& args) {
    std::string preset = "windows-clang23-release";
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--preset" && i + 1 < args.size()) {
            preset = args[++i];
        } else {
            std::fprintf(stderr, "Unknown argument to build: %s\n", args[i].c_str());
            return 4;
        }
    }

    const std::string cfg = "cmake --preset " + preset;
    if (std::system(cfg.c_str()) != 0) {
        std::fprintf(stderr, "CMake configure failed for preset %s\n", preset.c_str());
        return 1;
    }
    const std::string bld = "cmake --build --preset " + preset;
    if (std::system(bld.c_str()) != 0) {
        std::fprintf(stderr, "CMake build failed for preset %s\n", preset.c_str());
        return 1;
    }
    return 0;
}

} // namespace sculpt::cli

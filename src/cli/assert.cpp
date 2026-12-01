#include <cstdio>
#include <string>
#include <vector>

namespace sculpt::cli {
int cmd_assert(const std::vector<std::string>&) {
    std::fprintf(stderr, "assert: not yet wired\n");
    return 1;
}
} // namespace sculpt::cli

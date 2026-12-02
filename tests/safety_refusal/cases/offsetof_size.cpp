#include <cstddef>
#include <cstdint>
struct RefusalTarget {
    std::uint64_t a{0};
    std::uint64_t b{0};
};
static_assert(sizeof(RefusalTarget) == 16);
int main() { return static_cast<int>(offsetof(RefusalTarget, b)); }

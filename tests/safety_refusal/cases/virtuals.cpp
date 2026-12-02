#include <cstdint>
struct RefusalTarget {
    alignas(128) virtual ~RefusalTarget() = default;
    std::uint64_t a{0};
    alignas(128) std::uint64_t b{0};
};
int main() { RefusalTarget t; return static_cast<int>(t.a); }

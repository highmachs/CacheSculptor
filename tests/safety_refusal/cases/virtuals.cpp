#include <cstdint>
struct RefusalTarget {
    virtual ~RefusalTarget() = default;
    std::uint64_t a{0};
    std::uint64_t b{0};
};
int main() { RefusalTarget t; return static_cast<int>(t.a); }

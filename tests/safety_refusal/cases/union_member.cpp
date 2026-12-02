#include <cstdint>
struct RefusalTarget {
    union { std::uint64_t a; double d; };
    std::uint64_t b{0};
};
int main() { RefusalTarget t{}; t.a = 1; return static_cast<int>(t.b); }

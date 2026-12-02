#include <cstdint>
template <typename T>
struct RefusalTarget {
    T a{0};
    T b{0};
};
int main() { RefusalTarget<std::uint64_t> t; return static_cast<int>(t.a); }

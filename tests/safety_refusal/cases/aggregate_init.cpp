#include <cstdint>
struct RefusalTarget {
    std::uint64_t a;
    std::uint64_t b;
};
int main() {
    RefusalTarget t{10, 20};
    return static_cast<int>(t.a - 10);
}

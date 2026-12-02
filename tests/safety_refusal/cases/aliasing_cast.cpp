#include <cstdint>
struct RefusalTarget {
    std::uint64_t a{1};
    std::uint64_t b{2};
};
int main() {
    RefusalTarget t;
    auto* p = reinterpret_cast<std::uint8_t*>(&t);
    return p[0];
}

#include <cstdint>
struct RefusalTarget {
    std::uint32_t flag : 1;
    std::uint32_t rest : 31;
    std::uint64_t b{0};
};
int main() { RefusalTarget t{1, 2, 3}; return static_cast<int>(t.flag); }

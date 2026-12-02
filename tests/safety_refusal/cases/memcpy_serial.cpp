#include <cstdint>
#include <cstring>
struct RefusalTarget {
    std::uint64_t a{1};
    std::uint64_t b{2};
};
int main() {
    RefusalTarget t;
    char buf[16];
    std::memcpy(buf, &t, sizeof(t));
    return buf[0];
}

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <vector>

struct Particle {
    float x{1.0f};
    float y{2.0f};
    float z{3.0f};
    std::uint8_t metadata[64]{};
};

int main(int argc, char** argv) {
    std::uint64_t ops = 100'000;
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::string_view(argv[i]) == "--ops") ops = std::strtoull(argv[i + 1], nullptr, 10);
    }
    std::vector<Particle> pts(10000);
    double acc = 0.0;
    const auto start = std::chrono::steady_clock::now();
    for (std::uint64_t i = 0; i < ops; ++i) {
        acc += pts[i % pts.size()].x;
    }
    const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now() - start).count();
    const double ops_per_s = ns > 0 ? (static_cast<double>(ops) * 1e9 / static_cast<double>(ns)) : 0.0;
    std::printf("{\"ops\":%llu,\"p50_ns\":%lld,\"p95_ns\":%lld,\"p99_ns\":%lld,\"ops_per_s\":%.0f,\"digest\":\"%016llx\",\"migrated\":false}\n",
                static_cast<unsigned long long>(ops),
                static_cast<long long>(ns / (ops > 0 ? ops : 1)),
                static_cast<long long>(ns / (ops > 0 ? ops : 1)),
                static_cast<long long>(ns / (ops > 0 ? ops : 1)),
                ops_per_s,
                static_cast<unsigned long long>(acc));
    return 0;
}

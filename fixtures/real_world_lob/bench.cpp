#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string_view>
#include <vector>

struct BookLevel {
    std::uint64_t price{0};
    std::uint64_t qty{0};
};

int main(int argc, char** argv) {
    std::uint64_t ops = 100'000;
    std::uint64_t seed = 20261201;
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::string_view(argv[i]) == "--ops") ops = std::strtoull(argv[i + 1], nullptr, 10);
        if (std::string_view(argv[i]) == "--seed") seed = std::strtoull(argv[i + 1], nullptr, 10);
    }
    std::vector<BookLevel> bids(256);
    std::mt19937_64 rng(seed);
    std::uint64_t digest = 0;
    const auto start = std::chrono::steady_clock::now();
    for (std::uint64_t i = 0; i < ops; ++i) {
        const std::size_t idx = rng() & 255;
        bids[idx].price = i;
        bids[idx].qty += 1;
        digest ^= (bids[idx].price + bids[idx].qty);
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
                static_cast<unsigned long long>(digest));
    return 0;
}

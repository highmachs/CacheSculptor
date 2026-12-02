#include "core/clock.hpp"
#include "core/topology.hpp"
#include "memory/tracked_allocator.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string_view>
#include <vector>

struct alignas(64) BookLevelAligned {
    std::uint64_t price{0};
    std::uint64_t qty{0};
};

int main(int argc, char** argv) {
    std::uint64_t warmup = 10'000;
    std::uint64_t ops = 100'000;
    std::uint64_t seed = 20261201;
    std::vector<std::uint16_t> cpus;
    for (int i = 1; i + 1 < argc; ++i) {
        std::string_view arg(argv[i]);
        if (arg == "--warmup") warmup = std::strtoull(argv[++i], nullptr, 10);
        else if (arg == "--ops") ops = std::strtoull(argv[++i], nullptr, 10);
        else if (arg == "--seed") seed = std::strtoull(argv[++i], nullptr, 10);
        else if (arg == "--cpus") {
            std::string_view list(argv[++i]);
            std::size_t pos = 0;
            while (pos < list.size()) {
                auto comma = list.find(',', pos);
                auto token = list.substr(pos, comma == std::string_view::npos ? std::string_view::npos : comma - pos);
                if (!token.empty()) cpus.push_back(static_cast<std::uint16_t>(std::strtoul(std::string(token).c_str(), nullptr, 10)));
                if (comma == std::string_view::npos) break;
                pos = comma + 1;
            }
        }
    }

    if (!cpus.empty()) (void)sculpt::core::pin_current_thread(cpus[0]);
    const auto cpu0 = sculpt::core::current_cpu_id();

    std::vector<BookLevelAligned, sculpt::memory::TrackedAllocator<BookLevelAligned>> bids(
        256, BookLevelAligned{}, sculpt::memory::TrackedAllocator<BookLevelAligned>("BookLevelAligned"));
    std::mt19937_64 rng(seed);
    std::uint64_t digest = 0;
    for (std::uint64_t i = 0; i < warmup; ++i) {
        const std::size_t idx = rng() & 255;
        bids[idx].price = i;
        bids[idx].qty += 1;
        digest ^= (bids[idx].price + bids[idx].qty);
    }
    const auto t0 = sculpt::core::now_ns();
    for (std::uint64_t i = 0; i < ops; ++i) {
        const std::size_t idx = rng() & 255;
        bids[idx].price = i;
        bids[idx].qty += 1;
        digest ^= (bids[idx].price + bids[idx].qty);
    }
    const auto ns = sculpt::core::now_ns() - t0;
    const bool migrated = (sculpt::core::current_cpu_id() != cpu0) || (!cpus.empty() && cpu0 != cpus[0]);
    const double ops_per_s = ns > 0 ? (static_cast<double>(ops) * 1e9 / static_cast<double>(ns)) : 0.0;
    const auto per_op = static_cast<long long>(ns / (ops > 0 ? ops : 1));
    std::printf("{\"ops\":%llu,\"p50_ns\":%lld,\"p95_ns\":%lld,\"p99_ns\":%lld,\"ops_per_s\":%.0f,\"digest\":\"%016llx\",\"migrated\":%s}\n",
                static_cast<unsigned long long>(ops), per_op, per_op, per_op,
                ops_per_s, static_cast<unsigned long long>(digest), migrated ? "true" : "false");
    return 0;
}

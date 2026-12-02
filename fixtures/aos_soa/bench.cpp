#include "core/clock.hpp"
#include "core/topology.hpp"
#include "memory/tracked_allocator.hpp"

#include <array>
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

struct ParticleSoA {
    std::vector<float, sculpt::memory::TrackedAllocator<float>> x;
    std::vector<float> y;
    std::vector<float> z;
    std::vector<std::array<std::uint8_t, 64>> metadata;

    explicit ParticleSoA(std::size_t n)
        : x(n, 1.0f, sculpt::memory::TrackedAllocator<float>("ParticleSoA::x")),
          y(n, 2.0f),
          z(n, 3.0f),
          metadata(n) {}
};

int main(int argc, char** argv) {
    std::uint64_t warmup = 10'000;
    std::uint64_t ops = 100'000;
    std::vector<std::uint16_t> cpus;
    for (int i = 1; i + 1 < argc; ++i) {
        std::string_view arg(argv[i]);
        if (arg == "--warmup") warmup = std::strtoull(argv[++i], nullptr, 10);
        else if (arg == "--ops") ops = std::strtoull(argv[++i], nullptr, 10);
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

    constexpr std::size_t kCount = 65536;
    constexpr std::size_t kMask = kCount - 1;
#ifdef SCULPT_SOA
    ParticleSoA pts(kCount);
    const float* px = pts.x.data();
#else
    std::vector<Particle, sculpt::memory::TrackedAllocator<Particle>> pts(
        kCount, Particle{}, sculpt::memory::TrackedAllocator<Particle>("Particle"));
#endif

    double acc = 0.0;
    for (std::uint64_t i = 0; i < warmup; ++i) {
#ifdef SCULPT_SOA
        acc += px[(i * 7) & kMask];
#else
        acc += pts[(i * 7) & kMask].x;
#endif
    }
    const auto t0 = sculpt::core::now_ns();
    for (std::uint64_t i = 0; i < ops; ++i) {
#ifdef SCULPT_SOA
        acc += px[(i * 7) & kMask];
#else
        acc += pts[(i * 7) & kMask].x;
#endif
    }
    const auto ns = sculpt::core::now_ns() - t0;
    const bool migrated = (sculpt::core::current_cpu_id() != cpu0) || (!cpus.empty() && cpu0 != cpus[0]);
    const double ops_per_s = ns > 0 ? (static_cast<double>(ops) * 1e9 / static_cast<double>(ns)) : 0.0;
    const auto per_op = static_cast<long long>(ns / (ops > 0 ? ops : 1));
    std::printf("{\"ops\":%llu,\"p50_ns\":%lld,\"p95_ns\":%lld,\"p99_ns\":%lld,\"ops_per_s\":%.0f,\"digest\":\"%016llx\",\"migrated\":%s}\n",
                static_cast<unsigned long long>(ops), per_op, per_op, per_op,
                ops_per_s, static_cast<unsigned long long>(acc), migrated ? "true" : "false");
    return 0;
}

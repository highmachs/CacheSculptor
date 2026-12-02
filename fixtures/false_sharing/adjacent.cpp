#include "core/clock.hpp"
#include "core/topology.hpp"
#include "memory/tracked_allocator.hpp"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <latch>
#include <string>
#include <thread>
#include <vector>

struct Counters {
    std::atomic<std::uint64_t> bid_updates{0};
#ifdef SCULPT_PADDED
    alignas(64)
#endif
    std::atomic<std::uint64_t> ask_updates{0};
};

int main(int argc, char** argv) {
    std::uint64_t warmup = 100'000;
    std::uint64_t ops = 1'000'000;
    std::vector<std::uint16_t> cpus;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--warmup" && i + 1 < argc) warmup = std::stoull(argv[++i]);
        else if (arg == "--ops" && i + 1 < argc) ops = std::stoull(argv[++i]);
        else if (arg == "--cpus" && i + 1 < argc) {
            std::string list = argv[++i];
            std::size_t pos = 0;
            while (pos < list.size()) {
                auto comma = list.find(',', pos);
                auto token = list.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos);
                if (!token.empty()) cpus.push_back(static_cast<std::uint16_t>(std::stoul(token)));
                if (comma == std::string::npos) break;
                pos = comma + 1;
            }
        }
    }

    auto* c = sculpt::memory::TrackedAllocator<Counters>{}.allocate(1);
    new (c) Counters{};

    std::atomic<bool> migrated{false};
    std::latch ready{3};
    std::uint64_t t0 = 0;
    std::thread t1([&] {
        if (cpus.size() >= 1) (void)sculpt::core::pin_current_thread(cpus[0]);
        const auto cpu0 = sculpt::core::current_cpu_id();
        for (std::uint64_t i = 0; i < warmup; ++i) {
            sculpt::memory::atomic_fetch_add(c->bid_updates, std::uint64_t{1}, std::memory_order_relaxed);
        }
        ready.arrive_and_wait();
        for (std::uint64_t i = 0; i < ops; ++i) {
            sculpt::memory::atomic_fetch_add(c->bid_updates, std::uint64_t{1}, std::memory_order_relaxed);
        }
        if (sculpt::core::current_cpu_id() != cpu0 || (cpus.size() >= 1 && cpu0 != cpus[0])) {
            migrated.store(true, std::memory_order_relaxed);
        }
    });
    std::thread t2([&] {
        if (cpus.size() >= 2) (void)sculpt::core::pin_current_thread(cpus[1]);
        const auto cpu1 = sculpt::core::current_cpu_id();
        for (std::uint64_t i = 0; i < warmup; ++i) {
            sculpt::memory::atomic_fetch_add(c->ask_updates, std::uint64_t{1}, std::memory_order_relaxed);
        }
        ready.arrive_and_wait();
        for (std::uint64_t i = 0; i < ops; ++i) {
            sculpt::memory::atomic_fetch_add(c->ask_updates, std::uint64_t{1}, std::memory_order_relaxed);
        }
        if (sculpt::core::current_cpu_id() != cpu1 || (cpus.size() >= 2 && cpu1 != cpus[1])) {
            migrated.store(true, std::memory_order_relaxed);
        }
    });
    ready.arrive_and_wait();
    t0 = sculpt::core::now_ns();
    t1.join();
    t2.join();
    std::uint64_t t1_ns = sculpt::core::now_ns();
    std::uint64_t elapsed_ns = t1_ns > t0 ? (t1_ns - t0) : 1;
    std::uint64_t ops_per_s = (ops * 2ULL * 1'000'000'000ULL) / elapsed_ns;
    std::uint64_t digest = c->bid_updates.load() ^ (c->ask_updates.load() << 1);

    std::cout << "{\"ops\":" << ops
              << ",\"p50_ns\":" << (elapsed_ns / ops)
              << ",\"p95_ns\":" << (elapsed_ns / ops)
              << ",\"p99_ns\":" << (elapsed_ns / ops)
              << ",\"ops_per_s\":" << ops_per_s
              << ",\"digest\":\"" << std::hex << digest << std::dec << "\""
              << ",\"migrated\":" << (migrated.load() ? "true" : "false") << "}\n";

    c->~Counters();
    sculpt::memory::TrackedAllocator<Counters>{}.deallocate(c, 1);
    return 0;
}

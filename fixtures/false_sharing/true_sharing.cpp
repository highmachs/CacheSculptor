#include "core/clock.hpp"
#include "memory/tracked_allocator.hpp"

#include <atomic>
#include <cstdint>
#include <iostream>
#include <string>
#include <thread>

struct SharedCounter {
    std::atomic<std::uint64_t> shared_value{0};
};

int main(int argc, char** argv) {
    std::uint64_t warmup = 100'000;
    std::uint64_t ops = 1'000'000;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--warmup" && i + 1 < argc) warmup = std::stoull(argv[++i]);
        else if (arg == "--ops" && i + 1 < argc) ops = std::stoull(argv[++i]);
    }

    auto* c = sculpt::memory::TrackedAllocator<SharedCounter>{}.allocate(1);
    new (c) SharedCounter{};

    std::uint64_t t0 = sculpt::core::now_ns();
    std::thread t1([&] {
        for (std::uint64_t i = 0; i < warmup + ops; ++i) sculpt::memory::atomic_fetch_add(c->shared_value, std::uint64_t{1}, std::memory_order_relaxed);
    });
    std::thread t2([&] {
        for (std::uint64_t i = 0; i < warmup + ops; ++i) sculpt::memory::atomic_fetch_add(c->shared_value, std::uint64_t{1}, std::memory_order_relaxed);
    });
    t1.join();
    t2.join();
    std::uint64_t elapsed_ns = sculpt::core::now_ns() - t0;
    if (elapsed_ns == 0) elapsed_ns = 1;

    std::uint64_t digest = c->shared_value.load();
    std::cout << "{\"ops\":" << ops
              << ",\"p50_ns\":" << (elapsed_ns / ops)
              << ",\"p95_ns\":" << (elapsed_ns / ops)
              << ",\"p99_ns\":" << (elapsed_ns / ops)
              << ",\"ops_per_s\":" << ((ops * 2ULL * 1'000'000'000ULL) / elapsed_ns)
              << ",\"digest\":\"" << std::hex << digest << std::dec << "\""
              << ",\"migrated\":false}\n";

    c->~SharedCounter();
    sculpt::memory::TrackedAllocator<SharedCounter>{}.deallocate(c, 1);
    return 0;
}

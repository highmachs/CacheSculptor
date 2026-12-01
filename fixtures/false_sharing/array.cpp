#include "core/clock.hpp"
#include "memory/tracked_allocator.hpp"

#include <atomic>
#include <cstdint>
#include <iostream>
#include <string>
#include <thread>

struct ArraySlot {
#ifdef SCULPT_PADDED
    alignas(64)
#endif
    std::atomic<std::uint64_t> value{0};
};

int main(int argc, char** argv) {
    std::uint64_t warmup = 100'000;
    std::uint64_t ops = 1'000'000;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--warmup" && i + 1 < argc) warmup = std::stoull(argv[++i]);
        else if (arg == "--ops" && i + 1 < argc) ops = std::stoull(argv[++i]);
    }

    auto* slots = sculpt::memory::TrackedAllocator<ArraySlot>{}.allocate(2);
    new (&slots[0]) ArraySlot{};
    new (&slots[1]) ArraySlot{};

    std::uint64_t t0 = sculpt::core::now_ns();
    std::thread t1([&] {
        for (std::uint64_t i = 0; i < warmup + ops; ++i) slots[0].value.fetch_add(1, std::memory_order_relaxed);
    });
    std::thread t2([&] {
        for (std::uint64_t i = 0; i < warmup + ops; ++i) slots[1].value.fetch_add(1, std::memory_order_relaxed);
    });
    t1.join();
    t2.join();
    std::uint64_t elapsed_ns = sculpt::core::now_ns() - t0;
    if (elapsed_ns == 0) elapsed_ns = 1;

    std::uint64_t digest = slots[0].value.load() ^ (slots[1].value.load() << 1);
    std::cout << "{\"ops\":" << ops
              << ",\"p50_ns\":" << (elapsed_ns / ops)
              << ",\"p95_ns\":" << (elapsed_ns / ops)
              << ",\"p99_ns\":" << (elapsed_ns / ops)
              << ",\"ops_per_s\":" << ((ops * 2ULL * 1'000'000'000ULL) / elapsed_ns)
              << ",\"digest\":\"" << std::hex << digest << std::dec << "\""
              << ",\"migrated\":false}\n";

    slots[0].~ArraySlot();
    slots[1].~ArraySlot();
    sculpt::memory::TrackedAllocator<ArraySlot>{}.deallocate(slots, 2);
    return 0;
}

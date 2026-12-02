#include "core/clock.hpp"
#include "core/topology.hpp"
#include "memory/tracked_allocator.hpp"

#include <atomic>
#include <cstdint>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

struct ArraySlot {
#ifdef SCULPT_PADDED
    alignas(64)
#endif
    std::atomic<std::uint64_t> value{0};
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

    auto* slots = sculpt::memory::TrackedAllocator<ArraySlot>{}.allocate(2);
    new (&slots[0]) ArraySlot{};
    new (&slots[1]) ArraySlot{};

    std::atomic<bool> migrated{false};
    std::uint64_t t0 = sculpt::core::now_ns();
    std::thread t1([&] {
        if (cpus.size() >= 1) (void)sculpt::core::pin_current_thread(cpus[0]);
        const auto cpu0 = sculpt::core::current_cpu_id();
        for (std::uint64_t i = 0; i < warmup + ops; ++i) {
            sculpt::memory::atomic_fetch_add(slots[0].value, std::uint64_t{1}, std::memory_order_relaxed);
        }
        if (sculpt::core::current_cpu_id() != cpu0 || (cpus.size() >= 1 && cpu0 != cpus[0])) {
            migrated.store(true, std::memory_order_relaxed);
        }
    });
    std::thread t2([&] {
        if (cpus.size() >= 2) (void)sculpt::core::pin_current_thread(cpus[1]);
        const auto cpu1 = sculpt::core::current_cpu_id();
        for (std::uint64_t i = 0; i < warmup + ops; ++i) {
            sculpt::memory::atomic_fetch_add(slots[1].value, std::uint64_t{1}, std::memory_order_relaxed);
        }
        if (sculpt::core::current_cpu_id() != cpu1 || (cpus.size() >= 2 && cpu1 != cpus[1])) {
            migrated.store(true, std::memory_order_relaxed);
        }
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
              << ",\"migrated\":" << (migrated.load() ? "true" : "false") << "}\n";

    slots[0].~ArraySlot();
    slots[1].~ArraySlot();
    sculpt::memory::TrackedAllocator<ArraySlot>{}.deallocate(slots, 2);
    return 0;
}

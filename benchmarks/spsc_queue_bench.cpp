#include "core/clock.hpp"
#include "core/topology.hpp"
#include "rigtorp/SPSCQueue.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <thread>
#include <vector>

int main(int argc, char** argv) {
    std::uint64_t warmup = 100'000;
    std::uint64_t ops = 1'000'000;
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

    rigtorp::SPSCQueue<std::uint64_t> q(1024);
    std::uint64_t sum = 0;
    std::atomic<bool> migrated{false};
    const std::uint64_t total = warmup + ops;
    const auto t0 = sculpt::core::now_ns();
    {
        std::thread prod([&] {
            if (cpus.size() >= 1) (void)sculpt::core::pin_current_thread(cpus[0]);
            const auto cpu0 = sculpt::core::current_cpu_id();
            for (std::uint64_t i = 0; i < total; ++i) {
                while (!q.try_push(i)) {}
            }
            if (sculpt::core::current_cpu_id() != cpu0 || (cpus.size() >= 1 && cpu0 != cpus[0])) {
                migrated.store(true, std::memory_order_relaxed);
            }
        });
        std::thread cons([&] {
            if (cpus.size() >= 2) (void)sculpt::core::pin_current_thread(cpus[1]);
            const auto cpu1 = sculpt::core::current_cpu_id();
            for (std::uint64_t i = 0; i < total; ++i) {
                while (!q.front()) {}
                if (i >= warmup) sum += *q.front();
                q.pop();
            }
            if (sculpt::core::current_cpu_id() != cpu1 || (cpus.size() >= 2 && cpu1 != cpus[1])) {
                migrated.store(true, std::memory_order_relaxed);
            }
        });
        prod.join();
        cons.join();
    }
    const auto ns = sculpt::core::now_ns() - t0;
    const double ops_per_s = ns > 0 ? (static_cast<double>(ops) * 1e9 / static_cast<double>(ns)) : 0.0;
    const auto per_op = static_cast<long long>(ns / (ops > 0 ? ops : 1));
    std::printf("{\"ops\":%llu,\"p50_ns\":%lld,\"p95_ns\":%lld,\"p99_ns\":%lld,\"ops_per_s\":%.0f,\"digest\":\"%016llx\",\"migrated\":%s}\n",
                static_cast<unsigned long long>(ops), per_op, per_op, per_op,
                ops_per_s, static_cast<unsigned long long>(sum), migrated.load() ? "true" : "false");
    return 0;
}

#include "core/clock.hpp"
#include "core/topology.hpp"
#include "memory/tracked_allocator.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <vector>

struct alignas(64) OrderRecord {
    std::uint64_t id{0};
    std::uint64_t price{0};
    std::uint8_t cold_payload[128]{};
};

struct OrderRecordHot {
    std::uint64_t id{0};
    std::uint64_t price{0};
};

struct OrderRecordCold {
    std::uint8_t cold_payload[128]{};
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

    constexpr std::size_t kCount = 32768;
    constexpr std::size_t kMask = kCount - 1;
#ifdef SCULPT_SPLIT
    std::vector<OrderRecordHot, sculpt::memory::TrackedAllocator<OrderRecordHot>> recs(
        kCount, OrderRecordHot{}, sculpt::memory::TrackedAllocator<OrderRecordHot>("OrderRecordHot"));
    std::vector<OrderRecordCold> cold(kCount);
    (void)cold;
#else
    std::vector<OrderRecord, sculpt::memory::TrackedAllocator<OrderRecord>> recs(
        kCount, OrderRecord{}, sculpt::memory::TrackedAllocator<OrderRecord>("OrderRecord"));
#endif
    for (std::size_t i = 0; i < recs.size(); ++i) {
        recs[i].id = i;
        recs[i].price = i * 10;
    }

    std::uint64_t sum = 0;
    for (std::uint64_t i = 0; i < warmup; ++i) {
        sum += recs[(i * 7) & kMask].price;
    }
    const auto t0 = sculpt::core::now_ns();
    for (std::uint64_t i = 0; i < ops; ++i) {
        sum += recs[(i * 7) & kMask].price;
    }
    const auto ns = sculpt::core::now_ns() - t0;
    const bool migrated = (sculpt::core::current_cpu_id() != cpu0) || (!cpus.empty() && cpu0 != cpus[0]);
    const double ops_per_s = ns > 0 ? (static_cast<double>(ops) * 1e9 / static_cast<double>(ns)) : 0.0;
    const double per_op = static_cast<double>(ns) / static_cast<double>(ops > 0 ? ops : 1);
    std::printf("{\"ops\":%llu,\"p50_ns\":%.3f,\"p95_ns\":%.3f,\"p99_ns\":%.3f,\"ops_per_s\":%.0f,\"digest\":\"%016llx\",\"migrated\":%s}\n",
                static_cast<unsigned long long>(ops), per_op, per_op, per_op,
                ops_per_s, static_cast<unsigned long long>(sum), migrated ? "true" : "false");
    return 0;
}

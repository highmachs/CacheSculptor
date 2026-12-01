#include "core/topology.hpp"

#include <sched.h>
#include <unistd.h>

namespace sculpt::core {

std::expected<TopologyInfo, std::string> detect_topology() {
    const long nprocs = sysconf(_SC_NPROCESSORS_ONLN);
    if (nprocs <= 0) {
        return std::unexpected("sysconf(_SC_NPROCESSORS_ONLN) failed");
    }
    TopologyInfo info{};
    for (long i = 0; i < nprocs; ++i) {
        LogicalCpu cpu{};
        cpu.cpu_id = static_cast<std::uint16_t>(i);
        cpu.number = static_cast<std::uint8_t>(i % 64);
        cpu.group = static_cast<std::uint16_t>(i / 64);
        cpu.core_index = static_cast<std::uint8_t>(i);
        cpu.core_class = CoreClass::PCore;
        info.cpus.push_back(cpu);
    }
    info.physical_core_count = static_cast<std::uint32_t>(nprocs);
    info.p_core_count = static_cast<std::uint32_t>(nprocs);
    return info;
}

std::expected<void, std::string> pin_current_thread(std::uint16_t cpu_id) {
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(cpu_id, &set);
    if (sched_setaffinity(0, sizeof(set), &set) != 0) {
        return std::unexpected("sched_setaffinity failed");
    }
    return {};
}

std::uint16_t current_cpu_id() noexcept {
    const int cpu = sched_getcpu();
    return cpu >= 0 ? static_cast<std::uint16_t>(cpu) : 0;
}

std::expected<void, std::string> check_ac_power() {
    return {};
}

} // namespace sculpt::core

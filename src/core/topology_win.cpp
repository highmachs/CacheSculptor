#include "core/topology.hpp"

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <set>
#include <vector>

namespace sculpt::core {

std::expected<TopologyInfo, std::string> detect_topology() {
    using FnGetSystemCpuSetInfo = BOOL(WINAPI*)(PSYSTEM_CPU_SET_INFORMATION, ULONG, PULONG, HANDLE, ULONG);
    const auto raw_fn = reinterpret_cast<void*>(
        GetProcAddress(GetModuleHandleA("kernel32.dll"), "GetSystemCpuSetInformation"));
    const auto fn = reinterpret_cast<FnGetSystemCpuSetInfo>(raw_fn);
    if (!fn) {
        return std::unexpected("GetSystemCpuSetInformation not exported by kernel32.dll");
    }

    ULONG buffer_size = 0;
    fn(nullptr, 0, &buffer_size, GetCurrentProcess(), 0);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || buffer_size == 0) {
        return std::unexpected("GetSystemCpuSetInformation size query failed");
    }

    std::vector<std::uint8_t> buffer(buffer_size);
    if (!fn(
            reinterpret_cast<PSYSTEM_CPU_SET_INFORMATION>(buffer.data()),
            buffer_size, &buffer_size, GetCurrentProcess(), 0)) {
        return std::unexpected("GetSystemCpuSetInformation data query failed");
    }

    TopologyInfo info{};
    std::uint8_t max_eff = 0;
    std::uint8_t min_eff = 255;

    std::size_t offset = 0;
    while (offset < buffer_size) {
        const auto* entry = reinterpret_cast<const SYSTEM_CPU_SET_INFORMATION*>(buffer.data() + offset);
        if (entry->Type == CpuSetInformation) {
            const auto& cs = entry->CpuSet;
            LogicalCpu cpu{};
            cpu.group = cs.Group;
            cpu.number = cs.LogicalProcessorIndex;
            cpu.cpu_id = static_cast<std::uint16_t>(cs.Group * 64 + cs.LogicalProcessorIndex);
            cpu.core_index = cs.CoreIndex;
            cpu.efficiency_class = cs.EfficiencyClass;
            max_eff = std::max(max_eff, cs.EfficiencyClass);
            min_eff = std::min(min_eff, cs.EfficiencyClass);
            info.cpus.push_back(cpu);
        }
        offset += entry->Size;
    }

    if (info.cpus.empty()) {
        return std::unexpected("No logical CPUs returned by GetSystemCpuSetInformation");
    }

    const bool is_hybrid = (max_eff > min_eff);
    std::set<std::pair<std::uint16_t, std::uint8_t>> p_cores;
    std::set<std::pair<std::uint16_t, std::uint8_t>> e_cores;
    std::set<std::pair<std::uint16_t, std::uint8_t>> all_cores;

    for (auto& cpu : info.cpus) {
        const std::pair<std::uint16_t, std::uint8_t> key{cpu.group, cpu.core_index};
        all_cores.insert(key);
        if (is_hybrid) {
            if (cpu.efficiency_class == max_eff) {
                cpu.core_class = CoreClass::PCore;
                p_cores.insert(key);
            } else {
                cpu.core_class = CoreClass::ECore;
                e_cores.insert(key);
            }
        } else {
            cpu.core_class = CoreClass::PCore;
            p_cores.insert(key);
        }
    }

    info.physical_core_count = static_cast<std::uint32_t>(all_cores.size());
    info.p_core_count = static_cast<std::uint32_t>(p_cores.size());
    info.e_core_count = static_cast<std::uint32_t>(e_cores.size());
    return info;
}

std::expected<void, std::string> pin_current_thread(std::uint16_t cpu_id) {
    const std::uint16_t group = cpu_id / 64;
    const std::uint8_t number = static_cast<std::uint8_t>(cpu_id % 64);

    GROUP_AFFINITY ga{};
    ga.Group = group;
    ga.Mask = (KAFFINITY{1} << number);

    if (!SetThreadGroupAffinity(GetCurrentThread(), &ga, nullptr)) {
        return std::unexpected("SetThreadGroupAffinity failed for cpu_id " + std::to_string(cpu_id));
    }
    return {};
}

std::uint16_t current_cpu_id() noexcept {
    PROCESSOR_NUMBER pn{};
    GetCurrentProcessorNumberEx(&pn);
    return static_cast<std::uint16_t>(pn.Group * 64 + pn.Number);
}

std::expected<void, std::string> check_ac_power() {
    SYSTEM_POWER_STATUS sps{};
    if (!GetSystemPowerStatus(&sps)) {
        return std::unexpected("GetSystemPowerStatus failed");
    }
    if (sps.ACLineStatus != 1) {
        return std::unexpected("System is not on AC power (ACLineStatus != 1)");
    }
    return {};
}

} // namespace sculpt::core

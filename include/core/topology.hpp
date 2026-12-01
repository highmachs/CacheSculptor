#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <vector>

namespace sculpt::core {

enum class CoreClass : std::uint8_t {
    Unknown = 0,
    PCore   = 1,
    ECore   = 2
};

struct LogicalCpu {
    std::uint16_t cpu_id{0}; // group * 64 + number
    std::uint16_t group{0};
    std::uint8_t  number{0};
    std::uint8_t  core_index{0};
    std::uint8_t  efficiency_class{0};
    CoreClass     core_class{CoreClass::Unknown};
};

struct TopologyInfo {
    std::vector<LogicalCpu> cpus;
    std::uint32_t p_core_count{0};
    std::uint32_t e_core_count{0};
    std::uint32_t physical_core_count{0};
};

std::expected<TopologyInfo, std::string> detect_topology();
std::expected<void, std::string> pin_current_thread(std::uint16_t cpu_id);
std::uint16_t current_cpu_id() noexcept;
std::expected<void, std::string> check_ac_power();

} // namespace sculpt::core

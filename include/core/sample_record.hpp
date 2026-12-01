#pragma once

#include <cstdint>
#include <cstring>
#include <type_traits>

namespace sculpt::core {

enum class EventKind : std::uint16_t {
    HW_HITM_LOCAL = 1,
    HW_HITM_REMOTE = 2,
    HW_LLC_MISS = 3,
    HW_L1D_MISS = 4,
    SW_WRITE_WRITE_CONTENTION = 5,
    SW_READ_WRITE_CONTENTION = 6,
    SW_LOAD = 7,
    SW_STORE = 8
};

struct alignas(64) FileHeader {
    char          magic[8];         // "SCLPSMP1", no terminator
    std::uint32_t version;          // 1
    std::uint32_t record_size;      // 64
    std::uint64_t record_count;
    std::uint64_t dropped_count;    // above 0 means exit 4
    std::uint64_t ticks_per_second; // QueryPerformanceFrequency
    std::uint8_t  pad[24];          // zero
};
static_assert(sizeof(FileHeader) == 64);
static_assert(std::has_unique_object_representations_v<FileHeader>);

inline FileHeader make_file_header(std::uint64_t record_count,
                                    std::uint64_t dropped_count,
                                    std::uint64_t ticks_per_second) noexcept {
    FileHeader h{};
    std::memcpy(h.magic, "SCLPSMP1", 8);
    h.version = 1;
    h.record_size = 64;
    h.record_count = record_count;
    h.dropped_count = dropped_count;
    h.ticks_per_second = ticks_per_second;
    return h;
}

struct alignas(64) Sample {
    std::uint64_t instruction_pointer;
    std::uint64_t data_address;
    std::uint64_t timestamp_ns;
    std::uint64_t weight;
    std::uint32_t pid;
    std::uint32_t tid;
    std::uint16_t cpu_id;
    std::uint8_t  core_class;   // 0 unknown, 1 P core, 2 E core
    std::uint8_t  access_size;
    EventKind     event_kind;   // underlying type uint16_t
    std::uint16_t pad[9];
};
static_assert(sizeof(Sample) == 64);
static_assert(std::has_unique_object_representations_v<Sample>);

} // namespace sculpt::core

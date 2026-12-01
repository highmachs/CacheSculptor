#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace sculpt::memory {

struct FieldLayout {
    std::string name;
    std::size_t offset{0};
    std::size_t size{0};
    std::size_t cache_line() const noexcept { return offset / 64; }
};

struct StructLayout {
    std::string name;
    std::size_t size{0};
    std::size_t align{0};
    std::string file;
    std::uint32_t line{0};
    std::vector<FieldLayout> fields;

    // Safety / refusal flags
    bool is_template{false};
    bool is_standard_layout{true};
    bool has_virtual{false};
    bool has_union{false};
    bool has_bitfield{false};
};

} // namespace sculpt::memory

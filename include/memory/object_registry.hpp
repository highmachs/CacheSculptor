#pragma once

#include "memory/layout_metadata.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace sculpt::memory {

struct ObjectInstance {
    std::uint64_t alloc_id{0};
    std::string type_name;
    std::uint64_t base{0};
    std::uint64_t size{0};
    std::uint64_t birth_ns{0};
    std::optional<std::uint64_t> death_ns;
};

struct AttributionResult {
    std::uint64_t alloc_id{0};
    std::string type_name;
    std::uint64_t element_index{0};
    std::size_t field_offset{0};
    std::string field_name;
    std::size_t cache_line{0};
};

class ObjectRegistry {
public:
    void add_instance(ObjectInstance inst);

    std::optional<ObjectInstance> lookup(std::uint64_t addr, std::uint64_t timestamp_ns) const;

    std::optional<AttributionResult> attribute(
        std::uint64_t addr,
        std::uint64_t timestamp_ns,
        const StructLayout& layout) const;

    const std::vector<ObjectInstance>& instances() const noexcept { return instances_; }

private:
    std::vector<ObjectInstance> instances_;
};

} // namespace sculpt::memory

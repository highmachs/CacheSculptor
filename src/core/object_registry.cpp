#include "memory/object_registry.hpp"

namespace sculpt::memory {

void ObjectRegistry::add_instance(ObjectInstance inst) {
    instances_.push_back(std::move(inst));
}

std::optional<ObjectInstance> ObjectRegistry::lookup(std::uint64_t addr, std::uint64_t timestamp_ns) const {
    for (const auto& inst : instances_) {
        if (addr >= inst.base && addr < inst.base + inst.size) {
            if (timestamp_ns >= inst.birth_ns && (!inst.death_ns.has_value() || timestamp_ns <= *inst.death_ns)) {
                return inst;
            }
        }
    }
    return std::nullopt;
}

std::optional<AttributionResult> ObjectRegistry::attribute(
    std::uint64_t addr,
    std::uint64_t timestamp_ns,
    const StructLayout& layout) const {
    if (layout.size == 0) return std::nullopt;
    const auto inst = lookup(addr, timestamp_ns);
    if (!inst) return std::nullopt;

    const std::uint64_t rel = addr - inst->base;
    const std::uint64_t elem_idx = rel / layout.size;
    const std::size_t field_off = static_cast<std::size_t>(rel % layout.size);

    for (const auto& f : layout.fields) {
        if (field_off >= f.offset && field_off < f.offset + f.size) {
            return AttributionResult{
                inst->alloc_id,
                inst->type_name,
                elem_idx,
                field_off,
                f.name,
                field_off / 64
            };
        }
    }
    return std::nullopt;
}

} // namespace sculpt::memory

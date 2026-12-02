#include "memory/object_registry.hpp"
#include "memory/tracked_allocator.hpp"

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

TraceRegistry& TraceRegistry::instance() noexcept {
    static TraceRegistry reg;
    return reg;
}

std::uint64_t TraceRegistry::record_birth(const char* type_name, const void* ptr, std::size_t size) noexcept {
    const std::uint64_t id = next_alloc_id_.fetch_add(1, std::memory_order_relaxed);
    const std::uint64_t ts = sculpt::core::now_ns();
    std::lock_guard<std::mutex> lock(mu_);
    events_.push_back(AllocationEvent{
        id,
        type_name ? std::string(type_name) : std::string("unknown"),
        reinterpret_cast<std::uint64_t>(ptr),
        static_cast<std::uint64_t>(size),
        ts,
        0
    });
    return id;
}

void TraceRegistry::record_death(std::uint64_t alloc_id) noexcept {
    const std::uint64_t ts = sculpt::core::now_ns();
    std::lock_guard<std::mutex> lock(mu_);
    for (auto it = events_.rbegin(); it != events_.rend(); ++it) {
        if (it->alloc_id == alloc_id) {
            it->death_ns = ts;
            return;
        }
    }
}

std::vector<AllocationEvent> TraceRegistry::drain_events() {
    std::lock_guard<std::mutex> lock(mu_);
    std::vector<AllocationEvent> out;
    out.swap(events_);
    return out;
}

std::vector<AllocationEvent> TraceRegistry::snapshot_events() const {
    std::lock_guard<std::mutex> lock(mu_);
    return events_;
}

bool TraceRegistry::is_tracked(std::uint64_t addr) const noexcept {
    std::lock_guard<std::mutex> lock(mu_);
    for (const auto& ev : events_) {
        if (ev.death_ns == 0 && addr >= ev.base && addr < ev.base + ev.size) {
            return true;
        }
    }
    return false;
}

void TraceRegistry::record_drop() noexcept {
    dropped_count_.fetch_add(1, std::memory_order_relaxed);
}

std::uint64_t TraceRegistry::dropped_count() const noexcept {
    return dropped_count_.load(std::memory_order_relaxed);
}

void TraceRegistry::reset() {
    std::lock_guard<std::mutex> lock(mu_);
    events_.clear();
    dropped_count_.store(0, std::memory_order_relaxed);
    next_alloc_id_.store(1, std::memory_order_relaxed);
}

} // namespace sculpt::memory

#pragma once

#include "core/clock.hpp"
#include "core/sample_record.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <vector>

namespace sculpt::memory {

struct AllocationEvent {
    std::uint64_t alloc_id{0};
    std::string   type_name;
    std::uint64_t base{0};
    std::uint64_t size{0};
    std::uint64_t birth_ns{0};
    std::uint64_t death_ns{0}; // 0 if still live
};

class TraceRegistry {
public:
    static constexpr std::size_t kDefaultThreadBufferCapacity = 1'048'576;

    static TraceRegistry& instance() noexcept;

    std::uint64_t record_birth(const char* type_name, const void* ptr, std::size_t size) noexcept;
    void record_death(std::uint64_t alloc_id) noexcept;
    std::vector<AllocationEvent> drain_events();
    std::vector<AllocationEvent> snapshot_events() const;
    bool is_tracked(std::uint64_t addr) const noexcept;
    void record_drop() noexcept;
    std::uint64_t dropped_count() const noexcept;
    void reset();

private:
    TraceRegistry() = default;
    mutable std::mutex mu_;
    std::vector<AllocationEvent> events_;
    std::atomic<std::uint64_t> next_alloc_id_{1};
    std::atomic<std::uint64_t> dropped_count_{0};
};

template <typename T>
class TrackedAllocator {
public:
    using value_type = T;

    explicit TrackedAllocator(const char* type_name = nullptr) noexcept
        : type_name_(type_name ? type_name : typeid(T).name()) {}

    template <typename U>
    TrackedAllocator(const TrackedAllocator<U>& other) noexcept
        : type_name_(other.type_name()) {}

    T* allocate(std::size_t n) {
        if (n > std::size_t(-1) / sizeof(T)) {
            throw std::bad_array_new_length();
        }
        const std::size_t bytes = n * sizeof(T);
        void* p = ::operator new(bytes, std::align_val_t{alignof(T)});
        const std::uint64_t id = TraceRegistry::instance().record_birth(type_name_, p, bytes);
        {
            std::lock_guard<std::mutex> lock(id_mu());
            id_map().emplace_back(reinterpret_cast<std::uint64_t>(p), id);
        }
        return static_cast<T*>(p);
    }

    void deallocate(T* p, std::size_t) noexcept {
        if (!p) return;
        std::uint64_t id = 0;
        {
            std::lock_guard<std::mutex> lock(id_mu());
            auto& m = id_map();
            const auto addr = reinterpret_cast<std::uint64_t>(p);
            for (auto it = m.rbegin(); it != m.rend(); ++it) {
                if (it->first == addr) {
                    id = it->second;
                    m.erase(std::next(it).base());
                    break;
                }
            }
        }
        if (id != 0) {
            TraceRegistry::instance().record_death(id);
        }
        ::operator delete(p, std::align_val_t{alignof(T)});
    }

    const char* type_name() const noexcept { return type_name_; }

    template <typename U>
    bool operator==(const TrackedAllocator<U>&) const noexcept { return true; }

private:
    const char* type_name_;

    static std::mutex& id_mu() noexcept {
        static std::mutex m;
        return m;
    }
    static std::vector<std::pair<std::uint64_t, std::uint64_t>>& id_map() noexcept {
        static std::vector<std::pair<std::uint64_t, std::uint64_t>> v;
        return v;
    }
};

template <typename T>
class TrackStackObject {
public:
    explicit TrackStackObject(const T& obj, const char* type_name = nullptr) noexcept
        : alloc_id_(TraceRegistry::instance().record_birth(
              type_name ? type_name : typeid(T).name(), &obj, sizeof(T))) {}

    ~TrackStackObject() {
        TraceRegistry::instance().record_death(alloc_id_);
    }

    TrackStackObject(const TrackStackObject&) = delete;
    TrackStackObject& operator=(const TrackStackObject&) = delete;

private:
    std::uint64_t alloc_id_;
};

#ifdef SCULPT_TRACE_ENABLED
extern "C" {
void __sanitizer_cov_load1(std::uint8_t*);
void __sanitizer_cov_load2(std::uint16_t*);
void __sanitizer_cov_load4(std::uint32_t*);
void __sanitizer_cov_load8(std::uint64_t*);
void __sanitizer_cov_store1(std::uint8_t*);
void __sanitizer_cov_store2(std::uint16_t*);
void __sanitizer_cov_store4(std::uint32_t*);
void __sanitizer_cov_store8(std::uint64_t*);
}
#endif

template <typename T>
inline T atomic_fetch_add(std::atomic<T>& a, T delta, std::memory_order order = std::memory_order_seq_cst) noexcept {
#ifdef SCULPT_TRACE_ENABLED
    if constexpr (sizeof(T) == 8) {
        __sanitizer_cov_load8(reinterpret_cast<std::uint64_t*>(&a));
        __sanitizer_cov_store8(reinterpret_cast<std::uint64_t*>(&a));
    } else if constexpr (sizeof(T) == 4) {
        __sanitizer_cov_load4(reinterpret_cast<std::uint32_t*>(&a));
        __sanitizer_cov_store4(reinterpret_cast<std::uint32_t*>(&a));
    } else if constexpr (sizeof(T) == 2) {
        __sanitizer_cov_load2(reinterpret_cast<std::uint16_t*>(&a));
        __sanitizer_cov_store2(reinterpret_cast<std::uint16_t*>(&a));
    } else if constexpr (sizeof(T) == 1) {
        __sanitizer_cov_load1(reinterpret_cast<std::uint8_t*>(&a));
        __sanitizer_cov_store1(reinterpret_cast<std::uint8_t*>(&a));
    }
#endif
    return a.fetch_add(delta, order);
}

} // namespace sculpt::memory

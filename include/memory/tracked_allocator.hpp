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

    static TraceRegistry& instance() noexcept {
        static TraceRegistry reg;
        return reg;
    }

    std::uint64_t record_birth(const char* type_name, const void* ptr, std::size_t size) noexcept {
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

    void record_death(std::uint64_t alloc_id) noexcept {
        const std::uint64_t ts = sculpt::core::now_ns();
        std::lock_guard<std::mutex> lock(mu_);
        for (auto it = events_.rbegin(); it != events_.rend(); ++it) {
            if (it->alloc_id == alloc_id) {
                it->death_ns = ts;
                return;
            }
        }
    }

    std::vector<AllocationEvent> drain_events() {
        std::lock_guard<std::mutex> lock(mu_);
        std::vector<AllocationEvent> out;
        out.swap(events_);
        return out;
    }

    std::vector<AllocationEvent> snapshot_events() const {
        std::lock_guard<std::mutex> lock(mu_);
        return events_;
    }

    void record_drop() noexcept {
        dropped_count_.fetch_add(1, std::memory_order_relaxed);
    }

    std::uint64_t dropped_count() const noexcept {
        return dropped_count_.load(std::memory_order_relaxed);
    }

    void reset() {
        std::lock_guard<std::mutex> lock(mu_);
        events_.clear();
        dropped_count_.store(0, std::memory_order_relaxed);
        next_alloc_id_.store(1, std::memory_order_relaxed);
    }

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

} // namespace sculpt::memory

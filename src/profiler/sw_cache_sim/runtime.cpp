#include "core/clock.hpp"
#include "core/json.hpp"
#include "core/sample_record.hpp"
#include "core/topology.hpp"
#include "memory/tracked_allocator.hpp"
#include "profiler/backend.hpp"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <intrin.h>
#else
#include <unistd.h>
#endif

namespace sculpt::profiler::sw {

namespace {

constexpr std::size_t kThreadBufCap = 1'048'576;

struct ThreadBuffer {
    std::vector<sculpt::core::Sample> samples;
    std::uint32_t tid{0};

    ThreadBuffer() {
        samples.reserve(4096);
#ifdef _WIN32
        tid = static_cast<std::uint32_t>(GetCurrentThreadId());
#else
        tid = static_cast<std::uint32_t>(
            std::hash<std::thread::id>{}(std::this_thread::get_id()));
#endif
    }
};

std::mutex g_buffers_mu;
std::vector<ThreadBuffer*> g_all_buffers;
std::vector<sculpt::core::Sample> g_orphaned_samples;

ThreadBuffer& get_thread_buffer() {
    thread_local struct Holder {
        ThreadBuffer buf;
        Holder() {
            std::lock_guard<std::mutex> lock(g_buffers_mu);
            g_all_buffers.push_back(&buf);
        }
        ~Holder() {
            std::lock_guard<std::mutex> lock(g_buffers_mu);
            std::erase(g_all_buffers, &buf);
            if (!buf.samples.empty()) {
                g_orphaned_samples.insert(
                    g_orphaned_samples.end(),
                    std::make_move_iterator(buf.samples.begin()),
                    std::make_move_iterator(buf.samples.end()));
            }
        }
    } holder;
    return holder.buf;
}

std::uint32_t current_pid() noexcept {
#ifdef _WIN32
    return static_cast<std::uint32_t>(GetCurrentProcessId());
#else
    return static_cast<std::uint32_t>(getpid());
#endif
}

bool is_address_tracked(std::uint64_t addr) noexcept {
    return sculpt::memory::TraceRegistry::instance().is_tracked(addr);
}

} // namespace

void record_access(std::uint64_t addr, std::uint8_t size, bool is_write, std::uint64_t ip) noexcept {
    thread_local bool in_tracer = false;
    if (in_tracer) {
        return;
    }
    in_tracer = true;
    struct Guard {
        bool& flag;
        ~Guard() { flag = false; }
    } guard{in_tracer};

    if (!is_address_tracked(addr)) {
        return;
    }
    auto& tb = get_thread_buffer();
    if (tb.samples.size() >= kThreadBufCap) {
        sculpt::memory::TraceRegistry::instance().record_drop();
        return;
    }

    sculpt::core::Sample s{};
    s.instruction_pointer = ip;
    s.data_address = addr;
    s.timestamp_ns = sculpt::core::now_ns();
    s.weight = 1;
    s.pid = current_pid();
    s.tid = tb.tid;
    s.cpu_id = sculpt::core::current_cpu_id();
    s.core_class = 0;
    s.access_size = size;
    s.event_kind = is_write ? sculpt::core::EventKind::SW_STORE
                            : sculpt::core::EventKind::SW_LOAD;
    tb.samples.push_back(s);
}

std::expected<std::uint64_t, std::string> flush_trace(
    const std::filesystem::path& samples_path,
    const std::filesystem::path& objects_path) {
    std::vector<sculpt::core::Sample> all_samples;
    {
        std::lock_guard<std::mutex> lock(g_buffers_mu);
        if (!g_orphaned_samples.empty()) {
            all_samples.insert(
                all_samples.end(),
                std::make_move_iterator(g_orphaned_samples.begin()),
                std::make_move_iterator(g_orphaned_samples.end()));
            g_orphaned_samples.clear();
        }
        for (auto* tb : g_all_buffers) {
            all_samples.insert(all_samples.end(), tb->samples.begin(), tb->samples.end());
            tb->samples.clear();
        }
    }

    std::stable_sort(all_samples.begin(), all_samples.end(),
                     [](const sculpt::core::Sample& a, const sculpt::core::Sample& b) {
                         return a.timestamp_ns < b.timestamp_ns;
                     });

    const std::uint64_t dropped = sculpt::memory::TraceRegistry::instance().dropped_count();
    const auto hdr = sculpt::core::make_file_header(
        all_samples.size(), dropped, sculpt::core::clock_frequency_hz());

    {
        std::ofstream ofs(samples_path, std::ios::binary | std::ios::trunc);
        if (!ofs) {
            return std::unexpected("Failed to open samples file for writing: " + samples_path.string());
        }
        ofs.write(reinterpret_cast<const char*>(&hdr), sizeof(hdr));
        if (!all_samples.empty()) {
            ofs.write(reinterpret_cast<const char*>(all_samples.data()),
                      static_cast<std::streamsize>(all_samples.size() * sizeof(sculpt::core::Sample)));
        }
        if (!ofs) {
            return std::unexpected("Failed to write samples file");
        }
    }

    const auto events = sculpt::memory::TraceRegistry::instance().snapshot_events();
    sculpt::core::JsonArray arr;
    for (const auto& ev : events) {
        sculpt::core::JsonObject obj;
        obj["alloc_id"] = static_cast<std::int64_t>(ev.alloc_id);
        obj["type"] = ev.type_name;
        std::ostringstream hex;
        hex << "0x" << std::hex << ev.base;
        obj["base"] = hex.str();
        obj["size"] = static_cast<std::int64_t>(ev.size);
        obj["birth_ns"] = static_cast<std::int64_t>(ev.birth_ns);
        if (ev.death_ns == 0) {
            obj["death_ns"] = nullptr;
        } else {
            obj["death_ns"] = static_cast<std::int64_t>(ev.death_ns);
        }
        arr.emplace_back(std::move(obj));
    }

    sculpt::core::JsonObject root;
    root["schema_version"] = 1;
    root["objects"] = std::move(arr);

    std::ofstream oofs(objects_path, std::ios::trunc);
    if (!oofs) {
        return std::unexpected("Failed to open objects.json for writing");
    }
    oofs << sculpt::core::dump_json(sculpt::core::JsonValue(std::move(root)), 2) << "\n";

    return all_samples.size();
}

namespace {
struct AutoTraceFlusher {
    AutoTraceFlusher() {
        (void)sculpt::memory::TraceRegistry::instance();
    }
    ~AutoTraceFlusher() {
        const char* trace_out = std::getenv("SCULPT_TRACE_OUT");
        if (!trace_out || !*trace_out) {
            return;
        }
        const char* obj_out = std::getenv("SCULPT_OBJECTS_OUT");
        std::filesystem::path samples_p(trace_out);
        std::filesystem::path objects_p = (obj_out && *obj_out)
            ? std::filesystem::path(obj_out)
            : (samples_p.parent_path() / "objects.json");
        (void)flush_trace(samples_p, objects_p);
    }
};
AutoTraceFlusher g_auto_trace_flusher;
} // namespace

} // namespace sculpt::profiler::sw

extern "C" {

static inline std::uint64_t caller_ip() noexcept {
#ifdef _MSC_VER
    return reinterpret_cast<std::uint64_t>(_ReturnAddress());
#else
    return reinterpret_cast<std::uint64_t>(__builtin_return_address(0));
#endif
}

void __sanitizer_cov_trace_pc_guard_init(std::uint32_t*, std::uint32_t*) {}
void __sanitizer_cov_trace_pc_guard(std::uint32_t*) {}

void __sanitizer_cov_load1(std::uint8_t* addr) {
    sculpt::profiler::sw::record_access(reinterpret_cast<std::uint64_t>(addr), 1, false, caller_ip());
}
void __sanitizer_cov_load2(std::uint16_t* addr) {
    sculpt::profiler::sw::record_access(reinterpret_cast<std::uint64_t>(addr), 2, false, caller_ip());
}
void __sanitizer_cov_load4(std::uint32_t* addr) {
    sculpt::profiler::sw::record_access(reinterpret_cast<std::uint64_t>(addr), 4, false, caller_ip());
}
void __sanitizer_cov_load8(std::uint64_t* addr) {
    sculpt::profiler::sw::record_access(reinterpret_cast<std::uint64_t>(addr), 8, false, caller_ip());
}
void __sanitizer_cov_load16(void* addr) {
    sculpt::profiler::sw::record_access(reinterpret_cast<std::uint64_t>(addr), 16, false, caller_ip());
}

void __sanitizer_cov_store1(std::uint8_t* addr) {
    sculpt::profiler::sw::record_access(reinterpret_cast<std::uint64_t>(addr), 1, true, caller_ip());
}
void __sanitizer_cov_store2(std::uint16_t* addr) {
    sculpt::profiler::sw::record_access(reinterpret_cast<std::uint64_t>(addr), 2, true, caller_ip());
}
void __sanitizer_cov_store4(std::uint32_t* addr) {
    sculpt::profiler::sw::record_access(reinterpret_cast<std::uint64_t>(addr), 4, true, caller_ip());
}
void __sanitizer_cov_store8(std::uint64_t* addr) {
    sculpt::profiler::sw::record_access(reinterpret_cast<std::uint64_t>(addr), 8, true, caller_ip());
}
void __sanitizer_cov_store16(void* addr) {
    sculpt::profiler::sw::record_access(reinterpret_cast<std::uint64_t>(addr), 16, true, caller_ip());
}

} // extern "C"

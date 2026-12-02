#include "memory/tracked_allocator.hpp"
#include "profiler/backend.hpp"
#include "core/sample_record.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <thread>

namespace sculpt::profiler::sw {
std::expected<std::uint64_t, std::string> flush_trace(
    const std::filesystem::path& samples_path,
    const std::filesystem::path& objects_path);
}

extern "C" {
void __sanitizer_cov_load8(std::uint64_t* addr);
void __sanitizer_cov_store8(std::uint64_t* addr);
}

#define SCULPT_CHECK(cond)                                                     \
    do {                                                                       \
        if (!(cond)) {                                                         \
            std::fprintf(stderr, "CHECK FAILED: %s (%s:%d)\n", #cond,          \
                         __FILE__, __LINE__);                                  \
            std::abort();                                                      \
        }                                                                      \
    } while (0)

struct TestPair {
    std::uint64_t a{0};
    std::uint64_t b{0};
};

int main() {
    // 1. TrackedAllocator cross-thread free test
    {
        sculpt::memory::TrackedAllocator<TestPair> alloc;
        TestPair* ptr = alloc.allocate(1);
        new (ptr) TestPair{1, 2};
        std::thread t([ptr, &alloc] {
            __sanitizer_cov_load8(&ptr->a);
            __sanitizer_cov_store8(&ptr->b);
            ptr->~TestPair();
            alloc.deallocate(ptr, 1);
        });
        t.join();
    }

    // 2. TrackStackObject test
    {
        TestPair tp{};
        sculpt::memory::TrackStackObject<TestPair> stack_obj(tp, "TestPair");
        __sanitizer_cov_store8(&tp.a);
        __sanitizer_cov_load8(&tp.b);
    }

    SCULPT_CHECK(sculpt::memory::TraceRegistry::instance().dropped_count() == 0);

    const auto tmp_dir = std::filesystem::temp_directory_path() / "sculpt_mvp_test";
    std::filesystem::create_directories(tmp_dir);
    const auto samples_path = tmp_dir / "samples.bin";
    const auto objects_path = tmp_dir / "objects.json";

    const auto flushed = sculpt::profiler::sw::flush_trace(samples_path, objects_path);
    SCULPT_CHECK(flushed.has_value());
    SCULPT_CHECK(*flushed >= 2);
    SCULPT_CHECK(std::filesystem::exists(samples_path));
    SCULPT_CHECK(std::filesystem::exists(objects_path));

    // 3. Backend selection & probe test
    auto sw_b = sculpt::profiler::select_backend("sw");
    SCULPT_CHECK(sw_b.has_value());
    SCULPT_CHECK((*sw_b)->probe().available);

    auto bad_b = sculpt::profiler::select_backend("nonexistent");
    SCULPT_CHECK(!bad_b.has_value());
    SCULPT_CHECK(bad_b.error().exit_code == 4);

    std::filesystem::remove_all(tmp_dir);
    std::printf("mvp_test PASSED\n");
    return 0;
}

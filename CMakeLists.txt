cmake_minimum_required(VERSION 4.1)
project(CacheSculptor VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(SCULPT_ASAN "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(SCULPT_TRACE "Enable SanitizerCoverage load/store tracing on target fixtures" OFF)

if(MSVC)
    add_compile_options(/W4 /WX /permissive- /Zc:__cplusplus)
else()
    add_compile_options(-Wall -Wextra -Wpedantic -Werror -Wno-maybe-uninitialized)
endif()

if(SCULPT_ASAN)
    if(MSVC)
        add_compile_options(/fsanitize=address)
    else()
        add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
        add_link_options(-fsanitize=address,undefined)
    endif()
endif()

include(CTest)
enable_testing()

# Core library
add_library(sculpt_core STATIC
    src/core/json.cpp
    src/core/object_registry.cpp
    $<$<PLATFORM_ID:Windows>:src/core/topology_win.cpp>
    $<$<NOT:$<PLATFORM_ID:Windows>>:src/core/topology_linux.cpp>
)
target_include_directories(sculpt_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
if(WIN32)
    target_link_libraries(sculpt_core PUBLIC kernel32)
endif()

# Profiler library
add_library(sculpt_profiler STATIC
    src/profiler/select.cpp
    src/profiler/sw_cache_sim/runtime.cpp
    src/profiler/win_vtune/adapter.cpp
)
target_link_libraries(sculpt_profiler PUBLIC sculpt_core)

# Analysis library
add_library(sculpt_analysis STATIC
    src/analysis/false_sharing.cpp
    src/analysis/hot_cold.cpp
    src/analysis/aos_soa.cpp
)
target_link_libraries(sculpt_analysis PUBLIC sculpt_core)

# Validation library
add_library(sculpt_validation STATIC
    src/validation/stats.cpp
    $<$<PLATFORM_ID:Windows>:src/validation/sandbox_win.cpp>
)
target_link_libraries(sculpt_validation PUBLIC sculpt_core)

# CLI executable
add_executable(sculpt
    src/cli/main.cpp
    src/cli/doctor.cpp
    src/cli/build.cpp
    src/cli/profile.cpp
    src/cli/analyze.cpp
    src/cli/optimize.cpp
    src/cli/compare.cpp
    src/cli/assert.cpp
)
target_link_libraries(sculpt PRIVATE sculpt_validation sculpt_patching sculpt_analysis sculpt_profiler sculpt_core)

# Unit tests
add_executable(sculpt_unit_tests
    tests/unit/sample_record_test.cpp
)
target_link_libraries(sculpt_unit_tests PRIVATE sculpt_core)
add_test(NAME sample_record_test COMMAND sculpt_unit_tests)

add_executable(sculpt_mvp_tests
    tests/unit/mvp_test.cpp
)
target_link_libraries(sculpt_mvp_tests PRIVATE sculpt_profiler sculpt_core)
add_test(NAME mvp_test COMMAND sculpt_mvp_tests)

# False sharing fixtures
foreach(fixture adjacent plain array true_sharing)
    add_executable(fs_${fixture} fixtures/false_sharing/${fixture}.cpp)
    target_link_libraries(fs_${fixture} PRIVATE sculpt_profiler sculpt_core)
    add_test(NAME fs_${fixture} COMMAND fs_${fixture} --warmup 1000 --ops 10000)
endforeach()

add_executable(fs_adjacent_padded fixtures/false_sharing/adjacent.cpp)
target_compile_definitions(fs_adjacent_padded PRIVATE SCULPT_PADDED=1)
target_link_libraries(fs_adjacent_padded PRIVATE sculpt_profiler sculpt_core)

# V1 Unit Tests
add_executable(sculpt_v1_tests tests/unit/v1_test.cpp)
target_link_libraries(sculpt_v1_tests PRIVATE sculpt_analysis sculpt_core)
add_test(NAME v1_test COMMAND sculpt_v1_tests)

add_executable(sculpt_attribution_tests
    tests/attribution/attribution_test.cpp
)
target_link_libraries(sculpt_attribution_tests PRIVATE sculpt_analysis sculpt_core)
add_test(NAME attribution_test COMMAND sculpt_attribution_tests)

# Patching library
add_library(sculpt_patching STATIC
    src/patching/refusal.cpp
    src/patching/template_planner.cpp
    src/patching/rewriter.cpp
)
target_link_libraries(sculpt_patching PUBLIC sculpt_analysis sculpt_core)

add_executable(sculpt_refusal_tests
    tests/safety_refusal/refusal_test.cpp
)
target_link_libraries(sculpt_refusal_tests PRIVATE sculpt_patching)
add_test(NAME refusal_test COMMAND sculpt_refusal_tests)


add_executable(hot_cold_bench fixtures/hot_cold/bench.cpp)
add_test(NAME hot_cold_bench COMMAND hot_cold_bench)

add_executable(aos_soa_bench fixtures/aos_soa/bench.cpp)
add_test(NAME aos_soa_bench COMMAND aos_soa_bench)

add_executable(lob_bench fixtures/real_world_lob/bench.cpp)
add_test(NAME lob_bench COMMAND lob_bench)

add_executable(sculpt_v3_tests tests/unit/v3_test.cpp)
target_link_libraries(sculpt_v3_tests PRIVATE sculpt_validation sculpt_core)
add_test(NAME v3_test COMMAND sculpt_v3_tests)

add_executable(sculpt_v3_stats_tests tests/unit/v3_stats_test.cpp)
target_link_libraries(sculpt_v3_stats_tests PRIVATE sculpt_validation)
add_test(NAME v3_stats_test COMMAND sculpt_v3_stats_tests)

add_executable(fs_adjacent_padded fixtures/false_sharing/adjacent.cpp)
target_compile_definitions(fs_adjacent_padded PRIVATE SCULPT_PADDED)
target_link_libraries(fs_adjacent_padded PRIVATE sculpt_core sculpt_profiler)

add_executable(fs_adjacent_padded fixtures/false_sharing/adjacent.cpp)
target_compile_definitions(fs_adjacent_padded PRIVATE SCULPT_PADDED)
target_link_libraries(fs_adjacent_padded PRIVATE sculpt_core sculpt_profiler)

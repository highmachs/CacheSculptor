cmake_minimum_required(VERSION 3.28)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
project(CacheSculptor VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(SCULPT_ASAN "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(SCULPT_TSAN "Enable ThreadSanitizer (Linux/WSL2)" OFF)
option(SCULPT_TRACE "Enable SanitizerCoverage load/store tracing on target fixtures" OFF)

if(MSVC)
    add_compile_definitions(NOMINMAX _CRT_SECURE_NO_WARNINGS)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        add_compile_options(/W4 /WX /permissive- /Zc:__cplusplus -Wno-unused-command-line-argument)
    else()
        add_compile_options(/W4 /WX /permissive- /Zc:__cplusplus)
    endif()
else()
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        add_compile_options(-Wall -Wextra -Wpedantic -Werror)
    else()
        add_compile_options(-Wall -Wextra -Wpedantic -Werror -Wno-maybe-uninitialized)
    endif()
endif()

if(SCULPT_ASAN)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND MSVC)
        add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all /Oy-)
        execute_process(
            COMMAND "${CMAKE_CXX_COMPILER}" -print-file-name=clang_rt.asan_dynamic-x86_64.lib
            OUTPUT_VARIABLE SCULPT_ASAN_DYN_LIB
            OUTPUT_STRIP_TRAILING_WHITESPACE
        )
        get_filename_component(SCULPT_CLANG_RT_DIR "${SCULPT_ASAN_DYN_LIB}" DIRECTORY)
        add_link_options(
            "/LIBPATH:${SCULPT_CLANG_RT_DIR}"
            "clang_rt.asan_dynamic-x86_64.lib"
            "clang_rt.asan_dynamic_runtime_thunk-x86_64.lib"
            "/wholearchive:clang_rt.asan_dynamic_runtime_thunk-x86_64.lib"
        )
    elseif(MSVC)
        add_compile_options(/fsanitize=address)
    else()
        add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
        add_link_options(-fsanitize=address,undefined)
    endif()
endif()

if(SCULPT_TSAN AND NOT WIN32)
    add_compile_options(-fsanitize=thread -fno-omit-frame-pointer)
    add_link_options(-fsanitize=thread)
endif()

include(CTest)
enable_testing()

# Core library
add_library(sculpt_core STATIC
    src/core/json.cpp
    src/core/object_registry.cpp
    src/core/sha256.cpp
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
    src/profiler/win_etw/adapter.cpp
    src/profiler/linux_perf/adapter.cpp
)
target_link_libraries(sculpt_profiler PUBLIC sculpt_core)

# Analysis library
add_library(sculpt_analysis STATIC
    src/analysis/false_sharing.cpp
    src/analysis/hot_cold.cpp
    src/analysis/aos_soa.cpp
    src/analysis/chrome_trace.cpp
)
target_link_libraries(sculpt_analysis PUBLIC sculpt_core)

# Symbols library
add_library(sculpt_symbols STATIC
    src/symbols/clang_ast_mapper/mapper.cpp
    src/symbols/pdb_reader/reader.cpp
    src/symbols/dwarf_reader/reader.cpp
)
target_link_libraries(sculpt_symbols PUBLIC sculpt_core)

# Validation library
add_library(sculpt_validation STATIC
    src/validation/stats.cpp
    src/validation/worktree.cpp
    src/benchmark/runner.cpp
    $<$<PLATFORM_ID:Windows>:src/validation/sandbox_win.cpp>
    $<$<NOT:$<PLATFORM_ID:Windows>>:src/validation/sandbox_posix.cpp>
)
target_link_libraries(sculpt_validation PUBLIC sculpt_core)
if(WIN32)
    target_link_libraries(sculpt_validation PUBLIC powrprof advapi32)
endif()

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
target_link_libraries(sculpt PRIVATE sculpt_validation sculpt_patching sculpt_analysis sculpt_symbols sculpt_profiler sculpt_core)
if(WIN32)
    target_link_libraries(sculpt PRIVATE ws2_32)
endif()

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
target_link_libraries(sculpt_v1_tests PRIVATE sculpt_analysis sculpt_symbols sculpt_core)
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
target_link_libraries(hot_cold_bench PRIVATE sculpt_profiler sculpt_core)
add_test(NAME hot_cold_bench COMMAND hot_cold_bench)

add_executable(hot_cold_split fixtures/hot_cold/bench.cpp)
target_compile_definitions(hot_cold_split PRIVATE SCULPT_SPLIT=1)
target_link_libraries(hot_cold_split PRIVATE sculpt_profiler sculpt_core)

add_executable(hot_cold_control fixtures/hot_cold/control.cpp)
target_link_libraries(hot_cold_control PRIVATE sculpt_profiler sculpt_core)
add_test(NAME hot_cold_control COMMAND hot_cold_control)

add_executable(aos_soa_bench fixtures/aos_soa/bench.cpp)
target_link_libraries(aos_soa_bench PRIVATE sculpt_profiler sculpt_core)
add_test(NAME aos_soa_bench COMMAND aos_soa_bench)

add_executable(aos_soa_opt fixtures/aos_soa/bench.cpp)
target_compile_definitions(aos_soa_opt PRIVATE SCULPT_SOA=1)
target_link_libraries(aos_soa_opt PRIVATE sculpt_profiler sculpt_core)

add_executable(aos_soa_control fixtures/aos_soa/control.cpp)
target_link_libraries(aos_soa_control PRIVATE sculpt_profiler sculpt_core)
add_test(NAME aos_soa_control COMMAND aos_soa_control)

add_executable(lob_bench fixtures/real_world_lob/bench.cpp)
target_link_libraries(lob_bench PRIVATE sculpt_profiler sculpt_core)
add_test(NAME lob_bench COMMAND lob_bench)

add_executable(lob_control fixtures/real_world_lob/control.cpp)
target_link_libraries(lob_control PRIVATE sculpt_profiler sculpt_core)
add_test(NAME lob_control COMMAND lob_control)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/benchmarks/external/SPSCQueue/include/rigtorp/SPSCQueue.h")
    set(SPSCQUEUE_INC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/benchmarks/external/SPSCQueue/include")
else()
    include(FetchContent)
    FetchContent_Declare(
        spscqueue
        GIT_REPOSITORY https://github.com/rigtorp/SPSCQueue.git
        GIT_TAG cd49c7c
    )
    FetchContent_MakeAvailable(spscqueue)
    set(SPSCQUEUE_INC_DIR "${spscqueue_SOURCE_DIR}/include")
endif()

add_executable(spsc_queue_bench benchmarks/spsc_queue_bench.cpp)
target_include_directories(spsc_queue_bench PRIVATE "${SPSCQUEUE_INC_DIR}")
target_link_libraries(spsc_queue_bench PRIVATE sculpt_core)

if(SCULPT_TRACE)
    set(SCULPT_TRACE_TARGETS
        fs_adjacent
        fs_adjacent_padded
        fs_plain
        fs_array
        fs_true_sharing
        hot_cold_bench
        hot_cold_control
        aos_soa_bench
        aos_soa_control
        lob_bench
    )
    foreach(t IN LISTS SCULPT_TRACE_TARGETS)
        target_compile_options(${t} PRIVATE -fsanitize-coverage=edge,trace-loads,trace-stores)
        target_compile_definitions(${t} PRIVATE SCULPT_TRACE_ENABLED=1)
    endforeach()
endif()

add_executable(sculpt_v3_tests tests/unit/v3_test.cpp)
target_link_libraries(sculpt_v3_tests PRIVATE sculpt_validation sculpt_core)
add_test(NAME v3_test COMMAND sculpt_v3_tests)

add_executable(sculpt_v3_stats_tests tests/unit/v3_stats_test.cpp)
target_link_libraries(sculpt_v3_stats_tests PRIVATE sculpt_validation)
add_test(NAME v3_stats_test COMMAND sculpt_v3_stats_tests)

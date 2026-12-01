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
    add_compile_options(-Wall -Wextra -Wpedantic -Werror)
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
    $<$<PLATFORM_ID:Windows>:src/core/topology_win.cpp>
    $<$<NOT:$<PLATFORM_ID:Windows>>:src/core/topology_linux.cpp>
)
target_include_directories(sculpt_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
if(WIN32)
    target_link_libraries(sculpt_core PUBLIC kernel32)
endif()

# Unit tests
add_executable(sculpt_unit_tests
    tests/unit/sample_record_test.cpp
)
target_link_libraries(sculpt_unit_tests PRIVATE sculpt_core)
add_test(NAME sample_record_test COMMAND sculpt_unit_tests)

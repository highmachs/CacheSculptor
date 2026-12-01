#pragma once

#include <cstdint>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <chrono>
#endif

namespace sculpt::core {

inline std::uint64_t clock_frequency_hz() noexcept {
#ifdef _WIN32
    static const std::uint64_t freq = []() noexcept {
        LARGE_INTEGER li{};
        QueryPerformanceFrequency(&li);
        return static_cast<std::uint64_t>(li.QuadPart);
    }();
    return freq;
#else
    return 1'000'000'000ULL;
#endif
}

inline std::uint64_t now_ns() noexcept {
#ifdef _WIN32
    LARGE_INTEGER li{};
    QueryPerformanceCounter(&li);
    const std::uint64_t ticks = static_cast<std::uint64_t>(li.QuadPart);
    const std::uint64_t freq = clock_frequency_hz();
    // Avoid overflow: (ticks / freq) * 1e9 + ((ticks % freq) * 1e9) / freq
    const std::uint64_t sec = ticks / freq;
    const std::uint64_t rem = ticks % freq;
    return sec * 1'000'000'000ULL + (rem * 1'000'000'000ULL) / freq;
#else
    const auto tp = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(tp).count());
#endif
}

} // namespace sculpt::core

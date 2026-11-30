#pragma once
#include <algorithm>
#include <cstdint>

namespace switchu::idle_worker {
constexpr std::uint64_t statusInterval(unsigned second) {
    return std::min<std::uint64_t>(5000, (60u - std::min(second, 59u)) * 1000u + 50u);
}
constexpr std::uint64_t waitMs(std::uint64_t now, std::uint64_t deadline) {
    if (deadline <= now) return 0;
    return std::min<std::uint64_t>(deadline - now, 30'000);
}
constexpr std::uint64_t countsWait(std::uint64_t now, std::uint64_t due, bool wanted) {
    return wanted ? waitMs(now, due) : 30'000;
}
}

#pragma once
#include <algorithm>
#include <cstdint>

namespace nxui::input_policy {
struct Edges { std::uint64_t down, up; };
constexpr Edges edges(std::uint64_t previous, std::uint64_t held) {
    return {held & ~previous, previous & ~held};
}
struct Stick { std::int32_t x, y; };
constexpr Stick rotate(std::int32_t x, std::int32_t y, bool left) {
    // Clamp first so negation is safe, including the negative HID endpoint.
    x = std::clamp(x, -32767, 32767);
    y = std::clamp(y, -32767, 32767);
    return left ? Stick{-y, x} : Stick{y, -x};
}
}

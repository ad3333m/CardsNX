#pragma once
#include <array>
#include <cstddef>

namespace switchu::sidebar {
// The vectors contain only visible widgets; recover their original rows.
template <std::size_t N>
constexpr int visibleRow(const std::array<int, N>& order, int column, std::size_t index, int none) {
    static_assert(N % 2 == 0);
    if (column < 0 || column > 1) return -1;
    constexpr std::size_t rows = N / 2;
    const std::size_t begin = static_cast<std::size_t>(column) * rows;
    for (std::size_t row = 0; row < rows; ++row) {
        if (order[begin + row] == none) continue;
        if (index == 0) return static_cast<int>(row);
        --index;
    }
    return -1;
}
constexpr bool needsAssets(std::size_t left, std::size_t right) {
    return left != 0 || right != 0;
}
}

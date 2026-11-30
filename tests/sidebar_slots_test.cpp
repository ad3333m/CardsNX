#include <switchu/sidebar_slots.hpp>
#include <array>
#include <cassert>
using switchu::sidebar::visibleRow;
using switchu::sidebar::needsAssets;
int main() {
    constexpr int none = 17;
    constexpr std::array<int, 10> single{none, none, none, none, none, none, none, none, none, 5};
    static_assert(visibleRow(single, 0, 0, none) == -1);
    static_assert(visibleRow(single, 1, 0, none) == 4);
    static_assert(visibleRow(single, 1, 1, none) == -1);
    static_assert(needsAssets(0, 1) && needsAssets(1, 0));
    static_assert(!needsAssets(0, 0));
    for (unsigned mask = 0; mask < 1024; ++mask) {
        std::array<int, 10> order{};
        for (unsigned i = 0; i < order.size(); ++i)
            order[i] = (mask & (1u << i)) ? static_cast<int>(i) : none;
        std::size_t counts[2]{};
        for (int col = 0; col < 2; ++col) {
            for (int row = 0; row < 5; ++row)
                if (order[col * 5 + row] != none)
                    assert(visibleRow(order, col, counts[col]++, none) == row);
            assert(visibleRow(order, col, counts[col], none) == -1);
        }
        assert(needsAssets(counts[0], counts[1]) == (mask != 0));
    }
    assert(visibleRow(single, -1, 0, none) == -1);
    assert(visibleRow(single, 2, 0, none) == -1);
}

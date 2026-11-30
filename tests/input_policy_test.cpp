#include "../lib/nxui/include/nxui/core/InputPolicy.hpp"
#include <cassert>
int main() {
    using namespace nxui::input_policy;
    constexpr std::uint64_t A = 1, B = 2;
    assert(edges(0, A).down == A);
    assert(edges(A, A | B).down == B);
    assert(edges(A | B, A).up == B);
    // Releasing one of two controllers holding A is not a release of A.
    assert(edges(A | A, A).up == 0);
    assert(edges(A, 0).up == A);
    assert(rotate(32767, 0, true).y == 32767);
    assert(rotate(32767, 0, false).y == -32767);
    assert(rotate(0, -32768, true).x == 32767);
    assert(rotate(-32768, 0, false).y == 32767);
    assert(rotate(0, 0, true).x == 0 && rotate(0, 0, false).y == 0);
}

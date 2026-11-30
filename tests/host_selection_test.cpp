#include "HostSelection.hpp"
#include <algorithm>
#include <array>
#include <cassert>

int main() {
    using cards::HostCandidate;
    using cards::preferHost;
    std::array<HostCandidate,4> choices{{
        {0x0100000000000010ULL,true,false},
        {0x0100000000000020ULL,true,true},
        {0x0100000000000015ULL,true,true},
        {0x0500000000000001ULL,false,true}
    }};
    auto byId = [](auto x, auto y){return x.id < y.id;};
    std::sort(choices.begin(), choices.end(), byId);
    do {
        HostCandidate best;
        for (auto choice : choices) if (preferHost(choice, best)) best = choice;
        assert(best.id == 0x0100000000000015ULL);
    } while (std::next_permutation(choices.begin(), choices.end(), byId));
    assert(!preferHost({}, {}));
}

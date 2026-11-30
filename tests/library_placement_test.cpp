#include "LibraryPlacement.hpp"
#include "Settings.hpp"
#include <cassert>
int main() {
    using namespace cards::placement;
    static_assert(forwarder(true, false, false));
    static_assert(!forwarder(true, true, false));
    static_assert(!forwarder(false, false, false));
    for (int flags = 0; flags < 16; ++flags) {
        bool enabled = flags & 1, in = flags & 2, out = flags & 4, media = flags & 8;
        assert(forwarderOnGames(enabled, in, out, media) == (!out && !media && (enabled || in)));
    }
    const auto layout = nlohmann::json::parse(R"({"slots":["0","0100000000000001","1","1","not-hex","2junk",3,-4,0,null,{},18446744073709551615]})");
    const auto ids = layoutOrder(layout);
    assert((ids == std::vector<std::uint64_t>{0x0100000000000001ULL, 1, 3, UINT64_MAX}));
    assert(layoutOrder(nlohmann::json::array()).empty());
    assert(layoutOrder(nlohmann::json::object()).empty());
    assert(!cards::Settings{}.forwardersOnGames);
}

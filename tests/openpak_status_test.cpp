#include "OpenpakStatus.hpp"

#include <cassert>
#include <cstdint>
#include <map>
#include <string>

int main() {
    // Normal multi-console payload: only Switch titles and Switch network total are kept.
    {
        const std::string body = R"({
            "players_online": 40,
            "networks": [
                {"namespace": "ps3", "players": 12},
                {"namespace": "switch", "players": 25},
                {"namespace": "wiiu", "players": 3}
            ],
            "titles": [
                {"namespace": "switch", "players": 2, "title_id": "0100152000022000"},
                {"namespace": "switch", "players": 1, "title_id": "01009b90006dc000"},
                {"namespace": "wiiu", "players": 3, "title_id": "000500001010ec00"},
                {"namespace": "ps3", "players": 12, "title_id": "BLES01234"}
            ]
        })";
        std::map<std::uint64_t, int> counts;
        int total = -1;
        assert(cards::parseOpenpakStatus(body, counts, &total));
        assert(counts.size() == 2);
        assert(counts[0x0100152000022000ULL] == 2);
        assert(counts[0x01009B90006DC000ULL] == 1);
        assert(total == 25);
    }

    // Zero Switch players while other consoles are online: returns true with total 0.
    {
        const std::string body = R"({
            "players_online": 7,
            "networks": [{"namespace": "wiiu", "players": 7}],
            "titles": [{"namespace": "wiiu", "players": 4, "title_id": "000500001010ec00"}]
        })";
        std::map<std::uint64_t, int> counts = {{0x0100152000022000ULL, 9}};
        int total = 9;
        assert(cards::parseOpenpakStatus(body, counts, &total));
        assert(counts.empty());
        assert(total == 0);
    }

    // Fallback when networks is omitted: total sums Switch titles.
    {
        const std::string body = R"({
            "titles": [
                {"namespace": "switch", "players": 3, "title_id": "0100152000022000"},
                {"namespace": "switch", "players": 4, "title_id": "01009b90006dc000"}
            ]
        })";
        std::map<std::uint64_t, int> counts;
        int total = -1;
        assert(cards::parseOpenpakStatus(body, counts, &total));
        assert(counts.size() == 2);
        assert(total == 7);
    }

    // Malformed payloads leave existing counts untouched and return false.
    {
        std::map<std::uint64_t, int> counts = {{0x0100152000022000ULL, 5}};
        int total = 11;
        assert(!cards::parseOpenpakStatus("not json", counts, &total));
        assert(!cards::parseOpenpakStatus("{}", counts, &total));
        assert(!cards::parseOpenpakStatus("[]", counts, &total));
        assert(counts.size() == 1 && counts[0x0100152000022000ULL] == 5);
        assert(total == 11);
    }

    // Invalid title IDs and non-positive counts are skipped safely.
    {
        const std::string body = R"({
            "networks": [{"namespace": "switch", "players": 2}],
            "titles": [
                {"namespace": "switch", "players": 0, "title_id": "0100152000022000"},
                {"namespace": "switch", "players": -1, "title_id": "01009b90006dc000"},
                {"namespace": "switch", "players": 2, "title_id": "not-hex"},
                {"namespace": "switch", "players": 2, "title_id": "0100d58012e12000"}
            ]
        })";
        std::map<std::uint64_t, int> counts;
        int total = -1;
        assert(cards::parseOpenpakStatus(body, counts, &total));
        assert(counts.size() == 1);
        assert(counts[0x0100D58012E12000ULL] == 2);
        assert(total == 2);
    }

    // OpenPak hosts marker detection.
    assert(cards::hasOpenpakHostsMarker("# >>> openpak >>>\n145.241.228.207 nncs2-lp1.n.n.srv.nintendo.net\n# <<< openpak <<<\n"));
    assert(!cards::hasOpenpakHostsMarker("127.0.0.1 *.nintendo.net\n"));

    // Top-bar total selection: OpenPak mode prefers OpenPak; non-OpenPak keeps LinkSol as default.
    {
        const std::map<std::uint64_t, int> counts = {{0x0100152000022000ULL, 3}, {0x01009B90006DC000ULL, 2}};
        bool fromLinksol = true;
        // On OpenPak: ignores LinkSol even if present, uses OpenPak's Switch total.
        assert(cards::selectOnlineTotal(true, 21, 28, counts, fromLinksol) == 28);
        assert(!fromLinksol);
        // Not on OpenPak with LinkSol answering: preserves upstream LinkSol behavior.
        assert(cards::selectOnlineTotal(false, 21, 28, counts, fromLinksol) == 21);
        assert(fromLinksol);
        // Not on OpenPak with LinkSol unavailable: falls back to OpenPak total.
        assert(cards::selectOnlineTotal(false, -1, 28, counts, fromLinksol) == 28);
        assert(!fromLinksol);
        // Fallback to title sum when neither network total is known.
        assert(cards::selectOnlineTotal(true, -1, -1, counts, fromLinksol) == 5);
        assert(!fromLinksol);
    }

    return 0;
}

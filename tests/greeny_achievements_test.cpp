#include <switchu/greeny.hpp>
#include <cassert>

namespace gr = switchu::greeny;

static void write(const std::filesystem::path& path, const std::string& text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream(path) << text;
}

int main() {
    char temporary[] = "/tmp/homenx-greeny-XXXXXX";
    assert(mkdtemp(temporary));
    const std::string root = std::string(temporary) + "/greeny";
    const std::uint64_t id = 0x0100000000010000ULL;

    // Without Greeny there's nothing to show.
    assert(!gr::installed(root));
    assert(gr::load(id, "en", root).empty());

    write(root + "/info/0100000000010000.txt",
          "# comment\r\ngame = A game\r\n\r\n[first]\r\nname = Primero\r\ndesc = Haz algo\r\nname.en = First\r\n"
          "desc.en = Do something\r\npoints = 5\r\n[big]\nname = Grande\npoints = 50\n[forced]\nname = Forzado\n"
          "points = 5\ntier = oro\n[plain]\n");
    write(root + "/unlocked/0100000000010000.txt", "first|1700000000|1\nfirst|1700000001|1\ngone|1|1\nbig\n");
    write(root + "/stamps/0100000000010000.inf", "[s1]\nname = Sello\nname.en = Stamp\npoints = 20\n");
    write(root + "/stamped/0100000000010000.txt", "s1|1700000000|0\n");
    write(root + "/games/0100000000010000.lng", "# fr 12\nfirst\tPremier\tFaites quelque chose\nbig\t\t\n");
    assert(gr::installed(root));

    const auto en = gr::load(id, "en", root);
    assert(en.size() == 5);
    assert(en[0].name == "First" && en[0].about == "Do something" && en[0].earned && en[0].tier == 0 && !en[0].stamp);
    assert(en[1].name == "Grande" && en[1].earned && en[1].tier == 2);  // (no English: the name there is)
    assert(en[2].tier == 2 && !en[2].earned);                          // (its own medal, not the points')
    assert(en[3].name == "plain" && en[3].points == 10);
    assert(en[4].name == "Stamp" && en[4].stamp && en[4].earned && en[4].tier == 1);

    const gr::Count live = gr::count(en, false), stamps = gr::count(en, true);
    assert(live.earned == 2 && live.total == 4 && live.points == 55); // (a repeated line, and one the list lacks: once, never)
    assert(stamps.earned == 1 && stamps.total == 1 && stamps.points == 0); // (already met: earned, without its points)
    assert(en[0].when == 1700000000 && en[1].when == 0 && !en[4].counts);

    assert(gr::load(id, "es", root)[0].name == "Primero");
    const auto fr = gr::load(id, "fr", root);
    assert(fr[0].name == "Premier" && fr[0].about == "Faites quelque chose" && fr[1].name == "Grande" && fr[4].name == "Stamp");
    assert(gr::load(id, "de", root)[0].name == "First"); // (Greeny's words are French: not for German)

    // Broken files say nothing instead of failing.
    write(root + "/info/0100000000020000.txt", "[\n]\n[]\n[ ]\nname = x\n=\n");
    assert(gr::load(0x0100000000020000ULL, "en", root).empty());
    write(root + "/info/0100000000030000.txt", std::string(300 * 1024, 'a'));
    assert(gr::load(0x0100000000030000ULL, "en", root).empty());

    // Every game at once: the totals leave out games with nothing earned, and the newest come first.
    write(root + "/info/0100000000040000.txt", "[a]\nname = Uno\npoints = 20\n[b]\nname = Dos\n");
    write(root + "/unlocked/0100000000040000.txt", "a|1800000000|1\n");
    write(root + "/info/0100000000050000.txt", "[none]\nname = Nada\n");
    write(root + "/info/notes.txt", "[x]\nname = x\n");
    const gr::Library all = gr::scan("en", root);
    assert(all.games.size() == 3 && all.games.at(id).live.earned == 2 && all.games.at(id).stamps.total == 1);
    assert(all.earned == 4 && all.total == 7 && all.points == 75);
    assert(all.medals[0] == 1 && all.medals[1] == 2 && all.medals[2] == 1);
    assert(all.latest.size() == 4 && all.latest[0].a.name == "Uno" && all.latest[0].game == 0x0100000000040000ULL);
    assert(gr::scan("en", root, 2).latest.size() == 2);
    assert(gr::scan("en", root + "/nowhere").empty());

    // Greeny's level: 50 points for the second, 100 more for the third...
    assert(gr::level(0).level == 1 && gr::level(49).level == 1 && gr::level(50).level == 2);
    assert(gr::level(149).level == 2 && gr::level(150).level == 3 && gr::level(160).into == 10 && gr::level(160).span == 150);
    std::filesystem::remove_all(temporary);
}

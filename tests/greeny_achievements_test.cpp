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
    assert(stamps.earned == 1 && stamps.total == 1 && stamps.points == 20);

    assert(gr::load(id, "es", root)[0].name == "Primero");
    const auto fr = gr::load(id, "fr", root);
    assert(fr[0].name == "Premier" && fr[0].about == "Faites quelque chose" && fr[1].name == "Grande" && fr[4].name == "Stamp");
    assert(gr::load(id, "de", root)[0].name == "First"); // (Greeny's words are French: not for German)

    // Broken files say nothing instead of failing.
    write(root + "/info/0100000000020000.txt", "[\n]\n[]\n[ ]\nname = x\n=\n");
    assert(gr::load(0x0100000000020000ULL, "en", root).empty());
    write(root + "/info/0100000000030000.txt", std::string(300 * 1024, 'a'));
    assert(gr::load(0x0100000000030000ULL, "en", root).empty());
    std::filesystem::remove_all(temporary);
}

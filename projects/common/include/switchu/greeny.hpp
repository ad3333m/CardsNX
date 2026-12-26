#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

// Greeny (https://github.com/JhondyDario/Greeny) is a separate homebrew that unlocks achievements while a game
// runs, and others from the player's own save data ("stamps"). Its lists and what was unlocked are text files on
// the SD card (its INTEGRATIONS.md); they're only read here. Without Greeny there are none, and nothing changes.
namespace switchu::greeny {

inline constexpr const char* kRoot = "sdmc:/config/greeny";

struct Achievement {
    std::string id, name, about;
    int points = 10; // Greeny's own default
    int tier = 0;    // 0 bronze, 1 silver, 2 gold
    bool earned = false;
    bool stamp = false;  // read from the save, not live
    bool counts = true;  // (already met before Greeny looked: earned, without its points)
    long long when = 0;  // earned at (seconds; 0: not said)
};

struct Count {
    int earned = 0, total = 0, points = 0;
};

namespace detail {
inline std::string trim(const std::string& s) {
    const size_t a = s.find_first_not_of(" \t\r");
    return a == std::string::npos ? std::string() : s.substr(a, s.find_last_not_of(" \t\r") - a + 1);
}
inline std::string readFile(const std::string& path) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    if (ec || size > 256 * 1024) return {}; // (a list is a few KB)
    std::ifstream in(path, std::ios::binary);
    std::ostringstream all;
    all << in.rdbuf();
    return all.str();
}
inline std::string titleName(std::uint64_t id) {
    char text[17];
    std::snprintf(text, sizeof text, "%016llX", static_cast<unsigned long long>(id));
    return text;
}
} // namespace detail

// `list`: [id] sections with name / desc (Spanish), name.en / desc.en, points and tier. `unlocked`: a line each,
// id|when|verified. `translated`: a line each, id<tab>name<tab>desc, after a first one that says the language ("# fr 12").
inline std::vector<Achievement> parse(const std::string& list, const std::string& unlocked, bool spanish, bool stamp,
                                      const std::string& translated = {}) {
    using detail::trim;
    struct Row {
        Achievement a;
        std::string nameEn, aboutEn, tier;
    };
    std::vector<Row> rows;
    std::istringstream in(list);
    for (std::string line; std::getline(in, line);) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        if (line[0] == '[') {
            const std::string id = trim(line.substr(1, line.find(']') - 1));
            rows.emplace_back();
            rows.back().a.id = id;
            continue;
        }
        const size_t eq = line.find('=');
        if (rows.empty() || eq == std::string::npos) continue;
        const std::string key = trim(line.substr(0, eq)), value = trim(line.substr(eq + 1));
        Row& r = rows.back();
        if (key == "name") r.a.name = value;
        else if (key == "desc") r.a.about = value;
        else if (key == "name.en") r.nameEn = value;
        else if (key == "desc.en") r.aboutEn = value;
        else if (key == "tier") r.tier = value;
        else if (key == "points") r.a.points = std::clamp(std::atoi(value.c_str()), 0, 100000);
    }
    std::unordered_map<std::string, std::pair<long long, bool>> got; // when, and whether its points count
    in = std::istringstream(unlocked);
    for (std::string line; std::getline(in, line);) {
        const size_t a = line.find('|'), b = a == std::string::npos ? a : line.find('|', a + 1);
        got.emplace(trim(line.substr(0, a)), std::make_pair(a == std::string::npos ? 0LL : std::atoll(line.c_str() + a + 1),
                                                            b == std::string::npos || trim(line.substr(b + 1)) != "0"));
    }
    std::unordered_map<std::string, std::pair<std::string, std::string>> words;
    in = std::istringstream(translated);
    for (std::string line; std::getline(in, line);) {
        const size_t a = line.find('\t'), b = a == std::string::npos ? a : line.find('\t', a + 1);
        if (b != std::string::npos && line[0] != '#') words[line.substr(0, a)] = {trim(line.substr(a + 1, b - a - 1)), trim(line.substr(b + 1))};
    }
    std::vector<Achievement> out;
    for (Row& r : rows) {
        if (r.a.id.empty()) continue;
        if (const auto w = words.find(r.a.id); w != words.end() && !w->second.first.empty()) {
            r.a.name = w->second.first;
            r.a.about = w->second.second;
        } else if (!spanish) {
            if (!r.nameEn.empty()) r.a.name = r.nameEn;
            if (!r.aboutEn.empty()) r.a.about = r.aboutEn;
        }
        if (r.a.name.empty()) r.a.name = r.a.id;
        r.a.tier = r.tier == "oro" ? 2 : r.tier == "plata" ? 1 : r.tier == "bronce" ? 0 : r.a.points <= 10 ? 0 : r.a.points <= 25 ? 1 : 2;
        if (const auto g = got.find(r.a.id); g != got.end()) {
            r.a.earned = true;
            r.a.when = g->second.first;
            r.a.counts = g->second.second;
        }
        r.a.stamp = stamp;
        out.push_back(std::move(r.a));
    }
    return out;
}

inline bool installed(const std::string& root = kRoot) {
    std::error_code ec;
    return std::filesystem::is_directory(root + "/info", ec) || std::filesystem::is_directory(root + "/stamps", ec);
}

// Greeny keeps one translation a game, in the language it was last used in: only good here if that's this one.
inline std::string translation(const std::string& path, const std::string& language) {
    if (language == "es" || language == "en") return {};
    std::string text = detail::readFile(path);
    return text.rfind("# " + language + " ", 0) == 0 ? text : std::string();
}

// A game's live achievements, then its stamps. language: "es", "en", "fr"... (English where there's none).
inline std::vector<Achievement> load(std::uint64_t id, const std::string& language, const std::string& root = kRoot) {
    using detail::readFile;
    const std::string name = detail::titleName(id), base = root + "/";
    std::vector<Achievement> all;
    if (const std::string list = readFile(base + "info/" + name + ".txt"); !list.empty())
        all = parse(list, readFile(base + "unlocked/" + name + ".txt"), language == "es", false,
                    translation(base + "games/" + name + ".lng", language));
    if (const std::string list = readFile(base + "stamps/" + name + ".inf"); !list.empty())
        for (Achievement& a : parse(list, readFile(base + "stamped/" + name + ".txt"), language == "es", true,
                                    translation(base + "stamps/" + name + ".lng", language)))
            all.push_back(std::move(a));
    return all;
}

inline Count count(const std::vector<Achievement>& list, bool stamps) {
    Count c;
    for (const Achievement& a : list) {
        if (a.stamp != stamps) continue;
        ++c.total;
        if (a.earned) ++c.earned, c.points += a.counts ? a.points : 0;
    }
    return c;
}

// Every game Greeny has a list for, what was earned last, and the totals (the games with something earned).
struct Library {
    struct Game {
        Count live, stamps;
    };
    struct Unlock {
        std::uint64_t game = 0;
        Achievement a;
    };
    std::unordered_map<std::uint64_t, Game> games;
    std::vector<Unlock> latest; // the newest first
    int earned = 0, total = 0, points = 0, medals[3] = {};

    bool empty() const { return games.empty(); }
};

inline Library scan(const std::string& language, const std::string& root = kRoot, size_t keep = 60) {
    Library all;
    std::unordered_set<std::uint64_t> ids;
    for (const char* folder : {"/info", "/stamps"}) {
        std::error_code ec;
        for (std::filesystem::directory_iterator it(root + folder, ec), end; !ec && it != end; it.increment(ec)) {
            const std::string name = it->path().stem().string(), ext = it->path().extension().string();
            if (name.size() != 16 || (ext != ".txt" && ext != ".inf")) continue;
            if (const std::uint64_t id = std::strtoull(name.c_str(), nullptr, 16)) ids.insert(id);
        }
    }
    for (const std::uint64_t id : ids) {
        const std::vector<Achievement> list = load(id, language, root);
        if (list.empty()) continue;
        Library::Game& g = all.games[id];
        g.live = count(list, false);
        g.stamps = count(list, true);
        for (const Count& c : {g.live, g.stamps}) {
            if (!c.earned) continue;
            all.earned += c.earned;
            all.total += c.total;
            all.points += c.points;
        }
        for (const Achievement& a : list) {
            if (!a.earned) continue;
            ++all.medals[a.tier];
            all.latest.push_back({id, a});
        }
        // (kept short as it goes: a full card has thousands)
        std::stable_sort(all.latest.begin(), all.latest.end(), [](const auto& x, const auto& y) { return x.a.when > y.a.when; });
        if (all.latest.size() > keep) all.latest.resize(keep);
    }
    return all;
}

// The level Greeny itself shows for those points: each one takes 50 more than the last.
struct Level {
    int level = 1, into = 0, span = 50;
};
inline Level level(int points) {
    Level l;
    for (l.into = std::max(0, points); l.into >= l.span && l.level < 999; l.span = 50 * l.level) {
        l.into -= l.span;
        ++l.level;
    }
    return l;
}

} // namespace switchu::greeny

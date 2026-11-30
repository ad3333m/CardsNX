#include "Settings.hpp"
#include <cassert>
#include <cstdlib>
#include <iterator>

namespace cards {
void writeLater(const std::string& path, std::string data) { std::ofstream(path) << data; }
}
static std::string read(const char* p) {
    std::ifstream in(p);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
int main() {
    using cards::Settings;
    namespace fs = std::filesystem;
    auto original = fs::current_path();
    char dir[] = "/tmp/cards-settings-XXXXXX";
    assert(mkdtemp(dir));
    fs::current_path(dir);
    fs::create_directories("sdmc:/config/CardsNX");
    Settings fresh; fresh.load();
    assert(fresh.readable);
    fresh.musicVolume = 33; fresh.save();
    Settings good; good.load();
    assert(good.readable && good.musicVolume == 33);
    const auto backup = read(Settings::kBackup);
    assert(!backup.empty());
    // Invalid late field must not leak earlier changes into recovered data.
    std::ofstream(Settings::kPath) << R"({"musicVolume":99,"language":3})";
    Settings recover; recover.load();
    assert(recover.readable && recover.musicVolume == 33);
    assert(read(Settings::kBackup) == backup);
    recover.save();
    Settings again; again.load();
    assert(again.readable && again.musicVolume == 33);
    std::ofstream(Settings::kPath) << "{broken";
    std::ofstream(Settings::kBackup) << "[]";
    Settings blocked; blocked.load();
    assert(!blocked.readable && blocked.musicVolume == 60);
    blocked.save();
    assert(read(Settings::kPath) == "{broken" && read(Settings::kBackup) == "[]");
    fs::remove(Settings::kPath);
    blocked.load(); blocked.save();
    assert(!blocked.readable && !fs::exists(Settings::kPath));
    // Interrupted rename: recover the last primary even when backup is invalid.
    std::ofstream(std::string(Settings::kPath) + ".previous") << R"({"musicVolume":41})";
    Settings interrupted; interrupted.load();
    assert(interrupted.readable && interrupted.musicVolume == 41);
    // If both copies survived a successful replacement, the valid primary
    // takes precedence and the stale rollback no longer blocks FAT writes.
    std::ofstream(Settings::kPath) << R"({"musicVolume":52})";
    Settings committed; committed.load();
    assert(committed.readable && committed.musicVolume == 52);
    assert(!fs::exists(std::string(Settings::kPath) + ".previous"));
    fs::current_path(original);
    fs::remove_all(dir);
}

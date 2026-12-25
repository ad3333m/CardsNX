// An install from before the folder move (build 212) updated by its own, old
// updater with today's zip (CardsNX#104), then the new daemon's first start
// merging switch/SwitchU into switch/CardsNX: HOME must end up as the new one,
// the old folder gone, the user's own files kept.
#include <switchu/folder_merge.hpp>
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace fs = std::filesystem;

static void write(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}
static std::string read(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

int main() {
    char tmpl[] = "/tmp/homenx-update-test.XXXXXX";
    const fs::path sd = mkdtemp(tmpl);
    const fs::path oldDir = sd / "switch/SwitchU", newDir = sd / "switch/CardsNX";

    // Build 212 on the SD card: HOME and the user's own things under switch/SwitchU.
    write(oldDir / "bin/menu/main", "HOME build 212");
    write(oldDir / "bin/menu/main.npdm", "npdm 212");
    write(oldDir / "themes/mine/theme.json", "the user's theme");
    write(oldDir / "my-pictures/cover.png", "the user's picture");

    // The old updater writes every file of today's zip where it says, the copy
    // for old updaters included (tools/check_update_zip.sh checks it's there).
    write(newDir / "bin/menu/main", "HOME new");
    write(newDir / "bin/menu/main.npdm", "npdm new");
    write(oldDir / "bin/menu/main", "HOME new");
    write(oldDir / "bin/menu/main.npdm", "npdm new");

    // The new daemon's first start (main.cpp, moveOldFolders).
    const bool moved = switchu::folder_merge::mergeOldFolder(oldDir, newDir, false, 0);
    assert(moved);
    std::error_code ec;
    fs::remove_all(oldDir, ec);

    assert(read(newDir / "bin/menu/main") == "HOME new");   // the new HOME, not replaced
    assert(read(newDir / "bin/menu/main.npdm") == "npdm new");
    assert(read(newDir / "themes/mine/theme.json") == "the user's theme"); // the user's files moved over
    assert(read(newDir / "my-pictures/cover.png") == "the user's picture");
    assert(!fs::exists(oldDir));                             // the old folder and the copy gone

    // Config: settings.json becomes home.json beside CardsNX's own settings.json.
    write(sd / "config/SwitchU/settings.json", "HOME settings");
    write(sd / "config/CardsNX/settings.json", "CardsNX settings");
    assert(switchu::folder_merge::mergeOldFolder(sd / "config/SwitchU", sd / "config/CardsNX", true, 0));
    assert(read(sd / "config/CardsNX/home.json") == "HOME settings");
    assert(read(sd / "config/CardsNX/settings.json") == "CardsNX settings");

    fs::remove_all(sd, ec);
    return 0;
}

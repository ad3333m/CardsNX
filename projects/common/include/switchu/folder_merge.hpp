#pragma once

#include <filesystem>
#include <string>
#include <vector>

// HomeNX: SwitchU's folders are CardsNX's now (from 2026-11-29): the daemon's first
// start merges the old ones in (main.cpp, moveOldFolders). Here so the tests run it.
namespace switchu::folder_merge {

inline bool mergeOldFolder(const std::filesystem::path& from, const std::filesystem::path& to, bool config, int depth) { // false: one didn't move
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::create_directories(to, ec);
    bool ok = true;
    std::vector<fs::path> items;
    for (auto it = fs::directory_iterator(from, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) items.push_back(it->path());
    if (ec) return false; // (couldn't be read: kept as it is)
    for (const fs::path& item : items) {
        std::string name = item.filename().string();
        if (config && depth == 0 && name.rfind("settings.json", 0) == 0) name = "home.json" + name.substr(13); // (and its .bak)
        const fs::path dest = to / name;
        if (!fs::exists(dest, ec)) {
            fs::rename(item, dest, ec);
            if (ec) ok = false;
        } else if (fs::is_directory(item, ec) && fs::is_directory(dest, ec)) {
            ok = depth < 8 && mergeOldFolder(item, dest, config, depth + 1) && ok;
        }
    }
    return ok;
}

} // namespace switchu::folder_merge

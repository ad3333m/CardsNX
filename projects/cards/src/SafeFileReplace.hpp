#pragma once
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

namespace cards::safe_file {
namespace fs = std::filesystem;
// An already-written temporary file must never cause the old target to be
// deleted before a replacement is available. Some SD filesystem drivers
// refuse to rename over an existing destination; retain a rollback copy.
template<class Rename>
bool replace(const fs::path& part, const fs::path& target, Rename rename) {
    std::error_code ec;
    const fs::path previous = target.string() + ".previous";
    rename(part, target, ec);
    if (!ec) {
        // A prior interruption may have left a rollback copy. A successfully
        // installed new file makes it safe to remove, including on FAT.
        fs::remove(previous, ec);
        return true;
    }
    ec.clear();
    if (!fs::is_regular_file(target, ec) || ec) return false;
    // Do not discard evidence of an interrupted transaction.
    if (fs::exists(previous, ec) || ec) return false;
    rename(target, previous, ec);
    if (ec) return false;
    rename(part, target, ec);
    if (ec) {
        std::error_code rollback;
        rename(previous, target, rollback);
        return false;
    }
    fs::remove(previous, ec); // success; a stale rollback copy is harmless
    return true;
}
inline bool write(const fs::path& target, const std::string& data) {
    std::error_code ec;
    fs::create_directories(target.parent_path(), ec);
    if (ec) return false;
    const fs::path part = target.string() + ".part";
    {
        std::ofstream out(part, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out.write(data.data(), static_cast<std::streamsize>(data.size()));
        out.close();
        if (!out) return false;
    }
    return replace(part, target, [](const fs::path& a, const fs::path& b, std::error_code& e) {
        fs::rename(a, b, e);
    });
}
}

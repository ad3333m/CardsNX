#include "SafeFileReplace.hpp"
#include <cassert>
#include <cstdlib>
#include <iterator>

namespace fs = std::filesystem;
static std::string read(const fs::path& path) {
    std::ifstream in(path);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
int main() {
    char dir[] = "/tmp/cards-write-XXXXXX";
    assert(mkdtemp(dir));
    const fs::path target = fs::path(dir) / "settings.json";
    const fs::path part = target.string() + ".part";
    const fs::path previous = target.string() + ".previous";
    assert(cards::safe_file::write(target, "old"));
    assert(cards::safe_file::write(target, "new"));
    assert(read(target) == "new");
    std::ofstream(part) << "replacement";
    auto noOverwrite = [](const fs::path& a, const fs::path& b, std::error_code& e) {
        if (fs::exists(b)) { e = std::make_error_code(std::errc::file_exists); return; }
        fs::rename(a, b, e);
    };
    assert(cards::safe_file::replace(part, target, noOverwrite));
    assert(read(target) == "replacement" && !fs::exists(previous));
    std::ofstream(part) << "bad";
    auto failSecond = [&](const fs::path& a, const fs::path& b, std::error_code& e) {
        if (a == part) { e = std::make_error_code(std::errc::io_error); return; }
        noOverwrite(a, b, e);
    };
    assert(!cards::safe_file::replace(part, target, failSecond));
    assert(read(target) == "replacement");
    assert(read(part) == "bad");
    std::ofstream(previous) << "interrupted";
    assert(!cards::safe_file::replace(part, target, noOverwrite));
    assert(read(target) == "replacement" && read(previous) == "interrupted");
    // After an interrupted rollback, the next successful direct install
    // must clear the previous copy so FAT replacements can continue.
    fs::remove(target);
    assert(cards::safe_file::replace(part, target, noOverwrite));
    assert(read(target) == "bad" && !fs::exists(previous));
    fs::remove_all(dir);
}

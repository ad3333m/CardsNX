#pragma once
// The companion web app (homenx.pages.dev/app): this Switch's side. With CardsNX's Settings >
// Internet > Companion app on (config/CardsNX/companion.json: {"enabled":true,"key":"<32 hex>"}),
// it stays connected to the relay (the homenx-companion worker, in the room the key names) and sends
// what's playing, the battery and today's play time, and each new screenshot. The web app asks for
// the rest ({"cmd":...}): games, launch (main.cpp hands it to the menu), album, profile, friends,
// achievements, settings and set (CardsNX takes config/CardsNX/companion_set.json). Pictures go as
// base64 parts ({"type":"pic"}). It uses the Discord status's network pieces (presence.hpp): the
// newlib heap, the small WebSocket client, the shared network start.
#include "achievements_watch.hpp"
#include "presence.hpp"
#include <switchu/sleep_network_policy.hpp>

#include <switchu/achievements.hpp>
#include <switchu/control_cache.hpp>

#include <filesystem>

namespace switchu::daemon::companion {
namespace detail {
using namespace switchu::daemon::presence::detail;

inline constexpr const char* kRelayHost = "homenx-companion.4demsher.workers.dev";
inline constexpr const char* kPhoneSettings = "sdmc:/config/CardsNX/companion_set.json";
inline constexpr const char* kCardsSettings = "sdmc:/config/CardsNX/settings.json";
inline Thread g_thread;
inline std::atomic<bool> g_run{false};
inline std::atomic<bool> g_asleep{false}; // the console sleeps: no connection kept open
inline bool g_started = false;
inline std::atomic<u64> g_launch{0};           // a game the phone asked for (main.cpp takes it to the menu)
inline std::atomic<bool> g_settingsNew{false}; // the phone changed settings (main.cpp tells the menu)

struct Cfg {
    bool enabled = false;
    std::string key;
};

inline Cfg readCfg() {
    Cfg c;
    try {
        std::ifstream f("sdmc:/config/CardsNX/companion.json");
        if (!f) return c;
        const auto j = nlohmann::json::parse(f, nullptr, false);
        if (!j.is_object()) return c;
        c.enabled = j.contains("enabled") && j["enabled"].is_boolean() && j["enabled"].get<bool>();
        if (j.contains("key") && j["key"].is_string()) c.key = j["key"].get<std::string>();
        bool hex = c.key.size() == 32;
        for (char ch : c.key) hex = hex && ((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'));
        if (!hex) c.enabled = false;
    } catch (...) {
        c.enabled = false;
    }
    return c;
}

inline std::string hex16(u64 v) {
    char buf[17];
    std::snprintf(buf, sizeof(buf), "%016lX", static_cast<unsigned long>(v));
    return buf;
}

// The software on this Switch, by name: HomeNX's icon cache knows every title it has seen.
inline std::vector<std::pair<u64, std::string>> knownGames() {
    std::vector<std::pair<u64, std::string>> out;
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(switchu::control_cache::kCacheDir, ec)) {
        const std::string file = e.path().filename().string();
        if (file.size() != 21 || file.compare(16, 5, ".meta") != 0) continue;
        const u64 tid = std::strtoull(file.substr(0, 16).c_str(), nullptr, 16);
        switchu::control_cache::Meta meta;
        if (!tid || !switchu::control_cache::readMeta(tid, meta)) continue;
        const char* name = meta.name[0] ? meta.name : meta.english_name;
        if (name[0]) out.emplace_back(tid, name);
    }
    return out;
}

inline std::string gamesJson() {
    std::string out = "{\"type\":\"games\",\"games\":[";
    bool first = true;
    for (const auto& [tid, name] : knownGames()) {
        out += std::string(first ? "" : ",") + "{\"tid\":\"" + hex16(tid) + "\",\"name\":" + jsonText(name) + "}";
        first = false;
    }
    return out + "]}";
}

// Today's date where the Switch is (for "played today").
inline int today() {
    TimeCalendarTime t{};
    TimeCalendarAdditionalInfo info{};
    if (R_FAILED(timeToCalendarTimeWithMyRule(static_cast<u64>(std::time(nullptr)), &t, &info))) return 0;
    return t.year * 10000 + t.month * 100 + t.day;
}

// Who's playing: the last user, else the first.
inline AccountUid user() {
    AccountUid uid{};
    if (R_SUCCEEDED(accountGetLastOpenedUser(&uid)) && accountUidIsValid(&uid)) return uid;
    AccountUid all[ACC_USER_LIST_SIZE]{};
    s32 n = 0;
    if (R_SUCCEEDED(accountListAllUsers(all, ACC_USER_LIST_SIZE, &n)) && n > 0) return all[0];
    return AccountUid{};
}

inline size_t base64(const u8* in, size_t n, char* out) {
    static constexpr char kAbc[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t k = 0;
    for (size_t i = 0; i < n; i += 3) {
        const u32 v = (static_cast<u32>(in[i]) << 16) | (i + 1 < n ? static_cast<u32>(in[i + 1]) << 8 : 0u)
                    | (i + 2 < n ? static_cast<u32>(in[i + 2]) : 0u);
        out[k++] = kAbc[(v >> 18) & 63];
        out[k++] = kAbc[(v >> 12) & 63];
        out[k++] = i + 1 < n ? kAbc[(v >> 6) & 63] : '=';
        out[k++] = i + 2 < n ? kAbc[v & 63] : '=';
    }
    return k;
}

// A JPEG to the phone, in parts of up to 96 KB of base64 (the relay takes 512 KB a message):
// {"type":"pic","kind":...,"key":...,<meta>"part":i,"parts":n,"data":"..."}; `meta` is more fields,
// each with its comma. All of it in newlib's heap.
inline bool sendPicture(Gateway& gw, const char* kind, const std::string& key, const std::string& meta, const u8* jpg, size_t n) {
    constexpr size_t kPart = 96 * 1024; // (a multiple of 4)
    const size_t textLen = (n + 2) / 3 * 4;
    char* text = static_cast<char*>(nlMalloc(textLen + 1));
    if (!text) return false;
    base64(jpg, n, text);
    const size_t parts = (textLen + kPart - 1) / kPart;
    const std::string head = std::string("{\"type\":\"pic\",\"kind\":\"") + kind + "\",\"key\":" + jsonText(key) + "," + meta;
    const size_t room = head.size() + 64;
    char* msg = static_cast<char*>(nlMalloc(room + kPart + 2));
    bool ok = msg != nullptr;
    for (size_t i = 0; ok && i < parts; ++i) {
        const size_t from = i * kPart, len = std::min(kPart, textLen - from);
        size_t k = static_cast<size_t>(std::snprintf(msg, room, "%s\"part\":%u,\"parts\":%u,\"data\":\"", head.c_str(),
                                                     static_cast<unsigned>(i), static_cast<unsigned>(parts)));
        std::memcpy(msg + k, text + from, len);
        k += len;
        msg[k++] = '"';
        msg[k++] = '}';
        ok = gw.sendText(msg, k);
    }
    nlFree(msg);
    nlFree(text);
    return ok;
}

// ---- The Album: screenshots by when they were taken (YYYYMMDDhhmmss and their number that second).
inline std::string shotKey(const CapsAlbumFileId& id) {
    const CapsAlbumFileDateTime& t = id.datetime;
    char key[24];
    std::snprintf(key, sizeof(key), "%04u%02u%02u%02u%02u%02u%02u", t.year, t.month, t.day, t.hour, t.minute, t.second, t.id);
    return key;
}

struct Shot {
    CapsAlbumEntry entry;
    std::string key;
};

// The screenshots and videos taken after `after` (and before `before`, when given: the phone
// asking for older ones): the newest `most` of them, oldest first (`most` 0: none, just the
// count). `count`, if given, gets how many there are.
inline constexpr u8 kAlbumKinds = CapsAlbumFileContentsFlag_ScreenShot | CapsAlbumFileContentsFlag_Movie;
inline bool isVideo(const CapsAlbumEntry& e) {
    return e.file_id.content == CapsAlbumFileContents_Movie || e.file_id.content == CapsAlbumFileContents_ExtraMovie;
}
inline std::vector<Shot> newShots(const std::string& after, size_t most, u64* count, const std::string& before = {}) {
    std::vector<Shot> out;
    if (count) *count = 0;
    if (R_FAILED(capsaInitialize())) return out;
    for (const CapsAlbumStorage storage : {CapsAlbumStorage_Nand, CapsAlbumStorage_Sd}) {
        u64 n = 0, got = 0;
        if (R_FAILED(capsaGetAlbumFileCountEx0(storage, kAlbumKinds, &n)) || n == 0) continue;
        if (count) *count += n;
        if (!most) continue;
        auto* list = static_cast<CapsAlbumEntry*>(nlCalloc(n, sizeof(CapsAlbumEntry)));
        if (!list) continue;
        if (R_SUCCEEDED(capsaGetAlbumFileListEx0(storage, kAlbumKinds, &got, list, n)))
            for (u64 i = 0; i < std::min(got, n); ++i) {
                std::string key = shotKey(list[i].file_id);
                if (key <= after || (!before.empty() && key >= before)) continue;
                if (out.size() < most) {
                    out.push_back({list[i], std::move(key)});
                    continue;
                }
                auto oldest = std::min_element(out.begin(), out.end(), [](const Shot& a, const Shot& b) { return a.key < b.key; });
                if (key > oldest->key) *oldest = {list[i], std::move(key)};
            }
        nlFree(list);
    }
    capsaExit();
    std::sort(out.begin(), out.end(), [](const Shot& a, const Shot& b) { return a.key < b.key; });
    return out;
}

// Each one as a "photo" picture with its game's name; the newest key sent back. A video goes as
// its Album thumbnail marked "video" (the video itself, tens of MB, plays on the Switch).
inline std::string sendShots(Gateway& gw, const std::vector<Shot>& shots, std::string newest) {
    for (const Shot& s : shots) {
        const bool video = isVideo(s.entry);
        const u64 size = video ? 0x50000 : s.entry.size;
        if (size && size <= 0x200000) {
            u8* jpg = static_cast<u8*>(nlMalloc(size));
            u64 got = 0;
            bool ok = false;
            if (jpg && R_SUCCEEDED(capsaInitialize())) {
                const Result rc = video ? capsaLoadAlbumFileThumbnail(&s.entry.file_id, &got, jpg, size)
                                        : capsaLoadAlbumFile(&s.entry.file_id, &got, jpg, size);
                ok = R_SUCCEEDED(rc) && got > 0 && got <= size;
                capsaExit();
            }
            if (ok) {
                const u64 app = s.entry.file_id.application_id;
                sendPicture(gw, "photo", s.key, std::string(video ? "\"video\":true," : "") + "\"game\":"
                            + jsonText(app ? gameName(app) : std::string()) + ",", jpg, got);
            }
            nlFree(jpg);
        }
        if (s.key > newest) newest = s.key;
    }
    return newest;
}

// ---- Profile: name, picture, friend code and play time.
inline void openFriends() {
    if (R_FAILED(friendsInitialize(FriendsServiceType_Administrator))) friendsInitialize(FriendsServiceType_System);
}

inline std::string friendCode(AccountUid uid) {
    std::string code;
    openFriends();
    auto* set = static_cast<FriendsUserSetting*>(nlCalloc(1, sizeof(FriendsUserSetting)));
    if (set && R_SUCCEEDED(friendsGetUserSetting(uid, set)))
        code.assign(set->friend_code, strnlen(set->friend_code, sizeof(set->friend_code)));
    nlFree(set);
    friendsExit();
    return code;
}

inline void sendProfile(Gateway& gw) {
    const AccountUid uid = user();
    std::string name;
    u8* avatar = nullptr;
    u32 avatarSize = 0;
    AccountProfile prof;
    if (accountUidIsValid(&uid) && R_SUCCEEDED(accountGetProfile(&prof, uid))) {
        AccountProfileBase base{};
        AccountUserData data{};
        if (R_SUCCEEDED(accountProfileGet(&prof, &data, &base))) name.assign(base.nickname, strnlen(base.nickname, sizeof(base.nickname)));
        u32 size = 0;
        if (R_SUCCEEDED(accountProfileGetImageSize(&prof, &size)) && size > 0 && size <= 0x40000
            && (avatar = static_cast<u8*>(nlMalloc(size))) && R_FAILED(accountProfileLoadImage(&prof, avatar, size, &avatarSize)))
            avatarSize = 0;
        accountProfileClose(&prof);
    }
    // Play time: this user's, every game HomeNX knows, the most played first.
    struct Played {
        u64 tid, minutes;
        s64 last;
        std::string name;
    };
    std::vector<Played> played;
    u64 total = 0;
    if (accountUidIsValid(&uid) && R_SUCCEEDED(pdmqryInitialize())) {
        for (auto& [tid, game] : knownGames()) {
            PdmPlayStatistics st{};
            if (R_FAILED(pdmqryQueryPlayStatisticsByApplicationIdAndUserAccountId(tid, uid, false, &st)) || !st.playtime) continue;
            const u64 minutes = st.playtime / 60'000'000'000ULL;
            const s64 last = st.last_timestamp_user && st.last_timestamp_user < 100'000'000ULL
                           ? static_cast<s64>(pdmPlayTimestampToPosix(static_cast<u32>(st.last_timestamp_user)))
                           : static_cast<s64>(st.last_timestamp_user);
            total += minutes;
            played.push_back({tid, minutes, last, std::move(game)});
        }
        pdmqryExit();
    }
    std::sort(played.begin(), played.end(), [](const Played& a, const Played& b) { return a.minutes > b.minutes; });
    std::string out = "{\"type\":\"profile\",\"name\":" + jsonText(name) + ",\"code\":" + jsonText(friendCode(uid))
                    + ",\"minutes\":" + std::to_string(total) + ",\"games\":" + std::to_string(played.size()) + ",\"top\":[";
    for (size_t i = 0; i < played.size() && i < 12; ++i)
        out += std::string(i ? "," : "") + "{\"tid\":\"" + hex16(played[i].tid) + "\",\"name\":" + jsonText(played[i].name)
             + ",\"minutes\":" + std::to_string(played[i].minutes) + ",\"last\":" + std::to_string(played[i].last) + "}";
    gw.sendText(out + "]}");
    if (avatarSize) sendPicture(gw, "avatar", "me", "", avatar, avatarSize);
    nlFree(avatar);
}

// ---- Friends: the console's list (the friends service keeps it offline too). The layouts and
// commands are FriendStore.cpp's (HomeNX's friends screen), which has the notes.
struct UserPresence {
    AccountUid uid;
    s64 lastOnline;
    u32 status;
    u8 samePresenceGroup;
    u8 pad[3];
    u8 appKeyValue[0xC0];
};
static_assert(sizeof(UserPresence) == 0xE0);

struct FriendImpl {
    AccountUid uid;
    u64 networkId;
    char nickname[0x21];
    u8 pad[7];
    UserPresence presence;
    u8 favourite;
    u8 isNew;
    u8 unknown[6];
    u8 valid;
    u8 reserved[0x200 - 0x129];
};
static_assert(sizeof(FriendImpl) == 0x200);

inline constexpr int kMaxFriends = 300;

inline Result getFriendList(Service* s, AccountUid uid, FriendImpl* list, s32& count, bool offsetFirst) {
    count = 0;
    if (!offsetFirst) {
        struct { AccountUid uid; u8 filter[0x10]; u64 pidPlaceholder; s32 offset; u32 pad; } in{uid, {}, 0, 0, 0};
        return serviceDispatchInOut(s, 10101, in, count, .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
                                    .buffers = {{list, sizeof(FriendImpl) * kMaxFriends}}, .in_send_pid = true);
    }
    struct { s32 offset; u32 pad; AccountUid uid; u8 filter[0x10]; u64 pidPlaceholder; } in{0, 0, uid, {}, 0};
    return serviceDispatchInOut(s, 10101, in, count, .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
                                .buffers = {{list, sizeof(FriendImpl) * kMaxFriends}}, .in_send_pid = true);
}

// The list, then the pictures the phone doesn't have yet (`have`: their ids).
inline void sendFriends(Gateway& gw, const std::vector<std::string>& have) {
    const AccountUid uid = user();
    auto* list = static_cast<FriendImpl*>(nlCalloc(kMaxFriends, sizeof(FriendImpl)));
    if (!list || !accountUidIsValid(&uid)) {
        nlFree(list);
        gw.sendText("{\"type\":\"friends\",\"friends\":[]}");
        return;
    }
    openFriends();
    Service* s = friendsGetServiceSession_IFriendsService();
    s32 count = 0;
    if (R_FAILED(getFriendList(s, uid, list, count, false)) || count == 0) getFriendList(s, uid, list, count, true);
    count = std::clamp(count, 0, kMaxFriends);
    std::string out = "{\"type\":\"friends\",\"friends\":[";
    for (s32 i = 0; i < count; ++i) {
        const FriendImpl& f = list[i];
        out += std::string(i ? "," : "") + "{\"id\":\"" + hex16(f.networkId) + "\",\"name\":"
             + jsonText(std::string(f.nickname, strnlen(f.nickname, sizeof(f.nickname)))) + ",\"status\":"
             + std::to_string(f.presence.status) + ",\"last\":" + std::to_string(f.presence.lastOnline)
             + ",\"fav\":" + (f.favourite ? "true" : "false") + "}";
    }
    gw.sendText(out + "]}");
    constexpr size_t kImage = 0x20000;
    u8* image = static_cast<u8*>(nlMalloc(kImage));
    for (s32 i = 0; image && i < count; ++i) {
        const std::string id = hex16(list[i].networkId);
        if (std::find(have.begin(), have.end(), id) != have.end()) continue;
        struct { AccountUid uid; u64 networkId; } in{uid, list[i].networkId};
        s32 size = 0;
        if (R_SUCCEEDED(serviceDispatchInOut(s, 10110, in, size, .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
                                             .buffers = {{image, kImage}}))
            && size > 0 && static_cast<size_t>(size) <= kImage)
            sendPicture(gw, "friend", id, "", image, static_cast<size_t>(size));
    }
    nlFree(image);
    nlFree(list);
    friendsExit();
}

// ---- Achievements: what HomeNX has awarded (config/CardsNX/achievements.txt) and what's left.
inline std::string achievementsJson() {
    namespace ach = switchu::achievements;
    const ach::Earned e = ach::load();
    std::map<u64, std::string> names;
    std::string out = std::string("{\"type\":\"achievements\",\"watching\":") + (switchu::daemon::achievements_watch::detail::g_started ? "true" : "false")
                    + ",\"hours\":" + std::to_string(e.totalSeconds / 3600) + ",\"played\":" + std::to_string(e.gamesPlayed) + ",\"earned\":[";
    bool first = true;
    for (const auto& [k, when] : e.when) {
        const size_t sp = k.find(' ');
        if (sp == std::string::npos) continue;
        const std::string who = k.substr(0, sp), id = k.substr(sp + 1);
        std::string game;
        if (who != "all") {
            const u64 tid = std::strtoull(who.c_str(), nullptr, 16);
            auto it = names.find(tid);
            if (it == names.end()) it = names.emplace(tid, gameName(tid)).first;
            game = it->second;
        }
        const ach::Milestone* m = ach::milestone(id.c_str());
        const std::string name = m ? std::string(m->name) : id.rfind("p.", 0) == 0 ? id.substr(2) : id;
        out += std::string(first ? "" : ",") + "{\"game\":" + jsonText(game) + ",\"name\":" + jsonText(name) + ",\"about\":"
             + jsonText(m ? m->about : "") + ",\"tier\":" + std::to_string(m ? static_cast<int>(m->tier) : 0)
             + ",\"when\":" + std::to_string(when) + "}";
        first = false;
    }
    out += "],\"left\":[";
    first = true;
    for (const ach::Milestone& m : ach::kOverall) {
        if (e.when.count(ach::overallKey(m.id))) continue;
        out += std::string(first ? "" : ",") + "{\"name\":" + jsonText(m.name) + ",\"about\":" + jsonText(m.about)
             + ",\"tier\":" + std::to_string(static_cast<int>(m.tier)) + "}";
        first = false;
    }
    return out + "]}";
}

// ---- Settings: a few of CardsNX's (its settings.json), changed through companion_set.json.
struct Knob {
    const char* key;
    int lo, hi, def; // lo -1: on or off
};
inline constexpr Knob kKnobs[] = {
    {"style", 0, 3, 0},           {"layout", 0, 1, 0},          {"accent", 0, 6, 0},         {"glass", 0, 2, 1},
    {"launchStyle", 0, 5, 0},     {"haze", 0, 80, 45},          {"musicVolume", 0, 100, 60}, {"soundVolume", 0, 100, 80},
    {"motion", -1, 1, 1},         {"bgMotion", -1, 1, 1},       {"clock24", -1, 1, 1},       {"showFree", -1, 1, 1},
    {"showTemp", -1, 1, 1},       {"music", -1, 1, 1},          {"shuffle", -1, 1, 0},       {"sounds", -1, 1, 1},
    {"notificationCards", -1, 1, 1},
};

inline nlohmann::json readJson(const char* path) {
    std::ifstream f(path);
    auto j = f ? nlohmann::json::parse(f, nullptr, false) : nlohmann::json();
    return j.is_object() ? j : nlohmann::json::object();
}

inline std::string settingsJson() {
    const auto cards = readJson(kCardsSettings), pending = readJson(kPhoneSettings);
    nlohmann::json values = nlohmann::json::object();
    for (const Knob& k : kKnobs) {
        const auto& from = pending.contains(k.key) ? pending : cards;
        if (k.lo < 0) values[k.key] = from.contains(k.key) && from[k.key].is_boolean() ? from[k.key].get<bool>() : k.def != 0;
        else values[k.key] = from.contains(k.key) && from[k.key].is_number_integer() ? from[k.key].get<int>() : k.def;
    }
    return nlohmann::json{{"type", "settings"}, {"values", values}}.dump();
}

inline bool setSetting(const nlohmann::json& m) {
    if (!m.contains("key") || !m["key"].is_string() || !m.contains("value")) return false;
    const std::string key = m["key"].get<std::string>();
    const auto& value = m["value"];
    for (const Knob& k : kKnobs) {
        if (key != k.key) continue;
        auto pending = readJson(kPhoneSettings);
        if (k.lo < 0 && value.is_boolean()) pending[k.key] = value.get<bool>();
        else if (k.lo >= 0 && value.is_number_integer()) pending[k.key] = std::clamp(value.get<int>(), k.lo, k.hi);
        else return false;
        std::ofstream(kPhoneSettings, std::ios::trunc) << pending.dump();
        g_settingsNew.store(true);
        return true;
    }
    return false;
}

// One message from the phone.
inline void answer(Gateway& gw, const std::string& text) {
    const auto m = nlohmann::json::parse(text, nullptr, false);
    if (!m.is_object() || !m.contains("cmd") || !m["cmd"].is_string()) return;
    const std::string cmd = m["cmd"].get<std::string>();
    auto str = [&](const char* k) { return m.contains(k) && m[k].is_string() ? m[k].get<std::string>() : std::string(); };
    if (cmd == "games") {
        gw.sendText(gamesJson());
    } else if (cmd == "launch") {
        const std::string tid = str("tid");
        const u64 id = tid.size() == 16 ? std::strtoull(tid.c_str(), nullptr, 16) : 0;
        if (id) {
            g_launch.store(id);
            gw.sendText("{\"type\":\"toast\",\"text\":\"Starting it on your Switch\"}");
        }
    } else if (cmd == "album") { // the new ones since `after`, or (Load older) the 12 before `before`
        auto key = [&](const char* name) {
            std::string k = str(name);
            return k.size() > 16 || k.find_first_not_of("0123456789") != std::string::npos ? std::string() : k;
        };
        const std::string after = key("after"), before = key("before");
        if (!before.empty()) sendShots(gw, newShots("", 12, nullptr, before), "");
        else sendShots(gw, newShots(after, after.empty() ? 12 : 24, nullptr), after);
    } else if (cmd == "profile") {
        sendProfile(gw);
    } else if (cmd == "friends") {
        std::vector<std::string> have;
        if (m.contains("have") && m["have"].is_array())
            for (const auto& id : m["have"])
                if (id.is_string() && have.size() < kMaxFriends) have.push_back(id.get<std::string>());
        sendFriends(gw, have);
    } else if (cmd == "achievements") {
        gw.sendText(achievementsJson());
    } else if (cmd == "settings") {
        gw.sendText(settingsJson());
    } else if (cmd == "set") {
        if (setSetting(m)) gw.sendText(settingsJson());
    }
}

inline void threadFunc(void*) {
    Gateway gw;
    Cfg cfg;
    bool pmUp = false, albumKnown = false;
    u64 cfgAt = 0, retryAt = 0, stateAt = 0, sentAt = 0, lastTick = 0, playedMs = 0, albumAt = 0, albumCount = 0;
    u64 seenTid = 0, hbAt = 0;
    long long sinceMs = 0;
    int failures = 0, day = 0;
    std::string lastSent, name, hbPath, albumNewest;
    std::vector<std::string> msgs;
    auto now = []() { return armTicksToNs(armGetSystemTick()) / 1'000'000ULL; };
    while (g_run.load()) {
        try {
            if (!switchu::sleep_network::keepConnection(g_asleep.load())) {
                // The relay closed for the sleep: the state sent every 25 s and the relay's
                // own traffic can wake the console from its sleep with Wi-Fi on (warm, the battery
                // going down). The phone sees it offline until the wake, then it's back at once.
                if (gw.isOpen()) gw.close();
                retryAt = 0;
                failures = 0;
                svcSleepThread(1'000'000'000ULL);
                continue;
            }
            const u64 t = now();
            if (t >= cfgAt) {
                cfg = readCfg();
                cfgAt = t + 10000;
            }
            if (!cfg.enabled) {
                if (gw.isOpen()) gw.close();
                svcSleepThread(1'000'000'000ULL);
                continue;
            }
            if (!pmUp) pmUp = R_SUCCEEDED(pmdmntInitialize()) && R_SUCCEEDED(pminfoInitialize());
            if (!ensureNet()) {
                svcSleepThread(5'000'000'000ULL);
                continue;
            }
            if (!gw.isOpen()) {
                if (t < retryAt) {
                    svcSleepThread(500'000'000ULL);
                    continue;
                }
                if (!gw.open(kRelayHost, "/switch?key=" + cfg.key)) {
                    ++failures;
                    retryAt = t + std::min<u64>(60000, 5000ULL * static_cast<u64>(failures));
                    continue;
                }
                failures = 0;
                lastSent.clear();
            }
            // Played today: counted here while software runs (since the Switch started).
            const u64 tid = pmUp ? runningGame() : 0;
            if (lastTick && tid) playedMs += std::min<u64>(t - lastTick, 5000);
            lastTick = t;
            if (const int d = today(); d && d != day) {
                day = d;
                playedMs = 0;
            }
            if (tid != seenTid) {
                seenTid = tid;
                sinceMs = static_cast<long long>(std::time(nullptr)) * 1000;
                name = tid ? gameName(tid) : std::string();
                hbPath.clear();
                hbAt = 0;
            }
            if (tid && t >= hbAt) { // homebrew: the .nro by its own name
                hbAt = t + 3000;
                const std::string nro = homebrewNow(sinceMs / 1000);
                if (nro != hbPath) {
                    hbPath = nro;
                    name = nro.empty() ? gameName(tid) : nroName(nro);
                }
            }
            if (t >= stateAt) {
                stateAt = t + 2000;
                u32 battery = 0;
                PsmChargerType charger = PsmChargerType_Unconnected;
                psmGetBatteryChargePercentage(&battery);
                psmGetChargerType(&charger);
                std::string playing = "null";
                if (tid)
                    playing = "{\"name\":" + jsonText(name.empty() ? std::string("a game") : name)
                            + (hbPath.empty() ? ",\"tid\":\"" + hex16(tid & ~0xFFFULL) + "\"" : std::string())
                            + ",\"since\":" + std::to_string(sinceMs) + "}";
                const std::string state = "{\"type\":\"state\",\"playing\":" + playing + ",\"battery\":" + std::to_string(battery)
                                        + ",\"charging\":" + (charger != PsmChargerType_Unconnected ? "true" : "false")
                                        + ",\"todayMinutes\":" + std::to_string(playedMs / 60000) + "}";
                // Sent when it changes, and every 25 s anyway (it keeps the connection alive).
                if (state != lastSent || t - sentAt > 25000) {
                    gw.sendText(state);
                    lastSent = state;
                    sentAt = t;
                }
            }
            // A new screenshot goes to the phone straight away (one it misses, it asks for later).
            if (t >= albumAt) {
                albumAt = t + 5000;
                u64 count = 0;
                newShots("", 0, &count);
                if (!albumKnown) {
                    const auto last = newShots("", 1, nullptr);
                    albumNewest = last.empty() ? std::string() : last.back().key;
                    albumKnown = true;
                } else if (count > albumCount) {
                    albumNewest = sendShots(gw, newShots(albumNewest, 6, nullptr), albumNewest);
                }
                albumCount = count;
            }
            msgs.clear();
            if (!gw.poll(msgs)) {
                ++failures;
                retryAt = now() + std::min<u64>(60000, 5000ULL * static_cast<u64>(failures));
                continue;
            }
            for (const std::string& m : msgs) answer(gw, m);
            svcSleepThread(200'000'000ULL);
        } catch (...) {
            gw.close();
            retryAt = now() + 30000;
            svcSleepThread(1'000'000'000ULL);
        }
    }
    gw.close();
    if (pmUp) {
        pminfoExit();
        pmdmntExit();
    }
}

} // namespace detail

inline u64 takeLaunch() { return detail::g_launch.exchange(0); }
inline bool takeSettingsNews() { return detail::g_settingsNew.exchange(false); }

inline void start() {
    if (detail::g_started) return;
    detail::g_run.store(true);
    static void* stack = _memalign_r(_REENT, 0x1000, 0x40000); // (newlib's heap, as the Discord status's)
    if (stack && R_SUCCEEDED(threadCreate(&detail::g_thread, detail::threadFunc, nullptr, stack, 0x40000, 0x3F, -2))
        && R_SUCCEEDED(threadStart(&detail::g_thread))) {
        detail::g_started = true;
    }
}

// The console goes to sleep (true) or has woken (false).
inline void setAsleep(bool asleep) { detail::g_asleep.store(asleep); }

inline void stop() {
    if (!detail::g_started) return;
    detail::g_run.store(false);
    threadWaitForExit(&detail::g_thread);
    threadClose(&detail::g_thread);
    detail::g_started = false;
}

} // namespace switchu::daemon::companion

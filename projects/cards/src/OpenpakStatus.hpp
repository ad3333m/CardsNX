#pragma once

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <string>

namespace cards {

constexpr const char* kOpenPakBaseUrl = "https://openpak.org";
constexpr const char* kOpenPakStatusPath = "/api/v1/status";
constexpr const char* kOpenPakHostsMarker = "# >>> openpak >>>";
constexpr std::uint64_t kOpenPakPatcherTitleId = 0x01FE000000000000ULL;

inline bool isSwitchNamespace(const std::string& ns) {
    if (ns.size() != 6) return false;
    static constexpr char kSwitch[] = "switch";
    for (std::size_t i = 0; i < 6; ++i) {
        if (static_cast<char>(std::tolower(static_cast<unsigned char>(ns[i]))) != kSwitch[i]) return false;
    }
    return true;
}

inline bool parseHexTitleId(const std::string& text, std::uint64_t& idOut) {
    if (text.empty() || text.size() > 16) return false;
    for (unsigned char ch : text) {
        if (!std::isxdigit(ch)) return false;
    }
    char* end = nullptr;
    const std::uint64_t id = std::strtoull(text.c_str(), &end, 16);
    if (!id || end != text.c_str() + text.size()) return false;
    idOut = id;
    return true;
}

// Parses https://openpak.org/api/v1/status into Switch per-title counts and
// total Switch players online. Non-Switch namespaces (Wii U, 3DS, PS3, etc.)
// are ignored. Returns false without modifying outputs on malformed payloads.
inline bool parseOpenpakStatus(const std::string& body, std::map<std::uint64_t, int>& out,
                               int* totalOut = nullptr) {
    try {
        const auto j = nlohmann::json::parse(body);
        if (!j.is_object()) return false;

        const bool hasTitles = j.contains("titles") && j["titles"].is_array();
        const bool hasNetworks = j.contains("networks") && j["networks"].is_array();
        if (!hasTitles && !hasNetworks) return false;

        std::map<std::uint64_t, int> parsed;
        int titleSum = 0;
        if (hasTitles) {
            for (const auto& row : j["titles"]) {
                if (!row.is_object()) continue;
                if (!row.contains("namespace") || !row["namespace"].is_string()) continue;
                if (!isSwitchNamespace(row["namespace"].get<std::string>())) continue;
                if (!row.contains("title_id") || !row["title_id"].is_string()) continue;
                if (!row.contains("players") || !row["players"].is_number_integer()) continue;
                std::uint64_t id = 0;
                if (!parseHexTitleId(row["title_id"].get<std::string>(), id)) continue;
                const int players = row["players"].get<int>();
                if (players <= 0) continue;
                parsed[id] += players;
                titleSum += players;
            }
        }

        int total = titleSum;
        if (hasNetworks) {
            int switchNet = 0;
            for (const auto& net : j["networks"]) {
                if (!net.is_object()) continue;
                if (!net.contains("namespace") || !net["namespace"].is_string()) continue;
                if (!isSwitchNamespace(net["namespace"].get<std::string>())) continue;
                if (!net.contains("players") || !net["players"].is_number_integer()) continue;
                switchNet = std::max(0, net["players"].get<int>());
                break;
            }
            total = std::max(switchNet, titleSum);
        }

        out = std::move(parsed);
        if (totalOut) *totalOut = total;
        return true;
    } catch (...) {
        return false;
    }
}

inline bool hasOpenpakHostsMarker(const std::string& hostsText) {
    return hostsText.find(kOpenPakHostsMarker) != std::string::npos;
}

// Chooses the top-bar online total: when the console is configured for OpenPak,
// OpenPak's Switch total is used exclusively; otherwise LinkSol's total is kept
// as upstream default, falling back to OpenPak only if LinkSol didn't answer.
inline int selectOnlineTotal(bool onOpenPak, int linksolTotal, int openpakTotal,
                             const std::map<std::uint64_t, int>& counts, bool& fromLinksolOut) {
    if (!onOpenPak && linksolTotal >= 0) {
        fromLinksolOut = true;
        return linksolTotal;
    }
    fromLinksolOut = false;
    if (openpakTotal >= 0) return openpakTotal;
    int sum = 0;
    for (const auto& p : counts) sum += p.second;
    return sum;
}

} // namespace cards

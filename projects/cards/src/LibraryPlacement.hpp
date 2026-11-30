#pragma once
#include <nlohmann/json.hpp>
#include <charconv>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace cards::placement {
constexpr bool forwarder(bool homebrew, bool hasPath, bool hasAction) {
    return homebrew && !hasPath && !hasAction;
}
constexpr bool forwarderOnGames(bool enabled, bool explicitlyIn, bool explicitlyOut, bool media) {
    return !explicitlyOut && !media && (explicitlyIn || enabled);
}
inline std::vector<std::uint64_t> layoutOrder(const nlohmann::json& j) {
    std::vector<std::uint64_t> result;
    std::set<std::uint64_t> seen;
    if (!j.is_object() || !j.contains("slots") || !j["slots"].is_array()) return result;
    for (const auto& slot : j["slots"]) {
        std::uint64_t id = 0;
        if (slot.is_string()) {
            const auto& s = slot.get_ref<const std::string&>();
            const auto parsed = std::from_chars(s.data(), s.data() + s.size(), id, 16);
            if (parsed.ec != std::errc{} || parsed.ptr != s.data() + s.size()) continue;
        } else if (slot.is_number_unsigned()) {
            id = slot.get<std::uint64_t>();
        } else if (slot.is_number_integer()) {
            const auto signedId = slot.get<std::int64_t>();
            if (signedId > 0) id = static_cast<std::uint64_t>(signedId);
        }
        if (id && seen.insert(id).second) result.push_back(id);
    }
    return result;
}
}

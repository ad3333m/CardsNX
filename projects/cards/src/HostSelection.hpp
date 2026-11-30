#pragma once
#include <cstdint>

namespace cards {
struct HostCandidate {
    std::uint64_t id = 0;
    bool official = false;
    bool knownLaunchable = false;
};
// Prefer verified launchable software, then official titles, then a stable
// ID tie-breaker. Display sort and custom collection order cannot affect it.
constexpr bool preferHost(HostCandidate next, HostCandidate best) {
    if (!next.id) return false;
    if (!best.id) return true;
    if (next.knownLaunchable != best.knownLaunchable) return next.knownLaunchable;
    if (next.official != best.official) return next.official;
    return next.id < best.id;
}
}

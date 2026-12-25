#pragma once

#include <cstdint>

// What HOME's network does while the console sleeps. With Wi-Fi on, a socket
// left open lets the server's packets wake the console again and again: it
// stays half awake, warm, and the battery goes down (CardsNX#51).
namespace switchu::sleep_network {

// A worker's kept-alive connections: closed once when the console falls
// asleep, and again after any work done while asleep.
class ConnectionDropGate {
public:
    // True when the caller should close its connections now.
    bool shouldDrop(bool asleep) {
        if (!asleep) {
            m_dropped = false;
            return false;
        }
        if (m_dropped) return false;
        m_dropped = true;
        return true;
    }
    // Work was done (it may have opened connections again).
    void workDone() { m_dropped = false; }

private:
    bool m_dropped = false;
};

inline constexpr std::uint64_t kCountsEveryMs = 180000;       // Nextendo's player counts: every 3 minutes
inline constexpr std::uint64_t kCountsOfflineRetryMs = 30000; // no internet yet: asked again in 30 s

// Nextendo's player counts are due (the caller then asks nifm whether it's online).
constexpr bool countsDue(bool netUp, bool asleep, bool wanted, std::uint64_t nowMs, std::uint64_t dueAtMs) {
    return netUp && !asleep && wanted && nowMs >= dueAtMs;
}

struct CountsPlan {
    bool fetch;             // ask Nextendo now
    std::uint64_t nextAtMs; // when they're due next
};

// Due: fetched only when the console is online; just after a wake (Wi-Fi still
// coming back) every request failed with "couldn't resolve host".
constexpr CountsPlan planCounts(bool online, std::uint64_t nowMs) {
    return online ? CountsPlan{true, nowMs + kCountsEveryMs} : CountsPlan{false, nowMs + kCountsOfflineRetryMs};
}

// A persistent connection (the daemon's Discord status gateway, the companion
// app's relay): kept open only while the console is awake.
constexpr bool keepConnection(bool asleep) { return !asleep; }

} // namespace switchu::sleep_network

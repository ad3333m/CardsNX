#include <switchu/sleep_network_policy.hpp>
#include <cassert>

int main() {
    using namespace switchu::sleep_network;

    // Kept-alive connections: closed once per sleep, not on every pass.
    ConnectionDropGate gate;
    assert(!gate.shouldDrop(false)); // awake: kept
    assert(gate.shouldDrop(true));   // falls asleep: closed
    assert(!gate.shouldDrop(true));  // still asleep: nothing more to close
    gate.workDone();                 // a picture job done asleep may reopen some
    assert(gate.shouldDrop(true));   // closed again after it
    assert(!gate.shouldDrop(true));
    assert(!gate.shouldDrop(false)); // wakes: kept
    assert(gate.shouldDrop(true));   // the next sleep closes them again

    // Nextendo's counts: never asleep, never before they're due, only when shown.
    assert(!countsDue(true, true, true, 10000, 0));
    assert(!countsDue(true, false, true, 999, 1000));
    assert(!countsDue(true, false, false, 2000, 1000));
    assert(!countsDue(false, false, true, 2000, 1000));
    assert(countsDue(true, false, true, 1000, 1000));

    // Due but offline (just woken): nothing fetched, asked again in 30 s.
    constexpr CountsPlan offline = planCounts(false, 5000);
    static_assert(!offline.fetch && offline.nextAtMs == 5000 + kCountsOfflineRetryMs);
    // Online: fetched, next in 3 minutes.
    constexpr CountsPlan online = planCounts(true, 5000);
    static_assert(online.fetch && online.nextAtMs == 5000 + kCountsEveryMs);
    assert(!countsDue(true, false, true, 5000 + kCountsOfflineRetryMs - 1, offline.nextAtMs));
    assert(countsDue(true, false, true, 5000 + kCountsOfflineRetryMs, offline.nextAtMs));

    // The daemon's gateway and relay: open only while awake.
    static_assert(keepConnection(false));
    static_assert(!keepConnection(true));
    return 0;
}

#include <switchu/idle_worker_policy.hpp>
#include <cassert>
int main() {
    using namespace switchu::idle_worker;
    static_assert(statusInterval(0) == 5000);
    static_assert(statusInterval(55) == 5000);
    static_assert(statusInterval(56) == 4050);
    static_assert(statusInterval(59) == 1050);
    static_assert(statusInterval(255) == 1050);
    static_assert(waitMs(100, 50) == 0);
    static_assert(waitMs(100, 100) == 0);
    static_assert(waitMs(100, 101) == 1);
    static_assert(waitMs(100, 100'000) == 30'000);
    static_assert(countsWait(100, 50, false) == 30'000);
    static_assert(countsWait(100, 50, true) == 0);
    for (unsigned s = 0; s < 60; ++s)
        assert(statusInterval(s) >= 1000 && statusInterval(s) <= 5000);
}

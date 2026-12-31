#ifdef NDEBUG
#undef NDEBUG
#endif

#include "platform/StrengthChangeLog.h"

#include <cassert>
#include <chrono>

int main() {
    using asb::platform::SessionStrengths;
    using asb::platform::StrengthChangeLog;
    using namespace std::chrono_literals;
    const auto start = StrengthChangeLog::Clock::time_point{} + 1h;

    StrengthChangeLog log(SessionStrengths{100, 100, false, false});
    log.observe({100, 100, false, false}, start);
    assert(!log.settled(start + 5s));
    assert(!log.flush());

    for (unsigned int step = 1; step <= 100; ++step) {
        const auto now = start + step * 20ms;
        log.observe({100, 100 - step, false, false}, now);
        assert(!log.settled(now));
    }
    log.observe({100, 0, false, false}, start + 2900ms);
    assert(!log.settled(start + 2999ms));
    assert(log.settled(start + 3000ms) ==
           "Live strength change: triggers 100%, vibration 100% -> 0%");
    assert(!log.settled(start + 10s));

    log.observe({0, 0, false, false}, start + 11s);
    log.observe({100, 0, false, false}, start + 11500ms);
    assert(!log.settled(start + 13s));

    log.observe({100, 0, true, false}, start + 14s);
    assert(log.settled(start + 15s) ==
           "Live strength change: triggers 100% -> 100% (off), vibration 0%");
    log.observe({150, 80, false, true}, start + 16s);
    assert(log.flush() ==
           "Live strength change: triggers 100% (off) -> 150%, vibration 0% -> 80% (off)");
    assert(!log.settled(start + 20s));
    return 0;
}

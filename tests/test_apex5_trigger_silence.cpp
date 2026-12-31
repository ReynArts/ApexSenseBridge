#include "dualsense/DualSenseInput.h"
#include "flydigi/Apex5Input.h"
#include "platform/PhysicalInputFreshnessWatchdog.h"
#include "platform/XInputMapping.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <iostream>
#include <optional>
#include <string_view>

namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using asb::dualsense::DualSenseInputState;
namespace button = asb::dualsense::button;

struct Triggers {
    std::uint8_t l2 = 0;
    std::uint8_t r2 = 0;
};

using Finger = std::function<Triggers(std::chrono::milliseconds)>;

struct Outcome {
    int l2Releases = 0;
    int r2Releases = 0;
    int l2Presses = 0;
    int r2Presses = 0;
    std::optional<std::chrono::milliseconds> l2ReleasedAt;
    std::optional<std::chrono::milliseconds> r2ReleasedAt;
    std::uint64_t holds = 0;
    DualSenseInputState last{};
};

DualSenseInputState vendorReport(Triggers held) {
    DualSenseInputState state{};
    asb::platform::mergeIndependentTriggers(held.l2, held.r2, state);
    return state;
}

DualSenseInputState mappedReport(Triggers held) {
    const int balance = static_cast<int>(held.l2) - held.r2;
    return vendorReport({static_cast<std::uint8_t>(balance > 0 ? balance : 0),
                         static_cast<std::uint8_t>(balance < 0 ? -balance : 0)});
}

Outcome play(const Finger& finger,
             std::chrono::milliseconds silenceStart,
             std::chrono::milliseconds silenceEnd,
             bool mappedSilentToo = false) {
    asb::flydigi::Apex5InputComposer composer;
    asb::platform::IndependentTriggerStreamFreshness freshness;
    const auto origin = Clock::time_point{} + 1h;
    std::optional<DualSenseInputState> vendor;
    Clock::time_point vendorAt{};
    Outcome outcome;
    bool l2 = false;
    bool r2 = false;
    for (auto elapsed = 0ms; elapsed < silenceEnd + 200ms; elapsed += 2ms) {
        const auto now = origin + elapsed;
        const bool silent = elapsed >= silenceStart && elapsed < silenceEnd;
        if (!(silent && mappedSilentToo)) {
            const auto state = composer.compose(
                mappedReport(finger(elapsed)),
                freshness.ready(now) ? vendor : std::nullopt,
                vendor ? now - vendorAt : Clock::duration::max(), 100, 0);
            const bool nextL2 = (state.buttons & button::kL2) != 0;
            const bool nextR2 = (state.buttons & button::kR2) != 0;
            if (elapsed >= silenceStart) {
                if (l2 && !nextL2) {
                    ++outcome.l2Releases;
                    outcome.l2ReleasedAt = elapsed;
                }
                if (r2 && !nextR2) {
                    ++outcome.r2Releases;
                    outcome.r2ReleasedAt = elapsed;
                }
                if (!l2 && nextL2) ++outcome.l2Presses;
                if (!r2 && nextR2) ++outcome.r2Presses;
            }
            l2 = nextL2;
            r2 = nextR2;
            outcome.last = state;
        }
        if (!silent) {
            vendor = vendorReport(finger(elapsed));
            vendorAt = now;
            freshness.observe(now);
        }
    }
    outcome.holds = composer.triggerSilenceHolds();
    return outcome;
}

int failures = 0;

void check(bool condition, std::string_view name, const Outcome& outcome) {
    std::cout << (condition ? "ok   " : "FAIL ") << name
              << " l2_releases=" << outcome.l2Releases
              << " r2_releases=" << outcome.r2Releases
              << " l2_presses=" << outcome.l2Presses
              << " r2_presses=" << outcome.r2Presses
              << " holds=" << outcome.holds << " end=" << int(outcome.last.l2) << "," << int(outcome.last.r2) << "\n";
    if (!condition) ++failures;
}

bool untouched(const Outcome& outcome) {
    return outcome.l2Releases == 0 && outcome.r2Releases == 0 &&
           outcome.l2Presses == 0 && outcome.r2Presses == 0;
}

std::uint8_t ramp(std::chrono::milliseconds elapsed, std::chrono::milliseconds start,
                  std::chrono::milliseconds duration, int from, int to) {
    if (elapsed <= start) return static_cast<std::uint8_t>(from);
    if (elapsed >= start + duration) return static_cast<std::uint8_t>(to);
    return static_cast<std::uint8_t>(
        from + (to - from) * (elapsed - start).count() / duration.count());
}

}

int main() {
    const Finger bowHeld = [](auto) { return Triggers{255, 255}; };
    const Finger bowUneven = [](auto) { return Triggers{255, 180}; };

    for (const auto length : {60ms, 120ms, 240ms, 300ms, 500ms, 827ms}) {
        const auto even = play(bowHeld, 200ms, 200ms + length);
        std::cout << length.count() << " ms: ";
        check(untouched(even) && even.holds == (length >= 250ms ? 1U : 0U), "bow held", even);
        const auto uneven = play(bowUneven, 200ms, 200ms + length);
        std::cout << length.count() << " ms: ";
        check(untouched(uneven), "bow held unevenly", uneven);
        const auto total = play(bowHeld, 200ms, 200ms + length, true);
        std::cout << length.count() << " ms: ";
        check(untouched(total), "bow held, both streams silent", total);
    }

    const auto easing = play([](auto at) {
        return Triggers{255, ramp(at, 220ms, 40ms, 255, 150)};
    }, 200ms, 400ms);
    check(untouched(easing), "string eased while held", easing);

    const auto drawing = play([](auto at) {
        return Triggers{255, ramp(at, 220ms, 60ms, 40, 255)};
    }, 200ms, 400ms);
    check(untouched(drawing), "string drawn from a light press", drawing);

    const auto shot = play([](auto at) {
        return Triggers{255, ramp(at, 300ms, 30ms, 255, 0)};
    }, 200ms, 600ms);
    check(shot.r2Releases == 1 && shot.r2Presses == 0 && shot.l2Releases == 0 &&
              shot.r2ReleasedAt && *shot.r2ReleasedAt <= 340ms,
          "shot during a silence", shot);

    const auto aimDropped = play([](auto at) {
        return Triggers{ramp(at, 300ms, 30ms, 255, 0), 255};
    }, 200ms, 600ms);
    check(aimDropped.l2Releases == 1 && aimDropped.l2Presses == 0 &&
              aimDropped.r2Releases == 0 &&
              aimDropped.l2ReleasedAt && *aimDropped.l2ReleasedAt <= 340ms,
          "aim dropped during a silence", aimDropped);

    const auto bothReleased = play([](auto at) {
        return at < 300ms ? Triggers{255, 180} : Triggers{0, 0};
    }, 200ms, 600ms);
    check(bothReleased.l2Releases == 1 && bothReleased.r2Releases == 1 &&
              bothReleased.l2Presses == 0 && bothReleased.r2Presses == 0 &&
              *bothReleased.l2ReleasedAt <= 630ms && *bothReleased.r2ReleasedAt <= 630ms,
          "both released during a silence", bothReleased);

    const auto lost = play(bowHeld, 200ms, 1600ms);
    check(lost.l2Releases == 1 && lost.r2Releases == 1 &&
              *lost.l2ReleasedAt <= 1210ms &&
              lost.last.l2 == 255 && lost.last.r2 == 255,
          "stream lost for good is not held", lost);

    std::cout << "apex5_trigger_silence failures=" << failures << "\n";
    return failures == 0 ? 0 : 1;
}

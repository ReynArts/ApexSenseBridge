#ifdef NDEBUG
#undef NDEBUG
#endif

#include "cli/DualBridgePlan.h"
#include "core/DualRumbleMirror.h"

#include <algorithm>
#include <cassert>
#include <iostream>
#include <string>
#include <vector>

using asb::cli::childBridgeArguments;
using asb::cli::DualBridgeCandidate;
using asb::cli::selectDualBridgePair;
using asb::cli::singleBridgeArguments;
using asb::core::DualRumbleSample;
using asb::core::mirroredRumble;

int main() {
    using Arguments = std::vector<std::string>;
    using Pair = std::vector<std::size_t>;

    const Arguments tray{
        "--touchpad-profile", "none", "--rumble", "--audio-routing", "--audio-output", "speakers",
        "--audio-haptics", "--audio-haptics-strength", "80", "--apex-profile", "2",
        "--device-path", "second", "--no-rumble-mirror",
        "--controller-calibration", "apex5:100:100:10:1:1:100:100:100",
        "--session-token", "0123", "--session-owner-pid", "42"};

    auto unchanged = tray;
    unchanged.erase(std::find(unchanged.begin(), unchanged.end(), "--no-rumble-mirror"));
    unchanged.insert(unchanged.begin(), "bridge-triggers");
    assert(singleBridgeArguments(tray) == unchanged);

    assert((childBridgeArguments(tray, "first") == Arguments{
        "bridge-triggers", "--touchpad-profile", "none", "--rumble",
        "--controller-calibration", "apex5:100:100:10:1:1:100:100:100",
        "--device-path", "first", "--parallel-child"}));

    const DualBridgeCandidate first{"a", L"container-a", true};
    const DualBridgeCandidate second{"b", L"container-b", true};
    const DualBridgeCandidate third{"c", L"", true};
    const DualBridgeCandidate asleep{"d", L"container-d", false};
    const DualBridgeCandidate sameController{"e", L"container-a", true};
    assert(selectDualBridgePair({}, "").empty());
    assert(selectDualBridgePair({first}, "").empty());
    assert(selectDualBridgePair({first, asleep}, "").empty());
    assert(selectDualBridgePair({first, sameController}, "").empty());
    assert((selectDualBridgePair({first, second}, "") == Pair{0, 1}));
    assert((selectDualBridgePair({first, second}, "b") == Pair{1, 0}));
    assert((selectDualBridgePair({first, second, third}, "c") == Pair{2, 0}));
    assert((selectDualBridgePair({asleep, first, second}, "d") == Pair{1, 2}));

    const std::uint64_t now = 1000000;
    const DualRumbleSample silent{};
    const DualRumbleSample playing{now - 1000, now - 1000, 40, 90};
    const auto mirrored = mirroredRumble(silent, playing, now);
    assert(mirrored.left == 40 && mirrored.right == 90);
    const auto stopped = mirroredRumble(silent, {now, now - 10, 0, 0}, now);
    assert(stopped.left == 0 && stopped.right == 0);
    const auto stale = mirroredRumble(silent, {now - 6000, now - 6000, 40, 90}, now);
    assert(stale.left == 0 && stale.right == 0);
    const auto ownRumble = mirroredRumble({now, now - 60000, 0, 0}, playing, now);
    assert(ownRumble.left == 0 && ownRumble.right == 0);
    const auto forgotten = mirroredRumble({now, now - 400000, 0, 0}, playing, now);
    assert(forgotten.left == 40 && forgotten.right == 90);

#ifdef _WIN32
    asb::core::DualRumbleMirror owner, left, right;
    const std::string name = "Local\\ASB.DualBridgeTest." + std::to_string(GetCurrentProcessId());
    assert(owner.create(name) && left.open(name, 0) && right.open(name, 1));
    left.publish(12, 34);
    assert(right.other().left == 12 && right.other().right == 34 && right.other().lastActiveMs != 0);
    assert(right.own().timestampMs == 0);
    owner.clear(0);
    assert(right.other().left == 0 && right.other().timestampMs == 0);
#endif

    std::cout << "Dual bridge tests passed.\n";
    return 0;
}

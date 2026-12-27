#ifdef NDEBUG
#undef NDEBUG
#endif

#include "dualsense/TouchpadStickMapper.h"
#include "flydigi/Apex6Imu.h"

#include <cassert>
#include <cstdint>

using namespace asb::dualsense;
namespace apex6 = asb::flydigi::apex6;

namespace {

DualSenseInputState sticks(int lx, int ly, int rx, int ry) {
    DualSenseInputState state;
    state.lx = static_cast<std::uint8_t>(lx);
    state.ly = static_cast<std::uint8_t>(ly);
    state.rx = static_cast<std::uint8_t>(rx);
    state.ry = static_cast<std::uint8_t>(ry);
    return state;
}

} // namespace

int main() {
    // Mode names used by the CLI, Tray setting and telemetry.
    assert(parseTouchpadStickMode("off") == TouchpadStickMode::Off);
    assert(parseTouchpadStickMode("CENTER") == TouchpadStickMode::Center);
    assert(parseTouchpadStickMode("split") == TouchpadStickMode::Split);
    assert(parseTouchpadStickMode("sides") == TouchpadStickMode::Split);
    assert(!parseTouchpadStickMode("both"));
    assert(!parseTouchpadStickMode(""));
    assert(touchpadStickModeName(TouchpadStickMode::Off) == "off");
    assert(touchpadStickModeName(TouchpadStickMode::Center) == "center");
    assert(touchpadStickModeName(TouchpadStickMode::Split) == "split");

    // Two activation modes: Hold (legacy) and Toggle (press to switch).
    assert(parseTouchpadStickActivation("hold") == TouchpadStickActivation::Hold);
    assert(parseTouchpadStickActivation("HELD") == TouchpadStickActivation::Hold);
    assert(parseTouchpadStickActivation("toggle") == TouchpadStickActivation::Toggle);
    assert(parseTouchpadStickActivation("TOGGLE") == TouchpadStickActivation::Toggle);
    assert(parseTouchpadStickActivation("press") == TouchpadStickActivation::Toggle);
    assert(parseTouchpadStickActivation("tap") == TouchpadStickActivation::Toggle);
    assert(!parseTouchpadStickActivation("auto"));
    assert(!parseTouchpadStickActivation(""));
    assert(touchpadStickActivationName(TouchpadStickActivation::Hold) == "hold");
    assert(touchpadStickActivationName(TouchpadStickActivation::Toggle) == "toggle");

    // Modifier-button selection: one button, several buttons, all, none.
    {
        assert(parseTouchpadStickButtons("LM") == kTouchpadStickButtonLM);
        assert(parseTouchpadStickButtons("m1") == kTouchpadStickButtonM1);
        assert(parseTouchpadStickButtons("LM,RM") ==
               (kTouchpadStickButtonLM | kTouchpadStickButtonRM));
        assert(parseTouchpadStickButtons("m4, Turbo; fn+rm") ==
               (kTouchpadStickButtonM4 | kTouchpadStickButtonTurbo |
                kTouchpadStickButtonFn | kTouchpadStickButtonRM));
        assert(parseTouchpadStickButtons("all") == kAllTouchpadStickButtons);
        assert(parseTouchpadStickButtons("ALL") == kAllTouchpadStickButtons);
        assert(parseTouchpadStickButtons("none") == 0);
        assert(parseTouchpadStickButtons("none") == std::uint16_t{0});
        assert(!parseTouchpadStickButtons(""));
        assert(!parseTouchpadStickButtons("LM,UNKNOWN"));
        assert(!parseTouchpadStickButtons(",,"));
        assert(formatTouchpadStickButtons(0) == "none");
        assert(formatTouchpadStickButtons(kTouchpadStickButtonLM) == "LM");
        assert(formatTouchpadStickButtons(kTouchpadStickButtonM4 |
                                          kTouchpadStickButtonLM) == "M4,LM");
        assert(formatTouchpadStickButtons(kAllTouchpadStickButtons) ==
               "M1,M2,M3,M4,LM,RM,FN,TURBO");
        for (std::uint8_t raw = 0; raw < 4; ++raw) {
            assert(touchpadStickButtonsFromRaw(raw, 0) == 0);
        }
        assert(touchpadStickButtonsFromRaw(
                   apex6::kOperatorExtraM1 | apex6::kOperatorExtraM4 |
                       apex6::kOperatorExtraLM | apex6::kOperatorExtraRM,
                   apex6::kOperatorSystemFn) ==
               (kTouchpadStickButtonM1 | kTouchpadStickButtonM4 |
                kTouchpadStickButtonLM | kTouchpadStickButtonRM |
                kTouchpadStickButtonFn));
        assert(touchpadStickButtonsFromRaw(
                   0xFF, apex6::kOperatorSystemFn | apex6::kOperatorSystemTurbo) ==
               kAllTouchpadStickButtons);
        // TouchpadStickButtonsFromRaw ignores the Guide bit and other system bits.
        assert(touchpadStickButtonsFromRaw(0x03, 0x0C) == 0);

        // Regression: the available-stream wrapper used `stream && mask`,
        // which collapsed every non-zero button mask to the boolean 1 and so
        // made LM/RM/M2-M4/TURBO look like M1 to the selection filter.
        assert(touchpadStickButtonMaskOrNone(true, 0x10) ==
               kTouchpadStickButtonLM);
        assert(touchpadStickButtonMaskOrNone(true, 0x80) ==
               kTouchpadStickButtonTurbo);
        assert(touchpadStickButtonMaskOrNone(true, kAllTouchpadStickButtons) ==
               kAllTouchpadStickButtons);
        assert(touchpadStickButtonMaskOrNone(false, 0x10) == 0);
        assert(touchpadStickButtonMaskOrNone(true, 0) == 0);
    }

    // Off never touches the touchpad.
    {
        TouchpadStickMapper mapper(TouchpadStickMode::Off);
        auto state = sticks(255, 128, 0, 128);
        assert(!mapper.apply(state, true));
        assert(!state.touch1Active && !state.touch2Active);
        assert(!mapper.touchActive());
    }

    // Center: two independent touch points, both start at the centre and each
    // stick can travel over the whole pad. Both sticks work at the same time.
    {
        TouchpadStickMapper mapper;
        auto state = sticks(128, 128, 128, 128);
        assert(!mapper.apply(state, true)); // held modifier alone: no tap
        assert(!state.touch1Active && !state.touch2Active);

        state = sticks(255, 128, 128, 128);
        assert(mapper.apply(state, true)); // left stick: touch-down at the centre
        assert(state.touch1Active && state.touch1X == 960 && state.touch1Y == 540);
        assert(!state.touch2Active);
        assert(mapper.apply(state, true)); // next report follows the stick
        assert(state.touch1Active && state.touch1X == 1840 && state.touch1Y == 540);
        assert(!state.touch2Active);
        assert(mapper.stats().touch1Activations == 1);

        // Right stick is an independent second touch point from the centre.
        state = sticks(128, 128, 128, 0);
        assert(mapper.apply(state, true));
        assert(!state.touch1Active);
        assert(state.touch2Active && state.touch2X == 960 && state.touch2Y == 540);
        assert(mapper.apply(state, true));
        assert(state.touch2Active && state.touch2X == 960 && state.touch2Y == 160);
        assert(mapper.stats().touch2Activations == 1);

        // Returning to centre lifts the active contacts.
        state = sticks(128, 128, 128, 128);
        mapper.apply(state, true); // returning to centre lifts the active contacts
        assert(!state.touch1Active && !state.touch2Active);

        // Both sticks spread outward simultaneously give two independent
        // contacts: left stick left -> touch 1 to the left edge, right stick
        // right -> touch 2 to the right edge.
        state = sticks(0, 128, 255, 128);
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 960 && state.touch1Y == 540);
        assert(state.touch2Active && state.touch2X == 960 && state.touch2Y == 540);
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 80 && state.touch1Y == 540);
        assert(state.touch2Active && state.touch2X == 1840 && state.touch2Y == 540);
        assert(mapper.stats().touch1Activations == 2);
        assert(mapper.stats().touch2Activations == 2);

        // Modifier release clears both contacts; subsequent idle calls leave a
        // touch generated by another mapper untouched.
        state = sticks(255, 128, 128, 128);
        assert(mapper.apply(state, true));
        assert(state.touch1Active);
        assert(mapper.apply(state, false));
        assert(!state.touch1Active && !state.touch2Active);
        DualSenseInputState gesture;
        gesture.touch1Active = true;
        gesture.touch1X = 320;
        gesture.touch1Y = 540;
        assert(!mapper.apply(gesture, false));
        assert(gesture.touch1Active && gesture.touch1X == 320);
    }

    // Deadzone, jitter tolerance and outward-only strokes: small noise does not
    // touch, a tiny inward wobble (< 3% of full travel) keeps the finger down,
    // but as soon as the stick starts returning toward the centre (>= 3% drop
    // from the peak) the contact is lifted. The stick must then return to the
    // centre before another outward stroke can touch again.
    {
        TouchpadStickMapper mapper;
        auto state = sticks(128 + 20, 128, 128, 128); // ~0.157: below engage
        assert(!mapper.apply(state, true));
        assert(!state.touch1Active);
        state = sticks(128 + 30, 128, 128, 128); // ~0.236: touch-down at anchor
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 960);
        state = sticks(128 + 28, 128, 128, 128); // ~0.22: jitter, still active
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X > 960);
        state = sticks(128 + 60, 128, 128, 128); // ~0.47: moving outward
        assert(mapper.apply(state, true));
        assert(state.touch1Active);
        state = sticks(128 + 58, 128, 128, 128); // ~0.46: tiny wobble at peak
        assert(mapper.apply(state, true));
        assert(state.touch1Active); // 1.6% wobble is jitter, not a return
        state = sticks(128 + 40, 128, 128, 128); // ~0.31: starts returning
        mapper.apply(state, true);
        assert(!state.touch1Active); // finger lifted, no inward drag
        assert(mapper.stats().touch1Activations == 1);
        // Pushing outward again is ignored until the stick was back at centre.
        state = sticks(128 + 80, 128, 128, 128);
        assert(!mapper.apply(state, true));
        assert(!state.touch1Active);
        state = sticks(128 + 100, 128, 128, 128);
        assert(!mapper.apply(state, true));
        assert(!state.touch1Active);
        state = sticks(128 + 4, 128, 128, 128); // near centre: re-arms
        mapper.apply(state, true);
        assert(!state.touch1Active);
        state = sticks(128 + 40, 128, 128, 128); // new outward stroke
        assert(mapper.apply(state, true));
        assert(state.touch1Active);
        state = sticks(128 + 80, 128, 128, 128);
        assert(mapper.apply(state, true));
        assert(state.touch1Active);
        assert(mapper.stats().touch1Activations == 2);
    }

    // Two-finger GTA 6 map pinch-out (zoom in): both sticks spread outward
    // (left stick left, right stick right) -> two contacts start at the centre
    // and move outward; pulling either stick back lifts only that finger;
    // pushing it outward again without centering does nothing; after centering
    // a fresh touch works while the other finger may stay down.
    {
        TouchpadStickMapper mapper(TouchpadStickMode::Center);
        auto state = sticks(128, 128, 128, 128);
        assert(!mapper.apply(state, true));
        state = sticks(0, 128, 255, 128); // both spread outward from centre
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 960 && state.touch1Y == 540);
        assert(state.touch2Active && state.touch2X == 960 && state.touch2Y == 540);
        state = sticks(0, 128, 255, 128);
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 80);
        assert(state.touch2Active && state.touch2X == 1840);
        // Right stick starts returning: right finger lifted; left still down.
        state = sticks(0, 128, 128 + 60, 128); // right magnitude ~0.47 (peak 1.0)
        mapper.apply(state, true);
        assert(state.touch1Active && state.touch1X == 80);
        assert(!state.touch2Active);
        // Right pushed outward again without centering: no new finger.
        state = sticks(0, 128, 255, 128);
        mapper.apply(state, true);
        assert(state.touch1Active && state.touch1X == 80);
        assert(!state.touch2Active);
        assert(mapper.stats().touch2Activations == 1);
        // Right returns to centre; left remains active.
        state = sticks(0, 128, 128, 128);
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 80 && !state.touch2Active);
        state = sticks(0, 128, 255, 128);
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch2Active && state.touch2X == 960);
        assert(mapper.stats().touch2Activations == 2);
        // Now left returns first: only the left finger lifts.
        state = sticks(128 + 60, 128, 255, 128);
        mapper.apply(state, true);
        assert(!state.touch1Active);
        assert(state.touch2Active && state.touch2X == 1840);
        assert(mapper.stats().touch1Activations == 1);
    }

    // Inward pinch (zoom out): both sticks are pushed toward each other (left
    // stick right, right stick left). The two contacts start at the outer edges
    // of the pad and converge to the centre as the sticks converge; returning
    // the sticks toward neutral lifts both and requires them to be centred
    // before another touch can start.
    {
        TouchpadStickMapper mapper(TouchpadStickMode::Center);
        auto state = sticks(128 + 30, 128, 128 - 30, 128); // both inward ~0.236
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 80 && state.touch1Y == 540);
        assert(state.touch2Active && state.touch2X == 1840 && state.touch2Y == 540);
        assert(mapper.stats().touch1Activations == 1);
        assert(mapper.stats().touch2Activations == 1);

        // Pushing both sticks further toward each other moves the contacts
        // inward from the edges toward the centre, symmetrically.
        state = sticks(128 + 70, 128, 128 - 70, 128); // ~0.55 inward
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch2Active);
        const auto inwardLeftX = state.touch1X;
        const auto inwardRightX = state.touch2X;
        assert(inwardLeftX > 80 && inwardLeftX < 960);
        assert(inwardRightX > 960 && inwardRightX < 1840);
        assert(inwardLeftX + inwardRightX >= 1919 && inwardLeftX + inwardRightX <= 1921);
        assert(state.touch1Y == 540 && state.touch2Y == 540);

        // Full inward deflection: both fingers meet at the centre.
        state = sticks(255, 128, 0, 128);
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch2Active);
        assert(state.touch1X == 960 && state.touch1Y == 540);
        assert(state.touch2X == 960 && state.touch2Y == 540);
        assert(mapper.stats().touch1Activations == 1);
        assert(mapper.stats().touch2Activations == 1);

        // Starting to move back toward neutral lifts both contacts; pushing
        // inward again without centring does nothing, and returning to centre
        // re-arms a fresh pinch that again starts at the outer edges.
        state = sticks(128 + 70, 128, 128 - 70, 128);
        mapper.apply(state, true);
        assert(!state.touch1Active && !state.touch2Active);
        state = sticks(128 + 30, 128, 128 - 30, 128);
        assert(!mapper.apply(state, true));
        assert(!state.touch1Active && !state.touch2Active);
        state = sticks(128, 128, 128, 128);
        mapper.apply(state, true);
        assert(!state.touch1Active && !state.touch2Active);
        state = sticks(128 + 30, 128, 128 - 30, 128);
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 80);
        assert(state.touch2Active && state.touch2X == 1840);
        assert(mapper.stats().touch1Activations == 2);
        assert(mapper.stats().touch2Activations == 2);
    }

    // Angled inward pinch: the contacts may converge at any angle, not only
    // horizontally. Each contact starts on the pad boundary opposite its own
    // stick tilt and travels straight toward the centre.
    {
        // Diagonal pinch: left stick up-right, right stick down-left. Touch 1
        // starts at the bottom-left corner area (580,920), touch 2 at the
        // top-right corner area (1340,160); both travel diagonally inward.
        TouchpadStickMapper mapper(TouchpadStickMode::Center);
        auto state = sticks(128 + 60, 128 - 60, 128 - 60, 128 + 60);
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 580 && state.touch1Y == 920);
        assert(state.touch2Active && state.touch2X == 1340 && state.touch2Y == 160);
        state = sticks(128 + 60, 128 - 60, 128 - 60, 128 + 60);
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch2Active);
        assert(state.touch1X > 580 && state.touch1X < 960);
        assert(state.touch1Y > 540 && state.touch1Y < 920);
        assert(state.touch2X > 960 && state.touch2X < 1340);
        assert(state.touch2Y > 160 && state.touch2Y < 540);
        assert(state.touch1X + state.touch2X >= 1919 && state.touch1X + state.touch2X <= 1921);
        assert(state.touch1Y + state.touch2Y >= 1079 && state.touch1Y + state.touch2Y <= 1081);
        // Full diagonal deflection: both contacts meet at the centre.
        state = sticks(255, 0, 0, 255); // left up-right, right down-left
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch2Active);
        assert(state.touch1X == 960 && state.touch1Y == 540);
        assert(state.touch2X == 960 && state.touch2Y == 540);
        state = sticks(128, 128, 128, 128);
        mapper.apply(state, true);
        assert(!state.touch1Active && !state.touch2Active);
    }
    {
        // Both sticks tilted up and toward each other: both contacts start on
        // the BOTTOM edge (left/right of centre) and converge upward to the
        // centre; full deflection once again ends at (960,540).
        TouchpadStickMapper mapper(TouchpadStickMode::Center);
        auto state = sticks(255, 0, 0, 0); // left up-right, right up-left
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch2Active);
        assert(state.touch1Y == 920 && state.touch2Y == 920);
        assert(state.touch1X >= 560 && state.touch1X <= 610);
        assert(state.touch2X >= 1310 && state.touch2X <= 1370);
        state = sticks(255, 0, 0, 0);
        assert(mapper.apply(state, true));
        assert(state.touch1X == 960 && state.touch1Y == 540);
        assert(state.touch2X == 960 && state.touch2Y == 540);
    }
    {
        // Both sticks tilted down and toward each other: both contacts start
        // on the TOP edge and converge downward to the centre.
        TouchpadStickMapper mapper(TouchpadStickMode::Center);
        auto state = sticks(255, 255, 0, 255); // left down-right, right down-left
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch2Active);
        assert(state.touch1Y == 160 && state.touch2Y == 160);
        assert(state.touch1X >= 560 && state.touch1X <= 610);
        assert(state.touch2X >= 1310 && state.touch2X <= 1370);
        state = sticks(255, 255, 0, 255);
        assert(mapper.apply(state, true));
        assert(state.touch1X == 960 && state.touch1Y == 540);
        assert(state.touch2X == 960 && state.touch2Y == 540);
    }

    // Two-finger rotation: left stick up + right stick down spins the contacts
    // clockwise around the centre; left down + right up spins counter-clockwise.
    // The spin is continuous while held, accelerates smoothly and reverses
    // without dropping the contacts; neutral ends it and requires centring.
    {
        TouchpadStickMapper mapper(TouchpadStickMode::Center);
        const double dt = 1.0 / 120.0;
        auto state = sticks(128, 0, 128, 255); // left up, right down = clockwise
        assert(mapper.apply(state, true, dt));
        assert(mapper.rotating());
        assert(state.touch1Active && state.touch1X == 660 && state.touch1Y == 540);
        assert(state.touch2Active && state.touch2X == 1260 && state.touch2Y == 540);
        assert(mapper.stats().touch1Activations == 1);
        assert(mapper.stats().touch2Activations == 1);
        assert(mapper.rotationAngle() == 0.0);
        // Hold the pose: contacts orbit continuously; 30 frames at 120 Hz.
        for (int i = 0; i < 30; ++i) {
            state = sticks(128, 0, 128, 255);
            mapper.apply(state, true, dt);
        }
        assert(mapper.rotating());
        assert(mapper.rotationAngle() > 0.5);          // clearly rotating clockwise
        assert(mapper.rotationSpeed() > 1.0);
        assert(mapper.rotationSpeed() < TouchpadStickMapper::kRotateMaxRadPerSec);
        assert(state.touch1Active && state.touch2Active);
        assert(state.touch1Y < 540 && state.touch2Y > 540); // left finger up, right down
        assert(state.touch1X + state.touch2X >= 1919 && state.touch1X + state.touch2X <= 1921);
        assert(state.touch1Y + state.touch2Y >= 1079 && state.touch1Y + state.touch2Y <= 1081);
        // Keep spinning for 1.5 more seconds: the orbit wraps and never lifts.
        for (int i = 0; i < 180; ++i) {
            state = sticks(128, 0, 128, 255);
            mapper.apply(state, true, dt);
        }
        assert(mapper.rotating());
        assert(mapper.rotationAngle() <= 3.1416 && mapper.rotationAngle() >= -3.1416);
        // Reverse both sticks: spin counter-clockwise without lifting contacts.
        for (int i = 0; i < 60; ++i) {
            state = sticks(128, 255, 128, 0); // left down, right up
            mapper.apply(state, true, dt);
        }
        assert(mapper.rotating());
        assert(mapper.rotationSpeed() < 0.0);
        assert(state.touch1Y > 540 && state.touch2Y < 540);
        assert(mapper.stats().touch1Activations == 1);
        assert(mapper.stats().touch2Activations == 1);
        // Neutral ends the rotation and lifts both contacts.
        state = sticks(128, 128, 128, 128);
        mapper.apply(state, true, dt);
        assert(!mapper.rotating());
        assert(!state.touch1Active && !state.touch2Active);
        // After centring, the same pose starts a fresh rotation at the anchors.
        state = sticks(128, 0, 128, 255);
        assert(mapper.apply(state, true, dt));
        assert(mapper.rotating());
        assert(state.touch1Active && state.touch1X == 660 && state.touch1Y == 540);
        assert(state.touch2Active && state.touch2X == 1260 && state.touch2Y == 540);
        assert(mapper.stats().touch1Activations == 2);
        assert(mapper.stats().touch2Activations == 2);
    }
    {
        // Rotation speed scales with the weaker vertical deflection: a half
        // tilt spins slower than a full tilt after the same warm-up.
        TouchpadStickMapper full(TouchpadStickMode::Center);
        TouchpadStickMapper half(TouchpadStickMode::Center);
        const double dt = 1.0 / 120.0;
        for (int i = 0; i < 20; ++i) {
            auto sFull = sticks(128, 0, 128, 255);
            full.apply(sFull, true, dt);
            auto sHalf = sticks(128, 64, 128, 191); // ~0.50 down, ~0.50 up
            half.apply(sHalf, true, dt);
        }
        assert(full.rotating() && half.rotating());
        assert(half.rotationSpeed() > 0.0);
        assert(half.rotationSpeed() < full.rotationSpeed() * 0.75);
    }
    {
        // A recentring stick blocks a new rotation until it is back at centre.
        TouchpadStickMapper mapper(TouchpadStickMode::Center);
        const double dt = 1.0 / 120.0;
        auto state = sticks(128, 0, 128, 255);
        mapper.apply(state, true, dt);
        for (int i = 0; i < 10; ++i) {
            state = sticks(128, 0, 128, 255);
            mapper.apply(state, true, dt);
        }
        // Right stick alone returns to centre -> rotation stops, left still up.
        state = sticks(128, 0, 128, 128);
        mapper.apply(state, true, dt);
        assert(!mapper.rotating());
        assert(!state.touch1Active && !state.touch2Active);
        state = sticks(128, 0, 128, 255); // trying again without centring left: blocked
        mapper.apply(state, true, dt);
        assert(!mapper.rotating());
        assert(!state.touch1Active && !state.touch2Active);
        state = sticks(128, 128, 128, 128); // centre re-arms
        mapper.apply(state, true, dt);
        state = sticks(128, 0, 128, 255);
        assert(mapper.apply(state, true, dt));
        assert(mapper.rotating());
        assert(state.touch1Active && state.touch2Active);
    }

    // Output smoothing: the first active frame adopts its target immediately
    // (no touch-down lag); later coordinate changes are low-pass filtered;
    // lifting resets the filter so the next touch is immediate again.
    {
        TouchpadStickSmoother smoother(0.04);
        DualSenseInputState state;
        state.touch1Active = true;
        state.touch1X = 100;
        state.touch1Y = 200;
        assert(!smoother.apply(state, 1.0 / 60.0)); // first frame = anchor passthrough
        assert(state.touch1X == 100 && state.touch1Y == 200);
        state.touch1X = 300;
        state.touch1Y = 400;
        assert(smoother.apply(state, 1.0 / 60.0));
        assert(state.touch1X > 100 && state.touch1X < 300);
        assert(state.touch1Y > 200 && state.touch1Y < 400);
        const auto x1 = state.touch1X;
        state.touch1X = 300;
        state.touch1Y = 400;
        smoother.apply(state, 1.0 / 60.0);
        assert(state.touch1X > x1 && state.touch1X < 300);
        for (int i = 0; i < 120; ++i) {
            state.touch1X = 300;
            state.touch1Y = 400;
            smoother.apply(state, 1.0 / 60.0);
        }
        assert(state.touch1X == 300 && state.touch1Y == 400);
        // Touch 2 has its own filter; its first active frame lands immediately.
        state.touch1X = 100;
        state.touch1Y = 200;
        state.touch2Active = true;
        state.touch2X = 1500;
        state.touch2Y = 500;
        smoother.apply(state, 1.0 / 60.0);
        assert(state.touch2X == 1500 && state.touch2Y == 500);
        assert(state.touch1X < 300 && state.touch1X > 100);
        // Lifting clears the filter: the next touch-down is not lagged.
        state.touch1Active = false;
        state.touch2Active = false;
        state.touch1X = 700;
        state.touch1Y = 600;
        smoother.apply(state, 1.0 / 60.0);
        state.touch1Active = true;
        assert(!smoother.apply(state, 1.0 / 60.0));
        assert(state.touch1X == 700 && state.touch1Y == 600);
        // Zero delta time leaves an already filtered contact where it is.
        state.touch1X = 800;
        state.touch1Y = 650;
        smoother.apply(state, 0.0);
        assert(state.touch1X == 700 && state.touch1Y == 600);
        // Time constant is clamped to sensible bounds.
        smoother.setTimeConstant(0.0);
        assert(smoother.timeConstant() >= 0.005);
        smoother.setTimeConstant(10.0);
        assert(smoother.timeConstant() <= 0.5);
    }

    // Pinch-out onset: while both sticks point inward but the second one is
    // still inside the engage deadzone, no single centre-anchored touch may
    // start. Otherwise the game would first see one finger move outward from
    // the centre (a small unwanted zoom-in) before the edge-to-centre pinch.
    {
        TouchpadStickMapper mapper(TouchpadStickMode::Center);
        auto state = sticks(128 + 30, 128, 128 - 4, 128); // left engaged, right only slightly inward/below engage
        assert(!mapper.apply(state, true));
        assert(!state.touch1Active && !state.touch2Active);
        assert(mapper.stats().touch1Activations == 0);
        assert(mapper.stats().touch2Activations == 0);
        // The second stick now crosses the engage threshold: the paired pinch
        // starts straight at the outer edges, there was never a centre touch.
        state = sticks(128 + 30, 128, 128 - 30, 128);
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 80 && state.touch1Y == 540);
        assert(state.touch2Active && state.touch2X == 1840 && state.touch2Y == 540);
        assert(mapper.stats().touch1Activations == 1);
        assert(mapper.stats().touch2Activations == 1);
        // From the edges both contacts only move inward as the sticks close.
        auto previousLeftX = state.touch1X;
        auto previousRightX = state.touch2X;
        for (int step = 40; step <= 120; step += 20) {
            state = sticks(128 + step, 128, 128 - step, 128);
            mapper.apply(state, true);
            assert(state.touch1Active && state.touch2Active);
            assert(state.touch1X >= previousLeftX && state.touch1X <= 960);
            assert(state.touch2X <= previousRightX && state.touch2X >= 960);
            previousLeftX = state.touch1X;
            previousRightX = state.touch2X;
        }
    }
    {
        // If one stick already began a normal touch before the other turned
        // inward, that interim contact is lifted as soon as both point inward,
        // and the pinch restarts at the edges once the second stick engages.
        TouchpadStickMapper mapper(TouchpadStickMode::Center);
        auto state = sticks(128 + 30, 128, 128, 128); // left inward alone
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 960 && !state.touch2Active);
        state = sticks(128 + 30, 128, 128 - 4, 128); // right joins inward, still below engage
        mapper.apply(state, true);
        assert(!state.touch1Active && !state.touch2Active);
        state = sticks(128 + 30, 128, 128 - 30, 128); // both engaged: pinch from edges
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 80 && state.touch1Y == 540);
        assert(state.touch2Active && state.touch2X == 1840 && state.touch2Y == 540);
    }
    {
        // Sanity check: a single inward stick still acts as the ordinary
        // centre-anchored touch when the other stick is neutral (not inward).
        TouchpadStickMapper mapper(TouchpadStickMode::Center);
        auto state = sticks(128 + 30, 128, 128, 128);
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 960 && !state.touch2Active);
        state = sticks(128 + 30, 128, 128, 128);
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X > 960 && !state.touch2Active);
    }

    // Zoom gestures must not shift the map left/right. The midpoint of the two
    // contacts stays at X=960 even when the sticks are deflected unequally or
    // at slightly different angles (both zoom-in spread and zoom-out pinch).
    {
        // Outward spread / zoom in with unequal deflection: left stick far
        // left (~0.79), right stick only slightly right (~0.24). A per-stick
        // mapping would push the midpoint left (old positions ~288 and ~1093,
        // midpoint ~690). Shared progress + mirrored X keeps the midpoint at
        // 960 while both contacts still move outward from the centre.
        TouchpadStickMapper mapper(TouchpadStickMode::Center);
        auto state = sticks(28, 128, 158, 128);
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 960 && state.touch1Y == 540);
        assert(state.touch2Active && state.touch2X == 960 && state.touch2Y == 540);
        state = sticks(28, 128, 158, 128);
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch2Active);
        assert(state.touch1X < 960 && state.touch2X > 960);
        assert(state.touch1X + state.touch2X >= 1919 && state.touch1X + state.touch2X <= 1921);
        assert(state.touch1Y == 540 && state.touch2Y == 540);
        const auto asymmetricLeft = state.touch1X;
        assert(asymmetricLeft > 80); // shared progress of ~0.46: not yet at the edge
        // Full symmetric spread still reaches the outer edges.
        state = sticks(0, 128, 255, 128);
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch2Active);
        assert(state.touch1X == 80 && state.touch2X == 1840);
        assert(state.touch1X + state.touch2X == 1920);
    }
    {
        // Inward pinch / zoom out with unequal deflection: left stick far
        // inward (~0.63), right stick only slightly inward (~0.24). Without
        // symmetrisation the raw positions would be ~563 and ~1780 (midpoint
        // ~1171, map shifts right); mirrored X keeps the midpoint at 960 while
        // both contacts still converge from the edges.
        TouchpadStickMapper mapper(TouchpadStickMode::Center);
        auto state = sticks(128 + 80, 128, 128 - 30, 128);
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 80 && state.touch1Y == 540);
        assert(state.touch2Active && state.touch2X == 1840 && state.touch2Y == 540);
        state = sticks(128 + 80, 128, 128 - 30, 128);
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch2Active);
        assert(state.touch1X > 80 && state.touch1X < 960);
        assert(state.touch2X > 960 && state.touch2X < 1840);
        assert(state.touch1X + state.touch2X >= 1919 && state.touch1X + state.touch2X <= 1921);
        assert(state.touch1Y == 540 && state.touch2Y == 540);
        // Full symmetric pinch ends with both fingers at the centre.
        state = sticks(255, 128, 0, 128);
        assert(mapper.apply(state, true));
        assert(state.touch1X == 960 && state.touch2X == 960);
        assert(state.touch1X + state.touch2X == 1920);
    }
    {
        // Outward onset wait: left stick already spreading, right stick only
        // slightly outward (below engage). No single centre-anchored touch may
        // start (it would pan the map sideways); once both engage the pair
        // starts together at the centre and spreads symmetrically.
        TouchpadStickMapper mapper(TouchpadStickMode::Center);
        auto state = sticks(0, 128, 140, 128);
        assert(!mapper.apply(state, true));
        assert(!state.touch1Active && !state.touch2Active);
        assert(mapper.stats().touch1Activations == 0);
        state = sticks(0, 128, 255, 128);
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 960 && state.touch1Y == 540);
        assert(state.touch2Active && state.touch2X == 960 && state.touch2Y == 540);
        state = sticks(0, 128, 255, 128);
        assert(mapper.apply(state, true));
        assert(state.touch1X == 80 && state.touch2X == 1840);
        assert(mapper.stats().touch1Activations == 1);
        assert(mapper.stats().touch2Activations == 1);
    }
    {
        // If one stick already started a normal touch outward before the other
        // turned outward, that interim contact is lifted and the symmetric pair
        // restarts together at the centre.
        TouchpadStickMapper mapper(TouchpadStickMode::Center);
        auto state = sticks(0, 128, 128, 128); // left stick left alone
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 960 && !state.touch2Active);
        state = sticks(0, 128, 140, 128); // right stick starts outward, below engage
        mapper.apply(state, true);
        assert(!state.touch1Active && !state.touch2Active);
        state = sticks(0, 128, 255, 128);
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 960);
        assert(state.touch2Active && state.touch2X == 960);
    }

    // Hold vs Toggle activation. Toggle arms the touchpad with a fresh press of
    // the selected modifier button and keeps it armed after release; another
    // fresh press switches it off and clears any contact.
    {
        TouchpadStickMapper mapper(TouchpadStickMode::Center, TouchpadStickActivation::Toggle);
        assert(mapper.activation() == TouchpadStickActivation::Toggle);
        auto center = sticks(128, 128, 128, 128);
        assert(!mapper.apply(center, true)); // press while centred: arm only
        assert(!center.touch1Active);
        center = sticks(128, 128, 128, 128);
        assert(!mapper.apply(center, false)); // release: stays armed
        assert(mapper.modifierHeld());
        auto state = sticks(255, 128, 128, 128);
        assert(mapper.apply(state, false)); // stick outward while button released
        assert(state.touch1Active && state.touch1X == 960);
        assert(mapper.apply(state, false));
        assert(state.touch1Active && state.touch1X == 1840);
        // Inward return still lifts the finger and requires centre.
        state = sticks(128 + 60, 128, 128, 128);
        mapper.apply(state, false);
        assert(!state.touch1Active);
        state = sticks(255, 128, 128, 128); // blocked until centred
        mapper.apply(state, false);
        assert(!state.touch1Active);
        state = sticks(128, 128, 128, 128);
        mapper.apply(state, false);
        state = sticks(255, 128, 128, 128);
        assert(mapper.apply(state, false));
        assert(state.touch1Active);
        // Fresh press toggles the touchpad off and clears the active contact.
        state = sticks(255, 128, 128, 128);
        mapper.apply(state, true);
        assert(!state.touch1Active);
        assert(!mapper.modifierHeld());
        // While toggled off, releasing and deflecting the stick does nothing.
        state = sticks(255, 128, 128, 128);
        assert(!mapper.apply(state, false));
        assert(!state.touch1Active);
        // Second fresh press toggles on again; holding it does not auto-repeat.
        center = sticks(128, 128, 128, 128);
        mapper.apply(center, true);
        center = sticks(128, 128, 128, 128);
        mapper.apply(center, true);
        assert(mapper.modifierHeld());
        state = sticks(255, 128, 128, 128);
        assert(mapper.apply(state, false));
        assert(state.touch1Active);
        // Switching to Hold disarms until a selected button is actually held.
        mapper.setActivation(TouchpadStickActivation::Hold);
        state = sticks(255, 128, 128, 128);
        assert(!mapper.apply(state, false));
        assert(!state.touch1Active);
        state = sticks(255, 128, 128, 128);
        assert(mapper.apply(state, true));
        assert(state.touch1Active);
    }

    // Split: left stick = touch 1 in the left half, right stick = touch 2 in
    // the right half. Either stick can be used alone; both give two contacts.
    {
        TouchpadStickMapper mapper(TouchpadStickMode::Split);
        auto state = sticks(128, 128, 128, 128);
        assert(!mapper.apply(state, true));
        assert(!state.touch1Active && !state.touch2Active);

        state = sticks(255, 128, 128, 128);
        assert(mapper.apply(state, true)); // anchor left centre
        assert(state.touch1Active && state.touch1X == 480 && state.touch1Y == 540);
        assert(!state.touch2Active);
        assert(mapper.apply(state, true)); // follow right, stays in left half
        assert(state.touch1Active && state.touch1X == 900 && state.touch1Y == 540);
        assert(!state.touch2Active);

        state = sticks(128, 128, 255, 128);
        assert(mapper.apply(state, true)); // only right stick: anchor right centre
        assert(!state.touch1Active);
        assert(state.touch2Active && state.touch2X == 1440 && state.touch2Y == 540);
        assert(mapper.apply(state, true));
        assert(state.touch2Active && state.touch2X == 1860 && state.touch2Y == 540);

        state = sticks(0, 128, 128, 0); // left stick left + right stick up
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 480 && state.touch1Y == 540);
        assert(state.touch2Active && state.touch2X == 1440 && state.touch2Y == 160);
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 60 && state.touch1Y == 540);
        assert(state.touch2Active && state.touch2X == 1440 && state.touch2Y == 160);
        assert(mapper.stats().touch1Activations >= 2);
        assert(mapper.stats().touch2Activations == 1);
        assert(mapper.apply(state, false));
        assert(!state.touch1Active && !state.touch2Active);
    }

    // Corner deflection stays inside the 1920x943 touchpad.
    {
        TouchpadStickMapper mapper(TouchpadStickMode::Center);
        auto state = sticks(255, 0, 128, 128);
        assert(mapper.apply(state, true));
        assert(mapper.apply(state, true));
        assert(state.touch1Active);
        assert(state.touch1X <= 1919 && state.touch1Y <= 942);
        assert(state.touch1X >= 960 && state.touch1Y <= 540);
    }

    // Switching modes clears the previous mode's state.
    {
        TouchpadStickMapper mapper(TouchpadStickMode::Center);
        auto state = sticks(255, 128, 255, 128);
        assert(mapper.apply(state, true));
        mapper.setMode(TouchpadStickMode::Split);
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 480);
        assert(state.touch2Active && state.touch2X == 1440);
        mapper.reset();
        assert(!mapper.modifierHeld() && !mapper.touchActive());
    }

    // Pressing L3/R3 while a modifier is held also presses the touchpad.
    // L3 anchors/touches the left contact at the centre; R3 does the same for
    // the right contact; both sticks can be clicked at once.
    {
        TouchpadStickMapper mapper(TouchpadStickMode::Center);
        auto state = sticks(128, 128, 128, 128);
        state.buttons = button::kL3;
        assert(mapper.apply(state, true));
        assert((state.buttons & button::kL3) != 0);
        assert((state.buttons & button::kTouchpadClick) != 0);
        assert(state.touch1Active && state.touch1X == 960 && state.touch1Y == 540);
        assert(!state.touch2Active);
        assert(mapper.stats().touchpadClicks == 1);

        state = sticks(128, 128, 128, 128);
        state.buttons = button::kL3;
        assert(mapper.apply(state, true));
        assert((state.buttons & button::kTouchpadClick) != 0);
        assert(state.touch1Active && state.touch1X == 960);
        assert(mapper.stats().touchpadClicks == 1); // still one press

        state = sticks(128, 128, 128, 128);
        mapper.apply(state, true);
        assert((state.buttons & button::kTouchpadClick) == 0);
        assert(!state.touch1Active && !state.touch2Active);

        // R3 anchors touch 2 at the centre while the left stick drives touch 1.
        state = sticks(255, 128, 128, 128);
        state.buttons = button::kR3;
        assert(mapper.apply(state, true));
        assert((state.buttons & button::kTouchpadClick) != 0);
        assert(state.touch1Active && state.touch1X == 960 && state.touch1Y == 540);
        assert(state.touch2Active && state.touch2X == 960 && state.touch2Y == 540);
        state = sticks(255, 128, 128, 128);
        state.buttons = button::kR3;
        assert(mapper.apply(state, true));
        assert((state.buttons & button::kTouchpadClick) != 0);
        assert(state.touch1Active && state.touch1X == 1840);
        assert(state.touch2Active && state.touch2X == 960 && state.touch2Y == 540);
        assert(mapper.stats().touchpadClicks == 2);

        // Returning the left stick to centre lifts only touch 1; R3 keeps the
        // right contact alive at its anchor.
        state = sticks(128, 128, 128, 128);
        state.buttons = button::kR3;
        assert(mapper.apply(state, true));
        assert((state.buttons & button::kTouchpadClick) != 0);
        assert(!state.touch1Active);
        assert(state.touch2Active && state.touch2X == 960 && state.touch2Y == 540);

        state = sticks(128, 128, 128, 128);
        mapper.apply(state, true);
        assert(!state.touch1Active && !state.touch2Active);
        assert((state.buttons & button::kTouchpadClick) == 0);

        // Both stick clicks at once give both contacts at the centre and one
        // touchpad click.
        state = sticks(128, 128, 128, 128);
        state.buttons = button::kL3 | button::kR3;
        assert(mapper.apply(state, true));
        assert((state.buttons & button::kTouchpadClick) != 0);
        assert(state.touch1Active && state.touch1X == 960 && state.touch1Y == 540);
        assert(state.touch2Active && state.touch2X == 960 && state.touch2Y == 540);
        assert(mapper.stats().touchpadClicks == 3);

        // Lift both contacts before checking an unrelated gesture touch.
        state = sticks(128, 128, 128, 128);
        mapper.apply(state, true);
        assert(!state.touch1Active && !state.touch2Active);

        // Without the modifier, pressing a stick never presses the touchpad and
        // does not disturb an existing gesture touch.
        DualSenseInputState gesture = sticks(128, 128, 128, 128);
        gesture.buttons = button::kL3 | button::kR3;
        gesture.touch1Active = true;
        gesture.touch1X = 320;
        gesture.touch1Y = 540;
        assert(!mapper.apply(gesture, false));
        assert((gesture.buttons & button::kTouchpadClick) == 0);
        assert(gesture.touch1Active && gesture.touch1X == 320);
        assert(mapper.stats().touchpadClicks == 3);
    }

    // Split mode: L3 anchors the left contact, R3 anchors the right contact;
    // both sticks can be clicked at once, and a click can be combined with a
    // deflected stick on the other side.
    {
        TouchpadStickMapper mapper(TouchpadStickMode::Split);
        auto state = sticks(128, 128, 128, 128);
        state.buttons = button::kL3;
        assert(mapper.apply(state, true));
        assert((state.buttons & button::kTouchpadClick) != 0);
        assert(state.touch1Active && state.touch1X == 480 && state.touch1Y == 540);
        assert(!state.touch2Active);

        state = sticks(128, 128, 128, 128);
        mapper.apply(state, true);
        assert(!state.touch1Active && !state.touch2Active);
        assert((state.buttons & button::kTouchpadClick) == 0);

        state = sticks(128, 128, 128, 128);
        state.buttons = button::kR3;
        assert(mapper.apply(state, true));
        assert((state.buttons & button::kTouchpadClick) != 0);
        assert(!state.touch1Active);
        assert(state.touch2Active && state.touch2X == 1440 && state.touch2Y == 540);

        state = sticks(128, 128, 128, 128);
        mapper.apply(state, true);
        assert(!state.touch1Active && !state.touch2Active);
        assert((state.buttons & button::kTouchpadClick) == 0);

        state = sticks(128, 128, 128, 128);
        state.buttons = button::kL3 | button::kR3;
        assert(mapper.apply(state, true));
        assert((state.buttons & button::kTouchpadClick) != 0);
        assert(state.touch1Active && state.touch1X == 480 && state.touch1Y == 540);
        assert(state.touch2Active && state.touch2X == 1440 && state.touch2Y == 540);

        state = sticks(255, 128, 128, 128); // left stick right, R3 held
        state.buttons = button::kR3;
        assert(mapper.apply(state, true));
        assert((state.buttons & button::kTouchpadClick) != 0);
        assert(state.touch1Active && state.touch1X == 900);
        assert(state.touch2Active && state.touch2X == 1440 && state.touch2Y == 540);

        state = sticks(128, 128, 128, 128);
        mapper.apply(state, true);
        assert(!state.touch1Active && !state.touch2Active);
        assert((state.buttons & button::kTouchpadClick) == 0);
        assert(mapper.stats().touchpadClicks == 3);
    }

    // While the touchpad modifier is held the same stick must not reach the
    // game as camera movement or an L3/R3 press. BridgeCommand calls
    // suppressStickInput after mapping; other buttons and touch data stay.
    {
        TouchpadStickMapper mapper(TouchpadStickMode::Center);
        auto state = sticks(255, 0, 0, 255);
        state.buttons = button::kL3 | button::kR3 | button::kSquare |
                        button::kOptions;
        assert(mapper.apply(state, true));
        assert((state.buttons & button::kTouchpadClick) != 0);
        assert(state.touch1Active);
        suppressStickInput(state, TouchpadStickMode::Center);
        assert(state.lx == 0x80 && state.ly == 0x80 &&
               state.rx == 0x80 && state.ry == 0x80);
        assert((state.buttons & (button::kL3 | button::kR3)) == 0);
        assert((state.buttons & button::kSquare) != 0);
        assert((state.buttons & button::kOptions) != 0);
        assert((state.buttons & button::kTouchpadClick) != 0);
        assert(state.touch1Active);

        // Without a modifier the helper is not called, so the raw stick and
        // L3/R3 remain visible to the game.
        auto normal = sticks(255, 0, 0, 255);
        normal.buttons = button::kL3 | button::kR3 | button::kSquare;
        mapper.apply(normal, false);
        assert(normal.lx == 255 && normal.ly == 0 &&
               normal.rx == 0 && normal.ry == 255);
        assert((normal.buttons & (button::kL3 | button::kR3)) ==
               (button::kL3 | button::kR3));
    }
    assert(parseTouchpadStickMode("right") == TouchpadStickMode::RightStick);
    assert(touchpadStickModeName(TouchpadStickMode::RightStick) == "right");
    {
        TouchpadStickMapper mapper(TouchpadStickMode::RightStick);
        auto state = sticks(255, 0, 255, 128);
        state.buttons = button::kL3;
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 960 && state.touch1Y == 540);
        assert(!state.touch2Active && (state.buttons & button::kTouchpadClick) == 0);
        suppressStickInput(state, TouchpadStickMode::RightStick);
        assert(state.lx == 255 && state.ly == 0 && state.rx == 0x80 && state.ry == 0x80);
        assert((state.buttons & button::kL3) != 0);
        state = sticks(255, 0, 255, 128);
        state.buttons = button::kR3;
        assert(mapper.apply(state, true));
        assert(state.touch1X == 1840 && (state.buttons & button::kTouchpadClick) != 0);
        suppressStickInput(state, TouchpadStickMode::RightStick);
        assert((state.buttons & button::kR3) == 0);
        state = sticks(255, 0, 128, 128);
        mapper.apply(state, true);
        assert(!state.touch1Active);
        auto untouched = sticks(1, 2, 3, 4);
        suppressStickInput(untouched, TouchpadStickMode::Off);
        assert(untouched.lx == 1 && untouched.rx == 3);
    }
    return 0;
}

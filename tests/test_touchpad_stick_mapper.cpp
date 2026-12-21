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
    }

    // Off never touches the touchpad.
    {
        TouchpadStickMapper mapper(TouchpadStickMode::Off);
        auto state = sticks(255, 128, 0, 128);
        assert(!mapper.apply(state, true));
        assert(!state.touch1Active && !state.touch2Active);
        assert(!mapper.touchActive());
    }

    // Center: one touch point, starts at the centre and follows the stronger
    // stick over the whole pad. Right stick also drives that single touch.
    {
        TouchpadStickMapper mapper;
        auto state = sticks(128, 128, 128, 128);
        assert(!mapper.apply(state, true)); // held modifier alone: no tap
        assert(!state.touch1Active && !state.touch2Active);

        state = sticks(255, 128, 128, 128);
        assert(mapper.apply(state, true)); // touch-down exactly at the centre
        assert(state.touch1Active && state.touch1X == 960 && state.touch1Y == 540);
        assert(!state.touch2Active);
        assert(mapper.apply(state, true)); // next report follows the stick
        assert(state.touch1Active && state.touch1X == 1840 && state.touch1Y == 540);
        assert(!state.touch2Active);
        assert(mapper.stats().touch1Activations == 1);

        // Up deflection: Y decreases. Right stick also controls touch 1.
        state = sticks(128, 128, 128, 0);
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 960 && state.touch1Y == 160);
        assert(!state.touch2Active);
        assert(mapper.stats().touch1Activations == 1);

        // Down deflection: Y increases.
        state = sticks(128, 128, 128, 255);
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 960 && state.touch1Y == 920);
        assert(!state.touch2Active);

        // Left deflection: X decreases; both sticks -> the stronger one wins,
        // still one touch point.
        state = sticks(128, 128, 0, 128);
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 80 && state.touch1Y == 540);
        assert(!state.touch2Active);
        state = sticks(128, 128, 128, 128);
        mapper.apply(state, true); // returning to centre lifts the touch
        assert(!state.touch1Active && !state.touch2Active);

        // Modifier release clears the contact; subsequent idle calls leave a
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

    // Deadzone and hysteresis: small noise does not touch, an active touch has
    // a slightly lower release threshold.
    {
        TouchpadStickMapper mapper;
        auto state = sticks(128 + 20, 128, 128, 128); // magnitude ~0.157
        assert(!mapper.apply(state, true));
        assert(!state.touch1Active);
        state = sticks(128 + 30, 128, 128, 128); // magnitude ~0.236
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 960);
        state = sticks(128 + 16, 128, 128, 128); // ~0.126: still active
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X > 960);
        state = sticks(128 + 10, 128, 128, 128); // ~0.079: below release
        mapper.apply(state, true);
        assert(!state.touch1Active);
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

    // Pressing L3/R3 while a modifier is held also presses the touchpad. A
    // centered stick click creates touch contact at the anchor; in center mode
    // either stick does the same, and a deflected stick keeps following.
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

        // R3 works in center mode too; with deflection the touch follows the
        // stick while the touchpad click is held.
        state = sticks(255, 128, 128, 128);
        state.buttons = button::kR3;
        assert(mapper.apply(state, true));
        assert((state.buttons & button::kTouchpadClick) != 0);
        assert(state.touch1Active && state.touch1X == 960);
        state = sticks(255, 128, 128, 128);
        state.buttons = button::kR3;
        assert(mapper.apply(state, true));
        assert((state.buttons & button::kTouchpadClick) != 0);
        assert(state.touch1Active && state.touch1X == 1840);
        assert(mapper.stats().touchpadClicks == 2);

        // Returning the stick to centre while still holding R3 keeps the
        // contact at the anchor; releasing R3 lifts it.
        state = sticks(128, 128, 128, 128);
        state.buttons = button::kR3;
        assert(mapper.apply(state, true));
        assert((state.buttons & button::kTouchpadClick) != 0);
        assert(state.touch1Active && state.touch1X == 960 && state.touch1Y == 540);
        state = sticks(128, 128, 128, 128);
        mapper.apply(state, true);
        assert(!state.touch1Active && (state.buttons & button::kTouchpadClick) == 0);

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
        assert(mapper.stats().touchpadClicks == 2);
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
        suppressStickInput(state);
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
    return 0;
}

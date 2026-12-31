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

}

int main() {
    assert(parseTouchpadStickMode("off") == TouchpadStickMode::Off);
    assert(parseTouchpadStickMode("CENTER") == TouchpadStickMode::Center);
    assert(parseTouchpadStickMode("split") == TouchpadStickMode::Split);
    assert(parseTouchpadStickMode("sides") == TouchpadStickMode::Split);
    assert(!parseTouchpadStickMode("both"));
    assert(!parseTouchpadStickMode(""));
    assert(touchpadStickModeName(TouchpadStickMode::Off) == "off");
    assert(touchpadStickModeName(TouchpadStickMode::Center) == "center");
    assert(touchpadStickModeName(TouchpadStickMode::Split) == "split");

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
        assert(touchpadStickButtonsFromRaw(0x03, 0x0C) == 0);
    }

    {
        TouchpadStickMapper mapper(TouchpadStickMode::Off);
        auto state = sticks(255, 128, 0, 128);
        assert(!mapper.apply(state, true));
        assert(!state.touch1Active && !state.touch2Active);
        assert(!mapper.touchActive());
    }

    {
        TouchpadStickMapper mapper;
        auto state = sticks(128, 128, 128, 128);
        assert(!mapper.apply(state, true));
        assert(!state.touch1Active && !state.touch2Active);

        state = sticks(255, 128, 128, 128);
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 960 && state.touch1Y == 540);
        assert(!state.touch2Active);
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 1840 && state.touch1Y == 540);
        assert(!state.touch2Active);
        assert(mapper.stats().touch1Activations == 1);

        state = sticks(128, 128, 128, 0);
        assert(mapper.apply(state, true));
        assert(!state.touch1Active);
        assert(state.touch2Active && state.touch2X == 960 && state.touch2Y == 540);
        assert(mapper.apply(state, true));
        assert(state.touch2Active && state.touch2X == 960 && state.touch2Y == 160);
        assert(mapper.stats().touch2Activations == 1);

        state = sticks(128, 128, 128, 128);
        mapper.apply(state, true);
        assert(!state.touch1Active && !state.touch2Active);

        state = sticks(255, 128, 0, 128);
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 960 && state.touch1Y == 540);
        assert(state.touch2Active && state.touch2X == 960 && state.touch2Y == 540);
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 1840 && state.touch1Y == 540);
        assert(state.touch2Active && state.touch2X == 80 && state.touch2Y == 540);
        assert(mapper.stats().touch1Activations == 2);
        assert(mapper.stats().touch2Activations == 2);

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

    {
        TouchpadStickMapper mapper;
        auto state = sticks(128 + 20, 128, 128, 128);
        assert(!mapper.apply(state, true));
        assert(!state.touch1Active);
        state = sticks(128 + 30, 128, 128, 128);
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 960);
        state = sticks(128 + 16, 128, 128, 128);
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X > 960);
        state = sticks(128 + 10, 128, 128, 128);
        mapper.apply(state, true);
        assert(!state.touch1Active);
    }

    {
        TouchpadStickMapper mapper(TouchpadStickMode::Split);
        auto state = sticks(128, 128, 128, 128);
        assert(!mapper.apply(state, true));
        assert(!state.touch1Active && !state.touch2Active);

        state = sticks(255, 128, 128, 128);
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 480 && state.touch1Y == 540);
        assert(!state.touch2Active);
        assert(mapper.apply(state, true));
        assert(state.touch1Active && state.touch1X == 900 && state.touch1Y == 540);
        assert(!state.touch2Active);

        state = sticks(128, 128, 255, 128);
        assert(mapper.apply(state, true));
        assert(!state.touch1Active);
        assert(state.touch2Active && state.touch2X == 1440 && state.touch2Y == 540);
        assert(mapper.apply(state, true));
        assert(state.touch2Active && state.touch2X == 1860 && state.touch2Y == 540);

        state = sticks(0, 128, 128, 0);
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

    {
        TouchpadStickMapper mapper(TouchpadStickMode::Center);
        auto state = sticks(255, 0, 128, 128);
        assert(mapper.apply(state, true));
        assert(mapper.apply(state, true));
        assert(state.touch1Active);
        assert(state.touch1X <= 1919 && state.touch1Y <= 942);
        assert(state.touch1X >= 960 && state.touch1Y <= 540);
    }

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
        assert(mapper.stats().touchpadClicks == 1);

        state = sticks(128, 128, 128, 128);
        mapper.apply(state, true);
        assert((state.buttons & button::kTouchpadClick) == 0);
        assert(!state.touch1Active && !state.touch2Active);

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

        state = sticks(128, 128, 128, 128);
        state.buttons = button::kL3 | button::kR3;
        assert(mapper.apply(state, true));
        assert((state.buttons & button::kTouchpadClick) != 0);
        assert(state.touch1Active && state.touch1X == 960 && state.touch1Y == 540);
        assert(state.touch2Active && state.touch2X == 960 && state.touch2Y == 540);
        assert(mapper.stats().touchpadClicks == 3);

        state = sticks(128, 128, 128, 128);
        mapper.apply(state, true);
        assert(!state.touch1Active && !state.touch2Active);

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

        state = sticks(255, 128, 128, 128);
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
    {
        assert(turboSendsCreate(TouchpadStickMode::Off, kAllTouchpadStickButtons));
        assert(turboSendsCreate(TouchpadStickMode::RightStick, kTouchpadStickButtonFn));
        assert(!turboSendsCreate(TouchpadStickMode::RightStick, kTouchpadStickButtonTurbo));
        assert(!turboSendsCreate(TouchpadStickMode::Split, kAllTouchpadStickButtons));

        TurboCreateMapper mapper;
        DualSenseInputState state{};
        state.buttons = button::kTouchpadClick;
        mapper.apply(state, kTouchpadStickButtonFn, true);
        assert(state.buttons == button::kTouchpadClick && mapper.presses() == 0);
        mapper.apply(state, kTouchpadStickButtonTurbo | kTouchpadStickButtonM1, true);
        assert(state.buttons == (button::kTouchpadClick | button::kCreate));
        state = {};
        mapper.apply(state, kTouchpadStickButtonTurbo, true);
        assert(state.buttons == button::kCreate && mapper.presses() == 1);
        state = {};
        mapper.apply(state, 0, true);
        assert(state.buttons == 0);
        mapper.apply(state, kTouchpadStickButtonTurbo, true);
        assert(mapper.presses() == 2);
        state = {};
        mapper.apply(state, kTouchpadStickButtonTurbo, false);
        assert(state.buttons == 0 && mapper.presses() == 2);
    }
    {
        const TurboPulseLatch::Clock::time_point start{};
        TurboPulseLatch latch;
        assert(latch.extend(kTouchpadStickButtonM2, start) == kTouchpadStickButtonM2);
        latch.observe(kTouchpadStickButtonTurbo, start);
        latch.observe(0, start + std::chrono::milliseconds(1));
        assert(latch.extend(kTouchpadStickButtonM2, start + std::chrono::milliseconds(59)) ==
               (kTouchpadStickButtonM2 | kTouchpadStickButtonTurbo));
        assert(latch.extend(0, start + TurboPulseLatch::kMinimumPress) == 0);
    }
    return 0;
}

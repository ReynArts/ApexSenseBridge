#undef NDEBUG
#include "dualsense/XboxPadState.h"
#include "platform/XInputMapping.h"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <iostream>

using namespace asb::dualsense;
namespace xinput = asb::platform::xinputButton;

namespace {

std::int16_t rate(double degreesPerSecond) {
    return static_cast<std::int16_t>(std::lround(degreesPerSecond * kGyroCountsPerDegreePerSecond));
}

void testRestAndSticks() {
    assert(buildXboxPadState({}) == XboxPadState{});
    DualSenseInputState state{};
    state.lx = 0;
    state.ly = 0;
    state.rx = 255;
    state.ry = 255;
    state.l2 = 12;
    state.r2 = 255;
    const auto pad = buildXboxPadState(state);
    assert(pad.leftX == -32768 && pad.leftY == 32767);
    assert(pad.rightX == 32767 && pad.rightY == -32768);
    assert(pad.leftTrigger == 12 && pad.rightTrigger == 255);
}

void testButtonsMatchTheController() {
    const auto pressed = [](std::uint16_t buttons, std::uint8_t dpad = 0) {
        DualSenseInputState state{};
        state.buttons = buttons;
        state.dpad = dpad;
        return buildXboxPadState(state).buttons;
    };
    assert(pressed(button::kCross) == xinput::kA && pressed(button::kCircle) == xinput::kB);
    assert(pressed(button::kSquare) == xinput::kX && pressed(button::kTriangle) == xinput::kY);
    assert(pressed(button::kTouchpadClick) == xinput::kBack && pressed(button::kCreate) == xinput::kBack);
    assert(pressed(button::kOptions) == xinput::kStart && pressed(button::kPs) == xboxButton::kGuide);
    assert(pressed(button::kL2 | button::kR2 | button::kMute) == 0);
    assert(pressed(0, 0x01 | 0x08) == (xinput::kDpadUp | xinput::kDpadRight));

    constexpr std::uint16_t kEverything =
        xinput::kDpadUp | xinput::kDpadDown | xinput::kDpadLeft | xinput::kDpadRight |
        xinput::kStart | xinput::kBack | xinput::kLeftThumb | xinput::kRightThumb |
        xinput::kLeftShoulder | xinput::kRightShoulder | xinput::kA | xinput::kB |
        xinput::kX | xinput::kY;
    DualSenseInputState roundTrip{};
    asb::platform::mapXInputButtons(kEverything, 0, 0, roundTrip);
    assert(buildXboxPadState(roundTrip).buttons == kEverything);
}

void testGyroAimsOnlyWhileAiming() {
    DualSenseInputState state{};
    state.gyroY = rate(-60.0);
    assert(buildXboxPadState(state).rightX == 0);
    state.l2 = kGyroStickAimTrigger;
    assert(buildXboxPadState(state).rightX == 0);
    state.l2 = 200;
    const auto right = buildXboxPadState(state);
    assert(right.rightX > 0 && right.rightY == 0);
    state.gyroY = rate(60.0);
    assert(buildXboxPadState(state).rightX < 0);
    state.gyroY = 0;
    state.gyroX = rate(60.0);
    const auto up = buildXboxPadState(state);
    assert(up.rightY > 0 && up.rightX == 0);
    state.gyroX = 0;
    state.gyroZ = rate(200.0);
    assert(buildXboxPadState(state).rightX == 0 && buildXboxPadState(state).rightY == 0);
}

void testGyroResponse() {
    DualSenseInputState state{};
    state.l2 = 255;
    state.gyroY = rate(-1.0);
    assert(buildXboxPadState(state).rightX == 0);
    std::int16_t previous = 0;
    for (const double speed : {2.0, 10.0, 40.0, 90.0, 150.0}) {
        state.gyroY = rate(-speed);
        const auto pad = buildXboxPadState(state);
        assert(pad.rightX > previous);
        assert(pad.rightX >= 7800);
        previous = pad.rightX;
    }
    assert(previous >= 32700);
    state.gyroY = -32768;
    assert(buildXboxPadState(state).rightX == 32767);

    state.gyroY = rate(-10.0);
    state.rx = 200;
    const auto both = buildXboxPadState(state).rightX;
    state.gyroY = 0;
    const auto stick = buildXboxPadState(state).rightX;
    assert(both > stick && both - stick < 3000);
    state.rx = 255;
    state.ry = 0;
    state.gyroX = rate(150.0);
    const auto corner = buildXboxPadState(state);
    assert(std::hypot(corner.rightX, corner.rightY) < 32780.0);
}

void testRumble() {
    const auto feedback = xboxRumbleFeedback(200, 40);
    assert(feedback.kind == FeedbackKind::HidOutput && feedback.requestsRumbleUpdate());
    assert(feedback.rumbleLeft == 200 && feedback.rumbleRight == 40);
    assert(!feedback.hasTriggerEffect() && !feedback.hasLightbarColor());
    assert(xboxRumbleFeedback(0, 0).requestsRumbleUpdate());
}

} // namespace

int main() {
    testRestAndSticks();
    testButtonsMatchTheController();
    testGyroAimsOnlyWhileAiming();
    testGyroResponse();
    testRumble();
    std::cout << "Xbox pad state tests passed.\n";
}

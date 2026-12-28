#include "dualsense/XboxPadState.h"

#include "platform/XInputMapping.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace asb::dualsense {
namespace {

double axisUnit(std::uint8_t value) noexcept {
    const int offset = static_cast<int>(value) - 0x80;
    return offset < 0 ? offset / 128.0 : offset / 127.0;
}

std::int16_t axisCounts(double unit) noexcept {
    const double limited = std::clamp(unit, -1.0, 1.0);
    return static_cast<std::int16_t>(std::lround(limited * (limited < 0.0 ? 32768.0 : 32767.0)));
}

std::uint16_t xboxButtons(const DualSenseInputState& state) noexcept {
    using namespace platform::xinputButton;
    constexpr std::array<std::pair<std::uint16_t, std::uint16_t>, 12> kButtons{{
        {button::kCross, kA},
        {button::kCircle, kB},
        {button::kSquare, kX},
        {button::kTriangle, kY},
        {button::kL1, kLeftShoulder},
        {button::kR1, kRightShoulder},
        {button::kL3, kLeftThumb},
        {button::kR3, kRightThumb},
        {button::kOptions, kStart},
        {button::kCreate, kBack},
        {button::kTouchpadClick, kBack},
        {button::kPs, xboxButton::kGuide},
    }};
    std::uint16_t result = 0;
    for (const auto& [source, target] : kButtons) {
        if (state.buttons & source) result |= target;
    }
    if (state.dpad & 0x01) result |= kDpadUp;
    if (state.dpad & 0x02) result |= kDpadDown;
    if (state.dpad & 0x04) result |= kDpadLeft;
    if (state.dpad & 0x08) result |= kDpadRight;
    return result;
}

void addGyro(const DualSenseInputState& state, double& x, double& y) noexcept {
    if (state.l2 <= kGyroStickAimTrigger) return;
    const double right = -state.gyroY / kGyroCountsPerDegreePerSecond;
    const double up = state.gyroX / kGyroCountsPerDegreePerSecond;
    const double rate = std::hypot(right, up);
    if (rate <= kGyroStickRestDegreesPerSecond) return;

    const double pushed = (std::min)(1.0, std::hypot(x, y) / kGyroStickDeadzone);
    const double deadzone = kGyroStickDeadzone * (1.0 - pushed);
    const double moved = (std::min)(
        1.0, (rate - kGyroStickRestDegreesPerSecond) /
                 (kGyroStickFullDegreesPerSecond - kGyroStickRestDegreesPerSecond));
    const double deflection = deadzone + (1.0 - deadzone) * moved;
    x += right / rate * deflection;
    y += up / rate * deflection;
    const double length = std::hypot(x, y);
    if (length > 1.0) {
        x /= length;
        y /= length;
    }
}

} // namespace

XboxPadState buildXboxPadState(const DualSenseInputState& state) noexcept {
    XboxPadState pad{};
    pad.buttons = xboxButtons(state);
    pad.leftTrigger = state.l2;
    pad.rightTrigger = state.r2;
    pad.leftX = axisCounts(axisUnit(state.lx));
    pad.leftY = axisCounts(-axisUnit(state.ly));
    double rightX = axisUnit(state.rx);
    double rightY = -axisUnit(state.ry);
    addGyro(state, rightX, rightY);
    pad.rightX = axisCounts(rightX);
    pad.rightY = axisCounts(rightY);
    return pad;
}

DualSenseFeedback xboxRumbleFeedback(std::uint8_t leftMotor,
                                     std::uint8_t rightMotor) noexcept {
    DualSenseFeedback feedback{};
    feedback.enableBits1 = 0x03;
    feedback.rumbleLeft = leftMotor;
    feedback.rumbleRight = rightMotor;
    return feedback;
}

} // namespace asb::dualsense

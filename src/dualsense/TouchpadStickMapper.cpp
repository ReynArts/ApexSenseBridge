#include "dualsense/TouchpadStickMapper.h"

#include <algorithm>
#include <cmath>

namespace asb::dualsense {

namespace {

constexpr bool equalsIgnoreCase(std::string_view left,
                                std::string_view right) noexcept {
    if (left.size() != right.size()) return false;
    for (std::size_t index = 0; index < left.size(); ++index) {
        const auto lower = [](char c) noexcept {
            return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
        };
        if (lower(left[index]) != lower(right[index])) return false;
    }
    return true;
}

} // namespace

std::optional<TouchpadStickMode> parseTouchpadStickMode(
    std::string_view name) noexcept {
    if (equalsIgnoreCase(name, "off")) return TouchpadStickMode::Off;
    if (equalsIgnoreCase(name, "center")) return TouchpadStickMode::Center;
    if (equalsIgnoreCase(name, "split") || equalsIgnoreCase(name, "sides")) {
        return TouchpadStickMode::Split;
    }
    return std::nullopt;
}

std::string_view touchpadStickModeName(TouchpadStickMode mode) noexcept {
    switch (mode) {
    case TouchpadStickMode::Off: return "off";
    case TouchpadStickMode::Center: return "center";
    case TouchpadStickMode::Split: return "split";
    }
    return "center";
}

TouchpadStickMapper::TouchpadStickMapper(TouchpadStickMode mode) noexcept
    : mode_(mode) {}

void TouchpadStickMapper::setMode(TouchpadStickMode mode) noexcept {
    mode_ = mode;
    reset();
}

void TouchpadStickMapper::reset() noexcept {
    centerTouch_ = TouchState{};
    leftTouch_ = TouchState{};
    rightTouch_ = TouchState{};
    modifierHeld_ = false;
    applying_ = false;
}

TouchpadStickMapper::StickVector TouchpadStickMapper::readStick(
    std::uint8_t x, std::uint8_t y) noexcept {
    double nx = (static_cast<int>(x) - 128) / 127.0;
    double ny = (128 - static_cast<int>(y)) / 127.0;
    double magnitude = std::hypot(nx, ny);
    if (magnitude > 1.0) {
        nx /= magnitude;
        ny /= magnitude;
        magnitude = 1.0;
    }
    return StickVector{nx, ny, magnitude};
}

bool TouchpadStickMapper::shouldBeActive(const TouchState& touch,
                                         double magnitude) noexcept {
    return touch.active ? magnitude >= kReleaseDeadzone
                        : magnitude >= kEngageDeadzone;
}

std::uint16_t TouchpadStickMapper::travelCoordinate(
    std::uint16_t anchor, double travel, double unit) noexcept {
    const auto value = static_cast<long>(
        std::lround(static_cast<double>(anchor) + travel * unit));
    return static_cast<std::uint16_t>(
        std::clamp(value, 0L, static_cast<long>(kTouchpadWidth - 1)));
}

bool TouchpadStickMapper::updateTouch(TouchState& touch,
                                      const StickVector& stick,
                                      std::uint16_t anchorX,
                                      std::uint16_t anchorY,
                                      std::uint16_t travelX,
                                      std::uint16_t travelY,
                                      bool& activation) noexcept {
    activation = false;
    if (!shouldBeActive(touch, stick.magnitude)) {
        touch = TouchState{};
        return false;
    }
    if (!touch.active) {
        touch = TouchState{};
        touch.active = true;
        touch.justActivated = true;
        touch.x = anchorX;
        touch.y = anchorY;
        activation = true;
        return true;
    }
    if (touch.justActivated) {
        // The first report places the finger at the anchor. The next bridge
        // loop iteration (a few ms later) moves it towards the stick, so games
        // observe a touch-down followed by a clean directional swipe.
        touch.justActivated = false;
    }
    const double factor = std::clamp(
        (stick.magnitude - kReleaseDeadzone) / (1.0 - kReleaseDeadzone),
        0.0, 1.0);
    const double unitX = stick.x / stick.magnitude;
    const double unitY = stick.y / stick.magnitude;
    touch.x = travelCoordinate(anchorX, static_cast<double>(travelX),
                               unitX * factor);
    // DualSense touch Y grows downwards; stick Y is positive upwards.
    const auto y = static_cast<long>(std::lround(
        static_cast<double>(anchorY) - static_cast<double>(travelY) * unitY * factor));
    touch.y = static_cast<std::uint16_t>(
        std::clamp(y, 0L, static_cast<long>(kTouchpadHeight - 1)));
    return true;
}

bool TouchpadStickMapper::writeState(DualSenseInputState& state,
                                     bool touch1Active,
                                     std::uint16_t touch1X,
                                     std::uint16_t touch1Y,
                                     bool touch2Active,
                                     std::uint16_t touch2X,
                                     std::uint16_t touch2Y) noexcept {
    const bool changed =
        state.touch1Active != touch1Active || state.touch1X != touch1X ||
        state.touch1Y != touch1Y || state.touch2Active != touch2Active ||
        state.touch2X != touch2X || state.touch2Y != touch2Y;
    state.touch1Active = touch1Active;
    state.touch1X = touch1X;
    state.touch1Y = touch1Y;
    state.touch2Active = touch2Active;
    state.touch2X = touch2X;
    state.touch2Y = touch2Y;
    applying_ = touch1Active || touch2Active;
    return changed;
}

bool TouchpadStickMapper::clearTouches(DualSenseInputState& state) noexcept {
    centerTouch_ = TouchState{};
    leftTouch_ = TouchState{};
    rightTouch_ = TouchState{};
    if (!applying_) return false;
    const bool changed = state.touch1Active || state.touch2Active;
    state.touch1Active = false;
    state.touch2Active = false;
    applying_ = false;
    return changed;
}

bool TouchpadStickMapper::apply(DualSenseInputState& state,
                                bool modifierHeld) noexcept {
    modifierHeld_ = modifierHeld;
    if (!modifierHeld || mode_ == TouchpadStickMode::Off) {
        return clearTouches(state);
    }

    const StickVector left =
        readStick(state.lx, state.ly);
    const StickVector right =
        readStick(state.rx, state.ry);

    if (mode_ == TouchpadStickMode::Center) {
        const StickVector& stick =
            left.magnitude >= right.magnitude ? left : right;
        bool activation = false;
        const bool wasActive = centerTouch_.active;
        updateTouch(centerTouch_, stick, kCenterX, kCenterY,
                    kCenterTravelX, kCenterTravelY, activation);
        if (activation) ++stats_.touch1Activations;
        if (!centerTouch_.active && !wasActive && !applying_) return false;
        if (centerTouch_.active) ++stats_.activeReports;
        if (!centerTouch_.active) {
            centerTouch_ = TouchState{};
            return clearTouches(state);
        }
        // Center mode always owns both contact fields while active; a gesture
        // profile's second contact must not leak into the stick-driven state.
        return writeState(state, true, centerTouch_.x, centerTouch_.y,
                          false, state.touch2X, state.touch2Y);
    }

    // Split: each stick owns its own touch point and half of the touchpad.
    const bool wasLeftActive = leftTouch_.active;
    const bool wasRightActive = rightTouch_.active;
    bool leftActivation = false;
    bool rightActivation = false;
    updateTouch(leftTouch_, left, kLeftSideCenterX, kCenterY,
                kSideTravelX, kSideTravelY, leftActivation);
    updateTouch(rightTouch_, right, kRightSideCenterX, kCenterY,
                kSideTravelX, kSideTravelY, rightActivation);
    if (leftActivation) ++stats_.touch1Activations;
    if (rightActivation) ++stats_.touch2Activations;
    if (!leftTouch_.active && !rightTouch_.active &&
        !wasLeftActive && !wasRightActive && !applying_) {
        return false;
    }
    if (!leftTouch_.active && !rightTouch_.active) {
        return clearTouches(state);
    }
    ++stats_.activeReports;
    return writeState(state, leftTouch_.active, leftTouch_.x, leftTouch_.y,
                      rightTouch_.active, rightTouch_.x, rightTouch_.y);
}

} // namespace asb::dualsense

#include "dualsense/TouchpadStickMapper.h"

#include "flydigi/Apex6Imu.h"

#include <algorithm>
#include <array>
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

struct ButtonName {
    std::uint16_t bit;
    std::string_view name;
};

constexpr std::array<ButtonName, kTouchpadStickButtonCount> kButtonNames{{
    {kTouchpadStickButtonM1, "M1"},
    {kTouchpadStickButtonM2, "M2"},
    {kTouchpadStickButtonM3, "M3"},
    {kTouchpadStickButtonM4, "M4"},
    {kTouchpadStickButtonLM, "LM"},
    {kTouchpadStickButtonRM, "RM"},
    {kTouchpadStickButtonFn, "FN"},
    {kTouchpadStickButtonTurbo, "TURBO"},
}};

constexpr std::string_view trimView(std::string_view value) noexcept {
    while (!value.empty() &&
           (value.front() == ' ' || value.front() == '\t' ||
            value.front() == '\r' || value.front() == '\n')) {
        value.remove_prefix(1);
    }
    while (!value.empty() &&
           (value.back() == ' ' || value.back() == '\t' ||
            value.back() == '\r' || value.back() == '\n')) {
        value.remove_suffix(1);
    }
    return value;
}

constexpr bool isButtonDelimiter(char value) noexcept {
    return value == ',' || value == ';' || value == ' ' || value == '\t' ||
           value == '\r' || value == '\n' || value == '+' || value == '|';
}

}

std::optional<TouchpadStickMode> parseTouchpadStickMode(
    std::string_view name) noexcept {
    if (equalsIgnoreCase(name, "off")) return TouchpadStickMode::Off;
    if (equalsIgnoreCase(name, "right")) return TouchpadStickMode::RightStick;
    if (equalsIgnoreCase(name, "center")) return TouchpadStickMode::Center;
    if (equalsIgnoreCase(name, "split") || equalsIgnoreCase(name, "sides")) {
        return TouchpadStickMode::Split;
    }
    return std::nullopt;
}

std::string_view touchpadStickModeName(TouchpadStickMode mode) noexcept {
    switch (mode) {
    case TouchpadStickMode::Off: return "off";
    case TouchpadStickMode::RightStick: return "right";
    case TouchpadStickMode::Center: return "center";
    case TouchpadStickMode::Split: return "split";
    }
    return "center";
}

std::optional<std::uint16_t> parseTouchpadStickButtons(
    std::string_view spec) noexcept {
    spec = trimView(spec);
    if (spec.empty()) return std::nullopt;
    if (equalsIgnoreCase(spec, "all")) return kAllTouchpadStickButtons;
    if (equalsIgnoreCase(spec, "none")) return std::uint16_t{0};

    std::uint16_t mask = 0;
    bool any = false;
    std::size_t position = 0;
    while (position < spec.size()) {
        while (position < spec.size() && isButtonDelimiter(spec[position])) {
            ++position;
        }
        const std::size_t start = position;
        while (position < spec.size() && !isButtonDelimiter(spec[position])) {
            ++position;
        }
        const auto token = spec.substr(start, position - start);
        if (token.empty()) continue;
        any = true;
        bool found = false;
        for (const auto& entry : kButtonNames) {
            if (equalsIgnoreCase(token, entry.name)) {
                mask |= entry.bit;
                found = true;
                break;
            }
        }
        if (!found) return std::nullopt;
    }
    if (!any) return std::nullopt;
    return mask;
}

std::string formatTouchpadStickButtons(std::uint16_t mask) {
    if (mask == 0) return "none";
    std::string result;
    for (const auto& entry : kButtonNames) {
        if ((mask & entry.bit) == 0) continue;
        if (!result.empty()) result.push_back(',');
        result.append(entry.name);
    }
    return result.empty() ? std::string("none") : result;
}

std::uint16_t touchpadStickButtonsFromRaw(
    std::uint8_t extraButtons, std::uint8_t systemButtons) noexcept {
    std::uint16_t mask = 0;
    if ((extraButtons & asb::flydigi::apex6::kOperatorExtraM1) != 0) mask |= kTouchpadStickButtonM1;
    if ((extraButtons & asb::flydigi::apex6::kOperatorExtraM2) != 0) mask |= kTouchpadStickButtonM2;
    if ((extraButtons & asb::flydigi::apex6::kOperatorExtraM3) != 0) mask |= kTouchpadStickButtonM3;
    if ((extraButtons & asb::flydigi::apex6::kOperatorExtraM4) != 0) mask |= kTouchpadStickButtonM4;
    if ((extraButtons & asb::flydigi::apex6::kOperatorExtraLM) != 0) mask |= kTouchpadStickButtonLM;
    if ((extraButtons & asb::flydigi::apex6::kOperatorExtraRM) != 0) mask |= kTouchpadStickButtonRM;
    if ((systemButtons & asb::flydigi::apex6::kOperatorSystemFn) != 0) mask |= kTouchpadStickButtonFn;
    if ((systemButtons & asb::flydigi::apex6::kOperatorSystemTurbo) != 0) mask |= kTouchpadStickButtonTurbo;
    return mask;
}

void suppressStickInput(DualSenseInputState& state, TouchpadStickMode mode) noexcept {
    if (mode == TouchpadStickMode::Off) return;
    state.rx = 0x80;
    state.ry = 0x80;
    std::uint16_t clicks = button::kR3;
    if (mode != TouchpadStickMode::RightStick) {
        state.lx = 0x80;
        state.ly = 0x80;
        clicks = static_cast<std::uint16_t>(clicks | button::kL3);
    }
    state.buttons = static_cast<std::uint16_t>(
        state.buttons & ~static_cast<unsigned>(clicks));
}

TouchpadStickMapper::TouchpadStickMapper(TouchpadStickMode mode) noexcept
    : mode_(mode) {}

void TouchpadStickMapper::setMode(TouchpadStickMode mode) noexcept {
    mode_ = mode;
    reset();
}

void TouchpadStickMapper::reset() noexcept {
    leftTouch_ = TouchState{};
    rightTouch_ = TouchState{};
    modifierHeld_ = false;
    applying_ = false;
    clickHeldPrev_ = false;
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
                                      bool clickHeld,
                                      std::uint16_t anchorX,
                                      std::uint16_t anchorY,
                                      std::uint16_t travelX,
                                      std::uint16_t travelY,
    bool& activation) noexcept {
    activation = false;
    const bool stickActive = shouldBeActive(touch, stick.magnitude);
    if (!stickActive && !clickHeld) {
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
        touch.justActivated = false;
    }
    if (!stickActive) {
        touch.x = anchorX;
        touch.y = anchorY;
        return true;
    }
    const double factor = std::clamp(
        (stick.magnitude - kReleaseDeadzone) / (1.0 - kReleaseDeadzone),
        0.0, 1.0);
    const double unitX = stick.x / stick.magnitude;
    const double unitY = stick.y / stick.magnitude;
    touch.x = travelCoordinate(anchorX, static_cast<double>(travelX),
                               unitX * factor);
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
        clickHeldPrev_ = false;
        return clearTouches(state);
    }

    const bool rightOnly = mode_ == TouchpadStickMode::RightStick;
    const bool leftClick = !rightOnly && (state.buttons & button::kL3) != 0;
    const bool rightClick = (state.buttons & button::kR3) != 0;
    const bool clickHeld = leftClick || rightClick;
    const auto buttonsBefore = state.buttons;
    if (clickHeld) {
        if (!clickHeldPrev_) ++stats_.touchpadClicks;
        clickHeldPrev_ = true;
        state.buttons |= button::kTouchpadClick;
    } else {
        clickHeldPrev_ = false;
    }

    const StickVector left =
        readStick(state.lx, state.ly);
    const StickVector right =
        readStick(state.rx, state.ry);

    if (rightOnly) {
        const bool wasActive = leftTouch_.active;
        bool activation = false;
        updateTouch(leftTouch_, right, rightClick, kCenterX, kCenterY,
                    kCenterTravelX, kCenterTravelY, activation);
        if (activation) ++stats_.touch1Activations;
        if (!leftTouch_.active) {
            return wasActive || applying_ ? clearTouches(state) : false;
        }
        ++stats_.activeReports;
        const bool changed = writeState(state, true, leftTouch_.x, leftTouch_.y, false, 0, 0);
        return changed || state.buttons != buttonsBefore;
    }

    if (mode_ == TouchpadStickMode::Center) {
        const bool wasLeftActive = leftTouch_.active;
        const bool wasRightActive = rightTouch_.active;
        bool leftActivation = false;
        bool rightActivation = false;
        updateTouch(leftTouch_, left, leftClick, kCenterX, kCenterY,
                    kCenterTravelX, kCenterTravelY, leftActivation);
        updateTouch(rightTouch_, right, rightClick, kCenterX, kCenterY,
                    kCenterTravelX, kCenterTravelY, rightActivation);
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
        const bool changed = writeState(
            state, leftTouch_.active, leftTouch_.x, leftTouch_.y,
            rightTouch_.active, rightTouch_.x, rightTouch_.y);
        return changed || state.buttons != buttonsBefore;
    }

    const bool wasLeftActive = leftTouch_.active;
    const bool wasRightActive = rightTouch_.active;
    bool leftActivation = false;
    bool rightActivation = false;
    updateTouch(leftTouch_, left, leftClick, kLeftSideCenterX, kCenterY,
                kSideTravelX, kSideTravelY, leftActivation);
    updateTouch(rightTouch_, right, rightClick, kRightSideCenterX, kCenterY,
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
    const bool changed = writeState(
        state, leftTouch_.active, leftTouch_.x, leftTouch_.y,
        rightTouch_.active, rightTouch_.x, rightTouch_.y);
    return changed || state.buttons != buttonsBefore;
}

}

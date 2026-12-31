#pragma once

#include "dualsense/DualSenseInput.h"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace asb::dualsense {

enum class TouchpadStickMode {
    Off,
    RightStick,
    Center,
    Split,
};

[[nodiscard]] std::optional<TouchpadStickMode> parseTouchpadStickMode(
    std::string_view name) noexcept;
[[nodiscard]] std::string_view touchpadStickModeName(
    TouchpadStickMode mode) noexcept;

inline constexpr std::uint16_t kTouchpadStickButtonM1 = 1u << 0;
inline constexpr std::uint16_t kTouchpadStickButtonM2 = 1u << 1;
inline constexpr std::uint16_t kTouchpadStickButtonM3 = 1u << 2;
inline constexpr std::uint16_t kTouchpadStickButtonM4 = 1u << 3;
inline constexpr std::uint16_t kTouchpadStickButtonLM = 1u << 4;
inline constexpr std::uint16_t kTouchpadStickButtonRM = 1u << 5;
inline constexpr std::uint16_t kTouchpadStickButtonFn = 1u << 6;
inline constexpr std::uint16_t kTouchpadStickButtonTurbo = 1u << 7;
inline constexpr std::uint16_t kAllTouchpadStickButtons = 0x00FF;
inline constexpr std::uint16_t kTouchpadStickButtonCount = 8;

[[nodiscard]] std::optional<std::uint16_t> parseTouchpadStickButtons(
    std::string_view spec) noexcept;
[[nodiscard]] std::string formatTouchpadStickButtons(std::uint16_t mask);
[[nodiscard]] std::uint16_t touchpadStickButtonsFromRaw(
    std::uint8_t extraButtons, std::uint8_t systemButtons) noexcept;

[[nodiscard]] constexpr std::uint16_t apex5TouchpadStickButtons(std::uint16_t mask) noexcept {
    return static_cast<std::uint16_t>(mask & ~kTouchpadStickButtonTurbo);
}
void suppressStickInput(DualSenseInputState& state, TouchpadStickMode mode) noexcept;

[[nodiscard]] constexpr bool turboSendsCreate(TouchpadStickMode mode,
                                              std::uint16_t touchpadButtons) noexcept {
    return mode == TouchpadStickMode::Off ||
           (touchpadButtons & kTouchpadStickButtonTurbo) == 0;
}

class TurboCreateMapper {
public:
    void apply(DualSenseInputState& state, std::uint16_t heldButtons, bool enabled) noexcept {
        const bool pressed = enabled && (heldButtons & kTouchpadStickButtonTurbo) != 0;
        if (pressed) {
            state.buttons = static_cast<std::uint16_t>(state.buttons | button::kCreate);
            if (!pressed_) ++presses_;
        }
        pressed_ = pressed;
    }
    [[nodiscard]] std::uint64_t presses() const noexcept { return presses_; }

private:
    bool pressed_ = false;
    std::uint64_t presses_ = 0;
};

class TurboPulseLatch {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr auto kMinimumPress = std::chrono::milliseconds(60);

    void observe(std::uint16_t buttons, Clock::time_point now) noexcept {
        if ((buttons & kTouchpadStickButtonTurbo) != 0) seenAt_ = now;
    }
    [[nodiscard]] std::uint16_t extend(std::uint16_t buttons, Clock::time_point now) const noexcept {
        return seenAt_ && now - *seenAt_ < kMinimumPress
            ? static_cast<std::uint16_t>(buttons | kTouchpadStickButtonTurbo) : buttons;
    }

private:
    std::optional<Clock::time_point> seenAt_;
};

struct TouchpadStickStats {
    std::uint64_t touch1Activations = 0;
    std::uint64_t touch2Activations = 0;
    std::uint64_t activeReports = 0;
    std::uint64_t touchpadClicks = 0;
};

class TouchpadStickMapper {
public:
    static constexpr double kEngageDeadzone = 0.18;
    static constexpr double kReleaseDeadzone = 0.10;
    static constexpr std::uint16_t kTouchpadWidth = 1920;
    static constexpr std::uint16_t kTouchpadHeight = 943;
    static constexpr std::uint16_t kCenterX = 960;
    static constexpr std::uint16_t kCenterY = 540;
    static constexpr std::uint16_t kCenterTravelX = 880;
    static constexpr std::uint16_t kCenterTravelY = 380;
    static constexpr std::uint16_t kLeftSideCenterX = 480;
    static constexpr std::uint16_t kRightSideCenterX = 1440;
    static constexpr std::uint16_t kSideTravelX = 420;
    static constexpr std::uint16_t kSideTravelY = 380;

    explicit TouchpadStickMapper(
        TouchpadStickMode mode = TouchpadStickMode::Center) noexcept;

    void setMode(TouchpadStickMode mode) noexcept;
    [[nodiscard]] TouchpadStickMode mode() const noexcept { return mode_; }
    void reset() noexcept;

    bool apply(DualSenseInputState& state, bool modifierHeld) noexcept;

    [[nodiscard]] bool modifierHeld() const noexcept { return modifierHeld_; }
    [[nodiscard]] bool touchActive() const noexcept {
        return leftTouch_.active || rightTouch_.active;
    }
    [[nodiscard]] TouchpadStickStats stats() const noexcept { return stats_; }

private:
    struct TouchState {
        bool active = false;
        bool justActivated = false;
        std::uint16_t x = 0;
        std::uint16_t y = 0;
    };

    struct StickVector {
        double x = 0.0;
        double y = 0.0;
        double magnitude = 0.0;
    };

    static StickVector readStick(std::uint8_t x, std::uint8_t y) noexcept;
    static bool shouldBeActive(const TouchState& touch,
                               double magnitude) noexcept;
    static std::uint16_t travelCoordinate(std::uint16_t anchor,
                                          double travel, double unit) noexcept;
    bool updateTouch(TouchState& touch, const StickVector& stick, bool clickHeld,
                     std::uint16_t anchorX, std::uint16_t anchorY,
                     std::uint16_t travelX, std::uint16_t travelY,
                     bool& activation) noexcept;
    bool writeState(DualSenseInputState& state, bool touch1Active,
                    std::uint16_t touch1X, std::uint16_t touch1Y,
                    bool touch2Active, std::uint16_t touch2X,
                    std::uint16_t touch2Y) noexcept;
    bool clearTouches(DualSenseInputState& state) noexcept;

    TouchpadStickMode mode_;
    TouchState leftTouch_;
    TouchState rightTouch_;
    bool modifierHeld_ = false;
    bool applying_ = false;
    bool clickHeldPrev_ = false;
    TouchpadStickStats stats_{};
};

}

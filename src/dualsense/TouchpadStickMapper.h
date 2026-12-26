#pragma once

#include "dualsense/DualSenseInput.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace asb::dualsense {

// How a held Apex 6 expansion button turns the sticks into touchpad movement.
enum class TouchpadStickMode {
    Off,
    // Two independent touch points, each starting at the touchpad centre and
    // able to travel over the whole pad: left stick = touch 1, right stick =
    // touch 2. Both sticks can be used at the same time.
    Center,
    // Two independent touch points: left stick = left side (touch 1),
    // right stick = right side (touch 2).
    Split,
};

[[nodiscard]] std::optional<TouchpadStickMode> parseTouchpadStickMode(
    std::string_view name) noexcept;
[[nodiscard]] std::string_view touchpadStickModeName(
    TouchpadStickMode mode) noexcept;

// Canonical modifier-button bits. One or several buttons can be selected to
// arm the touchpad; the names are also used by the Tray setting, CLI and logs.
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

// Comma/semicolon/space separated names (M1..M4, LM, RM, FN, TURBO), or
// "all" / "none". Unknown names or an empty spec return nullopt.
[[nodiscard]] std::optional<std::uint16_t> parseTouchpadStickButtons(
    std::string_view spec) noexcept;
[[nodiscard]] std::string formatTouchpadStickButtons(std::uint16_t mask);
// Maps the raw Apex 6 operator-report button bytes to canonical bits.
[[nodiscard]] std::uint16_t touchpadStickButtonsFromRaw(
    std::uint8_t extraButtons, std::uint8_t systemButtons) noexcept;

// The same stick is being used as a touchpad while a modifier is held.
// Centre both stick axes and remove L3/R3 from the report the game receives,
// so moving the stick does not move the camera and pressing it does not trigger
// a normal stick click. Other buttons are left untouched.
void suppressStickInput(DualSenseInputState& state) noexcept;

struct TouchpadStickStats {
    std::uint64_t touch1Activations = 0;
    std::uint64_t touch2Activations = 0;
    std::uint64_t activeReports = 0;
    std::uint64_t touchpadClicks = 0;
};

// Turns left/right stick deflection into DualSense touchpad contacts while an
// Apex 6 expansion button is held (LM/RM, M1-M4, FN / quick profile switch or
// TURBO). A touch is only emitted while its stick leaves the deadzone, so
// holding an expansion button alone never taps the touchpad.
// Pressing a stick (L3/R3) while the modifier is held also presses the
// Virtual DualSense touchpad (kTouchpadClick). L3 anchors/touches the left
// contact at its centre; R3 does the same for the right contact. Both can be
// clicked at once.
//
// Center mode gives each stick its own touch point: both start at the centre
// and can travel over the whole pad, so the left and right sticks can be used
// simultaneously. Split mode gives each stick its own touch point and half of
// the pad. On the first report of a touch the contact starts at its anchor
// (centre or side centre); the following report follows the stick, which gives
// games a clean touch-down + swipe.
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

    // Applies touchpad contact state for the current input sample. The stick
    // bytes in `state` are read before the touch fields are written. Returns
    // true when a touch field changed and the state should be forwarded.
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

} // namespace asb::dualsense

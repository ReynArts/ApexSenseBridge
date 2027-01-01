#pragma once

#include "dualsense/DualSenseInput.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace asb::dualsense {

// How an Apex 6 expansion button turns the sticks into touchpad movement.
enum class TouchpadStickMode {
    Off,
    // Two independent touch points, each starting at the touchpad centre and
    // able to travel over the whole pad: left stick = touch 1, right stick =
    // touch 2. Both sticks can be used at the same time.
    Center,
    // Two independent touch points: left stick = left side (touch 1),
    // right stick = right side (touch 2).
    Split,
    RightStick,
};

// How the selected modifier button(s) activate the stick touchpad:
// Hold   = the touchpad is only active while one of the selected buttons is
//          held down (legacy behavior).
// Toggle = a fresh press of a selected button switches the touchpad on/off;
//          it stays armed after the button is released until pressed again.
enum class TouchpadStickActivation {
    Hold,
    Toggle,
};

[[nodiscard]] std::optional<TouchpadStickMode> parseTouchpadStickMode(
    std::string_view name) noexcept;
[[nodiscard]] std::string_view touchpadStickModeName(
    TouchpadStickMode mode) noexcept;

[[nodiscard]] std::optional<TouchpadStickActivation> parseTouchpadStickActivation(
    std::string_view name) noexcept;
[[nodiscard]] std::string_view touchpadStickActivationName(
    TouchpadStickActivation activation) noexcept;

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
void suppressStickInput(DualSenseInputState& state, TouchpadStickMode mode) noexcept;

// Keeps the full modifier mask intact when the operator stream is available.
// (Do not write `stream && mask`: that collapses every non-zero mask to 1.)
[[nodiscard]] constexpr std::uint16_t touchpadStickButtonMaskOrNone(
    bool streamAvailable, std::uint16_t rawMask) noexcept {
    return streamAvailable ? rawMask : 0;
}

struct TouchpadStickStats {
    std::uint64_t touch1Activations = 0;
    std::uint64_t touch2Activations = 0;
    std::uint64_t activeReports = 0;
    std::uint64_t touchpadClicks = 0;
};

// Smooths the mapped touchpad contact coordinates with an exponential low-pass
// filter (time constant, seconds). The first active report adopts the mapped
// anchor immediately (no lag on touch-down); lifting is immediate too. Call
// apply() after TouchpadStickMapper::apply() with the same delta time, and
// reset() whenever the mapper is reset or the stick touchpad is disarmed.
class TouchpadStickSmoother {
public:
    explicit TouchpadStickSmoother(double timeConstantSeconds = 0.04) noexcept;
    void setTimeConstant(double seconds) noexcept;
    [[nodiscard]] double timeConstant() const noexcept { return timeConstant_; }
    void reset() noexcept;
    // Smooths state.touch1X/Y and touch2X/Y toward their current target values.
    // Returns true when either active contact's coordinate changed.
    bool apply(DualSenseInputState& state, double deltaSeconds) noexcept;

private:
    double timeConstant_ = 0.04;
    bool have_[2] = {false, false};
    double x_[2] = {0.0, 0.0};
    double y_[2] = {0.0, 0.0};
};

// Turns left/right stick deflection into DualSense touchpad contacts while an
// Apex 6 expansion button is armed (LM/RM, M1-M4, FN / quick profile switch or
// TURBO). A touch is only emitted while its stick leaves the deadzone, so
// holding an expansion button alone never taps the touchpad.
//
// Two-finger map pinch gestures (GTA 6):
// - Spread / zoom in (outward strokes): a contact starts at its anchor when
//   its stick leaves the centre (>= kEngageDeadzone) and travels outward with
//   the stick. As soon as the stick starts returning toward the centre (its
//   magnitude drops by kInwardReleaseDelta from the peak reached during this
//   stroke), that contact is treated as a lifted finger immediately: it is
//   emitted as inactive and the inward stick motion does NOT drag the touch
//   point back toward the middle. The same stick is then "disarmed" until it
//   returns to the centre (<= kRecenterDeadzone); only after that can a new
//   outward movement start another touch. Both sticks are independent.
// - Pinch / zoom out from neutral: when BOTH sticks point toward each other
//   (left stick deflected right, right stick deflected left, both past the
//   engage deadzone), each contact starts on the outer boundary of the pad in
//   the direction opposite its own stick tilt and travels toward the centre at
//   that same angle as the sticks converge. A purely horizontal pinch starts
//   at the left/right edges (80/1840, 540); a diagonal pinch starts at the
//   matching corner/edge point (e.g. up-right stick -> bottom-left edge) and
//   travels diagonally to (960, 540). At full inward deflection both contacts
//   meet at the centre. Moving the sticks back toward neutral lifts both
//   contacts and, like the outward strokes, requires the sticks to return to
//   the centre before the next touch can start. Only Center mode uses this
//   paired mapping; Split keeps its half-pad anchors.
// - Two-finger rotation: when the sticks point mainly vertically in opposite
//   directions (left stick up + right stick down = clockwise, or left stick
//   down + right stick up = counter-clockwise), two contacts sit on a circle
//   around the pad centre and orbit continuously. Angular velocity is
//   proportional to the weaker vertical deflection and is smoothed, so the map
//   spins faster when both sticks are pushed further; reversing both sticks
//   reverses the spin without lifting the fingers. A vertical stick pair only
//   counts as rotation when each stick is steeper than kRotateVerticalDominance
//   (|y| >= 2.0*|x|); flatter inward pairs remain pinch-in and same-side
//   vertical pairs keep the ordinary mapping. Returning either stick toward
//   neutral / losing the opposing vertical pose lifts both and requires the
//   sticks to be centred before the next touch.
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
    static constexpr double kRecenterDeadzone = 0.10;
    // A drop of at least 3% of full stick travel from the peak magnitude of
    // this stroke means the stick has begun returning toward the centre. Small
    // sensor jitter below this threshold keeps the finger down.
    static constexpr double kInwardReleaseDelta = 0.03;
    // Inward pinch: both sticks must have an inward horizontal component of at
    // least this much to count as pointing toward each other. The contacts may
    // then travel at any angle: each starts on the boundary of the centre-mode
    // travel rectangle opposite its own stick tilt and converges to the centre.
    static constexpr double kPinchInAxisMin = 0.05;
    // Lower threshold used only to detect that BOTH sticks are starting to
    // head toward each other while one is still inside the engage deadzone.
    // This arms the pinch-out onset wait so the first stick cannot begin a
    // centre-anchored single touch (which the game could read as a small
    // zoom-in before the edge-to-centre pinch).
    static constexpr double kPinchInIntentMin = 0.02;
    // Bounds of the center-mode touch travel rectangle (1920x943 pad):
    // X 80..1840, Y 160..920. The pure-horizontal pinch anchors are 80/1840.
    static constexpr std::uint16_t kLeftEdgeX = 80;
    static constexpr std::uint16_t kRightEdgeX = 1840;
    static constexpr std::uint16_t kTopEdgeY = 160;
    static constexpr std::uint16_t kBottomEdgeY = 920;
    // Two-finger rotation (left up + right down = clockwise, reverse = CCW).
    // Both sticks must be mostly vertical (|y| >= 2.0*|x|) with at least
    // kRotateMinVertical opposite vertical deflection. The contacts orbit the
    // centre on a circle of radius kRotateRadius at up to kRotateMaxRadPerSec
    // (180 deg/s at full tilt); the angular velocity ramps with
    // kRotateAccelTimeConstant for a smooth start/stop and direction reversal.
    static constexpr double kRotateVerticalDominance = 2.0;
    static constexpr double kRotateMinVertical = 0.20;
    static constexpr double kRotateRadius = 300.0;
    static constexpr double kRotateMaxRadPerSec = 3.14159265358979323846;
    static constexpr double kRotateAccelTimeConstant = 0.07;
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
        TouchpadStickMode mode = TouchpadStickMode::Center,
        TouchpadStickActivation activation = TouchpadStickActivation::Hold) noexcept;

    void setMode(TouchpadStickMode mode) noexcept;
    [[nodiscard]] TouchpadStickMode mode() const noexcept { return mode_; }
    void setActivation(TouchpadStickActivation activation) noexcept;
    [[nodiscard]] TouchpadStickActivation activation() const noexcept { return activation_; }
    void reset() noexcept;

    // Applies touchpad contact state for the current input sample. The stick
    // bytes in `state` are read before the touch fields are written. Returns
    // true when a touch field changed and the state should be forwarded.
    // `deltaSeconds` is the time since the previous apply() call (clamped
    // internally) and drives the continuous two-finger rotation. The default
    // matches a 60 Hz frame.
    bool apply(DualSenseInputState& state, bool modifierHeld,
               double deltaSeconds = 0.016) noexcept;

    [[nodiscard]] bool modifierHeld() const noexcept { return modifierHeld_; }
    [[nodiscard]] bool touchActive() const noexcept {
        return leftTouch_.active || rightTouch_.active;
    }
    [[nodiscard]] bool rotating() const noexcept { return rotatePair_; }
    [[nodiscard]] double rotationAngle() const noexcept { return rotateAngle_; }
    [[nodiscard]] double rotationSpeed() const noexcept { return rotateSpeed_; }
    [[nodiscard]] TouchpadStickStats stats() const noexcept { return stats_; }

private:
    struct TouchState {
        bool active = false;
        bool justActivated = false;
        // Set when an outward stroke was lifted by returning the stick toward
        // the centre. Cleared only after the stick reaches the centre again.
        bool recenterRequired = false;
        // Largest stick magnitude reached during the current stroke; an inward
        // drop of kInwardReleaseDelta from it lifts the contact.
        double peakMagnitude = 0.0;
        std::uint16_t x = 0;
        std::uint16_t y = 0;
    };

    struct StickVector {
        double x = 0.0;
        double y = 0.0;
        double magnitude = 0.0;
    };

    struct PinchPoint {
        double x = 0.0;
        double y = 0.0;
    };

    static StickVector readStick(std::uint8_t x, std::uint8_t y) noexcept;
    static std::uint16_t travelCoordinate(std::uint16_t anchor,
                                          double travel, double unit) noexcept;
    // Boundary point (in touchpad pixels) where an inward-pinch contact starts
    // for the given stick tilt: the ray from the centre in the direction
    // opposite the stick's touch-space direction, intersected with the travel
    // rectangle. It is the pad edge for horizontal tilts and a corner/edge
    // point for diagonal or vertical tilts.
    static PinchPoint pinchInAnchor(const StickVector& stick) noexcept;
    // 0 at the engage deadzone, 1 at full deflection: moves the contact from
    // its boundary anchor all the way to the centre along its own angle.
    static double pinchInProgress(const StickVector& stick) noexcept;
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
    TouchpadStickActivation activation_ = TouchpadStickActivation::Hold;
    TouchState leftTouch_;
    TouchState rightTouch_;
    bool modifierHeld_ = false;
    bool modifierPressedPrev_ = false;
    bool toggleArmed_ = false;
    bool pinchInPair_ = false;
    bool spreadPair_ = false;
    bool rotatePair_ = false;
    double rotateAngle_ = 0.0;
    double rotateSpeed_ = 0.0;
    bool applying_ = false;
    bool clickHeldPrev_ = false;
    TouchpadStickStats stats_{};
};

} // namespace asb::dualsense

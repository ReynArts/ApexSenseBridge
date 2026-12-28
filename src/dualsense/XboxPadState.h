#pragma once

#include "dualsense/DualSenseFeedback.h"
#include "dualsense/DualSenseInput.h"

#include <cstdint>

namespace asb::dualsense {

namespace xboxButton {
inline constexpr std::uint16_t kGuide = 0x0400;
}

struct XboxPadState {
    std::uint16_t buttons = 0;
    std::uint8_t leftTrigger = 0;
    std::uint8_t rightTrigger = 0;
    std::int16_t leftX = 0;
    std::int16_t leftY = 0;
    std::int16_t rightX = 0;
    std::int16_t rightY = 0;

    bool operator==(const XboxPadState&) const = default;
};

inline constexpr std::uint8_t kGyroStickAimTrigger = 30;
inline constexpr double kGyroCountsPerDegreePerSecond = 16.384;
inline constexpr double kGyroStickRestDegreesPerSecond = 1.5;
inline constexpr double kGyroStickFullDegreesPerSecond = 150.0;
inline constexpr double kGyroStickDeadzone = 0.24;

[[nodiscard]] XboxPadState buildXboxPadState(const DualSenseInputState& state) noexcept;

[[nodiscard]] DualSenseFeedback xboxRumbleFeedback(std::uint8_t leftMotor,
                                                   std::uint8_t rightMotor) noexcept;

} // namespace asb::dualsense

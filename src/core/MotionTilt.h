#pragma once

#include <cmath>

namespace asb {

struct MotionTilt {
    double pitchDegrees = 0.0;
    double rollDegrees = 0.0;
};

[[nodiscard]] inline MotionTilt motionTilt(double ax, double ay, double az) noexcept {
    constexpr double kDegrees = 180.0 / 3.141592653589793;
    return {std::atan2(az, std::sqrt(ax * ax + ay * ay)) * kDegrees,
            std::atan2(ax, ay) * kDegrees};
}

} // namespace asb

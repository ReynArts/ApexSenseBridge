#pragma once

#include "core/TriggerEffect.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace asb::dualsense {

inline constexpr unsigned kApex6MaxVibrationPercent = 200U;
inline constexpr unsigned kApex6MaxTriggerPercent = 200U;

template<class T>
[[nodiscard]] T scaleEffectStrength(T value, unsigned percent) noexcept {
    return static_cast<T>(static_cast<int>(value) * static_cast<int>((std::min)(percent, 100U)) / 100);
}

[[nodiscard]] constexpr int boostApex6Magnitude(
    int magnitude, unsigned percent, int ceiling) noexcept {
    if (magnitude >= ceiling) return ceiling;
    const std::int64_t amplified = std::int64_t{magnitude} *
        std::clamp(percent, 100U, kApex6MaxVibrationPercent);
    if (amplified <= std::int64_t{ceiling} * 75) return static_cast<int>(amplified / 100);
    const std::int64_t remaining = std::int64_t{ceiling} * 125 - amplified;
    if (remaining <= 0) return ceiling;
    const std::int64_t divisor = std::int64_t{ceiling} * 10000;
    const int limited = ceiling -
        static_cast<int>((remaining * remaining + divisor - 1) / divisor);
    return (std::max)(magnitude, limited);
}

[[nodiscard]] inline std::int8_t scaleApex6GripStrength(std::int8_t value, unsigned percent) noexcept {
    const unsigned capped = (std::min)(percent, kApex6MaxVibrationPercent);
    if (capped <= 100U) return scaleEffectStrength(value, capped);
    const int boosted = boostApex6Magnitude(value < 0 ? -int{value} : int{value}, capped, 127);
    return static_cast<std::int8_t>(value < 0 ? -boosted : boosted);
}

[[nodiscard]] inline std::int8_t scaleApex6TriggerDrive(
    std::int8_t value, unsigned percent, int continuousMaximum) noexcept {
    const unsigned capped = (std::min)(percent, kApex6MaxTriggerPercent);
    if (capped <= 100U) return scaleEffectStrength(value, capped);
    const int magnitude = (std::min)(value < 0 ? -int{value} : int{value}, 127);
    const int boosted = (std::max)(magnitude,
                                   boostApex6Magnitude(magnitude, capped, continuousMaximum));
    return static_cast<std::int8_t>(value < 0 ? -boosted : boosted);
}

// Conventional grip-motor gain only. Never use this on signed PCM samples or
// trigger force fields. At or below 100% it is linear; above, a saturating
// curve lifts low/mid/high levels without hard clipping or wrapping.
[[nodiscard]] inline std::uint8_t scaleRumbleStrength(std::uint8_t value,
                                                     unsigned percent) noexcept {
    const unsigned capped = (std::min)(percent, 200U);
    if (capped <= 100U) {
        return static_cast<std::uint8_t>(static_cast<unsigned>(value) * capped / 100U);
    }
    const double remaining = 1.0 - static_cast<double>(value) / 255.0;
    const double exponent = 2.0 * static_cast<double>(capped) / 100.0 - 1.0;
    const long lifted = std::lround(255.0 * (1.0 - std::pow(remaining, exponent)));
    return static_cast<std::uint8_t>(std::clamp<long>(lifted, value, 255));
}

// Scale only force fields. Travel, zones, frequency and effect timing stay intact.
[[nodiscard]] inline ForceTriggerCommand scaleTriggerStrength(ForceTriggerCommand command, unsigned percent) noexcept {
    if (percent >= 100 || command.mode == TriggerMode::Normal) return command;
    if (percent == 0) return {command.side, TriggerMode::Normal, {}};
    auto scale = [percent](std::uint8_t value) { return scaleEffectStrength(value, percent); };
    switch (command.mode) {
    case TriggerMode::Race: command.params[1] = scale(command.params[1]); break;
    case TriggerMode::SniperBreak: command.params[2] = scale(command.params[2]); break;
    case TriggerMode::RecoilRattle: command.params[2] = scale(command.params[2]); break;
    default: break;
    }
    if ((command.mode == TriggerMode::Race && command.params[1] == 0) ||
        ((command.mode == TriggerMode::SniperBreak || command.mode == TriggerMode::RecoilRattle) && command.params[2] == 0))
        return {command.side, TriggerMode::Normal, {}};
    return command;
}

} // namespace asb::dualsense

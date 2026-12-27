#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <optional>

namespace asb::platform {

inline constexpr std::uint32_t kSessionBatteryUnknown = 0;
inline constexpr std::uint32_t kSessionBatteryCharging = 0x100U;
inline constexpr std::uint32_t kSessionBatteryKnown = 0x200U;
inline constexpr std::chrono::seconds kSessionBatteryMaximumAge{60};

class SessionBattery {
public:
    using Clock = std::chrono::steady_clock;

    void observe(std::uint8_t percent, bool charging, Clock::time_point now) noexcept {
        value_ = kSessionBatteryKnown | (charging ? kSessionBatteryCharging : 0U) |
                 (std::min)(std::uint32_t{percent}, std::uint32_t{100});
        observedAt_ = now;
    }

    void forget() noexcept { observedAt_.reset(); }

    [[nodiscard]] std::uint32_t state(Clock::time_point now) const noexcept {
        return observedAt_ && now - *observedAt_ <= kSessionBatteryMaximumAge
            ? value_ : kSessionBatteryUnknown;
    }

private:
    std::uint32_t value_ = kSessionBatteryUnknown;
    std::optional<Clock::time_point> observedAt_;
};

} // namespace asb::platform

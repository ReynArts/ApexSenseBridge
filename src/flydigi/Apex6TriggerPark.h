#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>

namespace asb::flydigi::apex6 {

enum class ParkedTrigger : std::uint8_t {
    None = 0,
    Left = 1,
    Right = 2,
};

inline std::atomic<std::uint8_t>& parkedTriggerState() noexcept {
    static std::atomic<std::uint8_t> state{static_cast<std::uint8_t>(ParkedTrigger::None)};
    return state;
}

inline ParkedTrigger parkedTrigger() noexcept {
    return static_cast<ParkedTrigger>(parkedTriggerState().load(std::memory_order_acquire));
}

inline void setParkedTrigger(ParkedTrigger side) noexcept {
    parkedTriggerState().store(static_cast<std::uint8_t>(side), std::memory_order_release);
}

inline constexpr auto kVendorTriggerLifetime = std::chrono::milliseconds(250);

inline std::atomic<std::chrono::steady_clock::rep>& vendorTriggerSampleState() noexcept {
    static std::atomic<std::chrono::steady_clock::rep> state{0};
    return state;
}

inline void noteVendorTriggerSample(std::chrono::steady_clock::time_point at) noexcept {
    vendorTriggerSampleState().store(at.time_since_epoch().count(), std::memory_order_release);
}

inline bool vendorTriggersLive(std::chrono::steady_clock::time_point now) noexcept {
    const auto sample = vendorTriggerSampleState().load(std::memory_order_acquire);
    if (sample == 0) return false;
    const std::chrono::steady_clock::time_point at{std::chrono::steady_clock::duration{sample}};
    return now - at <= kVendorTriggerLifetime;
}

}

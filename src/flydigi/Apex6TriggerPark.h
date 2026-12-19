#pragma once

#include <atomic>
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

}

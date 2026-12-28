#pragma once

#include "dualsense/DualSenseInput.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace asb::platform {

class XInputGamepad {
public:
    virtual ~XInputGamepad() = default;
    virtual bool poll(dualsense::DualSenseInputState& state, std::string& error) = 0;
    virtual bool queryBattery(std::uint8_t& batteryPercent, std::uint8_t& chargeState) {
        (void)batteryPercent;
        (void)chargeState;
        return false;
    }
    [[nodiscard]] virtual unsigned int index() const noexcept = 0;
};

void setVirtualXInputSlot(std::optional<unsigned int> slot) noexcept;
std::vector<unsigned int> connectedXInputGamepads();
std::unique_ptr<XInputGamepad> openXInputGamepad(
    std::optional<unsigned int> requestedIndex, std::string& error);
std::unique_ptr<XInputGamepad> openXInputGamepadForDevice(
    std::uint16_t vendorId,
    std::uint16_t productId,
    std::optional<unsigned int> requestedIndex,
    std::string& error);

} // namespace asb::platform

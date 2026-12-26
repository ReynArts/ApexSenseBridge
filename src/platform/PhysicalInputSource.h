#pragma once

#include "core/DeviceInfo.h"
#include "dualsense/DualSenseInput.h"
#include "platform/PhysicalInputActivity.h"
#include "platform/RearButtonBindings.h"

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace asb::platform {

enum class PhysicalInputStatus {
    State,
    Timeout,
    Disconnected,
    Error,
};

struct PhysicalInputSourceStats {
    std::uint64_t reports = 0;
    std::uint64_t timeouts = 0;
    std::uint64_t parseFailures = 0;
    std::uint64_t mappedReports = 0;
    std::uint64_t vendorReports = 0;
    std::uint64_t vendorStates = 0;
    std::uint64_t vendorParseFailures = 0;
    std::uint64_t vendorReadFailures = 0;
    std::uint64_t triggerSourceSwitches = 0;
    std::uint64_t vendorMaximumGapMs = 0;
    std::uint64_t vendorStaleTriggerGaps = 0;
    PhysicalInputActivityStats activity{};
    PhysicalTriggerSourceStats triggerSources{};
};

// Reads the complete physical APEX game state for the mandatory
// APEX -> bridge -> virtual DualSense path. A game must never consume this
// physical source directly while a DualSense bridge session is active.
class PhysicalInputSource {
public:
    virtual ~PhysicalInputSource() = default;

    virtual PhysicalInputStatus waitForState(
        dualsense::DualSenseInputState& state,
        std::chrono::milliseconds timeout,
        std::string& error) = 0;

    [[nodiscard]] virtual std::string_view backendName() const noexcept = 0;
    [[nodiscard]] virtual bool eventDriven() const noexcept = 0;
    [[nodiscard]] virtual PhysicalInputSourceStats stats() const noexcept = 0;
    // A centered HID trigger axis cannot represent LT+RT together. Such a
    // source is only gameplay-ready while its independent stream is live.
    [[nodiscard]] virtual bool requiresIndependentTriggers() const noexcept { return false; }
    [[nodiscard]] virtual bool independentTriggersReady() const noexcept { return true; }
    virtual void setBatteryState(std::uint8_t batteryPercent, std::uint8_t chargeState) noexcept {
        (void)batteryPercent;
        (void)chargeState;
    }
    virtual void setApex6DeviceType(std::uint8_t deviceType) noexcept {
        (void)deviceType;
    }
    virtual bool setRearButtonBindings(const rear::RearButtonBindings& bindings) noexcept {
        (void)bindings;
        return false;
    }
    // True while an Apex 6 expansion button (M1-M4, LM/RM), FN (quick
    // profile switch) or TURBO is held in the raw operator report. These
    // buttons are not exposed as separate mapped gamepad controls.
    // Canonical bits of Apex 6 expansion buttons currently held (M1-M4, LM,
    // RM, FN, TURBO); the bridge intersects them with the selected modifiers.
    [[nodiscard]] virtual std::uint16_t touchpadStickButtonMask() const noexcept {
        return 0;
    }
};

// Uses the game-controller HID collection belonging to the same Windows
// container as apexVendorInterface. --xinput-index remains an advanced escape
// hatch and explicitly selects the polling fallback.
std::unique_ptr<PhysicalInputSource> openPhysicalInputSource(
    const HidDeviceInfo& apexVendorInterface,
    std::optional<unsigned int> requestedXInputIndex,
    std::string& error);

} // namespace asb::platform

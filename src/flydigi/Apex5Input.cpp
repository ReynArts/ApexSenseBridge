#include "flydigi/Apex5Input.h"

#include "dualsense/TouchpadStickMapper.h"
#include "flydigi/Apex5Protocol.h"
#include "platform/XInputMapping.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <limits>

namespace asb::flydigi {
namespace {

std::int16_t signedLittleEndian(std::span<const std::uint8_t> report,
                                std::size_t offset) noexcept {
    const auto raw = static_cast<std::uint16_t>(
        report[offset] |
        static_cast<std::uint16_t>(report[offset + 1]) << 8U);
    return static_cast<std::int16_t>(raw);
}

std::int16_t scaleAccelerometer(std::int16_t value) noexcept {
    constexpr std::int32_t kApex5CountsPerG = 4096;
    const auto scaled = static_cast<std::int32_t>(value) *
                        dualsense::kAccelCountsPerG / kApex5CountsPerG;
    return static_cast<std::int16_t>((std::clamp)(
        scaled,
        static_cast<std::int32_t>((std::numeric_limits<std::int16_t>::min)()),
        static_cast<std::int32_t>((std::numeric_limits<std::int16_t>::max)())));
}

std::int16_t negated(std::int16_t value) noexcept {
    return static_cast<std::int16_t>((std::min)(
        -static_cast<std::int32_t>(value),
        static_cast<std::int32_t>((std::numeric_limits<std::int16_t>::max)())));
}

} // namespace

std::optional<dualsense::DualSenseInputState>
decodeApex5InputReport(std::span<const std::uint8_t> report,
                       std::uint8_t batteryPercent,
                       std::uint8_t chargeState) noexcept {
    if (report.size() < 30 || report[0] != kReportIdIn ||
        report[1] != kMagic0 || report[2] != kMagic1 ||
        report[3] != kCmdOperatorData) {
        return std::nullopt;
    }

    platform::XInputSnapshot snapshot{};
    snapshot.leftX = signedLittleEndian(report, 4);
    snapshot.leftY = signedLittleEndian(report, 6);
    snapshot.rightX = signedLittleEndian(report, 8);
    snapshot.rightY = signedLittleEndian(report, 10);
    snapshot.leftTrigger = report[16];
    snapshot.rightTrigger = report[17];

    const auto primary = report[12];
    const auto secondary = report[13];
    if (primary & 0x01) snapshot.buttons |= platform::xinputButton::kDpadUp;
    if (primary & 0x02) snapshot.buttons |= platform::xinputButton::kDpadRight;
    if (primary & 0x04) snapshot.buttons |= platform::xinputButton::kDpadDown;
    if (primary & 0x08) snapshot.buttons |= platform::xinputButton::kDpadLeft;
    if (primary & 0x10) snapshot.buttons |= platform::xinputButton::kA;
    if (primary & 0x20) snapshot.buttons |= platform::xinputButton::kB;
    if (primary & 0x40) snapshot.buttons |= platform::xinputButton::kBack;
    if (primary & 0x80) snapshot.buttons |= platform::xinputButton::kX;
    if (secondary & 0x01) snapshot.buttons |= platform::xinputButton::kY;
    if (secondary & 0x02) snapshot.buttons |= platform::xinputButton::kStart;
    if (secondary & 0x04) snapshot.buttons |= platform::xinputButton::kLeftShoulder;
    if (secondary & 0x08) snapshot.buttons |= platform::xinputButton::kRightShoulder;
    if (secondary & 0x40) snapshot.buttons |= platform::xinputButton::kLeftThumb;
    if (secondary & 0x80) snapshot.buttons |= platform::xinputButton::kRightThumb;

    auto state = platform::mapXInputState(snapshot);
    if (report[15] & 0x08) state.buttons |= dualsense::button::kPs;
    state.gyroX = signedLittleEndian(report, 18);
    state.gyroY = signedLittleEndian(report, 22);
    state.gyroZ = negated(signedLittleEndian(report, 20));
    state.accelX = scaleAccelerometer(signedLittleEndian(report, 24));
    state.accelY = scaleAccelerometer(signedLittleEndian(report, 28));
    state.accelZ = negated(scaleAccelerometer(signedLittleEndian(report, 26)));
    state.batteryPercent = batteryPercent;
    state.chargeState = chargeState;
    return state;
}

std::optional<std::uint16_t> decodeApex5TouchpadStickButtons(
    std::span<const std::uint8_t> report) noexcept {
    if (report.size() < 30 || report[0] != kReportIdIn ||
        report[1] != kMagic0 || report[2] != kMagic1 ||
        report[3] != kCmdOperatorData) {
        return std::nullopt;
    }
    return dualsense::touchpadStickButtonsFromRaw(report[14], report[15]);
}

void mergeApex5MappedControls(
    dualsense::DualSenseInputState& vendorState,
    const dualsense::DualSenseInputState& mappedState) noexcept {
    vendorState.lx = mappedState.lx;
    vendorState.ly = mappedState.ly;
    vendorState.rx = mappedState.rx;
    vendorState.ry = mappedState.ry;
    vendorState.l2 = mappedState.l2;
    vendorState.r2 = mappedState.r2;
    vendorState.dpad = mappedState.dpad;
    const auto psButton = vendorState.buttons & dualsense::button::kPs;
    vendorState.buttons = static_cast<std::uint16_t>(
        mappedState.buttons | psButton);
}

dualsense::DualSenseInputState composeApex5InputState(
    const dualsense::DualSenseInputState& mappedState,
    const std::optional<dualsense::DualSenseInputState>& vendorState,
    std::uint8_t batteryPercent,
    std::uint8_t chargeState) noexcept {
    Apex5InputComposer composer;
    return composer.compose(mappedState, vendorState,
                            Apex5InputComposer::Clock::duration::zero(),
                            batteryPercent, chargeState);
}

bool Apex5InputComposer::heldPairAgrees(
    const dualsense::DualSenseInputState& mappedState) const noexcept {
    const int mappedBalance = static_cast<int>(mappedState.l2) - mappedState.r2;
    const int heldBalance = static_cast<int>(heldL2_) - heldR2_;
    return std::abs(mappedBalance - heldBalance) <= kStaleTriggerAgreement;
}

bool Apex5InputComposer::heldPairPlausible(
    const dualsense::DualSenseInputState& mappedState) const noexcept {
    if (heldPairAgrees(mappedState)) return true;
    const int mappedBalance = static_cast<int>(mappedState.l2) - mappedState.r2;
    return mappedBalance < static_cast<int>(heldL2_) - kStaleTriggerAgreement &&
           mappedBalance > kStaleTriggerAgreement - static_cast<int>(heldR2_);
}

dualsense::DualSenseInputState Apex5InputComposer::compose(
    const dualsense::DualSenseInputState& mappedState,
    const std::optional<dualsense::DualSenseInputState>& vendorState,
    Clock::duration vendorTriggerAge,
    std::uint8_t batteryPercent,
    std::uint8_t chargeState) noexcept {
    auto state = vendorState.value_or(mappedState);
    mergeApex5MappedControls(state, mappedState);
    bool independent = false;
    if (vendorState && vendorTriggerAge <= kTriggerFreshness) {
        const bool engaged = vendorState->l2 > kIndependentEngageFloor &&
            vendorState->r2 > kIndependentEngageFloor;
        const bool kept = independent_ &&
            vendorState->l2 >= kIndependentReleaseFloor &&
            vendorState->r2 >= kIndependentReleaseFloor;
        independent = engaged || kept;
        heldL2_ = vendorState->l2;
        heldR2_ = vendorState->r2;
        silenceHoldCounted_ = false;
    } else if (independent_) {
        independent = vendorTriggerAge <= kHeldPairSilence &&
            heldPairPlausible(mappedState);
        if (independent && !silenceHoldCounted_ &&
            (!vendorState || !heldPairAgrees(mappedState))) {
            silenceHoldCounted_ = true;
            ++silenceHolds_;
        }
    }
    if (independent != independent_) {
        independent_ = independent;
        ++switches_;
    }
    if (independent_) {
        platform::mergeIndependentTriggers(heldL2_, heldR2_, state);
    }
    state.batteryPercent = batteryPercent;
    state.chargeState = chargeState;
    return state;
}

} // namespace asb::flydigi

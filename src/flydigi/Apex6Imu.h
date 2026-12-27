#pragma once

#include "flydigi/Apex6Protocol.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace asb::flydigi::apex6 {

inline constexpr std::uint8_t kFeatureImu = 0x01;
inline constexpr std::uint8_t kCmdReadTransport = 0x10;
inline constexpr std::uint8_t kCmdSetTransport = 0x11;
inline constexpr std::uint8_t kTransportKeep = 0xFF;
inline constexpr std::size_t kOperatorPrimaryButtonsOffset = 11;
inline constexpr std::size_t kOperatorSecondaryButtonsOffset = 12;
inline constexpr std::size_t kOperatorExtraButtonsOffset = 13;
inline constexpr std::size_t kOperatorSystemButtonsOffset = 14;
inline constexpr std::size_t kOperatorLeftTriggerOffset = 15;
inline constexpr std::size_t kOperatorRightTriggerOffset = 16;
inline constexpr std::size_t kOperatorGyroOffset = 17;
inline constexpr std::size_t kOperatorAccelOffset = 23;
inline constexpr std::size_t kOperatorMinimumFrame = 29;

// Raw button bits in the Apex 6 0xEF operator report. The standard buttons
// are also present in the mapped HID collection; these raw bytes are the only
// source for the six expansion buttons, FN (quick profile switch) and the
// TURBO key. Bits observed on Apex 6 Pro firmware 9.0.8.6.
inline constexpr std::uint8_t kOperatorExtraM1 = 0x04;
inline constexpr std::uint8_t kOperatorExtraM2 = 0x08;
inline constexpr std::uint8_t kOperatorExtraM3 = 0x10;
inline constexpr std::uint8_t kOperatorExtraM4 = 0x20;
inline constexpr std::uint8_t kOperatorExtraLM = 0x40;
inline constexpr std::uint8_t kOperatorExtraRM = 0x80;
inline constexpr std::uint8_t kOperatorSystemFn = 0x01;
inline constexpr std::uint8_t kOperatorSystemTurbo = 0x02;
inline constexpr std::uint8_t kOperatorSystemGuide = 0x08;
inline constexpr std::uint8_t kOperatorTouchpadStickExtraMask =
    static_cast<std::uint8_t>(kOperatorExtraM1 | kOperatorExtraM2 |
                              kOperatorExtraM3 | kOperatorExtraM4 |
                              kOperatorExtraLM | kOperatorExtraRM);
inline constexpr std::uint8_t kOperatorTouchpadStickSystemMask =
    static_cast<std::uint8_t>(kOperatorSystemFn | kOperatorSystemTurbo);

// Holding any of LM/RM, M1-M4, FN (quick profile switch) or TURBO activates
// the virtual touchpad while the left/right stick is deflected.
[[nodiscard]] constexpr bool operatorTouchpadStickModifierHeld(
    std::uint8_t extraButtons, std::uint8_t systemButtons) noexcept {
    return (extraButtons & kOperatorTouchpadStickExtraMask) != 0 ||
           (systemButtons & kOperatorTouchpadStickSystemMask) != 0;
}

struct RawMotion {
    std::array<std::int16_t, 3> gyro{};
    std::array<std::int16_t, 3> accel{};

    bool operator==(const RawMotion&) const = default;
};

struct OperatorTriggers {
    std::uint8_t left = 0;
    std::uint8_t right = 0;
    std::uint8_t primaryButtons = 0;
    std::uint8_t secondaryButtons = 0;
    std::uint8_t extraButtons = 0;
    std::uint8_t systemButtons = 0;

    bool operator==(const OperatorTriggers&) const = default;
};

struct MotionSample {
    std::int16_t gyroX = 0;
    std::int16_t gyroY = 0;
    std::int16_t gyroZ = 0;
    std::int16_t accelX = 0;
    std::int16_t accelY = 0;
    std::int16_t accelZ = 0;

    bool operator==(const MotionSample&) const = default;
};

struct MotionCalibration {
    // APEX 6 Pro sensor words: pitch, roll, yaw. DualSense expects pitch, yaw, roll.
    std::array<std::uint8_t, 3> gyroSource{0, 2, 1};
    std::array<std::int8_t, 3> gyroSign{1, 1, -1};
    std::array<std::uint8_t, 3> accelSource{0, 2, 1};
    std::array<std::int8_t, 3> accelSign{1, 1, -1};
    std::int32_t gyroNumerator = 1;
    std::int32_t gyroDenominator = 1;
    std::int32_t accelNumerator = 1051;
    std::int32_t accelDenominator = 500;
};

inline constexpr MotionCalibration kDefaultMotionCalibration{};
inline constexpr std::uint16_t kFirmwareReordersGyro = 0x9076;

[[nodiscard]] constexpr MotionCalibration calibrationFor(
    std::uint8_t deviceType, std::uint16_t firmwareMain) noexcept {
    if (deviceType == kCustomEditionDeviceType) {
        MotionCalibration calibration = kDefaultMotionCalibration;
        calibration.gyroSource = {0, 2, 1};
        calibration.gyroSign = {1, -1, -1};
        return calibration;
    }
    if (firmwareMain != 0 && firmwareMain < kFirmwareReordersGyro) {
        MotionCalibration calibration = kDefaultMotionCalibration;
        calibration.gyroSource = {1, 0, 2};
        calibration.gyroSign = {1, -1, -1};
        return calibration;
    }
    return kDefaultMotionCalibration;
}

enum class OperatorParse {
    NotOperatorFrame,
    InvalidChecksum,
    Motion,
};

struct TransportStatus {
    std::uint8_t field0 = 0;
    std::uint8_t field1 = 0;
    std::uint8_t field2 = 0;
    std::uint8_t field3 = 0;
    std::uint8_t field4 = 0;

    [[nodiscard]] bool takeoverActive() const noexcept { return field0 != 0; }
    [[nodiscard]] bool allowThirdParty() const noexcept { return field4 != 0; }

    bool operator==(const TransportStatus&) const = default;
};

[[nodiscard]] constexpr bool hasImu(std::uint8_t features) noexcept {
    return (features & kFeatureImu) != 0;
}

[[nodiscard]] OperatorParse parseOperatorReport(
    std::span<const std::uint8_t> report, RawMotion& motion) noexcept;

[[nodiscard]] OperatorParse parseOperatorReport(
    std::span<const std::uint8_t> report, RawMotion& motion,
    OperatorTriggers& triggers) noexcept;

[[nodiscard]] MotionSample convertMotion(
    const RawMotion& raw,
    const MotionCalibration& calibration = kDefaultMotionCalibration) noexcept;

[[nodiscard]] Report buildReadTransport();
[[nodiscard]] Report buildSetRawDataRouting(bool enable);
[[nodiscard]] std::optional<TransportStatus> parseTransportStatus(
    std::span<const std::uint8_t> report) noexcept;
[[nodiscard]] std::optional<std::uint8_t> parseGyroChipType(
    std::span<const std::uint8_t> report) noexcept;

} // namespace asb::flydigi::apex6

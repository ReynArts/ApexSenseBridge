#include "flydigi/Apex5Identity.h"

#include "dualsense/DualSenseInput.h"
#include "flydigi/Apex4Protocol.h"
#include "flydigi/Apex6Protocol.h"

#include <algorithm>
#include <array>
#include <sstream>

namespace asb::flydigi {
namespace {

constexpr std::array<std::uint8_t, 6> kApex5DeviceTypes{
    128, 129, 133, 134, 135, 136,
};

// All known k2/Apex 4 variants from Flydigi's model table. SDL currently
// identifies the common retail model as 84; the remaining IDs are regional
// and themed variants of the same force-trigger hardware.
constexpr std::array<std::uint8_t, 8> kApex4DeviceTypes{
    84, 86, 87, 92, 93, 102, 103, 104,
};

constexpr std::uint8_t checksum(std::span<const std::uint8_t> bytes) noexcept {
    std::uint8_t result = 0;
    for (const auto byte : bytes) {
        result = static_cast<std::uint8_t>(result + byte);
    }
    return result;
}

} // namespace

Apex5Identity::Apex5Identity(ApexProtocol protocol,
                             std::uint8_t deviceType,
                             std::uint8_t connectionType,
                             std::uint8_t batteryLevel,
                             bool charging,
                             std::uint16_t firmwareVersion,
                             std::uint8_t features) noexcept
    : protocol_(protocol),
      deviceType_(deviceType),
      connectionType_(connectionType),
      batteryLevel_(batteryLevel),
      charging_(charging),
      firmwareVersion_(firmwareVersion),
      features_(features) {}

Report Apex5Identity::buildRequest() {
    Report report{};
    report[0] = kReportIdOut;
    report[1] = kMagic0;
    report[2] = kMagic1;
    report[3] = kCmdGetInfo;
    report[4] = 2; // Command byte + length byte, as expected by checksummed commands.
    report[5] = checksum(std::span<const std::uint8_t>(report).subspan(3, report[4]));
    return report;
}

std::optional<Apex5Identity> Apex5Identity::parseReply(
    std::span<const std::uint8_t> report) {
    if (report.size() < 14 ||
        report[0] != kReportIdIn ||
        report[1] != kMagic0 ||
        report[2] != kMagic1 ||
        report[3] != kCmdGetInfo) {
        return std::nullopt;
    }

    const auto rawBattery = report[12];
    const auto rawStatus = static_cast<std::uint8_t>(rawBattery >> 4U);
    const bool charging = rawStatus != 0;
    const auto rawLevel = static_cast<std::uint8_t>(rawBattery & 0x0F);
    const auto level = rawLevel != 0
        ? (rawLevel > 6 ? static_cast<std::uint8_t>(6) : rawLevel)
        : (charging ? static_cast<std::uint8_t>(5) : static_cast<std::uint8_t>(0));
    // APEX 5 GetInfo carries the main firmware as big-endian 16-bit at raw
    // report bytes 16..17 (after the report-ID byte; SDL reads it as
    // LOAD16(data[16], data[15]) on the shifted frame). 0x7045 = 7.0.4.5.
    const auto firmware = report.size() > 17
        ? static_cast<std::uint16_t>((static_cast<std::uint16_t>(report[16]) << 8U) | report[17])
        : std::uint16_t{0};
    Apex5Identity identity(ApexProtocol::CurrentV2, report[6], report[7],
                           level, charging, firmware);
    // Keep the raw charging nibble so the Tray can tell "charging" from
    // "fully charged" (2 = full) for its battery tooltip.
    identity.chargingStatus_ = rawStatus;
    return identity;
}

std::uint8_t Apex5Identity::batteryPercent() const noexcept {
    if (protocol_ == ApexProtocol::RealtimeV3) {
        if (!batteryKnown_) return 100;
        if (chargingStatus_ == apex6::kChargingStatusFull) return 100;
        return (std::max)(static_cast<std::uint8_t>(batteryLevel_ * 10), std::uint8_t{10});
    }
    if (hasBatteryLevel()) {
        return dualsense::toBatteryPercent(batteryLevel_);
    }
    return 100;
}

std::uint8_t Apex5Identity::chargeState() const noexcept {
    return dualsense::toChargeState(charging_, isWired(), batteryPercent());
}

std::string_view Apex5Identity::connectionName() const noexcept {
    if (isWired()) return "wired";
    return protocol_ == ApexProtocol::RealtimeV3 ? "wireless" : "2.4 GHz receiver";
}

std::optional<Apex5Identity> Apex5Identity::parseApex4Reply(
    std::span<const std::uint8_t> report) {
    // Flydigi V1 replies are 32 bytes and echo GetInfo at byte 15. The device
    // ID, little-endian firmware and connection mode match SDL's V1 decoder.
    if (report.size() != 32 || report[15] != kApex4CmdGetInfo) {
        return std::nullopt;
    }
    const auto firmware = static_cast<std::uint16_t>(
        report[9] | static_cast<std::uint16_t>(report[10]) << 8U);
    return Apex5Identity(ApexProtocol::LegacyV1, report[3], report[13],
                         0, false, firmware);
}

std::optional<Apex5Identity> Apex5Identity::parseApex6Reply(
    std::span<const std::uint8_t> report) {
    const auto parsed = apex6::parseDeviceInfo(report);
    if (!parsed || !apex6::isProDeviceType(parsed->deviceType)) {
        return std::nullopt;
    }
    const bool batteryKnown = parsed->hasBatteryReading();
    const bool charging = batteryKnown &&
        (parsed->chargingStatus == apex6::kChargingStatusCharging ||
         parsed->chargingStatus == apex6::kChargingStatusFull);
    Apex5Identity identity(ApexProtocol::RealtimeV3, parsed->deviceType,
                           parsed->connectionMode,
                           batteryKnown ? parsed->batteryLevel : std::uint8_t{0},
                           charging, parsed->firmware.main, parsed->features);
    identity.batteryKnown_ = batteryKnown;
    identity.chargingStatus_ = batteryKnown ? parsed->chargingStatus : std::uint8_t{0};
    identity.apex6Firmware_ = parsed->firmware;
    return identity;
}

bool Apex5Identity::isApex4DeviceType(std::uint8_t deviceType) noexcept {
    return std::find(kApex4DeviceTypes.begin(), kApex4DeviceTypes.end(), deviceType) !=
           kApex4DeviceTypes.end();
}

bool Apex5Identity::isApex5DeviceType(std::uint8_t deviceType) noexcept {
    return std::find(kApex5DeviceTypes.begin(), kApex5DeviceTypes.end(), deviceType) !=
           kApex5DeviceTypes.end();
}

std::string Apex5Identity::describe() const {
    std::ostringstream output;
    if (isApex4()) {
        output << "Apex 4 (k2, DeviceType " << static_cast<unsigned int>(deviceType_);
        if (firmwareVersion_ != 0) {
            output << ", firmware 0x" << std::hex << std::uppercase
                   << firmwareVersion_ << std::dec;
        }
        output << ')';
    } else if (isApex5()) {
        output << "Apex 5 (k5, DeviceType " << static_cast<unsigned int>(deviceType_) << ')';
    } else if (isApex6()) {
        output << "Apex 6 Pro (k6, DeviceType "
               << static_cast<unsigned int>(deviceType_) << ", features 0x"
               << std::hex << std::uppercase
               << static_cast<unsigned int>(features_) << std::dec << ')';
    } else {
        output << "unsupported Flydigi controller (DeviceType "
               << static_cast<unsigned int>(deviceType_) << ')';
    }
    return output.str();
}

} // namespace asb::flydigi

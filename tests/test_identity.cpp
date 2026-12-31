#ifdef NDEBUG
#undef NDEBUG
#endif

#include "flydigi/Apex5Device.h"
#include "core/ApexProfileRestoreGuard.h"
#include "core/ApexMotionDiagnosticGuard.h"
#include "dualsense/DualSenseInput.h"
#include "flydigi/Apex4Protocol.h"
#include "flydigi/Apex5Identity.h"
#include "flydigi/Apex5Protocol.h"
#include "flydigi/Apex6BatteryRefresher.h"
#include "flydigi/Apex6Protocol.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <iostream>
#include <span>
#include <string>
#include <thread>
#include <vector>

namespace {

class FakeTransport final : public asb::platform::HidTransport {
public:
    explicit FakeTransport(std::uint8_t deviceType,
                           bool silent = false,
                           bool apex4 = false,
                           std::size_t ignoredApex4Requests = 0,
                           bool apex6 = false,
                           std::size_t ignoredApex5Requests = 0)
        : deviceType_(deviceType), silent_(silent), apex4_(apex4),
          apex6_(apex6), ignoredApex4Requests_(ignoredApex4Requests),
          ignoredApex5Requests_(ignoredApex5Requests) {
        info_.vendorId = apex4 ? asb::flydigi::kApex4VendorId
                               : asb::flydigi::kVendorId;
        info_.productId = apex4 ? asb::flydigi::kApex4ProductId
                                : (apex6 ? asb::flydigi::apex6::kProductId : 0x2501);
        info_.usagePage = asb::flydigi::kVendorUsagePage;
        info_.interfaceNumber = apex4 ? L"MI_02" : L"MI_01";
        info_.inputReportLength = apex6 ? 33 : 32;
        info_.outputReportLength = apex6 ? 33 : 32;
    }

    [[nodiscard]] bool isOpen() const noexcept override { return true; }
    [[nodiscard]] const asb::HidDeviceInfo& info() const noexcept override { return info_; }

    bool writeOutputReport(std::span<const std::uint8_t> report, std::string&) override {
        writes.emplace_back(report.begin(), report.end());
        writeTimes.push_back(std::chrono::steady_clock::now());
        if (!silent_ && apex4_ && report.size() >= 2 &&
            report[0] == asb::flydigi::kApex4CommandReportId &&
            report[1] == asb::flydigi::kApex4CmdGetInfo) {
            const auto now = std::chrono::steady_clock::now();
            const auto sinceRequest = now - lastApex4Request;
            lastApex4Request = now;
            if (sinceRequest < apex4QuietInterval) return true;
            if (ignoredApex4Requests_ != 0) {
                --ignoredApex4Requests_;
                return true;
            }
            std::vector<std::uint8_t> reply(32, 0);
            reply[3] = deviceType_;
            reply[9] = 0x34;
            reply[10] = 0x12;
            reply[13] = 1;
            reply[15] = asb::flydigi::kApex4CmdGetInfo;
            replies_.push_back(std::move(reply));
        } else if (!silent_ && apex6_ && !dropApex6Replies && report.size() == 33 &&
                   report[3] == asb::flydigi::apex6::kCmdGetInfo) {
            std::vector<std::uint8_t> reply(33, 0);
            reply[1] = asb::flydigi::apex6::kMagic0;
            reply[2] = asb::flydigi::apex6::kMagic1;
            reply[3] = asb::flydigi::apex6::kCmdGetInfo;
            reply[4] = 1;
            reply[6] = deviceType_;
            reply[12] = apex6BatteryByte;
            std::copy(apex6FirmwareBytes.begin(), apex6FirmwareBytes.end(), reply.begin() + 16);
            reply[30] = apex6Features;
            reply[32] = asb::flydigi::apex6::checksum(
                std::span<const std::uint8_t>(reply).subspan(1));
            if (corruptApex6Checksum) reply[32] ^= 1;
            replies_.push_back(std::move(reply));
        } else if (!silent_ && !apex4_ && report.size() > 3 &&
                   report[3] == asb::flydigi::kCmdGetInfo) {
            if (ignoredApex5Requests_ != 0) {
                --ignoredApex5Requests_;
                return true;
            }
            std::vector<std::uint8_t> reply(32, 0);
            reply[0] = asb::flydigi::kReportIdIn;
            reply[1] = asb::flydigi::kMagic0;
            reply[2] = asb::flydigi::kMagic1;
            reply[3] = asb::flydigi::kCmdGetInfo;
            reply[4] = 1;
            reply[6] = deviceType_;
            reply[7] = 2;
            reply[12] = 5;
            replies_.push_back(std::move(reply));
        } else if (!silent_ && !apex4_ && report.size() > 3 &&
                   report[3] == asb::flydigi::kCmdProfileStatus) {
            std::vector<std::uint8_t> reply(32, 0);
            reply[0] = asb::flydigi::kReportIdIn;
            reply[1] = asb::flydigi::kMagic0;
            reply[2] = asb::flydigi::kMagic1;
            reply[3] = asb::flydigi::kCmdProfileStatus;
            reply[6] = activeProfile_;
            replies_.push_back(std::move(reply));
        } else if (!silent_ && !apex4_ && report.size() > 5 &&
                   report[3] == asb::flydigi::kCmdApplyProfile) {
            activeProfile_ = report[5];
            std::vector<std::uint8_t> reply(32, 0);
            reply[0] = asb::flydigi::kReportIdIn;
            reply[1] = asb::flydigi::kMagic0;
            reply[2] = asb::flydigi::kMagic1;
            reply[3] = asb::flydigi::kCmdApplyProfile;
            replies_.push_back(std::move(reply));
        } else if (!silent_ && !apex4_ && report.size() > 3 &&
                   report[3] == asb::flydigi::kCmdReadInputTransport) {
            std::vector<std::uint8_t> reply(32, 0);
            reply[0] = asb::flydigi::kReportIdIn;
            reply[1] = asb::flydigi::kMagic0;
            reply[2] = asb::flydigi::kMagic1;
            reply[3] = asb::flydigi::kCmdReadInputTransport;
            reply[6] = controllerData_ ? 1 : 0;
            reply[7] = rawData_ ? 1 : 0;
            reply[10] = thirdPartyControlByte;
            replies_.push_back(std::move(reply));
        } else if (!silent_ && !apex4_ && report.size() > 6 &&
                   report[3] == asb::flydigi::kCmdSetInputTransport) {
            if (retainInputTransport) {
                controllerData_ = report[5] != 0;
                rawData_ = report[6] != 0;
            }
            std::vector<std::uint8_t> reply(32, 0);
            reply[0] = asb::flydigi::kReportIdIn;
            reply[1] = asb::flydigi::kMagic0;
            reply[2] = asb::flydigi::kMagic1;
            reply[3] = asb::flydigi::kCmdSetInputTransport;
            replies_.push_back(std::move(reply));
        }
        return true;
    }

    asb::platform::HidReadStatus readInputReport(
        std::span<std::uint8_t> report,
        std::chrono::milliseconds timeout,
        std::size_t& bytesRead,
        std::string&) override {
        bytesRead = 0;
        readTimeouts.push_back(timeout);
        if (readDelay.count() > 0) std::this_thread::sleep_for(readDelay);
        if (replies_.empty()) {
            if (streamApex4State && !writes.empty()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                std::fill_n(report.begin(), 32, std::uint8_t{0});
                report[0] = asb::flydigi::kApex4InputReportId;
                report[1] = asb::flydigi::kApex4StateMarker;
                bytesRead = 32;
                return asb::platform::HidReadStatus::Data;
            }
            return asb::platform::HidReadStatus::Timeout;
        }
        const auto reply = std::move(replies_.front());
        replies_.pop_front();
        const auto count = std::min(report.size(), reply.size());
        std::copy_n(reply.begin(), count, report.begin());
        bytesRead = count;
        return asb::platform::HidReadStatus::Data;
    }

    std::vector<std::vector<std::uint8_t>> writes;
    std::vector<std::chrono::steady_clock::time_point> writeTimes;
    std::uint8_t apex6Features = 0x9F;
    std::uint8_t apex6BatteryByte = 0;
    std::array<std::uint8_t, 14> apex6FirmwareBytes{};
    bool dropApex6Replies = false;
    std::vector<std::chrono::milliseconds> readTimeouts;
    std::chrono::milliseconds readDelay{0};
    std::uint8_t thirdPartyControlByte = 0;
    bool retainInputTransport = true;
    bool corruptApex6Checksum = false;
    bool streamApex4State = false;
    std::chrono::milliseconds apex4QuietInterval{0};
    std::chrono::steady_clock::time_point lastApex4Request{};

private:
    asb::HidDeviceInfo info_{};
    std::uint8_t deviceType_ = 0;
    bool silent_ = false;
    bool apex4_ = false;
    bool apex6_ = false;
    std::size_t ignoredApex4Requests_ = 0;
    std::size_t ignoredApex5Requests_ = 0;
    std::uint8_t activeProfile_ = 0;
    bool controllerData_ = true;
    bool rawData_ = false;
    std::deque<std::vector<std::uint8_t>> replies_;
};

asb::flydigi::Apex5Device makeDevice(FakeTransport*& fake,
                                      std::uint8_t deviceType,
                                      bool silent = false,
                                      bool apex4 = false,
                                      std::size_t ignoredApex4Requests = 0,
                                      bool apex6 = false,
                                      std::size_t ignoredApex5Requests = 0) {
    fake = new FakeTransport(
        deviceType, silent, apex4, ignoredApex4Requests, apex6,
        ignoredApex5Requests);
    return asb::flydigi::Apex5Device(asb::flydigi::TransportPtr(fake));
}

} // namespace

int main() {
    using namespace asb;
    using namespace asb::flydigi;
    TriggerEffect effect{};
    std::string error;

    const auto request = Apex5Identity::buildRequest();
    assert(request[0] == 0x03);
    assert(request[1] == 0x5A);
    assert(request[2] == 0xA5);
    assert(request[3] == 0x01);
    assert(request[4] == 2);
    assert(request[5] == 3);

    std::vector<std::uint8_t> reply(32, 0);
    reply[0] = kReportIdIn;
    reply[1] = kMagic0;
    reply[2] = kMagic1;
    reply[3] = kCmdGetInfo;
    reply[6] = 128;
    reply[7] = 2;
    reply[12] = 5;
    const auto parsed = Apex5Identity::parseReply(reply);
    assert(parsed);
    assert(parsed->isApex5());
    assert(!parsed->isWired());
    assert(parsed->batteryLevel() == 5);
    assert(parsed->batteryPercent() == 100);
    assert(parsed->chargeState() == 0);
    assert(parsed->chargingStatus() == 0);
    assert(parsed->firmwareVersion() == 0);
    assert(parsed->describe() == "Apex 5 (k5, DeviceType 128)");

    reply[16] = 0x70;
    reply[17] = 0x45;
    const auto parsedFirmware = Apex5Identity::parseReply(reply);
    assert(parsedFirmware && parsedFirmware->firmwareVersion() == 0x7045);
    assert(parsedFirmware->describe() == "Apex 5 (k5, DeviceType 128, firmware 0x7045)");
    const auto shortReply = Apex5Identity::parseReply(
        std::span<const std::uint8_t>(reply).first(17));
    assert(shortReply && shortReply->isApex5() && shortReply->firmwareVersion() == 0);

    reply[12] = 0x15;
    const auto parsedCharging = Apex5Identity::parseReply(reply);
    assert(parsedCharging);
    assert(parsedCharging->isCharging());
    assert(parsedCharging->chargingStatus() == 1);
    assert(parsedCharging->batteryLevel() == 5);
    assert(parsedCharging->batteryPercent() == 100);
    assert(parsedCharging->chargeState() == 4);

    reply[12] = 0x13;
    const auto parsedChargingMid = Apex5Identity::parseReply(reply);
    assert(parsedChargingMid);
    assert(parsedChargingMid->isCharging());
    assert(parsedChargingMid->batteryLevel() == 3);
    assert(parsedChargingMid->batteryPercent() == 60);
    assert(parsedChargingMid->chargeState() == 2);

    reply[12] = 0;
    const auto parsedEmpty = Apex5Identity::parseReply(reply);
    assert(parsedEmpty);
    assert(!parsedEmpty->isCharging());
    assert(parsedEmpty->batteryLevel() == 0);
    assert(parsedEmpty->batteryPercent() == 10);
    assert(parsedEmpty->chargeState() == 0);

    for (const auto deviceType : {128, 129, 133, 134, 135, 136}) {
        assert(Apex5Identity::isApex5DeviceType(static_cast<std::uint8_t>(deviceType)));
    }
    assert(!Apex5Identity::isApex5DeviceType(130)); // Vader 5 Pro.
    assert(!Apex5Identity::isApex5DeviceType(149)); // Apex 6.

    FakeTransport* apex6Transport = nullptr;
    auto apex6Device = makeDevice(
        apex6Transport, apex6::kDeviceType, false, false, 0, true);
    error.clear();
    assert(apex6Device.verifyIdentity(error));
    assert(apex6Device.identity() && apex6Device.identity()->isApex6());
    assert(apex6Device.identity()->isWired());
    assert(!apex6Device.identity()->supportsAdaptiveTriggers());
    assert(apex6Device.identity()->supportsRealtimeHaptics());
    assert(apex6Transport->writes.size() == 1);
    assert(apex6Transport->writes.front().size() == apex6::kReportSize);
    assert(apex6Transport->writes.front()[0] == apex6::kReportId);
    assert(!apex6Device.setTrigger(effect, error));
    assert(apex6Transport->writes.size() == 1);
    assert(apex6Device.enableApex6Haptics(error));
    assert(apex6Transport->writes.size() == 3);
    assert(apex6Transport->writes[1][3] == apex6::kCmdMotorRoute);
    assert(apex6Transport->writes[2][6] == 0x12 && apex6Transport->writes[2][7] == 0x02);
    assert(apex6Device.enableApex6Haptics(error, false));
    assert(apex6Transport->writes.size() == 5);
    assert(apex6Transport->writes[4][3] == apex6::kCmdMotorRoute);
    assert(apex6Transport->writes[4][6] == 0x12 && apex6Transport->writes[4][7] == 0x00);
    apex6Transport->writes.resize(3);
    assert(!apex6Device.asyncWritePolicy().has_value());
    assert(apex6Device.startAsyncWrites(error));
    assert(!apex6Device.asyncWritesRunning());
    assert(apex6Transport->writes.size() == 3);
    assert(!apex6Device.identity()->hasBatteryLevel());
    assert(apex6Device.identity()->batteryPercent() == 100);
    assert(apex6Device.identity()->apex6Firmware() == apex6::FirmwareVersions{});

    struct BatteryCase {
        std::uint8_t byte;
        bool known;
        std::uint8_t level;
        bool charging;
        std::uint8_t percent;
        std::uint8_t chargeState;
    };
    const BatteryCase batteryCases[] = {
        {0x00, false, 0, false, 100, asb::dualsense::chargeStatus::kFull},
        {0x06, true, 6, false, 60, asb::dualsense::chargeStatus::kCharging},
        {0x16, true, 6, true, 60, asb::dualsense::chargeStatus::kCharging},
        {0x10, true, 0, true, 10, asb::dualsense::chargeStatus::kCharging},
        {0x2A, true, 10, true, 100, asb::dualsense::chargeStatus::kFull},
        {0x25, true, 5, true, 100, asb::dualsense::chargeStatus::kFull},
        {0x0A, true, 10, false, 100, asb::dualsense::chargeStatus::kFull},
        {0x0B, false, 0, false, 100, asb::dualsense::chargeStatus::kFull},
        {0x1F, false, 0, false, 100, asb::dualsense::chargeStatus::kFull},
    };
    for (const auto& batteryCase : batteryCases) {
        FakeTransport* batteryTransport = nullptr;
        auto batteryDevice = makeDevice(
            batteryTransport, apex6::kDeviceType, false, false, 0, true);
        batteryTransport->apex6BatteryByte = batteryCase.byte;
        for (std::size_t index = 0; index < batteryTransport->apex6FirmwareBytes.size(); ++index) {
            batteryTransport->apex6FirmwareBytes[index] = static_cast<std::uint8_t>(
                index % 2 == 0 ? 1 + index / 2 : 0x80 + index / 2);
        }
        error.clear();
        assert(batteryDevice.verifyIdentity(error));
        const auto& battery = *batteryDevice.identity();
        assert(battery.isApex6() && battery.isWired());
        assert(battery.hasBatteryLevel() == batteryCase.known);
        assert(battery.batteryLevel() == batteryCase.level);
        assert(battery.isCharging() == batteryCase.charging);
        assert(battery.batteryPercent() == batteryCase.percent);
        assert(battery.chargeState() == batteryCase.chargeState);
        assert((battery.apex6Firmware() ==
                apex6::FirmwareVersions{0x0180, 0x0281, 0x0382, 0x0483, 0x0584, 0x0685, 0x0786}));
        assert(battery.firmwareVersion() == 0x0180);
    }

    for (const auto scenario : {0, 1, 2, 3}) {
        const bool newFirmware = scenario != 1;
        const bool enabled = scenario != 2;
        const bool vendorLive = scenario != 3;
        apex6::vendorTriggerSampleState().store(0);
        FakeTransport* parkTransport = nullptr;
        auto parkDevice = makeDevice(
            parkTransport, apex6::kDeviceType, false, false, 0, true);
        parkTransport->apex6FirmwareBytes[0] = 0x90;
        parkTransport->apex6FirmwareBytes[1] = newFirmware ? 0x76 : 0x68;
        error.clear();
        assert(parkDevice.verifyIdentity(error));
        parkDevice.setApex6ParkingEnabled(enabled);
        const bool parks = newFirmware && enabled && vendorLive;
        const auto& parkWrites = parkTransport->writes;
        const auto isPark = [&parkWrites](std::size_t index, std::uint8_t target) {
            const auto& report = parkWrites[index];
            return report[3] == apex6::kCmdMotorRoute && report[5] == 0x01 && report[6] == target &&
                   report[7] == 0x04 && report[8] == 0x01 && report[9] == 0x01 &&
                   report[10] == 0x01 && report[11] == 0x00;
        };
        const auto isRelease = [&parkWrites](std::size_t index, std::uint8_t target) {
            const auto& report = parkWrites[index];
            return report[3] == apex6::kCmdMotorRoute && report[5] == 0x01 && report[6] == target &&
                   report[7] == 0x00;
        };
        const auto isFrame = [&parkWrites](std::size_t index) {
            return parkWrites[index][3] == apex6::kCmdRealtimeMotor;
        };
        const apex6::MotorBlock silent{};
        const auto parked = [&parkDevice] { return parkDevice.apex6ParkedTrigger(); };
        const auto frame = [&](apex6::TriggerRoute route, bool trigger) {
            std::string frameError;
            if (vendorLive) apex6::noteVendorTriggerSample(std::chrono::steady_clock::now());
            assert(parkDevice.writeApex6Haptics(silent, route, trigger, true, frameError));
        };

        assert(parkDevice.enableApex6Haptics(error, true));
        assert(parkDevice.setApex6TriggerSide(apex6::TriggerRoute::Right, error));
        const auto first = parkWrites.size();
        frame(apex6::TriggerRoute::Right, true);
        if (parks) {
            assert(parkWrites.size() == first + 2);
            assert(isPark(first, 0x00) && isFrame(first + 1));
            assert(parked() == apex6::ParkedTrigger::Left);
            assert(apex6::parkedTrigger() == apex6::ParkedTrigger::Left);
        } else {
            assert(parkWrites.size() == first + 1 && isFrame(first));
            assert(parked() == apex6::ParkedTrigger::None);
        }

        const auto second = parkWrites.size();
        frame(apex6::TriggerRoute::Right, true);
        assert(parkWrites.size() == second + 1 && isFrame(second));

        const auto swapped = parkWrites.size();
        frame(apex6::TriggerRoute::Left, true);
        if (parks) {
            assert(parkWrites.size() == swapped + 2);
            assert(isPark(swapped, 0x01) && isFrame(swapped + 1));
            assert(parked() == apex6::ParkedTrigger::Right);
        } else {
            assert(parkWrites.size() == swapped + 1);
        }

        const auto soon = parkWrites.size();
        frame(apex6::TriggerRoute::Mute, false);
        assert(parkWrites.size() == soon + 1 && isFrame(soon));

        std::this_thread::sleep_for(std::chrono::milliseconds(450));
        const auto idle = parkWrites.size();
        frame(apex6::TriggerRoute::Mute, false);
        if (parks) {
            assert(parkWrites.size() == idle + 2);
            assert(isRelease(idle, 0x01) && isFrame(idle + 1));
            assert(parked() == apex6::ParkedTrigger::None);
            assert(apex6::parkedTrigger() == apex6::ParkedTrigger::None);
        } else {
            assert(parkWrites.size() == idle + 1);
        }

        const auto again = parkWrites.size();
        frame(apex6::TriggerRoute::Right, true);
        assert(parkWrites.size() == again + (parks ? 2 : 1));
        if (parks) assert(isPark(again, 0x00));

        frame(apex6::TriggerRoute::Both, true);
        assert(parkWrites.size() == again + (parks ? 3 : 2));
        assert(parked() == (parks ? apex6::ParkedTrigger::Left : apex6::ParkedTrigger::None));

        assert(parkDevice.setApex6TriggerSide(apex6::TriggerRoute::Both, error));
        assert(parked() == apex6::ParkedTrigger::None);
        assert(apex6::parkedTrigger() == apex6::ParkedTrigger::None);

        frame(apex6::TriggerRoute::Right, true);
        assert(parked() == (parks ? apex6::ParkedTrigger::Left : apex6::ParkedTrigger::None));
        if (parks) {
            apex6::noteVendorTriggerSample(std::chrono::steady_clock::now() -
                                           std::chrono::milliseconds(300));
            const auto lost = parkWrites.size();
            std::string lostError;
            assert(parkDevice.writeApex6Haptics(silent, apex6::TriggerRoute::Right, true, true,
                                                lostError));
            assert(parkWrites.size() == lost + 2);
            assert(isRelease(lost, 0x00) && isFrame(lost + 1));
            assert(parked() == apex6::ParkedTrigger::None);
            assert(parkDevice.writeApex6Haptics(silent, apex6::TriggerRoute::Right, true, true,
                                                lostError));
            assert(parkWrites.size() == lost + 3 && isFrame(lost + 2));

            frame(apex6::TriggerRoute::Right, true);
            assert(parkWrites.size() == lost + 5 && isPark(lost + 3, 0x00));
            assert(parked() == apex6::ParkedTrigger::Left);
        }
        assert(parkDevice.disableApex6Haptics(error));
        assert(parked() == apex6::ParkedTrigger::None);
        assert(apex6::parkedTrigger() == apex6::ParkedTrigger::None);
    }

    FakeTransport* refreshTransport = nullptr;
    auto refreshDevice = makeDevice(
        refreshTransport, apex6::kDeviceType, false, false, 0, true);
    refreshTransport->apex6BatteryByte = 0x04;
    error.clear();
    assert(refreshDevice.verifyIdentity(error));
    assert(refreshDevice.identity()->batteryPercent() == 40);
    refreshTransport->readTimeouts.clear();
    refreshTransport->apex6BatteryByte = 0x12;

    using Clock = std::chrono::steady_clock;
    using namespace std::chrono_literals;
    const auto origin = Clock::now();
    Apex6BatteryRefresherConfig refresherConfig;
    refresherConfig.pollSpacing = 0ms;
    refresherConfig.slowCall = 5s;
    Apex6BatteryRefresher refresher(origin, refresherConfig);
    assert(!refresher.tick(refreshDevice, origin + 14s));
    assert(refreshTransport->writes.size() == 1 && refresher.stats().requests == 0);
    assert(!refresher.tick(refreshDevice, origin + 15s));
    assert(refresher.waitingForReply() && refresher.stats().requests == 1);
    assert(refreshTransport->writes.size() == 2);
    assert(refreshTransport->writes.back()[3] == apex6::kCmdGetInfo);
    assert(refreshTransport->readTimeouts.empty());

    const auto reading = refresher.tick(refreshDevice, origin + 15s + 2ms);
    assert(reading && reading->isApex6());
    assert(reading->batteryLevel() == 2 && reading->isCharging());
    assert(reading->batteryPercent() == 20);
    assert(!refresher.waitingForReply() && refresher.stats().replies == 1);
    assert(refreshDevice.identity()->batteryPercent() == 40);
    assert(!refresher.tick(refreshDevice, origin + 29s));
    assert(refreshTransport->writes.size() == 2);

    refreshTransport->dropApex6Replies = true;
    assert(!refresher.tick(refreshDevice, origin + 31s));
    assert(refresher.waitingForReply() && refresher.stats().requests == 2);
    assert(!refresher.tick(refreshDevice, origin + 31s + 100ms));
    assert(refresher.waitingForReply() && refresher.stats().timeouts == 0);
    assert(!refresher.tick(refreshDevice, origin + 31s + 301ms));
    assert(!refresher.waitingForReply() && refresher.stats().timeouts == 1);
    assert(!refreshTransport->readTimeouts.empty());
    for (const auto timeout : refreshTransport->readTimeouts) assert(timeout.count() == 0);

    refresher.reset(origin + 100s);
    assert(!refresher.tick(refreshDevice, origin + 110s));
    assert(refresher.stats().requests == 2 && !refresher.waitingForReply());

    FakeTransport* spacingTransport = nullptr;
    auto spacingDevice = makeDevice(
        spacingTransport, apex6::kDeviceType, false, false, 0, true);
    spacingTransport->apex6BatteryByte = 0x05;
    error.clear();
    assert(spacingDevice.verifyIdentity(error));
    spacingTransport->readTimeouts.clear();
    Apex6BatteryRefresherConfig spacingConfig;
    spacingConfig.slowCall = 5s;
    Apex6BatteryRefresher spacingRefresher(origin, spacingConfig);
    assert(!spacingRefresher.tick(spacingDevice, origin + 15s));
    assert(!spacingRefresher.tick(spacingDevice, origin + 15s + 2ms));
    assert(spacingTransport->readTimeouts.empty() && spacingRefresher.waitingForReply());
    const auto spaced = spacingRefresher.tick(spacingDevice, origin + 15s + 5ms);
    assert(spaced && spaced->batteryPercent() == 50);
    assert(!spacingTransport->readTimeouts.empty());

    FakeTransport* unansweredTransport = nullptr;
    auto silentDevice = makeDevice(
        unansweredTransport, apex6::kDeviceType, false, false, 0, true);
    error.clear();
    assert(silentDevice.verifyIdentity(error));
    unansweredTransport->dropApex6Replies = true;
    Apex6BatteryRefresherConfig silentConfig;
    silentConfig.pollSpacing = 0ms;
    silentConfig.slowCall = 5s;
    Apex6BatteryRefresher silentRefresher(origin, silentConfig);
    auto silentAt = origin;
    for (int cycle = 0; cycle < 3; ++cycle) {
        silentAt += 15s;
        assert(!silentRefresher.tick(silentDevice, silentAt));
        assert(!silentRefresher.tick(silentDevice, silentAt + 301ms));
        silentAt += 301ms;
    }
    assert(silentRefresher.disabledReason() == Apex6BatteryRefreshDisabled::NoAnswer);
    assert(silentRefresher.stats().requests == 3 && silentRefresher.stats().timeouts == 3);
    const auto silentWrites = unansweredTransport->writes.size();
    assert(!silentRefresher.tick(silentDevice, silentAt + 60s));
    assert(unansweredTransport->writes.size() == silentWrites && !silentRefresher.waitingForReply());

    FakeTransport* slowTransport = nullptr;
    auto slowDevice = makeDevice(
        slowTransport, apex6::kDeviceType, false, false, 0, true);
    slowTransport->apex6BatteryByte = 0x05;
    error.clear();
    assert(slowDevice.verifyIdentity(error));
    slowTransport->readDelay = 12ms;
    Apex6BatteryRefresherConfig slowConfig;
    slowConfig.pollSpacing = 0ms;
    slowConfig.slowCall = 2ms;
    slowConfig.maximumSlowCalls = 2;
    Apex6BatteryRefresher slowRefresher(origin, slowConfig);
    assert(!slowRefresher.tick(slowDevice, origin + 15s));
    assert(slowRefresher.tick(slowDevice, origin + 15s + 1ms));
    assert(slowRefresher.stats().slowCalls == 1);
    assert(slowRefresher.disabledReason() == Apex6BatteryRefreshDisabled::None);
    assert(!slowRefresher.tick(slowDevice, origin + 31s));
    assert(slowRefresher.tick(slowDevice, origin + 31s + 1ms));
    assert(slowRefresher.stats().slowCalls == 2);
    assert(slowRefresher.disabledReason() == Apex6BatteryRefreshDisabled::SlowCalls);
    assert(slowRefresher.stats().maximumCallMicroseconds >= 11000);
    const auto slowWrites = slowTransport->writes.size();
    assert(!slowRefresher.tick(slowDevice, origin + 60s));
    assert(slowTransport->writes.size() == slowWrites);

    FakeTransport* closedRefreshTransport = nullptr;
    auto unverifiedDevice = makeDevice(
        closedRefreshTransport, apex6::kDeviceType, false, false, 0, true);
    Apex6BatteryRefresher unverifiedRefresher(origin);
    assert(!unverifiedRefresher.tick(unverifiedDevice, origin + 15s));
    assert(unverifiedRefresher.stats().failures == 1 && !unverifiedRefresher.waitingForReply());
    assert(closedRefreshTransport->writes.empty());

    for (const auto proType : {0x98, 0x99}) {
        FakeTransport* variantTransport = nullptr;
        auto variant = makeDevice(variantTransport, static_cast<std::uint8_t>(proType),
                                  false, false, 0, true);
        error.clear();
        assert(variant.verifyIdentity(error));
        assert(variant.identity()->deviceType() == static_cast<std::uint8_t>(proType));
        assert(variant.identity()->supportsRealtimeHaptics());
        assert(!variant.setTrigger(effect, error)); // Never use APEX 4/5 FORCEADAPT on a K6 variant.
        assert(variant.enableApex6Haptics(error));
    }
    for (const auto type : {0x95, 0x9A}) {
        FakeTransport* unknownTransport = nullptr;
        auto unknown = makeDevice(unknownTransport, static_cast<std::uint8_t>(type),
                                  false, false, 0, true);
        assert(!unknown.verifyIdentity(error));
        assert(error.find("valid command 0x01 reply received") != std::string::npos);
        assert(!unknown.enableApex6Haptics(error));
        assert(unknownTransport->writes.size() == 1);
    }
    for (const auto features : {0x10, 0x80, 0x00}) {
        FakeTransport* incompleteTransport = nullptr;
        auto incomplete = makeDevice(incompleteTransport, 0x98, false, false, 0, true);
        incompleteTransport->apex6Features = static_cast<std::uint8_t>(features);
        assert(!incomplete.verifyIdentity(error));
        assert(error.find("Identity refused") != std::string::npos);
        assert(!incomplete.enableApex6Haptics(error));
        assert(incompleteTransport->writes.size() == 1);
    }
    FakeTransport* corruptTransport = nullptr;
    auto corrupt = makeDevice(corruptTransport, 0x98, false, false, 0, true);
    corruptTransport->corruptApex6Checksum = true;
    assert(!corrupt.verifyIdentity(error));
    assert(!corrupt.enableApex6Haptics(error));
    assert(corruptTransport->writes.size() == 1);

    for (const auto deviceType : {84, 86, 87, 92, 93, 102, 103, 104}) {
        assert(Apex5Identity::isApex4DeviceType(static_cast<std::uint8_t>(deviceType)));
    }
    assert(!Apex5Identity::isApex4DeviceType(85)); // Vader 4 Pro.

    std::vector<std::uint8_t> apex4Reply(32, 0);
    apex4Reply[3] = 84;
    apex4Reply[9] = 0x34;
    apex4Reply[10] = 0x12;
    apex4Reply[13] = 1;
    apex4Reply[15] = kApex4CmdGetInfo;
    const auto parsedApex4 = Apex5Identity::parseApex4Reply(apex4Reply);
    assert(parsedApex4);
    assert(parsedApex4->isApex4());
    assert(!parsedApex4->isApex5());
    assert(parsedApex4->isWired());
    assert(parsedApex4->firmwareVersion() == 0x1234);
    assert(!parsedApex4->hasBatteryLevel());
    assert(parsedApex4->batteryPercent() == 100);
    assert(parsedApex4->chargeState() == dualsense::chargeStatus::kFull);

    apex4Reply[13] = 2;
    const auto parsedWirelessApex4 = Apex5Identity::parseApex4Reply(apex4Reply);
    assert(parsedWirelessApex4 && !parsedWirelessApex4->isWired());
    assert(parsedWirelessApex4->chargeState() == dualsense::chargeStatus::kDischarging);

    FakeTransport* acceptedTransport = nullptr;
    auto accepted = makeDevice(acceptedTransport, 128);
    assert(!accepted.setTrigger(effect, error));
    assert(acceptedTransport->writes.empty());
    assert(accepted.verifyIdentity(error));
    assert(accepted.identity() && accepted.identity()->isApex5());
    assert(!accepted.identityUnanswered());
    assert(acceptedTransport->writes.size() == 1);
    assert(acceptedTransport->writes[0][3] == kCmdGetInfo);
    assert(accepted.setTrigger(effect, error));
    assert(acceptedTransport->writes.size() == 2);
    assert(acceptedTransport->writes[1][3] == kCmdSetForceTrigger);
    assert(accepted.requestBatteryRefresh(error));
    assert(acceptedTransport->writes.size() == 3);
    assert(acceptedTransport->writes[2][3] == kCmdGetInfo);

    FakeTransport* wakingTransport = nullptr;
    auto waking = makeDevice(
        wakingTransport, 128, false, false, 0, false, 2);
    error.clear();
    assert(waking.verifyIdentity(error));
    assert(waking.identity() && waking.identity()->isApex5());
    assert(!waking.identityUnanswered());
    assert(wakingTransport->writes.size() == 3);

    InputTransportStatus transportStatus{};
    assert(accepted.readInputTransportStatus(transportStatus, error));
    assert(transportStatus.controllerData && !transportStatus.rawData);
    assert(accepted.setInputTransport(false, true, error));
    assert(accepted.readInputTransportStatus(transportStatus, error));
    assert(!transportStatus.controllerData && transportStatus.rawData);
    assert(accepted.setInputTransport(true, false, error));

    // Diagnostics enable raw motion while preserving the ordinary controller
    // output, then restore the exact initial routing on normal or early exit.
    for (const bool controllerOutput : {false, true}) {
        assert(accepted.setInputTransport(controllerOutput, false, error));
        {
            ApexMotionDiagnosticGuard motion(accepted);
            assert(motion.enable(error));
            assert(accepted.readInputTransportStatus(transportStatus, error));
            assert(transportStatus.controllerData == controllerOutput && transportStatus.rawData);
        }
        assert(accepted.readInputTransportStatus(transportStatus, error));
        assert(transportStatus.controllerData == controllerOutput && !transportStatus.rawData);
    }
    assert(accepted.setInputTransport(true, true, error));
    {
        ApexMotionDiagnosticGuard motion(accepted);
        const auto writesBefore = acceptedTransport->writes.size();
        assert(motion.enable(error));
        assert(motion.restore(error));
        assert(motion.restore(error));
        assert(acceptedTransport->writes.size() == writesBefore + 1); // Read only when already enabled.
    }
    assert(accepted.readInputTransportStatus(transportStatus, error));
    assert(transportStatus.controllerData && transportStatus.rawData);
    assert(accepted.setInputTransport(true, false, error));

    acceptedTransport->thirdPartyControlByte = 0x16;
    assert(accepted.readInputTransportStatus(transportStatus, error));
    assert(!transportStatus.thirdPartyControl.value());
    assert(transportStatus.thirdPartyControl.raw == 0x16);
    assert(accepted.setInputTransport(false, true, error));
    assert(accepted.setInputTransport(true, false, error));
    {
        ApexMotionDiagnosticGuard motion(accepted);
        assert(motion.enable(error));
        assert(accepted.readInputTransportStatus(transportStatus, error));
        assert(transportStatus.controllerData && transportStatus.rawData);
    }
    assert(accepted.readInputTransportStatus(transportStatus, error));
    assert(transportStatus.controllerData && !transportStatus.rawData);

    acceptedTransport->thirdPartyControlByte = 1;
    {
        ApexMotionDiagnosticGuard motion(accepted);
        const auto writesBefore = acceptedTransport->writes.size();
        error.clear();
        assert(!motion.enable(error));
        assert(!error.empty());
        assert(acceptedTransport->writes.size() == writesBefore + 1);
    }
    assert(accepted.readInputTransportStatus(transportStatus, error));
    assert(transportStatus.thirdPartyControl.value() == true);
    assert(transportStatus.controllerData && !transportStatus.rawData);
    acceptedTransport->retainInputTransport = false;
    error.clear();
    assert(!accepted.setInputTransport(true, true, error));
    assert(error ==
           "The Apex 5 did not retain the requested physical-input routing "
           "(requested controller_data=1, raw_data=1; controller reported "
           "controller_data=1, raw_data=0, keyboard_data=0, mouse_data=0, "
           "third_party_control=1)");
    acceptedTransport->retainInputTransport = true;
    acceptedTransport->thirdPartyControlByte = 0;
    error.clear();

    ProfileStatus profileStatus{};
    error.clear();
    assert(accepted.readProfileStatus(profileStatus, error));
    assert(profileStatus.slot == 0);
    assert(!profileStatus.switchBank);
    assert(accepted.applyProfile(2, error));
    assert(accepted.readProfileStatus(profileStatus, error));
    assert(profileStatus.slot == 2);
    assert(!accepted.applyProfile(4, error));
    {
        ApexProfileRestoreGuard restoreProfile(accepted, 2);
        assert(accepted.applyProfile(1, error));
        assert(accepted.readProfileStatus(profileStatus, error));
        assert(profileStatus.slot == 1);
    }
    assert(accepted.readProfileStatus(profileStatus, error));
    assert(profileStatus.slot == 2);

    FakeTransport* apex4Transport = nullptr;
    auto apex4 = makeDevice(apex4Transport, 84, false, true);
    error.clear();
    assert(!apex4.setTrigger(effect, error));
    assert(apex4Transport->writes.empty());
    assert(apex4.verifyIdentity(error));
    assert(apex4.identity() && apex4.identity()->isApex4());
    assert(apex4Transport->writes.size() == 1);
    assert(apex4Transport->writes[0].size() == 12);
    assert(apex4Transport->writes[0][0] == kApex4CommandReportId);
    assert(apex4Transport->writes[0][1] == kApex4CmdGetInfo);
    assert(apex4.setTrigger(effect, error));
    assert(apex4Transport->writes.size() == 2);
    assert(apex4Transport->writes[1].size() == kApex4ForceTriggerReportSize);
    assert(apex4Transport->writes[1][0] == kApex4CommandReportId);
    assert(apex4Transport->writes[1][1] == kApex4CmdSetForceTriggerDInput);
    error.clear();
    assert(!apex4.readProfileStatus(profileStatus, error));
    assert(error.find("Apex 5") != std::string::npos);

    FakeTransport* intermittentApex4Transport = nullptr;
    auto intermittentApex4 = makeDevice(
        intermittentApex4Transport, 84, false, true, 2);
    error.clear();
    assert(intermittentApex4.verifyIdentity(error));
    assert(intermittentApex4.identity() && intermittentApex4.identity()->isApex4());
    assert(!intermittentApex4.identityUnanswered());
    assert(intermittentApex4Transport->writes.size() == 3);
    for (std::size_t index = 1; index < intermittentApex4Transport->writeTimes.size(); ++index) {
        assert(intermittentApex4Transport->writeTimes[index] -
                   intermittentApex4Transport->writeTimes[index - 1] >=
               std::chrono::milliseconds(1500));
    }

    FakeTransport* coolingApex4Transport = nullptr;
    auto coolingApex4 = makeDevice(coolingApex4Transport, 84, false, true);
    coolingApex4Transport->apex4QuietInterval = std::chrono::milliseconds(1000);
    coolingApex4Transport->lastApex4Request = std::chrono::steady_clock::now();
    coolingApex4Transport->streamApex4State = true;
    error.clear();
    assert(coolingApex4.verifyIdentity(error));
    assert(coolingApex4.identity() && coolingApex4.identity()->isApex4());
    assert(coolingApex4Transport->writes.size() == 2);
    assert(!coolingApex4.identityUnanswered());

    FakeTransport* cancelQuietTransport = nullptr;
    auto cancelQuiet = makeDevice(cancelQuietTransport, 84, true, true);
    unsigned quietPolls = 0;
    const auto cancellationStarted = std::chrono::steady_clock::now();
    error.clear();
    assert(!cancelQuiet.verifyIdentity(error, [&] {
        return !cancelQuietTransport->writes.empty() && ++quietPolls == 2;
    }));
    assert(error.find("stop request") != std::string::npos);
    assert(cancelQuietTransport->writes.size() == 1);
    assert(!cancelQuiet.identityUnanswered());
    assert(std::chrono::steady_clock::now() - cancellationStarted < std::chrono::milliseconds(500));

    FakeTransport* wrongTransport = nullptr;
    auto wrong = makeDevice(wrongTransport, 130);
    error.clear();
    assert(!wrong.verifyIdentity(error));
    assert(error.find("Identity refused") != std::string::npos);
    assert(wrongTransport->writes.size() == 1);
    assert(!wrong.identityUnanswered());
    assert(!wrong.setTrigger(effect, error));
    assert(wrongTransport->writes.size() == 1);

    FakeTransport* wrongApex4Transport = nullptr;
    auto wrongApex4 = makeDevice(wrongApex4Transport, 85, false, true);
    error.clear();
    assert(!wrongApex4.verifyIdentity(error));
    assert(error.find("Identity refused") != std::string::npos);
    assert(wrongApex4Transport->writes.size() == 1);
    assert(!wrongApex4.identityUnanswered());

    FakeTransport* silentApex4Transport = nullptr;
    auto silentApex4 = makeDevice(silentApex4Transport, 84, true, true);
    error.clear();
    assert(!silentApex4.verifyIdentity(error));
    assert(error.find("after 3 attempts spaced 1.5 s apart") != std::string::npos);
    assert(error.find("observed_reports=0") != std::string::npos);
    assert(silentApex4Transport->writes.size() == 3);
    assert(silentApex4.identityUnanswered());
    const auto lastSilentRequest = silentApex4Transport->writeTimes.back();

    FakeTransport* cancelReopenTransport = nullptr;
    auto cancelReopen = makeDevice(cancelReopenTransport, 84, false, true);
    const auto reopenCancelStarted = std::chrono::steady_clock::now();
    error.clear();
    assert(!cancelReopen.verifyIdentity(error, [&] {
        return std::chrono::steady_clock::now() - reopenCancelStarted >= std::chrono::milliseconds(50);
    }));
    assert(error.find("stop request") != std::string::npos);
    assert(cancelReopenTransport->writes.empty());
    assert(std::chrono::steady_clock::now() - reopenCancelStarted < std::chrono::milliseconds(500));

    FakeTransport* reopenedApex4Transport = nullptr;
    auto reopenedApex4 = makeDevice(reopenedApex4Transport, 84, false, true);
    error.clear();
    assert(reopenedApex4.verifyIdentity(error));
    assert(reopenedApex4Transport->writes.size() == 1);
    assert(reopenedApex4Transport->writeTimes.front() - lastSilentRequest >=
           std::chrono::milliseconds(1500));

    FakeTransport* restedApex4Transport = nullptr;
    auto restedApex4 = makeDevice(restedApex4Transport, 84, false, true);
    const auto restedStarted = std::chrono::steady_clock::now();
    error.clear();
    assert(restedApex4.verifyIdentity(error));
    assert(restedApex4Transport->writes.size() == 1);
    assert(std::chrono::steady_clock::now() - restedStarted < std::chrono::milliseconds(500));
    assert(!wrongApex4.setTrigger(effect, error));
    assert(wrongApex4Transport->writes.size() == 1);

    FakeTransport* silentTransport = nullptr;
    auto silent = makeDevice(silentTransport, 128, true);
    error.clear();
    assert(!silent.verifyIdentity(error));
    assert(error.find("No valid command 0x01") != std::string::npos);
    assert(silentTransport->writes.size() == 3);
    assert(silent.identityUnanswered());
    assert(error.find("vendor interface did not answer") != std::string::npos);

    FakeTransport* cancelledTransport = nullptr;
    auto cancelled = makeDevice(cancelledTransport, 128, true);
    error.clear();
    assert(!cancelled.verifyIdentity(error, [] { return true; }));
    assert(error.find("stop request") != std::string::npos);
    assert(cancelledTransport->writes.empty());
    assert(!cancelled.identityUnanswered());

    FakeTransport* cancelledMidTransport = nullptr;
    auto cancelledMid = makeDevice(cancelledMidTransport, 128, true);
    error.clear();
    assert(!cancelledMid.verifyIdentity(
        error, [&] { return !cancelledMidTransport->writes.empty(); }));
    assert(error.find("stop request") != std::string::npos);
    assert(cancelledMidTransport->writes.size() == 1);
    assert(!cancelledMid.identityUnanswered());

    std::cout << "Identity guard tests passed\n";
    return 0;
}

#ifdef NDEBUG
#undef NDEBUG
#endif

#include "dualsense/RumbleBridge.h"
#include "dualsense/LightbarBridge.h"
#include "dualsense/AdaptiveTriggerBridge.h"
#include "dualsense/EffectStrength.h"
#include "flydigi/Apex5Identity.h"
#include "flydigi/Apex5Protocol.h"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <deque>
#include <initializer_list>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace {

double processCpuMilliseconds() {
#ifdef _WIN32
    FILETIME creation{}, exit{}, kernel{}, user{};
    if (!GetProcessTimes(GetCurrentProcess(), &creation, &exit, &kernel, &user)) {
        return 0.0;
    }
    ULARGE_INTEGER kernelValue{};
    kernelValue.LowPart = kernel.dwLowDateTime;
    kernelValue.HighPart = kernel.dwHighDateTime;
    ULARGE_INTEGER userValue{};
    userValue.LowPart = user.dwLowDateTime;
    userValue.HighPart = user.dwHighDateTime;
    return static_cast<double>(kernelValue.QuadPart + userValue.QuadPart) / 10000.0;
#else
    return 1000.0 * static_cast<double>(std::clock()) / CLOCKS_PER_SEC;
#endif
}

class FakeTransport final : public asb::platform::HidTransport {
public:
    FakeTransport() {
        info_.vendorId = asb::flydigi::kVendorId;
        info_.productId = 0x2501;
        info_.usagePage = asb::flydigi::kVendorUsagePage;
        info_.inputReportLength = 32;
        info_.outputReportLength = 32;
        rgbConfig_ = asb::flydigi::buildStaticRgbPayload(32, 48, 64, 70);
    }

    [[nodiscard]] bool isOpen() const noexcept override { return true; }
    [[nodiscard]] const asb::HidDeviceInfo& info() const noexcept override { return info_; }

    bool writeOutputReport(std::span<const std::uint8_t> report,
                           std::string& error) override {
        if (failWrites && report.size() > 3 &&
            report[3] == asb::flydigi::kCmdSetRumble) {
            error = "simulated rumble failure";
            return false;
        }
        writes.emplace_back(report.begin(), report.end());
        if (report.size() > 3 && report[3] == asb::flydigi::kCmdGetInfo) {
            std::vector<std::uint8_t> reply(32, 0);
            reply[0] = asb::flydigi::kReportIdIn;
            reply[1] = asb::flydigi::kMagic0;
            reply[2] = asb::flydigi::kMagic1;
            reply[3] = asb::flydigi::kCmdGetInfo;
            reply[4] = 1;
            reply[6] = 128;
            reply[7] = 2;
            replies_.push_back(std::move(reply));
        } else if (report.size() > 3 &&
                   report[3] == asb::flydigi::kCmdReadRgbConfig) {
            for (std::uint8_t packet = 0;
                 packet < asb::flydigi::kRgbPacketCount; ++packet) {
                std::vector<std::uint8_t> reply(32, 0);
                reply[0] = asb::flydigi::kReportIdIn;
                reply[1] = asb::flydigi::kMagic0;
                reply[2] = asb::flydigi::kMagic1;
                reply[3] = asb::flydigi::kCmdReadRgbConfig;
                reply[4] = 23;
                reply[5] = packet;
                const auto offset = static_cast<std::size_t>(packet) *
                                    asb::flydigi::kRgbPacketSize;
                std::copy_n(rgbConfig_.begin() + offset,
                            asb::flydigi::kRgbPacketSize, reply.begin() + 7);
                replies_.push_back(std::move(reply));
            }
        } else if (report.size() > 5 &&
                   report[3] == asb::flydigi::kCmdWriteRgbStart) {
            rgbWriteStart_ = report[6];
            std::vector<std::uint8_t> reply(32, 0);
            reply[0] = asb::flydigi::kReportIdIn;
            reply[1] = asb::flydigi::kMagic0;
            reply[2] = asb::flydigi::kMagic1;
            reply[3] = asb::flydigi::kCmdWriteRgbStart;
            replies_.push_back(std::move(reply));
        } else if (report.size() > 5 &&
                   report[3] == asb::flydigi::kCmdWriteRgbPack) {
            const auto packet = static_cast<std::size_t>(rgbWriteStart_) + report[5];
            if (packet < asb::flydigi::kRgbPacketCount) {
                const auto offset = packet * asb::flydigi::kRgbPacketSize;
                std::copy_n(report.begin() + 6, asb::flydigi::kRgbPacketSize,
                            rgbConfig_.begin() + offset);
            }
            std::vector<std::uint8_t> reply(32, 0);
            reply[0] = asb::flydigi::kReportIdIn;
            reply[1] = asb::flydigi::kMagic0;
            reply[2] = asb::flydigi::kMagic1;
            reply[3] = asb::flydigi::kCmdWriteRgbPack;
            replies_.push_back(std::move(reply));
        } else if (report.size() > 3 &&
                   report[3] == asb::flydigi::kCmdApplyProfile) {
            std::vector<std::uint8_t> reply(32, 0);
            reply[0] = asb::flydigi::kReportIdIn;
            reply[1] = asb::flydigi::kMagic0;
            reply[2] = asb::flydigi::kMagic1;
            reply[3] = asb::flydigi::kCmdApplyProfile;
            replies_.push_back(std::move(reply));
        }
        return true;
    }

    asb::platform::HidReadStatus readInputReport(
        std::span<std::uint8_t> report,
        std::chrono::milliseconds,
        std::size_t& bytesRead,
        std::string&) override {
        bytesRead = 0;
        if (replies_.empty()) return asb::platform::HidReadStatus::Timeout;
        const auto reply = std::move(replies_.front());
        replies_.pop_front();
        const auto count = (std::min)(report.size(), reply.size());
        std::copy_n(reply.begin(), count, report.begin());
        bytesRead = count;
        return asb::platform::HidReadStatus::Data;
    }

    bool failWrites = false;
    std::vector<std::vector<std::uint8_t>> writes;

    [[nodiscard]] const auto& rgbConfig() const noexcept { return rgbConfig_; }

private:
    asb::HidDeviceInfo info_{};
    std::array<std::uint8_t, asb::flydigi::kRgbConfigSize> rgbConfig_{};
    std::uint8_t rgbWriteStart_ = 0;
    std::deque<std::vector<std::uint8_t>> replies_;
};

void testMirroredRumble() {
    using namespace asb::dualsense;
    auto* transport = new FakeTransport();
    asb::flydigi::Apex5Device device{asb::flydigi::TransportPtr(transport)};
    std::string error;
    assert(device.verifyIdentity(error));
    RumbleBridge bridge(device);
    bridge.setMirroredRumble(60, 30);
    assert(transport->writes.back()[5] == 60 && transport->writes.back()[6] == 30);
    DualSenseFeedback feedback{};
    feedback.enableBits1 = 0x01;
    feedback.rumbleLeft = 42;
    feedback.rumbleRight = 90;
    bridge.handle(feedback);
    bridge.setMirroredRumble(0, 0);
    bridge.poll();
    assert(transport->writes.back()[5] == 42 && transport->writes.back()[6] == 90);
    assert(bridge.stats().mirroredUpdates == 1);
}

} // namespace

void testRumbleGain() {
    using namespace asb::dualsense;
    for (unsigned percent : {0U, 50U, 100U, 125U, 150U, 200U, 201U, ~0U}) {
        unsigned previous = 0;
        for (unsigned value = 0; value <= 255; ++value) {
            const auto actual = scaleRumbleStrength(static_cast<std::uint8_t>(value), percent);
            assert(actual >= previous);
            if (percent <= 100) {
                assert(actual == value * percent / 100U);
                assert(actual == scaleEffectStrength(static_cast<std::uint8_t>(value), percent));
            } else {
                assert(actual >= value);
                assert(actual <= (value == 0 ? 0U : 255U));
                assert(scaleRumbleStrength(static_cast<std::uint8_t>(value), 100) == value);
            }
            previous = actual;
        }
        assert(scaleRumbleStrength(0, percent) == 0);
        if (percent >= 100) assert(scaleRumbleStrength(255, percent) == 255);
    }
    for (unsigned value = 1; value < 255; ++value) {
        unsigned previous = value;
        for (unsigned percent = 100; percent <= 200; ++percent) {
            const auto actual = scaleRumbleStrength(static_cast<std::uint8_t>(value), percent);
            assert(actual >= previous);
            previous = actual;
        }
        if (value < 250) assert(scaleRumbleStrength(static_cast<std::uint8_t>(value), 200) > value);
    }
    assert(scaleRumbleStrength(100, 125) > 125);
    assert(scaleRumbleStrength(217, 150) > 217 && scaleRumbleStrength(217, 200) > 250);
    auto* transport = new FakeTransport();
    asb::flydigi::Apex5Device device{asb::flydigi::TransportPtr(transport)};
    std::string error;
    assert(device.verifyIdentity(error));
    RumbleBridge rumble(device, {}, 150);
    DualSenseFeedback feedback{};
    feedback.enableBits1 = 0x01;
    feedback.rumbleLeft = 100;
    feedback.rumbleRight = 200;
    rumble.handle(feedback);
    assert(transport->writes.back()[5] == scaleRumbleStrength(100, 150));
    assert(transport->writes.back()[5] > 150);
    assert(transport->writes.back()[6] == scaleRumbleStrength(200, 150));
    feedback.rumbleLeft = feedback.rumbleRight = 0;
    rumble.handle(feedback);
    assert(transport->writes.back()[5] == 0 && transport->writes.back()[6] == 0);
    feedback.kind = FeedbackKind::AudioHaptics;
    feedback.leftEnergy = feedback.leftPeak = feedback.leftTransient = 65535;
    rumble.handle(feedback);
    assert(transport->writes.back()[5] == scaleRumbleStrength(217, 150) && transport->writes.back()[6] == 0);
    assert(transport->writes.back()[5] > 217);
    feedback.leftEnergy = feedback.leftPeak = feedback.leftTransient = 0;
    rumble.handle(feedback);
    assert(transport->writes.back()[5] == 0 && transport->writes.back()[6] == 0);
}

void testThresholdAndTriggerIndependence() {
    using namespace asb::dualsense;
    std::vector<std::vector<std::uint8_t>> baseline;
    for (double threshold : {0.0, 0.95}) {
        auto* transport = new FakeTransport();
        asb::flydigi::Apex5Device device{asb::flydigi::TransportPtr(transport)};
        std::string error;
        assert(device.verifyIdentity(error));
        asb::haptics::HapticConfig config{};
        config.activationThreshold = threshold;
        RumbleBridge rumble(device, config, 150);
        AdaptiveTriggerBridge triggers(device, 100);
        const std::array<std::array<std::uint8_t, 11>, 6> effects = {{
            {1, 25, 40}, {2, 25, 90, 60}, {0x21, 0xFF, 0x03},
            {0x25, 0x84, 0, 3}, {0x26, 0xFF, 0x03, 0, 0, 0, 0, 0, 0, 35}, {5}
        }};
        std::vector<std::vector<std::uint8_t>> sentTriggers;
        for (const auto& effect : effects) {
            DualSenseFeedback hid{};
            hid.enableBits1 = 0x0C;
            hid.leftTriggerEffect = hid.rightTriggerEffect = effect;
            triggers.handle(hid);
            rumble.handle(hid);
            DualSenseFeedback audio{};
            audio.kind = FeedbackKind::AudioHaptics;
            audio.leftEnergy = audio.rightEnergy = 10000;
            audio.leftPeak = audio.rightPeak = 20000;
            audio.leftTransient = audio.rightTransient = 8000;
            triggers.handle(audio);
            rumble.handle(audio);
        }
        for (const auto& report : transport->writes) {
            if (report[3] == asb::flydigi::kCmdSetForceTrigger) sentTriggers.push_back(report);
        }
        assert(sentTriggers.size() == effects.size() * 2);
        assert(triggers.stats().writeFailures == 0);
        if (threshold == 0.0) {
            assert(rumble.stats().lastLowFrequency > 0);
            baseline = sentTriggers;
        } else {
            assert(rumble.stats().lastLowFrequency == 0);
            assert(sentTriggers == baseline);
        }
        // Threshold never gates conventional game rumble, even at 95%.
        DualSenseFeedback hid{};
        hid.enableBits1 = 0x01;
        hid.rumbleLeft = 100;
        hid.rumbleRight = 200;
        rumble.handle(hid);
        assert(transport->writes.back()[5] == scaleRumbleStrength(100, 150) &&
               transport->writes.back()[6] == scaleRumbleStrength(200, 150));
        assert(triggers.stats().lastLeftCommand->mode == asb::TriggerMode::Normal);
        assert(triggers.stats().lastRightCommand->mode == asb::TriggerMode::Normal);
    }
}

void testLiveRumbleStrength() {
    using namespace asb::dualsense;
    auto* transport = new FakeTransport();
    asb::flydigi::Apex5Device device{asb::flydigi::TransportPtr(transport)};
    std::string error;
    assert(device.verifyIdentity(error));
    RumbleBridge rumble(device, {}, 100);
    DualSenseFeedback feedback{};
    feedback.enableBits1 = 0x01;
    feedback.rumbleLeft = 100;
    feedback.rumbleRight = 200;
    rumble.handle(feedback);
    assert(transport->writes.back()[5] == 100 && transport->writes.back()[6] == 200);
    rumble.setStrengthPercent(50);
    assert(transport->writes.back()[5] == 50 && transport->writes.back()[6] == 100);
    const auto writes = transport->writes.size();
    rumble.setStrengthPercent(50);
    assert(transport->writes.size() == writes);
    rumble.setStrengthPercent(0);
    assert(transport->writes.back()[5] == 0 && transport->writes.back()[6] == 0);
    rumble.setStrengthPercent(100);
    assert(transport->writes.back()[5] == 100 && transport->writes.back()[6] == 200);
    rumble.setStrengthPercent(1000);
    assert(transport->writes.back()[5] == scaleRumbleStrength(100, 200));
}

void testWaveformFramesDoNotReachRumble() {
    using namespace asb::dualsense;
    auto* transport = new FakeTransport();
    asb::flydigi::Apex5Device device{asb::flydigi::TransportPtr(transport)};
    std::string error;
    assert(device.verifyIdentity(error));
    RumbleBridge rumble(device, {}, 100);
    DualSenseFeedback audio{};
    audio.kind = FeedbackKind::AudioHaptics;
    audio.leftEnergy = audio.rightEnergy = 10000;
    audio.leftPeak = audio.rightPeak = 20000;
    audio.leftTransient = audio.rightTransient = 8000;
    rumble.handle(audio);
    const auto writes = transport->writes.size();
    const auto before = rumble.stats();
    assert(before.audioFrames == 1 && before.lastLowFrequency > 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(120));
    for (const auto kind : {FeedbackKind::AudioHapticWaveform, FeedbackKind::AudioHapticWaveform2k}) {
        DualSenseFeedback waveform{};
        waveform.kind = kind;
        waveform.enableBits1 = 0x01;
        waveform.rumbleLeft = waveform.rumbleRight = 255;
        rumble.handle(waveform);
    }
    const auto after = rumble.stats();
    assert(transport->writes.size() == writes);
    assert(after.audioFrames == before.audioFrames);
    assert(after.audioTimeouts == before.audioTimeouts);
    assert(after.deduplicated == before.deduplicated);
    rumble.poll();
    assert(rumble.stats().audioTimeouts == before.audioTimeouts + 1);
}

int main() {
    testRumbleGain();
    testWaveformFramesDoNotReachRumble();
    testThresholdAndTriggerIndependence();
    testLiveRumbleStrength();
    testMirroredRumble();
    using namespace asb::dualsense;

    auto* transport = new FakeTransport();
    asb::flydigi::Apex5Device device{asb::flydigi::TransportPtr(transport)};
    std::string error;
    assert(device.verifyIdentity(error));
    assert(transport->writes.size() == 1);

    RumbleBridge bridge(device);
    DualSenseFeedback feedback{};
    feedback.enableBits1 = 0x01;
    feedback.rumbleLeft = 42;
    feedback.rumbleRight = 17;
    bridge.handle(feedback);
    assert(transport->writes.size() == 2);
    assert(transport->writes.back()[3] == asb::flydigi::kCmdSetRumble);
    assert(transport->writes.back()[5] == 42);
    assert(transport->writes.back()[6] == 17);

    bridge.handle(feedback);
    assert(transport->writes.size() == 2);

    feedback.enableBits1 = 0;
    feedback.rumbleLeft = 99;
    bridge.handle(feedback);
    assert(transport->writes.size() == 2);

    feedback.enableBits1 = 0x02;
    feedback.rumbleLeft = 120;
    feedback.rumbleRight = 80;
    bridge.handle(feedback);
    assert(transport->writes.size() == 2);

    feedback.enableBits1 = 0x01;
    feedback.rumbleLeft = 0;
    feedback.rumbleRight = 0;
    bridge.handle(feedback);
    assert(transport->writes.size() == 3);
    assert(transport->writes.back()[5] == 0);
    assert(transport->writes.back()[6] == 0);

    const auto stats = bridge.stats();
    assert(stats.updates == 3);
    assert(stats.writes == 2);
    assert(stats.stops == 1);
    assert(stats.deduplicated == 1);
    assert(stats.writeFailures == 0);
    assert(stats.lastLowFrequency == 0);
    assert(stats.lastHighFrequency == 0);

    DualSenseFeedback audio{};
    audio.kind = FeedbackKind::AudioHaptics;
    audio.leftEnergy = 65535;
    audio.leftPeak = 65535;
    audio.leftTransient = 65535;
    bridge.handle(audio);
    assert(transport->writes.size() == 4);
    assert(transport->writes.back()[5] == 217);
    assert(transport->writes.back()[6] == 0);

    bridge.handle(audio);
    assert(transport->writes.size() == 4);

    audio.leftEnergy = 0;
    audio.leftPeak = 0;
    audio.leftTransient = 0;
    bridge.handle(audio);
    assert(transport->writes.size() == 5);
    assert(transport->writes.back()[5] == 0);
    assert(transport->writes.back()[6] == 0);

    const auto audioStats = bridge.stats();
    assert(audioStats.audioFrames == 3);
    assert(audioStats.audioActiveFrames == 2);
    assert(audioStats.audioHighFrames == 2);
    assert(audioStats.maximumLeftEnergy == 65535);
    assert(audioStats.maximumLeftPeak == 65535);
    assert(audioStats.maximumLeftTransient == 65535);
    assert(audioStats.lastAudioLowFrequency == 0);
    assert(audioStats.writes == 4);
    assert(audioStats.stops == 2);

    {
        LightbarBridge lightbar(device);
        assert(!lightbar.failed());
        // The brightness saved by Flydigi Space Station (70 here) is kept; the
        // default limit of 100 does not raise it.
        assert(lightbar.storedBrightness() == 70);
        assert(lightbar.maxBrightness() == 100);
        assert(lightbar.brightness() == 70);
        const auto writesBeforeLightbarUpdate = transport->writes.size();
        DualSenseFeedback lightbarFeedback{};
        lightbarFeedback.hasLightbar = true;
        lightbarFeedback.lightbarRed = 10;
        lightbarFeedback.lightbarGreen = 20;
        lightbarFeedback.lightbarBlue = 30;
        lightbar.handle(lightbarFeedback);

        const auto firstWriteDeadline = std::chrono::steady_clock::now() +
                                        std::chrono::milliseconds(250);
        while (lightbar.stats().writes == 0 &&
               std::chrono::steady_clock::now() < firstWriteDeadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        const auto firstLightbarStats = lightbar.stats();
        assert(firstLightbarStats.writes == 1);
        std::array<std::uint8_t, asb::flydigi::kRgbConfigSize> writtenConfig{};
        std::array<bool, asb::flydigi::kRgbPacketCount> packetsSeen{};
        std::vector<std::uint8_t> latchValues;
        std::uint8_t rangeStart = 0;
        for (auto it = transport->writes.begin() + writesBeforeLightbarUpdate;
             it != transport->writes.end(); ++it) {
            const auto& report = *it;
            if (report.size() > 6 &&
                report[3] == asb::flydigi::kCmdWriteRgbStart) {
                rangeStart = report[6];
                continue;
            }
            if (report.size() <= 5 ||
                report[3] != asb::flydigi::kCmdWriteRgbPack) {
                continue;
            }
            const auto packet = static_cast<std::size_t>(rangeStart) + report[5];
            assert(packet < asb::flydigi::kRgbPacketCount);
            const auto offset = static_cast<std::size_t>(packet) *
                                asb::flydigi::kRgbPacketSize;
            std::copy_n(report.begin() + 6, asb::flydigi::kRgbPacketSize,
                        writtenConfig.begin() + offset);
            packetsSeen[packet] = true;
            if (packet == 0) latchValues.push_back(report[8]);
        }
        assert(std::all_of(packetsSeen.begin(), packetsSeen.end(),
                           [](bool seen) { return seen; }));
        assert((latchValues == std::vector<std::uint8_t>{1, 0}));
        assert(writtenConfig[3] == 0);
        assert(writtenConfig[4] == 9);
        assert(writtenConfig[asb::flydigi::kRgbBrightnessOffset] == 70);
        assert(writtenConfig[8] == 4);
        for (std::size_t offset = 20; offset + 2 < writtenConfig.size();
             offset += 3) {
            assert(writtenConfig[offset] == 10);
            assert(writtenConfig[offset + 1] == 20);
            assert(writtenConfig[offset + 2] == 30);
        }

        const auto cpuStartedAt = processCpuMilliseconds();
        const auto stressDeadline = std::chrono::steady_clock::now() +
                                    std::chrono::milliseconds(300);
        bool alternate = false;
        while (std::chrono::steady_clock::now() < stressDeadline) {
            lightbarFeedback.lightbarRed = alternate ? 40 : 220;
            lightbarFeedback.lightbarGreen = alternate ? 80 : 180;
            lightbarFeedback.lightbarBlue = alternate ? 120 : 140;
            lightbar.handle(lightbarFeedback);
            alternate = !alternate;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        const auto cpuMilliseconds = processCpuMilliseconds() - cpuStartedAt;
        const auto lightbarStats = lightbar.stats();
        assert(lightbarStats.writes >= 3);
        assert(lightbarStats.writes <= 5);
        assert(lightbarStats.writeFailures == 0);
        assert(cpuMilliseconds < 150.0);

        const auto writesBeforeRestore = transport->writes.size();
        lightbar.restore();
        assert(!lightbar.failed());
        const auto expectedBackup =
            asb::flydigi::buildStaticRgbPayload(32, 48, 64, 70);
        assert(transport->rgbConfig() == expectedBackup);

        std::vector<std::pair<std::uint8_t, std::uint8_t>> restoreRanges;
        std::vector<std::uint8_t> restoreLatchValues;
        std::uint8_t restoreRangeStart = 0;
        for (auto it = transport->writes.begin() + writesBeforeRestore;
             it != transport->writes.end(); ++it) {
            const auto& report = *it;
            if (report.size() > 7 &&
                report[3] == asb::flydigi::kCmdWriteRgbStart) {
                restoreRangeStart = report[6];
                restoreRanges.emplace_back(report[6], report[7]);
            } else if (report.size() > 8 &&
                       report[3] == asb::flydigi::kCmdWriteRgbPack &&
                       restoreRangeStart == 0 && report[5] == 0) {
                restoreLatchValues.push_back(report[8]);
            }
        }
        assert((restoreRanges ==
                std::vector<std::pair<std::uint8_t, std::uint8_t>>{
                    {std::uint8_t{0}, std::uint8_t{19}},
                    {std::uint8_t{0}, std::uint8_t{1}}}));
        assert((restoreLatchValues == std::vector<std::uint8_t>{1, 0}));
    }

    {
        // A limit below the saved brightness caps every synchronized color; a
        // limit above it leaves the saved brightness alone. Restore always
        // puts the original configuration back.
        const auto expectedBackup =
            asb::flydigi::buildStaticRgbPayload(32, 48, 64, 70);
        for (const auto& [limit, expected] :
             std::initializer_list<std::pair<std::uint8_t, std::uint8_t>>{
                 {40, 40}, {100, 70}, {0, 0}, {255, 70}}) {
            LightbarBridge limited(device, 0, limit);
            assert(!limited.failed());
            assert(limited.storedBrightness() == 70);
            assert(limited.maxBrightness() == (std::min)(limit, std::uint8_t{100}));
            assert(limited.brightness() == expected);
            const auto writesBefore = transport->writes.size();
            DualSenseFeedback feedback{};
            feedback.hasLightbar = true;
            feedback.lightbarRed = 200;
            feedback.lightbarGreen = 100;
            feedback.lightbarBlue = 50;
            limited.handle(feedback);
            const auto deadline = std::chrono::steady_clock::now() +
                                  std::chrono::milliseconds(250);
            while (limited.stats().writes == 0 &&
                   std::chrono::steady_clock::now() < deadline) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            assert(limited.stats().writes == 1);
            bool headerSeen = false;
            std::uint8_t rangeStart = 0;
            for (auto it = transport->writes.begin() + writesBefore;
                 it != transport->writes.end(); ++it) {
                const auto& report = *it;
                if (report.size() > 6 &&
                    report[3] == asb::flydigi::kCmdWriteRgbStart) {
                    rangeStart = report[6];
                } else if (report.size() > 12 &&
                           report[3] == asb::flydigi::kCmdWriteRgbPack &&
                           rangeStart == 0 && report[5] == 0) {
                    assert(report[6 + asb::flydigi::kRgbBrightnessOffset] == expected);
                    assert(report[6 + 4] == 9);
                    headerSeen = true;
                }
            }
            assert(headerSeen);
            assert(transport->rgbConfig()[asb::flydigi::kRgbBrightnessOffset] == expected);
            limited.restore();
            assert(!limited.failed());
            assert(transport->rgbConfig() == expectedBackup);
        }
    }

    {
        LightbarColorSelector selector(true, std::nullopt, 12);
        assert(!selector.selected());
        assert(selector.observeGame(0) && selector.selected() == 0U);
        assert(!selector.observeGame(0x050505U) && selector.selected() == 0U);
        assert(selector.choose(0x0000FFU) && selector.selected() == 0x0000FFU);
        assert(selector.observeGame(0x050505U) && selector.selected() == 0x050505U);
        assert(selector.observeGame(0) && selector.selected() == 0x0000FFU);
        assert(selector.observeGame(0xFF0000U) && !selector.choose(0x00FF00U));
        assert(selector.selected() == 0xFF0000U);
        assert(selector.observeGame(0) && selector.selected() == 0x00FF00U);
        assert(selector.choose(std::nullopt) && selector.selected() == 0U);

        LightbarColorSelector fixed(false, 0x102030U, 3);
        assert(!fixed.observeGame(0xFFFFFFU) && fixed.selected() == 0x102030U);
        assert(fixed.choose(std::nullopt) && !fixed.selected());
    }

    {
        const auto expectedBackup =
            asb::flydigi::buildStaticRgbPayload(32, 48, 64, 70);
        const auto waitForWrites = [](const LightbarBridge& lightbar, std::uint64_t writes) {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
            while (lightbar.stats().writes < writes &&
                   std::chrono::steady_clock::now() < deadline) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            assert(lightbar.stats().writes == writes);
            assert(!lightbar.failed());
        };
        const auto shows = [&](std::uint8_t red, std::uint8_t green, std::uint8_t blue) {
            const auto config = transport->rgbConfig();
            return config[20] == red && config[21] == green && config[22] == blue;
        };
        DualSenseFeedback gameColor{};
        gameColor.hasLightbar = true;
        gameColor.lightbarRed = 200;

        LightbarBridge chosen(device, 0, 100, false, 0x0A141EU);
        waitForWrites(chosen, 1);
        assert(shows(10, 20, 30));
        chosen.handle(gameColor);
        std::this_thread::sleep_for(std::chrono::milliseconds(120));
        assert(chosen.stats().writes == 1 && shows(10, 20, 30));
        chosen.choose(std::nullopt);
        waitForWrites(chosen, 2);
        assert(transport->rgbConfig() == expectedBackup);
        chosen.choose(0x0A141EU);
        waitForWrites(chosen, 3);
        assert(shows(10, 20, 30));
        chosen.suspend();
        chosen.choose(0x28323CU);
        assert(chosen.resume());
        waitForWrites(chosen, 4);
        assert(shows(40, 50, 60));
        chosen.restore();
        assert(transport->rgbConfig() == expectedBackup);

        LightbarBridge followed(device, 0, 100, true, 0x0A141EU);
        waitForWrites(followed, 1);
        followed.handle(gameColor);
        waitForWrites(followed, 2);
        assert(shows(200, 0, 0));
        gameColor.lightbarRed = 0;
        followed.handle(gameColor);
        waitForWrites(followed, 3);
        assert(shows(10, 20, 30));
        followed.restore();
        assert(transport->rgbConfig() == expectedBackup);

        LightbarBridge idle(device, 0, 100, false, std::nullopt);
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        assert(idle.stats().writes == 0 && transport->rgbConfig() == expectedBackup);
    }

    {
        auto* scaledTransport = new FakeTransport();
        asb::flydigi::Apex5Device scaledDevice{asb::flydigi::TransportPtr(scaledTransport)};
        assert(scaledDevice.verifyIdentity(error));
        RumbleBridge scaled(scaledDevice, {}, 50);
        DualSenseFeedback rumble{};
        rumble.enableBits1 = 0x01;
        rumble.rumbleLeft = 200;
        rumble.rumbleRight = 100;
        scaled.handle(rumble);
        assert(scaledTransport->writes.back()[5] == 100 && scaledTransport->writes.back()[6] == 50);
        rumble.kind = FeedbackKind::AudioHaptics;
        rumble.leftEnergy = rumble.rightEnergy = 30000;
        rumble.leftPeak = rumble.rightPeak = 32000;
        scaled.handle(rumble);
        assert(scaled.stats().lastLowFrequency <= 127 && scaled.stats().lastHighFrequency <= 127);
        RumbleBridge disabled(scaledDevice, {}, 0);
        disabled.handle(rumble);
        assert(disabled.stats().lastLowFrequency == 0 && disabled.stats().lastHighFrequency == 0);
    }
    {
        auto* latchedTransport = new FakeTransport();
        asb::flydigi::Apex5Device latchedDevice{asb::flydigi::TransportPtr(latchedTransport)};
        assert(latchedDevice.verifyIdentity(error));
        RumbleBridge latched(latchedDevice);
        DualSenseFeedback burst{};
        burst.kind = FeedbackKind::AudioHaptics;
        burst.leftEnergy = burst.leftPeak = burst.leftTransient = 65535;
        latched.handle(burst);
        const auto writesAfterBurst = latchedTransport->writes.size();
        assert(latchedTransport->writes.back()[5] == 217);
        latched.poll();
        assert(latchedTransport->writes.size() == writesAfterBurst);
        std::this_thread::sleep_for(std::chrono::milliseconds(120));
        latched.poll();
        assert(latchedTransport->writes.size() == writesAfterBurst + 1);
        assert(latchedTransport->writes.back()[3] == asb::flydigi::kCmdSetRumble);
        assert(latchedTransport->writes.back()[5] == 0 && latchedTransport->writes.back()[6] == 0);
        const auto latchedStats = latched.stats();
        assert(latchedStats.audioTimeouts == 1);
        assert(latchedStats.stops == 1);
        assert(latchedStats.lastLowFrequency == 0 && latchedStats.lastHighFrequency == 0);
        latched.poll();
        assert(latchedTransport->writes.size() == writesAfterBurst + 1);
    }
    transport->failWrites = true;
    feedback.rumbleLeft = 1;
    bridge.handle(feedback);
    assert(bridge.failed());
    assert(bridge.error() == "simulated rumble failure");
    assert(bridge.stats().writeFailures == 1);
    return 0;
}

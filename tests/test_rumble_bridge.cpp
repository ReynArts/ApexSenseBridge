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
#include <filesystem>
#include <fstream>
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
    // Simulates another HID writer (for example Flydigi Space Station)
    // changing the lighting while the bridge owns it.
    void overwriteRgbConfigExternally(
        const std::array<std::uint8_t, asb::flydigi::kRgbConfigSize>& config) {
        rgbConfig_ = config;
    }

private:
    asb::HidDeviceInfo info_{};
    std::array<std::uint8_t, asb::flydigi::kRgbConfigSize> rgbConfig_{};
    std::uint8_t rgbWriteStart_ = 0;
    std::deque<std::vector<std::uint8_t>> replies_;
};

template <typename Predicate>
bool waitUntil(Predicate&& predicate,
               std::chrono::milliseconds timeout = std::chrono::milliseconds(1500)) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (!predicate()) {
        if (std::chrono::steady_clock::now() >= deadline) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

bool waitForLightbarWrites(const asb::dualsense::LightbarBridge& bridge,
                           std::uint64_t expectedWrites) {
    return waitUntil([&bridge, expectedWrites] {
        return bridge.stats().writes >= expectedWrites;
    });
}

std::array<std::uint8_t, 3> lightbarColor(
    const FakeTransport& transport, const asb::dualsense::LightbarBridge& bridge) {
    // stats() takes the same mutex the worker unlocks after recording a write,
    // so reading the transport's RGB configuration afterwards is synchronized.
    (void)bridge.stats();
    const auto& config = transport.rgbConfig();
    return {config[20], config[21], config[22]};
}

class LiveStateFile {
public:
    LiveStateFile() {
        static int sequence = 0;
        const auto unique =
            std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::current_path() /
                ("asb-lightbar-live-" + std::to_string(unique) + "-" +
                 std::to_string(sequence++) + ".txt");
        std::error_code error;
        std::filesystem::remove(path_, error);
    }
    ~LiveStateFile() {
        std::error_code error;
        std::filesystem::remove(path_, error);
        std::filesystem::remove(tempPath(), error);
        std::filesystem::remove(restoreRequestPath(), error);
    }
    LiveStateFile(const LiveStateFile&) = delete;
    LiveStateFile& operator=(const LiveStateFile&) = delete;

    [[nodiscard]] const std::filesystem::path& path() const noexcept {
        return path_;
    }

    [[nodiscard]] std::filesystem::path restoreRequestPath() const {
        return path_.parent_path() / "lightbar_restore.request";
    }

    void writeRestoreRequest(const std::string& token) const {
        std::ofstream output(restoreRequestPath(),
                             std::ios::binary | std::ios::trunc);
        output.write(token.data(), static_cast<std::streamsize>(token.size()));
        assert(output.good());
    }

    void write(const std::string& text) const {
        const auto temp = tempPath();
        {
            std::ofstream output(temp, std::ios::binary | std::ios::trunc);
            output.write(text.data(),
                         static_cast<std::streamsize>(text.size()));
            assert(output.good());
        }
        std::error_code error;
        std::filesystem::rename(temp, path_, error);
        if (error) {
            std::error_code ignored;
            std::filesystem::remove(path_, ignored);
            error.clear();
            std::filesystem::rename(temp, path_, error);
            assert(!error);
        }
    }

private:
    [[nodiscard]] std::filesystem::path tempPath() const {
        auto temp = path_;
        temp += L".tmp";
        return temp;
    }

    std::filesystem::path path_;
};

std::string livePolicyState(bool defaultEnabled, const char* defaultColor,
                            bool gameRunning, const char* activeGameColor,
                            int apex5Brightness = 100,
                            int apex6Brightness = 100) {
    std::string text = "version=1\ndefaultEnabled=";
    text += defaultEnabled ? "1" : "0";
    text += "\n";
    if (defaultColor != nullptr) {
        text += "default=";
        text += defaultColor;
        text += "\n";
    }
    text += "apex5Brightness=" + std::to_string(apex5Brightness) +
            "\napex6Brightness=" + std::to_string(apex6Brightness) + "\n";
    text += gameRunning ? "gameRunning=1\n" : "gameRunning=0\n";
    if (activeGameColor != nullptr) {
        text += "activeGameColor=";
        text += activeGameColor;
        text += "\n";
    }
    text += "game=0000FF|never-running-pattern.exe\n";
    return text;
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

void testLightbarColorPolicy() {
    using namespace asb::dualsense;
    assert(LightbarBridge::Apex6StoredWriteLimit >= 10000);
    const auto expectedBackup =
        asb::flydigi::buildStaticRgbPayload(32, 48, 64, 70);
    const std::array<std::uint8_t, 3> defaultColor{12, 34, 56};
    const std::array<std::uint8_t, 3> gameColor{200, 100, 50};

    {
        // Default-only: the worker writes the default immediately without any
        // feedback. Black or color-less feedback keeps it; non-black feedback
        // switches to the game color, and black falls back to the default
        // again (the game is not supplying a color at that moment).
        auto* transport = new FakeTransport();
        asb::flydigi::Apex5Device device{asb::flydigi::TransportPtr(transport)};
        std::string error;
        assert(device.verifyIdentity(error));
        LightbarBridge lightbar(device, 0, 40, std::nullopt,
                                LightbarColor{12, 34, 56});
        assert(!lightbar.failed());
        assert(waitForLightbarWrites(lightbar, 1));
        assert(lightbarColor(*transport, lightbar) == defaultColor);
        assert(transport->rgbConfig()[asb::flydigi::kRgbBrightnessOffset] == 40);
        assert(lightbar.stats().updates == 0);
        assert(lightbar.stats().deduplicated == 0);

        const auto afterDefaultWrite = lightbar.stats().writes;
        DualSenseFeedback black{};
        black.hasLightbar = true;
        lightbar.handle(black);
        DualSenseFeedback noLightbarColor{};
        noLightbarColor.hasLightbar = false;
        noLightbarColor.lightbarRed = 1;
        noLightbarColor.lightbarGreen = 2;
        noLightbarColor.lightbarBlue = 3;
        lightbar.handle(noLightbarColor);
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        assert(lightbar.stats().writes == afterDefaultWrite);
        assert(lightbar.stats().updates == 0);
        assert(lightbar.stats().deduplicated == 0);
        assert(lightbarColor(*transport, lightbar) == defaultColor);

        DualSenseFeedback game{};
        game.hasLightbar = true;
        game.lightbarRed = gameColor[0];
        game.lightbarGreen = gameColor[1];
        game.lightbarBlue = gameColor[2];
        lightbar.handle(game);
        assert(waitForLightbarWrites(lightbar, afterDefaultWrite + 1));
        assert(lightbarColor(*transport, lightbar) == gameColor);
        assert(lightbar.stats().updates == 1);

        DualSenseFeedback gameBlack{};
        gameBlack.hasLightbar = true;
        lightbar.handle(gameBlack);
        assert(waitForLightbarWrites(lightbar, afterDefaultWrite + 2));
        assert(lightbarColor(*transport, lightbar) == defaultColor);
        assert(lightbar.stats().updates == 2);

        lightbar.restore();
        assert(!lightbar.failed());
        assert(transport->rgbConfig() == expectedBackup);
    }

    {
        // A protected static target is re-asserted if another HID writer
        // changes the lighting (Space Station turning the lightbar off), but
        // without periodic writes while the device still matches.
        auto* transport = new FakeTransport();
        asb::flydigi::Apex5Device device{asb::flydigi::TransportPtr(transport)};
        std::string error;
        assert(device.verifyIdentity(error));
        LightbarBridge lightbar(device, 0, 40, std::nullopt,
                                LightbarColor{12, 34, 56});
        assert(!lightbar.failed());
        assert(waitForLightbarWrites(lightbar, 1));
        assert(lightbarColor(*transport, lightbar) == defaultColor);
        // No drift: remain at one stored write over more than one check period.
        std::this_thread::sleep_for(std::chrono::milliseconds(3200));
        assert(lightbar.stats().writes == 1);
        assert(lightbar.stats().driftRestores == 0);

        transport->overwriteRgbConfigExternally(
            asb::flydigi::buildStaticRgbPayload(0, 0, 0, 0));
        assert(waitUntil([&] { return lightbar.stats().writes >= 2; },
                         std::chrono::milliseconds(7000)));
        assert(lightbarColor(*transport, lightbar) == defaultColor);
        assert(lightbar.stats().driftRestores >= 1);

        lightbar.restore();
        assert(!lightbar.failed());
        assert(transport->rgbConfig() == expectedBackup);
    }

    {
        // A per-game color overrides the default as the fallback, but
        // non-black game feedback still drives the lightbar; black feedback
        // returns to the per-game fallback (not the global default).
        auto* transport = new FakeTransport();
        asb::flydigi::Apex5Device device{asb::flydigi::TransportPtr(transport)};
        std::string error;
        assert(device.verifyIdentity(error));
        LightbarBridge lightbar(device, 0, 100, LightbarColor{7, 8, 9},
                                LightbarColor{1, 2, 3}, true);
        assert(!lightbar.failed());
        assert(waitForLightbarWrites(lightbar, 1));
        assert((lightbarColor(*transport, lightbar) ==
                std::array<std::uint8_t, 3>{7, 8, 9}));
        const auto afterFallbackWrite = lightbar.stats().writes;
        DualSenseFeedback feedback{};
        feedback.hasLightbar = true;
        feedback.lightbarRed = 250;
        feedback.lightbarGreen = 240;
        feedback.lightbarBlue = 230;
        lightbar.handle(feedback);
        assert(waitForLightbarWrites(lightbar, afterFallbackWrite + 1));
        assert((lightbarColor(*transport, lightbar) ==
                std::array<std::uint8_t, 3>{250, 240, 230}));
        assert(lightbar.stats().updates == 1);
        feedback.lightbarRed = 0;
        feedback.lightbarGreen = 0;
        feedback.lightbarBlue = 0;
        lightbar.handle(feedback);
        assert(waitForLightbarWrites(lightbar, afterFallbackWrite + 2));
        assert(lightbar.stats().updates == 2);
        assert((lightbarColor(*transport, lightbar) ==
                std::array<std::uint8_t, 3>{7, 8, 9}));
        lightbar.restore();
        assert(!lightbar.failed());
        assert(transport->rgbConfig() == expectedBackup);
    }

    {
        // syncGameColors=false keeps the default static and ignores feedback.
        auto* transport = new FakeTransport();
        asb::flydigi::Apex5Device device{asb::flydigi::TransportPtr(transport)};
        std::string error;
        assert(device.verifyIdentity(error));
        LightbarBridge lightbar(device, 0, 100, std::nullopt,
                                LightbarColor{11, 22, 33}, false);
        assert(!lightbar.failed());
        assert(waitForLightbarWrites(lightbar, 1));
        assert((lightbarColor(*transport, lightbar) ==
                std::array<std::uint8_t, 3>{11, 22, 33}));
        DualSenseFeedback feedback{};
        feedback.hasLightbar = true;
        feedback.lightbarRed = 90;
        feedback.lightbarGreen = 80;
        feedback.lightbarBlue = 70;
        lightbar.handle(feedback);
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        assert(lightbar.stats().writes == 1);
        assert(lightbar.stats().updates == 0);
        assert((lightbarColor(*transport, lightbar) ==
                std::array<std::uint8_t, 3>{11, 22, 33}));
        lightbar.restore();
        assert(!lightbar.failed());
        assert(transport->rgbConfig() == expectedBackup);
    }

    {
        // syncGameColors=false without a configured color also ignores
        // feedback and never writes (BridgeCommand does not construct this).
        auto* transport = new FakeTransport();
        asb::flydigi::Apex5Device device{asb::flydigi::TransportPtr(transport)};
        std::string error;
        assert(device.verifyIdentity(error));
        LightbarBridge lightbar(device, 0, 100, std::nullopt, std::nullopt, false);
        assert(!lightbar.failed());
        DualSenseFeedback feedback{};
        feedback.hasLightbar = true;
        feedback.lightbarRed = 60;
        feedback.lightbarGreen = 50;
        feedback.lightbarBlue = 40;
        lightbar.handle(feedback);
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        assert(lightbar.stats().writes == 0);
        assert(lightbar.stats().updates == 0);
        assert(transport->rgbConfig() == expectedBackup);
        lightbar.restore();
        assert(!lightbar.failed());
        assert(transport->rgbConfig() == expectedBackup);
    }

    {
        // setSolidColor forces a fresh write even when the color is unchanged.
        auto* transport = new FakeTransport();
        asb::flydigi::Apex5Device device{asb::flydigi::TransportPtr(transport)};
        std::string error;
        assert(device.verifyIdentity(error));
        LightbarBridge lightbar(device, 0, 100, LightbarColor{4, 5, 6});
        assert(waitForLightbarWrites(lightbar, 1));
        assert((lightbarColor(*transport, lightbar) ==
                std::array<std::uint8_t, 3>{4, 5, 6}));
        lightbar.setSolidColor(9, 8, 7);
        assert(waitForLightbarWrites(lightbar, 2));
        assert((lightbarColor(*transport, lightbar) ==
                std::array<std::uint8_t, 3>{9, 8, 7}));
        lightbar.setSolidColor(9, 8, 7);
        assert(waitForLightbarWrites(lightbar, 3));
        assert((lightbarColor(*transport, lightbar) ==
                std::array<std::uint8_t, 3>{9, 8, 7}));
        assert(lightbar.stats().updates == 0);
        lightbar.restore();
        assert(!lightbar.failed());
        assert(transport->rgbConfig() == expectedBackup);
    }
}

void testLightbarLivePolicy() {
    using namespace asb::dualsense;
    const auto expectedBackup =
        asb::flydigi::buildStaticRgbPayload(32, 48, 64, 70);
    const std::array<std::uint8_t, 3> backupColor{32, 48, 64};
    const std::array<std::uint8_t, 3> blue{0, 0, 0x7C};
    const std::array<std::uint8_t, 3> green{0, 0xFF, 0};
    const std::array<std::uint8_t, 3> defaultColor{0x11, 0x22, 0x33};
    const std::array<std::uint8_t, 3> feedbackColor{0x44, 0x55, 0x66};
    const std::array<std::uint8_t, 3> changedDefault{0x77, 0x88, 0x99};
    const std::array<std::uint8_t, 3> liveFeedback{0xAA, 0xBB, 0xCC};
    constexpr auto kLiveWait = std::chrono::milliseconds(4500);
    const auto waitForWrites = [&](const LightbarBridge& bridge,
                                   std::uint64_t expected) {
        return waitUntil(
            [&] { return bridge.stats().writes >= expected; }, kLiveWait);
    };

    {
        // A manual bridge starts with no startup colors: the live state file
        // supplies the running game's per-game color immediately.
        LiveStateFile state;
        state.write(livePolicyState(false, "112233", true, "00007C"));
        auto* transport = new FakeTransport();
        asb::flydigi::Apex5Device device{asb::flydigi::TransportPtr(transport)};
        std::string error;
        assert(device.verifyIdentity(error));
        LightbarBridge lightbar(device, 0, 100, std::nullopt, std::nullopt, true,
                                state.path());
        assert(!lightbar.failed());
        assert(waitForWrites(lightbar, 1));
        assert(lightbarColor(*transport, lightbar) == blue);
        assert(lightbar.stats().writes == 1);
        assert(lightbar.stats().updates == 0);
        assert(lightbar.stats().originalRestores == 0);
        assert(lightbar.stats().livePolicyUpdates == 1);

        // The active per-game color is a fallback, not a lock: non-black game
        // feedback drives the lightbar even when it is configured.
        DualSenseFeedback feedback{};
        feedback.hasLightbar = true;
        feedback.lightbarRed = 200;
        feedback.lightbarGreen = 10;
        feedback.lightbarBlue = 20;
        lightbar.handle(feedback);
        assert(waitForWrites(lightbar, 2));
        assert((lightbarColor(*transport, lightbar) ==
                std::array<std::uint8_t, 3>{200, 10, 20}));
        assert(lightbar.stats().writes == 2);
        assert(lightbar.stats().updates == 1);

        // Black feedback returns to the per-game fallback.
        DualSenseFeedback blackForFallback{};
        blackForFallback.hasLightbar = true;
        lightbar.handle(blackForFallback);
        assert(waitForWrites(lightbar, 3));
        assert(lightbarColor(*transport, lightbar) == blue);
        assert(lightbar.stats().writes == 3);
        assert(lightbar.stats().updates == 2);

        // Changing the live active game color applies to the fallback without
        // a restart (the fallback is currently displayed).
        state.write(livePolicyState(false, "112233", true, "00FF00"));
        assert(waitForWrites(lightbar, 4));
        assert(lightbarColor(*transport, lightbar) == green);
        assert(lightbar.stats().writes == 4);
        assert(lightbar.stats().livePolicyUpdates == 2);
        assert(lightbar.stats().originalRestores == 0);

        // Removing the active color and ending the game restores the original
        // backup while the bridge worker keeps running.
        state.write(livePolicyState(false, "112233", false, nullptr));
        assert(waitUntil(
            [&] { return lightbar.stats().originalRestores >= 1; }, kLiveWait));
        (void)lightbar.stats();
        assert(lightbarColor(*transport, lightbar) == backupColor);
        assert(transport->rgbConfig() == expectedBackup);
        assert(!lightbar.failed());
        const auto writesAfterRestore = lightbar.stats().writes;
        assert(writesAfterRestore == 4);
        // No stale target is rewritten after the original lighting restore.
        std::this_thread::sleep_for(std::chrono::milliseconds(700));
        assert(lightbar.stats().writes == writesAfterRestore);
        assert(lightbarColor(*transport, lightbar) == backupColor);

        // Enabling the live default after the restore writes it normally.
        state.write(livePolicyState(true, "112233", false, nullptr));
        assert(waitForWrites(lightbar, writesAfterRestore + 1));
        assert(lightbarColor(*transport, lightbar) == defaultColor);
        const auto writesAfterDefault = lightbar.stats().writes;
        assert(writesAfterDefault == writesAfterRestore + 1);
        assert(lightbar.stats().originalRestores == 1);

        // Changing the live default color applies, and the default remains
        // the fallback for black feedback while non-black feedback shows the
        // game color.
        state.write(livePolicyState(true, "778899", false, nullptr));
        assert(waitForWrites(lightbar, writesAfterDefault + 1));
        const auto writesAfterDefaultChange = lightbar.stats().writes;
        assert(writesAfterDefaultChange == writesAfterDefault + 1);
        assert(lightbarColor(*transport, lightbar) == changedDefault);
        DualSenseFeedback nonBlackFeedback{};
        nonBlackFeedback.hasLightbar = true;
        nonBlackFeedback.lightbarRed = liveFeedback[0];
        nonBlackFeedback.lightbarGreen = liveFeedback[1];
        nonBlackFeedback.lightbarBlue = liveFeedback[2];
        lightbar.handle(nonBlackFeedback);
        assert(waitForWrites(lightbar, writesAfterDefaultChange + 1));
        assert(lightbarColor(*transport, lightbar) == liveFeedback);
        DualSenseFeedback blackFeedback{};
        blackFeedback.hasLightbar = true;
        lightbar.handle(blackFeedback);
        assert(waitForWrites(lightbar, writesAfterDefaultChange + 2));
        assert(lightbarColor(*transport, lightbar) == changedDefault);
        const auto steadyWrites = lightbar.stats().writes;
        assert(steadyWrites == writesAfterDefaultChange + 2);
        assert(lightbar.stats().originalRestores == 1);

        // A malformed/partial snapshot must not clear the policy in effect.
        state.write("version=1\ndefaultEnabled=1\ndefault=112233\n"
                    "gameRunning=0\nactiveGameColor=ZZZZZZ\n");
        const auto updatesBeforeInvalid =
            lightbar.stats().livePolicyUpdates;
        std::this_thread::sleep_for(std::chrono::milliseconds(700));
        assert(lightbarColor(*transport, lightbar) == changedDefault);
        assert(lightbar.stats().writes == steadyWrites);
        assert(lightbar.stats().livePolicyUpdates == updatesBeforeInvalid);
        assert(lightbar.stats().originalRestores == 1);

        // A transiently missing file keeps the last known policy too.
        std::error_code removeError;
        std::filesystem::remove(state.path(), removeError);
        std::this_thread::sleep_for(std::chrono::milliseconds(700));
        assert(lightbarColor(*transport, lightbar) == changedDefault);
        assert(lightbar.stats().writes == steadyWrites);
        assert(lightbar.stats().originalRestores == 1);

        // Disabling the default again restores the original lighting.
        state.write(livePolicyState(false, "112233", false, nullptr));
        assert(waitUntil(
            [&] { return lightbar.stats().originalRestores >= 2; }, kLiveWait));
        (void)lightbar.stats();
        assert(transport->rgbConfig() == expectedBackup);
        assert(!lightbar.failed());

        lightbar.restore();
        assert(!lightbar.failed());
        assert(transport->rgbConfig() == expectedBackup);
    }

    {
        // gameRunning 1 -> 0 without any per-game/default override restores
        // the original lighting even after feedback-only color writes.
        LiveStateFile state;
        state.write(livePolicyState(false, "112233", true, nullptr));
        auto* transport = new FakeTransport();
        asb::flydigi::Apex5Device device{asb::flydigi::TransportPtr(transport)};
        std::string error;
        assert(device.verifyIdentity(error));
        LightbarBridge lightbar(device, 0, 100, std::nullopt, std::nullopt, true,
                                state.path());
        assert(!lightbar.failed());
        assert(lightbar.stats().writes == 0);

        DualSenseFeedback feedback{};
        feedback.hasLightbar = true;
        feedback.lightbarRed = feedbackColor[0];
        feedback.lightbarGreen = feedbackColor[1];
        feedback.lightbarBlue = feedbackColor[2];
        lightbar.handle(feedback);
        assert(waitForWrites(lightbar, 1));
        assert(lightbarColor(*transport, lightbar) == feedbackColor);
        assert(lightbar.stats().originalRestores == 0);

        state.write(livePolicyState(false, "112233", false, nullptr));
        assert(waitUntil(
            [&] { return lightbar.stats().originalRestores >= 1; }, kLiveWait));
        (void)lightbar.stats();
        assert(lightbarColor(*transport, lightbar) == backupColor);
        assert(transport->rgbConfig() == expectedBackup);
        assert(lightbar.stats().writes == 1);
        assert(!lightbar.failed());

        lightbar.restore();
        assert(!lightbar.failed());
        assert(transport->rgbConfig() == expectedBackup);
    }

    {
        // A controller-test restore request clears temporary RGB feedback
        // while idle: with no configured fallback it restores the original
        // Space Station lighting; with a default it returns to that default.
        LiveStateFile state;
        state.write(livePolicyState(false, "112233", false, nullptr));
        auto* transport = new FakeTransport();
        asb::flydigi::Apex5Device device{asb::flydigi::TransportPtr(transport)};
        std::string error;
        assert(device.verifyIdentity(error));
        LightbarBridge lightbar(device, 0, 100, std::nullopt, std::nullopt, true,
                                state.path());
        assert(!lightbar.failed());
        assert(lightbar.stats().writes == 0);

        DualSenseFeedback testBlue{};
        testBlue.hasLightbar = true;
        testBlue.lightbarRed = 0;
        testBlue.lightbarGreen = 55;
        testBlue.lightbarBlue = 145;
        lightbar.handle(testBlue);
        assert(waitForWrites(lightbar, 1));
        assert((lightbarColor(*transport, lightbar) ==
                std::array<std::uint8_t, 3>{0, 55, 145}));
        state.writeRestoreRequest("controller-test-1");
        assert(waitUntil(
            [&] { return lightbar.stats().originalRestores >= 1; }, kLiveWait));
        (void)lightbar.stats();
        assert(transport->rgbConfig() == expectedBackup);
        assert(lightbar.stats().writes == 1);
        assert(!std::filesystem::exists(state.restoreRequestPath()));

        state.write(livePolicyState(true, "112233", false, nullptr));
        assert(waitForWrites(lightbar, 2));
        assert(lightbarColor(*transport, lightbar) == defaultColor);
        lightbar.handle(testBlue);
        assert(waitForWrites(lightbar, 3));
        assert((lightbarColor(*transport, lightbar) ==
                std::array<std::uint8_t, 3>{0, 55, 145}));
        state.writeRestoreRequest("controller-test-2");
        assert(waitForWrites(lightbar, 4));
        assert(lightbarColor(*transport, lightbar) == defaultColor);
        assert(lightbar.stats().originalRestores == 1);

        lightbar.restore();
        assert(!lightbar.failed());
        assert(transport->rgbConfig() == expectedBackup);
    }

    {
        // The Lightbar brightness slider is live for the running bridge too:
        // it re-renders the default/per-game fallback and the current game
        // feedback with the new brightness.
        LiveStateFile state;
        state.write(livePolicyState(true, "112233", false, nullptr, 40, 100));
        auto* transport = new FakeTransport();
        asb::flydigi::Apex5Device device{asb::flydigi::TransportPtr(transport)};
        std::string error;
        assert(device.verifyIdentity(error));
        LightbarBridge lightbar(device, 0, 100, std::nullopt, std::nullopt, true,
                                state.path());
        assert(!lightbar.failed());
        assert(waitForWrites(lightbar, 1));
        assert(transport->rgbConfig()[asb::flydigi::kRgbBrightnessOffset] == 40);
        assert(lightbarColor(*transport, lightbar) == defaultColor);

        state.write(livePolicyState(true, "112233", false, nullptr, 70, 100));
        assert(waitForWrites(lightbar, 2));
        assert(transport->rgbConfig()[asb::flydigi::kRgbBrightnessOffset] == 70);
        assert(lightbarColor(*transport, lightbar) == defaultColor);

        DualSenseFeedback feedback{};
        feedback.hasLightbar = true;
        feedback.lightbarRed = 0xAA;
        feedback.lightbarGreen = 0xBB;
        feedback.lightbarBlue = 0xCC;
        lightbar.handle(feedback);
        assert(waitForWrites(lightbar, 3));
        assert(lightbarColor(*transport, lightbar) == liveFeedback);
        assert(transport->rgbConfig()[asb::flydigi::kRgbBrightnessOffset] == 70);

        state.write(livePolicyState(true, "112233", false, nullptr, 30, 100));
        assert(waitForWrites(lightbar, 4));
        assert(lightbarColor(*transport, lightbar) == liveFeedback);
        assert(transport->rgbConfig()[asb::flydigi::kRgbBrightnessOffset] == 30);

        lightbar.restore();
        assert(!lightbar.failed());
        assert(transport->rgbConfig() == expectedBackup);
    }
}

void testApex5GameGradient() {
    using namespace asb::dualsense;
    using namespace std::chrono_literals;
    auto* transport = new FakeTransport();
    asb::flydigi::Apex5Device device{asb::flydigi::TransportPtr(transport)};
    std::string error;
    assert(device.verifyIdentity(error));
    const auto original = transport->rgbConfig();
    LightbarBridge lightbar(device, 0, 15);
    auto send = [&](LightbarColor color) {
        DualSenseFeedback feedback{};
        feedback.hasLightbar = true;
        feedback.lightbarRed = color.red;
        feedback.lightbarGreen = color.green;
        feedback.lightbarBlue = color.blue;
        lightbar.handle(feedback);
    };
    const LightbarColor red{255, 0, 0}, blue{0, 0, 255}, green{0, 255, 0};
    send(red);
    assert(waitForLightbarWrites(lightbar, 1));
    send(blue);
    std::this_thread::sleep_for(600ms);
    assert(lightbar.stats().writes == 1);
    send(red);
    assert(waitForLightbarWrites(lightbar, 2));
    const auto config = transport->rgbConfig();
    assert(config[2] == 0 && config[3] == 0 && config[4] == 7);
    assert(config[5] == 2 && config[6] == 15 && config[7] == 12 && config[8] == 3);
    constexpr std::array<std::uint8_t, 10> expectedRed{
        255, 128, 0, 0, 0, 0, 0, 128, 255, 128};
    constexpr std::array<std::uint8_t, 10> expectedBlue{
        0, 0, 0, 128, 255, 128, 0, 0, 0, 0};
    for (std::size_t frame = 0; frame < 10; ++frame) {
        for (std::size_t led = 0; led < 12; ++led) {
            const auto offset = 20 + frame * 36 + led * 3;
            assert(config[offset] == expectedRed[frame]);
            assert(config[offset + 1] == 0);
            assert(config[offset + 2] == expectedBlue[frame]);
        }
    }
    for (int i = 0; i < 6; ++i) {
        send(i % 2 ? red : blue);
        std::this_thread::sleep_for(450ms);
        assert(lightbar.stats().writes == 2);
    }
    // A competing write during an active gradient must be detected and
    // repaired exactly once without interrupting the color-cycle detector.
    transport->overwriteRgbConfigExternally(original);
    for (int i = 0; i < 10 && lightbar.stats().writes == 2; ++i) {
        send(i % 2 ? red : blue);
        std::this_thread::sleep_for(400ms);
    }
    assert(lightbar.stats().writes == 3);
    assert(lightbar.stats().driftRestores == 1);
    assert(transport->rgbConfig() == config);
    send(green);
    assert(waitForLightbarWrites(lightbar, 4));
    assert((lightbarColor(*transport, lightbar) == std::array<std::uint8_t, 3>{0, 255, 0}));
    lightbar.restore();
    assert(!lightbar.failed() && transport->rgbConfig() == original);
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
    testLightbarColorPolicy();
    testLightbarLivePolicy();
    testApex5GameGradient();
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
        // The Tray brightness slider (100 here) is the actual LED brightness;
        // the Space Station value (70) is still read and reported.
        assert(lightbar.storedBrightness() == 70);
        assert(lightbar.maxBrightness() == 100);
        assert(lightbar.brightness() == 100);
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
        assert(writtenConfig[asb::flydigi::kRgbBrightnessOffset] == 100);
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
        assert(lightbarStats.writes >= 2);
        assert(lightbarStats.writes <= 3);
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
        // The slider value is written as the actual brightness; 255 is clamped
        // to 100. Restore always puts the original Space Station configuration
        // (including its 70% brightness) back.
        const auto expectedBackup =
            asb::flydigi::buildStaticRgbPayload(32, 48, 64, 70);
        for (const auto& [limit, expected] :
             std::initializer_list<std::pair<std::uint8_t, std::uint8_t>>{
                 {40, 40}, {100, 100}, {0, 0}, {255, 100}}) {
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

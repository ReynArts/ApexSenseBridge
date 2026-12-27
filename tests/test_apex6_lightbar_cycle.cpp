#ifdef NDEBUG
#undef NDEBUG
#endif

#include "dualsense/LightbarBridge.h"
#include "flydigi/Apex6Lighting.h"

#include <algorithm>
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <thread>

namespace {
using namespace asb::dualsense;
using namespace asb::flydigi::apex6;
using namespace std::chrono_literals;
using Bytes = std::vector<std::uint8_t>;

constexpr LightbarColor a{200, 8, 31}, b{4, 25, 242}, c{15, 221, 88};

void testDetection() {
    LightbarCycle cycle;
    const LightbarCycle::Clock::time_point start{};
    cycle.observe(a, start);
    cycle.observe(b, start + 900ms);
    assert(!cycle.palette() && cycle.solidTarget(b) == a);
    cycle.observe(b, start + 1800ms);
    assert(cycle.deadline() == start + 2900ms);
    cycle.observe(a, start + 2s);
    cycle.observe(a, start + 2100ms);
    const LightbarPalette pair{a, b};
    assert(cycle.palette() == pair);
    cycle.observe({5, 23, 242}, start + 3s);
    assert(cycle.palette() == pair);
    for (int i = 4; i < 64; ++i) {
        cycle.observe(pair[i % 2], start + std::chrono::seconds(i));
        assert(cycle.palette() == pair);
    }
    cycle.observe(b, start + 64999ms);
    assert(cycle.deadline() == start + 65s);
    cycle.expire(start + 65s);
    assert(!cycle.palette());
    for (int i = 0; i < 8; ++i) {
        cycle.observe(pair[i % 2], start + 66s + i * 2100ms);
        assert(!cycle.palette());
    }
    auto now = start + 90s;
    for (auto color : {a, b, c, a, b, c}) {
        cycle.observe(color, now += 1s);
        assert(!cycle.palette());
    }
    cycle.reset();
    cycle.observe(a, now += 1s);
    cycle.observe(b, now += 1s);
    cycle.observe(a, now += 1s);
    cycle.observe(b, now += 1s);
    assert(cycle.palette() == pair);
    cycle.observe(c, now += 1s);
    assert(!cycle.palette() && cycle.solidTarget(c) == c);
    cycle.observe(b, now += 1s);
    cycle.observe(c, now += 1s);
    assert(cycle.palette());
    cycle.observe({}, now += 1s);
    assert(!cycle.palette());
}

// Emulate the Apex 6 Pro lighting block and count actual commit commands.
class Pad final : public asb::platform::HidTransport {
public:
    Pad() {
        info_.vendorId = kVendorId;
        info_.productId = kProductId;
        info_.usagePage = kUsagePage;
        info_.inputReportLength = info_.outputReportLength = kReportSize;
    }
    bool isOpen() const noexcept override { return true; }
    const asb::HidDeviceInfo& info() const noexcept override { return info_; }

    bool writeOutputReport(std::span<const std::uint8_t> req, std::string&) override {
        assert(req.size() == kReportSize);
        Report reply{};
        reply[1] = kMagic0;
        reply[2] = kMagic1;
        reply[3] = req[3];
        reply[4] = req[5];
        reply[6] = kRamLighting;
        if (req[3] == kCmdGetInfo) {
            reply[4] = 1;
            reply[6] = kDeviceType;
            reply[30] = 0x9F;
        } else if (req[3] == kCmdRamRead) {
            assert(req[6] == kRamLighting);
            reply[8] = static_cast<std::uint8_t>(ram.size());
            if (req[5] == 1) {
                const auto crc = crc32(ram);
                for (int i = 0; i < 4; ++i) reply[10+i] = static_cast<std::uint8_t>(crc >> (8*i));
            } else {
                const auto offset = req[7] * kRamChunkSize;
                reply[10] = req[7];
                reply[11] = static_cast<std::uint8_t>((std::min)(ram.size() - offset, kRamChunkSize));
                std::copy_n(ram.begin() + offset, reply[11], reply.begin() + 12);
            }
        } else {
            assert(req[3] == kCmdRamWrite);
            if (req[5] == 0) {
                assert(req[6] == kRamLighting);
                staged.clear();
            } else if (req[5] == 1) {
                assert(req[6] == staged.size());
                staged.insert(staged.end(), req.begin() + 9, req.begin() + 9 + req[8]);
            } else {
                assert(req[5] == 2 && req[6] == staged.size());
                assert(parseLightingRam(staged));
                ram = staged;
                commits.push_back(ram);
                std::copy_n(req.begin() + 6, 6, reply.begin() + 8);
            }
        }
        reply[32] = checksum(std::span(reply).subspan(1));
        pending = reply;
        return true;
    }

    asb::platform::HidReadStatus readInputReport(std::span<std::uint8_t> out,
            std::chrono::milliseconds, std::size_t& size, std::string&) override {
        if (!pending) return asb::platform::HidReadStatus::Timeout;
        std::copy(pending->begin(), pending->end(), out.begin());
        size = pending->size();
        pending.reset();
        return asb::platform::HidReadStatus::Data;
    }
    Bytes ram = buildSolidLightingRam(1, 2, 3, 10, true);
    std::vector<Bytes> commits;
private:
    asb::HidDeviceInfo info_{};
    std::optional<Report> pending;
    Bytes staged;
};

void testBridge() {
    // Keep the mock device away from real crash-recovery files.
    const auto root = std::filesystem::temp_directory_path() /
        ("asb-cycle-" + std::to_string(LightbarCycle::Clock::now().time_since_epoch().count()));
    assert(std::filesystem::create_directory(root));
#ifdef _WIN32
    assert(_putenv_s("LOCALAPPDATA", root.string().c_str()) == 0);
#else
    assert(setenv("HOME", root.c_str(), 1) == 0);
#endif
    auto* pad = new Pad;
    const auto original = pad->ram;
    asb::flydigi::Apex5Device device{asb::flydigi::TransportPtr(pad)};
    std::string error;
    assert(device.verifyIdentity(error));
    LightbarBridge bridge(device, 0, 42, b);
    const auto send = [&](LightbarColor color) {
        DualSenseFeedback feedback{};
        feedback.hasLightbar = true;
        feedback.lightbarRed = color.red;
        feedback.lightbarGreen = color.green;
        feedback.lightbarBlue = color.blue;
        bridge.handle(feedback);
    };
    const auto waitFor = [&](unsigned count) {
        const auto limit = LightbarCycle::Clock::now() + 4s;
        while (bridge.stats().writes < count && !bridge.failed() &&
               LightbarCycle::Clock::now() < limit) std::this_thread::sleep_for(10ms);
        assert(!bridge.failed() && bridge.stats().writes == count);
    };
    waitFor(1);
    send(a); waitFor(2);
    send(b);
    std::this_thread::sleep_for(1s);
    assert(bridge.stats().writes == 2); // No solid B before the gradient.
    send(a); waitFor(3);
    send(b);
    for (int i = 0; i < 6; ++i) {
        send(i % 2 ? b : a);
        std::this_thread::sleep_for(400ms);
        assert(bridge.stats().writes == 3);
    }
    waitFor(4); // Timeout without any new input.
    send(a); waitFor(5);
    send(b);
    std::this_thread::sleep_for(1s);
    assert(bridge.stats().writes == 5);
    waitFor(6); // An isolated A -> B eventually shows B, even without live polling.
    // Start from the already displayed fallback so scheduling cannot
    // introduce another solid write between the simulated game reports.
    send(b); send(a); send(b); waitFor(7);
    send({}); // Fallback equals the last game color, but must stop the effect.
    waitFor(8);
    send(b); send(a); send(b); waitFor(9);
    send(c); waitFor(10);
    bridge.restore();
    const auto gradient = buildFadeThroughBlackLightingRam({200,8,31}, {4,25,242}, 42, 100, true);
    const auto solidB = buildSolidLightingRam(b.red, b.green, b.blue, 42, true);
    assert(pad->commits.size() == 11);
    assert(pad->commits[2] == gradient);
    const auto reversed = buildFadeThroughBlackLightingRam({4,25,242}, {200,8,31}, 42, 100, true);
    for (auto i : {6, 8}) assert(pad->commits[i] == reversed);
    for (auto i : {0, 3, 5, 7}) assert(pad->commits[i] == solidB);
    assert(pad->commits[9] == buildSolidLightingRam(c.red, c.green, c.blue, 42, true));
    assert(pad->ram == original && !bridge.failed());
    std::filesystem::remove_all(root);
}
} // namespace

int main() {
    testDetection();
    testBridge();
}

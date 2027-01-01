#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace asb::flydigi {

// Flydigi Charging Dock 2 Pro ("Flydigi CD2", USB 37D7:6001): 162 RGB LEDs in
// 16 rows (14, 15, 16, ... 3), row-major from the top of the triangle.
inline constexpr int kChargingDockLedCount = 162;
inline constexpr int kChargingDockRowCount = 16;
inline constexpr std::array<int, kChargingDockRowCount> kChargingDockRowLengths{
    14, 15, 16, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3,
};
inline constexpr std::uint8_t kChargingDockProfileBrightness = 60;

// While the wireless controller is charging on the dock and Space Station's
// battery display is enabled, the dock plays its own charging animation. The
// profile sync must leave the LEDs alone during that time so a profile digit
// never flashes over the charging animation. A wired controller may report
// "charging/full" simply because it is connected by cable; that must not pause
// the dock.
[[nodiscard]] inline constexpr bool shouldPauseDockSyncForCharging(
    bool controllerWired, bool controllerCharging) noexcept {
    return !controllerWired && controllerCharging;
}

using ChargingDockRgb = std::array<std::uint8_t, kChargingDockLedCount * 3>;

// One large profile digit (1..4) rendered into the dock's LED layout, row-major.
[[nodiscard]] ChargingDockRgb renderChargingDockProfileDigit(int digit) noexcept;

// The default fifth-profile ("Off" / "Выкл") artwork: an amber-to-red power
// symbol. Shown by the dock sync when the gamepad is off (or absent), and used
// as the default frame of the fifth standard preset.
[[nodiscard]] ChargingDockRgb renderChargingDockOffFrame() noexcept;

// Custom one-frame lighting blob: frame count, period, brightness, mode (3 =
// Custom), direction, palette size followed by 162 RGB triples.
[[nodiscard]] std::vector<std::uint8_t> buildChargingDockLightingBlob(
    const ChargingDockRgb& rgb,
    std::uint8_t brightness = kChargingDockProfileBrightness,
    std::uint8_t period = 1);

// Multi-frame custom animation blob (1..255 frames, each 162 RGB triples).
[[nodiscard]] std::vector<std::uint8_t> buildChargingDockLightingBlob(
    const std::vector<ChargingDockRgb>& frames,
    std::uint8_t brightness = kChargingDockProfileBrightness,
    std::uint8_t period = 1);

// CD2 firmware can acknowledge command 0x61 with no payload (length 2,
// sometimes padded before the checksum) or with one zero status byte.
inline bool dockUploadStartAccepted(std::span<const std::uint8_t> reply) noexcept {
    if (reply.size() < 5 || reply[0] != 0x5A || reply[1] != 0xA5 || reply[2] != 0x61)
        return false;
    if (reply[3] == 2)
        return reply[4] == 0x63 || (reply.size() >= 6 && reply[4] == 0 && reply[5] == 0x63);
    return reply.size() >= 6 && reply[3] == 3 && reply[4] == 0 && reply[5] == 0x64;
}

struct DockLightingTransport {
    using UploadProgress = std::function<void(int)>;
    virtual ~DockLightingTransport() = default;
    virtual bool query(std::uint8_t command, std::vector<std::uint8_t>& payload,
                       std::string& error) = 0;
    virtual bool uploadLighting(const std::vector<std::uint8_t>& blob, std::string& error,
                                const UploadProgress& progress = {}) = 0;
};

// Direct vendor-HID transport for the CD2 dock. The dock exposes a single HID
// interface with 64-byte reports and no report IDs; packets use the Flydigi
// 5A A5 framing. The handle is opened shared so Space Station may keep the dock
// open at the same time.
class ChargingDock : public DockLightingTransport {
public:
    ChargingDock();
    ~ChargingDock() override;
    ChargingDock(ChargingDock&&) noexcept;
    ChargingDock& operator=(ChargingDock&&) noexcept;
    ChargingDock(const ChargingDock&) = delete;
    ChargingDock& operator=(const ChargingDock&) = delete;

    [[nodiscard]] bool open(std::string& error);
    void close() noexcept;
    [[nodiscard]] bool isOpen() const noexcept;

    [[nodiscard]] bool uploadProfileSlot(int slot, std::string& error);
    [[nodiscard]] bool uploadRgb(const ChargingDockRgb& rgb,
                                 std::uint8_t brightness,
                                 std::string& error);
    // Uploads an animation. The dock plays the frames in a loop; period is the
    // frame interval in 20 ms units (1 = 20 ms, 5 = 100 ms, max 255).
    [[nodiscard]] bool uploadFrames(const std::vector<ChargingDockRgb>& frames,
                                    std::uint8_t brightness,
                                    std::uint8_t period,
                                    std::string& error);
    // CD2 queries 1 (device details), 4 (UID) and 20 (lighting configuration).
    [[nodiscard]] bool query(std::uint8_t command, std::vector<std::uint8_t>& payload,
                             std::string& error) override;
    [[nodiscard]] bool uploadLighting(const std::vector<std::uint8_t>& blob,
                                      std::string& error,
                                      const UploadProgress& progress = {}) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace asb::flydigi

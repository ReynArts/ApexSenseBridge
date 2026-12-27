#pragma once

#include "dualsense/DualSenseFeedback.h"
#include "dualsense/LightbarCycle.h"
#include "flydigi/Apex5Device.h"

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace asb::dualsense {

struct LightbarBridgeStats {
    std::uint64_t updates = 0;
    std::uint64_t writes = 0;
    std::uint64_t deduplicated = 0;
    std::uint64_t driftRestores = 0;
    std::uint64_t originalRestores = 0;
    std::uint64_t livePolicyUpdates = 0;
    std::uint64_t writeFailures = 0;
    std::uint64_t lastWriteMilliseconds = 0;
    std::uint64_t maximumWriteMilliseconds = 0;
};

// A snapshot of the Tray-written live state file. defaultEnabled/default
// control the fallback default; gameRunning/activeGameColor describe the
// currently running game's per-game override.
struct LightbarLiveState {
    bool defaultEnabled = false;
    std::optional<LightbarColor> defaultColor;
    bool gameRunning = false;
    std::optional<LightbarColor> activeGameColor;
    std::optional<std::uint8_t> apex5Brightness;
    std::optional<std::uint8_t> apex6Brightness;

    bool operator==(const LightbarLiveState&) const noexcept = default;
};

class LightbarBridge {
public:
    // Actual LED brightness written with every color. The brightness saved in
    // the controller profile (Flydigi Space Station) is still read and reported
    // (storedBrightness) but no longer caps the Tray slider.
    //
    // gameColor is the per-game fallback: it overrides defaultColor for that
    // game and is written immediately. With syncGameColors=true, non-black game
    // feedback drives the lightbar and black/missing feedback returns to the
    // fallback; syncGameColors=false keeps the configured color static.
    // liveStateFile, when present, is polled while the bridge runs so live
    // default/per-game policy changes apply (and the original Space Station
    // lighting is restored when a static override ends).
    explicit LightbarBridge(flydigi::Apex5Device& device, std::uint8_t slot = 0,
                            std::uint8_t maxBrightnessPercent = 100,
                            std::optional<LightbarColor> gameColor = std::nullopt,
                            std::optional<LightbarColor> defaultColor = std::nullopt,
                            bool syncGameColors = true,
                            std::filesystem::path liveStateFile = {});
    ~LightbarBridge();

    LightbarBridge(const LightbarBridge&) = delete;
    LightbarBridge& operator=(const LightbarBridge&) = delete;

    // Apex 6 Pro stored lighting writes per bridge session. Dynamic game
    // lightbar effects (police red/blue etc.) need far more than the old 300.
    static constexpr std::uint64_t Apex6StoredWriteLimit = 20000;

    void handle(const DualSenseFeedback& feedback);
    // Forces the running worker to write a solid color, even when it equals
    // the current target. Used by the idle helper.
    void setSolidColor(std::uint8_t red, std::uint8_t green, std::uint8_t blue);
    void restore();
    void suspend();
    bool resume();

    [[nodiscard]] bool failed() const noexcept;
    [[nodiscard]] std::string error() const;
    [[nodiscard]] LightbarBridgeStats stats() const noexcept;
    [[nodiscard]] std::uint8_t brightness() const noexcept;
    [[nodiscard]] std::uint8_t storedBrightness() const noexcept;
    [[nodiscard]] std::uint8_t maxBrightness() const noexcept;

private:
    void workerLoop() noexcept;
    void applyInitialColorTarget();
    bool initializeApex6(std::string& error);
    bool writeApex6Color(std::uint8_t r, std::uint8_t g, std::uint8_t b,
                         const std::optional<LightbarPalette>& palette,
                         std::string& error);
    void restoreApex6();
    [[nodiscard]] static std::filesystem::path apex6BackupPath();
    bool writeApex5Color(std::uint8_t r, std::uint8_t g, std::uint8_t b,
                         const std::optional<LightbarPalette>& palette,
                         std::string& error);
    bool needsWriteLocked() const noexcept;
    bool targetDrifted(std::uint8_t r, std::uint8_t g, std::uint8_t b);
    void refreshEffectiveColorsFromLive();
    bool applyLiveStateLocked(const LightbarLiveState& state,
                              bool& restoreOriginal);
    bool restoreOriginalLighting(std::string& error);
    bool reapplyPolicyAfterTestLocked();
    void recordFailure(std::string error) noexcept;

    flydigi::Apex5Device& device_;
    std::uint8_t slot_ = 0;
    std::uint8_t maxBrightness_ = 100;
    std::optional<LightbarColor> gameColor_;
    std::optional<LightbarColor> defaultColor_;
    bool syncGameColors_ = true;
    std::filesystem::path liveStateFile_;
    std::filesystem::path restoreRequestFile_;
    std::string lastRestoreRequestToken_;
    std::optional<LightbarColor> startupGameColor_;
    std::optional<LightbarColor> startupDefaultColor_;
    LightbarLiveState liveState_;
    bool liveStateSeen_ = false;
    // Static targets (default fallback / per-game override / idle color) are
    // protected against unrelated lighting writes such as Flydigi Space
    // Station turning the lightbar off during a session. Worker thread only.
    bool protectTarget_ = false;
    std::uint8_t storedBrightness_ = 100;

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::thread worker_;
    std::atomic_bool running_{false};

    std::array<std::uint8_t, flydigi::kRgbConfigSize> backupConfig_{};
    std::array<std::uint8_t, flydigi::kRgbConfigSize> workingConfig_{};
    bool hasBackup_ = false;
    bool restored_ = false;

    bool apex6_ = false;
    bool apex6Dirty_ = false;
    bool apex6Vibration_ = false;
    bool detectCycles_ = false;
    LightbarCycle cycle_;
    std::optional<LightbarPalette> writtenPalette_;
    std::vector<std::uint8_t> apex6Backup_;
    std::vector<std::uint8_t> apex6WrittenRam_;
    std::filesystem::path apex6BackupFile_;

    bool hasTarget_ = false;
    std::uint8_t targetRed_ = 0;
    std::uint8_t targetGreen_ = 0;
    std::uint8_t targetBlue_ = 0;

    bool hasWritten_ = false;
    std::uint64_t writeRequests_ = 0;
    std::uint64_t acknowledgedWriteRequests_ = 0;
    std::uint64_t lastWriteMilliseconds_ = 0;
    std::uint64_t maximumWriteMilliseconds_ = 0;
    std::uint8_t writtenRed_ = 0;
    std::uint8_t writtenGreen_ = 0;
    std::uint8_t writtenBlue_ = 0;

    std::atomic_bool failed_{false};
    mutable std::mutex errorMutex_;
    std::string error_;

    std::atomic_uint64_t updates_{0};
    std::atomic_uint64_t writes_{0};
    std::atomic_uint64_t deduplicated_{0};
    std::atomic_uint64_t driftRestores_{0};
    std::atomic_uint64_t originalRestores_{0};
    std::atomic_uint64_t livePolicyUpdates_{0};
    std::atomic_uint64_t writeFailures_{0};
};

} // namespace asb::dualsense

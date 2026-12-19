#pragma once

#include "flydigi/ChargingDock.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace asb::flydigi {

inline constexpr std::size_t kDockPresetStandardCount = 4;
inline constexpr std::size_t kDockPresetMaxCount = 64;
inline constexpr std::size_t kDockPresetMaxFrames = 64;

struct DockPreset {
    std::string name;
    std::uint8_t brightness = kChargingDockProfileBrightness;
    std::uint16_t frameDelayMs = 100;
    std::vector<ChargingDockRgb> frames;
};

struct DockPresets {
    std::vector<DockPreset> presets;
    // Each entry is a preset index (0..presets.size()-1) or 0xFF when the
    // profile slot has no dock preset assigned.
    std::array<std::uint8_t, 4> slotMap{0, 1, 2, 3};
    bool fromFile = false;

    [[nodiscard]] bool valid() const noexcept {
        if (presets.size() < kDockPresetStandardCount ||
            presets.size() > kDockPresetMaxCount) {
            return false;
        }
        for (const auto& preset : presets) {
            if (preset.frames.empty() || preset.frames.size() > kDockPresetMaxFrames) {
                return false;
            }
        }
        return true;
    }
};

// %LOCALAPPDATA%\ApexSenseBridge\dock_presets.bin (empty when unavailable).
[[nodiscard]] std::filesystem::path defaultDockPresetsPath();

// Four standard presets: profile digits 1..4 on a dark background, brightness
// 60, 100 ms static frames. Used when the preset file is missing or invalid.
[[nodiscard]] DockPresets defaultDockPresets();

// Reads the shared binary written by the Tray preset editor. A missing or
// malformed file falls back to defaultDockPresets().
[[nodiscard]] DockPresets loadDockPresets(
    const std::filesystem::path& path = {});

// Cheap change detector: file size and modification time, or "defaults".
[[nodiscard]] std::string dockPresetsSignature(
    const std::filesystem::path& path = {});

// 1-based profile slot -> preset index (0-based), or -1 when unassigned.
[[nodiscard]] int dockPresetForSlot(const DockPresets& presets, int slot) noexcept;

// Frame delay in milliseconds -> dock period in 20 ms units (1..255).
[[nodiscard]] std::uint8_t dockPresetPeriod(std::uint16_t frameDelayMs) noexcept;

} // namespace asb::flydigi

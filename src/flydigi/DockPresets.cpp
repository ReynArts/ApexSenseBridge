#include "flydigi/DockPresets.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <system_error>
#include <utility>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace asb::flydigi {

namespace {

constexpr char kDockPresetMagic[8] = {'A', 'S', 'B', 'D', 'P', 'R', '0', '1'};
constexpr std::uint8_t kDockPresetVersion = 2;
constexpr std::uint8_t kDockPresetLegacyVersion = 1;
constexpr std::size_t kDockPresetLegacySlotCount = 4;
constexpr std::size_t kDockPresetFrameBytes = kChargingDockLedCount * 3;
constexpr std::size_t kDockPresetMaxNameBytes = 63;
constexpr std::size_t kDockPresetMaxFileBytes = 8 * 1024 * 1024;

bool readFile(const std::filesystem::path& path, std::vector<std::uint8_t>& bytes) {
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    if (error || size > kDockPresetMaxFileBytes) return false;
    std::ifstream input(path, std::ios::binary);
    if (!input) return false;
    bytes.resize(static_cast<std::size_t>(size));
    if (size != 0) {
        input.read(reinterpret_cast<char*>(bytes.data()),
                   static_cast<std::streamsize>(bytes.size()));
        if (!input || static_cast<std::size_t>(input.gcount()) != bytes.size()) {
            return false;
        }
    }
    return true;
}

} // namespace

std::filesystem::path defaultDockPresetsPath() {
#ifdef _WIN32
    wchar_t localAppData[32768]{};
    const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData, 32768);
    if (length == 0 || length >= 32768) return {};
    return std::filesystem::path(localAppData) / L"ApexSenseBridge" /
           L"dock_presets.bin";
#else
    return {};
#endif
}

DockPresets defaultDockPresets() {
    DockPresets presets;
    presets.presets.reserve(kDockPresetStandardCount);
    for (int slot = 1; slot <= 4; ++slot) {
        DockPreset preset;
        preset.name = "Preset " + std::to_string(slot);
        preset.brightness = kChargingDockProfileBrightness;
        preset.frameDelayMs = 100;
        preset.frames.push_back(renderChargingDockProfileDigit(slot));
        presets.presets.push_back(std::move(preset));
    }
    DockPreset off;
    off.name = "Off";
    off.brightness = kChargingDockProfileBrightness;
    off.frameDelayMs = 100;
    off.frames.push_back(renderChargingDockOffFrame());
    presets.presets.push_back(std::move(off));
    presets.slotMap = {0, 1, 2, 3, 4};
    presets.fromFile = false;
    return presets;
}

DockPresets loadDockPresets(const std::filesystem::path& path) {
    const auto resolved = path.empty() ? defaultDockPresetsPath() : path;
    if (resolved.empty()) return defaultDockPresets();
    std::vector<std::uint8_t> bytes;
    if (!readFile(resolved, bytes) || bytes.size() < 11 ||
        std::memcmp(bytes.data(), kDockPresetMagic, sizeof(kDockPresetMagic)) != 0) {
        return defaultDockPresets();
    }
    const std::uint8_t version = bytes[8];
    if (version != kDockPresetVersion && version != kDockPresetLegacyVersion) {
        return defaultDockPresets();
    }
    const std::size_t slotCount =
        version == kDockPresetLegacyVersion ? kDockPresetLegacySlotCount
                                             : kDockPresetStandardCount;
    const std::size_t presetCount = bytes[9];
    if (presetCount == 0 || presetCount > kDockPresetMaxCount) {
        return defaultDockPresets();
    }
    const std::size_t headerSize = 10 + slotCount;
    if (bytes.size() < headerSize) return defaultDockPresets();
    std::size_t position = headerSize;
    auto readByte = [&](std::uint8_t& value) {
        if (position >= bytes.size()) return false;
        value = bytes[position++];
        return true;
    };
    auto readU16 = [&](std::uint16_t& value) {
        if (position + 2 > bytes.size()) return false;
        value = static_cast<std::uint16_t>(bytes[position]) |
                static_cast<std::uint16_t>(static_cast<std::uint16_t>(bytes[position + 1]) << 8);
        position += 2;
        return true;
    };
    DockPresets presets;
    presets.slotMap.fill(0xFF);
    for (std::size_t slot = 0; slot < slotCount; ++slot) {
        presets.slotMap[slot] = bytes[10 + slot];
    }
    presets.presets.reserve(presetCount);
    for (std::size_t index = 0; index < presetCount; ++index) {
        DockPreset preset;
        std::uint8_t nameLength = 0;
        if (!readByte(nameLength) || nameLength > kDockPresetMaxNameBytes ||
            position + nameLength > bytes.size()) {
            return defaultDockPresets();
        }
        preset.name.assign(reinterpret_cast<const char*>(bytes.data() + position),
                           nameLength);
        position += nameLength;
        std::uint8_t brightness = 0;
        std::uint16_t delay = 0;
        std::uint8_t frameCount = 0;
        if (!readByte(brightness) || !readU16(delay) || !readByte(frameCount) ||
            frameCount == 0 || frameCount > kDockPresetMaxFrames ||
            position + static_cast<std::size_t>(frameCount) * kDockPresetFrameBytes >
                bytes.size()) {
            return defaultDockPresets();
        }
        preset.brightness = std::clamp<std::uint8_t>(brightness, 1, 100);
        preset.frameDelayMs = static_cast<std::uint16_t>(std::clamp<int>(delay, 20, 1000));
        preset.frames.reserve(frameCount);
        for (std::uint8_t frame = 0; frame < frameCount; ++frame) {
            ChargingDockRgb rgb{};
            std::memcpy(rgb.data(), bytes.data() + position, kDockPresetFrameBytes);
            position += kDockPresetFrameBytes;
            preset.frames.push_back(rgb);
        }
        if (preset.name.empty()) preset.name = "Preset " + std::to_string(index + 1);
        presets.presets.push_back(std::move(preset));
    }
    if (version == kDockPresetLegacyVersion) {
        // Version 1 knew only profile slots 1..4 and custom presets could
        // follow them directly. Insert the new standard Off preset at index 4
        // (before the custom presets), shift old mappings, and map the Off
        // profile to it. Existing assignments stay attached to their presets.
        if (presets.presets.size() < kDockPresetLegacySlotCount) {
            return defaultDockPresets();
        }
        if (presets.presets.size() >= kDockPresetMaxCount) {
            presets.presets.resize(kDockPresetMaxCount - 1);
        }
        for (std::size_t slot = 0; slot < kDockPresetLegacySlotCount; ++slot) {
            if (presets.slotMap[slot] != 0xFF && presets.slotMap[slot] >= 4) {
                ++presets.slotMap[slot];
            }
        }
        DockPreset off;
        off.name = "Off";
        off.brightness = kChargingDockProfileBrightness;
        off.frameDelayMs = 100;
        off.frames.push_back(renderChargingDockOffFrame());
        presets.presets.insert(presets.presets.begin() + 4, std::move(off));
        presets.slotMap[4] = 4;
    }
    for (auto& mapped : presets.slotMap) {
        if (mapped >= presets.presets.size()) mapped = 0xFF;
    }
    if (!presets.valid()) return defaultDockPresets();
    presets.fromFile = true;
    return presets;
}

std::string dockPresetsSignature(const std::filesystem::path& path) {
    const auto resolved = path.empty() ? defaultDockPresetsPath() : path;
    if (resolved.empty()) return "defaults";
    std::error_code error;
    const auto size = std::filesystem::file_size(resolved, error);
    if (error) return "defaults";
    const auto modified = std::filesystem::last_write_time(resolved, error);
    if (error) return "defaults";
    return std::to_string(size) + ":" +
           std::to_string(modified.time_since_epoch().count());
}

std::string dockPresetsContentSignature(const std::filesystem::path& path) {
    const auto resolved = path.empty() ? defaultDockPresetsPath() : path;
    if (resolved.empty()) return "defaults";
    std::vector<std::uint8_t> bytes;
    if (!readFile(resolved, bytes)) return "defaults";
    std::uint64_t hash = 14695981039346656037ULL;
    for (const std::uint8_t byte : bytes) {
        hash ^= byte;
        hash *= 1099511628211ULL;
    }
    char buffer[17]{};
    std::snprintf(buffer, sizeof(buffer), "%016llx",
                  static_cast<unsigned long long>(hash));
    return std::string(buffer);
}

std::optional<DockEditorPreviewReceipt> readDockEditorPreviewReceipt(
    const std::filesystem::path& path) {
    if (path.empty()) return std::nullopt;
    std::ifstream input(path, std::ios::binary);
    if (!input) return std::nullopt;
    int presetNumber = -1;
    std::string signature;
    std::int64_t writtenUnix = 0;
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto equals = line.find('=');
        if (equals == std::string::npos) return std::nullopt;
        const auto key = line.substr(0, equals);
        const auto value = line.substr(equals + 1);
        try {
            if (key == "preset") {
                presetNumber = std::stoi(value);
            } else if (key == "signature") {
                signature = value;
            } else if (key == "written") {
                writtenUnix = std::stoll(value);
            }
        } catch (...) {
            return std::nullopt;
        }
    }
    if (presetNumber < 1 || presetNumber > static_cast<int>(kDockPresetMaxCount) ||
        signature.size() != 16 || writtenUnix <= 0) {
        return std::nullopt;
    }
    for (char& character : signature) {
        if (!std::isxdigit(static_cast<unsigned char>(character))) return std::nullopt;
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
    const auto now = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    // A short-lived receipt: it only resolves the editor-close moment. Older
    // files are ignored so a stale preview can never suppress a real redraw.
    if (now - writtenUnix > 600 || writtenUnix - now > 60) return std::nullopt;
    DockEditorPreviewReceipt receipt;
    receipt.presetNumber = presetNumber;
    receipt.contentSignature = std::move(signature);
    receipt.writtenUnix = writtenUnix;
    return receipt;
}

int dockPresetForSlot(const DockPresets& presets, int slot) noexcept {
    if (slot < 1 || slot > static_cast<int>(presets.slotMap.size())) return -1;
    const auto index = presets.slotMap[static_cast<std::size_t>(slot - 1)];
    if (index >= presets.presets.size()) return -1;
    return static_cast<int>(index);
}

std::uint8_t dockPresetPeriod(std::uint16_t frameDelayMs) noexcept {
    const int units = static_cast<int>(std::lround(frameDelayMs / 20.0));
    return static_cast<std::uint8_t>(std::clamp(units, 1, 255));
}

} // namespace asb::flydigi

#pragma once

#include "dualsense/TouchpadGestureProfile.h"
#include "dualsense/TouchpadStickMapper.h"
#include "dualsense/VirtualDualSense.h"
#include "platform/RearButtonBindings.h"

#include <chrono>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace asb::cli {

inline constexpr std::chrono::seconds kDefaultReattachWindow{600};
inline constexpr std::chrono::seconds kMaximumReattachWindow{3600};
inline constexpr bool kApex6ShapingOptionsEnabled = false;

struct ControllerCalibration {
    unsigned triggerStrength = 100;
    unsigned vibrationStrength = 100;
    unsigned threshold = 12;
    bool rumble = true;
    bool rgb = false;
    unsigned gyro = 100;
    unsigned gyroYaw = 100;
    unsigned rgbBrightness = 100;
};

struct BridgeCommandOptions {
    std::optional<std::size_t> deviceIndex;
    std::optional<std::chrono::seconds> duration;
    std::chrono::seconds reattachWindow = kDefaultReattachWindow;
    std::filesystem::path viiperExecutable;
    asb::dualsense::VirtualDualSenseBackend virtualBackend =
        asb::dualsense::VirtualDualSenseBackend::Auto;
    bool routeRumble = false;
    bool syncLightbar = false;
    // Upper limit for the synchronized lightbar; the saved profile brightness
    // is kept when lower.
    unsigned int lightbarBrightnessPercent = 100;
    bool zoneEmulation = true;
    bool verifyVirtualInput = false;
    // Ask the elevated helper to reconnect the physical controller before the
    // virtual DualSense is created, and again after HidHide is restored at
    // shutdown. Applications that already opened it release their handles, and
    // a still-running game sees a real device arrival when the bridge stops.
    bool releasePhysicalController = false;
    // The Tray performs the shutdown reconnect itself once the running game is
    // foreground again. This keeps the game from seeing two back-to-back USB
    // reconnects (engine stop plus Tray) when the bridge is toggled repeatedly.
    bool deferPhysicalControllerStop = false;
    // Mirror the active onboard Apex profile (1..4) onto a connected Flydigi
    // Charging Dock 2 Pro as one large LED digit while the bridge runs.
    bool dockProfileSync = false;
    asb::dualsense::TouchpadGestureProfile touchpadProfile =
        asb::dualsense::TouchpadGestureProfile::None;
    // APEX 6 only: while LM/RM, M1-M4, FN or TURBO is held, map stick
    // movement to virtual DualSense touchpad contacts. Center = one touch
    // point from the middle; Split = left stick left side, right stick right.
    asb::dualsense::TouchpadStickMode touchpadStickMode =
        asb::dualsense::TouchpadStickMode::Center;
    // Which expansion buttons arm the stick touchpad: one or several of
    // M1..M4, LM, RM, FN, TURBO (canonical bits; default all of them).
    std::uint16_t touchpadStickButtons =
        asb::dualsense::kAllTouchpadStickButtons;
    unsigned int hapticThresholdPercent = 12;
    unsigned int triggerStrengthPercent = 100;
    unsigned int vibrationStrengthPercent = 100;
    unsigned int apex6HapticGainPercent = 100;
    bool apex6HapticGainExplicit = false;
    unsigned int apex6SampleRateHz = 2000;
    bool apex6SampleRateExplicit = false;
    unsigned int apex6GripDuckPercent = 0;
    bool apex6GripDuckExplicit = false;
    unsigned int apex6TriggerCeilingPercent = 100;
    bool apex6TriggerCeilingExplicit = false;
    unsigned int apex4GyroStrengthPercent = 100;
    unsigned int apex4GyroYawStrengthPercent = 100;
    bool hapticThresholdExplicit = false;
    // Apex 6 Pro trigger-effect recording: live JSONL event log and the Tray's
    // user-edited kickdown match profiles.
    std::string triggerLogPath;
    std::string triggerProfilesPath;
    std::string triggerGame;
    bool speakerAudioRouting = false;
    std::string speakerAudioOutputDeviceId;
    bool speakerAudioOutputExplicit = false;
    unsigned speakerAudioGainPercent = 50;
    bool speakerAudioGainExplicit = false;
    bool microphoneAudioRouting = false;
    std::string microphoneAudioDeviceId;
    bool microphoneAudioDeviceExplicit = false;
    std::optional<unsigned int> xinputIndex;
    std::optional<std::string> sessionToken;
    std::optional<std::uint32_t> sessionOwnerProcessId;
    // Experimental dual-bridge child mode: the bridge-dual supervisor owns
    // session ownership and physical isolation for every controller, so the
    // child skips both and watches the supervisor process and stop file.
    bool parallelChild = false;
    std::filesystem::path stopFile;
    std::optional<std::uint32_t> parentProcessId;
    // Stable per-controller identity for the virtual DualSense serial/MAC.
    std::string virtualIdentity;
    // Internal bridge-dual rumble mirroring channel; empty in normal sessions.
    std::string rumbleMirrorName;
    int rumbleMirrorSlot = -1;
    std::optional<std::uint8_t> apexProfileSlot;
    std::filesystem::path telemetryJson;
    // APEX4, APEX5, APEX6. Applied only after the device identity is verified.
    std::array<std::optional<ControllerCalibration>, 3> controllerCalibrations;
    asb::platform::rear::RearButtonBindings rearButtonBindings{};
};

[[nodiscard]] bool applyControllerCalibration(
    BridgeCommandOptions& options, std::string_view verifiedModel, std::string& error);

[[nodiscard]] bool parseBridgeOptions(
    int argc,
    char** argv,
    BridgeCommandOptions& options,
    std::string& error);

[[nodiscard]] std::string_view bridgeCommandUsage() noexcept;

} // namespace asb::cli

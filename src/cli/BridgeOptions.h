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
    std::optional<std::string> devicePath;
    std::optional<std::chrono::seconds> duration;
    std::chrono::seconds reattachWindow = kDefaultReattachWindow;
    std::filesystem::path viiperExecutable;
    asb::dualsense::VirtualDualSenseBackend virtualBackend =
        asb::dualsense::VirtualDualSenseBackend::Auto;
    bool virtualXbox = false;
    // Starts "xbox-icons" beside the bridge; it uses the pad router of the virtual DualSense.
    bool xboxIcons = false;
    bool routeRumble = false;
    bool syncLightbar = false;
    bool controlLightbarColor = false;
    std::optional<std::uint32_t> lightbarColor;
    // Upper limit for the synchronized lightbar; the saved profile brightness
    // is kept when lower.
    unsigned int lightbarBrightnessPercent = 100;
    bool zoneEmulation = true;
    bool verifyVirtualInput = false;
    asb::dualsense::TouchpadGestureProfile touchpadProfile =
        asb::dualsense::TouchpadGestureProfile::None;
    asb::dualsense::TouchpadStickMode touchpadStickMode =
        asb::dualsense::TouchpadStickMode::Off;
    std::uint16_t touchpadStickButtons = asb::dualsense::kTouchpadStickButtonFn;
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
    bool speakerAudioRouting = false;
    std::string speakerAudioOutputDeviceId;
    bool speakerAudioOutputExplicit = false;
    unsigned speakerAudioGainPercent = 100;
    bool speakerAudioGainExplicit = false;
    bool microphoneAudioRouting = false;
    std::string microphoneAudioDeviceId;
    bool microphoneAudioDeviceExplicit = false;
    bool audioHaptics = false;
    std::uint32_t audioHapticsProcessId = 0;
    unsigned audioHapticsStrengthPercent = 100;
    unsigned audioHapticsDelayMs = 104;
    unsigned audioHapticsHoovesPercent = 80;
    bool audioHapticsKeepGameVibration = true;
    std::filesystem::path audioHapticsModel;
    std::optional<unsigned int> xinputIndex;
    std::optional<std::string> sessionToken;
    std::optional<std::uint32_t> sessionOwnerProcessId;
    bool parallelChild = false;
    std::filesystem::path stopFile;
    std::optional<std::uint32_t> parentProcessId;
    std::string virtualIdentity;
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

#include "cli/BridgeOptions.h"

#include "flydigi/Apex5Protocol.h"
#include "platform/SessionControl.h"

#include <algorithm>
#include <charconv>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <system_error>

namespace asb::cli {
namespace {

std::optional<asb::dualsense::VirtualDualSenseBackend> parseBackend(
    std::string_view name) noexcept {
    using Backend = asb::dualsense::VirtualDualSenseBackend;
    if (name == "auto") return Backend::Auto;
    if (name == "integrated") return Backend::Integrated;
    if (name == "sidecar") return Backend::Sidecar;
    return std::nullopt;
}

std::optional<std::uint32_t> parseLightbarColor(std::string_view text) noexcept {
    if (text.size() != 6) return std::nullopt;
    std::uint32_t color = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), color, 16);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) return std::nullopt;
    return color;
}

bool parseBoundedPercent(const char* text, unsigned minimum, unsigned maximum,
                         unsigned& result) noexcept {
    if (!text || text[0] == '\0' || text[0] == '-') return false;
    try {
        std::size_t consumed = 0;
        const auto parsed = std::stoul(text, &consumed);
        if (consumed != std::string_view(text).size() || parsed < minimum || parsed > maximum) {
            return false;
        }
        result = static_cast<unsigned>(parsed);
        return true;
    } catch (...) {
        return false;
    }
}

} // namespace

bool parseBridgeOptions(int argc, char** argv, BridgeCommandOptions& options,
                        std::string& error) {
    bool rearMapSeen = false;
    for (int i = 2; i < argc; ++i) {
        const std::string_view value = argv[i];
        if (value == "--controller-calibration") {
            error = "--controller-calibration expects apex4|apex5|apex6:trigger:vibration:threshold:rumble:rgb:gyro:yaw[:rgbbrightness].";
            if (++i >= argc) return false;
            std::istringstream input(argv[i]);
            std::string model;
            std::getline(input, model, ':');
            const int index = model == "apex4" ? 0 : model == "apex5" ? 1 : model == "apex6" ? 2 : -1;
            if (index < 0 || options.controllerCalibrations[index]) return false;
            std::array<unsigned, 8> fields{};
            fields[7] = 100;
            for (std::size_t field = 0; field < fields.size(); ++field) {
                // The RGB brightness limit is optional for older launchers.
                if (field == 7 && input.eof()) break;
                std::string token;
                if (!std::getline(input, token, ':') || token.empty() ||
                    token.find_first_not_of("0123456789") != std::string::npos) return false;
                try {
                    const auto parsed = std::stoul(token);
                    const unsigned minimum = field == 5 || field == 6 ? 25 : 0;
                    const unsigned maximum = field == 7 ? 100 : field >= 5 ? 400 : field >= 3 ? 1 :
                        field == 2 ? 95 : field == 1 || (field == 0 && index == 2) ? 200 : 100;
                    if (parsed < minimum || parsed > maximum) return false;
                    fields[field] = static_cast<unsigned>(parsed);
                } catch (...) { return false; }
            }
            // Reject trailing separators / extra fields, rather than partial parses.
            if (!input.eof()) return false;
            if ((index == 0 && (fields[4] != 0 || fields[7] != 100)) ||
                (index == 2 && fields[2] != 0) ||
                (index != 0 && (fields[5] != 100 || fields[6] != 100))) return false;
            options.controllerCalibrations[index] = ControllerCalibration{
                fields[0], fields[1], fields[2], fields[3] != 0, fields[4] != 0, fields[5], fields[6],
                fields[7]};
        } else if (value == "--seconds") {
            if (++i >= argc) {
                error = "--seconds requires an integer from 1 to 86400.";
                return false;
            }
            try {
                std::size_t parsedCharacters = 0;
                const auto seconds = std::stoul(argv[i], &parsedCharacters);
                if (parsedCharacters != std::string_view(argv[i]).size() ||
                    seconds == 0 || seconds > 86400) {
                    throw std::out_of_range("seconds");
                }
                options.duration = std::chrono::seconds(seconds);
            } catch (...) {
                error = "--seconds requires an integer from 1 to 86400.";
                return false;
            }
        } else if (value == "--reattach-seconds") {
            const auto rangeError = "--reattach-seconds requires an integer from 0 to " +
                                    std::to_string(kMaximumReattachWindow.count()) + ".";
            if (++i >= argc) {
                error = rangeError;
                return false;
            }
            try {
                std::size_t parsedCharacters = 0;
                const auto seconds = std::stoul(argv[i], &parsedCharacters);
                if (parsedCharacters != std::string_view(argv[i]).size() || argv[i][0] == '-' ||
                    seconds > static_cast<unsigned long>(kMaximumReattachWindow.count())) {
                    throw std::out_of_range("reattach-seconds");
                }
                options.reattachWindow = std::chrono::seconds(seconds);
            } catch (...) {
                error = rangeError;
                return false;
            }
        } else if (value == "--viiper") {
            if (++i >= argc) {
                error = "--viiper requires a path.";
                return false;
            }
            options.viiperExecutable = argv[i];
        } else if (value == "--virtual-backend") {
            if (++i >= argc) {
                error = "--virtual-backend requires auto, integrated, or sidecar.";
                return false;
            }
            const auto backend = parseBackend(argv[i]);
            if (!backend) {
                error = "--virtual-backend requires auto, integrated, or sidecar.";
                return false;
            }
            options.virtualBackend = *backend;
        } else if (value == "--virtual-pad") {
            const std::string_view pad = ++i < argc ? argv[i] : "";
            if (pad != "dualsense" && pad != "xbox") {
                error = "--virtual-pad requires dualsense or xbox.";
                return false;
            }
            options.virtualXbox = pad == "xbox";
        } else if (value == "--telemetry-json") {
            if (++i >= argc) {
                error = "--telemetry-json requires a file path.";
                return false;
            }
            options.telemetryJson = argv[i];
        } else if (value == "--proxy-xinput" || value == "--isolate-apex") {
            // Compatibility aliases retained for older launchers. Full input
            // proxying and physical isolation are mandatory since 1.0.
        } else if (value == "--rumble") {
            options.routeRumble = true;
        } else if (value == "--sync-lightbar") {
            options.syncLightbar = true;
        } else if (value == "--lightbar-color") {
            const std::string_view text = ++i < argc ? argv[i] : "";
            options.lightbarColor = parseLightbarColor(text);
            options.controlLightbarColor = options.lightbarColor || text == "none";
            if (!options.controlLightbarColor) {
                error = "--lightbar-color requires RRGGBB or none.";
                return false;
            }
        } else if (value == "--lightbar-brightness") {
            if (++i >= argc) {
                error = "--lightbar-brightness requires an integer percentage from 0 to 100.";
                return false;
            }
            try {
                std::size_t consumed = 0;
                const auto parsed = std::stoul(argv[i], &consumed);
                if (consumed != std::string_view(argv[i]).size() || parsed > 100 || argv[i][0] == '-') {
                    throw std::out_of_range("lightbar-brightness");
                }
                options.lightbarBrightnessPercent = static_cast<unsigned int>(parsed);
            } catch (...) {
                error = "--lightbar-brightness requires an integer percentage from 0 to 100.";
                return false;
            }
        } else if (value == "--zone-emulation") {
            options.zoneEmulation = true;
        } else if (value == "--xbox-icons") {
            options.xboxIcons = true;
        } else if (value == "--no-zone-emulation") {
            options.zoneEmulation = false;
        } else if (value == "--haptic-threshold") {
            if (++i >= argc) {
                error = "--haptic-threshold requires an integer percentage from 0 to 95.";
                return false;
            }
            try {
                std::size_t parsedCharacters = 0;
                const auto parsed = std::stoul(argv[i], &parsedCharacters);
                if (parsedCharacters != std::string_view(argv[i]).size() || parsed > 95) {
                    throw std::out_of_range("haptic-threshold");
                }
                options.hapticThresholdPercent = static_cast<unsigned int>(parsed);
                options.hapticThresholdExplicit = true;
            } catch (...) {
                error = "--haptic-threshold requires an integer percentage from 0 to 95.";
                return false;
            }
        } else if (value == "--trigger-strength" || value == "--vibration-strength") {
            const unsigned maximum = value == "--vibration-strength" ? 200 : 100;
            const auto rangeError = std::string(value) + " requires an integer percentage from 0 to " +
                                    std::to_string(maximum) + ".";
            if (++i >= argc) {
                error = rangeError;
                return false;
            }
            try {
                std::size_t consumed = 0;
                const auto parsed = std::stoul(argv[i], &consumed);
                if (consumed != std::string_view(argv[i]).size() || parsed > maximum || argv[i][0] == '-')
                    throw std::out_of_range("strength");
                (value == "--trigger-strength" ? options.triggerStrengthPercent : options.vibrationStrengthPercent) = static_cast<unsigned>(parsed);
            } catch (...) {
                error = rangeError;
                return false;
            }
        } else if (value == "--audio-routing") {
            options.speakerAudioRouting = true;
        } else if (value == "--audio-output") {
            if (++i >= argc || argv[i][0] == '\0') {
                error = "--audio-output requires a Windows audio endpoint id.";
                return false;
            }
            options.speakerAudioOutputDeviceId = argv[i];
            options.speakerAudioOutputExplicit = true;
        } else if (value == "--audio-gain") {
            if (++i >= argc ||
                !parseBoundedPercent(argv[i], 0, 200, options.speakerAudioGainPercent)) {
                error = "--audio-gain requires an integer percentage from 0 to 200.";
                return false;
            }
            options.speakerAudioGainExplicit = true;
        } else if (value == "--audio-haptics") {
            options.audioHaptics = true;
        } else if (value == "--audio-haptics-replace-vibration") {
            options.audioHapticsKeepGameVibration = false;
        } else if (value == "--audio-haptics-pid") {
            unsigned processId = 0;
            if (++i >= argc || !parseBoundedPercent(argv[i], 1, 0xFFFFFFFEU, processId)) {
                error = "--audio-haptics-pid requires a non-zero Windows process ID.";
                return false;
            }
            options.audioHapticsProcessId = processId;
        } else if (value == "--audio-haptics-strength") {
            if (++i >= argc ||
                !parseBoundedPercent(argv[i], 0, 200, options.audioHapticsStrengthPercent)) {
                error = "--audio-haptics-strength requires an integer percentage from 0 to 200.";
                return false;
            }
        } else if (value == "--audio-haptics-delay") {
            if (++i >= argc ||
                !parseBoundedPercent(argv[i], 0, 400, options.audioHapticsDelayMs)) {
                error = "--audio-haptics-delay requires a number of milliseconds from 0 to 400.";
                return false;
            }
        } else if (value == "--audio-haptics-hooves") {
            if (++i >= argc ||
                !parseBoundedPercent(argv[i], 0, 100, options.audioHapticsHoovesPercent)) {
                error = "--audio-haptics-hooves requires an integer percentage from 0 to 100.";
                return false;
            }
        } else if (value == "--audio-haptics-model") {
            if (++i >= argc || argv[i][0] == '\0') {
                error = "--audio-haptics-model requires a file.";
                return false;
            }
            options.audioHapticsModel = argv[i];
        } else if (value == "--microphone-routing") {
            options.microphoneAudioRouting = true;
        } else if (value == "--microphone-device") {
            if (++i >= argc || argv[i][0] == '\0') {
                error = "--microphone-device requires a Windows audio endpoint id.";
                return false;
            }
            options.microphoneAudioDeviceId = argv[i];
            options.microphoneAudioDeviceExplicit = true;
        } else if (value == "--apex6-haptic-gain") {
            if (++i >= argc) {
                error = "--apex6-haptic-gain requires an integer percentage from 100 to 200.";
                return false;
            }
            try {
                std::size_t consumed = 0;
                const auto parsed = std::stoul(argv[i], &consumed);
                if (consumed != std::string_view(argv[i]).size() || parsed < 100 ||
                    parsed > 200 || argv[i][0] == '-') {
                    throw std::out_of_range("apex6-haptic-gain");
                }
                options.apex6HapticGainPercent = static_cast<unsigned>(parsed);
                options.apex6HapticGainExplicit = true;
            } catch (...) {
                error = "--apex6-haptic-gain requires an integer percentage from 100 to 200.";
                return false;
            }
        } else if (value == "--apex6-rate") {
            if (++i >= argc) {
                error = "--apex6-rate requires 1000 or 2000.";
                return false;
            }
            const std::string_view rate = argv[i];
            if (rate == "1000") {
                options.apex6SampleRateHz = 1000;
            } else if (rate == "2000") {
                options.apex6SampleRateHz = 2000;
            } else {
                error = "--apex6-rate requires 1000 or 2000.";
                return false;
            }
            options.apex6SampleRateExplicit = true;
        } else if (kApex6ShapingOptionsEnabled && value == "--apex6-grip-duck") {
            if (++i >= argc || !parseBoundedPercent(argv[i], 0, 100, options.apex6GripDuckPercent)) {
                error = "--apex6-grip-duck requires an integer percentage from 0 to 100.";
                return false;
            }
            options.apex6GripDuckExplicit = true;
        } else if (kApex6ShapingOptionsEnabled && value == "--apex6-trigger-ceiling") {
            if (++i >= argc || !parseBoundedPercent(argv[i], 20, 100, options.apex6TriggerCeilingPercent)) {
                error = "--apex6-trigger-ceiling requires an integer percentage from 20 to 100.";
                return false;
            }
            options.apex6TriggerCeilingExplicit = true;
        } else if (value == "--apex4-gyro-strength" ||
                   value == "--apex4-gyro-yaw-strength") {
            if (++i >= argc) {
                error = std::string(value) +
                        " requires an integer percentage from 25 to 400.";
                return false;
            }
            try {
                std::size_t consumed = 0;
                const auto parsed = std::stoul(argv[i], &consumed);
                if (consumed != std::string_view(argv[i]).size() ||
                    parsed < 25 || parsed > 400 || argv[i][0] == '-') {
                    throw std::out_of_range("apex4-gyro-strength");
                }
                (value == "--apex4-gyro-strength"
                     ? options.apex4GyroStrengthPercent
                     : options.apex4GyroYawStrengthPercent) =
                    static_cast<unsigned int>(parsed);
            } catch (...) {
                error = std::string(value) +
                        " requires an integer percentage from 25 to 400.";
                return false;
            }
        } else if (value == "--verify-virtual-input") {
            options.verifyVirtualInput = true;
        } else if (value == "--touchpad-profile") {
            if (++i >= argc) {
                error = "--touchpad-profile requires one of: none, spider-man-2, miles-morales, ghost-of-tsushima, warframe, death-stranding-2, alan-wake-2.";
                return false;
            }
            const auto profile = asb::dualsense::parseTouchpadGestureProfile(argv[i]);
            if (!profile || *profile ==
                                asb::dualsense::TouchpadGestureProfile::LegacyViewHoldSwipeUp) {
                error = "Unknown --touchpad-profile. Expected none, spider-man-2, miles-morales, ghost-of-tsushima, warframe, death-stranding-2, or alan-wake-2.";
                return false;
            }
            options.touchpadProfile = *profile;
        } else if (value == "--touchpad-stick-mode") {
            if (++i >= argc) {
                error = "--touchpad-stick-mode requires off, right, center or split.";
                return false;
            }
            const auto mode = asb::dualsense::parseTouchpadStickMode(argv[i]);
            if (!mode) {
                error = "Unknown --touchpad-stick-mode. Expected off, right, center or split.";
                return false;
            }
            options.touchpadStickMode = *mode;
        } else if (value == "--touchpad-stick-buttons") {
            const auto buttons = ++i < argc
                ? asb::dualsense::parseTouchpadStickButtons(argv[i])
                : std::nullopt;
            if (!buttons) {
                error = "--touchpad-stick-buttons requires a comma-separated list of "
                        "M1, M2, M3, M4, LM, RM, FN and TURBO, or all or none.";
                return false;
            }
            options.touchpadStickButtons = *buttons;
        } else if (value == "--view-hold-swipe-up") {
            options.touchpadProfile =
                asb::dualsense::TouchpadGestureProfile::LegacyViewHoldSwipeUp;
        } else if (value == "--xinput-index") {
            if (++i >= argc) {
                error = "--xinput-index requires a value from 0 to 3.";
                return false;
            }
            try {
                std::size_t parsedCharacters = 0;
                const auto parsed = std::stoul(argv[i], &parsedCharacters);
                if (parsedCharacters != std::string_view(argv[i]).size() || parsed > 3) {
                    throw std::out_of_range("xinput-index");
                }
                options.xinputIndex = static_cast<unsigned int>(parsed);
            } catch (...) {
                error = "--xinput-index requires a value from 0 to 3.";
                return false;
            }
        } else if (value == "--session-token") {
            if (++i >= argc) {
                error = "--session-token requires exactly 32 hexadecimal characters.";
                return false;
            }
            const std::string token = argv[i];
            if (!asb::platform::isValidSessionToken(token)) {
                error = "--session-token requires exactly 32 hexadecimal characters.";
                return false;
            }
            options.sessionToken = token;
        } else if (value == "--session-owner-pid") {
            if (++i >= argc) {
                error = "--session-owner-pid requires a non-zero Windows process ID.";
                return false;
            }
            try {
                std::size_t parsedCharacters = 0;
                const auto parsed = std::stoull(argv[i], &parsedCharacters);
                if (parsedCharacters != std::string_view(argv[i]).size() ||
                    parsed == 0 || parsed > 0xFFFFFFFFULL) {
                    throw std::out_of_range("session-owner-pid");
                }
                options.sessionOwnerProcessId = static_cast<std::uint32_t>(parsed);
            } catch (...) {
                error = "--session-owner-pid requires a non-zero Windows process ID.";
                return false;
            }
        } else if (value == "--no-rumble-mirror" && std::string_view(argv[1]) == "bridge-dual") {
            continue;
        } else if (value == "--parallel-child") {
            options.parallelChild = true;
        } else if (value == "--stop-file") {
            if (++i >= argc) {
                error = "--stop-file requires a path.";
                return false;
            }
            options.stopFile = std::filesystem::path(argv[i]);
            if (options.stopFile.empty()) {
                error = "--stop-file requires a path.";
                return false;
            }
        } else if (value == "--parent-pid") {
            if (++i >= argc) {
                error = "--parent-pid requires a process id.";
                return false;
            }
            try {
                std::size_t parsedCharacters = 0;
                const auto parsed = std::stoul(argv[i], &parsedCharacters);
                if (parsedCharacters != std::string_view(argv[i]).size() ||
                    parsed == 0 || parsed > 0xFFFFFFFFUL) {
                    throw std::out_of_range("parent-pid");
                }
                options.parentProcessId = static_cast<std::uint32_t>(parsed);
            } catch (...) {
                error = "--parent-pid requires a process id.";
                return false;
            }
        } else if (value == "--virtual-identity") {
            if (++i >= argc || std::string_view(argv[i]).empty()) {
                error = "--virtual-identity requires a non-empty value.";
                return false;
            }
            options.virtualIdentity = argv[i];
        } else if (value == "--rumble-mirror-name") {
            if (++i >= argc || std::string_view(argv[i]).empty()) {
                error = "--rumble-mirror-name requires a non-empty value.";
                return false;
            }
            options.rumbleMirrorName = argv[i];
        } else if (value == "--rumble-mirror-slot") {
            if (++i >= argc || (std::string_view(argv[i]) != "0" && std::string_view(argv[i]) != "1")) {
                error = "--rumble-mirror-slot requires 0 or 1.";
                return false;
            }
            options.rumbleMirrorSlot = std::string_view(argv[i]) == "1" ? 1 : 0;
        } else if (value == "--apex-profile") {
            if (++i >= argc) {
                error = "--apex-profile requires a profile number from 1 to 4.";
                return false;
            }
            try {
                std::size_t parsedCharacters = 0;
                const auto parsed = std::stoul(argv[i], &parsedCharacters);
                if (parsedCharacters != std::string_view(argv[i]).size() ||
                    parsed < 1 || parsed > asb::flydigi::kProfileSlotCount) {
                    throw std::out_of_range("apex-profile");
                }
                options.apexProfileSlot = static_cast<std::uint8_t>(parsed - 1);
            } catch (...) {
                error = "--apex-profile requires a profile number from 1 to 4.";
                return false;
            }
        } else if (value == "--rear-map") {
            if (++i >= argc || rearMapSeen ||
                !asb::platform::rear::parseRearMap(argv[i], options.rearButtonBindings)) {
                error = "--rear-map expects BUTTON=ACTION pairs separated by commas, once, "
                        "e.g. M1=R1,M2=L1,M3=R3,M4=L3. Buttons: M1, M2, M3, M4, LM, RM. "
                        "Actions: None, Cross, Circle, Square, Triangle, L1, R1, L2, R2, L3, "
                        "R3, Create, Options, PS, Touchpad, Mute, DpadUp, DpadDown, DpadLeft, "
                        "DpadRight.";
                return false;
            }
            rearMapSeen = true;
        } else if (value == "--device-path") {
            if (++i >= argc || options.devicePath || options.deviceIndex || !argv[i][0]) {
                error = "--device-path requires one HID path and cannot be combined with a device index.";
                return false;
            }
            options.devicePath = argv[i];
        } else if (!value.empty() && value.front() != '-' && !options.deviceIndex && !options.devicePath) {
            try {
                std::size_t parsedCharacters = 0;
                const auto parsed = std::stoull(argv[i], &parsedCharacters);
                if (parsedCharacters != value.size() ||
                    parsed > static_cast<unsigned long long>(
                                 (std::numeric_limits<std::size_t>::max)())) {
                    throw std::out_of_range("device-index");
                }
                options.deviceIndex = static_cast<std::size_t>(parsed);
            } catch (...) {
                error = "The device index must be an integer.";
                return false;
            }
        } else {
            error = "Unknown bridge-triggers option: " + std::string(value);
            return false;
        }
    }
    if (options.virtualXbox &&
        options.virtualBackend == asb::dualsense::VirtualDualSenseBackend::Sidecar) {
        error = "--virtual-pad xbox requires the integrated backend.";
        return false;
    }
    // A virtual Xbox pad brings its own icons, and two bridges side by side cannot share one search.
    if (options.virtualXbox || options.parallelChild) options.xboxIcons = false;
    if (options.hapticThresholdExplicit && !options.routeRumble) {
        error = "--haptic-threshold requires --rumble.";
        return false;
    }
    if (options.sessionOwnerProcessId && !options.sessionToken) {
        error = "--session-owner-pid requires --session-token.";
        return false;
    }
    if (options.speakerAudioOutputExplicit && !options.speakerAudioRouting) {
        error = "--audio-output requires --audio-routing.";
        return false;
    }
    if (options.speakerAudioGainExplicit && !options.speakerAudioRouting) {
        error = "--audio-gain requires --audio-routing.";
        return false;
    }
    if (options.microphoneAudioDeviceExplicit && !options.microphoneAudioRouting) {
        error = "--microphone-device requires --microphone-routing.";
        return false;
    }
    if (options.apex6HapticGainExplicit && !options.routeRumble) {
        error = "--apex6-haptic-gain requires --rumble.";
        return false;
    }
    if (options.apex6GripDuckExplicit && !options.routeRumble) {
        error = "--apex6-grip-duck requires --rumble.";
        return false;
    }
    const bool calibrationSupplied = options.controllerCalibrations[0] ||
                                     options.controllerCalibrations[1] ||
                                     options.controllerCalibrations[2];
    if (options.apex6SampleRateHz == 2000 && options.apex6SampleRateExplicit &&
        !options.routeRumble && !calibrationSupplied) {
        error = "--apex6-rate 2000 requires --rumble.";
        return false;
    }
    error.clear();
    return true;
}

std::string_view bridgeCommandUsage() noexcept {
    return "Usage: ApexSenseBridge bridge-triggers [index] [--seconds N] "
           "[--reattach-seconds 0..3600] [--viiper PATH] [--virtual-backend auto|integrated|sidecar] "
           "[--virtual-pad dualsense|xbox] "
           "[--telemetry-json PATH] [--xinput-index 0..3] [--rumble] "
           "[--xbox-icons] [--no-zone-emulation] [--sync-lightbar] [--lightbar-color RRGGBB|none] "
           "[--lightbar-brightness 0..100] "
           "[--haptic-threshold 0..95] "
           "[--trigger-strength 0..100] [--vibration-strength 0..200] "
           "[--apex6-haptic-gain 100..200] [--apex6-rate 1000|2000] "
           "[--controller-calibration MODEL:TRIGGER:VIBRATION:THRESHOLD:RUMBLE:RGB:GYRO:YAW[:RGBBRIGHTNESS]] "
           "[--apex4-gyro-strength 25..400] "
           "[--apex4-gyro-yaw-strength 25..400] "
           "[--audio-routing] [--audio-output WINDOWS_ENDPOINT_ID] [--audio-gain 0..200] "
           "[--microphone-routing] [--microphone-device WINDOWS_ENDPOINT_ID] "
           "[--audio-haptics] [--audio-haptics-pid GAME_PID] [--audio-haptics-strength 0..200] "
           "[--audio-haptics-delay 0..400] [--audio-haptics-hooves 0..100] "
           "[--audio-haptics-replace-vibration] [--audio-haptics-model FILE] "
           "[--verify-virtual-input] [--touchpad-profile NAME] "
           "[--touchpad-stick-mode off|right|center|split] "
           "[--touchpad-stick-buttons LIST|all|none] "
           "[--view-hold-swipe-up] [--apex-profile 1..4] "
           "[--rear-map M1=ACTION,M2=ACTION,...] "
           "[--session-token 32HEX] [--session-owner-pid PID]";
}

bool applyControllerCalibration(BridgeCommandOptions& options,
                                std::string_view verifiedModel, std::string& error) {
    const bool supplied = options.controllerCalibrations[0] || options.controllerCalibrations[1] ||
                          options.controllerCalibrations[2];
    if (!supplied) {
        // The conventional APEX 4/5 boost must not change the APEX 6 PCM path.
        if (verifiedModel == "apex6") options.vibrationStrengthPercent =
            (std::min)(options.vibrationStrengthPercent, 100U);
        return true;
    }
    const int index = verifiedModel == "apex4" ? 0 : verifiedModel == "apex5" ? 1 :
                      verifiedModel == "apex6" ? 2 : -1;
    if (index < 0 || !options.controllerCalibrations[index]) {
        error = "No calibration supplied for the verified controller model.";
        return false;
    }
    const auto& c = *options.controllerCalibrations[index];
    options.triggerStrengthPercent = c.triggerStrength;
    options.vibrationStrengthPercent = c.vibrationStrength;
    options.hapticThresholdPercent = c.threshold;
    options.routeRumble = c.rumble;
    options.syncLightbar = c.rgb;
    options.lightbarBrightnessPercent = c.rgbBrightness;
    options.apex4GyroStrengthPercent = c.gyro;
    options.apex4GyroYawStrengthPercent = c.gyroYaw;
    if (index == 0) options.apexProfileSlot.reset();
    if (options.apex6HapticGainExplicit && !options.routeRumble) {
        error = "--apex6-haptic-gain requires grip haptics in the selected calibration.";
        return false;
    }
    if (options.apex6GripDuckExplicit && !options.routeRumble) {
        error = "--apex6-grip-duck requires grip haptics in the selected calibration.";
        return false;
    }
    if (options.apex6SampleRateHz == 2000 && (index != 2 || !options.routeRumble)) {
        options.apex6SampleRateHz = 1000;
        options.apex6SampleRateExplicit = false;
    }
    return true;
}

} // namespace asb::cli

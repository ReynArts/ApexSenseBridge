#include "cli/Commands.h"
#include "cli/CommandSupport.h"
#include "core/TriggerResetGuard.h"
#include "core/RumbleResetGuard.h"
#include "core/ApexMotionDiagnosticGuard.h"
#include "core/MotionTilt.h"
#include "diagnostics/Apex4GyroCapture.h"
#include "diagnostics/HidDiagnostics.h"
#include "dualsense/DualSenseFirmware.h"
#include "dualsense/VirtualDualSense.h"
#include "dualsense/AdaptiveTriggerBridge.h"
#include "dualsense/AdaptiveTriggerTranslation.h"
#include "dualsense/Apex6HapticBridge.h"
#include "dualsense/LightbarBridge.h"
#include "dualsense/RumbleBridge.h"
#include "dualsense/TouchpadGestureProfile.h"
#include "flydigi/Apex5Device.h"
#include "flydigi/Apex4Protocol.h"
#include "flydigi/Apex5Protocol.h"
#include "platform/HidTransport.h"
#include "platform/AudioEndpointProtection.h"
#include "platform/AudioRouting.h"
#include "platform/PhysicalControllerIsolation.h"
#include "platform/PhysicalInputSource.h"
#include "platform/SessionControl.h"
#include "platform/XInputGamepad.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <future>
#include <iomanip>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#endif

namespace asb::cli {
namespace {

bool parseTestStrength(std::string_view text, unsigned& strength) {
    const auto end = text.data() + text.size();
    const auto [parsedEnd, error] = std::from_chars(text.data(), end, strength);
    if (error == std::errc{} && parsedEnd == end && strength <= 200) return true;
    std::cerr << "--apex6-strength requires an integer percentage from 0 to 200.\n";
    return false;
}

std::string dpadDescription(std::uint8_t dpad) {
    dpad &= 0x0F;
    if (dpad == 0) return "neutral";

    std::string description;
    const auto append = [&description](std::string_view direction) {
        if (!description.empty()) description += '+';
        description += direction;
    };
    if ((dpad & 0x01U) != 0) append("up");
    if ((dpad & 0x02U) != 0) append("down");
    if ((dpad & 0x04U) != 0) append("left");
    if ((dpad & 0x08U) != 0) append("right");
    return description;
}

} // namespace

int commandDiagnose(int argc, char** argv) {
    bool includeAllHid = false;
    bool json = false;
    for (int index = 2; index < argc; ++index) {
        const std::string_view option = argv[index];
        if (option == "--all-hid") {
            includeAllHid = true;
        } else if (option == "--json") {
            json = true;
        } else {
            std::cerr << "Unknown diagnose option: " << option << "\n"
                      << "Usage: ApexSenseBridge diagnose [--all-hid] [--json]\n";
            return 1;
        }
    }

    std::string error;
    const auto allDevices = asb::platform::enumerateHidDevices(
        error, asb::platform::HidStringQuery::AllDevices);
    const auto selected = asb::diagnostics::selectHidDevices(allDevices, includeAllHid);

    if (!error.empty()) {
        std::cerr << "HID enumeration warning: " << error << '\n';
    }

    if (json) {
        std::cout << asb::diagnostics::formatHidDevicesJson(selected);
    } else {
        std::cout << (includeAllHid ? "Mode: all HID interfaces\n" : "Mode: relevant HID interfaces\n")
                  << asb::diagnostics::formatHidDevicesText(selected);
    }

    return !error.empty() && allDevices.empty() ? 2 : 0;
}

std::optional<asb::flydigi::Apex5Device> openSelectedIndex(
    std::optional<std::size_t> requested, std::string& error);

int runInputStatus(asb::flydigi::Apex5Device& device,
                   unsigned long seconds,
                   bool json) {
    std::string error;
    auto input = asb::platform::openPhysicalInputSource(
        device.info(), std::nullopt, error);
    if (!input) {
        std::cerr << "Complete APEX input source unavailable: " << error << '\n';
        return 3;
    }
    if (device.identity() && device.identity()->isApex6()) {
        input->setApex6DeviceType(device.identity()->deviceType());
    }
    const std::string warning = error;

    asb::dualsense::DualSenseInputState lastState{};
    std::uint64_t stateChanges = 0;
    std::uint8_t seenDpad = 0;
    std::uint32_t seenButtons = 0;
    std::uint8_t minLx = 255, maxLx = 0;
    std::uint8_t minLy = 255, maxLy = 0;
    std::uint8_t minRx = 255, maxRx = 0;
    std::uint8_t minRy = 255, maxRy = 0;
    std::uint8_t maxL2 = 0, maxR2 = 0;
    std::uint8_t maxSimultaneousTriggers = 0;
    std::uint64_t simultaneousTriggerReports = 0;
    bool receivedState = false;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    while (std::chrono::steady_clock::now() < deadline &&
           !g_stopRequested.load(std::memory_order_relaxed)) {
        asb::dualsense::DualSenseInputState state{};
        error.clear();
        const auto status = input->waitForState(state, std::chrono::milliseconds(250), error);
        if (status == asb::platform::PhysicalInputStatus::State) {
            if (!receivedState || state != lastState) ++stateChanges;
            seenDpad = static_cast<std::uint8_t>(seenDpad | state.dpad);
            seenButtons |= state.buttons;
            minLx = (std::min)(minLx, state.lx);
            maxLx = (std::max)(maxLx, state.lx);
            minLy = (std::min)(minLy, state.ly);
            maxLy = (std::max)(maxLy, state.ly);
            minRx = (std::min)(minRx, state.rx);
            maxRx = (std::max)(maxRx, state.rx);
            minRy = (std::min)(minRy, state.ry);
            maxRy = (std::max)(maxRy, state.ry);
            maxL2 = (std::max)(maxL2, state.l2);
            maxR2 = (std::max)(maxR2, state.r2);
            maxSimultaneousTriggers = (std::max)(
                maxSimultaneousTriggers, (std::min)(state.l2, state.r2));
            if (state.l2 > 30 && state.r2 > 30) {
                ++simultaneousTriggerReports;
            }
            lastState = state;
            receivedState = true;
        } else if (status == asb::platform::PhysicalInputStatus::Disconnected ||
                   status == asb::platform::PhysicalInputStatus::Error) {
            std::cerr << "APEX input stream failed: " << error << '\n';
            return 4;
        }
    }

    const auto stats = input->stats();
    if (json) {
        std::cout
            << "{\n"
            << "  \"backend\": \"" << jsonEscape(input->backendName()) << "\",\n"
            << "  \"event_driven\": " << (input->eventDriven() ? "true" : "false") << ",\n"
            << "  \"received_state\": " << (receivedState ? "true" : "false") << ",\n"
            << "  \"reports\": " << stats.reports << ",\n"
            << "  \"state_changes\": " << stateChanges << ",\n"
            << "  \"timeouts\": " << stats.timeouts << ",\n"
            << "  \"parse_failures\": " << stats.parseFailures << ",\n"
            << "  \"vendor_reports\": " << stats.vendorReports << ",\n"
            << "  \"vendor_states\": " << stats.vendorStates << ",\n"
            << "  \"vendor_parse_failures\": " << stats.vendorParseFailures << ",\n"
            << "  \"vendor_read_failures\": " << stats.vendorReadFailures << ",\n"
            << "  \"trigger_max_xinput\": [" << static_cast<unsigned>(stats.triggerSources.xinputMaxL2)
            << ", " << static_cast<unsigned>(stats.triggerSources.xinputMaxR2) << "],\n"
            << "  \"trigger_max_mapped_hid\": [" << static_cast<unsigned>(stats.triggerSources.mappedMaxL2)
            << ", " << static_cast<unsigned>(stats.triggerSources.mappedMaxR2) << "],\n"
            << "  \"trigger_max_vendor\": [" << static_cast<unsigned>(stats.triggerSources.vendorMaxL2)
            << ", " << static_cast<unsigned>(stats.triggerSources.vendorMaxR2) << "],\n"
            << "  \"trigger_fallback_used\": " << (stats.triggerSources.fallbackUsed ? "true" : "false") << ",\n"
            << "  \"lx\": " << static_cast<unsigned int>(lastState.lx) << ",\n"
            << "  \"ly\": " << static_cast<unsigned int>(lastState.ly) << ",\n"
            << "  \"rx\": " << static_cast<unsigned int>(lastState.rx) << ",\n"
            << "  \"ry\": " << static_cast<unsigned int>(lastState.ry) << ",\n"
            << "  \"min_lx\": " << static_cast<unsigned int>(minLx) << ",\n"
            << "  \"max_lx\": " << static_cast<unsigned int>(maxLx) << ",\n"
            << "  \"min_ly\": " << static_cast<unsigned int>(minLy) << ",\n"
            << "  \"max_ly\": " << static_cast<unsigned int>(maxLy) << ",\n"
            << "  \"min_rx\": " << static_cast<unsigned int>(minRx) << ",\n"
            << "  \"max_rx\": " << static_cast<unsigned int>(maxRx) << ",\n"
            << "  \"min_ry\": " << static_cast<unsigned int>(minRy) << ",\n"
            << "  \"max_ry\": " << static_cast<unsigned int>(maxRy) << ",\n"
            << "  \"l2\": " << static_cast<unsigned int>(lastState.l2) << ",\n"
            << "  \"r2\": " << static_cast<unsigned int>(lastState.r2) << ",\n"
            << "  \"max_l2\": " << static_cast<unsigned int>(maxL2) << ",\n"
            << "  \"max_r2\": " << static_cast<unsigned int>(maxR2) << ",\n"
            << "  \"max_simultaneous_triggers\": "
            << static_cast<unsigned int>(maxSimultaneousTriggers) << ",\n"
            << "  \"simultaneous_trigger_reports\": "
            << simultaneousTriggerReports << ",\n"
            << "  \"dpad\": " << static_cast<unsigned int>(lastState.dpad) << ",\n"
            << "  \"dpad_name\": \"" << dpadDescription(lastState.dpad) << "\",\n"
            << "  \"seen_dpad\": " << static_cast<unsigned int>(seenDpad) << ",\n"
            << "  \"seen_dpad_directions\": \"" << dpadDescription(seenDpad) << "\",\n"
            << "  \"buttons\": " << lastState.buttons << ",\n"
            << "  \"seen_buttons\": " << seenButtons << ",\n"
            << "  \"gyro_x\": " << lastState.gyroX << ",\n"
            << "  \"gyro_y\": " << lastState.gyroY << ",\n"
            << "  \"gyro_z\": " << lastState.gyroZ << ",\n"
            << "  \"accel_x\": " << lastState.accelX << ",\n"
            << "  \"accel_y\": " << lastState.accelY << ",\n"
            << "  \"accel_z\": " << lastState.accelZ << ",\n"
            << "  \"warning\": \"" << jsonEscape(warning) << "\"\n"
            << "}\n";
    } else {
        std::cout << "backend=" << input->backendName() << '\n'
                  << "event_driven=" << (input->eventDriven() ? "yes" : "no") << '\n'
                  << "received_state=" << (receivedState ? "yes" : "no") << '\n'
                  << "reports=" << stats.reports << '\n'
                  << "state_changes=" << stateChanges << '\n'
                  << "timeouts=" << stats.timeouts << '\n'
                  << "parse_failures=" << stats.parseFailures << '\n'
                  << "vendor_reports=" << stats.vendorReports << '\n'
                  << "vendor_states=" << stats.vendorStates << '\n'
                  << "vendor_parse_failures=" << stats.vendorParseFailures << '\n'
                  << "vendor_read_failures=" << stats.vendorReadFailures << '\n'
                  << "trigger_max_xinput=" << static_cast<unsigned>(stats.triggerSources.xinputMaxL2)
                  << ',' << static_cast<unsigned>(stats.triggerSources.xinputMaxR2) << '\n'
                  << "trigger_max_mapped_hid=" << static_cast<unsigned>(stats.triggerSources.mappedMaxL2)
                  << ',' << static_cast<unsigned>(stats.triggerSources.mappedMaxR2) << '\n'
                  << "trigger_max_vendor=" << static_cast<unsigned>(stats.triggerSources.vendorMaxL2)
                  << ',' << static_cast<unsigned>(stats.triggerSources.vendorMaxR2) << '\n'
                  << "trigger_fallback_used=" << (stats.triggerSources.fallbackUsed ? "yes" : "no") << '\n'
                  << "sticks=" << static_cast<unsigned int>(lastState.lx) << ','
                  << static_cast<unsigned int>(lastState.ly) << ','
                  << static_cast<unsigned int>(lastState.rx) << ','
                  << static_cast<unsigned int>(lastState.ry) << '\n'
                  << "min_sticks=" << static_cast<unsigned int>(minLx) << ','
                  << static_cast<unsigned int>(minLy) << ','
                  << static_cast<unsigned int>(minRx) << ','
                  << static_cast<unsigned int>(minRy) << '\n'
                  << "max_sticks=" << static_cast<unsigned int>(maxLx) << ','
                  << static_cast<unsigned int>(maxLy) << ','
                  << static_cast<unsigned int>(maxRx) << ','
                  << static_cast<unsigned int>(maxRy) << '\n'
                  << "triggers=" << static_cast<unsigned int>(lastState.l2) << ','
                  << static_cast<unsigned int>(lastState.r2) << '\n'
                  << "max_triggers=" << static_cast<unsigned int>(maxL2) << ','
                  << static_cast<unsigned int>(maxR2) << '\n'
                  << "max_simultaneous_triggers="
                  << static_cast<unsigned int>(maxSimultaneousTriggers) << '\n'
                  << "simultaneous_trigger_reports="
                  << simultaneousTriggerReports << '\n'
                  << "dpad=" << static_cast<unsigned int>(lastState.dpad)
                  << " (" << dpadDescription(lastState.dpad) << ")\n"
                  << "seen_dpad=" << static_cast<unsigned int>(seenDpad)
                  << " (" << dpadDescription(seenDpad) << ")\n"
                  << "buttons=" << lastState.buttons << '\n'
                  << "seen_buttons=" << seenButtons << '\n'
                  << "gyro=" << lastState.gyroX << ',' << lastState.gyroY << ',' << lastState.gyroZ << '\n'
                  << "accel=" << lastState.accelX << ',' << lastState.accelY << ',' << lastState.accelZ << '\n';
        if (!warning.empty()) std::cout << "warning=" << warning << '\n';
    }
    return receivedState ? 0 : 5;
}

int commandInputStatus(int argc, char** argv) {
    std::optional<std::size_t> deviceIndex;
    unsigned long seconds = 3;
    bool json = false;
    for (int index = 2; index < argc; ++index) {
        const std::string_view option = argv[index];
        if (option == "--json") {
            json = true;
        } else if (option == "--seconds") {
            if (++index >= argc) {
                std::cerr << "--seconds requires an integer from 1 to 60.\n";
                return 1;
            }
            try {
                std::size_t parsedCharacters = 0;
                seconds = std::stoul(argv[index], &parsedCharacters);
                if (parsedCharacters != std::string_view(argv[index]).size() ||
                    seconds == 0 || seconds > 60) {
                    throw std::out_of_range("seconds");
                }
            } catch (...) {
                std::cerr << "--seconds requires an integer from 1 to 60.\n";
                return 1;
            }
        } else {
            try {
                std::size_t parsedCharacters = 0;
                const auto parsed = std::stoul(std::string(option), &parsedCharacters);
                if (parsedCharacters != option.size() || deviceIndex) {
                    throw std::invalid_argument("index");
                }
                deviceIndex = static_cast<std::size_t>(parsed);
            } catch (...) {
                std::cerr << "Unknown input-status option: " << option << "\n"
                          << "Usage: ApexSenseBridge input-status [index] [--seconds N] [--json]\n";
                return 1;
            }
        }
    }

    std::string error;
    auto device = openSelectedIndex(deviceIndex, error);
    if (!device) {
        std::cerr << "APEX identity verification failed: " << error << '\n';
        return 2;
    }
    return runInputStatus(*device, seconds, json);
}

int commandList() {
    std::string error;
    const auto candidates = orderedCandidates(error);
    if (!error.empty()) {
        std::cerr << "HID enumeration warning: " << error << "\n";
    }
    if (candidates.empty()) {
        std::cout << "No APEX 4/5/6 vendor HID interface found.\n";
        return 2;
    }
    std::cout << "Found " << candidates.size() << " candidate(s):\n\n";
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        printDevice(candidates[i], i);
    }
    return 0;
}

int commandAudioDevices(int argc, char** argv) {
    bool json = false;
    for (int index = 2; index < argc; ++index) {
        const std::string_view option = argv[index];
        if (option == "--json") {
            json = true;
        } else {
            std::cerr << "Unknown audio-devices option: " << option << "\n"
                      << "Usage: ApexSenseBridge audio-devices [--json]\n";
            return 1;
        }
    }

    std::vector<asb::platform::AudioRoutingDevice> playback;
    std::vector<asb::platform::AudioRoutingDevice> recording;
    std::string error;
    if (!asb::platform::enumerateAudioRoutingDevices(
            asb::platform::AudioRoutingDeviceDirection::Playback, playback, error) ||
        !asb::platform::enumerateAudioRoutingDevices(
            asb::platform::AudioRoutingDeviceDirection::Recording, recording, error)) {
        std::cerr << "Audio device enumeration failed: " << error << '\n';
        return 2;
    }

    if (json) {
        const auto printDevices = [](const auto& devices) {
            for (std::size_t index = 0; index < devices.size(); ++index) {
                const auto& device = devices[index];
                std::cout << "    {\"id\": \"" << jsonEscape(device.id)
                          << "\", \"name\": \"" << jsonEscape(device.name)
                          << "\", \"is_default\": "
                          << (device.isDefault ? "true" : "false") << "}";
                if (index + 1 != devices.size()) std::cout << ',';
                std::cout << '\n';
            }
        };
        std::cout << "{\n  \"playback\": [\n";
        printDevices(playback);
        std::cout << "  ],\n  \"recording\": [\n";
        printDevices(recording);
        std::cout << "  ]\n}" << std::endl;
        return 0;
    }

    const auto printNamed = [](std::string_view title, const auto& devices) {
        std::cout << title << ":\n";
        if (devices.empty()) {
            std::cout << "  (none)\n";
            return;
        }
        for (const auto& device : devices) {
            std::cout << "  " << (device.isDefault ? "* " : "  ")
                      << device.name << " [" << device.id << "]\n";
        }
    };
    printNamed("Playback devices", playback);
    printNamed("Recording devices", recording);
    return 0;
}

int commandAudioTestTone(int argc, char** argv) {
    asb::platform::AudioTestToneOptions options;
    bool json = false;
    bool virtualDualSense = false;
    bool deviceExplicit = false;
    for (int index = 2; index < argc; ++index) {
        const std::string_view option = argv[index];
        if (option == "--json") {
            json = true;
        } else if (option == "--virtual") {
            virtualDualSense = true;
        } else if (option == "--device" && index + 1 < argc) {
            options.deviceId = argv[++index];
            deviceExplicit = true;
        } else if (option == "--seconds" && index + 1 < argc) {
            try {
                options.seconds = static_cast<unsigned>(
                    std::clamp(std::stoul(argv[++index]), 1UL, 10UL));
            } catch (...) {
                std::cerr << "--seconds expects a number from 1 to 10.\n";
                return 1;
            }
        } else {
            std::cerr << "Unknown audio-test-tone option: " << option << "\n"
                      << "Usage: ApexSenseBridge audio-test-tone [--virtual] "
                         "[--device ID] [--seconds 1..10] [--json]\n";
            return 1;
        }
    }
    if (virtualDualSense && deviceExplicit) {
        std::cerr << "--virtual and --device are mutually exclusive.\n";
        return 1;
    }
    if (virtualDualSense) {
        options.deviceMode = asb::platform::AudioTestDeviceMode::VirtualDualSense;
    }

    asb::platform::AudioTestToneResult result;
    std::string error;
    const bool ok = asb::platform::playAudioTestTone(options, result, error);
    if (json) {
        if (ok) {
            std::cout << "{\"ok\": true, \"device\": \"" << jsonEscape(result.deviceName)
                      << "\", \"frames\": " << result.frames << "}" << std::endl;
        } else {
            std::cout << "{\"ok\": false, \"error\": \"" << jsonEscape(error)
                      << "\"}" << std::endl;
        }
    } else if (ok) {
        std::cout << "Played a stereo test tone on " << result.deviceName
                  << " (" << result.frames << " frames).\n";
    } else {
        std::cerr << "Audio output test failed: " << error << '\n';
    }
    return ok ? 0 : 3;
}

int commandAudioTestMic(int argc, char** argv) {
    asb::platform::AudioTestMicrophoneOptions options;
    bool json = false;
    bool virtualDualSense = false;
    bool deviceExplicit = false;
    for (int index = 2; index < argc; ++index) {
        const std::string_view option = argv[index];
        if (option == "--json" || option == "--stream") {
            json = true;
        } else if (option == "--virtual") {
            virtualDualSense = true;
        } else if (option == "--device" && index + 1 < argc) {
            options.deviceId = argv[++index];
            deviceExplicit = true;
        } else if (option == "--seconds" && index + 1 < argc) {
            try {
                options.seconds = static_cast<unsigned>(
                    std::clamp(std::stoul(argv[++index]), 1UL, 15UL));
            } catch (...) {
                std::cerr << "--seconds expects a number from 1 to 15.\n";
                return 1;
            }
        } else {
            std::cerr << "Unknown audio-test-mic option: " << option << "\n"
                      << "Usage: ApexSenseBridge audio-test-mic [--virtual] "
                         "[--device ID] [--seconds 1..15] [--json] [--stream]\n";
            return 1;
        }
    }
    if (virtualDualSense && deviceExplicit) {
        std::cerr << "--virtual and --device are mutually exclusive.\n";
        return 1;
    }
    if (virtualDualSense) {
        options.deviceMode = asb::platform::AudioTestDeviceMode::VirtualDualSense;
    }

    const auto onLevel = [json](const asb::platform::AudioTestMicrophoneLevel& level) {
        if (json) {
            std::ostringstream line;
            line << std::fixed << std::setprecision(6)
                 << "{\"type\": \"level\", \"rms\": " << level.rms
                 << ", \"peak\": " << level.peak
                 << ", \"elapsed_ms\": " << level.elapsedMilliseconds << "}";
            std::cout << line.str() << std::endl;
        } else {
            std::cout << "level rms=" << std::fixed << std::setprecision(4)
                      << level.rms << " peak=" << level.peak
                      << " elapsed_ms=" << level.elapsedMilliseconds << '\n';
        }
    };

    asb::platform::AudioTestMicrophoneResult result;
    std::string error;
    const bool ok = asb::platform::captureAudioTestMicrophone(options, onLevel, result, error);
    if (json) {
        std::ostringstream line;
        line << std::fixed << std::setprecision(6);
        if (ok) {
            line << "{\"type\": \"summary\", \"ok\": true, \"device\": \""
                 << jsonEscape(result.deviceName) << "\", \"frames\": " << result.frames
                 << ", \"peak\": " << result.peak << ", \"rms\": " << result.rms << "}";
        } else {
            line << "{\"type\": \"error\", \"ok\": false, \"error\": \""
                 << jsonEscape(error) << "\"}";
        }
        std::cout << line.str() << std::endl;
    } else if (ok) {
        std::cout << "Microphone test finished on " << result.deviceName
                  << ": " << result.frames << " frames, peak=" << std::fixed
                  << std::setprecision(4) << result.peak << ", rms=" << result.rms << '\n';
    } else {
        std::cerr << "Microphone test failed: " << error << '\n';
    }
    return ok ? 0 : 3;
}

int commandDryRun() {
    asb::TriggerEffect effect{};
    effect.side = asb::TriggerSide::Right;
    effect.mode = asb::TriggerMode::Race;
    effect.start = 70;
    effect.p1 = 30;
    effect.matchInput = false;

    const auto report = asb::flydigi::buildForceTrigger(effect);
    for (std::size_t i = 0; i < report.size(); ++i) {
        if (i != 0 && i % 16 == 0) {
            std::cout << '\n';
        }
        std::cout << std::hex << std::uppercase << std::setw(2) << std::setfill('0')
                  << static_cast<int>(report[i]) << ' ';
    }
    std::cout << std::dec << "\n";
    return 0;
}

int commandIdentify(int argc, char** argv) {
    std::string error;
    auto device = openSelected(argc, argv, error);
    if (!device) {
        std::cerr << "Identity check failed: " << error << '\n';
        return 3;
    }

    const auto& identity = device->identity();
    std::cout << "Verified: " << identity->describe() << '\n'
              << "Connection: " << (identity->isWired() ? "wired" : "dongle")
              << " (raw " << static_cast<unsigned int>(identity->connectionTypeRaw()) << ")\n";
    if (identity->hasBatteryLevel()) {
        std::cout << "Battery level: "
                  << static_cast<unsigned int>(identity->batteryLevel())
                  << " (" << static_cast<unsigned int>(identity->batteryPercent()) << "%)"
                  << (identity->isCharging() ? " (charging)" : "") << '\n';
    } else if (identity->isApex6()) {
        std::cout << "Battery level: not reported by the controller\n";
    }
    std::cout << "Adaptive triggers: ";
    const auto apex4Capability =
        asb::flydigi::classifyApex4TriggerInterface(device->info());
    if (apex4Capability ==
        asb::flydigi::Apex4TriggerInterfaceCapability::Degraded32Byte) {
        std::cout << "partial (degraded 32-byte Apex 4 interface; LT may work, RT unavailable)\n"
                  << "Action: reconnect the controller/receiver until this command reports "
                     "the full 64-byte Apex 4 interface.\n";
    } else if (apex4Capability ==
               asb::flydigi::Apex4TriggerInterfaceCapability::Full64Byte) {
        std::cout << "yes (full 64-byte Apex 4 interface)\n";
    } else {
        std::cout << (identity->supportsAdaptiveTriggers() ? "yes" : "no") << '\n';
    }
    std::cout
              << "Realtime voice-coil haptics: "
              << (identity->supportsRealtimeHaptics() ? "yes" : "no") << '\n';
    return 0;
}

namespace {

// XInput motor state is separate from the vendor haptic stream. A launcher
// (for example Steam's vibration test) can leave XInput motors latched; clear
// both paths when the user asks to stop the vibration.
void zeroXInputRumbleForClear() noexcept {
#ifdef _WIN32
    HMODULE library = LoadLibraryW(L"xinput1_4.dll");
    if (library == nullptr) library = LoadLibraryW(L"xinput1_3.dll");
    if (library == nullptr) return;
    struct Vibration {
        std::uint16_t left;
        std::uint16_t right;
    };
    using SetState = DWORD(WINAPI*)(DWORD, Vibration*);
    const auto setState = reinterpret_cast<SetState>(
        GetProcAddress(library, "XInputSetState"));
    if (setState != nullptr) {
        for (DWORD index = 0; index < 4; ++index) {
            Vibration vibration{};
            (void)setState(index, &vibration);
        }
    }
    FreeLibrary(library);
#endif
}

} // namespace

int commandClear(int argc, char** argv) {
    zeroXInputRumbleForClear();
    std::string error;
    auto device = openSelected(argc, argv, error);
    if (!device) {
        std::cerr << "Error: " << error << "\n";
        return 3;
    }
    if (device->identity() && device->identity()->isApex6()) {
        if (!device->disableApex6Haptics(error)) {
            std::cerr << "Error while stopping Apex 6 haptics: " << error << '\n';
            return 4;
        }
        std::cout << "Apex 6 trigger and grip haptics stopped.\n";
        zeroXInputRumbleForClear();
        return 0;
    }
    std::string triggerError;
    std::string rumbleError;
    const bool triggersCleared = device->clearAll(triggerError);
    const bool rumbleStopped = device->stopRumble(rumbleError);
    if (!triggersCleared || !rumbleStopped) {
        std::cerr << "Error while clearing APEX effects:";
        if (!triggersCleared) std::cerr << " triggers=" << triggerError;
        if (!rumbleStopped) std::cerr << " rumble=" << rumbleError;
        std::cerr << '\n';
        return 4;
    }
    std::cout << "LT and RT reset to Normal; grip rumble stopped.\n";
    zeroXInputRumbleForClear();
    return 0;
}

int runTestRt(asb::flydigi::Apex5Device& device) {
    std::string error;
    std::cout << "Using: " << narrowAscii(device.info().product) << " ("
              << hex16(device.info().vendorId) << ':' << hex16(device.info().productId) << ")\n";
    std::cout << "Applying a GENTLE RT resistance for about 1.5 seconds...\n";

    asb::TriggerResetGuard resetOnExit(device);

    // Exercise the same DualSense -> raw FORCEADAPT path as bridge-triggers.
    std::array<std::uint8_t, 11> dualSenseEffect{};
    dualSenseEffect[0] = 1;  // DualSense feedback/resistance
    dualSenseEffect[1] = 70; // start
    dualSenseEffect[2] = 30; // intentionally gentle resistance
    const auto translated = asb::dualsense::translateAdaptiveTrigger(
        asb::TriggerSide::Right, dualSenseEffect, 0);
    if (!translated || !device.setTriggerRaw(*translated, error)) {
        std::cerr << "Write failed: " << error << "\n";
        return 4;
    }

    constexpr auto duration = std::chrono::milliseconds(1500);
    constexpr auto slice = std::chrono::milliseconds(25);
    auto elapsed = std::chrono::milliseconds::zero();
    while (elapsed < duration && !g_stopRequested.load(std::memory_order_relaxed)) {
        std::this_thread::sleep_for(slice);
        elapsed += slice;
    }

    if (!device.clearAll(error)) {
        std::cerr << "WARNING: automatic reset write failed: " << error << "\n"
                  << "Open Flydigi Space Station and set both triggers to Normal before continuing.\n";
        return 5;
    }
    resetOnExit.dismiss();

    std::cout << "RT reset to Normal.\n"
              << "If you felt a resistance begin part-way through RT, the Windows -> APEX FORCEADAPT path works.\n";
    return 0;
}

int commandTestRt(int argc, char** argv) {
    std::string error;
    auto device = openSelected(argc, argv, error);
    if (!device) {
        std::cerr << "Error: " << error << "\n";
        return 3;
    }
    return runTestRt(*device);
}

namespace {

asb::dualsense::Apex6TestEffect apex6TestEffectForMode(std::string_view mode) {
    using asb::dualsense::Apex6TestEffect;
    if (mode == "normal" || mode == "off" || mode == "clear") return Apex6TestEffect::Off;
    if (mode == "weapon" || mode == "break" || mode == "sniper" || mode == "snap") {
        return Apex6TestEffect::Weapon;
    }
    if (mode == "vibration" || mode == "rattle" || mode == "recoil") {
        return Apex6TestEffect::Vibration;
    }
    if (mode == "bow") return Apex6TestEffect::Bow;
    return Apex6TestEffect::Resistance;
}

unsigned g_apex6TestSampleRate = 1000;
bool g_apex6TestRouteGrips = false;
bool g_apex6TestEmulateClears = false;
unsigned g_apex6TestEmulateRumble = 0;
unsigned g_apex6TestRumbleOnShot = 0;
unsigned g_apex6TestRumbleAutoMs = 0;
unsigned g_apex6TestPresetDrive = 0;
unsigned g_apex6TestVibrationHz = 0;
double g_apex6TestPresetHz = 0.0;
int g_apex6TestRumbleLeft = -1;
int g_apex6TestRumbleRight = -1;
unsigned g_apex6TestGripDuck = 0;
asb::dualsense::Apex6DualPolicy g_apex6DualPolicy = asb::dualsense::kApex6DefaultDualPolicy;
std::string g_apex6DualLeft = "vibration";
std::string g_apex6DualRight = "weapon";
unsigned g_apex6DualLeftHz = 60;
unsigned g_apex6DualRightHz = 0;
bool g_apex6DualBlind = false;
std::string g_apex6TestStopFile;

std::optional<std::array<std::uint8_t, 11>> parseTestEffectBytes(std::string text) {
    for (auto& ch : text) {
        if (ch == ',' || ch == ';') ch = ' ';
    }
    std::istringstream input(text);
    std::array<std::uint8_t, 11> bytes{};
    std::size_t count = 0;
    std::string token;
    while (input >> token) {
        if (count >= bytes.size()) return std::nullopt;
        try {
            std::size_t parsed = 0;
            const auto value = std::stoul(token, &parsed, 0);
            if (parsed != token.size() || value > 255) return std::nullopt;
            bytes[count++] = static_cast<std::uint8_t>(value);
        } catch (...) {
            return std::nullopt;
        }
    }
    if (count != bytes.size()) return std::nullopt;
    return bytes;
}

bool apex6TestStopRequested() {
    if (g_apex6TestStopFile.empty()) return false;
    std::error_code ec;
    return std::filesystem::exists(g_apex6TestStopFile, ec);
}

void applyApex6DualEffect(asb::dualsense::Apex6HapticBridge& bridge, asb::TriggerSide side,
                          const std::string& name, unsigned hertz, unsigned level,
                          std::optional<std::uint8_t> start, std::optional<std::uint8_t> force) {
    if (const auto preset = asb::dualsense::apex6WeaponPresetFromName(name)) {
        bridge.setDiagnosticEffect(side, asb::dualsense::makeApex6WeaponPreset(*preset, level, start));
        return;
    }
    auto bytes = asb::dualsense::makeApex6TestTriggerEffect(apex6TestEffectForMode(name), level, start, force);
    if (bytes[0] == 0x26 && hertz != 0) bytes[9] = static_cast<std::uint8_t>((std::min)(hertz, 255U));
    asb::dualsense::DualSenseFeedback feedback{};
    feedback.enableBits1 = side == asb::TriggerSide::Left ? 0x08 : 0x04;
    (side == asb::TriggerSide::Left ? feedback.leftTriggerEffect : feedback.rightTriggerEffect) = bytes;
    bridge.handle(feedback);
}

int runApex6TestTrigger(asb::flydigi::Apex5Device& device,
                        const std::vector<asb::TriggerSide>& targets,
                        std::string_view mode,
                        unsigned int level,
                        std::optional<std::uint8_t> customStart,
                        std::optional<std::uint8_t> customForce,
                        unsigned long seconds,
                        bool forceSweep,
                        unsigned strength,
                        const std::optional<asb::dualsense::Apex6TriggerCustomProfile>&
                            customProfile = std::nullopt,
                        const std::optional<std::array<std::uint8_t, 11>>&
                            rawEffect = std::nullopt,
                        const std::vector<asb::dualsense::Apex6TriggerCustomProfile>&
                            mixProfiles = {}) {
    constexpr std::uint8_t kLeftTriggerEnable = 0x08;
    constexpr std::uint8_t kRightTriggerEnable = 0x04;
    constexpr auto kLiveStartupTimeout = std::chrono::milliseconds(1000);
    constexpr auto kLiveWaitSlice = std::chrono::milliseconds(20);
    constexpr auto kSweepSlice = std::chrono::milliseconds(10);

    std::string error;
    const auto preset = asb::dualsense::apex6WeaponPresetFromName(mode);
    const auto effect = apex6TestEffectForMode(mode);
    if (!customProfile && !rawEffect && mixProfiles.empty() && !preset &&
        effect == asb::dualsense::Apex6TestEffect::Off && mode != "dual") {
        std::cout << "Apex 6 trigger test: Normal requested, no effect to play.\n";
        return 0;
    }
    asb::dualsense::Apex6HapticBridge bridge(device, {}, g_apex6TestRouteGrips, strength, 100, 100, g_apex6TestGripDuck, 100,
                                             g_apex6TestSampleRate);
    bridge.updateTriggerPositions(0, 0);
    const bool dual = mode == "dual";
    if (rawEffect) {
        asb::dualsense::Apex6TriggerDecodeError decodeError{};
        const auto decoded = asb::dualsense::decodeApex6TriggerEffect(
            asb::TriggerSide::Right, *rawEffect, 0, &decodeError);
        if (!decoded || decoded->type == asb::dualsense::Apex6TriggerType::Off) {
            std::cerr << "Recorded trigger bytes are not a playable effect.\n";
            return 4;
        }
        for (const auto targetSide : targets) bridge.setDiagnosticEffect(targetSide, *decoded);
        std::cout << "Recorded native trigger effect:";
        for (const auto byte : *rawEffect) {
            std::cout << ' ' << std::hex << std::setw(2) << std::setfill('0')
                      << static_cast<unsigned int>(byte) << std::dec;
        }
        std::cout << ".\n";
    } else if (!mixProfiles.empty()) {
        std::vector<asb::dualsense::Apex6TriggerEffect> effects;
        effects.reserve(mixProfiles.size());
        for (const auto& profile : mixProfiles) {
            effects.push_back(asb::dualsense::makeApex6CustomTriggerProfileEffect(profile));
        }
        for (const auto targetSide : targets) {
            bridge.setDiagnosticEffectMix(targetSide, effects);
        }
        std::cout << "Custom trigger mix: " << effects.size() << " tracks";
        for (const auto& profile : mixProfiles) {
            std::cout << " 0x" << std::hex << static_cast<unsigned>(profile.mode) << std::dec;
        }
        std::cout << ".\n";
    } else if (customProfile) {
        const auto customEffect =
            asb::dualsense::makeApex6CustomTriggerProfileEffect(*customProfile);
        for (const auto targetSide : targets) bridge.setDiagnosticEffect(targetSide, customEffect);
        const auto& custom = customProfile->customization;
        std::cout << "Custom trigger effect: mode=0x" << std::hex
                  << static_cast<unsigned>(customProfile->mode) << std::dec
                  << ", start " << custom.startPercent
                  << "%, end " << custom.clickPercent
                  << "%, medium " << custom.mediumDrive
                  << ", click drive " << custom.clickDrive
                  << ", frequency " << custom.frequency
                  << ", shape " << static_cast<unsigned>(custom.shape)
                  << ", effects " << custom.effects.size() << ".\n";
    } else if (dual) {
        bridge.setDualPolicy(g_apex6DualPolicy);
        applyApex6DualEffect(bridge, asb::TriggerSide::Left, g_apex6DualLeft, g_apex6DualLeftHz, level,
                             customStart, customForce);
        applyApex6DualEffect(bridge, asb::TriggerSide::Right, g_apex6DualRight, g_apex6DualRightHz, level,
                             std::nullopt, std::nullopt);
        std::cout << "Dual trigger test: LT " << g_apex6DualLeft << ", RT " << g_apex6DualRight
                  << ". Hold LT and press RT repeatedly.\n";
        if (!g_apex6DualBlind) {
            std::cout << "Dual policy: " << asb::dualsense::apex6DualPolicyName(g_apex6DualPolicy) << '\n';
        }
    } else if (preset) {
        auto presetEffect = asb::dualsense::makeApex6WeaponPreset(*preset, level, customStart);
        if (g_apex6TestPresetDrive != 0 || g_apex6TestPresetHz > 0.0) {
            const bool train = presetEffect.type == asb::dualsense::Apex6TriggerType::Rhythm;
            auto& shape = train ? presetEffect.rhythm.pulse : presetEffect.impact;
            if (g_apex6TestPresetDrive != 0) {
                const auto drive = static_cast<std::uint8_t>((std::min)(g_apex6TestPresetDrive, 255U));
                if (train) presetEffect.rhythm.drive = drive; else presetEffect.impactDrive = drive;
            }
            if (g_apex6TestPresetHz > 0.0) {
                for (std::size_t index = 0; index < shape.segmentCount; ++index) {
                    shape.segments[index].frequency = g_apex6TestPresetHz;
                }
            }
        }
        for (const auto targetSide : targets) bridge.setDiagnosticEffect(targetSide, presetEffect);
        std::cout << "Preset " << asb::dualsense::apex6WeaponPresetName(*preset)
                  << (asb::dualsense::apex6WeaponPresetIsTrain(*preset)
                          ? ": rhythmic train from position " : ": one-shot at position ")
                  << static_cast<unsigned int>(
                         presetEffect.type == asb::dualsense::Apex6TriggerType::Rhythm
                             ? presetEffect.rhythm.activeFrom : presetEffect.triggerPosition)
                  << " (0..255).\n";
    } else {
        auto bytes = asb::dualsense::makeApex6TestTriggerEffect(
            effect, level, customStart, customForce);
        if (mode == "cod") bytes = {0x25, 0x90, 0x00, 0x02, 0, 0, 0, 0, 0, 0, 0};
        if (mode == "codauto") bytes = {0x26, 0xF0, 0x03, 0x00, 0xB0, 0x6D, 0x1B, 0, 0, 12, 0};
        if (mode == "codauto3") bytes = {0x26, 0xF0, 0x03, 0x00, 0x20, 0x49, 0x12, 0, 0, 12, 0};
        if (mode == "cod1") bytes = {0x25, 0x90, 0x00, 0x00, 0, 0, 0, 0, 0, 0, 0};
        if (mode == "spider") bytes = {0x21, 0x00, 0x02, 0, 0, 0, 0, 0, 0, 0, 0};
        if (mode == "spidercombo") bytes = {0x26, 0xFF, 0x03, 73, 146, 36, 9, 0, 0, 180, 0};
        if (mode == "codauto1") bytes = {0x26, 0xF0, 0x03, 0x00, 0x00, 0x00, 0x00, 0, 0, 12, 0};
        if (g_apex6TestVibrationHz != 0 && bytes[0] == 0x26) {
            bytes[9] = static_cast<std::uint8_t>((std::min)(g_apex6TestVibrationHz, 255U));
        }
        asb::dualsense::DualSenseFeedback feedback{};
        for (const auto targetSide : targets) {
            if (targetSide == asb::TriggerSide::Left) {
                feedback.enableBits1 = static_cast<std::uint8_t>(feedback.enableBits1 | kLeftTriggerEnable);
                feedback.leftTriggerEffect = bytes;
            } else {
                feedback.enableBits1 = static_cast<std::uint8_t>(feedback.enableBits1 | kRightTriggerEnable);
                feedback.rightTriggerEffect = bytes;
            }
        }
        if (mode == "spidercombo") {
            asb::dualsense::DualSenseFeedback resistance{};
            resistance.enableBits1 = static_cast<std::uint8_t>(kRightTriggerEnable);
            resistance.rightTriggerEffect = {0x21, 0x00, 0x02, 0, 0, 0, 0, 0, 0, 0, 0};
            bridge.handle(resistance);
        }
        bridge.handle(feedback);
    }

    std::unique_ptr<asb::platform::PhysicalInputSource> input;
    std::string inputError;
    if (!forceSweep) {
        input = asb::platform::openPhysicalInputSource(device.info(), std::nullopt, inputError);
    }
    if (!bridge.start(error)) {
        std::cerr << "Could not start the Apex 6 trigger test: " << error << '\n';
        return 4;
    }

    bool live = input != nullptr;
    if (live) {
        std::cout << "Trigger position: live. Press and release the trigger during the test.\n";
    } else if (forceSweep) {
        std::cout << "Trigger position: scripted sweep (requested).\n";
    } else {
        std::cout << "Trigger position: scripted sweep (live position unavailable"
                  << (inputError.empty() ? "" : ": " + inputError) << ").\n";
    }

    const bool emulate =
        (g_apex6TestEmulateClears || g_apex6TestEmulateRumble != 0 ||
         g_apex6TestRumbleLeft > 0 || g_apex6TestRumbleRight > 0);
    asb::dualsense::DualSenseFeedback emulatedEffect{};
    emulatedEffect.enableBits1 = static_cast<std::uint8_t>(kLeftTriggerEnable | kRightTriggerEnable);
    emulatedEffect.leftTriggerEffect = {0x05};
    emulatedEffect.rightTriggerEffect = mode == "codauto"
        ? std::array<std::uint8_t, 11>{0x26, 0xF0, 0x03, 0x00, 0xB0, 0x6D, 0x1B, 0, 0, 12, 0}
        : mode == "codauto1"
        ? std::array<std::uint8_t, 11>{0x26, 0xF0, 0x03, 0x00, 0x00, 0x00, 0x00, 0, 0, 12, 0}
        : mode == "cod1"
        ? std::array<std::uint8_t, 11>{0x25, 0x90, 0x00, 0x00, 0, 0, 0, 0, 0, 0, 0}
        : mode == "codauto3"
        ? std::array<std::uint8_t, 11>{0x26, 0xF0, 0x03, 0x00, 0x20, 0x49, 0x12, 0, 0, 12, 0}
        : std::array<std::uint8_t, 11>{0x25, 0x90, 0x00, 0x02, 0, 0, 0, 0, 0, 0, 0};
    asb::dualsense::DualSenseFeedback emulatedClear{};
    emulatedClear.enableBits1 = 0xFC;
    auto lastEmulated = std::chrono::steady_clock::now();
    bool emulatedClearPending = false;
    bool rumbleSent = false;
    auto lastRumbleSend = std::chrono::steady_clock::now();
    std::uint64_t lastWeaponBreaks = 0;
    auto rumbleUntil = std::chrono::steady_clock::now();
    std::uint8_t latestRight = 0;
    unsigned presses = 0;
    bool highPress = false;
    const auto startedAt = std::chrono::steady_clock::now();
    const bool continuous = seconds == 0;
    const auto deadline = startedAt + std::chrono::seconds(continuous ? 1 : seconds);
    auto sweepOrigin = std::chrono::milliseconds::zero();
    bool receivedLive = false;
    std::uint8_t maxLeft = 0;
    std::uint8_t maxRight = 0;
    while ((continuous || std::chrono::steady_clock::now() < deadline) &&
           !g_stopRequested.load(std::memory_order_relaxed) &&
           !apex6TestStopRequested() &&
           !bridge.failed()) {
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - startedAt);
        if (emulate) {
            const auto now = std::chrono::steady_clock::now();
            if (g_apex6TestEmulateClears && emulatedClearPending &&
                now - lastEmulated >= std::chrono::milliseconds(17)) {
                bridge.handle(emulatedClear);
                emulatedClearPending = false;
            } else if (!emulatedClearPending && now - lastEmulated >= std::chrono::milliseconds(35)) {
                if (mode == "cod" || mode == "cod1" || mode == "codauto" || mode == "codauto1" || mode == "codauto3") bridge.handle(emulatedEffect);
                emulatedClearPending = g_apex6TestEmulateClears;
                lastEmulated = now;
            }
            const auto clampRumble = [](int value) {
                return static_cast<std::uint8_t>((std::clamp)(value, 0, 255));
            };
            const int rumbleBase = static_cast<int>(g_apex6TestEmulateRumble);
            const int rumbleLeftValue = g_apex6TestRumbleLeft >= 0 ? g_apex6TestRumbleLeft : rumbleBase;
            const int rumbleRightValue = g_apex6TestRumbleRight >= 0 ? g_apex6TestRumbleRight : rumbleBase;
            if (rumbleLeftValue != 0 || rumbleRightValue != 0) {
                bool pressed = latestRight >= 100;
                if (g_apex6TestRumbleOnShot) {
                    const auto breaks = bridge.stats().weaponBreaks;
                    if (breaks != lastWeaponBreaks) {
                        lastWeaponBreaks = breaks;
                        rumbleUntil = now + std::chrono::milliseconds(g_apex6TestRumbleOnShot);
                    }
                    pressed = now < rumbleUntil;
                }
                if (pressed && g_apex6TestRumbleAutoMs != 0) {
                    const auto phase = static_cast<unsigned>(
                        std::chrono::duration_cast<std::chrono::milliseconds>(now - startedAt).count()) %
                        g_apex6TestRumbleAutoMs;
                    pressed = phase < g_apex6TestRumbleAutoMs / 2;
                }
                if (pressed != rumbleSent ||
                    (pressed && now - lastRumbleSend >= std::chrono::milliseconds(35))) {
                    asb::dualsense::DualSenseFeedback rumble{};
                    rumble.enableBits1 = 0x01;
                    rumble.rumbleLeft = pressed ? clampRumble(rumbleLeftValue) : static_cast<std::uint8_t>(0);
                    rumble.rumbleRight = pressed ? clampRumble(rumbleRightValue) : static_cast<std::uint8_t>(0);
                    bridge.handle(rumble);
                    rumbleSent = pressed;
                    lastRumbleSend = now;
                }
            }
        }
        if (live) {
            asb::dualsense::DualSenseInputState state{};
            std::string readError;
            const auto status = input->waitForState(state, kLiveWaitSlice, readError);
            if (status == asb::platform::PhysicalInputStatus::State) {
                receivedLive = true;
                maxLeft = (std::max)(maxLeft, state.l2);
                maxRight = (std::max)(maxRight, state.r2);
                latestRight = state.r2;
                if (state.r2 >= 180 && !highPress) { ++presses; highPress = true; }
                if (state.r2 <= 100) highPress = false;
                bridge.updateTriggerPositions(state.l2, state.r2);
            } else if (status != asb::platform::PhysicalInputStatus::Timeout) {
                std::cout << "Live trigger position stopped (" << readError
                          << "); using the scripted sweep.\n";
                live = false;
                sweepOrigin = elapsed;
            } else if (!receivedLive && elapsed >= kLiveStartupTimeout) {
                std::cout << "No live trigger data; using the scripted sweep.\n";
                live = false;
                sweepOrigin = elapsed;
            }
        } else {
            const auto position = asb::dualsense::apex6TestSweepPosition(
                static_cast<std::uint64_t>((elapsed - sweepOrigin).count()));
            bridge.updateTriggerPositions(position, position);
            std::this_thread::sleep_for(kSweepSlice);
        }
    }
    input.reset();
    if (!bridge.stop(error)) {
        std::cerr << "WARNING: Apex 6 trigger stop failed: " << error << '\n';
        return 5;
    }
    if (bridge.failed()) {
        std::cerr << "Apex 6 trigger stream failed: " << bridge.error() << '\n';
        return 4;
    }
    const auto stats = bridge.stats();
    std::cout << "Apex 6 trigger summary: frames=" << stats.framesWritten
              << " weapon_breaks=" << stats.weaponBreaks
              << " bow_breaks=" << stats.bowBreaks
              << " left_frames=" << stats.leftTriggerFrames
              << " right_frames=" << stats.rightTriggerFrames
              << " both_frames=" << stats.bothTriggerFrames
              << " retargets=" << stats.triggerRetargets
              << " write_failures=" << stats.writeFailures
              << " deadline_overruns=" << stats.deadlineOverruns << " presses=" << presses << '\n';
    if (dual) {
        const auto frames = stats.framesWritten == 0 ? 1 : stats.framesWritten;
        std::cout << "Apex 6 dual summary: policy=" << asb::dualsense::apex6DualPolicyName(stats.dualPolicy)
                  << " dual_blocks=" << stats.dualTriggerBlocks
                  << " episodes=" << stats.dualEpisodes
                  << " mix_frames=" << stats.dualMixFrames
                  << " mix_clipped=" << stats.dualMixClippedSamples
                  << " burst=" << stats.dualBurstSwitches
                  << " returns=" << stats.dualReturns
                  << " new_effect=" << stats.dualOnsetSwitches
                  << " yield=" << stats.dualYieldSwitches
                  << " owner_changes=" << stats.dualOwnerChanges
                  << " fw_blocks=" << stats.dualFirmwareBlocks
                  << " fw_entries=" << stats.dualFirmwareEntries
                  << " fw_exits=" << stats.dualFirmwareExits
                  << " fw_refreshes=" << stats.dualFirmwareRefreshes
                  << " fw_writes=" << stats.dualFirmwareWrites
                  << " fw_write_us=" << stats.dualFirmwareWriteUs
                  << " fw_deferred=" << stats.dualFirmwareDeferred
                  << " fw_unmapped=" << stats.dualFirmwareUnmapped
                  << " average_write_us=" << stats.totalWriteDurationUs / frames
                  << " maximum_write_us=" << stats.maximumWriteDurationUs << '\n';
    }
    if (receivedLive) {
        std::cout << "Live trigger travel seen: left max "
                  << static_cast<unsigned int>(maxLeft) << ", right max "
                  << static_cast<unsigned int>(maxRight) << " (0..255).\n";
        if (maxLeft == 0 && maxRight == 0) {
            std::cout << "The trigger was not pressed; press it during the test, or add --sweep.\n";
        }
    }
    std::cout << "Apex 6 trigger haptics stopped.\n";
    return 0;
}

} // namespace

int runTestTrigger(asb::flydigi::Apex5Device& device,
                   std::string_view side,
                   std::string_view mode,
                   unsigned int level,
                   std::optional<std::uint8_t> customStart,
                   std::optional<std::uint8_t> customForce,
                   unsigned long seconds,
                   bool forceSweep,
                   unsigned apex6Strength,
                   const std::optional<asb::dualsense::Apex6TriggerCustomProfile>&
                       customProfile = std::nullopt,
                   const std::optional<std::array<std::uint8_t, 11>>&
                       rawEffect = std::nullopt,
                   const std::vector<asb::dualsense::Apex6TriggerCustomProfile>&
                       mixProfiles = {}) {
    std::string error;
    std::cout << "Using: " << narrowAscii(device.info().product) << " ("
              << hex16(device.info().vendorId) << ':' << hex16(device.info().productId) << ")\n";

    std::vector<asb::TriggerSide> targets;
    if (side == "lt" || side == "left" || side == "l2") {
        targets.push_back(asb::TriggerSide::Left);
    } else if (side == "rt" || side == "right" || side == "r2") {
        targets.push_back(asb::TriggerSide::Right);
    } else {
        targets.push_back(asb::TriggerSide::Left);
        targets.push_back(asb::TriggerSide::Right);
    }

    std::string_view legacyMode = mode;
    if (const auto preset = asb::dualsense::apex6WeaponPresetFromName(mode)) {
        legacyMode = asb::dualsense::apex6WeaponPresetIsTrain(*preset) ? "vibration" : "weapon";
    }

    asb::ForceTriggerCommand cmd{};
    if (legacyMode == "normal" || legacyMode == "off" || legacyMode == "clear") {
        cmd.mode = asb::TriggerMode::Normal;
    } else if (legacyMode == "weapon" || legacyMode == "break" || legacyMode == "sniper") {
        cmd.mode = asb::TriggerMode::SniperBreak;
        std::uint8_t s = customStart.value_or(level == 1 ? 60 : (level == 2 ? 40 : (level == 3 ? 25 : 10)));
        std::uint8_t f = customForce.value_or(level == 1 ? 40 : (level == 2 ? 90 : (level == 3 ? 160 : 230)));
        std::uint8_t snap = level == 1 ? 60 : (level == 2 ? 130 : (level == 3 ? 200 : 255));
        cmd.params = {s, f, snap, 0, 0};
    } else if (legacyMode == "vibration" || legacyMode == "rattle" || legacyMode == "recoil") {
        cmd.mode = asb::TriggerMode::RecoilRattle;
        std::uint8_t freq = level == 1 ? 10 : (level == 2 ? 20 : (level == 3 ? 30 : 40));
        std::uint8_t str = level == 1 ? 30 : (level == 2 ? 60 : (level == 3 ? 100 : 150));
        cmd.params = {freq, 1, str, 0, 0};
    } else if (legacyMode == "bow") {
        cmd.mode = asb::TriggerMode::Race;
        std::uint8_t s = customStart.value_or(level == 1 ? 40 : (level == 2 ? 25 : (level == 3 ? 15 : 5)));
        std::uint8_t f = customForce.value_or(level == 1 ? 40 : (level == 2 ? 90 : (level == 3 ? 160 : 230)));
        cmd.params = {s, f, 0, 0, 0};
    } else { // default: resistance / race
        cmd.mode = asb::TriggerMode::Race;
        std::uint8_t s = customStart.value_or(level == 1 ? 60 : (level == 2 ? 40 : (level == 3 ? 20 : 5)));
        std::uint8_t f = customForce.value_or(level == 1 ? 30 : (level == 2 ? 80 : (level == 3 ? 160 : 240)));
        cmd.params = {s, f, 0, 0, 0};
    }

    std::cout << "Applying " << mode << " (level " << level << ") on " << side;
    if (seconds == 0 && (customProfile || rawEffect || !mixProfiles.empty())) {
        std::cout << " continuously until stopped...\n";
    } else {
        std::cout << " for " << seconds << "s...\n";
    }

    if (device.identity() && device.identity()->isApex6()) {
        if (seconds == 0 && !customProfile && !rawEffect && mixProfiles.empty()) {
            std::cerr << "Apex 6 realtime trigger tests require a bounded --seconds duration.\n";
            return 4;
        }
        return runApex6TestTrigger(device, targets, mode, level, customStart,
                                   customForce, seconds, forceSweep, apex6Strength,
                                   customProfile, rawEffect, mixProfiles);
    }
    if (customProfile || rawEffect || !mixProfiles.empty()) {
        std::cerr << "Custom trigger profiles require an APEX 6 Pro.\n";
        return 4;
    }

    asb::TriggerResetGuard resetOnExit(device);

    std::optional<std::array<std::uint8_t, 11>> nativeEffect;
    if (mode == "spider-feedback") {
        nativeEffect = std::array<std::uint8_t, 11>{0x21, 0x00, 0x02, 0, 0, 0, 0, 0, 0, 0, 0};
    } else if (mode == "spider-vibration") {
        nativeEffect = std::array<std::uint8_t, 11>{0x26, 0xFF, 0x03, 73, 146, 36, 9, 0, 0, 180, 0};
    }
    for (auto targetSide : targets) {
        cmd.side = targetSide;
        if (nativeEffect) {
            const auto translated = asb::dualsense::translateAdaptiveTrigger(targetSide, *nativeEffect, 0);
            if (!translated) {
                std::cerr << "The native effect could not be translated.\n";
                return 4;
            }
            cmd = *translated;
            std::cout << "Native effect translated to mode " << static_cast<unsigned>(cmd.mode)
                      << " params " << static_cast<unsigned>(cmd.params[0]) << ' '
                      << static_cast<unsigned>(cmd.params[1]) << ' '
                      << static_cast<unsigned>(cmd.params[2]) << ' '
                      << static_cast<unsigned>(cmd.params[3]) << ' '
                      << static_cast<unsigned>(cmd.params[4]) << '\n';
        }
        if (!device.setTriggerRaw(cmd, error)) {
            std::cerr << "Write failed for " << (targetSide == asb::TriggerSide::Left ? "LT" : "RT") << ": " << error << "\n";
            return 4;
        }
    }

    if (seconds > 0) {
        const auto duration = std::chrono::seconds(seconds);
        constexpr auto slice = std::chrono::milliseconds(25);
        auto elapsed = std::chrono::milliseconds::zero();
        while (elapsed < duration && !g_stopRequested.load(std::memory_order_relaxed)) {
            std::this_thread::sleep_for(slice);
            elapsed += slice;
        }

        if (!device.clearAll(error)) {
            std::cerr << "WARNING: automatic reset write failed: " << error << "\n";
            return 5;
        }
        resetOnExit.dismiss();
        std::cout << "Triggers reset to Normal.\n";
    } else {
        resetOnExit.dismiss();
        std::cout << "Triggers armed (hold mode until clear).\n";
    }
    return 0;
}

int commandTestTrigger(int argc, char** argv) {
    std::optional<std::size_t> deviceIndex;
    std::string side = "both";
    std::string mode = "resistance";
    unsigned int level = 2;
    unsigned long seconds = 2;
    std::optional<std::uint8_t> customStart;
    std::optional<std::uint8_t> customForce;
    bool forceSweep = false;
    unsigned apex6Strength = 100;
    std::string triggerProfilePath;
    std::string mixProfilesPath;
    std::optional<std::array<std::uint8_t, 11>> rawEffect;

    for (int i = 2; i < argc; ++i) {
        std::string_view opt = argv[i];
        if (opt == "--side" && i + 1 < argc) {
            side = argv[++i];
        } else if (opt == "--apex6-strength") {
            if (!parseTestStrength(++i < argc ? argv[i] : "", apex6Strength)) return 1;
        } else if (opt == "--rate" && i + 1 < argc) {
            g_apex6TestSampleRate = std::string_view(argv[++i]) == "2000" ? 2000U : 1000U;
        } else if (opt == "--emulate-rumble-left" && i + 1 < argc) {
            g_apex6TestRumbleLeft = static_cast<int>(std::strtol(argv[++i], nullptr, 10));
        } else if (opt == "--emulate-rumble-right" && i + 1 < argc) {
            g_apex6TestRumbleRight = static_cast<int>(std::strtol(argv[++i], nullptr, 10));
        } else if (opt == "--vib-hz" && i + 1 < argc) {
            g_apex6TestVibrationHz = static_cast<unsigned>(std::strtoul(argv[++i], nullptr, 10));
        } else if (opt == "--preset-drive" && i + 1 < argc) {
            g_apex6TestPresetDrive = static_cast<unsigned>(std::strtoul(argv[++i], nullptr, 10));
        } else if (opt == "--preset-hz" && i + 1 < argc) {
            g_apex6TestPresetHz = std::strtod(argv[++i], nullptr);
        } else if (opt == "--rumble-auto" && i + 1 < argc) {
            g_apex6TestRumbleAutoMs = static_cast<unsigned>(std::strtoul(argv[++i], nullptr, 10));
        } else if (opt == "--rumble-on-shot" && i + 1 < argc) {
            g_apex6TestRumbleOnShot = static_cast<unsigned>(std::strtoul(argv[++i], nullptr, 10));
        } else if (opt == "--grip-duck" && i + 1 < argc) {
            g_apex6TestGripDuck = static_cast<unsigned>(std::strtoul(argv[++i], nullptr, 10));
        } else if (opt == "--dual-policy" && i + 1 < argc) {
            const auto policy = asb::dualsense::apex6DualPolicyFromName(argv[++i]);
            if (!policy) {
                std::cerr << "--dual-policy expects mix, priority or firmware.\n";
                return 1;
            }
            g_apex6DualPolicy = *policy;
        } else if (opt == "--dual-lt-hz" && i + 1 < argc) {
            g_apex6DualLeftHz = static_cast<unsigned>(std::strtoul(argv[++i], nullptr, 10));
        } else if (opt == "--dual-rt-hz" && i + 1 < argc) {
            g_apex6DualRightHz = static_cast<unsigned>(std::strtoul(argv[++i], nullptr, 10));
        } else if (opt == "--dual-lt" && i + 1 < argc) {
            g_apex6DualLeft = argv[++i];
        } else if (opt == "--dual-rt" && i + 1 < argc) {
            g_apex6DualRight = argv[++i];
        } else if (opt == "--dual-blind") {
            g_apex6DualBlind = true;
        } else if (opt == "--emulate-clears") {
            g_apex6TestEmulateClears = true;
        } else if (opt == "--emulate-rumble" && i + 1 < argc) {
            g_apex6TestEmulateRumble = static_cast<unsigned>(std::strtoul(argv[++i], nullptr, 10));
        } else if (opt == "--route-grips") {
            g_apex6TestRouteGrips = true;
        } else if (opt == "--sweep") {
            forceSweep = true;
        } else if (opt == "--trigger-profile" && i + 1 < argc) {
            triggerProfilePath = argv[++i];
        } else if (opt == "--mix-profiles" && i + 1 < argc) {
            mixProfilesPath = argv[++i];
        } else if (opt == "--bytes" && i + 1 < argc) {
            rawEffect = parseTestEffectBytes(argv[++i]);
            if (!rawEffect) {
                std::cerr << "--bytes expects 11 values from 0 to 255 (for example 33,128,0,0,0,0,0,0,0,0,0).\n";
                return 1;
            }
        } else if (opt == "--stop-file" && i + 1 < argc) {
            g_apex6TestStopFile = argv[++i];
        } else if (opt == "--mode" && i + 1 < argc) {
            mode = argv[++i];
        } else if (opt == "--level" && i + 1 < argc) {
            try {
                level = std::clamp(static_cast<unsigned int>(std::stoul(argv[++i])), 1U, 4U);
            } catch (...) {}
        } else if (opt == "--seconds" && i + 1 < argc) {
            try {
                seconds = std::clamp(static_cast<unsigned long>(std::stoul(argv[++i])), 0UL, 60UL);
            } catch (...) {}
        } else if (opt == "--start" && i + 1 < argc) {
            try {
                customStart = static_cast<std::uint8_t>(std::clamp(std::stoul(argv[++i]), 0UL, 255UL));
            } catch (...) {}
        } else if (opt == "--force" && i + 1 < argc) {
            try {
                customForce = static_cast<std::uint8_t>(std::clamp(std::stoul(argv[++i]), 0UL, 255UL));
            } catch (...) {}
        } else if (!opt.empty() && opt[0] != '-' && !deviceIndex) {
            try {
                deviceIndex = static_cast<std::size_t>(std::stoul(std::string(opt)));
            } catch (...) {}
        }
    }

    std::string error;
    auto device = openSelectedIndex(deviceIndex, error);
    if (!device) {
        std::cerr << "Error: " << error << "\n";
        return 3;
    }
    std::optional<asb::dualsense::Apex6TriggerCustomProfile> customProfile;
    std::vector<asb::dualsense::Apex6TriggerCustomProfile> mixProfiles;
    if (!triggerProfilePath.empty()) {
        std::string profileError;
        const auto profiles =
            asb::dualsense::loadApex6TriggerProfiles(triggerProfilePath, profileError);
        if (!profileError.empty() || profiles.empty()) {
            std::cerr << "Error: trigger profile: "
                      << (profileError.empty() ? "no profiles found" : profileError)
                      << "\n";
            return 1;
        }
        customProfile = profiles.front();
        customProfile->customization.enabled = true;
    }
    if (!mixProfilesPath.empty()) {
        std::string profileError;
        const auto profiles =
            asb::dualsense::loadApex6TriggerProfiles(mixProfilesPath, profileError);
        if (!profileError.empty() || profiles.empty()) {
            std::cerr << "Error: mix profiles: "
                      << (profileError.empty() ? "no profiles found" : profileError)
                      << "\n";
            return 1;
        }
        mixProfiles = profiles;
        for (auto& profile : mixProfiles) profile.customization.enabled = true;
    }
    return runTestTrigger(*device, side, mode, level, customStart, customForce, seconds,
                          forceSweep, apex6Strength, customProfile, rawEffect, mixProfiles);
}

int runTestRumble(asb::flydigi::Apex5Device& device,
                  std::uint8_t lowFrequency = 48,
                  std::uint8_t highFrequency = 32,
                  unsigned long seconds = 1,
                  unsigned apex6Strength = 100) {
    std::string error;
    std::cout << "Using: " << narrowAscii(device.info().product) << " ("
              << hex16(device.info().vendorId) << ':' << hex16(device.info().productId) << ")\n";

    if (device.identity() && device.identity()->isApex6()) {
        if (seconds == 0) {
            std::cerr << "Apex 6 realtime haptics require a bounded --seconds duration.\n";
            return 12;
        }
        asb::dualsense::Apex6HapticBridge bridge(device, {}, true, 100, apex6Strength);
        bridge.setDiagnosticGrips(lowFrequency, highFrequency);
        if (!bridge.start(error)) {
            std::cerr << "Could not start the Apex 6 haptic stream: " << error << '\n';
            return 12;
        }
        std::cout << "Applying Apex 6 grip voice-coil test (left="
                  << static_cast<unsigned int>(lowFrequency) << ", right="
                  << static_cast<unsigned int>(highFrequency)
                  << ", carrier=120 Hz) for "
                  << seconds << "s...\n";
        const auto deadline = std::chrono::steady_clock::now() +
                              std::chrono::seconds(seconds);
        while (std::chrono::steady_clock::now() < deadline &&
               !g_stopRequested.load(std::memory_order_relaxed) &&
               !bridge.failed()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        if (!bridge.stop(error)) {
            std::cerr << "WARNING: Apex 6 haptic stop failed: " << error
                      << "\nPower-cycle the controller before continuing.\n";
            return 12;
        }
        if (bridge.failed()) {
            std::cerr << "Apex 6 haptic stream failed: " << bridge.error() << '\n';
            return 12;
        }
        std::cout << "Apex 6 grip haptics stopped.\n";
        return 0;
    }

    if (!device.stopRumble(error)) {
        std::cerr << "Could not establish a stopped rumble baseline: " << error << '\n';
        return 12;
    }
    asb::RumbleResetGuard resetOnExit(device);

    std::cout << "Applying grip vibration (L=" << static_cast<unsigned int>(lowFrequency)
              << ", R=" << static_cast<unsigned int>(highFrequency) << ") for " << seconds << "s...\n";
    if (!device.setRumble(lowFrequency, highFrequency, error)) {
        std::cerr << "Rumble write failed: " << error << '\n';
        return 12;
    }

    if (seconds > 0) {
        const auto duration = std::chrono::seconds(seconds);
        constexpr auto slice = std::chrono::milliseconds(20);
        auto elapsed = std::chrono::milliseconds::zero();
        while (elapsed < duration && !g_stopRequested.load(std::memory_order_relaxed)) {
            std::this_thread::sleep_for(slice);
            elapsed += slice;
        }

        if (!device.stopRumble(error)) {
            std::cerr << "WARNING: automatic rumble stop failed: " << error
                      << "\nPower-cycle the controller before continuing.\n";
            return 12;
        }
        resetOnExit.dismiss();
        std::cout << "Grip rumble stopped.\n";
    } else {
        resetOnExit.dismiss();
        std::cout << "Grip rumble active (hold mode until clear).\n";
    }
    return 0;
}

int commandTestRumble(int argc, char** argv) {
    std::optional<std::size_t> deviceIndex;
    std::uint8_t leftMotor = 48;
    std::uint8_t rightMotor = 32;
    unsigned long seconds = 1;
    unsigned apex6Strength = 100;

    for (int i = 2; i < argc; ++i) {
        std::string_view opt = argv[i];
        if (opt == "--apex6-strength") {
            if (!parseTestStrength(++i < argc ? argv[i] : "", apex6Strength)) return 1;
        } else if (opt == "--left" && i + 1 < argc) {
            try {
                leftMotor = static_cast<std::uint8_t>(std::clamp(std::stoul(argv[++i]), 0UL, 255UL));
            } catch (...) {}
        } else if (opt == "--right" && i + 1 < argc) {
            try {
                rightMotor = static_cast<std::uint8_t>(std::clamp(std::stoul(argv[++i]), 0UL, 255UL));
            } catch (...) {}
        } else if (opt == "--seconds" && i + 1 < argc) {
            try {
                seconds = std::clamp(static_cast<unsigned long>(std::stoul(argv[++i])), 0UL, 60UL);
            } catch (...) {}
        } else if (!opt.empty() && opt[0] != '-' && !deviceIndex) {
            try {
                deviceIndex = static_cast<std::size_t>(std::stoul(std::string(opt)));
            } catch (...) {}
        }
    }

    std::string error;
    auto device = openSelectedIndex(deviceIndex, error);
    if (!device) {
        std::cerr << "Error: " << error << "\n";
        return 3;
    }
    return runTestRumble(*device, leftMotor, rightMotor, seconds, apex6Strength);
}

int commandTestProfileSwitch(int argc, char** argv) {
    std::optional<std::size_t> deviceIndex;
    std::optional<std::uint8_t> requestedTarget;
    for (int index = 2; index < argc; ++index) {
        const std::string_view option = argv[index];
        if (option == "--target") {
            if (++index >= argc || requestedTarget) {
                std::cerr << "--target requires one profile number from 1 to 4.\n";
                return 1;
            }
            try {
                std::size_t parsedCharacters = 0;
                const auto parsed = std::stoul(argv[index], &parsedCharacters);
                if (parsedCharacters != std::string_view(argv[index]).size() ||
                    parsed < 1 || parsed > asb::flydigi::kProfileSlotCount) {
                    throw std::out_of_range("target");
                }
                requestedTarget = static_cast<std::uint8_t>(parsed - 1);
            } catch (...) {
                std::cerr << "--target requires one profile number from 1 to 4.\n";
                return 1;
            }
        } else {
            try {
                std::size_t parsedCharacters = 0;
                const auto parsed = std::stoul(std::string(option), &parsedCharacters);
                if (parsedCharacters != option.size() || deviceIndex) {
                    throw std::invalid_argument("index");
                }
                deviceIndex = static_cast<std::size_t>(parsed);
            } catch (...) {
                std::cerr << "Unknown test-profile-switch option: " << option << "\n"
                          << "Usage: ApexSenseBridge test-profile-switch [index] "
                             "[--target 1..4]\n";
                return 1;
            }
        }
    }

    std::string error;
    auto device = openSelectedIndex(deviceIndex, error);
    if (!device) {
        std::cerr << "APEX identity verification failed: " << error << '\n';
        return 2;
    }
    if (!device->identity() || !device->identity()->supportsProfileSlots()) {
        std::cerr << "test-profile-switch supports Apex 5 and Apex 6 Pro only; "
                     "no profile command was sent.\n";
        return 3;
    }

    const auto describeChecksums = [](const asb::flydigi::ProfileStatus& status) {
        if (!status.checksums) return std::string();
        std::ostringstream text;
        text << std::hex << std::uppercase << std::setfill('0');
        for (std::size_t slot = 0; slot < status.checksums->slots.size(); ++slot) {
            text << (slot == 0 ? "slots " : " ") << std::setw(4)
                 << status.checksums->slots[slot];
        }
        text << ", global " << std::setw(4) << status.checksums->global;
        return text.str();
    };

    asb::flydigi::ProfileStatus initial{};
    asb::flydigi::ProfileStatus confirmation{};
    if (!device->readProfileStatus(initial, error)) {
        std::cerr << "Profile preflight failed before any switch: " << error << '\n';
        return 4;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    error.clear();
    if (!device->readProfileStatus(confirmation, error)) {
        std::cerr << "Second profile preflight failed before any switch: " << error << '\n';
        return 4;
    }
    if (initial.rawSlot != confirmation.rawSlot) {
        std::cerr << "Profile preflight was unstable (raw slots "
                  << static_cast<unsigned int>(initial.rawSlot) << " then "
                  << static_cast<unsigned int>(confirmation.rawSlot)
                  << "); no profile switch was attempted.\n";
        return 4;
    }
    if (initial.switchBank) {
        std::cerr << "The controller is using its Nintendo Switch profile bank; "
                     "this XInput-only diagnostic refuses to change it.\n";
        return 4;
    }

    const auto target = requestedTarget.value_or(static_cast<std::uint8_t>(
        (initial.slot + 1) % asb::flydigi::kProfileSlotCount));
    if (target == initial.slot) {
        std::cerr << "Target profile " << static_cast<unsigned int>(target + 1)
                  << " is already active; choose a different --target.\n";
        return 1;
    }

    std::cout << "Using: " << narrowAscii(device->info().product) << " ("
              << hex16(device->info().vendorId) << ':'
              << hex16(device->info().productId) << ")\n"
              << "Preflight passed twice: profile "
              << static_cast<unsigned int>(initial.slot + 1) << " is active.\n"
              << (initial.checksums
                      ? "Profile checksums: " + describeChecksums(initial) + ".\n"
                      : std::string())
              << "No profile data will be saved or overwritten.\n"
              << "Temporarily switching to profile "
              << static_cast<unsigned int>(target + 1) << "...\n";

    // From this point onward the apply command may have reached the pad even
    // when another process consumes its acknowledgement. Every path below
    // therefore attempts and verifies restoration of the original slot.
    error.clear();
    const bool switchAcknowledged = device->applyProfile(target, error);
    const std::string switchAckError = error;
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    asb::flydigi::ProfileStatus switched{};
    std::string switchStatusError;
    const bool switchStatusRead =
        device->readProfileStatus(switched, switchStatusError);
    const bool switchVerified = switchStatusRead &&
                                !switched.switchBank &&
                                switched.slot == target;

    if (switchVerified) {
        std::cout << "Temporary switch verified: profile "
                  << static_cast<unsigned int>(target + 1)
                  << " is active for about 1 second.\n";
        constexpr auto kHold = std::chrono::milliseconds(1000);
        constexpr auto kSlice = std::chrono::milliseconds(25);
        auto elapsed = std::chrono::milliseconds::zero();
        while (elapsed < kHold &&
               !g_stopRequested.load(std::memory_order_relaxed)) {
            std::this_thread::sleep_for(kSlice);
            elapsed += kSlice;
        }
    } else {
        std::cerr << "Temporary switch could not be verified";
        if (!switchAcknowledged && !switchAckError.empty()) {
            std::cerr << ": " << switchAckError;
        } else if (!switchStatusRead && !switchStatusError.empty()) {
            std::cerr << ": " << switchStatusError;
        } else if (switchStatusRead) {
            std::cerr << ": controller reported raw slot "
                      << static_cast<unsigned int>(switched.rawSlot);
        }
        std::cerr << ". Restoring the original profile now.\n";
    }

    bool restored = false;
    std::string restoreError;
    asb::flydigi::ProfileStatus finalStatus{};
    for (int attempt = 1; attempt <= 3 && !restored; ++attempt) {
        std::string applyError;
        const bool restoreAcknowledged =
            device->applyProfile(initial.slot, applyError);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));

        asb::flydigi::ProfileStatus restoredStatus{};
        std::string statusError;
        const bool statusRead =
            device->readProfileStatus(restoredStatus, statusError);
        finalStatus = restoredStatus;
        restored = statusRead && !restoredStatus.switchBank &&
                   restoredStatus.slot == initial.slot;
        if (!restored) {
            std::ostringstream detail;
            detail << "restore attempt " << attempt << " failed";
            if (!restoreAcknowledged && !applyError.empty()) {
                detail << ": " << applyError;
            } else if (!statusRead && !statusError.empty()) {
                detail << ": " << statusError;
            } else if (statusRead) {
                detail << ": controller reported raw slot "
                       << static_cast<unsigned int>(restoredStatus.rawSlot);
            }
            restoreError = detail.str();
        }
    }

    if (!restored) {
        std::cerr << "RESTORE NOT VERIFIED: " << restoreError << "\n"
                  << "Use the controller's profile shortcut now to return manually to profile "
                  << static_cast<unsigned int>(initial.slot + 1) << ".\n";
        return 14;
    }

    std::cout << "Restore verified: profile "
              << static_cast<unsigned int>(initial.slot + 1)
              << " is active again.\n";
    if (initial.checksums && finalStatus.checksums) {
        std::cout << "Profile checksums after restore: "
                  << describeChecksums(finalStatus) << ".\n";
        if (*initial.checksums != *finalStatus.checksums) {
            std::cerr << "WARNING: the profile checksums changed during the test; "
                         "check the controller's profiles in Flydigi Space Station.\n";
            return 16;
        }
    }
    if (!switchVerified) return 13;
    if (!switchAcknowledged) {
        std::cout << "Note: the apply acknowledgement was missed, but both status "
                     "verification and restoration succeeded.\n";
    }
    std::cout << "Profile-switch diagnostic passed.\n";
    return 0;
}

int commandApex4PortTest(int argc, char** argv) {
    std::optional<std::size_t> deviceIndex;
    unsigned long seconds = 10;
    bool testRumble = false;
    bool testForceAdapt = false;

    for (int index = 2; index < argc; ++index) {
        const std::string_view option = argv[index];
        if (option == "--rumble") {
            testRumble = true;
        } else if (option == "--forceadapt") {
            testForceAdapt = true;
        } else if (option == "--seconds") {
            if (++index >= argc) {
                std::cerr << "--seconds requires an integer from 1 to 60.\n";
                return 1;
            }
            try {
                std::size_t parsedCharacters = 0;
                seconds = std::stoul(argv[index], &parsedCharacters);
                if (parsedCharacters != std::string_view(argv[index]).size() ||
                    seconds == 0 || seconds > 60) {
                    throw std::out_of_range("seconds");
                }
            } catch (...) {
                std::cerr << "--seconds requires an integer from 1 to 60.\n";
                return 1;
            }
        } else {
            try {
                std::size_t parsedCharacters = 0;
                const auto parsed = std::stoul(std::string(option), &parsedCharacters);
                if (parsedCharacters != option.size() || deviceIndex) {
                    throw std::invalid_argument("index");
                }
                deviceIndex = static_cast<std::size_t>(parsed);
            } catch (...) {
                std::cerr << "Unknown apex4-port-test option: " << option << "\n"
                          << "Usage: ApexSenseBridge apex4-port-test [index] "
                             "[--seconds N] [--rumble] [--forceadapt]\n";
                return 1;
            }
        }
    }

    std::string error;
    auto device = openSelectedIndex(deviceIndex, error);
    if (!device) {
        std::cerr << "APEX identity verification failed: " << error << '\n';
        return 2;
    }
    if (!device->identity() || !device->identity()->isApex4()) {
        std::cerr << "apex4-port-test requires a verified APEX 4.\n";
        return 3;
    }

    std::cout << "=== identity ===\n"
              << "Verified: " << device->identity()->describe() << '\n'
              << "Connection: "
              << (device->identity()->isWired() ? "wired" : "dongle")
              << " (raw "
              << static_cast<unsigned int>(device->identity()->connectionTypeRaw())
              << ")\n"
              << "Adaptive triggers: yes\n"
              << "=== input (" << seconds << " seconds) ===\n";

    const int inputCode = runInputStatus(*device, seconds, false);
    int rumbleCode = 0;
    int forceAdaptCode = 0;

    if (testRumble) {
        std::cout << "=== rumble ===\n";
        rumbleCode = runTestRumble(*device);
    }
    if (testForceAdapt) {
        std::cout << "=== forceadapt ===\n";
        forceAdaptCode = runTestRt(*device);
    }

    std::cout << "=== summary ===\n"
              << "input_exit_code=" << inputCode << '\n'
              << "rumble_requested=" << (testRumble ? "yes" : "no") << '\n'
              << "rumble_exit_code=" << rumbleCode << '\n'
              << "forceadapt_requested=" << (testForceAdapt ? "yes" : "no") << '\n'
              << "forceadapt_exit_code=" << forceAdaptCode << '\n';

    if (inputCode != 0) return inputCode;
    if (rumbleCode != 0) return rumbleCode;
    return forceAdaptCode;
}

int commandApex4GyroCapture(int argc, char** argv) {
    std::optional<std::size_t> deviceIndex;
    unsigned int phaseSeconds = 5;
    std::optional<std::filesystem::path> requestedOutput;

    const auto printUsage = [] {
        std::cerr
            << "Usage: ApexSenseBridge apex4-gyro-capture [index] "
               "[--phase-seconds N] [--output PATH]\n";
    };

    for (int index = 2; index < argc; ++index) {
        const std::string_view option = argv[index];
        if (option == "--phase-seconds") {
            if (++index >= argc) {
                printUsage();
                return 1;
            }
            try {
                std::size_t parsedCharacters = 0;
                const auto parsed = std::stoul(argv[index], &parsedCharacters);
                if (parsedCharacters != std::string_view(argv[index]).size() ||
                    parsed < 2 || parsed > 30) {
                    throw std::out_of_range("phase-seconds");
                }
                phaseSeconds = static_cast<unsigned int>(parsed);
            } catch (...) {
                std::cerr << "--phase-seconds requires an integer from 2 to 30.\n";
                return 1;
            }
        } else if (option == "--output") {
            if (++index >= argc || std::string_view(argv[index]).empty()) {
                printUsage();
                return 1;
            }
            requestedOutput = std::filesystem::path(argv[index]);
        } else {
            try {
                std::size_t parsedCharacters = 0;
                const auto parsed = std::stoul(std::string(option), &parsedCharacters);
                if (parsedCharacters != option.size() || deviceIndex) {
                    throw std::invalid_argument("index");
                }
                deviceIndex = static_cast<std::size_t>(parsed);
            } catch (...) {
                std::cerr << "Unknown apex4-gyro-capture option: " << option << '\n';
                printUsage();
                return 1;
            }
        }
    }

    std::string error;
    auto device = openSelectedIndex(deviceIndex, error);
    if (!device) {
        std::cerr << "APEX identity verification failed: " << error << '\n';
        return 2;
    }
    if (!device->identity() || !device->identity()->isApex4()) {
        std::cerr << "apex4-gyro-capture requires a verified APEX 4.\n";
        return 3;
    }

    std::filesystem::path outputPath;
    if (requestedOutput) {
        outputPath = *requestedOutput;
    } else {
        const auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        outputPath = "apex4-gyro-capture-" + std::to_string(stamp) + ".json";
    }
    std::error_code filesystemError;
    if (std::filesystem::exists(outputPath, filesystemError)) {
        std::cerr << "Refusing to overwrite existing capture: "
                  << outputPath.string() << '\n';
        return 4;
    }
    if (filesystemError) {
        std::cerr << "Could not validate the output path: "
                  << filesystemError.message() << '\n';
        return 4;
    }

    struct PhaseDefinition {
        std::string_view name;
        std::string_view instruction;
    };
    constexpr std::array<PhaseDefinition, 4> definitions{{
        {"still", "Place the controller flat and do not touch it."},
        {"yaw", "Keep the controller flat, face up; turn it left/right around a vertical axis, without tilting the grips."},
        {"pitch", "Keep buttons and sticks untouched; tilt the front edge up and down repeatedly."},
        {"roll", "Raise one grip while lowering the other, then reverse; do not turn the controller left/right."},
    }};

    std::cout
        << "APEX 4 raw motion capture\n"
        << "Verified: " << device->identity()->describe() << '\n'
        << "Connection: "
        << (device->identity()->isWired() ? "wired" : "dongle") << '\n'
        << "This diagnostic reads controller HID input only. It does not change "
           "profiles, mappings, firmware, or onboard settings.\n"
        << "Required: in the active onboard profile, set gyro mapping to Mouse "
           "and leave it always enabled. Apex 4 firmware sends no IMU data while "
           "gyro mapping is Off.\n"
        << "Do not press buttons, move sticks, or pull triggers during the four phases.\n"
        << "Output: " << outputPath.string() << "\n\n";

    std::vector<asb::diagnostics::Apex4MotionPhaseCapture> phases;
    phases.reserve(definitions.size());
    const auto bufferSize = (std::max)(
        asb::diagnostics::kApex4MinimumStateReportSize,
        static_cast<std::size_t>(device->info().inputReportLength));
    std::vector<std::uint8_t> report(bufferSize, 0);
    g_stopRequested.store(false, std::memory_order_relaxed);

    bool captureFailed = false;
    for (std::size_t phaseIndex = 0; phaseIndex < definitions.size(); ++phaseIndex) {
        const auto& definition = definitions[phaseIndex];
        std::cout << "Phase " << (phaseIndex + 1) << '/' << definitions.size()
                  << " - " << definition.name << "\n"
                  << definition.instruction << "\n"
                  << "Press Enter when ready..." << std::flush;
        std::string line;
        if (!std::getline(std::cin, line)) {
            std::cerr << "\nInteractive input closed before capture completed.\n";
            captureFailed = true;
            break;
        }
        for (int countdown = 3; countdown >= 1; --countdown) {
            std::cout << countdown << "..." << std::flush;
            std::this_thread::sleep_for(std::chrono::seconds(1));
        }
        std::cout << " GO\n";

        phases.emplace_back(
            std::string(definition.name), std::string(definition.instruction));
        auto& phase = phases.back();
        const auto startedAt = std::chrono::steady_clock::now();
        const auto deadline = startedAt + std::chrono::seconds(phaseSeconds);
        while (!g_stopRequested.load(std::memory_order_relaxed) &&
               std::chrono::steady_clock::now() < deadline) {
            const auto now = std::chrono::steady_clock::now();
            auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
                deadline - now);
            remaining = (std::min)(remaining, std::chrono::milliseconds(250));
            if (remaining.count() <= 0) break;

            std::size_t bytesRead = 0;
            error.clear();
            const auto status = device->readRawInputReport(
                report, remaining, bytesRead, error);
            if (status == asb::platform::HidReadStatus::Timeout) continue;
            if (status == asb::platform::HidReadStatus::Error) {
                std::cerr << "APEX 4 raw input failed: " << error << '\n';
                captureFailed = true;
                break;
            }
            const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now() - startedAt).count();
            phase.addReport(
                std::span<const std::uint8_t>(report.data(), bytesRead),
                static_cast<std::uint64_t>((std::max)(elapsed, std::int64_t{0})));
        }

        std::cout << "Captured " << phase.samples().size()
                  << " state reports; changing byte offsets:";
        bool printedCandidate = false;
        for (const auto& activity : phase.byteActivity()) {
            if (activity.knownControl) continue;
            std::cout << ' ' << activity.offset;
            printedCandidate = true;
        }
        if (!printedCandidate) std::cout << " none";
        std::cout << "\n\n";
        if (captureFailed || g_stopRequested.load(std::memory_order_relaxed)) break;
    }

    asb::diagnostics::Apex4GyroCaptureMetadata metadata{};
    metadata.model = device->identity()->describe();
    metadata.connection = device->identity()->isWired() ? "wired" : "dongle";
    metadata.connectionRaw = device->identity()->connectionTypeRaw();
    metadata.vendorId = device->info().vendorId;
    metadata.productId = device->info().productId;
    metadata.declaredInputReportLength = device->info().inputReportLength;
    metadata.phaseSeconds = phaseSeconds;
    metadata.interrupted = captureFailed ||
        g_stopRequested.load(std::memory_order_relaxed) ||
        phases.size() != definitions.size();

    std::ofstream output(outputPath, std::ios::binary | std::ios::out);
    if (!output) {
        std::cerr << "Could not create capture file: " << outputPath.string() << '\n';
        return 5;
    }
    output << asb::diagnostics::formatApex4GyroCaptureJson(metadata, phases);
    output.close();
    if (!output) {
        std::cerr << "Could not finish writing capture file: "
                  << outputPath.string() << '\n';
        return 5;
    }

    std::cout << "Capture saved: " << std::filesystem::absolute(outputPath).string()
              << '\n';
    if (metadata.interrupted) {
        std::cerr << "The capture is partial but was saved for inspection.\n";
        return 6;
    }
    const bool motionDataObserved = std::any_of(
        phases.begin(), phases.end(),
        [](const auto& phase) { return phase.motionDataObserved(); });
    if (!motionDataObserved) {
        std::cerr
            << "No Apex 4 IMU bytes were present. The capture was saved, but it "
               "cannot validate gyro compatibility. Set the active profile's "
               "gyro mapping to Mouse (always enabled), apply the profile, and "
               "run the capture again.\n";
        return 7;
    }
    std::cout << "Please attach this JSON file to GitHub issue #10.\n";
    return 0;
}

int commandXInputViewTest(int argc, char** argv) {
    g_stopRequested.store(false, std::memory_order_relaxed);
    std::optional<unsigned int> requestedIndex;
    unsigned int seconds = 10;
    for (int index = 2; index < argc; ++index) {
        const std::string_view value = argv[index];
        if (value == "--seconds") {
            if (++index >= argc) {
                std::cerr << "--seconds requires an integer from 1 to 60.\n";
                return 1;
            }
            try {
                const auto parsed = std::stoul(argv[index]);
                if (parsed < 1 || parsed > 60) throw std::out_of_range("seconds");
                seconds = static_cast<unsigned int>(parsed);
            } catch (...) {
                std::cerr << "--seconds requires an integer from 1 to 60.\n";
                return 1;
            }
        } else if (!requestedIndex) {
            try {
                const auto parsed = std::stoul(std::string(value));
                if (parsed > 3) throw std::out_of_range("index");
                requestedIndex = static_cast<unsigned int>(parsed);
            } catch (...) {
                std::cerr << "XInput index must be 0, 1, 2, or 3.\n";
                return 1;
            }
        } else {
            std::cerr << "Unknown xinput-view-test option: " << value << '\n';
            return 1;
        }
    }

    std::string error;
    auto gamepad = asb::platform::openXInputGamepad(requestedIndex, error);
    if (!gamepad) {
        std::cerr << "XInput test could not start: " << error << '\n';
        return 8;
    }

    std::cout << "Testing XInput controller " << gamepad->index() << " for " << seconds
              << " seconds. Hold View/Back for at least 2 seconds now.\n";
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    std::optional<std::chrono::steady_clock::time_point> pressedAt;
    std::chrono::milliseconds maximumHold{};
    std::uint64_t presses = 0;

    while (!g_stopRequested.load(std::memory_order_relaxed) &&
           std::chrono::steady_clock::now() < deadline) {
        asb::dualsense::DualSenseInputState input{};
        if (!gamepad->poll(input, error)) {
            std::cerr << "XInput test failed: " << error << '\n';
            return 8;
        }
        const auto now = std::chrono::steady_clock::now();
        const bool pressed =
            (input.buttons & asb::dualsense::button::kTouchpadClick) != 0;
        if (pressed && !pressedAt) {
            pressedAt = now;
            ++presses;
            std::cout << "view=pressed\n";
        } else if (!pressed && pressedAt) {
            const auto held = std::chrono::duration_cast<std::chrono::milliseconds>(
                now - *pressedAt);
            if (held > maximumHold) maximumHold = held;
            std::cout << "view=released hold_ms=" << held.count() << '\n';
            pressedAt.reset();
        } else if (pressedAt) {
            const auto held = std::chrono::duration_cast<std::chrono::milliseconds>(
                now - *pressedAt);
            if (held > maximumHold) maximumHold = held;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    std::cout << "view_presses=" << presses << '\n'
              << "maximum_view_hold_ms=" << maximumHold.count() << '\n'
              << "long_hold_seen="
              << (maximumHold >= std::chrono::milliseconds(1500) ? "yes" : "no")
              << '\n';
    return 0;
}

int commandTestRgb(int argc, char** argv) {
    std::optional<std::size_t> deviceIndex;
    std::vector<std::string_view> colorArgs;

    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (colorArgs.empty() && !deviceIndex) {
            try {
                std::size_t parsedCharacters = 0;
                const auto parsed = std::stoul(std::string(arg), &parsedCharacters);
                if (parsedCharacters == arg.size()) {
                    if (arg.size() == 1 || (arg.size() <= 2 && parsed < 16)) {
                        deviceIndex = static_cast<std::size_t>(parsed);
                        continue;
                    }
                }
            } catch (...) {
            }
        }
        colorArgs.push_back(arg);
    }

    std::string error;
    auto device = openSelectedIndex(deviceIndex, error);
    if (!device) {
        std::cerr << "Error: " << error << '\n';
        return 3;
    }

    struct RgbStep {
        std::string name;
        std::uint8_t r = 0;
        std::uint8_t g = 0;
        std::uint8_t b = 0;
    };
    std::vector<RgbStep> steps;

    if (colorArgs.empty()) {
        steps = {
            {"Red", 255, 0, 0},
            {"Green", 0, 255, 0},
            {"Blue", 0, 0, 255},
            {"White", 255, 255, 255}
        };
    } else if (colorArgs.size() == 1) {
        std::string_view hex = colorArgs[0];
        if (!hex.empty() && hex[0] == '#') hex.remove_prefix(1);
        if (hex.size() != 6) {
            std::cerr << "Invalid hex color format: " << colorArgs[0]
                      << " (expected #RRGGBB or RRGGBB)\n";
            return 1;
        }
        try {
            const unsigned long value = std::stoul(std::string(hex), nullptr, 16);
            steps.push_back({
                std::string(colorArgs[0]),
                static_cast<std::uint8_t>((value >> 16) & 0xFF),
                static_cast<std::uint8_t>((value >> 8) & 0xFF),
                static_cast<std::uint8_t>(value & 0xFF)
            });
        } catch (...) {
            std::cerr << "Failed to parse hex color: " << colorArgs[0] << '\n';
            return 1;
        }
    } else if (colorArgs.size() == 3) {
        try {
            const auto r = std::stoul(std::string(colorArgs[0]));
            const auto g = std::stoul(std::string(colorArgs[1]));
            const auto b = std::stoul(std::string(colorArgs[2]));
            if (r > 255 || g > 255 || b > 255) throw std::out_of_range("rgb");
            steps.push_back({
                "Custom",
                static_cast<std::uint8_t>(r),
                static_cast<std::uint8_t>(g),
                static_cast<std::uint8_t>(b)
            });
        } catch (...) {
            std::cerr << "Invalid RGB values (expected 0-255 for R, G, B)\n";
            return 1;
        }
    } else {
        std::cerr << "Usage: ApexSenseBridge test-rgb [index] [R G B | #RRGGBB]\n";
        return 1;
    }

    asb::flydigi::ProfileStatus originalProfile{};
    const bool hasProfile = device->readProfileStatus(originalProfile, error);
    error.clear();

    const std::uint8_t activeSlot = hasProfile ? originalProfile.slot : 0;

    asb::dualsense::LightbarBridge lightbar(*device, activeSlot);
    if (lightbar.failed()) {
        std::cerr << "Could not initialize temporary RGB control: "
                  << lightbar.error() << '\n';
        return 12;
    }

    for (const auto& step : steps) {
        if (g_stopRequested.load(std::memory_order_relaxed)) break;

        std::cout << "Setting RGB: " << step.name << " ("
                  << static_cast<int>(step.r) << ", "
                  << static_cast<int>(step.g) << ", "
                  << static_cast<int>(step.b) << ")... ";

        asb::dualsense::DualSenseFeedback feedback{};
        feedback.hasLightbar = true;
        feedback.lightbarRed = step.r;
        feedback.lightbarGreen = step.g;
        feedback.lightbarBlue = step.b;
        const auto previousWrites = lightbar.stats().writes;
        lightbar.handle(feedback);
        // An Apex 6 Pro color is a stored RAM write (begin, chunks, commit);
        // even with short packet spacing it takes a few hundred milliseconds.
        const auto writeDeadline = std::chrono::steady_clock::now() +
                                   std::chrono::milliseconds(3000);
        while (!lightbar.failed() && lightbar.stats().writes == previousWrites &&
               std::chrono::steady_clock::now() < writeDeadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        if (lightbar.failed() || lightbar.stats().writes == previousWrites) {
            std::cout << "FAILED: "
                      << (lightbar.failed() ? lightbar.error() : "RGB write timed out")
                      << '\n';
            return 12;
        }
        std::cout << "OK\n";

        constexpr auto stepDuration = std::chrono::milliseconds(2000);
        constexpr auto slice = std::chrono::milliseconds(25);
        auto elapsed = std::chrono::milliseconds::zero();
        while (elapsed < stepDuration && !g_stopRequested.load(std::memory_order_relaxed)) {
            std::this_thread::sleep_for(slice);
            elapsed += slice;
        }
    }

    std::cout << "Restoring controller profile lighting... ";
    lightbar.restore();
    if (lightbar.failed()) {
        std::cout << "FAILED: " << lightbar.error() << '\n';
        return 12;
    }
    std::cout << "OK\n";
    return 0;
}

int commandTestGyro(int argc, char** argv) {
    std::optional<std::size_t> deviceIndex;
    unsigned long seconds = 3;
    bool json = false;
    bool stream = false;
    std::string sessionToken;
    std::optional<std::uint32_t> ownerPid;

    for (int index = 2; index < argc; ++index) {
        const std::string_view option = argv[index];
        if (option == "--json") {
            json = true;
        } else if (option == "--stream") {
            stream = true;
        } else if (option == "--session-token") {
            if (++index >= argc || !asb::platform::isValidSessionToken(argv[index])) {
                std::cerr << "--session-token requires 32 hexadecimal characters.\n";
                return 1;
            }
            sessionToken = argv[index];
        } else if (option == "--session-owner-pid") {
            if (++index >= argc) return 1;
            try {
                std::size_t consumed = 0;
                const auto pid = std::stoul(argv[index], &consumed);
                if (!pid || consumed != std::string_view(argv[index]).size() ||
                    pid > (std::numeric_limits<std::uint32_t>::max)()) {
                    throw std::out_of_range("pid");
                }
                ownerPid = static_cast<std::uint32_t>(pid);
            } catch (...) {
                std::cerr << "--session-owner-pid requires a non-zero process ID.\n";
                return 1;
            }
        } else if (option == "--seconds") {
            if (++index >= argc) {
                std::cerr << "--seconds requires an integer from 1 to 60.\n";
                return 1;
            }
            try {
                std::size_t parsedCharacters = 0;
                seconds = std::stoul(argv[index], &parsedCharacters);
                if (parsedCharacters != std::string_view(argv[index]).size() ||
                    seconds == 0 || seconds > 60) {
                    throw std::out_of_range("seconds");
                }
            } catch (...) {
                std::cerr << "--seconds requires an integer from 1 to 60.\n";
                return 1;
            }
        } else if (option.rfind("--", 0) == 0) {
            std::cerr << "Unknown option: " << option << '\n';
            return 1;
        } else if (!deviceIndex) {
            try {
                std::size_t parsedCharacters = 0;
                const auto parsed = std::stoul(std::string(option), &parsedCharacters);
                if (parsedCharacters != option.size()) {
                    throw std::invalid_argument("trailing characters");
                }
                deviceIndex = parsed;
            } catch (...) {
                std::cerr << "Invalid device index: " << option << '\n';
                return 1;
            }
        } else {
            try {
                std::size_t parsedCharacters = 0;
                const auto parsed = std::stoul(std::string(option), &parsedCharacters);
                if (parsedCharacters != option.size() || deviceIndex) {
                    throw std::invalid_argument("index");
                }
                deviceIndex = static_cast<std::size_t>(parsed);
            } catch (...) {
                std::cerr << "Unknown test-gyro option: " << option << "\n"
                          << "Usage: ApexSenseBridge test-gyro [index] [--seconds N] [--stream] [--json]\n";
                return 1;
            }
        }
    }

    std::string error;
    std::unique_ptr<asb::platform::SessionControl> session;
    if (!sessionToken.empty()) {
        session = asb::platform::connectSessionControl(sessionToken, ownerPid, error);
        if (!session) {
            std::cerr << error << '\n';
            return 1;
        }
    } else if (ownerPid) {
        std::cerr << "--session-owner-pid requires --session-token.\n";
        return 1;
    }
    const auto fail = [&](int code, const std::string& message) {
        std::cerr << message << '\n';
        if (session) {
            std::string ignored;
            (void)session->publish(asb::platform::SessionPhase::Failed, code, message, ignored);
            (void)session->signalReady(ignored);
        }
        return code;
    };
    // Serialize routing changes with the bridge and other diagnostics.
    auto sessionOwner = asb::platform::createGlobalSessionStop(error);
    if (!sessionOwner) return fail(6, error);
    auto device = openSelectedIndex(deviceIndex, error);
    if (!device) {
        return fail(2, "APEX identity verification failed: " + error);
    }

    asb::ApexMotionDiagnosticGuard motionRouting(*device);
    if (!motionRouting.enable(error)) {
        return fail(7, "Could not enable APEX motion input: " + error);
    }
    auto input = asb::platform::openPhysicalInputSource(device->info(), std::nullopt, error);
    if (!input) {
        return fail(3, "APEX input source unavailable: " + error);
    }
    if (device->identity() && device->identity()->isApex6()) {
        input->setApex6DeviceType(device->identity()->deviceType());
    }
    if (session &&
        (!session->publish(asb::platform::SessionPhase::Ready, 0, "Motion diagnostic ready", error) ||
         !session->signalReady(error))) {
        return fail(1, error);
    }

    const bool secondsGiven = std::any_of(
        argv + 2, argv + argc,
        [](const char* argument) { return std::string_view(argument) == "--seconds"; });
    const auto deadline = stream && !secondsGiven
        ? (std::chrono::steady_clock::now() + std::chrono::hours(24))
        : (std::chrono::steady_clock::now() + std::chrono::seconds(seconds));

    std::uint64_t sampleCount = 0;
    std::int16_t minGyroX = (std::numeric_limits<std::int16_t>::max)();
    std::int16_t maxGyroX = (std::numeric_limits<std::int16_t>::min)();
    std::int16_t minGyroY = (std::numeric_limits<std::int16_t>::max)();
    std::int16_t maxGyroY = (std::numeric_limits<std::int16_t>::min)();
    std::int16_t minGyroZ = (std::numeric_limits<std::int16_t>::max)();
    std::int16_t maxGyroZ = (std::numeric_limits<std::int16_t>::min)();

    asb::dualsense::DualSenseInputState lastState{};
    bool received = false;

    while (std::chrono::steady_clock::now() < deadline &&
           !g_stopRequested.load(std::memory_order_relaxed) &&
           !sessionOwner->stopRequested() && !(session && session->stopRequested())) {
        asb::dualsense::DualSenseInputState state{};
        error.clear();
        const auto status = input->waitForState(state, std::chrono::milliseconds(200), error);
        if (status == asb::platform::PhysicalInputStatus::State) {
            received = true;
            ++sampleCount;
            lastState = state;
            minGyroX = (std::min)(minGyroX, state.gyroX);
            maxGyroX = (std::max)(maxGyroX, state.gyroX);
            minGyroY = (std::min)(minGyroY, state.gyroY);
            maxGyroY = (std::max)(maxGyroY, state.gyroY);
            minGyroZ = (std::min)(minGyroZ, state.gyroZ);
            maxGyroZ = (std::max)(maxGyroZ, state.gyroZ);

            if (stream) {
                const double ax = state.accelX / 10000.0;
                const double ay = state.accelY / 10000.0;
                const double az = state.accelZ / 10000.0;
                const auto tilt = asb::motionTilt(ax, ay, az);
                const double pitchDeg = tilt.pitchDegrees;
                const double rollDeg = tilt.rollDegrees;

                std::cout << "GYRO:" << state.gyroX << ',' << state.gyroY << ',' << state.gyroZ
                          << " ACCEL:" << state.accelX << ',' << state.accelY << ',' << state.accelZ
                          << " PITCH:" << static_cast<int>(pitchDeg)
                          << " ROLL:" << static_cast<int>(rollDeg)
                          << std::endl;
            }
        } else if (status == asb::platform::PhysicalInputStatus::Disconnected ||
                   status == asb::platform::PhysicalInputStatus::Error) {
            input.reset();
            return fail(4, "APEX input stream error: " + error);
        }
    }

    // Close the secondary reader before exchanging the restoration command.
    const std::string backend(input->backendName());
    const auto motionStats = input->stats();
    input.reset();
    if (!motionRouting.restore(error)) {
        return fail(8, "Could not restore APEX motion input: " + error);
    }
    if (session) {
        (void)session->publish(asb::platform::SessionPhase::Stopped, 0,
                               "Motion diagnostic stopped; routing restored", error);
    }
    if (stream) {
        return 0;
    }

    const double ax = lastState.accelX / 10000.0;
    const double ay = lastState.accelY / 10000.0;
    const double az = lastState.accelZ / 10000.0;
    const auto tilt = asb::motionTilt(ax, ay, az);
    const double pitchDeg = tilt.pitchDegrees;
    const double rollDeg = tilt.rollDegrees;

    const bool motionDetected = (maxGyroX - minGyroX > 15) ||
                                (maxGyroY - minGyroY > 15) ||
                                (maxGyroZ - minGyroZ > 15);

    if (json) {
        std::cout << "{\n"
                  << "  \"backend\": \"" << jsonEscape(backend) << "\",\n"
                  << "  \"received\": " << (received ? "true" : "false") << ",\n"
                  << "  \"samples\": " << sampleCount << ",\n"
                  << "  \"vendor_reports\": " << motionStats.vendorReports << ",\n"
                  << "  \"vendor_states\": " << motionStats.vendorStates << ",\n"
                  << "  \"trigger_max_xinput\": [" << static_cast<unsigned>(motionStats.triggerSources.xinputMaxL2)
                  << ", " << static_cast<unsigned>(motionStats.triggerSources.xinputMaxR2) << "],\n"
                  << "  \"trigger_max_mapped_hid\": [" << static_cast<unsigned>(motionStats.triggerSources.mappedMaxL2)
                  << ", " << static_cast<unsigned>(motionStats.triggerSources.mappedMaxR2) << "],\n"
                  << "  \"trigger_max_vendor\": [" << static_cast<unsigned>(motionStats.triggerSources.vendorMaxL2)
                  << ", " << static_cast<unsigned>(motionStats.triggerSources.vendorMaxR2) << "],\n"
                  << "  \"trigger_fallback_used\": " << (motionStats.triggerSources.fallbackUsed ? "true" : "false") << ",\n"
                  << "  \"motion_detected\": " << (motionDetected ? "true" : "false") << ",\n"
                  << "  \"gyro_x\": " << lastState.gyroX << ",\n"
                  << "  \"gyro_y\": " << lastState.gyroY << ",\n"
                  << "  \"gyro_z\": " << lastState.gyroZ << ",\n"
                  << "  \"min_gyro_x\": " << (sampleCount ? minGyroX : 0) << ",\n"
                  << "  \"max_gyro_x\": " << (sampleCount ? maxGyroX : 0) << ",\n"
                  << "  \"accel_x\": " << lastState.accelX << ",\n"
                  << "  \"accel_y\": " << lastState.accelY << ",\n"
                  << "  \"accel_z\": " << lastState.accelZ << ",\n"
                  << "  \"pitch_deg\": " << static_cast<int>(pitchDeg) << ",\n"
                  << "  \"roll_deg\": " << static_cast<int>(rollDeg) << "\n"
                  << "}\n";
    } else {
        std::cout << "--- 6-Axis Motion Sensor Diagnostic ---\n"
                  << "Backend: " << backend << '\n'
                  << "Samples collected: " << sampleCount << '\n'
                  << "Vendor motion reports: " << motionStats.vendorStates << '\n'
                  << "Trigger maxima (LT,RT) xinput=" << static_cast<unsigned>(motionStats.triggerSources.xinputMaxL2)
                  << ',' << static_cast<unsigned>(motionStats.triggerSources.xinputMaxR2)
                  << " mapped_hid=" << static_cast<unsigned>(motionStats.triggerSources.mappedMaxL2)
                  << ',' << static_cast<unsigned>(motionStats.triggerSources.mappedMaxR2)
                  << " vendor=" << static_cast<unsigned>(motionStats.triggerSources.vendorMaxL2)
                  << ',' << static_cast<unsigned>(motionStats.triggerSources.vendorMaxR2)
                  << " fallback_used=" << (motionStats.triggerSources.fallbackUsed ? "yes" : "no") << '\n'
                  << "Motion detected: " << (motionDetected ? "YES" : "NO (still)") << '\n'
                  << "Latest Gyro (deg/s units): X=" << lastState.gyroX << " Y=" << lastState.gyroY << " Z=" << lastState.gyroZ << '\n'
                  << "Latest Accel (10000=1G):   X=" << lastState.accelX << " Y=" << lastState.accelY << " Z=" << lastState.accelZ << '\n'
                  << "Orientation: Pitch=" << static_cast<int>(pitchDeg) << " deg  Roll=" << static_cast<int>(rollDeg) << " deg\n";
    }

    return received ? 0 : 5;
}

} // namespace asb::cli

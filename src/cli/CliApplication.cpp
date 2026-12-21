#include "cli/Commands.h"
#include "cli/BridgeRuntimeSupport.h"
#include "cli/CommandSupport.h"
#include "cli/DockProfileSync.h"
#include "diagnostics/HidDiagnostics.h"
#include "dualsense/DualSenseFirmware.h"
#include "dualsense/VirtualDualSense.h"
#include "dualsense/AdaptiveTriggerBridge.h"
#include "dualsense/AdaptiveTriggerTranslation.h"
#include "dualsense/RumbleBridge.h"
#include "dualsense/TouchpadGestureProfile.h"
#include "flydigi/Apex5Device.h"
#include "flydigi/Apex5Protocol.h"
#include "platform/HidTransport.h"
#include "platform/AudioEndpointProtection.h"
#include "platform/PhysicalControllerIsolation.h"
#include "platform/PhysicalInputSource.h"
#include "platform/SessionControl.h"
#include "platform/XInputGamepad.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <ctime>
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

void appendPhysicalReleaseLog(const std::string& message) {
    try {
        std::filesystem::path directory;
#ifdef _WIN32
        wchar_t localAppData[32768]{};
        const DWORD length = GetEnvironmentVariableW(
            L"LOCALAPPDATA", localAppData, 32768);
        if (length == 0 || length >= 32768) return;
        directory = std::filesystem::path(localAppData) / L"ApexSenseBridge" / L"logs";
#else
        return;
#endif
        std::error_code error;
        std::filesystem::create_directories(directory, error);
        std::ofstream output(directory / L"physical_release.log", std::ios::app);
        if (!output) return;
        const std::time_t now = std::chrono::system_clock::to_time_t(
            std::chrono::system_clock::now());
        std::tm local{};
#ifdef _WIN32
        localtime_s(&local, &now);
#endif
        char timestamp[40]{};
        std::strftime(timestamp, sizeof(timestamp), "%Y-%m-%dT%H:%M:%S", &local);
        output << timestamp << ' ' << message << '\n';
    } catch (...) {
        // The elevated helper is best-effort diagnostics; never fail the
        // controller reconnect itself because its log could not be written.
    }
}

} // namespace

void printUsage() {
    std::cout
        << "ApexSenseBridge 1.2.0\n\n"
#ifdef ASB_RELEASE_LABEL
        << "Release: " ASB_RELEASE_LABEL "\n\n"
#endif
        << "Engine / command-line diagnostics. Main application: ApexSenseBridgeTray.exe\n\n"
        << "Commands:\n"
        << "  list                         List APEX 4/5/6 vendor HID candidates\n"
        << "  audio-devices [--json]       List playback and recording endpoints for audio routing\n"
        << "  audio-test-tone [--virtual] [--device ID] [--seconds 1..10] [--json]\n"
        << "                               Play a stereo diagnostic chime to a speaker endpoint\n"
        << "  audio-test-mic [--virtual] [--device ID] [--seconds 1..15] [--json]\n"
        << "                               Capture a microphone and print live level reports\n"
        << "  diagnose [--all-hid] [--json]\n"
        << "                               Read-only HID interface diagnostic\n"
        << "  input-status [index] [--seconds N] [--json]\n"
        << "                               Validate the complete APEX input proxy source\n"
        << "  stop-active-sessions         Gracefully detach/restore an active bridge\n"
        << "  dock-profile-sync [--owner-pid PID] [--stop-file PATH]\n"
        << "                               Mirror the active Apex profile (1..4) on the Charging Dock 2 Pro\n"
        << "  dock-show-preset <1..N>      Show one charging-dock preset (brightness, pixels, animation)\n"
        << "  identify [index]             Read and verify the Flydigi APEX identity\n"
        << "  virtual-ds [--seconds N] [--json] [--viiper PATH] [--virtual-backend NAME]\n"
        << "                               Create a neutral virtual DualSense and count feedback\n"
        << "  bridge-triggers [index] [--seconds N] [--viiper PATH]\n"
        << "                  [--telemetry-json PATH]\n"
        << "                  [--xinput-index 0..3]\n"
        << "                  [--rumble]\n"
        << "                  [--sync-lightbar]\n"
        << "                  [--no-zone-emulation]\n"
        << "                  APEX 5 only: the PC follows DualSense per-zone force and vibration curves, and plays Galloping and Machine rhythms, by updating the trigger over time. On by default; this option turns it off.\n"
        << "                  [--haptic-threshold 0..95] (APEX 4/5; APEX 6 always uses 0)\n"
        << "                  [--trigger-strength 0..200] [--vibration-strength 0..200]\n"
        << "                  Trigger gain above 100% boosts quieter APEX 6 Pro trigger vibrations.\n"
        << "                  Vibration above 100% boosts grip haptics within the existing output limits.\n"
        << "                  [--apex6-haptic-gain 100..200] (experimental native grip PCM only)\n"
        << "                  [--apex6-rate 1000|2000] (Apex 6 Pro grip stream; 2000 is the default with --rumble, 1000 restores the previous stream)\n"
        << "                  [--audio-routing] [--audio-output WINDOWS_ENDPOINT_ID] [--audio-gain 0..200]\n"
        << "                  [--microphone-routing] [--microphone-device WINDOWS_ENDPOINT_ID]\n"
        << "                  [--release-physical-controller] (reconnect the hidden physical pad around virtual controller start/stop; requires elevation)\n"
        << "                  [--verify-virtual-input]\n"
        << "                  [--virtual-backend auto|integrated|sidecar]\n"
        << "                  [--touchpad-profile NAME]\n"
        << "                  [--touchpad-stick-mode off|center|split]\n"
        << "                  APEX 6: hold LM/RM, M1-M4, FN or TURBO and move a stick to control the virtual touchpad. center = one touch point from the middle; split = left stick left side, right stick right side.\n"
        << "                  [--touchpad-stick-buttons M1,M2,M3,M4,LM,RM,FN,TURBO|all|none]\n"
        << "                  Choose one or several modifier buttons that arm the touchpad (default: all). Pressing L3/R3 while one is held also presses the touchpad.\n"
        << "                  [--apex-profile 1..4]\n"
        << "                  [--rear-map M1=R1,M2=L1,M3=R3,M4=L3]\n"
        << "                  APEX 4: sends the rear buttons as DualSense buttons. Off by default. Actions: None, Cross, Circle, Square, Triangle, L1, R1, L2, R2, L3, R3, Create, Options, PS, Touchpad, Mute, DpadUp, DpadDown, DpadLeft, DpadRight.\n"
        << "                  [--view-hold-swipe-up]\n"
        << "                  [--session-token 32HEX] [--session-owner-pid PID]\n"
        << "                               Route adaptive triggers and optional grip/audio haptics\n"
        << "  bridge-dual [bridge-triggers options] [--restore]\n"
        << "                               EXPERIMENTAL: bridge one or two APEX controllers at once\n"
        << "                               (starts one virtual DualSense per controller; --restore only\n"
        << "                               restores controller visibility after an interrupted dual session)\n"
        << "  test-rt [index]              Gentle RT FORCEADAPT test (~1.5 s)\n"
        << "  test-trigger [index] [--side lt|rt|both] [--mode resistance|weapon|vibration|bow|normal]\n"
        << "                       [--level 1..4] [--seconds N] [--sweep] [--apex6-strength 0..200]\n"
        << "                               Test adaptive triggers on Flydigi APEX controllers\n"
        << "                               APEX 6 Pro: plays the native DualSense effect through the bridge renderer;\n"
        << "                               press the trigger during the test, or --sweep for a scripted travel\n"
        << "                               APEX 6 Pro weapon presets (--mode, --start 0..255 sets the trigger position):\n"
        << "                               machinegun rifle smg lmg pistol shotgun sniperrifle sword blade dagger axe club\n"
        << "  test-rumble [index] [--left 0..255] [--right 0..255] [--seconds N] [--apex6-strength 0..200]\n"
        << "                               Grip-motor vibration test\n"
        << "  test-profile-switch [index] [--target 1..4]\n"
        << "                               Temporarily switch an Apex 5 or Apex 6 Pro profile, then restore it\n"
        << "  test-rgb [index] [R G B | #RRGGBB]\n"
        << "                               Test direct Apex 5 RGB lighting with backup/restore\n"
        << "  test-gyro [index] [--seconds N] [--stream] [--json]\n"
        << "                               Test 6-axis motion sensor (gyroscope & accelerometer)\n"
        << "  apex4-port-test [index] [--seconds N] [--rumble] [--forceadapt]\n"
        << "                               Validate APEX 4 input/effects with one identity exchange\n"
        << "  apex4-gyro-capture [index] [--phase-seconds N] [--output PATH]\n"
        << "                               Capture guided raw APEX 4 motion reports (read-only)\n"
        << "  xinput-view-test [index] [--seconds N]\n"
        << "                               Measure View/Back hold duration without writes\n"
        << "  clear [index]                Clear LT/RT effects and stop grip rumble\n"
        << "  dry-run                      Print the test packet without HID I/O\n\n"
        << "Hardware writes only target a verified Apex 4, Apex 5, or Apex 6 Pro.\n"
        << "Pass an index if several supported controllers are found.\n"
        << "virtual-ds never opens the APEX HID interface and never routes feedback to it.\n";
}

int run(int argc, char** argv) {
    configureEngineOutput(std::cout);
    installConsoleHandler();

    if (argc < 2) {
#ifdef _WIN32
        wchar_t executablePath[32768]{};
        const auto length = GetModuleFileNameW(nullptr, executablePath, 32768);
        if (length > 0 && length < 32768) {
            const auto tray = std::filesystem::path(executablePath).parent_path() / L"ApexSenseBridgeTray.exe";
            std::wstring commandLine = L"\"" + tray.wstring() + L"\" --show";
            STARTUPINFOW startup{};
            startup.cb = sizeof(startup);
            PROCESS_INFORMATION launched{};
            if (std::filesystem::exists(tray) && CreateProcessW(tray.c_str(), commandLine.data(), nullptr,
                    nullptr, FALSE, 0, nullptr, tray.parent_path().c_str(), &startup, &launched)) {
                CloseHandle(launched.hThread);
                CloseHandle(launched.hProcess);
                return 0;
            }
        }
        std::cerr << "Open ApexSenseBridgeTray.exe (main application). The engine accepts diagnostic commands only.\n";
#endif
        printUsage();
        return 0;
    }

    const std::string_view command = argv[1];
    if (command == "help" || command == "--help" || command == "-h") {
        printUsage();
        return 0;
    }
    if (command == "xinput-view-test") {
        return commandXInputViewTest(argc, argv);
    }
    if (command == "xinput-status") {
        const auto indices = asb::platform::connectedXInputGamepads();
        std::cout << "connected_xinput=";
        if (indices.empty()) {
            std::cout << "none";
        } else {
            for (std::size_t index = 0; index < indices.size(); ++index) {
                if (index != 0) std::cout << ',';
                std::cout << indices[index];
            }
        }
        std::cout << '\n';
        return 0;
    }
    if (command == "restore-controller-visibility") {
        asb::platform::ControllerRecoveryReport controllerRecovery;
        std::string controllerError;
        const bool controllerOk =
            asb::platform::TemporaryPhysicalControllerIsolation::recoverPending(
                controllerRecovery, controllerError);
        std::string dualRecoveryError;
        const bool dualOk =
            asb::platform::TemporaryDualControllerIsolation::recoverPending(
                dualRecoveryError);
        if (!dualOk) {
            std::cerr << "Dual-controller visibility recovery failed: "
                      << dualRecoveryError << '\n';
            return 11;
        }
        if (!controllerRecovery.visibilityRestored) {
            std::cerr << "Controller visibility recovery failed: "
                      << controllerError << '\n';
            return 11;
        }
        if (!controllerOk) {
            std::cout << "The original controller visibility was restored, but the "
                         "Apex profile and input settings could not be restored yet: "
                      << controllerError
                      << "\nWake the controller and run this command again.\n";
        } else if (!controllerRecovery.recovered) {
            std::cout << "No pending single-controller recovery was found "
                         "(dual-controller recovery was also checked).\n";
        } else if (controllerRecovery.notice.empty()) {
            std::cout << "The original controller visibility and Apex profile state were restored.\n";
        } else {
            std::cout << "The original controller visibility was restored.\n";
        }
        if (!controllerRecovery.notice.empty()) {
            std::cout << controllerRecovery.notice << '\n';
        }
        return 0;
    }
    if (command == "stop-active-sessions") {
        std::string error;
        if (!asb::platform::requestGlobalSessionStop(
                std::chrono::seconds(10), error)) {
            std::cerr << "Active bridge graceful stop failed: " << error << '\n';
            return 1;
        }
        std::cout << "No active bridge remains; virtual input, controller visibility, and profile cleanup completed.\n";
        return 0;
    }
    if (command == "release-physical-controller") {
        appendPhysicalReleaseLog(
            "Elevated helper invoked with " + std::to_string(argc - 2) +
            " argument(s).");
        std::wstring containerId;
        for (int index = 2; index < argc; ++index) {
            const std::string_view argument = argv[index];
            if (argument == "--container") {
                if (++index >= argc) {
                    std::cerr << "--container requires the selected controller's Windows container ID.\n";
                    appendPhysicalReleaseLog("Helper argument error: --container value is missing.");
                    return 2;
                }
                const std::string_view value = argv[index];
                containerId.assign(value.begin(), value.end());
                continue;
            }
            std::cerr << "Unknown release-physical-controller option: "
                      << argument << '\n';
            appendPhysicalReleaseLog("Helper argument error: unknown option.");
            return 2;
        }
        if (containerId.empty()) {
            std::cerr << "Usage: ApexSenseBridge release-physical-controller --container <Windows container ID>\n";
            appendPhysicalReleaseLog("Helper argument error: --container is missing.");
            return 2;
        }
        std::string releaseError;
        const bool released =
            asb::platform::restartPhysicalControllerInputs(
                containerId, releaseError);
        const std::string message = released
            ? "Reconnected the physical controller for the bridge session."
            : "Physical controller release failed: " + releaseError;
        if (released) {
            std::cout << message << '\n';
        } else {
            std::cerr << message << '\n';
        }
        appendPhysicalReleaseLog(message);
        return released ? 0 : 1;
    }
    if (command == "reconnect-physical-controller") {
        appendPhysicalReleaseLog("Elevated reconnect helper invoked for the running game.");
        std::string reconnectError;
        const bool reconnected =
            asb::platform::reconnectConnectedPhysicalController(reconnectError);
        const std::string message = reconnected
            ? "Reconnected the physical controller for the running game."
            : "Physical controller reconnect failed: " + reconnectError;
        if (reconnected) {
            std::cout << message << '\n';
        } else {
            std::cerr << message << '\n';
        }
        appendPhysicalReleaseLog(message);
        return reconnected ? 0 : 1;
    }
    if (command == "hidhide-watchdog") {
        if (argc != 3 && argc != 4) return 1;
        try {
            const auto processId = std::stoul(argv[2]);
            if (processId == 0 || processId > 0xFFFFFFFFUL) return 1;
            const std::string_view sessionToken = argc == 4 ? argv[3] : "";
            std::string controllerError;
            const int controllerStatus =
                asb::platform::TemporaryPhysicalControllerIsolation::watchAndRecover(
                    static_cast<std::uint32_t>(processId), sessionToken,
                    controllerError);
            return controllerStatus == 0 ? 0 : 2;
        } catch (...) {
            return 1;
        }
    }
    if (command == "list") {
        return commandList();
    }
    if (command == "dock-profile-sync") {
        return commandDockProfileSync(argc, argv);
    }
    if (command == "dock-show-preset") {
        return commandDockShowPreset(argc, argv);
    }
    if (command == "audio-devices") {
        return commandAudioDevices(argc, argv);
    }
    if (command == "audio-test-tone") {
        return commandAudioTestTone(argc, argv);
    }
    if (command == "audio-test-mic") {
        return commandAudioTestMic(argc, argv);
    }
    if (command == "diagnose") {
        return commandDiagnose(argc, argv);
    }
    if (command == "input-status") {
        return commandInputStatus(argc, argv);
    }
    if (command == "identify") {
        return commandIdentify(argc, argv);
    }
    if (command == "virtual-ds") {
        return commandVirtualDs(argc, argv);
    }
    if (command == "bridge-triggers") {
        return commandBridgeTriggers(argc, argv);
    }
    if (command == "bridge-dual") {
        return commandDualBridge(argc, argv);
    }
    if (command == "test-rt") {
        return commandTestRt(argc, argv);
    }
    if (command == "test-trigger") {
        return commandTestTrigger(argc, argv);
    }
    if (command == "test-rumble") {
        return commandTestRumble(argc, argv);
    }
    if (command == "test-profile-switch") {
        return commandTestProfileSwitch(argc, argv);
    }
    if (command == "test-rgb") {
        return commandTestRgb(argc, argv);
    }
    if (command == "test-gyro") {
        return commandTestGyro(argc, argv);
    }
    if (command == "apex4-port-test") {
        return commandApex4PortTest(argc, argv);
    }
    if (command == "apex4-gyro-capture") {
        return commandApex4GyroCapture(argc, argv);
    }
    if (command == "clear") {
        return commandClear(argc, argv);
    }
    if (command == "dry-run") {
        return commandDryRun();
    }

    printUsage();
    return 1;
}

} // namespace asb::cli

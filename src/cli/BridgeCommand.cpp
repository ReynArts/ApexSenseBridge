#include "cli/Commands.h"
#include "cli/BridgeOptions.h"
#include "cli/BridgeRuntimeSupport.h"
#include "cli/BridgeTelemetry.h"
#include "cli/CommandSupport.h"
#include "cli/DockProfileSync.h"
#include "core/ApexMotionDiagnosticGuard.h"
#include "core/ApexProfileRestoreGuard.h"
#include "core/Apex4GyroValidation.h"
#include "core/TriggerResetGuard.h"
#include "core/DualRumbleMirror.h"
#include "core/RumbleResetGuard.h"
#include "diagnostics/HidDiagnostics.h"
#include "cli/PhysicalReattach.h"
#include "dualsense/DualSenseFirmware.h"
#include "dualsense/DualSenseInput.h"
#include "dualsense/FeedbackRouter.h"
#include "dualsense/VirtualDualSense.h"
#include "dualsense/VirtualDualSenseStartup.h"
#include "dualsense/AdaptiveTriggerBridge.h"
#include "dualsense/AdaptiveTriggerTranslation.h"
#include "dualsense/Apex6HapticBridge.h"
#include "dualsense/RumbleBridge.h"
#include "dualsense/LightbarBridge.h"
#include "dualsense/TouchpadGestureProfile.h"
#include "dualsense/TouchpadStickMapper.h"
#include "flydigi/Apex4Input.h"
#include "flydigi/Apex4Protocol.h"
#include "flydigi/Apex5Device.h"
#include "flydigi/Apex5Protocol.h"
#include "platform/HidTransport.h"
#include "flydigi/Apex6BatteryRefresher.h"
#include "platform/AudioEndpointProtection.h"
#include "platform/AudioRouting.h"
#include "platform/CompetingHapticsEngines.h"
#include "platform/PhysicalControllerIsolation.h"
#include "platform/PhysicalInputFreshnessWatchdog.h"
#include "platform/PhysicalInputSource.h"
#include "platform/RunningProcesses.h"
#include "platform/SessionControl.h"
#include "platform/SessionTuning.h"
#include "platform/XInputGamepad.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <future>
#include <iomanip>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace asb::cli {

namespace {

#ifdef _WIN32
// Signals to the charging-dock profile helper that a bridge engine owns the
// controller. Diagnostic CLI probes do not hold this mutex.
class BridgeEnginePresence {
public:
    BridgeEnginePresence() {
        handle_ = CreateMutexW(nullptr, FALSE,
                               L"Local\\ApexSenseBridge.BridgeEngine.v1");
    }
    ~BridgeEnginePresence() {
        if (handle_ != nullptr) CloseHandle(handle_);
    }
    BridgeEnginePresence(const BridgeEnginePresence&) = delete;
    BridgeEnginePresence& operator=(const BridgeEnginePresence&) = delete;

private:
    HANDLE handle_ = nullptr;
};

// A dual-bridge child exits when its supervisor disappears, even if the
// supervisor could not write the stop file before dying.
class ParentProcessWatch {
public:
    explicit ParentProcessWatch(std::optional<std::uint32_t> processId) {
        if (!processId || *processId == 0) return;
        handle_ = OpenProcess(SYNCHRONIZE, FALSE, *processId);
        if (handle_ == nullptr) exited_ = true;
    }
    ~ParentProcessWatch() {
        if (handle_ != nullptr) CloseHandle(handle_);
    }
    ParentProcessWatch(const ParentProcessWatch&) = delete;
    ParentProcessWatch& operator=(const ParentProcessWatch&) = delete;
    [[nodiscard]] bool exited() {
        if (exited_) return true;
        if (handle_ == nullptr) return false;
        if (WaitForSingleObject(handle_, 0) == WAIT_OBJECT_0) {
            exited_ = true;
            return true;
        }
        return false;
    }

private:
    HANDLE handle_ = nullptr;
    bool exited_ = false;
};

class StopFileWatch {
public:
    explicit StopFileWatch(const std::filesystem::path& path) : path_(path) {}
    [[nodiscard]] bool exists() {
        if (path_.empty()) return false;
        const auto now = std::chrono::steady_clock::now();
        if (!checked_ || now - checkedAt_ >= std::chrono::milliseconds(50)) {
            checked_ = true;
            checkedAt_ = now;
            std::error_code ignored;
            stopped_ = std::filesystem::exists(path_, ignored);
        }
        return stopped_;
    }

private:
    std::filesystem::path path_;
    bool checked_ = false;
    bool stopped_ = false;
    std::chrono::steady_clock::time_point checkedAt_{};
};
#endif

struct Apex6TriggerLogSink {
    std::mutex mutex;
    std::ofstream stream;
    std::chrono::steady_clock::time_point lastInputAt{};
    int lastInputLeft = -1;
    int lastInputRight = -1;

    explicit Apex6TriggerLogSink(const std::string& path)
        : stream(path, std::ios::out | std::ios::trunc) {}

    void write(const asb::dualsense::Apex6TriggerTraceEntry& entry) {
        if (!stream) return;
        std::lock_guard lock(mutex);
        writeApex6TriggerEventLine(stream, entry);
        stream.flush();
    }

    // Physical trigger travel samples let the Tray tell which trigger was
    // actually pressed during a recording when the game fires effects on both.
    void writeInput(std::uint8_t left, std::uint8_t right) {
        if (!stream) return;
        const auto now = std::chrono::steady_clock::now();
        const int l = left;
        const int r = right;
        if (l == lastInputLeft && r == lastInputRight) return;
        const bool bigChange = lastInputLeft < 0 ||
            std::abs(l - lastInputLeft) >= 8 || std::abs(r - lastInputRight) >= 8;
        const bool released = (l == 0 && lastInputLeft > 0) || (r == 0 && lastInputRight > 0);
        const bool due = lastInputLeft < 0 || now - lastInputAt >= std::chrono::milliseconds(20);
        if (!bigChange && !released && !due) return;
        std::lock_guard lock(mutex);
        stream << "{\"kind\": \"input\", \"left\": " << l
               << ", \"right\": " << r << "}\n";
        stream.flush();
        lastInputAt = now;
        lastInputLeft = l;
        lastInputRight = r;
    }
};

} // namespace

int commandBridgeTriggers(int argc, char** argv) {
    const auto initializationStartedAt = std::chrono::steady_clock::now();
    g_stopRequested.store(false, std::memory_order_relaxed);
#ifdef _WIN32
    BridgeEnginePresence bridgeEnginePresence;
#endif
    BridgeCommandOptions options{};
    std::string error;
    if (!parseBridgeOptions(argc, argv, options, error)) {
        std::cerr << error << '\n' << bridgeCommandUsage() << '\n';
        return 1;
    }

#ifdef _WIN32
    ParentProcessWatch parentWatch(options.parallelChild ? options.parentProcessId
                                                        : std::nullopt);
    StopFileWatch stopFileWatch(options.parallelChild ? options.stopFile
                                                      : std::filesystem::path{});
#endif

    std::vector<asb::dualsense::Apex6TriggerCustomProfile> customTriggerProfiles;
    if (!options.triggerProfilesPath.empty()) {
        std::string profileError;
        customTriggerProfiles = asb::dualsense::loadApex6TriggerProfiles(
            options.triggerProfilesPath, profileError);
        if (!profileError.empty()) {
            std::cerr << "Warning: trigger profiles: " << profileError << '\n';
        }
        const auto normalizeGame = [](std::string value) {
            const auto first = std::find_if(value.begin(), value.end(), [](unsigned char ch) {
                return !std::isspace(ch);
            });
            const auto last = std::find_if(value.rbegin(), value.rend(), [](unsigned char ch) {
                return !std::isspace(ch);
            }).base();
            std::string result = first < last ? std::string(first, last) : std::string{};
            std::transform(result.begin(), result.end(), result.begin(), [](unsigned char ch) {
                return static_cast<char>(std::tolower(ch));
            });
            return result;
        };
        const auto activeGame = normalizeGame(options.triggerGame);
        std::vector<asb::dualsense::Apex6TriggerCustomProfile> filtered;
        filtered.reserve(customTriggerProfiles.size());
        for (auto& profile : customTriggerProfiles) {
            const auto profileGame = normalizeGame(profile.game);
            // Baseline trigger behaviour is the game's own effect. Profiles
            // tagged with a game only apply to that game's bridge session.
            if (activeGame.empty() ? profileGame.empty() : profileGame == activeGame) {
                filtered.push_back(std::move(profile));
            }
        }
        customTriggerProfiles = std::move(filtered);
    }
    std::shared_ptr<Apex6TriggerLogSink> triggerLog;
    if (!options.triggerLogPath.empty()) {
        std::error_code logError;
        const auto parent = std::filesystem::path(options.triggerLogPath).parent_path();
        if (!parent.empty()) std::filesystem::create_directories(parent, logError);
        triggerLog = std::make_shared<Apex6TriggerLogSink>(options.triggerLogPath);
        if (!triggerLog->stream) {
            std::cerr << "Warning: could not open trigger log: "
                      << options.triggerLogPath << '\n';
            triggerLog.reset();
        }
    }

    StartupPhaseTracker startup(std::cout, initializationStartedAt);
    StartupStallWatchdog startupWatchdog(
        startup, std::cerr,
        options.releasePhysicalController ? std::chrono::seconds(30)
                                          : std::chrono::seconds(12));

    std::unique_ptr<asb::platform::GlobalSessionStop> globalSessionStop;
    if (!options.parallelChild) {
        globalSessionStop = asb::platform::createGlobalSessionStop(error);
        if (!globalSessionStop) {
            std::cerr << "Bridge session ownership failed: " << error << '\n';
            return 13;
        }
    } else {
        std::cerr << "Parallel bridge child: session ownership and physical "
                     "isolation are managed by the dual-bridge supervisor.\n";
    }
    startup.enter("recovery");

    // A controller can go to sleep while a previous session is isolated. The
    // watchdog normally restores HidHide immediately, but run the idempotent
    // recovery here as well before enumerating a freshly-woken controller.
    // Pending profile/transport restoration may still need the controller to
    // finish waking; activate() retries that recovery once identity is back.
    if (!options.parallelChild) {
        asb::platform::ControllerRecoveryReport previousIsolation;
        std::string previousIsolationError;
        if (!asb::platform::TemporaryPhysicalControllerIsolation::recoverPending(
                previousIsolation, previousIsolationError)) {
            std::cerr << "Warning: pending controller recovery is incomplete: "
                      << previousIsolationError << '\n';
        }
        if (!previousIsolation.notice.empty()) {
            std::cout << previousIsolation.notice << '\n';
        }
    }

    std::unique_ptr<asb::platform::SessionControl> sessionControl;
    if (options.sessionToken && !options.parallelChild) {
        sessionControl = asb::platform::connectSessionControl(
            *options.sessionToken, options.sessionOwnerProcessId, error);
        if (!sessionControl) {
            std::cerr << "Bridge session IPC connection failed: " << error << '\n';
            return 13;
        }
        if (!sessionControl->publish(asb::platform::SessionPhase::Starting, 0,
                                     "Bridge initialization started.", error)) {
            std::string ignored;
            (void)sessionControl->signalReady(ignored);
            std::cerr << "Bridge session status initialization failed: " << error << '\n';
            return 13;
        }
    }
    std::unique_ptr<asb::platform::SessionTuning> sessionTuning;
    if (sessionControl) {
        std::string tuningError;
        sessionTuning = asb::platform::createSessionTuning(*options.sessionToken, tuningError);
        if (!sessionTuning) {
            std::cerr << "Live tuning is unavailable: " << tuningError << '\n';
        }
    }
    const auto failSession = [&sessionControl](int exitCode, std::string_view message) {
        if (sessionControl) {
            std::string ignored;
            (void)sessionControl->publish(asb::platform::SessionPhase::Failed,
                                          exitCode, message, ignored);
            // Ready doubles as initialization-complete: on failure it wakes the
            // caller so it can read the status immediately instead of timing out.
            (void)sessionControl->signalReady(ignored);
        }
        return exitCode;
    };
    const auto startupCancellation = [&startup] {
        return "Bridge startup was cancelled by a stop request (phase: " + startup.phase() + ").";
    };
    const auto cancelStartup = [&] {
        const std::string message = startupCancellation();
        std::cout << message << '\n';
        return failSession(10, message);
    };
    startup.enter("identity");

    // Windows publishes the APEX container, mapped gamepad and vendor HID
    // collections independently after wake. Give the vendor interface a
    // bounded window to appear instead of failing on the first empty scan.
    std::optional<asb::flydigi::Apex5Device> device;
    asb::cli::CandidateSelection candidateSelection{};
    const auto stopRequested = [&]() {
        return g_stopRequested.load(std::memory_order_relaxed) ||
#ifdef _WIN32
               stopFileWatch.exists() || parentWatch.exited() ||
#endif
               (globalSessionStop && globalSessionStop->stopRequested()) ||
               (sessionControl && sessionControl->stopRequested());
    };
    (void)asb::cli::retryDeviceOpen(
        asb::cli::DeviceOpenRetryPolicy{},
        [&](asb::cli::DeviceOpenFailure& failure) {
            error.clear();
            device = options.deviceIndex
                ? openSelectedIndex(options.deviceIndex, stopRequested, error, failure)
                : asb::cli::openFirstVerifiedCandidate(stopRequested, error, failure,
                                                       candidateSelection);
            return device.has_value();
        },
        stopRequested);
    if (!device) {
        if (stopRequested()) return cancelStartup();
        const std::string message = "APEX identity check failed: " + error;
        std::cerr << message << '\n';
        return failSession(3, message);
    }
    if (candidateSelection.candidates > 1)
        std::cout << asb::cli::describeCandidateSelection(candidateSelection, *device) << std::endl;
    const bool apex6Pro = device->identity() && device->identity()->isApex6();
    if (options.apex6HapticGainExplicit && !apex6Pro) {
        constexpr std::string_view message =
            "--apex6-haptic-gain requires a verified Apex 6 Pro.";
        std::cerr << message << '\n';
        return failSession(2, message);
    }
    const auto competingEngines = asb::platform::findCompetingHapticsEngines(
        asb::platform::runningExecutableNames());
    if (!competingEngines.empty()) {
        std::cerr << asb::platform::competingHapticsEnginesWarning(competingEngines) << '\n';
    }
    if ((options.apex6GripDuckExplicit || options.apex6TriggerCeilingExplicit) && !apex6Pro) {
        constexpr std::string_view message =
            "--apex6-grip-duck and --apex6-trigger-ceiling require a verified Apex 6 Pro.";
        std::cerr << message << '\n';
        return failSession(2, message);
    }
    if (sessionControl) sessionControl->markProgress(asb::platform::SessionProgress::ControllerVerified);
    startup.enter("calibration");
    const bool apex5 = device->identity() && device->identity()->isApex5();
    const bool apex4 = device->identity() && device->identity()->isApex4();
    const std::wstring controllerContainerId = device->info().containerId;
    const std::string profileModelName = apex6Pro ? "Apex 6 Pro" : "Apex 5";
    const auto verifiedCalibrationModel = apex4 ? "apex4" : apex5 ? "apex5" : apex6Pro ? "apex6" : "";
    if (!applyControllerCalibration(options, verifiedCalibrationModel, error)) {
        std::cerr << error << '\n';
        return failSession(2, error);
    }
    const bool calibrationSupplied = options.controllerCalibrations[0] ||
                                     options.controllerCalibrations[1] ||
                                     options.controllerCalibrations[2];
    if (calibrationSupplied)
        std::cout << "Controller calibration selected after verification: " << verifiedCalibrationModel << '\n';
    if (options.apex6SampleRateExplicit && options.apex6SampleRateHz == 2000 && !apex6Pro) {
        constexpr std::string_view message =
            "--apex6-rate requires a verified Apex 6 Pro.";
        std::cerr << message << '\n';
        return failSession(2, message);
    }
    if (options.apex6SampleRateHz == 2000 &&
        options.virtualBackend == asb::dualsense::VirtualDualSenseBackend::Sidecar) {
        if (options.apex6SampleRateExplicit && !calibrationSupplied) {
            constexpr std::string_view message =
                "--apex6-rate 2000 requires the integrated libVIIPER backend.";
            std::cerr << message << '\n';
            return failSession(2, message);
        }
        options.apex6SampleRateHz = 1000;
        options.apex6SampleRateExplicit = false;
    }
    const auto apex4TriggerCapability =
        asb::flydigi::classifyApex4TriggerInterface(device->info());
    if (apex4) {
        const auto capabilityName =
            apex4TriggerCapability ==
                    asb::flydigi::Apex4TriggerInterfaceCapability::Full64Byte
                ? "full"
                : apex4TriggerCapability ==
                          asb::flydigi::Apex4TriggerInterfaceCapability::Degraded32Byte
                      ? "degraded"
                      : "unknown";
        std::cout << "Apex 4 trigger interface: output_report_length="
                  << device->info().outputReportLength
                  << ", capability=" << capabilityName << '\n'
                  << "Apex 4 gyro tuning: overall="
                  << options.apex4GyroStrengthPercent << "%, yaw="
                  << options.apex4GyroYawStrengthPercent << "%\n";
    }
    if (apex4TriggerCapability ==
        asb::flydigi::Apex4TriggerInterfaceCapability::Degraded32Byte) {
        std::cerr
            << "Warning: this Apex 4 is exposing the degraded 32-byte vendor "
               "identity. LT may work while RT is unavailable even when HID "
               "writes succeed. Reconnect the controller/receiver until "
               "'identify' reports the full 64-byte trigger interface.\n";
    }
    const auto tunePhysicalInput = [&](asb::dualsense::DualSenseInputState& state) {
        if (apex4) {
            asb::flydigi::tuneApex4Gyroscope(
                state, options.apex4GyroStrengthPercent,
                options.apex4GyroYawStrengthPercent);
        }
    };

    if (stopRequested()) return cancelStartup();
    startup.enter("controller-snapshot");
    std::string deferredApexNotice;
    if (!asb::platform::TemporaryPhysicalControllerIsolation::applyDeferredApexRestore(
            *device, deferredApexNotice, error)) {
        std::cerr << error << '\n';
        return failSession(11, error);
    }
    if (!deferredApexNotice.empty()) std::cout << deferredApexNotice << '\n';

    std::optional<asb::flydigi::ProfileStatus> originalProfile;
    std::optional<asb::flydigi::InputTransportStatus> originalInputTransport;
    bool profileSwitchRequired = false;
    bool profileSwitchAcknowledged = true;
    if (options.apexProfileSlot || (options.syncLightbar && !apex6Pro)) {
        const bool profileControlSupported =
            apex5 || (apex6Pro && device->identity()->supportsProfileSlots());
        if (!profileControlSupported) {
            const std::string message = apex6Pro
                ? "This Apex 6 Pro does not support onboard profile slots."
                : "APEX profile and RGB control require a verified Apex 5, or "
                  "a verified Apex 6 Pro for the profile slot alone.";
            std::cerr << message << '\n';
            return failSession(15, message);
        }

        asb::flydigi::ProfileStatus first{};
        asb::flydigi::ProfileStatus second{};
        if (!device->readProfileStatus(first, error)) {
            const std::string message =
                "Could not read the original " + profileModelName + " profile: " + error;
            std::cerr << message << '\n';
            return failSession(15, message);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        error.clear();
        if (!device->readProfileStatus(second, error) ||
            first.rawSlot != second.rawSlot) {
            const std::string message = error.empty()
                ? "The " + profileModelName + " profile changed during the startup preflight."
                : "Could not confirm the original " + profileModelName + " profile: " + error;
            std::cerr << message << '\n';
            return failSession(15, message);
        }
        if (first.switchBank) {
            const std::string message =
                "The " + profileModelName + " is using its Nintendo Switch profile bank; "
                "XInput profile and RGB control were refused.";
            std::cerr << message << '\n';
            return failSession(15, message);
        }
        originalProfile = first;
        profileSwitchRequired = options.apexProfileSlot &&
                                first.slot != *options.apexProfileSlot;
        if (profileSwitchRequired && apex5) {
            asb::flydigi::InputTransportStatus transport{};
            error.clear();
            if (!device->readInputTransportStatus(transport, error)) {
                const std::string message =
                    "Could not read the original Apex 5 input transport: " + error;
                std::cerr << message << '\n';
                return failSession(15, message);
            }
            originalInputTransport = transport;
        }
    }
    if (apex5 && !originalInputTransport) {
        asb::flydigi::InputTransportStatus transport{};
        error.clear();
        if (!device->readInputTransportStatus(transport, error)) {
            std::cerr << "Warning: could not read the original Apex 5 input "
                         "transport; raw motion routing will remain unchanged: "
                      << error << '\n';
            error.clear();
        } else {
            originalInputTransport = transport;
        }
    }
    if (originalInputTransport) {
        std::cout << "Apex 5 input transport snapshot: "
                  << asb::flydigi::describeInputTransport(*originalInputTransport)
                  << std::endl;
    }
    if (stopRequested()) return cancelStartup();
    const auto isolationStartedAt = std::chrono::steady_clock::now();
    startup.enter("isolation");
    asb::platform::TemporaryPhysicalControllerIsolation physicalIsolation;
    if (!options.parallelChild) {
        if (!physicalIsolation.activate(
                device->info(), options.sessionToken.value_or(""),
                profileSwitchRequired
                    ? std::optional<std::uint8_t>(originalProfile->slot)
                    : std::nullopt,
                error, stopRequested)) {
            if (stopRequested()) return cancelStartup();
            std::cerr << "Temporary APEX isolation failed: " << error << '\n';
            return failSession(11, "Temporary APEX isolation failed: " + error);
        }
    } else {
        std::cout << "Physical controller isolation is managed by the dual-bridge "
                     "supervisor.\n";
    }
    const auto isolationReadyAt = std::chrono::steady_clock::now();
    if (sessionControl) {
        sessionControl->markProgress(asb::platform::SessionProgress::IsolationVerified);
    }
    if (options.releasePhysicalController && !options.parallelChild) {
        const auto selectedInterface = device->info();
        if (!physicalIsolation.active()) {
            std::cerr << "Physical controller reconnect skipped because temporary "
                         "HidHide isolation is not active.\n";
        } else if (controllerContainerId.empty()) {
            std::cerr << "Physical controller reconnect skipped: the selected "
                         "controller has no Windows container ID.\n";
        } else {
            const auto expectedIdentity = device->identity();
            startup.enter("physical-release");
            std::cout << "Reconnecting the physical APEX before creating the "
                         "virtual DualSense..." << std::endl;
            const auto release =
                asb::platform::requestPhysicalControllerRelease(
                    controllerContainerId, stopRequested);
            if (release.stopRequested) return cancelStartup();
            if (!release.helperStarted) {
                std::cerr << "Warning: physical controller reconnect was not started: "
                          << release.error
                          << ". The game may keep the physical pad until Steam or the "
                             "game is restarted.\n";
            } else {
                if (!release.helperSucceeded) {
                    std::cerr << "Warning: physical controller reconnect helper did "
                                 "not complete cleanly: "
                              << release.error << '\n';
                }
                const auto returnDeadline =
                    std::chrono::steady_clock::now() + std::chrono::seconds(45);
                auto nextWaitLog = std::chrono::steady_clock::now();
                std::string lastReturnError = "the controller is not visible yet";
                bool reopened = false;
                while (std::chrono::steady_clock::now() < returnDeadline) {
                    if (stopRequested()) return cancelStartup();
                    std::string findError;
                    const auto candidates =
                        asb::flydigi::Apex5Device::findCandidates(findError);
                    const auto selected = asb::cli::selectReturningController(
                        selectedInterface, candidates,
                        candidateSelection.candidates <= 1 && !apex6Pro);
                    if (selected) {
                        const auto& candidate = candidates[*selected];
                        if (apex6Pro && !selectedInterface.serial.empty() &&
                            !candidate.serial.empty() &&
                            selectedInterface.serial != candidate.serial) {
                            lastReturnError =
                                "the returning controller has a different serial number";
                        } else {
                            // The returning interface may have a new instance
                            // ID after a USB port reconnect. Refresh HidHide as
                            // soon as a candidate is visible, before reopening
                            // and verifying it, to keep the window short.
                            std::string preRefreshError;
                            if (!options.parallelChild) {
                                (void)physicalIsolation.refreshTargets(
                                    candidate, preRefreshError);
                            }
                            std::string attachError;
                            if (device->reopen(candidate, attachError)) {
                                if (device->verifyIdentity(attachError, stopRequested)) {
                                    const auto& returned = *device->identity();
                                    const bool sameFamily =
                                        !expectedIdentity ||
                                        asb::cli::sameControllerFamily(
                                            expectedIdentity->isApex4(),
                                            expectedIdentity->isApex5(),
                                            returned.isApex4(), returned.isApex5());
                                    const bool matchingHaptics =
                                        !apex6Pro ||
                                        (expectedIdentity && returned.isApex6() &&
                                         returned.deviceType() ==
                                             expectedIdentity->deviceType() &&
                                         returned.supportsRealtimeHaptics());
                                    if (sameFamily && matchingHaptics) {
                                        std::string refreshError;
                                        if (options.parallelChild ||
                                            physicalIsolation.refreshTargets(
                                                device->info(), refreshError)) {
                                            reopened = true;
                                            break;
                                        }
                                        attachError =
                                            "controller isolation could not be refreshed: " +
                                            refreshError;
                                    } else {
                                        attachError =
                                            "the returning controller does not match the "
                                            "original Apex model";
                                    }
                                }
                                if (!reopened) device->closeTransport();
                            }
                            lastReturnError = attachError;
                        }
                    } else {
                        lastReturnError = findError.empty()
                                              ? "the controller is not visible yet"
                                              : findError;
                    }
                    const auto now = std::chrono::steady_clock::now();
                    if (now >= nextWaitLog) {
                        std::cout << "Waiting for the physical APEX after reconnect: "
                                  << lastReturnError << std::endl;
                        nextWaitLog = now + std::chrono::seconds(2);
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(150));
                }
                if (!reopened) {
                    const std::string message =
                        "The physical APEX did not return after the reconnect: " +
                        lastReturnError;
                    std::cerr << message << '\n';
                    return failSession(11, message);
                }
                std::cout << "Physical APEX reconnected before virtual controller "
                             "startup."
                          << std::endl;
            }
        }
    }
    std::unique_ptr<asb::TriggerResetGuard> resetOnExit;
    if (stopRequested()) return cancelStartup();
    startup.enter("trigger-baseline");
    if (!apex6Pro) {
        if (!device->clearAll(error)) {
            std::cerr << "Could not establish a Normal trigger baseline: " << error << '\n';
            return failSession(4, "Could not establish a Normal trigger baseline: " + error);
        }
        resetOnExit = std::make_unique<asb::TriggerResetGuard>(*device);
    }

    std::unique_ptr<asb::RumbleResetGuard> rumbleResetOnExit;
    if (options.routeRumble && !apex6Pro) {
        if (!device->stopRumble(error)) {
            std::cerr << "Could not establish a stopped grip-rumble baseline: "
                      << error << '\n';
            return failSession(12, "Could not establish a stopped grip-rumble baseline: " + error);
        }
        rumbleResetOnExit = std::make_unique<asb::RumbleResetGuard>(*device);
    }

    struct AsyncWriteStop {
        asb::flydigi::Apex5Device* device;
        ~AsyncWriteStop() { if (device) device->stopAsyncWrites(); }
    } asyncWriteStop{&*device};

    if (stopRequested()) return cancelStartup();
    startup.enter("physical-input");
    constexpr bool kApex6MotionRouting = true;
    std::unique_ptr<asb::ApexMotionDiagnosticGuard> apex6MotionRouting;
    if (apex6Pro && kApex6MotionRouting) {
        apex6MotionRouting = std::make_unique<asb::ApexMotionDiagnosticGuard>(*device);
        std::string motionError;
        if (!apex6MotionRouting->enable(motionError)) {
            std::cerr << "Warning: Apex 6 motion input is unavailable: "
                      << motionError << '\n';
        }
    }
    auto inputSource = asb::platform::openPhysicalInputSource(
        device->info(), options.xinputIndex, error);
    if (!inputSource) {
        std::cerr << "Mandatory physical-input proxy creation failed: " << error << '\n';
        return failSession(8, "Mandatory physical-input proxy creation failed: " + error);
    }
    if (!error.empty()) std::cerr << "Warning: " << error << '\n';
    std::string inputBackend(inputSource->backendName());
    if (device->identity()) {
        inputSource->setBatteryState(
            device->identity()->batteryPercent(),
            device->identity()->chargeState());
        if (device->identity()->isApex6()) {
            inputSource->setApex6DeviceType(device->identity()->deviceType());
        }
    }
    const bool rearMapAccepted =
        inputSource->setRearButtonBindings(options.rearButtonBindings);
    if (asb::platform::rear::hasBindings(options.rearButtonBindings)) {
        if (rearMapAccepted) {
            std::cout << "Rear-button map: "
                      << asb::platform::rear::formatRearMap(options.rearButtonBindings)
                      << '\n';
        } else {
            std::cerr << "Warning: --rear-map is ignored by the " << inputBackend
                      << " input source.\n";
        }
    }
    asb::dualsense::DualSenseInputState initialInput{};
    if (device->identity()) {
        initialInput.batteryPercent = device->identity()->batteryPercent();
        initialInput.chargeState = device->identity()->chargeState();
    }
    const auto initialStatus = inputSource->waitForState(
        initialInput,
        inputSource->eventDriven() ? std::chrono::milliseconds(1000)
                                   : std::chrono::milliseconds(1),
        error);
    if (initialStatus != asb::platform::PhysicalInputStatus::State) {
        const std::string message = error.empty()
            ? "The selected APEX produced no complete input state during initialization."
            : error;
        std::cerr << "Mandatory physical-input proxy validation failed: " << message << '\n';
        return failSession(8, "Mandatory physical-input proxy validation failed: " + message);
    }
    tunePhysicalInput(initialInput);
    const auto physicalInputReadyAt = std::chrono::steady_clock::now();

    if (stopRequested()) return cancelStartup();
    startup.enter("feedback-routing");
    asb::dualsense::VirtualDualSenseBaseline dualSenseBaseline(snapshotDualSensePaths());
    const auto dualSenseProbeEnvironment = makeVirtualDualSenseProbeEnvironment(stopRequested);
    std::vector<asb::dualsense::VirtualDualSenseProbeReport> virtualProbeReports;
    asb::platform::VirtualDualSenseAudioEndpointProtection audioProtection;
    std::string audioProtectionError;
    if (!audioProtection.capture(audioProtectionError)) {
        std::cerr << "Warning: Windows default-audio protection is unavailable: "
                  << audioProtectionError << '\n';
    }

    asb::haptics::HapticConfig hapticConfig{};
    hapticConfig.activationThreshold =
        static_cast<double>(options.hapticThresholdPercent) / 100.0;
    bool liveGripMute = false;
    bool liveTriggerEffectsOff = false;
    const auto effectiveTriggerStrength = [&]() {
        return liveTriggerEffectsOff ? 0U : options.triggerStrengthPercent;
    };
    const auto effectiveVibrationStrength = [&]() {
        return liveGripMute ? 0U : options.vibrationStrengthPercent;
    };
    const auto makeAdaptiveBridge = [&]() {
        auto bridge = std::make_unique<asb::dualsense::AdaptiveTriggerBridge>(
            *device, effectiveTriggerStrength(), options.zoneEmulation);
        bridge->setZoneUnits(asb::dualsense::productionZoneUnits());
        return bridge;
    };
    const auto makeRumbleBridge = [&]() {
        return std::make_unique<asb::dualsense::RumbleBridge>(
            *device, hapticConfig, effectiveVibrationStrength());
    };
    auto adaptiveBridge = !apex6Pro
        ? makeAdaptiveBridge()
        : std::unique_ptr<asb::dualsense::AdaptiveTriggerBridge>{};
    const auto makeApex6Bridge = [&]() {
        auto bridge = std::make_unique<asb::dualsense::Apex6HapticBridge>(
              *device, hapticConfig, options.routeRumble, options.triggerStrengthPercent,
              options.vibrationStrengthPercent, options.apex6HapticGainPercent,
              options.apex6GripDuckPercent, options.apex6TriggerCeilingPercent,
              options.routeRumble ? options.apex6SampleRateHz : 1000U);
        bridge->setGripMute(liveGripMute);
        bridge->setTriggerEffectsOff(liveTriggerEffectsOff);
        bridge->setTriggerCustomProfiles(customTriggerProfiles);
        if (triggerLog) {
            bridge->setTriggerObserver(
                [triggerLog](const asb::dualsense::Apex6TriggerTraceEntry& entry) {
                    triggerLog->write(entry);
                });
            bridge->setTriggerPositionObserver(
                [triggerLog](std::uint8_t left, std::uint8_t right) {
                    triggerLog->writeInput(left, right);
                });
        }
        return bridge;
    };
    auto apex6Bridge = apex6Pro ? makeApex6Bridge()
        : std::unique_ptr<asb::dualsense::Apex6HapticBridge>{};
    if (apex6Bridge) {
        apex6Bridge->updateTriggerPositions(initialInput.l2, initialInput.r2);
        device->setApex6ParkingEnabled(inputBackend.find("vendor") != std::string::npos);
    }
    auto rumbleBridge = options.routeRumble && !apex6Pro
        ? makeRumbleBridge()
        : std::unique_ptr<asb::dualsense::RumbleBridge>{};
    const auto lightbarSlot = options.apexProfileSlot.value_or(
        originalProfile ? originalProfile->slot : 0);
    auto lightbarBridge = options.syncLightbar
        ? std::make_unique<asb::dualsense::LightbarBridge>(
              *device, lightbarSlot,
              static_cast<std::uint8_t>((std::min)(options.lightbarBrightnessPercent, 100U)))
        : std::unique_ptr<asb::dualsense::LightbarBridge>{};
    if (lightbarBridge && lightbarBridge->failed()) {
        const std::string message =
            "Could not initialize temporary RGB routing: " + lightbarBridge->error();
        std::cerr << message << '\n';
        return failSession(16, message);
    }
    // Resolve "follow Windows default" before creating the virtual controller.
    // Otherwise Windows may make the new DualSense microphone the default
    // capture endpoint, and microphone routing would select its own virtual
    // endpoint instead of the physical microphone that was active before.
    std::string resolvedSpeakerAudioOutputDeviceId = options.speakerAudioOutputDeviceId;
    std::string resolvedMicrophoneAudioDeviceId = options.microphoneAudioDeviceId;
    if (options.speakerAudioRouting || options.microphoneAudioRouting) {
        const auto resolveDefault = [](asb::platform::AudioRoutingDeviceDirection direction,
                                       std::string& target) {
            if (!target.empty()) return;
            std::vector<asb::platform::AudioRoutingDevice> devices;
            std::string ignored;
            if (!asb::platform::enumerateAudioRoutingDevices(direction, devices, ignored)) {
                return;
            }
            for (const auto& device : devices) {
                if (device.isDefault) {
                    target = device.id;
                    return;
                }
            }
        };
        if (options.speakerAudioRouting) {
            resolveDefault(asb::platform::AudioRoutingDeviceDirection::Playback,
                           resolvedSpeakerAudioOutputDeviceId);
        }
        if (options.microphoneAudioRouting) {
            resolveDefault(asb::platform::AudioRoutingDeviceDirection::Recording,
                           resolvedMicrophoneAudioDeviceId);
        }
    }
    asb::dualsense::VirtualDualSenseOptions backendOptions{};
    backendOptions.viiperExecutable = std::move(options.viiperExecutable);
    backendOptions.backend = options.virtualBackend;
    backendOptions.captureAudioHapticsWaveform = apex6Pro;
    backendOptions.captureAudioHapticsWaveform2k =
        apex6Pro && options.routeRumble && options.apex6SampleRateHz == 2000;
    backendOptions.virtualIdentity = options.virtualIdentity;
    if (backendOptions.virtualIdentity.empty()) {
        // Keep the same Steam identity across sessions for the selected
        // physical controller (serial when exposed, otherwise model/PID).
        const auto& info = device->info();
        std::string identity = "apex-" + hex16(info.vendorId) + "-" +
                               hex16(info.productId);
        if (!info.serial.empty()) identity += "-" + narrowAscii(info.serial);
        backendOptions.virtualIdentity = std::move(identity);
    }
    auto virtualDualSense = asb::dualsense::createVirtualDualSense(std::move(backendOptions));
    std::unique_ptr<asb::platform::VirtualDualSenseAudioRouter> audioRouter;
    asb::dualsense::FeedbackRouter feedbackRouter;
    asb::core::DualRumbleMirror dualRumbleMirror;
    const bool dualRumbleMirrorActive =
        !options.rumbleMirrorName.empty() && options.rumbleMirrorSlot >= 0 &&
        dualRumbleMirror.open(options.rumbleMirrorName, options.rumbleMirrorSlot);
    if (dualRumbleMirrorActive) {
        std::cout << "Dual rumble mirroring enabled (slot "
                  << options.rumbleMirrorSlot << ").\n";
    }
    const auto makeFeedbackSink = [&]() -> asb::dualsense::FeedbackRouter::Sink {
        return [apex6 = apex6Bridge.get(),
                adaptive = adaptiveBridge.get(),
                rumble = rumbleBridge.get(),
                lightbar = lightbarBridge.get(),
                mirror = dualRumbleMirrorActive ? &dualRumbleMirror : nullptr](
                   const asb::dualsense::DualSenseFeedback& feedback) {
            if (mirror && feedback.requestsRumbleUpdate()) {
                mirror->publish(feedback.rumbleLeft, feedback.rumbleRight);
            }
            if (apex6) apex6->handle(feedback);
            if (adaptive) adaptive->handle(feedback);
            if (rumble) rumble->handle(feedback);
            if (lightbar) lightbar->handle(feedback);
        };
    };
    feedbackRouter.attach(makeFeedbackSink());
    asb::dualsense::VirtualDualSense::FeedbackHandler feedbackHandler =
        [&feedbackRouter](const asb::dualsense::DualSenseFeedback& feedback) {
            feedbackRouter.route(feedback);
        };
    std::future<bool> audioProtectionFuture;
    bool audioProtectionOk = true;
    const auto probeFirmware = [&dualSenseBaseline, &dualSenseProbeEnvironment,
                                &virtualProbeReports, &audioProtection,
                                &audioProtectionError, &audioProtectionFuture, &startup,
                                inspectHapticFormat = apex6Pro && options.routeRumble]
        (std::string& probeError) {
        startup.enter("firmware-check");
        if (audioProtectionFuture.valid()) {
            const bool previousProtectionOk = audioProtectionFuture.get();
            if (!previousProtectionOk) {
                std::cerr << "Warning: Windows default-audio protection failed: "
                          << audioProtectionError << '\n';
            }
        }
        audioProtectionError.clear();
        // Start watching as soon as each virtual controller has accepted its
        // initial state. This covers both the first attach and an automatic
        // recreation without delaying HID readiness verification.
        audioProtectionFuture = std::async(
            std::launch::async,
            [&audioProtection, &audioProtectionError, inspectHapticFormat]() {
                return !audioProtection.captured() ||
                       audioProtection.protectAfterVirtualDualSenseStart(
                           std::chrono::milliseconds(2000), audioProtectionError, inspectHapticFormat);
            });
        asb::dualsense::VirtualDualSenseProbeReport report{};
        report.attempt = virtualProbeReports.size() + 1;
        auto readiness = asb::dualsense::probeNewVirtualDualSense(
            dualSenseBaseline, asb::dualsense::VirtualDualSenseProbeTiming{},
            dualSenseProbeEnvironment, report, probeError);
        if (readiness) {
            std::cout << "virtual_startup_probe="
                      << asb::dualsense::describeVirtualDualSenseProbe(report) << '\n';
        } else {
            std::cerr << "Virtual DualSense readiness probe failed: "
                      << asb::dualsense::describeVirtualDualSenseProbe(report) << '\n';
        }
        virtualProbeReports.push_back(std::move(report));
        return readiness;
    };
    const auto waitForRemoval = [&dualSenseBaseline, &dualSenseProbeEnvironment,
                                 &startup](std::string& removalError) {
        startup.enter("virtual-dualsense");
        return asb::dualsense::waitForVirtualDualSenseRemoval(
            dualSenseBaseline, dualSenseProbeEnvironment, std::chrono::milliseconds(2000),
            std::chrono::milliseconds(150), removalError);
    };
    asb::dualsense::VirtualDualSenseStartupHooks startupHooks{};
    startupHooks.stopRequested = stopRequested;
    startupHooks.beforeAttempt = [&dualSenseBaseline](std::size_t) {
        dualSenseBaseline.reset(snapshotDualSensePaths());
    };

    if (stopRequested()) return cancelStartup();
    startup.enter("virtual-dualsense");
    asb::dualsense::VirtualDualSenseStartupResult startupResult{};
    if (!asb::dualsense::startVerifiedVirtualDualSense(
            *virtualDualSense, initialInput, feedbackHandler, probeFirmware,
            waitForRemoval, 2, startupResult, error, startupHooks)) {
        if (audioProtectionFuture.valid()) {
            (void)audioProtectionFuture.get();
        }
        if (startupResult.failure == asb::dualsense::VirtualDualSenseStartupFailure::Cancelled) {
            return cancelStartup();
        }
        std::cerr << error << '\n';
        const int exitCode =
            startupResult.failure ==
                    asb::dualsense::VirtualDualSenseStartupFailure::BackendOpen
                ? 6
                : startupResult.failure ==
                          asb::dualsense::VirtualDualSenseStartupFailure::InitialInput
                      ? 8
                      : 9;
        return failSession(exitCode, error);
    }
    const auto virtualInputReadyAt = startupResult.inputReadyAt;
    const auto firmwareCheckedAt = startupResult.verifiedAt;
    const auto virtualFirmware = startupResult.firmware;
    if (startupResult.attempts > 1) {
        std::cout << "Virtual DualSense readiness recovered after one automatic recreation.\n";
    }

    using MonitorPtr = std::unique_ptr<asb::platform::HidTransport,
                                       void (*)(asb::platform::HidTransport*)>;
    MonitorPtr virtualInputMonitor(nullptr, asb::platform::destroyHidTransport);
    if (options.verifyVirtualInput && startupResult.deviceInfo &&
        startupResult.deviceInfo->inputReportLength >= 64) {
        std::string openError;
        virtualInputMonitor.reset(
            asb::platform::createHidTransport(*startupResult.deviceInfo, openError));
        if (!virtualInputMonitor) error = std::move(openError);
    }
    if (options.verifyVirtualInput && !virtualInputMonitor) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        while (std::chrono::steady_clock::now() < deadline && !virtualInputMonitor) {
            std::string enumerateError;
            const auto devices = asb::platform::enumerateHidDevices(enumerateError);
            for (const auto& info : devices) {
                if (info.vendorId == 0x054C && info.productId == 0x0CE6 &&
                    info.usagePage == 0x0001 && info.usage == 0x0005 &&
                    info.inputReportLength >= 64 && !dualSenseBaseline.contains(info.path)) {
                    std::string openError;
                    virtualInputMonitor.reset(asb::platform::createHidTransport(info, openError));
                    if (!virtualInputMonitor) error = std::move(openError);
                    break;
                }
            }
            if (!virtualInputMonitor) std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        if (!virtualInputMonitor) {
            virtualDualSense->close();
            std::cerr << "Could not open the virtual DualSense HID input for verification: "
                      << (error.empty() ? "interface not found" : error) << '\n';
            return failSession(9, "Could not open the virtual DualSense HID input for verification: " +
                                      (error.empty() ? std::string("interface not found") : error));
        }
    }

    if (stopRequested()) {
        virtualDualSense->close();
        return cancelStartup();
    }
    if (sessionControl) sessionControl->markProgress(asb::platform::SessionProgress::VirtualReady);

    std::unique_ptr<asb::ApexProfileRestoreGuard> profileRestoreOnExit;
    const auto restoreTemporaryApexProfile =
        [&profileRestoreOnExit, &physicalIsolation](std::string& restoreError) {
            restoreError.clear();
            if (!profileRestoreOnExit) return true;
            if (!profileRestoreOnExit->restore(restoreError)) return false;
            if (!physicalIsolation.confirmApexProfileRestored(restoreError)) {
                return false;
            }
            return true;
        };
    bool parallelInputTransportRestoreRequired = false;
    const auto restoreParallelInputTransport = [&](std::string& restoreError) {
        restoreError.clear();
        if (!options.parallelChild || !parallelInputTransportRestoreRequired ||
            !originalInputTransport) {
            return true;
        }
        std::string transportError;
        for (int attempt = 1; attempt <= 3; ++attempt) {
            if (device->setInputTransport(originalInputTransport->controllerData,
                                          originalInputTransport->rawData,
                                          transportError)) {
                parallelInputTransportRestoreRequired = false;
                return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(120));
        }
        restoreError = "could not restore the original Apex 5 input transport: " +
                       transportError;
        return false;
    };
    const auto rollbackFailedProfileStartup =
        [&virtualDualSense, &profileRestoreOnExit, &physicalIsolation,
         &restoreTemporaryApexProfile, &restoreParallelInputTransport,
         &options, &failSession](int exitCode, std::string message) {
            virtualDualSense->close();
            std::string profileRollbackError;
            bool profileRolledBack =
                restoreTemporaryApexProfile(profileRollbackError);
            std::string transportRollbackError;
            const bool transportRolledBack =
                restoreParallelInputTransport(transportRollbackError);
            std::string isolationRollbackError;
            bool isolationRolledBack = true;
            if (!options.parallelChild) {
                isolationRolledBack =
                    physicalIsolation.restore(isolationRollbackError);
            }
            if (!options.parallelChild && isolationRolledBack && profileRestoreOnExit) {
                profileRolledBack = true;
                profileRestoreOnExit->dismiss();
            }
            if (!profileRolledBack) {
                message += "; original profile rollback failed: " +
                           profileRollbackError;
            }
            if (!transportRolledBack) {
                message += "; Apex 5 input-transport rollback failed: " +
                           transportRollbackError;
            }
            if (!isolationRolledBack) {
                message += "; controller session rollback failed: " +
                           isolationRollbackError;
            }
            std::cerr << message << '\n';
            return failSession(exitCode, message);
        };

    asb::platform::PhysicalInputSourceStats retiredInputStats{};
    bool inputTransportRecoveryArmed = false;
    unsigned int independentTriggerStartupRecoveries = 0;
    unsigned int independentTriggerRuntimeRecoveries = 0;
    asb::platform::IndependentTriggerLossPolicy independentTriggerLoss;
    const auto armInputTransportRecovery = [&]() {
        if (inputTransportRecoveryArmed) return true;
        if (!originalInputTransport) {
            error = "The original Apex 5 input transport is unknown; LT/RT recovery "
                    "was refused to preserve controller settings.";
            return false;
        }
        if (options.parallelChild) {
            parallelInputTransportRestoreRequired = true;
            inputTransportRecoveryArmed = true;
            return true;
        }
        if (!physicalIsolation.armApexInputTransportRestore(
                originalInputTransport->controllerData,
                originalInputTransport->rawData, error)) return false;
        inputTransportRecoveryArmed = true;
        return true;
    };
    if (stopRequested()) return rollbackFailedProfileStartup(10, startupCancellation());
    startup.enter("controller-routing");
    const bool inputTransportRefreshRequired =
        apex5 && originalInputTransport &&
        (profileSwitchRequired || !originalInputTransport->controllerData ||
         !originalInputTransport->rawData);
    if (inputTransportRefreshRequired) {
        if (!armInputTransportRecovery()) {
            return rollbackFailedProfileStartup(
                11, "Could not arm Apex 5 input-transport recovery: " + error);
        }
        accumulatePhysicalInputStats(retiredInputStats, inputSource->stats());
        inputSource.reset();
    }

    if (profileSwitchRequired) {
        profileRestoreOnExit = std::make_unique<asb::ApexProfileRestoreGuard>(
            *device, originalProfile->slot);
        error.clear();
        profileSwitchAcknowledged =
            device->applyProfile(*options.apexProfileSlot, error);
        const std::string applyError = error;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));

        asb::flydigi::ProfileStatus applied{};
        std::string statusError;
        const bool statusRead = device->readProfileStatus(applied, statusError);
        if (!statusRead || applied.switchBank ||
            applied.slot != *options.apexProfileSlot) {
            std::string message = "Could not verify the requested " + profileModelName + " profile";
            if (!profileSwitchAcknowledged && !applyError.empty()) {
                message += ": " + applyError;
            } else if (!statusRead && !statusError.empty()) {
                message += ": " + statusError;
            } else if (statusRead) {
                message += ": controller reported raw slot " +
                           std::to_string(applied.rawSlot);
            }
            return rollbackFailedProfileStartup(15, std::move(message));
        }

        // Selecting an onboard profile can reapply that slot's trigger mode.
        // Re-establish the bridge's neutral output baseline before declaring
        // the session ready, without modifying the saved onboard profile.
        std::string baselineError;
        if (!apex6Pro && !device->clearAll(baselineError)) {
            return rollbackFailedProfileStartup(
                4, "Could not establish a Normal trigger baseline after the "
                   "Apex 5 profile switch: " + baselineError);
        }
        if (options.routeRumble && !apex6Pro && !device->stopRumble(baselineError)) {
            return rollbackFailedProfileStartup(
                12, "Could not establish a stopped grip-rumble baseline after "
                    "the Apex 5 profile switch: " + baselineError);
        }

        // The firmware applies the new profile about one second after its ACK.
        std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    }

    if (inputTransportRefreshRequired) {
        std::string transportError;
        if (!device->setInputTransport(true, true, transportError)) {
            return rollbackFailedProfileStartup(
                8, "Could not restart the Apex 5 physical input stream after "
                   "transport refresh: " + transportError);
        }

        const auto reopenDeadline = std::chrono::steady_clock::now() +
                                    std::chrono::milliseconds(1500);
        std::string reopenError;
        do {
            reopenError.clear();
            inputSource = asb::platform::openPhysicalInputSource(
                device->info(), options.xinputIndex, reopenError);
            if (!inputSource) {
                std::this_thread::sleep_for(std::chrono::milliseconds(25));
            }
        } while (!inputSource && std::chrono::steady_clock::now() < reopenDeadline);
        if (!inputSource) {
            return rollbackFailedProfileStartup(
                8, "Physical input source recreation failed after transport refresh: " +
                       reopenError);
        }
        inputBackend = std::string(inputSource->backendName());
        if (device->identity()) {
            inputSource->setBatteryState(
                device->identity()->batteryPercent(),
                device->identity()->chargeState());
            if (device->identity()->isApex6()) {
                inputSource->setApex6DeviceType(device->identity()->deviceType());
            }
        }
        inputSource->setRearButtonBindings(options.rearButtonBindings);

        constexpr unsigned int kRequiredFreshReports = 3;
        unsigned int freshReports = 0;
        const auto validationDeadline = std::chrono::steady_clock::now() +
                                        std::chrono::milliseconds(1000);
        while (freshReports < kRequiredFreshReports &&
               std::chrono::steady_clock::now() < validationDeadline) {
            asb::dualsense::DualSenseInputState refreshedInput{};
            std::string validationError;
            const auto status = inputSource->waitForState(
                refreshedInput, std::chrono::milliseconds(100), validationError);
            if (status == asb::platform::PhysicalInputStatus::State) {
                tunePhysicalInput(refreshedInput);
                initialInput = refreshedInput;
                ++freshReports;
            } else if (status == asb::platform::PhysicalInputStatus::Disconnected ||
                       status == asb::platform::PhysicalInputStatus::Error) {
                return rollbackFailedProfileStartup(
                    8, "Physical input validation failed after transport refresh: " +
                           (validationError.empty()
                                ? std::string("the refreshed stream disconnected")
                                : validationError));
            }
        }
        if (freshReports < kRequiredFreshReports) {
            return rollbackFailedProfileStartup(
                8, "Physical input validation timed out after transport refresh; "
                   "the refreshed stream produced fewer than three reports.");
        }
        if (!virtualDualSense->updateInput(initialInput, error)) {
            return rollbackFailedProfileStartup(
                8, "Virtual DualSense resynchronization failed after transport refresh: " +
                       error);
        }
    }
    // Reuse the existing temporary-transport recovery and restore marker. An
    // ACK/readback saying rawData=true does not prove operator reports are live.
    // Reopen before changing routing so the new reader observes the restart.
    const auto restartIndependentTriggerStream =
        [&](asb::dualsense::DualSenseInputState& refreshed, std::string& restartError) {
            if (!armInputTransportRecovery()) {
                restartError = error;
                return false;
            }
            accumulatePhysicalInputStats(retiredInputStats, inputSource->stats());
            inputSource.reset();
            inputSource = asb::platform::openPhysicalInputSource(
                device->info(), options.xinputIndex, restartError);
            if (!inputSource) return false;
            if (device->identity()) {
                inputSource->setBatteryState(
                    device->identity()->batteryPercent(), device->identity()->chargeState());
                if (device->identity()->isApex6()) {
                    inputSource->setApex6DeviceType(device->identity()->deviceType());
                }
            }
            inputSource->setRearButtonBindings(options.rearButtonBindings);
            // Never disable controllerData or switch onboard profiles here.
            if (!device->setInputTransport(true, false, restartError) ||
                !device->setInputTransport(true, true, restartError)) return false;
            const auto status = inputSource->waitForState(
                refreshed, std::chrono::milliseconds(1000), restartError);
            if (status != asb::platform::PhysicalInputStatus::State) {
                if (restartError.empty()) restartError = "No mapped input state arrived after LT/RT stream restart.";
                return false;
            }
            // A generic XInput fallback must not masquerade as recovery of the
            // selected mapped/vendor source, especially under Full Screen Experience.
            if (!inputSource->requiresIndependentTriggers()) {
                restartError = "LT/RT recovery did not reacquire the Apex 5 combined-axis mapped/vendor source.";
                return false;
            }
            inputBackend = std::string(inputSource->backendName());
            return validateIndependentTriggerStream(
                *inputSource, refreshed, std::chrono::milliseconds(1000), restartError);
        };
    startup.enter("trigger-validation");
    if (apex5 && inputSource->requiresIndependentTriggers()) {
        std::string triggerValidationError;
        if (!validateIndependentTriggerStream(
                *inputSource, initialInput, std::chrono::milliseconds(1000),
                triggerValidationError)) {
            std::cerr << "Apex 5 independent LT/RT stream unavailable; attempting one "
                         "temporary routing restart: " << triggerValidationError << std::endl;
            ++independentTriggerStartupRecoveries;
            if (!restartIndependentTriggerStream(initialInput, triggerValidationError)) {
                return rollbackFailedProfileStartup(
                    8, "Apex 5 independent LT/RT validation failed after one restart: " +
                           triggerValidationError);
            }
        }
        if (!virtualDualSense->updateInput(initialInput, error)) {
            return rollbackFailedProfileStartup(
                8, "Virtual DualSense LT/RT resynchronization failed: " + error);
        }
        std::cout << "Apex 5 independent LT/RT stream verified." << std::endl;
    } else if (apex5 && inputSource->stats().vendorStates == 0) {
        std::cerr << "Warning: the Apex 5 vendor motion stream produced no state "
                     "during initialization. Standard controls remain active; "
                     "motion data will be merged if the stream resumes.\n";
    }

    startup.enter("feedback-start");
    if (!device->startAsyncWrites(error)) {
        virtualDualSense->close();
        return failSession(11, "Could not start the APEX feedback writer: " + error);
    }
    if (apex6Pro) {
        // A previous session (or an interrupted one) may have left the
        // voice-coil stream latched. Clear it before enabling a new stream so
        // a bridge restart cannot immediately resume a stuck vibration.
        std::string clearError;
        (void)device->disableApex6Haptics(clearError);
    }
    if (apex6Bridge && !apex6Bridge->start(error)) {
        virtualDualSense->close();
        return failSession(11, "Could not start the Apex 6 haptic stream: " + error);
    }

    if (apex6Pro && options.routeRumble && audioProtectionFuture.valid()) {
        // Prepared launch must see the audio preflight result before the game
        // opens this endpoint. APEX 4/5 retain their asynchronous startup path.
        audioProtectionOk = audioProtectionFuture.get();
        const auto format = audioProtection.hapticFormat();
        std::cout << "apex6_audio_format="
                  << asb::platform::hapticAudioFormatStatusName(format.status) << '\n'
                  << "apex6_audio_mix_channels=" << format.channels << '\n'
                  << "apex6_audio_channel_mask=" << format.channelMask << '\n'
                  << "apex6_audio_physical_speaker_mask=" << format.physicalSpeakerMask << std::endl;
        if (format.status != asb::platform::HapticAudioFormatStatus::Quadraphonic) {
            std::cerr << "Warning: virtual DualSense quadraphonic audio is not verified. "
                         "Native grip haptics may be silent. While the bridge is active, open "
                         "mmsys.cpl > Playback > Wireless Controller > Configure > Quadraphonic. "
                         "Keep your normal speakers as the default output, then restart the game "
                         "after configuration (or after recreating the bridge).\n";
        }
    }
    if (apex6Pro && options.routeRumble) {
        std::cout << "apex6_pcm_gain_percent=" << options.apex6HapticGainPercent << std::endl;
        std::cout << "apex6_vibration_strength_percent=" << options.vibrationStrengthPercent << std::endl;
        std::cout << "apex6_sample_rate_hz=" << options.apex6SampleRateHz << std::endl;
        if (options.apex6SampleRateHz == 2000) {
            std::cerr << "Apex 6 2 kHz haptic stream enabled (default, --apex6-rate 1000 turns it off; "
                         "not validated over the long term): native grip PCM is sent "
                         "at 2000 samples per second when the integrated libVIIPER supports it; "
                         "otherwise it falls back to interpolated 1 kHz data. Light stutters are "
                         "possible during long continuous effects.\n";
        }
        std::cout << "apex6_haptic_threshold_percent=0" << std::endl;
        if (options.apex6HapticGainPercent > 100) {
            std::cerr << "Experimental Apex 6 native PCM gain enabled: quiet amplitudes are "
                         "increased with bounded compression, not a linear multiplier. "
                         "Trigger effects and native frequencies are not retuned.\n";
        }
        if (kApex6ShapingOptionsEnabled) {
            std::cout << "apex6_grip_duck_percent=" << options.apex6GripDuckPercent << std::endl;
        }
        if (options.apex6GripDuckPercent > 0) {
            std::cerr << "Experimental Apex 6 grip duck enabled: grip haptics are reduced by up to "
                      << options.apex6GripDuckPercent
                      << "% as a trigger travels from 8% to 39% of its range.\n";
        }
    }
    if (apex6Pro) {
        std::cout << "apex6_trigger_strength_percent=" << options.triggerStrengthPercent << std::endl;
        if (kApex6ShapingOptionsEnabled) {
            std::cout << "apex6_trigger_ceiling_percent=" << options.apex6TriggerCeilingPercent << std::endl;
        }
        if (options.apex6TriggerCeilingPercent < 100) {
            std::cerr << "Experimental Apex 6 trigger ceiling enabled: trigger vibration is softly "
                         "limited to "
                      << options.apex6TriggerCeilingPercent << "% of full scale.\n";
        }
    }
    if (options.speakerAudioRouting || options.microphoneAudioRouting) {
        if (options.speakerAudioRouting && audioProtectionFuture.valid()) {
            audioProtectionOk = audioProtectionFuture.get();
            if (!audioProtectionOk) {
                std::cerr << "Warning: Windows default-audio protection failed: "
                          << audioProtectionError << '\n';
            }
        }
        asb::platform::AudioRoutingConfig audioConfig;
        audioConfig.speakerEnabled = options.speakerAudioRouting;
        audioConfig.speakerOutputDeviceId = resolvedSpeakerAudioOutputDeviceId;
        audioConfig.speakerGainPercent = options.speakerAudioGainPercent;
        audioConfig.microphoneEnabled =
            options.microphoneAudioRouting && virtualDualSense->supportsMicrophoneAudio();
        audioConfig.microphoneDeviceId = resolvedMicrophoneAudioDeviceId;
        if (options.microphoneAudioRouting && !virtualDualSense->supportsMicrophoneAudio()) {
            std::cerr << "Warning: the virtual DualSense backend does not support "
                         "microphone routing; use the integrated libVIIPER backend.\n";
        }
        if (audioConfig.speakerEnabled || audioConfig.microphoneEnabled) {
            auto logMutex = std::make_shared<std::mutex>();
            const auto audioLog = [logMutex](std::string_view message) {
                std::lock_guard lock(*logMutex);
                std::cerr << "[audio-routing] " << std::string(message) << '\n';
            };
            auto candidate = std::make_unique<asb::platform::VirtualDualSenseAudioRouter>();
            const auto virtualSpeakerEndpointId = audioProtection.virtualRenderEndpointId();
            if (!candidate->start(
                    audioConfig, virtualSpeakerEndpointId,
                    [target = virtualDualSense.get()](
                        std::span<const std::int16_t> samples) {
                        return target->submitMicrophoneAudio(samples);
                    },
                    [target = virtualDualSense.get()]() {
                        return target->microphoneStreaming();
                    },
                    audioLog, error)) {
                std::cerr << "Warning: audio routing did not start: " << error << '\n';
            } else {
                audioRouter = std::move(candidate);
                std::cout << "Audio routing requested: speaker="
                          << (audioConfig.speakerEnabled ? "on" : "off")
                          << ", microphone="
                          << (audioConfig.microphoneEnabled ? "on" : "off") << '\n';
            }
        }
    }
    if (sessionControl) {
        const bool readyPublished = sessionControl->publish(asb::platform::SessionPhase::Ready, 0,
                                     "ASB_READY|" + device->identity()->describe(), error);
        if (readyPublished) sessionControl->markProgress(asb::platform::SessionProgress::RuntimeReady);
        if (!readyPublished ||
            !sessionControl->signalReady(error)) {
            if (audioRouter) audioRouter->stop();
            virtualDualSense->close();
            const std::string signalError = error;
            std::string profileRollbackError;
            bool profileRolledBack =
                restoreTemporaryApexProfile(profileRollbackError);
            std::string isolationRollbackError;
            const bool isolationRolledBack =
                physicalIsolation.restore(isolationRollbackError);
            if (isolationRolledBack && profileRestoreOnExit) {
                profileRolledBack = true;
                profileRestoreOnExit->dismiss();
            }
            std::string message =
                "Bridge session ready signal failed: " + signalError;
            if (!profileRolledBack) {
                message += "; original profile rollback failed: " +
                           profileRollbackError;
            }
            if (!isolationRolledBack) {
                message += "; controller session rollback failed: " +
                           isolationRollbackError;
            }
            std::cerr << message << '\n';
            return failSession(13, message);
        }
    }
    startup.markReady();
    startupWatchdog.stop();

    const auto initializedAt = std::chrono::steady_clock::now();
    const auto initializationMilliseconds =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            initializedAt - initializationStartedAt).count();
    const auto physicalInputInitializationMilliseconds =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            physicalInputReadyAt - initializationStartedAt).count();
    const auto virtualInputInitializationMilliseconds =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            virtualInputReadyAt - physicalInputReadyAt).count();
    const auto firmwareInitializationMilliseconds =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            firmwareCheckedAt - virtualInputReadyAt).count();
    const auto isolationInitializationMilliseconds =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            isolationReadyAt - isolationStartedAt).count();
    const auto processUsageStarted = processUsageSnapshot();

    std::cout << "APEX verified: " << device->identity()->describe()
              << ", connection: " << device->identity()->connectionName() << '\n'
              << (apex6Pro
                      ? "Apex 6 trigger-vibration routing enabled.\n"
                      : "Adaptive-trigger routing enabled.\n")
              << (apex6Pro && options.routeRumble
                      ? "Apex 6 grip voice-coil and DualSense audio-haptics routing enabled.\n"
                      : rumbleBridge
                          ? "Grip-rumble and DualSense audio-haptics routing enabled.\n"
                          : "Grip-rumble and audio haptics routing remain disabled.\n")
              << (lightbarBridge
                      ? "DualSense lightbar RGB synchronization enabled (brightness " +
                            std::to_string(lightbarBridge->brightness()) +
                            "%: slider " + std::to_string(lightbarBridge->maxBrightness()) +
                            "%, Space Station stored " +
                            std::to_string(lightbarBridge->storedBrightness()) +
                            "%).\n"
                      : std::string{})
              << "All APEX controls are proxied through " << inputBackend
              << " into the virtual DualSense.\n"
              << "Virtual DualSense backend: "
              << virtualDualSense->stats().backendVersion << ".\n"
              << (virtualFirmware
                      ? "Virtual DualSense firmware " +
                            hex16(virtualFirmware->updateVersion) +
                            (virtualFirmware->updateVersion >= 0x0630
                                 ? " verified.\n"
                                 : " is obsolete; newer games may disable native feedback.\n")
                      : "")
              << (virtualInputMonitor ? "Virtual DualSense HID input verification is enabled.\n" : "")
              << (options.touchpadProfile != asb::dualsense::TouchpadGestureProfile::None
                      ? "Touchpad gesture profile: " +
                            std::string(asb::dualsense::touchpadGestureProfileName(
                                options.touchpadProfile)) + ".\n"
                      : "")
              << (options.touchpadStickMode != asb::dualsense::TouchpadStickMode::Off
                      ? "Touchpad stick mode: " +
                            std::string(asb::dualsense::touchpadStickModeName(
                                options.touchpadStickMode)) +
                            " (buttons: " +
                            asb::dualsense::formatTouchpadStickButtons(
                                options.touchpadStickButtons) +
                            "; move a stick for touch, press L3/R3 for a click).\n"
                      : "")
              << (options.apexProfileSlot
                      ? "Apex onboard profile: " +
                            std::to_string(*options.apexProfileSlot + 1) +
                            (originalProfile && originalProfile->slot !=
                                                    *options.apexProfileSlot
                                 ? " (temporary; original profile " +
                                       std::to_string(originalProfile->slot + 1) +
                                       " will be restored).\n"
                                 : " (already active).\n")
                      : "")
              << (physicalIsolation.active()
                      ? "The original APEX game and vendor HID interfaces are hidden for this bridge session only.\n"
                      : "")
              << (sessionControl ? "Bridge session IPC is ready.\n" : "")
              << (rumbleBridge
                      ? "Audio-haptics activation threshold: " +
                            std::to_string(options.hapticThresholdPercent) + "%\n"
                      : "")
              << (options.duration ? "Bridge running...\n" : "Bridge running; press Ctrl+C to stop cleanly.\n");
    std::atomic<bool> dockControllerCharging{false};
    std::atomic<bool> dockChargingKnown{true};
    std::atomic<bool> dockControllerOff{false};
    std::optional<asb::cli::BridgeDockProfileSync> dockProfileSync;
    if (options.dockProfileSync && device && device->identity() &&
        device->identity()->supportsProfileSlots()) {
        // The identity read at bridge start is not a reliable charging signal
        // for Apex 6 (it can still report the pre-charge state for a moment).
        // Treat every Apex 6 start as "possibly charging" and pause the dock
        // upload until the first battery/charge refresh gives a fresh answer.
        // Otherwise the profile digit would be uploaded for a second at bridge
        // start while the controller is already charging on the dock.
        const bool chargeStateUnknown = device->identity()->isApex6();
        dockControllerCharging.store(
            chargeStateUnknown ||
                initialInput.chargeState != asb::dualsense::chargeStatus::kDischarging,
            std::memory_order_relaxed);
        dockChargingKnown.store(!chargeStateUnknown, std::memory_order_relaxed);
        dockProfileSync.emplace(*device,
            [&dockControllerCharging]() {
                return dockControllerCharging.load(std::memory_order_relaxed);
            },
            [&dockChargingKnown]() {
                return dockChargingKnown.load(std::memory_order_relaxed);
            },
            [&dockControllerOff]() {
                return dockControllerOff.load(std::memory_order_relaxed);
            });
        dockProfileSync->start();
        std::cout << "Dock profile sync enabled: the active onboard profile is shown "
                     "on a connected Flydigi Charging Dock 2 Pro.\n";
    }
    const auto started = initializedAt;
    bool disconnected = false;
    bool inputProxyFailed = false;
    std::string inputProxyError;
    std::optional<asb::dualsense::DualSenseInputState> lastPhysicalInput = initialInput;
    std::optional<asb::dualsense::DualSenseInputState> lastForwardedInput = initialInput;
    std::uint64_t inputSamples = 1;
    std::uint64_t buttonTransitions = 0;
    std::uint16_t seenButtons = 0;
    std::uint8_t seenDpad = 0;
    std::uint8_t maximumL2 = 0;
    std::uint8_t maximumR2 = 0;
    std::uint8_t maximumSimultaneousTriggers = 0;
    std::uint64_t simultaneousTriggerReports = 0;
    std::uint8_t minimumRightStickX = initialInput.rx;
    std::uint8_t maximumRightStickX = initialInput.rx;
    std::uint8_t minimumRightStickY = initialInput.ry;
    std::uint8_t maximumRightStickY = initialInput.ry;
    std::uint64_t virtualInputReports = 0;
    std::uint8_t virtualSeenFace = 0;
    std::uint8_t virtualSeenShoulders = 0;
    std::uint8_t virtualSeenSystem = 0;
    std::uint16_t virtualSeenDpadHats = 0;
    std::uint8_t virtualMaximumL2 = 0;
    std::uint8_t virtualMaximumR2 = 0;
    std::uint8_t virtualMaximumSimultaneousTriggers = 0;
    std::uint64_t virtualSimultaneousTriggerReports = 0;
    std::uint8_t virtualMinimumRightStickX = 0xFF;
    std::uint8_t virtualMaximumRightStickX = 0;
    std::uint8_t virtualMinimumRightStickY = 0xFF;
    std::uint8_t virtualMaximumRightStickY = 0;
    std::uint64_t virtualTouchStarts = 0;
    std::uint64_t virtualTouchActiveReports = 0;
    std::uint64_t virtualTouchMovementReports = 0;
    std::uint64_t coalescedInputReports = 0;
    std::uint64_t keepaliveInputReports = 0;
    std::uint64_t forwardedPhysicalReports = 1;
    MicrosecondLatencyHistogram forwardingLatency;
    std::uint16_t virtualTouchMinimumX = 0xFFFF;
    std::uint16_t virtualTouchMaximumX = 0;
    std::uint16_t virtualTouchMinimumY = 0xFFFF;
    std::uint16_t virtualTouchMaximumY = 0;
    bool virtualTouchWasActive = false;
    std::uint16_t previousVirtualTouchX = 0;
    std::uint16_t previousVirtualTouchY = 0;
    std::vector<std::uint8_t> virtualInputBuffer(64, 0);
    ButtonHoldTracker mappedTouchpadHold;
    ButtonHoldTracker virtualTouchpadHold;
    asb::dualsense::TouchpadGestureMapper touchpadGestureMapper(
        options.touchpadProfile);
    asb::dualsense::TouchpadStickMapper touchpadStickMapper(
        options.touchpadStickMode);
    std::uint64_t touchpadSuppressedReports = 0;
    auto lastInputForwardedAt = std::chrono::steady_clock::now();
    constexpr auto kInputKeepalive = std::chrono::milliseconds(100);
    auto lastBatteryRefreshAt = std::chrono::steady_clock::now();
    constexpr auto kBatteryRefreshInterval = std::chrono::seconds(15);
    constexpr bool kApex6PeriodicBatteryRefresh = true;
    asb::flydigi::Apex6BatteryRefresherConfig apex6BatteryConfig;
    if (options.dockProfileSync) {
        // The dock must leave the LEDs to its own charging animation while the
        // wireless controller charges. Refresh the charge state more often
        // when dock sync is on so a save/profile change during charging cannot
        // flash a profile digit over the charging animation.
        apex6BatteryConfig.interval = std::chrono::milliseconds(4000);
    }
    const auto apex6RefreshStart = options.dockProfileSync
        ? std::chrono::steady_clock::now() - apex6BatteryConfig.interval
        : std::chrono::steady_clock::now();
    asb::flydigi::Apex6BatteryRefresher apex6BatteryRefresher(
        apex6RefreshStart, apex6BatteryConfig);
    bool apex6BatteryRefreshDisableReported = false;
    bool dockChargeStateKnown = !(device && device->identity() &&
        device->identity()->isApex6());
    const auto updateDockChargingState = [&]() {
        if (!options.dockProfileSync) return;
        if (device && device->identity() && device->identity()->isApex6() &&
            apex6BatteryRefresher.disabledReason() !=
                asb::flydigi::Apex6BatteryRefreshDisabled::None) {
            // The battery refresh was switched off for this session; don't
            // risk freezing the dock sync in the charging state forever.
            dockChargeStateKnown = true;
            dockChargingKnown.store(true, std::memory_order_relaxed);
            dockControllerCharging.store(false, std::memory_order_relaxed);
            return;
        }
        if (!dockChargeStateKnown) return;
        dockChargingKnown.store(true, std::memory_order_relaxed);
        const bool rawCharging = lastPhysicalInput &&
            lastPhysicalInput->chargeState != asb::dualsense::chargeStatus::kDischarging;
        dockControllerCharging.store(rawCharging, std::memory_order_relaxed);
    };
    asb::platform::PhysicalInputFreshnessWatchdog inputFreshness(
        std::chrono::seconds(1), started);
    asb::Apex4GyroValidation apex4GyroValidation;
    std::string asyncWriteError;

    enum class LossOutcome { Resumed, Stopped, GaveUp };
    const bool reattachSupported =
        options.reattachWindow.count() > 0 && device->identity().has_value();
    const bool singleControllerSession = candidateSelection.candidates <= 1;
    std::optional<asb::flydigi::Apex5Identity> lastIdentity = device->identity();
    asb::cli::PhysicalReattachBudget reattachBudget;
    unsigned int physicalReattaches = 0;
    std::chrono::milliseconds physicalLostTotal{0};
    bool physicalAbsent = false;

    const auto attachReturningController = [&](const asb::HidDeviceInfo& lostInterface,
                                               std::string& attachError) -> bool {
        std::string findError;
        const auto candidates = asb::flydigi::Apex5Device::findCandidates(findError);
        const auto selected = asb::cli::selectReturningController(
            lostInterface, candidates, singleControllerSession && !apex6Pro);
        if (!selected) {
            attachError = findError.empty() ? "the controller is not visible yet" : findError;
            return false;
        }
        const auto& candidate = candidates[*selected];
        if (apex6Pro && !lostInterface.serial.empty() && !candidate.serial.empty() &&
            lostInterface.serial != candidate.serial) {
            attachError = "the returning controller has a different serial number";
            return false;
        }
        if (!device->reopen(candidate, attachError)) return false;
        if (!device->verifyIdentity(attachError, stopRequested)) {
            device->closeTransport();
            return false;
        }
        const auto& returned = *device->identity();
        if (apex6Pro && (!lastIdentity || !returned.isApex6() ||
                         returned.deviceType() != lastIdentity->deviceType() ||
                         !returned.supportsRealtimeHaptics())) {
            attachError = "the returning device does not match the original Apex 6 haptics model";
            device->closeTransport();
            return false;
        }
        if (lastIdentity &&
            !asb::cli::sameControllerFamily(lastIdentity->isApex4(), lastIdentity->isApex5(),
                                            returned.isApex4(), returned.isApex5())) {
            attachError = "a different APEX model answered on the returning interface";
            device->closeTransport();
            return false;
        }
        return true;
    };

    unsigned int isolationRefreshFailures = 0;
    // A controller port/HID-node restart can take several seconds to rebuild
    // every interface. Retry the isolation refresh for roughly 30 seconds so
    // the returning controller is not declared fatal while its gamepad nodes
    // are still being re-enumerated.
    constexpr unsigned int kMaximumIsolationRefreshFailures = 60;
    const auto bringUpReturnedController =
        [&](asb::dualsense::DualSenseInputState& fresh, std::string& bringUpError,
            bool& fatal) -> bool {
        fatal = false;
        std::string isolationError;
        if (!options.parallelChild &&
            !physicalIsolation.refreshTargets(device->info(), isolationError)) {
            bringUpError = "controller isolation could not be refreshed: " + isolationError;
            fatal = ++isolationRefreshFailures >= kMaximumIsolationRefreshFailures;
            return false;
        }
        isolationRefreshFailures = 0;
        if (apex5) {
            std::optional<asb::flydigi::ProfileStatus> profile;
            std::optional<asb::flydigi::InputTransportStatus> transport;
            std::string statusError;
            if (options.apexProfileSlot) {
                asb::flydigi::ProfileStatus status{};
                if (device->readProfileStatus(status, statusError)) profile = status;
            }
            asb::flydigi::InputTransportStatus transportStatus{};
            if (device->readInputTransportStatus(transportStatus, statusError)) {
                transport = transportStatus;
            }
            const auto steps = asb::cli::planPhysicalReattach(
                options.apexProfileSlot, profile, transport);
            if (steps.applyProfile) {
                if (!device->applyProfile(*options.apexProfileSlot, bringUpError)) return false;
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
                asb::flydigi::ProfileStatus applied{};
                if (!device->readProfileStatus(applied, bringUpError) || applied.switchBank ||
                    applied.slot != *options.apexProfileSlot) {
                    if (bringUpError.empty()) bringUpError = "the requested profile was not retained";
                    return false;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(1100));
            }
            if (steps.setInputTransport) {
                error.clear();
                if (!armInputTransportRecovery()) {
                    bringUpError = error;
                    fatal = true;
                    return false;
                }
                if (!device->setInputTransport(true, true, bringUpError)) return false;
            }
        }
        if (apex6Pro) {
            if (options.apexProfileSlot) {
                asb::flydigi::ProfileStatus current{};
                if (!device->readProfileStatus(current, bringUpError)) return false;
                if (current.switchBank) {
                    bringUpError = "the Apex 6 is using its Switch profile bank";
                    return false;
                }
                if (current.slot != *options.apexProfileSlot) {
                    // Only switch a slot if startup already armed rollback for it.
                    if (!profileRestoreOnExit) {
                        bringUpError = "restore the requested Apex 6 onboard slot to resume";
                        return false;
                    }
                    if (!device->applyProfile(*options.apexProfileSlot, bringUpError)) return false;
                    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
                    if (!device->readProfileStatus(current, bringUpError) || current.switchBank ||
                        current.slot != *options.apexProfileSlot) {
                        if (bringUpError.empty()) {
                            bringUpError = "the requested Apex 6 onboard slot was not retained";
                        }
                        return false;
                    }
                }
            }
            if (kApex6MotionRouting && asb::flydigi::apex6::hasImu(device->identity()->features())) {
                apex6MotionRouting = std::make_unique<asb::ApexMotionDiagnosticGuard>(*device);
                if (!apex6MotionRouting->enable(bringUpError)) return false;
            }
        } else {
            if (!device->clearAll(bringUpError)) return false;
            if (options.routeRumble && !device->stopRumble(bringUpError)) return false;
        }

        std::unique_ptr<asb::platform::PhysicalInputSource> reopened;
        const auto reopenDeadline =
            std::chrono::steady_clock::now() + std::chrono::milliseconds(1500);
        do {
            bringUpError.clear();
            reopened = asb::platform::openPhysicalInputSource(
                device->info(), options.xinputIndex, bringUpError);
            if (!reopened) std::this_thread::sleep_for(std::chrono::milliseconds(25));
        } while (!reopened && std::chrono::steady_clock::now() < reopenDeadline &&
                 !stopRequested());
        if (!reopened) return false;
        if (device->identity()) {
            reopened->setBatteryState(device->identity()->batteryPercent(),
                                      device->identity()->chargeState());
            if (device->identity()->isApex6()) {
                reopened->setApex6DeviceType(device->identity()->deviceType());
            }
        }
        reopened->setRearButtonBindings(options.rearButtonBindings);
        if (apex6Pro &&
            !asb::cli::compatibleApex6ReattachBackend(inputBackend, reopened->backendName())) {
            bringUpError = "waiting for the original Apex 6 input backend";
            return false;
        }
        const bool requireImu = apex6Pro &&
                                asb::cli::hasApex6VendorImu(reopened->backendName()) &&
                                 asb::flydigi::apex6::hasImu(device->identity()->features());
        constexpr unsigned int kRequiredFreshReports = 3;
        unsigned int freshReports = 0;
        const auto validationDeadline =
            std::chrono::steady_clock::now() + std::chrono::milliseconds(1000);
        while ((freshReports < kRequiredFreshReports ||
                (requireImu && reopened->stats().vendorStates == 0)) &&
               std::chrono::steady_clock::now() < validationDeadline && !stopRequested()) {
            asb::dualsense::DualSenseInputState sample{};
            std::string sampleError;
            const auto status = reopened->waitForState(
                sample, std::chrono::milliseconds(100), sampleError);
            if (status == asb::platform::PhysicalInputStatus::State) {
                tunePhysicalInput(sample);
                fresh = sample;
                ++freshReports;
            } else if (status == asb::platform::PhysicalInputStatus::Disconnected ||
                       status == asb::platform::PhysicalInputStatus::Error) {
                bringUpError = sampleError.empty() ? "the input stream disconnected" : sampleError;
                return false;
            }
        }
        if (freshReports < kRequiredFreshReports) {
            bringUpError = "the input stream produced fewer than three reports";
            return false;
        }
        if (requireImu && reopened->stats().vendorStates == 0) {
            bringUpError = "no fresh Apex 6 vendor IMU report arrived after reconnection";
            return false;
        }
        inputSource = std::move(reopened);
        if (apex5 && inputSource->requiresIndependentTriggers()) {
            std::string triggerError;
            if (!validateIndependentTriggerStream(
                    *inputSource, fresh, std::chrono::milliseconds(1000), triggerError) &&
                !restartIndependentTriggerStream(fresh, triggerError)) {
                bringUpError = triggerError;
                return false;
            }
        }
        inputBackend = std::string(inputSource->backendName());
        if (!device->startAsyncWrites(bringUpError)) return false;
        if (apex6Pro) {
            auto writer = makeApex6Bridge();
            writer->updateTriggerPositions(fresh.l2, fresh.r2);
            device->setApex6ParkingEnabled(inputBackend.find("vendor") != std::string::npos);
            std::string clearError;
            (void)device->disableApex6Haptics(clearError);
            if (!writer->start(bringUpError)) return false;
            apex6Bridge = std::move(writer);
        }
        return true;
    };

    const auto resumeAfterPhysicalLoss =
        [&](asb::cli::PhysicalLossCause cause, std::string& failureMessage) -> LossOutcome {
        const auto lostAt = std::chrono::steady_clock::now();
        if (!reattachBudget.allows(lostAt)) {
            failureMessage = "The physical APEX was lost too many times within 10 minutes; "
                             "automatic reattachment stopped.";
            return LossOutcome::GaveUp;
        }
        reattachBudget.record(lostAt);
        std::cout << "Physical APEX lost ("
                  << asb::cli::describePhysicalLossCause(cause)
                  << "); the virtual DualSense stays connected. Waiting up to "
                  << options.reattachWindow.count() << " s for the controller." << std::endl;
        if (sessionControl) sessionControl->markProgress(asb::platform::SessionProgress::PhysicalLost);

        asb::dualsense::DualSenseInputState neutral{};
        if (lastPhysicalInput) {
            neutral.batteryPercent = lastPhysicalInput->batteryPercent;
            neutral.chargeState = lastPhysicalInput->chargeState;
        }
        std::string neutralError;
        (void)virtualDualSense->updateInput(neutral, neutralError);
        lastForwardedInput = neutral;
        touchpadStickMapper.reset();

        const asb::HidDeviceInfo lostInterface = device->info();
        feedbackRouter.detach();
        if (lightbarBridge) lightbarBridge->suspend();
        // detach() drains callbacks before destroying their captured pointers.
        // The old voice-coil worker must join before its HID transport is closed.
        apex6Bridge.reset();
        apex6MotionRouting.reset();
        adaptiveBridge.reset();
        rumbleBridge.reset();
        device->stopAsyncWrites();
        std::string discardedWriteError;
        (void)device->takeAsyncWriteError(discardedWriteError);
        asyncWriteError.clear();
        if (inputSource) {
            accumulatePhysicalInputStats(retiredInputStats, inputSource->stats());
            inputSource.reset();
        }
        device->closeTransport();
        physicalAbsent = true;
        dockControllerOff.store(true, std::memory_order_relaxed);

        const auto deadline = lostAt + options.reattachWindow;
        auto nextKeepalive = lostAt;
        auto nextScan = lostAt;
        std::string lastReported;
        for (;;) {
            if (stopRequested()) return LossOutcome::Stopped;
            const auto now = std::chrono::steady_clock::now();
            if (options.duration && now - started >= *options.duration) return LossOutcome::Stopped;
            if (now >= deadline) {
                failureMessage = "The physical APEX did not return within " +
                                 std::to_string(options.reattachWindow.count()) + " seconds.";
                return LossOutcome::GaveUp;
            }
            if (!virtualDualSense->connected()) {
                disconnected = true;
                if (sessionControl) sessionControl->markInterrupted(
                    asb::platform::SessionInterruption::VirtualDisconnected);
                failureMessage = "The virtual DualSense disconnected while waiting for the physical APEX.";
                return LossOutcome::GaveUp;
            }
            if (now >= nextKeepalive) {
                nextKeepalive = now + asb::cli::kReattachNeutralKeepalive;
                (void)virtualDualSense->updateInput(neutral, neutralError);
            }
            if (now >= nextScan) {
                std::string attachError;
                bool attached = attachReturningController(lostInterface, attachError);
                std::string bringUpError;
                bool fatal = false;
                asb::dualsense::DualSenseInputState fresh{};
                if (attached) {
                    attached = bringUpReturnedController(fresh, bringUpError, fatal);
                    if (!attached) {
                        apex6MotionRouting.reset(); // undo a partially enabled vendor route while open
                        if (inputSource) {
                            accumulatePhysicalInputStats(retiredInputStats, inputSource->stats());
                            inputSource.reset();
                        }
                        device->closeTransport();
                    }
                }
                if (fatal) {
                    failureMessage = "Could not reattach the physical APEX: " + bringUpError;
                    return LossOutcome::GaveUp;
                }
                if (attached) {
                    adaptiveBridge = !apex6Pro ? makeAdaptiveBridge()
                                               : std::unique_ptr<asb::dualsense::AdaptiveTriggerBridge>{};
                    if (!apex6Pro && options.routeRumble) rumbleBridge = makeRumbleBridge();
                    if (lightbarBridge) (void)lightbarBridge->resume();
                    feedbackRouter.attach(makeFeedbackSink(), /*replayTriggers=*/!apex6Pro);
                    if (!virtualDualSense->updateInput(fresh, neutralError)) {
                        if (sessionControl) sessionControl->markInterrupted(
                            asb::platform::SessionInterruption::VirtualDisconnected);
                        failureMessage = "Virtual DualSense resynchronization failed: " + neutralError;
                        return LossOutcome::GaveUp;
                    }
                    const auto resumedAt = std::chrono::steady_clock::now();
                    lastPhysicalInput = fresh;
                    if (options.dockProfileSync && device->identity() &&
                        device->identity()->isApex6()) {
                        dockChargeStateKnown = false;
                        dockChargingKnown.store(false, std::memory_order_relaxed);
                        dockControllerCharging.store(true, std::memory_order_relaxed);
                    }
                    updateDockChargingState();
                    lastForwardedInput = fresh;
                    lastInputForwardedAt = resumedAt;
                    lastBatteryRefreshAt = resumedAt;
                    apex6BatteryRefresher.reset(options.dockProfileSync
                        ? resumedAt - apex6BatteryConfig.interval
                        : resumedAt);
                    apex6BatteryRefreshDisableReported = false;
                    inputFreshness.observeFreshState(resumedAt);
                    independentTriggerLoss.streamReady();
                    lastIdentity = device->identity();
                    physicalAbsent = false;
                    dockControllerOff.store(false, std::memory_order_relaxed);
                    ++physicalReattaches;
                    const auto lostFor = std::chrono::duration_cast<std::chrono::milliseconds>(
                        resumedAt - lostAt);
                    physicalLostTotal += lostFor;
                    if (sessionControl) sessionControl->clearProgress(
                        asb::platform::SessionProgress::PhysicalLost);
                    std::cout << "Physical APEX reattached after " << lostFor.count()
                              << " ms: " << device->identity()->describe()
                              << ", connection: " << device->identity()->connectionName()
                              << "; the game keeps its virtual DualSense." << std::endl;
                    return LossOutcome::Resumed;
                }
                const std::string reason = !attachError.empty() ? attachError : bringUpError;
                if (!reason.empty() && reason != lastReported) {
                    lastReported = reason;
                    std::cout << "Waiting for the physical APEX: " << reason << std::endl;
                }
                nextScan = std::chrono::steady_clock::now() + asb::cli::kReattachPollInterval;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    };

    const auto handleLoss = [&](asb::cli::PhysicalLossCause cause,
                                asb::platform::SessionInterruption interruption,
                                std::string_view legacyMessage) -> LossOutcome {
        std::string failureMessage;
        const auto outcome = reattachSupported
            ? resumeAfterPhysicalLoss(cause, failureMessage)
            : LossOutcome::GaveUp;
        if (outcome != LossOutcome::GaveUp) return outcome;
        inputProxyFailed = true;
        if (sessionControl) sessionControl->markInterrupted(
            physicalAbsent ? asb::platform::SessionInterruption::PhysicalDisconnected
                           : interruption);
        if (!failureMessage.empty()) {
            inputProxyError = failureMessage;
        } else if (inputProxyError.empty()) {
            inputProxyError = std::string(legacyMessage);
        }
        return outcome;
    };

    const auto feedbackFailureSeen = [&]() {
        return (adaptiveBridge && adaptiveBridge->failed()) ||
               (apex6Bridge && apex6Bridge->failed()) ||
               (rumbleBridge && rumbleBridge->failed()) ||
               device->takeAsyncWriteError(asyncWriteError);
    };

    const auto publishTuning = [&](std::uint32_t requestSequence) {
        if (!sessionTuning) return;
        asb::platform::SessionTuningApplied applied;
        applied.requestSequence = requestSequence;
        applied.triggerStrengthPercent = options.triggerStrengthPercent;
        applied.vibrationStrengthPercent = options.vibrationStrengthPercent;
        applied.gripMute = liveGripMute ? 1U : 0U;
        applied.triggerEffectsOff = liveTriggerEffectsOff ? 1U : 0U;
        applied.touchpadProfile = static_cast<std::uint32_t>(options.touchpadProfile);
        applied.apexProfileSlot = options.apexProfileSlot
            ? static_cast<std::uint32_t>(*options.apexProfileSlot)
            : asb::platform::kSessionTuningNoSlot;
        applied.sampleRateHz = apex6Pro ? (options.routeRumble ? options.apex6SampleRateHz : 1000U) : 0U;
        applied.controllerModel = apex6Pro ? 6U : apex4 ? 4U : 5U;
        sessionTuning->publishApplied(applied);
    };
    const auto applyTuning = [&](const asb::platform::SessionTuningRequest& request) {
        asb::platform::SessionTuningLimits limits;
        limits.maxTriggerPercent = apex6Pro ? 200U : 100U;
        limits.maxVibrationPercent = 200U;
        limits.maxTouchpadProfile = static_cast<std::uint32_t>(
            asb::dualsense::TouchpadGestureProfile::AlanWake2);
        const auto change = asb::platform::interpretSessionTuningRequest(request, limits);
        if (change.triggerStrengthPercent) options.triggerStrengthPercent = *change.triggerStrengthPercent;
        if (change.vibrationStrengthPercent) options.vibrationStrengthPercent = *change.vibrationStrengthPercent;
        if (change.gripMute) liveGripMute = *change.gripMute;
        if (change.triggerEffectsOff) liveTriggerEffectsOff = *change.triggerEffectsOff;
        if (change.touchpadProfile) {
            options.touchpadProfile =
                static_cast<asb::dualsense::TouchpadGestureProfile>(*change.touchpadProfile);
            touchpadGestureMapper.setProfile(options.touchpadProfile);
        }
        if (change.triggerStrengthPercent || change.triggerEffectsOff) {
            if (apex6Bridge) {
                apex6Bridge->setTriggerStrengthPercent(options.triggerStrengthPercent);
                apex6Bridge->setTriggerEffectsOff(liveTriggerEffectsOff);
            }
            if (adaptiveBridge) adaptiveBridge->setStrengthPercent(effectiveTriggerStrength());
        }
        if (change.vibrationStrengthPercent || change.gripMute) {
            if (apex6Bridge) {
                apex6Bridge->setVibrationStrengthPercent(options.vibrationStrengthPercent);
                apex6Bridge->setGripMute(liveGripMute);
            }
            if (rumbleBridge) rumbleBridge->setStrengthPercent(effectiveVibrationStrength());
        }
        publishTuning(request.sequence);
    };
    publishTuning(0);

    std::uint8_t mirroredRumbleLeft = 0;
    std::uint8_t mirroredRumbleRight = 0;
    while (!stopRequested()) {
        if (sessionTuning) {
            asb::platform::SessionTuningRequest tuningRequest;
            if (sessionTuning->poll(tuningRequest)) applyTuning(tuningRequest);
        }
        if (feedbackFailureSeen()) {
            if (reattachSupported &&
                handleLoss(asb::cli::PhysicalLossCause::FeedbackFailed,
                           asb::platform::SessionInterruption::FeedbackLost,
                           "Bridge stopped after an APEX feedback write failure.") ==
                    LossOutcome::Resumed) {
                continue;
            }
            break;
        }
        const auto loopNow = std::chrono::steady_clock::now();
        if (device->identity() && device->identity()->isApex5() &&
            loopNow - lastBatteryRefreshAt >= kBatteryRefreshInterval) {
            lastBatteryRefreshAt = loopNow;
            std::string refreshError;
            (void)device->requestBatteryRefresh(refreshError);
        }
        if (kApex6PeriodicBatteryRefresh && device->identity() && device->identity()->isApex6()) {
            const auto reading = apex6BatteryRefresher.tick(*device, loopNow);
            if (reading && reading->hasBatteryLevel()) {
                inputSource->setBatteryState(reading->batteryPercent(), reading->chargeState());
                dockChargeStateKnown = true;
                dockChargingKnown.store(true, std::memory_order_relaxed);
                if (dockProfileSync) {
                    dockControllerCharging.store(reading->isCharging(),
                                                 std::memory_order_relaxed);
                }
            }
            if (!apex6BatteryRefreshDisableReported &&
                apex6BatteryRefresher.disabledReason() !=
                    asb::flydigi::Apex6BatteryRefreshDisabled::None) {
                apex6BatteryRefreshDisableReported = true;
                std::cerr << "Apex 6 battery refresh switched off for this session: "
                          << asb::flydigi::describeApex6BatteryRefreshDisabled(
                                 apex6BatteryRefresher.disabledReason())
                          << ".\n";
            }
        }
        if (rumbleBridge) rumbleBridge->poll();
        if (dualRumbleMirrorActive) {
            const auto nowMs = asb::core::DualRumbleMirror::nowMs();
            const auto other = dualRumbleMirror.other();
            const auto own = dualRumbleMirror.own();
            const auto fresh = [nowMs](const asb::core::DualRumbleSample& sample) {
                return sample.timestampMs != 0 && nowMs - sample.timestampMs <= 200 &&
                       (sample.left != 0 || sample.right != 0);
            };
            const bool mirrorWanted = fresh(other) && !fresh(own);
            const std::uint8_t targetLeft = mirrorWanted ? other.left : 0;
            const std::uint8_t targetRight = mirrorWanted ? other.right : 0;
            if (targetLeft != mirroredRumbleLeft || targetRight != mirroredRumbleRight) {
                if (rumbleBridge) rumbleBridge->setMirroredRumble(targetLeft, targetRight);
                if (apex6Bridge) apex6Bridge->setMirroredRumble(targetLeft, targetRight);
                mirroredRumbleLeft = targetLeft;
                mirroredRumbleRight = targetRight;
            }
        }
        asb::dualsense::DualSenseInputState input{};
        const auto inputWait = inputSource->eventDriven()
            ? std::chrono::milliseconds(8)
            : std::chrono::milliseconds(1);
        auto inputStatus = inputSource->waitForState(
            input, inputWait, inputProxyError);
        const bool independentTriggersStale =
            (inputStatus == asb::platform::PhysicalInputStatus::State ||
             inputStatus == asb::platform::PhysicalInputStatus::Timeout) &&
            inputSource->requiresIndependentTriggers() &&
            !inputSource->independentTriggersReady();
        if (!independentTriggersStale) {
            independentTriggerLoss.streamReady();
        }
        // Stale states still forward mapped input; independent bytes are withheld.
        const auto independentTriggerAction = independentTriggersStale
            ? independentTriggerLoss.streamStale()
            : asb::platform::IndependentTriggerLossPolicy::Action::Continue;
        if (independentTriggerAction != asb::platform::IndependentTriggerLossPolicy::Action::Continue) {
            // Mapped traffic cannot keep a missing independent stream "healthy".
            // Stop forwarding before any canceled or stale trigger state leaks.
            bool recovered = false;
            if (independentTriggerAction == asb::platform::IndependentTriggerLossPolicy::Action::Recover) {
                ++independentTriggerRuntimeRecoveries;
                independentTriggerLoss.recoveryAttempted();
                std::cerr << "Apex 5 independent LT/RT stream lost; attempting a "
                             "temporary routing restart (" << independentTriggerLoss.recentRecoveries()
                          << "/" << asb::platform::IndependentTriggerLossPolicy::kMaximumRecoveriesPerWindow
                          << " in 10 min)." << std::endl;
                asb::dualsense::DualSenseInputState neutral{};
                neutral.batteryPercent = input.batteryPercent;
                neutral.chargeState = input.chargeState;
                if (virtualDualSense->updateInput(neutral, inputProxyError)) {
                    lastForwardedInput = neutral;
                    touchpadStickMapper.reset();
                    recovered = restartIndependentTriggerStream(input, inputProxyError);
                }
            } else {
                inputProxyError = "The independent Apex 5 LT/RT stream stayed unavailable after " +
                    std::to_string(asb::platform::IndependentTriggerLossPolicy::kMaximumRecoveriesPerWindow) +
                    " recoveries within 10 minutes.";
            }
            if (!recovered) {
                inputProxyFailed = true;
                if (sessionControl) sessionControl->markInterrupted(
                    asb::platform::SessionInterruption::InputStreamLost);
                if (inputProxyError.empty()) inputProxyError = "Independent Apex 5 LT/RT recovery failed.";
                break;
            }
            inputStatus = asb::platform::PhysicalInputStatus::State;
            std::cout << "Apex 5 independent LT/RT stream recovered." << std::endl;
        }
        bool forwardInput = false;
        const auto inputObservedAt = std::chrono::steady_clock::now();
        if (inputStatus == asb::platform::PhysicalInputStatus::State) {
            tunePhysicalInput(input);
            if (apex4 && apex4GyroValidation.observe(input, inputObservedAt)) {
                std::cerr << "WARNING: [bridge] APEX 4 motion sensors have reported no data yet. "
                          << "DualSense gyro aiming needs the gyro enabled in the active "
                          << "Flydigi Space Station profile (Gyro tab); motion data is only "
                          << "sent while that gyro is active.\n";
            }
            inputFreshness.observeFreshState(inputObservedAt);
            if (apex6Bridge) {
                apex6Bridge->updateTriggerPositions(input.l2, input.r2);
            }
            if (adaptiveBridge) {
                adaptiveBridge->updateTriggerPositions(input.l2, input.r2);
            }
            ++inputSamples;
            seenButtons = static_cast<std::uint16_t>(seenButtons | input.buttons);
            seenDpad = static_cast<std::uint8_t>(seenDpad | input.dpad);
            if (input.l2 > maximumL2) maximumL2 = input.l2;
            if (input.r2 > maximumR2) maximumR2 = input.r2;
            maximumSimultaneousTriggers = (std::max)(
                maximumSimultaneousTriggers, (std::min)(input.l2, input.r2));
            if (input.l2 > 30 && input.r2 > 30) {
                ++simultaneousTriggerReports;
            }
            minimumRightStickX = (std::min)(minimumRightStickX, input.rx);
            maximumRightStickX = (std::max)(maximumRightStickX, input.rx);
            minimumRightStickY = (std::min)(minimumRightStickY, input.ry);
            maximumRightStickY = (std::max)(maximumRightStickY, input.ry);
            if (lastPhysicalInput && lastPhysicalInput->buttons != input.buttons) {
                ++buttonTransitions;
            }
            lastPhysicalInput = input;
            updateDockChargingState();
            mappedTouchpadHold.observe(
                (input.buttons & asb::dualsense::button::kTouchpadClick) != 0,
                inputObservedAt);
            if (options.touchpadProfile != asb::dualsense::TouchpadGestureProfile::None) {
                touchpadGestureMapper.transform(input, inputObservedAt);
            }
            const bool touchpadModifierHeld =
                (inputSource->touchpadStickButtonMask() &
                 options.touchpadStickButtons) != 0;
            touchpadStickMapper.apply(input, touchpadModifierHeld);
            if (touchpadModifierHeld &&
                options.touchpadStickMode !=
                    asb::dualsense::TouchpadStickMode::Off) {
                // The stick controls the touchpad: hide its axes and L3/R3
                // from the game so it does not turn the camera or click.
                asb::dualsense::suppressStickInput(input);
                ++touchpadSuppressedReports;
            }
            // Changed states go out immediately; unchanged ones only as a keepalive.
            forwardInput = !lastForwardedInput || *lastForwardedInput != input ||
                           (inputSource->eventDriven() &&
                            inputObservedAt - lastInputForwardedAt >= kInputKeepalive);
            if (!forwardInput) ++coalescedInputReports;
        } else if (inputStatus == asb::platform::PhysicalInputStatus::Timeout) {
            if (inputSource->eventDriven() && inputFreshness.expired(inputObservedAt)) {
                inputProxyError =
                    "The mandatory physical APEX input stream produced no fresh "
                    "report for one second.";
                const auto outcome = handleLoss(
                    asb::cli::PhysicalLossCause::InputStale,
                    asb::platform::SessionInterruption::InputStreamLost, inputProxyError);
                if (outcome == LossOutcome::Resumed) {
                    inputProxyError.clear();
                    continue;
                }
                break;
            }
            if (lastPhysicalInput) {
                input = *lastPhysicalInput;
                if (options.touchpadProfile != asb::dualsense::TouchpadGestureProfile::None) {
                    touchpadGestureMapper.transform(input, inputObservedAt);
                }
                const bool touchpadModifierHeld =
                    (inputSource->touchpadStickButtonMask() &
                     options.touchpadStickButtons) != 0;
                touchpadStickMapper.apply(input, touchpadModifierHeld);
                if (touchpadModifierHeld &&
                    options.touchpadStickMode !=
                        asb::dualsense::TouchpadStickMode::Off) {
                    asb::dualsense::suppressStickInput(input);
                    ++touchpadSuppressedReports;
                }
                forwardInput = !lastForwardedInput ||
                               *lastForwardedInput != input ||
                               inputObservedAt - lastInputForwardedAt >= kInputKeepalive;
            }
        } else {
            const bool sourceDisconnected =
                inputStatus == asb::platform::PhysicalInputStatus::Disconnected;
            if (inputProxyError.empty()) {
                inputProxyError = sourceDisconnected
                    ? "The mandatory physical APEX input source disconnected."
                    : "The mandatory physical APEX input source failed.";
            }
            const auto outcome = handleLoss(
                sourceDisconnected ? asb::cli::PhysicalLossCause::InputDisconnected
                                   : asb::cli::PhysicalLossCause::InputFailed,
                sourceDisconnected ? asb::platform::SessionInterruption::PhysicalDisconnected
                                   : asb::platform::SessionInterruption::InputStreamLost,
                inputProxyError);
            if (outcome == LossOutcome::Resumed) {
                inputProxyError.clear();
                continue;
            }
            break;
        }
        if (forwardInput) {
            if (!virtualDualSense->updateInput(input, inputProxyError)) {
                inputProxyFailed = true;
                if (sessionControl) sessionControl->markInterrupted(
                    asb::platform::SessionInterruption::VirtualDisconnected);
                break;
            }
            forwardingLatency.observe(std::chrono::steady_clock::now() - inputObservedAt);
            if (inputStatus == asb::platform::PhysicalInputStatus::State &&
                (!lastForwardedInput || *lastForwardedInput != input)) {
                ++forwardedPhysicalReports;
            } else {
                ++keepaliveInputReports;
            }
            lastForwardedInput = input;
            lastInputForwardedAt = inputObservedAt;
        }
        if (virtualInputMonitor) {
            std::size_t bytesRead = 0;
            std::string readError;
            const auto readStatus = virtualInputMonitor->readInputReport(
                virtualInputBuffer, std::chrono::milliseconds(1), bytesRead, readError);
            if (readStatus == asb::platform::HidReadStatus::Error) {
                inputProxyFailed = true;
                inputProxyError = "Virtual DualSense HID verification failed: " + readError;
                break;
            }
            if (readStatus == asb::platform::HidReadStatus::Data &&
                bytesRead >= 11 && virtualInputBuffer[0] == 0x01) {
                ++virtualInputReports;
                const auto hat = static_cast<std::uint8_t>(virtualInputBuffer[8] & 0x0F);
                if (hat < 16) {
                    virtualSeenDpadHats = static_cast<std::uint16_t>(
                        virtualSeenDpadHats | (std::uint16_t{1} << hat));
                }
                virtualSeenFace = static_cast<std::uint8_t>(
                    virtualSeenFace | (virtualInputBuffer[8] & 0xF0));
                virtualSeenShoulders = static_cast<std::uint8_t>(
                    virtualSeenShoulders | virtualInputBuffer[9]);
                virtualSeenSystem = static_cast<std::uint8_t>(
                    virtualSeenSystem | virtualInputBuffer[10]);
                virtualTouchpadHold.observe(
                    (virtualInputBuffer[10] & 0x02) != 0,
                    std::chrono::steady_clock::now());
                if (bytesRead >= 37) {
                    const bool touchActive = (virtualInputBuffer[33] & 0x80) == 0;
                    if (touchActive) {
                        const auto touchX = static_cast<std::uint16_t>(
                            virtualInputBuffer[34] |
                            ((virtualInputBuffer[35] & 0x0F) << 8));
                        const auto touchY = static_cast<std::uint16_t>(
                            (virtualInputBuffer[35] >> 4) |
                            (virtualInputBuffer[36] << 4));
                        ++virtualTouchActiveReports;
                        if (!virtualTouchWasActive) ++virtualTouchStarts;
                        if (virtualTouchWasActive &&
                            (touchX != previousVirtualTouchX ||
                             touchY != previousVirtualTouchY)) {
                            ++virtualTouchMovementReports;
                        }
                        virtualTouchMinimumX = (std::min)(virtualTouchMinimumX, touchX);
                        virtualTouchMaximumX = (std::max)(virtualTouchMaximumX, touchX);
                        virtualTouchMinimumY = (std::min)(virtualTouchMinimumY, touchY);
                        virtualTouchMaximumY = (std::max)(virtualTouchMaximumY, touchY);
                        previousVirtualTouchX = touchX;
                        previousVirtualTouchY = touchY;
                    }
                    virtualTouchWasActive = touchActive;
                }
                if (virtualInputBuffer[5] > virtualMaximumL2) virtualMaximumL2 = virtualInputBuffer[5];
                if (virtualInputBuffer[6] > virtualMaximumR2) virtualMaximumR2 = virtualInputBuffer[6];
                virtualMaximumSimultaneousTriggers = (std::max)(
                    virtualMaximumSimultaneousTriggers,
                    (std::min)(virtualInputBuffer[5], virtualInputBuffer[6]));
                if (virtualInputBuffer[5] > 30 && virtualInputBuffer[6] > 30) {
                    ++virtualSimultaneousTriggerReports;
                }
                virtualMinimumRightStickX =
                    (std::min)(virtualMinimumRightStickX, virtualInputBuffer[3]);
                virtualMaximumRightStickX =
                    (std::max)(virtualMaximumRightStickX, virtualInputBuffer[3]);
                virtualMinimumRightStickY =
                    (std::min)(virtualMinimumRightStickY, virtualInputBuffer[4]);
                virtualMaximumRightStickY =
                    (std::max)(virtualMaximumRightStickY, virtualInputBuffer[4]);
            }
        }
        if (!virtualDualSense->connected()) {
            disconnected = true;
            if (sessionControl) sessionControl->markInterrupted(asb::platform::SessionInterruption::VirtualDisconnected);
            break;
        }
        if (options.duration && std::chrono::steady_clock::now() - started >= *options.duration) break;
    }
    const auto runtimeMilliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - started).count();
    const auto trackingFinishedAt = std::chrono::steady_clock::now();
    // A feedback writer can notice unplugging before the input reader does.
    // Only classify it as physical loss after a successful enumeration proves
    // that this exact selected interface disappeared. Never infer it from an
    // arbitrary write error, nor from an explicit owner/user stop.
    if (sessionControl && !stopRequested() &&
        (inputProxyFailed || (adaptiveBridge && adaptiveBridge->failed()) ||
         (apex6Bridge && apex6Bridge->failed()) || (rumbleBridge && rumbleBridge->failed()) || !asyncWriteError.empty())) {
        std::string enumerationError;
        const auto devices = asb::platform::enumerateHidDevices(enumerationError);
        if (enumerationError.empty() && std::none_of(devices.begin(), devices.end(),
            [&device](const auto& candidate) { return candidate.path == device->info().path; }))
            sessionControl->markInterrupted(asb::platform::SessionInterruption::PhysicalDisconnected);
        else if (!inputProxyFailed)
            sessionControl->markInterrupted(asb::platform::SessionInterruption::FeedbackLost);
    }
    mappedTouchpadHold.finish(trackingFinishedAt);
    virtualTouchpadHold.finish(trackingFinishedAt);
    if (audioProtectionFuture.valid()) audioProtectionOk = audioProtectionFuture.get();
    if (!audioProtectionOk) {
        std::cerr << "Warning: Windows default-audio protection failed: "
                  << audioProtectionError << '\n';
    }

    if (sessionControl) {
        std::string ignored;
        (void)sessionControl->publish(asb::platform::SessionPhase::Stopping, 0,
                                      "Bridge cleanup in progress.", ignored);
    }
    // Playnite Fullscreen regains focus as soon as the game stops. Clear the
    // last forwarded button state before detaching the virtual controller so a
    // held Cross/A press cannot become a new launch command in Playnite.
    std::string neutralizationError;
    const bool virtualInputNeutralized = virtualDualSense->updateInput(
        asb::dualsense::DualSenseInputState{}, neutralizationError);
    if (virtualInputNeutralized) {
        std::this_thread::sleep_for(std::chrono::milliseconds(35));
    } else {
        std::cerr << "Warning: virtual input neutralization during cleanup failed: "
                  << neutralizationError << '\n';
    }
    std::optional<asb::platform::AudioRoutingStats> audioRoutingStats;
    if (audioRouter) {
        audioRouter->stop();
        audioRoutingStats = audioRouter->stats();
        audioRouter.reset();
    }
    virtualDualSense->close(); // joins the feedback callback before touching the HID device
    if (adaptiveBridge) adaptiveBridge->quiesce();
    device->stopAsyncWrites(); // no queued effect may overtake the reset below
    std::string apex6ResetError;
    const bool apex6ResetOk = !apex6Bridge || apex6Bridge->stop(apex6ResetError);
    const auto virtualStats = virtualDualSense->stats();
    const auto touchpadGestureStats = touchpadGestureMapper.stats();
    const auto touchpadStickStats = touchpadStickMapper.stats();
    const auto bridgeStats = adaptiveBridge
        ? adaptiveBridge->stats()
        : asb::dualsense::AdaptiveTriggerBridgeStats{};
    const auto apex6Stats = apex6Bridge
        ? apex6Bridge->stats()
        : asb::dualsense::Apex6HapticBridgeStats{};
    const auto rumbleStats = rumbleBridge
        ? rumbleBridge->stats()
        : asb::dualsense::RumbleBridgeStats{};
    if (lightbarBridge) lightbarBridge->restore();
    const auto lightbarStats = lightbarBridge
        ? lightbarBridge->stats()
        : asb::dualsense::LightbarBridgeStats{};
    std::string rumbleResetError;
    const bool rumbleResetOk = !rumbleBridge || device->stopRumble(rumbleResetError);
    if (rumbleResetOk && rumbleResetOnExit) rumbleResetOnExit->dismiss();
    // Observe a stable release while the raw stream is still owned and live.
    const bool physicalControlsReleased = inputSource && waitForPhysicalControlsReleased(
        *inputSource, std::chrono::milliseconds(1500));
    std::string resetError;
    const bool resetOk = apex6Pro ? apex6ResetOk
                                  : (physicalAbsent || device->clearAll(resetError));
    if (apex6Pro && !apex6ResetOk) resetError = apex6ResetError;
    if (resetOk && resetOnExit) resetOnExit->dismiss();
    // Keep HidHide active until launch-capable controls have been released for
    // a short stable interval. The wait is bounded so disconnects and damaged
    // devices can never prevent restoration/uninstall.
    if (dockProfileSync) {
        // Stop polling before the temporary onboard profile is restored; the
        // dock helper (or the next bridge) will pick up the restored slot.
        dockProfileSync->stop();
        dockProfileSync.reset();
    }
    std::string profileRestoreError;
    bool profileRestored =
        restoreTemporaryApexProfile(profileRestoreError);
    std::string transportRestoreError;
    const bool transportRestored =
        restoreParallelInputTransport(transportRestoreError);
    std::string isolationRestoreError;
    bool isolationRestored = true;
    if (!options.parallelChild) {
        isolationRestored =
            physicalIsolation.restore(isolationRestoreError, physicalAbsent);
    }
    // A successful watchdog-backed session restore also proves the saved
    // onboard profile was restored, even if the first in-process attempt failed.
    if (!options.parallelChild && isolationRestored && profileRestoreOnExit) {
        profileRestored = true;
        profileRestoreOnExit->dismiss();
    }
    if (!transportRestored) {
        std::cerr << "Warning: " << transportRestoreError << '\n';
    }
    auto inputSourceStats = retiredInputStats;
    if (inputSource) accumulatePhysicalInputStats(inputSourceStats, inputSource->stats());
    const auto processUsageFinished = processUsageSnapshot();
    const double runtimeSeconds = runtimeMilliseconds > 0
        ? static_cast<double>(runtimeMilliseconds) / 1000.0
        : 0.0;
    const double physicalReportRateHz = runtimeSeconds > 0.0
        ? static_cast<double>(inputSourceStats.reports) / runtimeSeconds
        : 0.0;
    // The backend setter only runs when the physical state changes, while the
    // virtual USB controller keeps emitting complete HID reports. When the
    // verification monitor is enabled, report the observed HID cadence rather
    // than the (usually much lower) state-update cadence.
    const std::uint64_t measuredVirtualReports = virtualInputMonitor
        ? virtualInputReports
        : virtualStats.inputUpdates;
    const double virtualReportRateHz = runtimeSeconds > 0.0
        ? static_cast<double>(measuredVirtualReports) / runtimeSeconds
        : 0.0;
    const auto cpuDelta100ns = processUsageFinished.cpu100ns >= processUsageStarted.cpu100ns
        ? processUsageFinished.cpu100ns - processUsageStarted.cpu100ns
        : 0;
    const double cpuPercent = runtimeSeconds > 0.0
        ? (static_cast<double>(cpuDelta100ns) / 10000000.0) /
              runtimeSeconds / static_cast<double>(logicalProcessorCount()) * 100.0
        : 0.0;
    const auto lostInputReports = inputSourceStats.parseFailures +
        static_cast<std::uint64_t>(inputProxyFailed ? 1 : 0);

    if (!options.telemetryJson.empty()) {
        BridgeTelemetry telemetry{};
        telemetry.virtualStats = virtualStats;
        if (apex6Pro) {
            telemetry.apex6Stats = apex6Stats;
            telemetry.apex6AudioFormat = audioProtection.hapticFormat();
        }
        telemetry.physicalStats = inputSourceStats;
        telemetry.processUsage = processUsageFinished;
        telemetry.inputBackend = inputBackend;
        telemetry.independentTriggerStartupRecoveries = independentTriggerStartupRecoveries;
        telemetry.independentTriggerRuntimeRecoveries = independentTriggerRuntimeRecoveries;
        telemetry.physicalReattaches = physicalReattaches;
        telemetry.physicalLostMilliseconds = physicalLostTotal.count();
        telemetry.virtualInputMonitorEnabled = virtualInputMonitor != nullptr;
        telemetry.startupAttempts = startupResult.attempts;
        telemetry.virtualStartupProbes = virtualProbeReports;
        telemetry.initializationMilliseconds = initializationMilliseconds;
        telemetry.physicalInputInitializationMilliseconds =
            physicalInputInitializationMilliseconds;
        telemetry.virtualInputInitializationMilliseconds =
            virtualInputInitializationMilliseconds;
        telemetry.firmwareInitializationMilliseconds =
            firmwareInitializationMilliseconds;
        telemetry.isolationInitializationMilliseconds =
            isolationInitializationMilliseconds;
        telemetry.runtimeMilliseconds = runtimeMilliseconds;
        telemetry.latencyP50Us = forwardingLatency.percentile(50);
        telemetry.latencyP95Us = forwardingLatency.percentile(95);
        telemetry.latencyP99Us = forwardingLatency.percentile(99);
        telemetry.latencySamples = forwardingLatency.samples();
        telemetry.physicalReportRateHz = physicalReportRateHz;
        telemetry.virtualReportRateHz = virtualReportRateHz;
        telemetry.forwardedPhysicalReports = forwardedPhysicalReports;
        telemetry.keepaliveReports = keepaliveInputReports;
        telemetry.lostReports = lostInputReports;
        telemetry.coalescedReports = coalescedInputReports;
        telemetry.maximumSimultaneousTriggers = maximumSimultaneousTriggers;
        telemetry.simultaneousTriggerReports = simultaneousTriggerReports;
        telemetry.virtualMaximumSimultaneousTriggers =
            virtualMaximumSimultaneousTriggers;
        telemetry.virtualSimultaneousTriggerReports =
            virtualSimultaneousTriggerReports;
        telemetry.batteryPercent = lastPhysicalInput
            ? lastPhysicalInput->batteryPercent : initialInput.batteryPercent;
        telemetry.chargeState = lastPhysicalInput
            ? lastPhysicalInput->chargeState : initialInput.chargeState;
        const auto& batteryIdentity = device->identity();
        if (batteryIdentity && batteryIdentity->hasBatteryLevel()) {
            telemetry.batteryKnown = true;
            telemetry.batterySource = batteryIdentity->isApex6() ? "apex6" : "apex5";
        } else if (inputBackend == "xinput-fallback") {
            telemetry.batteryKnown = true;
            telemetry.batterySource = "xinput";
        }
        telemetry.batteryRefreshes = apex6BatteryRefresher.stats().replies;
        telemetry.batteryRefreshFailures =
            apex6BatteryRefresher.stats().failures + apex6BatteryRefresher.stats().timeouts;
        telemetry.batteryRefreshSlowCalls = apex6BatteryRefresher.stats().slowCalls;
        telemetry.batteryRefreshMaxCallMicroseconds =
            apex6BatteryRefresher.stats().maximumCallMicroseconds;
        telemetry.batteryRefreshDisabled =
            apex6BatteryRefresher.disabledReason() != asb::flydigi::Apex6BatteryRefreshDisabled::None;
        telemetry.cpuPercent = cpuPercent;

        std::string telemetryError;
        if (!writeBridgeTelemetryFile(
                options.telemetryJson, telemetry, telemetryError)) {
            std::cerr << "Warning: " << telemetryError << '\n';
        }
    }

    std::cout << "apex_routing="
              << (apex6Pro ? "realtime-voice-coils" : "adaptive-triggers") << '\n'
              << "virtual_backend=" << virtualStats.backendVersion << '\n'
              << "input_mode=mandatory-full-proxy\n"
              << "input_backend=" << inputBackend << '\n'
              << "input_event_driven=" << (inputSource && inputSource->eventDriven() ? "yes" : "no") << '\n'
              << "independent_trigger_startup_recoveries=" << independentTriggerStartupRecoveries << '\n'
              << "independent_trigger_runtime_recoveries=" << independentTriggerRuntimeRecoveries << '\n'
              << "physical_reattach_count=" << physicalReattaches << '\n'
              << "physical_lost_ms=" << physicalLostTotal.count() << '\n'
              << "input_vendor_reports=" << inputSourceStats.vendorReports << '\n'
              << "input_vendor_states=" << inputSourceStats.vendorStates << '\n'
              << "input_vendor_parse_failures="
              << inputSourceStats.vendorParseFailures << '\n'
              << "input_vendor_read_failures="
              << inputSourceStats.vendorReadFailures << '\n'
              << "input_vendor_max_gap_ms=" << inputSourceStats.vendorMaximumGapMs << '\n'
              << "input_vendor_stale_trigger_gaps="
              << inputSourceStats.vendorStaleTriggerGaps << '\n'
              << "input_trigger_source_switches="
              << inputSourceStats.triggerSourceSwitches << '\n'
              << "input_trigger_max_xinput="
              << static_cast<unsigned>(inputSourceStats.triggerSources.xinputMaxL2) << ','
              << static_cast<unsigned>(inputSourceStats.triggerSources.xinputMaxR2) << '\n'
              << "input_trigger_max_mapped_hid="
              << static_cast<unsigned>(inputSourceStats.triggerSources.mappedMaxL2) << ','
              << static_cast<unsigned>(inputSourceStats.triggerSources.mappedMaxR2) << '\n'
              << "input_trigger_max_vendor="
              << static_cast<unsigned>(inputSourceStats.triggerSources.vendorMaxL2) << ','
              << static_cast<unsigned>(inputSourceStats.triggerSources.vendorMaxR2) << '\n'
              << "input_trigger_fallback_used="
              << (inputSourceStats.triggerSources.fallbackUsed ? "yes" : "no") << '\n'
              << "input_trigger_fallback_reports="
              << inputSourceStats.triggerSources.fallbackReports << '\n'
              << "input_trigger_parked_reports="
              << inputSourceStats.triggerSources.parkedReports << '\n'
              << "input_changes_sticks=" << inputSourceStats.activity.stickChanges << '\n'
              << "input_changes_l2=" << inputSourceStats.activity.l2Changes << '\n'
              << "input_changes_r2=" << inputSourceStats.activity.r2Changes << '\n'
              << "input_changes_buttons=" << inputSourceStats.activity.buttonChanges << '\n'
              << "input_changes_dpad=" << inputSourceStats.activity.dpadChanges << '\n'
              << "input_changes_imu=" << inputSourceStats.activity.imuChanges << '\n'
              << "input_l2_oscillations=" << inputSourceStats.activity.l2Oscillations << '\n'
              << "input_r2_oscillations=" << inputSourceStats.activity.r2Oscillations << '\n'
              << "input_button_bounces=" << inputSourceStats.activity.buttonBounces << '\n'
              << "input_trigger_button_bounces="
              << inputSourceStats.activity.triggerButtonBounces << '\n'
              << "input_bounced_buttons=0x" << std::hex << std::uppercase << std::setw(4)
              << std::setfill('0') << inputSourceStats.activity.bouncedButtons
              << std::dec << std::setfill(' ') << '\n'
              << "input_bounced_dpad=0x" << std::hex << std::uppercase
              << static_cast<unsigned>(inputSourceStats.activity.bouncedDpad)
              << std::dec << std::nouppercase << '\n'
              << "virtual_startup_attempts=" << startupResult.attempts << '\n'
              << "runtime_ms=" << runtimeMilliseconds << '\n'
              << "initialization_ms=" << initializationMilliseconds << '\n'
              << "initialization_physical_input_ms="
              << physicalInputInitializationMilliseconds << '\n'
              << "initialization_virtual_input_ms="
              << virtualInputInitializationMilliseconds << '\n'
              << "initialization_firmware_ms="
              << firmwareInitializationMilliseconds << '\n'
              << "initialization_isolation_ms="
              << isolationInitializationMilliseconds << '\n'
              << "backend_initialization_bootstrap_us="
              << virtualStats.initializationBootstrapUs << '\n'
              << "backend_initialization_server_us="
              << virtualStats.initializationServerUs << '\n'
              << "backend_initialization_bus_us="
              << virtualStats.initializationBusUs << '\n'
              << "backend_initialization_device_us="
              << virtualStats.initializationDeviceUs << '\n'
              << "backend_initialization_feedback_us="
              << virtualStats.initializationFeedbackUs << '\n'
              << "backend_initialization_input_us="
              << virtualStats.initializationInputUs << '\n'
              << "forward_latency_us_p50=" << forwardingLatency.percentile(50) << '\n'
              << "forward_latency_us_p95=" << forwardingLatency.percentile(95) << '\n'
              << "forward_latency_us_p99=" << forwardingLatency.percentile(99) << '\n'
              << "physical_report_rate_hz=" << std::fixed << std::setprecision(2)
              << physicalReportRateHz << '\n'
              << "virtual_report_rate_hz=" << virtualReportRateHz << '\n'
              << "cpu_percent_total=" << cpuPercent << std::defaultfloat << '\n'
              << "working_set_bytes=" << processUsageFinished.workingSetBytes << '\n'
              << "peak_working_set_bytes=" << processUsageFinished.peakWorkingSetBytes << '\n'
              << "input_reports_lost=" << lostInputReports << '\n'
              << "input_reports_coalesced=" << coalescedInputReports << '\n'
              << "input_keepalives=" << keepaliveInputReports << '\n'
              << "virtual_input_neutralized="
              << (virtualInputNeutralized ? "yes" : "no") << '\n'
              << "physical_controls_released_before_restore="
              << (physicalControlsReleased ? "yes" : "no") << '\n'
              << "apex_profile_requested="
              << (options.apexProfileSlot
                      ? std::to_string(*options.apexProfileSlot + 1)
                      : "none") << '\n'
              << "apex_profile_original="
              << (originalProfile
                      ? std::to_string(originalProfile->slot + 1)
                      : "unknown") << '\n'
              << "apex_profile_switch_acknowledged="
              << (profileSwitchAcknowledged ? "yes" : "no") << '\n'
              << "apex_profile_restored="
              << (profileRestored ? "yes" : "no") << '\n'
              << "input_updates=" << virtualStats.inputUpdates << '\n'
              << "dualsense_firmware_update="
              << (virtualFirmware ? hex16(virtualFirmware->updateVersion) : "unavailable")
              << '\n'
              << "dualsense_firmware_current="
              << (virtualFirmware && virtualFirmware->updateVersion >= 0x0630 ? "yes" : "no") << '\n'
              << "battery_percent="
              << static_cast<unsigned>(lastPhysicalInput ? lastPhysicalInput->batteryPercent : initialInput.batteryPercent) << '\n'
              << "charge_state="
              << static_cast<unsigned>(lastPhysicalInput ? lastPhysicalInput->chargeState : initialInput.chargeState)
              << '\n'
              << "dualsense_output_reports=" << virtualStats.outputReports << '\n'
              << "dualsense_trigger_reports=" << virtualStats.triggerReports << '\n'
              << "dualsense_rumble_reports=" << virtualStats.rumbleReports << '\n'
              << "dualsense_malformed_feedback_frames=" << virtualStats.malformedFrames << '\n'
              << "dualsense_unknown_feedback_frames=" << virtualStats.unknownFrames << '\n'
              << "audio_haptics_frames=" << virtualStats.audioHapticsFrames << '\n'
              << "audio_haptics_delivered=" << virtualStats.audioHapticsDelivered << '\n'
              << "audio_haptics_coalesced=" << virtualStats.audioHapticsCoalesced << '\n'
              << "audio_default_protection="
              << asb::platform::audioDefaultProtectionStatusName(audioProtection.status())
              << '\n'
              << "audio_default_roles_restored=" << audioProtection.restoredRoles() << '\n'
              << "input_samples=" << inputSamples << '\n'
              << "button_transitions=" << buttonTransitions << '\n'
              << "touchpad_click_presses=" << mappedTouchpadHold.presses() << '\n'
              << "maximum_touchpad_click_hold_ms="
              << mappedTouchpadHold.maximumHoldMilliseconds() << '\n'
              << "touchpad_gesture_profile="
              << asb::dualsense::touchpadGestureProfileName(options.touchpadProfile)
              << '\n'
              << "view_touchpad_gesture="
              << (options.touchpadProfile != asb::dualsense::TouchpadGestureProfile::None
                      ? "enabled" : "disabled") << '\n'
              << "view_touchpad_taps=" << touchpadGestureStats.replayedTaps << '\n'
              << "view_touchpad_swipes=" << touchpadGestureStats.swipes << '\n'
              << "touchpad_swipes_up=" << touchpadGestureStats.swipesByDirection[0] << '\n'
              << "touchpad_swipes_down=" << touchpadGestureStats.swipesByDirection[1] << '\n'
              << "touchpad_swipes_left=" << touchpadGestureStats.swipesByDirection[2] << '\n'
              << "touchpad_swipes_right=" << touchpadGestureStats.swipesByDirection[3] << '\n'
              << "touchpad_stick_mode="
              << asb::dualsense::touchpadStickModeName(options.touchpadStickMode) << '\n'
              << "touchpad_stick_buttons="
              << asb::dualsense::formatTouchpadStickButtons(
                     options.touchpadStickButtons) << '\n'
              << "touchpad_stick_touch1_activations="
              << touchpadStickStats.touch1Activations << '\n'
              << "touchpad_stick_touch2_activations="
              << touchpadStickStats.touch2Activations << '\n'
              << "touchpad_stick_active_reports="
              << touchpadStickStats.activeReports << '\n'
              << "touchpad_stick_clicks="
              << touchpadStickStats.touchpadClicks << '\n'
              << "touchpad_stick_suppressed_reports="
              << touchpadSuppressedReports << '\n'
              << "seen_buttons=0x" << std::hex << std::uppercase << std::setw(4)
              << std::setfill('0') << seenButtons << std::dec << std::setfill(' ') << '\n'
              << "seen_dpad=0x" << std::hex << std::uppercase
              << static_cast<unsigned>(seenDpad) << std::dec << '\n'
              << "maximum_l2=" << static_cast<unsigned>(maximumL2) << '\n'
              << "maximum_r2=" << static_cast<unsigned>(maximumR2) << '\n'
              << "maximum_simultaneous_triggers="
              << static_cast<unsigned>(maximumSimultaneousTriggers) << '\n'
              << "simultaneous_trigger_reports="
              << simultaneousTriggerReports << '\n'
              << "right_stick_x_range="
              << static_cast<unsigned>(minimumRightStickX)
              << ',' << static_cast<unsigned>(maximumRightStickX) << '\n'
              << "right_stick_y_range="
              << static_cast<unsigned>(minimumRightStickY)
              << ',' << static_cast<unsigned>(maximumRightStickY) << '\n'
              << "virtual_input_monitor="
              << (virtualInputMonitor ? "enabled" : "disabled") << '\n'
              << "virtual_input_reports=" << virtualInputReports << '\n'
              << "virtual_seen_face=0x" << std::hex << std::uppercase
              << static_cast<unsigned>(virtualSeenFace) << std::dec << '\n'
              << "virtual_seen_shoulders=0x" << std::hex << std::uppercase
              << static_cast<unsigned>(virtualSeenShoulders) << std::dec << '\n'
              << "virtual_seen_system=0x" << std::hex << std::uppercase
              << static_cast<unsigned>(virtualSeenSystem) << std::dec << '\n'
              << "virtual_touchpad_click_presses=" << virtualTouchpadHold.presses() << '\n'
              << "virtual_maximum_touchpad_click_hold_ms="
              << virtualTouchpadHold.maximumHoldMilliseconds() << '\n'
              << "virtual_touch_starts=" << virtualTouchStarts << '\n'
              << "virtual_touch_active_reports=" << virtualTouchActiveReports << '\n'
              << "virtual_touch_movement_reports=" << virtualTouchMovementReports << '\n'
              << "virtual_touch_minimum_x="
              << (virtualTouchActiveReports == 0 ? 0 : virtualTouchMinimumX) << '\n'
              << "virtual_touch_maximum_x=" << virtualTouchMaximumX << '\n'
              << "virtual_touch_minimum_y="
              << (virtualTouchActiveReports == 0 ? 0 : virtualTouchMinimumY) << '\n'
              << "virtual_touch_maximum_y=" << virtualTouchMaximumY << '\n'
              << "virtual_seen_dpad_hats=0x" << std::hex << std::uppercase
              << virtualSeenDpadHats << std::dec << '\n'
              << "virtual_maximum_l2=" << static_cast<unsigned>(virtualMaximumL2) << '\n'
              << "virtual_maximum_r2=" << static_cast<unsigned>(virtualMaximumR2) << '\n'
              << "virtual_maximum_simultaneous_triggers="
              << static_cast<unsigned>(virtualMaximumSimultaneousTriggers) << '\n'
              << "virtual_simultaneous_trigger_reports="
              << virtualSimultaneousTriggerReports << '\n'
              << "virtual_right_stick_x_range="
              << (virtualInputReports == 0
                      ? 0 : static_cast<unsigned>(virtualMinimumRightStickX))
              << ',' << static_cast<unsigned>(virtualMaximumRightStickX) << '\n'
              << "virtual_right_stick_y_range="
              << (virtualInputReports == 0
                      ? 0 : static_cast<unsigned>(virtualMinimumRightStickY))
              << ',' << static_cast<unsigned>(virtualMaximumRightStickY) << '\n';
    if (audioRoutingStats) {
        std::cout << "audio_routing_speaker_status="
                  << audioRoutingStats->speakerStatus << '\n'
                  << "audio_routing_speaker_frames="
                  << audioRoutingStats->speakerFrames << '\n'
                  << "audio_routing_speaker_overruns="
                  << audioRoutingStats->speakerOverruns << '\n'
                  << "audio_routing_microphone_status="
                  << audioRoutingStats->microphoneStatus << '\n'
                  << "audio_routing_microphone_chunks="
                  << audioRoutingStats->microphoneChunks << '\n'
                  << "audio_routing_microphone_frames="
                  << audioRoutingStats->microphoneFrames << '\n';
    }
    if (!apex6Pro) {
        std::cout << "translated_effects=" << bridgeStats.translated << '\n'
                  << "active_effects=" << bridgeStats.active << '\n'
                  << "normal_effects=" << bridgeStats.normal << '\n'
                  << "deduplicated_effects=" << bridgeStats.deduplicated << '\n'
                  << "neutral_requests=" << bridgeStats.neutral << '\n'
                  << "unsupported_effects=" << bridgeStats.unsupported << '\n'
                  << "write_failures=" << bridgeStats.writeFailures << '\n';
    }
    if (apex6Pro) {
        std::cout << "apex6_hid_reports=" << apex6Stats.hidReports << '\n'
#ifdef ASB_RELEASE_LABEL
              << "asb_release=" ASB_RELEASE_LABEL "\n"
#endif
              << "apex6_trigger_left_updates=" << apex6Stats.triggerLeftUpdates << '\n'
              << "apex6_trigger_right_updates=" << apex6Stats.triggerRightUpdates << '\n'
              << "apex6_trigger_active_updates=" << apex6Stats.triggerActiveUpdates << '\n'
              << "apex6_trigger_stops=" << apex6Stats.triggerStops << '\n'
              << "apex6_trigger_unsupported=" << apex6Stats.triggerUnsupported << '\n'
              << "apex6_trigger_malformed=" << apex6Stats.triggerMalformed << '\n'
              << "apex6_trigger_rejected_stops=" << apex6Stats.triggerRejectedStops << '\n'
              << "apex6_trigger_deduplicated=" << apex6Stats.triggerDeduplicated << '\n'
              << "apex6_weapon_breaks=" << apex6Stats.weaponBreaks << '\n'
              << "apex6_bow_breaks=" << apex6Stats.bowBreaks << '\n'
              << "apex6_waveform_threshold_policy=native-pcm-preserved\n"
              << "apex6_pcm_gain_percent=" << apex6Stats.pcmGainPercent << '\n'
              << "apex6_sample_rate_hz=" << apex6Stats.sampleRateHz << '\n'
              << "apex6_waveform_2k_blocks=" << apex6Stats.waveform2kBlocks << '\n'
              << "apex6_waveform_upsampled_blocks=" << apex6Stats.waveformUpsampledBlocks << '\n'
              << "apex6_prime_reports=" << apex6Stats.primeReports << '\n'
              << "apex6_haptic_threshold_percent=0\n"
              << "apex6_pcm_output_left_peak=" << apex6Stats.pcmOutputLeftPeak << '\n'
              << "apex6_pcm_output_right_peak=" << apex6Stats.pcmOutputRightPeak << '\n'
              << "apex6_last_left_trigger_type="
              << static_cast<unsigned>(apex6Stats.lastLeftTriggerType) << '\n'
              << "apex6_last_right_trigger_type="
              << static_cast<unsigned>(apex6Stats.lastRightTriggerType) << '\n'
              << "apex6_trigger_left_frames=" << apex6Stats.leftTriggerFrames << '\n'
              << "apex6_trigger_right_frames=" << apex6Stats.rightTriggerFrames << '\n'
              << "apex6_trigger_both_frames=" << apex6Stats.bothTriggerFrames << '\n'
              << "apex6_trigger_retargets=" << apex6Stats.triggerRetargets << '\n'
              << "apex6_rumble_left_peak=" << apex6Stats.rumbleLeftPeak << '\n'
              << "apex6_rumble_right_peak=" << apex6Stats.rumbleRightPeak << '\n'
              << "apex6_rumble_updates=" << apex6Stats.rumbleUpdates << '\n'
              << "apex6_rumble_active_updates=" << apex6Stats.rumbleActiveUpdates << '\n'
              << "apex6_rumble_ignored_reports=" << apex6Stats.rumbleIgnoredReports << '\n'
              << "apex6_mirrored_rumble_updates=" << apex6Stats.mirroredRumbleUpdates << '\n'
              << "apex6_rumble_ignored_last_flags="
              << static_cast<unsigned>(apex6Stats.lastIgnoredRumbleEnableBits) << '\n'
              << "apex6_audio_envelope_reports=" << apex6Stats.audioEnvelopeReports << '\n'
              << "apex6_audio_envelope_active=" << apex6Stats.audioEnvelopeActive << '\n'
              << "apex6_waveform_left_active=" << apex6Stats.waveformLeftActiveBlocks << '\n'
              << "apex6_waveform_right_active=" << apex6Stats.waveformRightActiveBlocks << '\n'
              << "apex6_waveform_left_peak=" << apex6Stats.waveformLeftPeak << '\n'
              << "apex6_waveform_right_peak=" << apex6Stats.waveformRightPeak << '\n'
              << "apex6_waveform_silent_blocks=" << apex6Stats.waveformSilentBlocks << '\n'
              << "apex6_waveform_left_thresholded=" << apex6Stats.waveformLeftThresholded << '\n'
              << "apex6_waveform_right_thresholded=" << apex6Stats.waveformRightThresholded << '\n'
              << "apex6_waveform_active_drops=" << apex6Stats.waveformActiveDrops << '\n'
              << "apex6_waveform_left_active_rms=" << apex6Stats.waveformLeftActiveRms << '\n'
              << "apex6_waveform_right_active_rms=" << apex6Stats.waveformRightActiveRms << '\n'
              << "apex6_raw_audio_measured_blocks=" << apex6Stats.rawAudioMeasuredBlocks << '\n'
              << "apex6_raw_audio_frames=" << apex6Stats.rawAudioFrames << '\n'
              << "apex6_raw_speaker_left_peak=" << apex6Stats.rawAudioPeaks[0] << '\n'
              << "apex6_raw_speaker_right_peak=" << apex6Stats.rawAudioPeaks[1] << '\n'
              << "apex6_raw_haptic_left_peak=" << apex6Stats.rawAudioPeaks[2] << '\n'
              << "apex6_raw_haptic_right_peak=" << apex6Stats.rawAudioPeaks[3] << '\n'
              << "apex6_raw_haptic_left_rms=" << apex6Stats.rawHapticLeftRms << '\n'
              << "apex6_raw_haptic_right_rms=" << apex6Stats.rawHapticRightRms << '\n'
              << "apex6_waveform_active_rendered=" << apex6Stats.waveformActiveRendered << '\n'
              << "apex6_grip_envelope_frames=" << apex6Stats.gripEnvelopeFrames << '\n'
              << "apex6_grip_rumble_frames=" << apex6Stats.gripRumbleFrames << '\n'
              << "apex6_grip_rumble_masked_frames=" << apex6Stats.gripRumbleMaskedFrames << '\n'
              << "apex6_haptic_enables=" << apex6Stats.hapticEnables << '\n'
              << "apex6_haptic_disables=" << apex6Stats.hapticDisables << '\n'
              << "apex6_haptic_frames=" << apex6Stats.framesWritten << '\n'
              << "apex6_waveform_blocks=" << apex6Stats.waveformBlocks << '\n'
              << "apex6_waveform_rendered=" << apex6Stats.waveformBlocksRendered << '\n'
              << "apex6_waveform_dropped=" << apex6Stats.waveformBlocksDropped << '\n'
              << "apex6_waveform_queue_max_depth=" << apex6Stats.waveformQueueMaxDepth << '\n'
              << "apex6_waveform_sequence_gaps=" << apex6Stats.waveformSequenceGaps << '\n'
              << "apex6_waveform_duplicates=" << apex6Stats.waveformDuplicates << '\n'
              << "apex6_waveform_out_of_order=" << apex6Stats.waveformOutOfOrder << '\n'
              << "apex6_waveform_underruns=" << apex6Stats.waveformUnderruns << '\n'
              << "apex6_waveform_overflow_drops=" << apex6Stats.waveformOverflowDrops << '\n'
              << "apex6_waveform_stale_drops=" << apex6Stats.waveformStaleDrops << '\n'
              << "apex6_waveform_average_age_us="
              << (apex6Stats.waveformBlocksRendered == 0 ? 0
                  : apex6Stats.waveformTotalAgeUs / apex6Stats.waveformBlocksRendered) << '\n'
              << "apex6_waveform_maximum_age_us="
              << apex6Stats.waveformMaximumAgeUs << '\n'
              << "apex6_deadline_overruns=" << apex6Stats.deadlineOverruns << '\n'
              << "apex6_idle_frames_skipped=" << apex6Stats.idleFramesSkipped << '\n'
              << "apex6_idle_keepalives=" << apex6Stats.idleKeepalives << '\n'
              << "apex6_silent_waveform_skipped=" << apex6Stats.silentWaveformSkipped << '\n'
              << "apex6_write_failures=" << apex6Stats.writeFailures << '\n'
              << "apex6_average_write_us="
              << (apex6Stats.framesWritten == 0
                      ? 0 : apex6Stats.totalWriteDurationUs / apex6Stats.framesWritten)
              << '\n'
              << "apex6_maximum_write_us=" << apex6Stats.maximumWriteDurationUs << '\n';
        writeApex6TriggerTrace(std::cout, apex6Stats);
    }
    std::cout << "rumble_routing="
              << ((rumbleBridge || (apex6Bridge && options.routeRumble))
                      ? "enabled" : "disabled") << '\n'
              << "audio_haptics_routing="
              << ((rumbleBridge || (apex6Bridge && options.routeRumble))
                      ? "enabled" : "disabled") << '\n';
    if (!apex6Pro) {
        std::cout << "rumble_updates=" << rumbleStats.updates << '\n'
                  << "mirrored_rumble_updates=" << rumbleStats.mirroredUpdates << '\n'
              << "rumble_writes=" << rumbleStats.writes << '\n'
              << "rumble_stops=" << rumbleStats.stops << '\n'
              << "rumble_deduplicated=" << rumbleStats.deduplicated << '\n'
              << "rumble_write_failures=" << rumbleStats.writeFailures << '\n'
              << "last_rumble_low=" << static_cast<unsigned>(rumbleStats.lastLowFrequency) << '\n'
              << "last_rumble_high=" << static_cast<unsigned>(rumbleStats.lastHighFrequency) << '\n'
              << "audio_haptics_processed=" << rumbleStats.audioFrames << '\n'
              << "audio_haptics_active=" << rumbleStats.audioActiveFrames << '\n'
              << "audio_haptics_active_percent=" << std::fixed << std::setprecision(2)
              << (rumbleStats.audioFrames == 0
                      ? 0.0
                      : 100.0 * static_cast<double>(rumbleStats.audioActiveFrames) /
                            static_cast<double>(rumbleStats.audioFrames))
              << std::defaultfloat << '\n'
              << "audio_haptics_rate_limited=" << rumbleStats.audioRateLimited << '\n'
              << "audio_haptics_timeouts=" << rumbleStats.audioTimeouts << '\n'
              << "audio_haptics_low_frames=" << rumbleStats.audioLowFrames << '\n'
              << "audio_haptics_medium_frames=" << rumbleStats.audioMediumFrames << '\n'
              << "audio_haptics_high_frames=" << rumbleStats.audioHighFrames << '\n'
              << "audio_haptics_threshold_percent=" << options.hapticThresholdPercent << '\n'
              << "audio_max_left_energy=" << rumbleStats.maximumLeftEnergy << '\n'
              << "audio_max_right_energy=" << rumbleStats.maximumRightEnergy << '\n'
              << "audio_max_left_peak=" << rumbleStats.maximumLeftPeak << '\n'
              << "audio_max_right_peak=" << rumbleStats.maximumRightPeak << '\n'
              << "audio_max_left_transient=" << rumbleStats.maximumLeftTransient << '\n'
              << "audio_max_right_transient=" << rumbleStats.maximumRightTransient << '\n'
              << "last_audio_low="
              << static_cast<unsigned>(rumbleStats.lastAudioLowFrequency) << '\n'
              << "last_audio_high="
              << static_cast<unsigned>(rumbleStats.lastAudioHighFrequency) << '\n';
    }
    std::cout << "lightbar_routing=" << (lightbarBridge ? "enabled" : "disabled") << '\n';
    if (lightbarBridge) {
        std::cout << "lightbar_brightness=" << static_cast<unsigned>(lightbarBridge->brightness()) << '\n'
                  << "lightbar_stored_brightness=" << static_cast<unsigned>(lightbarBridge->storedBrightness()) << '\n'
                  << "lightbar_last_write_ms=" << lightbarStats.lastWriteMilliseconds << '\n'
                  << "lightbar_max_write_ms=" << lightbarStats.maximumWriteMilliseconds << '\n'
                  << "lightbar_max_brightness=" << static_cast<unsigned>(lightbarBridge->maxBrightness()) << '\n'
                  << "lightbar_updates=" << lightbarStats.updates << '\n'
                  << "lightbar_writes=" << lightbarStats.writes << '\n'
                  << "lightbar_deduplicated=" << lightbarStats.deduplicated << '\n'
                  << "lightbar_write_failures=" << lightbarStats.writeFailures << '\n';
    }
    std::cout << "apex_original_restored="
              << (isolationRestored ? "yes" : "no") << '\n';
    std::cout << "apex_async_write_retries="
              << device->asyncWriteRetries() << '\n';
    const auto asyncStats = device->asyncWriteStats();
    std::cout << "apex_async_write_attempts=" << asyncStats.writes << '\n'
              << "apex_async_coalesced_updates=" << asyncStats.coalesced << '\n'
              << "apex_async_slow_writes=" << asyncStats.slowWrites << '\n'
              << "apex_async_queue_max_us=" << asyncStats.maximumQueueUs << '\n'
              << "apex_async_write_max_us=" << asyncStats.maximumWriteUs << '\n'
              << "apex_connection=" << lastIdentity->connectionName() << '\n'
              << "apex_connection_raw="
              << static_cast<unsigned>(lastIdentity->connectionTypeRaw()) << '\n';
    if (!apex6Pro) {
        std::cout << "apex_feedback_writer="
                  << (device->asyncWritePolicy() ? "async" : "sync") << '\n';
    }
    if (apex4) {
        const auto rumbleSpacing = asb::flydigi::configuredApex4RumbleSpacing();
        std::cout << "apex4_rumble_spacing_ms=" << rumbleSpacing.spacing.count() << '\n'
                  << "apex4_rumble_spacing_source="
                  << (rumbleSpacing.overridden ? "ASB_APEX4_RUMBLE_MS" : "default") << '\n'
                  << "apex4_trigger_spacing_ms="
                  << asb::flydigi::kApex4TriggerWriteSpacing.count() << '\n';
    }
    if (apex5) {
        const auto triggerWrites = device->triggerWriteStats();
        const auto rumbleWrites = device->rumbleWriteStats();
        std::cout << "apex5_trigger_writes=" << triggerWrites.writes << '\n'
                  << "apex5_trigger_writes_over_20ms=" << triggerWrites.slowWrites << '\n'
                  << "apex5_trigger_write_max_us=" << triggerWrites.maximumWriteUs << '\n'
                  << "apex5_rumble_writes=" << rumbleWrites.writes << '\n'
                  << "apex5_rumble_writes_over_20ms=" << rumbleWrites.slowWrites << '\n'
                  << "apex5_rumble_write_max_us=" << rumbleWrites.maximumWriteUs << '\n';
    }
    const auto printLast = [](std::string_view side, std::uint8_t dsType,
                              const std::optional<asb::ForceTriggerCommand>& command) {
        std::cout << "last_" << side << "_ds_type=" << static_cast<unsigned>(dsType) << '\n';
        if (!command) {
            std::cout << "last_" << side << "_apex=none\n";
            return;
        }
        std::cout << "last_" << side << "_apex="
                  << static_cast<unsigned>(command->mode);
        for (const auto byte : command->params) std::cout << ',' << static_cast<unsigned>(byte);
        std::cout << '\n';
    };
    if (!apex6Pro) {
        printLast("lt", bridgeStats.lastLeftDualSenseType, bridgeStats.lastLeftCommand);
        printLast("rt", bridgeStats.lastRightDualSenseType, bridgeStats.lastRightCommand);
        printLast("active_lt", bridgeStats.lastActiveLeftDualSenseType,
                  bridgeStats.lastActiveLeftCommand);
        printLast("active_rt", bridgeStats.lastActiveRightDualSenseType,
                  bridgeStats.lastActiveRightCommand);
        asb::cli::writeAdaptiveTriggerDiagnostics(std::cout, bridgeStats);
    }
    if (!resetOk) {
        const std::string prefix = apex6Pro
            ? "Apex 6 haptic shutdown failed: "
            : "LT/RT automatic reset failed: ";
        std::cerr << "WARNING: " << prefix << resetError
                  << "\nPower-cycle the controller before continuing.\n";
        return failSession(5, prefix + resetError);
    }
    if (!rumbleResetOk) {
        std::cerr << "WARNING: grip-rumble automatic stop failed: "
                  << rumbleResetError << "\nPower-cycle the controller before continuing.\n";
        return failSession(12, "Grip-rumble automatic stop failed: " + rumbleResetError);
    }
    if (!profileRestored) {
        const std::string message =
            "Could not restore the original " + profileModelName + " profile: " + profileRestoreError;
        std::cerr << "WARNING: " << message << "\nUse the controller's profile "
                     "shortcut to restore it manually.\n";
        return failSession(15, message);
    }
    if (!isolationRestored) {
        std::cerr << "WARNING: could not restore the original APEX session state: "
                  << isolationRestoreError
                  << "\nRun 'ApexSenseBridge restore-controller-visibility' before playing without the bridge.\n";
        return failSession(11, "Could not restore the original APEX session state: " +
                                   isolationRestoreError);
    }
    if (adaptiveBridge && adaptiveBridge->failed()) {
        const std::string message =
            "Bridge stopped after an APEX write failure: " + adaptiveBridge->error();
        std::cerr << message << '\n';
        return failSession(4, message);
    }
    if (apex6Bridge && apex6Bridge->failed()) {
        const std::string message =
            "Bridge stopped after an Apex 6 haptic write failure: " +
            apex6Bridge->error();
        std::cerr << message << '\n';
        return failSession(4, message);
    }
    if (rumbleBridge && rumbleBridge->failed()) {
        std::cerr << "Bridge stopped after an APEX rumble write failure: "
                  << rumbleBridge->error() << '\n';
        return failSession(12, "Bridge stopped after an APEX rumble write failure: " +
                                   rumbleBridge->error());
    }
    if (!asyncWriteError.empty()) {
        const std::string message =
            "Bridge stopped after repeated APEX feedback write failures: " +
            asyncWriteError;
        std::cerr << message << '\n';
        return failSession(4, message);
    }
    if (inputProxyFailed) {
        const std::string message =
            "Bridge stopped after a mandatory physical-input proxy failure: " +
            inputProxyError;
        std::cerr << message << '\n';
        return failSession(8, message);
    }
    if (disconnected) {
        constexpr std::string_view message = "The VIIPER feedback stream disconnected unexpectedly.";
        std::cerr << message << '\n';
        return failSession(7, message);
    }
    // HidHide is already restored: reconnect the physical USB port once more so
    // a still-running game sees a real device arrival and picks the physical pad
    // back up. Without this the game keeps its stale virtual-DualSense input
    // reference even though Steam has reopened XInput slot 0.
    if (options.releasePhysicalController && options.deferPhysicalControllerStop) {
        std::cout << "Physical APEX reconnect deferred to the Tray for the running game."
                  << std::endl;
    } else if (options.releasePhysicalController && isolationRestored && !physicalAbsent &&
        !controllerContainerId.empty()) {
        device->closeTransport();
        const auto release = asb::platform::requestPhysicalControllerRelease(
            controllerContainerId);
        if (!release.helperStarted) {
            std::cerr << "Warning: physical controller reconnect on shutdown was "
                         "not started: "
                      << release.error << '\n';
        } else {
            if (!release.helperSucceeded) {
                std::cerr << "Warning: physical controller reconnect on shutdown "
                             "did not complete cleanly: "
                          << release.error << '\n';
            }
            // Let Windows remove the old interface before waiting for the new
            // one to enumerate, so a still-running game can reacquire it.
            std::this_thread::sleep_for(std::chrono::milliseconds(750));
            const auto returnDeadline =
                std::chrono::steady_clock::now() + std::chrono::seconds(10);
            bool returned = false;
            while (std::chrono::steady_clock::now() < returnDeadline) {
                std::string findError;
                const auto candidates =
                    asb::flydigi::Apex5Device::findCandidates(findError);
                if (!candidates.empty()) {
                    returned = true;
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            if (returned) {
                std::cout << "Physical APEX reconnected for the running game."
                          << std::endl;
            } else {
                std::cerr << "Warning: the physical APEX has not reappeared yet "
                             "after the shutdown reconnect.\n";
            }
        }
    }
    if (sessionControl &&
        !sessionControl->publish(asb::platform::SessionPhase::Stopped, 0,
                                 "Bridge stopped and controller state restored.", error)) {
        std::cerr << "Bridge session completion status failed: " << error << '\n';
        return 13;
    }
    std::cout << (apex6Pro
                      ? "Apex 6 trigger and grip voice coils stopped.\n"
                      : "LT and RT reset to Normal; grip rumble stopped.\n");
    return 0;
}

} // namespace asb::cli

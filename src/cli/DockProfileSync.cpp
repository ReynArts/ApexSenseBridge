#include "cli/DockProfileSync.h"

#include "cli/CommandSupport.h"
#include "flydigi/Apex5Device.h"
#include "flydigi/ChargingDock.h"

#include <algorithm>
#include <chrono>
#include <cerrno>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <tlhelp32.h>
#endif

namespace asb::cli {

namespace {

void appendDockLog(const std::string& message) {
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
        const std::time_t now = std::chrono::system_clock::to_time_t(
            std::chrono::system_clock::now());
        std::tm local{};
#ifdef _WIN32
        localtime_s(&local, &now);
#else
        localtime_r(&now, &local);
#endif
        char timestamp[40]{};
        std::strftime(timestamp, sizeof(timestamp), "%Y-%m-%dT%H:%M:%S", &local);
        // Also mirror to stderr: the bridge captures it in tray_bridge.log and
        // it keeps diagnostics available when the log directory is read-only.
        std::cerr << "dock_profile: " << message << '\n';
        const auto logPath = directory / L"dock_profile.log";
        FILE* file = nullptr;
        const errno_t openResult = _wfopen_s(&file, logPath.c_str(), L"a");
        if (openResult != 0 || file == nullptr) {
            std::cerr << "dock_profile: could not open "
                      << logPath.string() << " (error " << openResult << ")\n";
            if (file != nullptr) std::fclose(file);
            return;
        }
        std::fprintf(file, "%s %s\n", timestamp, message.c_str());
        std::fclose(file);
    } catch (...) {
        // Best-effort diagnostics only; never break the sync because logging failed.
    }
}

void sleepUnlessStopped(int milliseconds, const std::function<bool()>& shouldStop) {
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::milliseconds(milliseconds);
    while (std::chrono::steady_clock::now() < deadline) {
        if (shouldStop && shouldStop()) return;
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
            deadline - std::chrono::steady_clock::now());
        std::this_thread::sleep_for(std::min(remaining, std::chrono::milliseconds(100)));
    }
}

#ifdef _WIN32
bool processIsRunning(std::uint32_t processId) {
    if (processId == 0) return true;
    HANDLE process = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION,
                                 FALSE, processId);
    if (process == nullptr) return false;
    DWORD exitCode = 0;
    const bool running = GetExitCodeProcess(process, &exitCode) && exitCode == STILL_ACTIVE;
    CloseHandle(process);
    return running;
}

bool bridgeEngineRunning() {
    // BridgeCommand holds this named mutex for the whole session. Diagnostic
    // ApexSenseBridge.exe probes (identify, list, ...) do not hold it, so they
    // must not make the helper pause and re-upload the dock digit.
    HANDLE mutex = OpenMutexW(SYNCHRONIZE, FALSE,
                              L"Local\\ApexSenseBridge.BridgeEngine.v1");
    if (mutex == nullptr) return false;
    CloseHandle(mutex);
    return true;
}

bool otherApexProcessRunning() {
    // The helper is one ApexSenseBridge.exe instance (a second helper exits on
    // the single-instance mutex). Any other instance is a bridge engine, its
    // watchdog, or a diagnostic command such as identify/test-*; pause while it
    // talks to the controller so neither side loses HID replies.
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    int count = 0;
    for (BOOL more = Process32FirstW(snapshot, &entry); more;
         more = Process32NextW(snapshot, &entry)) {
        if (_wcsicmp(entry.szExeFile, L"ApexSenseBridge.exe") == 0) ++count;
    }
    CloseHandle(snapshot);
    return count > 1;
}
#else
bool processIsRunning(std::uint32_t) { return true; }
bool bridgeEngineRunning() { return false; }
bool otherApexProcessRunning() { return false; }
#endif

bool openProfileController(std::optional<asb::flydigi::Apex5Device>& controller,
                           std::string& error) {
    std::string findError;
    const auto candidates = asb::flydigi::Apex5Device::findCandidates(findError);
    if (candidates.empty()) {
        error = findError.empty() ? "No connected Apex controller was found." : findError;
        return false;
    }
    for (const auto& candidate : candidates) {
        std::string openError;
        auto device = asb::flydigi::Apex5Device::open(candidate, openError);
        if (!device) continue;
        if (!device->verifyIdentity(openError)) {
            device->closeTransport();
            continue;
        }
        if (!device->identity() || !device->identity()->supportsProfileSlots()) {
            device->closeTransport();
            continue;
        }
        controller = std::move(*device);
        return true;
    }
    error = "No connected Apex controller with onboard profile slots could be opened.";
    return false;
}

int profileDigit(const asb::flydigi::ProfileStatus& status) {
    return std::clamp(static_cast<int>(status.slot) + 1, 1, 4);
}

int runDockProfileSyncLoop(std::uint32_t ownerProcessId, const std::string& stopFile) {
    appendDockLog("helper started (owner_pid=" + std::to_string(ownerProcessId) +
                  (stopFile.empty() ? "" : ", stop_file set") + ").");
    const std::string pauseFile = stopFile.empty()
        ? std::string{}
        : (std::filesystem::path(stopFile).parent_path() /
           L"dock_profile_sync.pause").string();
    asb::flydigi::ChargingDock dock;
    std::optional<asb::flydigi::Apex5Device> controller;
    int lastDisplayed = -1;
    int controllerReadFailures = 0;
    bool loggedWaitingDock = false;
    bool loggedWaitingController = false;
    bool loggedProfileError = false;
    bool loggedPaused = false;
    bool pausedForBridge = false;
    const auto shouldStop = [&]() {
        if (g_stopRequested.load(std::memory_order_relaxed)) return true;
        if (!stopFile.empty()) {
            std::error_code error;
            if (std::filesystem::exists(stopFile, error)) return true;
        }
        return !processIsRunning(ownerProcessId);
    };
    const auto pauseRequested = [&]() {
        if (!pauseFile.empty()) {
            std::error_code error;
            if (std::filesystem::exists(pauseFile, error)) return true;
        }
        return otherApexProcessRunning();
    };
    while (!shouldStop()) {
        if (pauseRequested()) {
            if (dock.isOpen() || controller) {
                dock.close();
                controller.reset();
                controllerReadFailures = 0;
                loggedWaitingDock = false;
                loggedWaitingController = false;
            }
            if (bridgeEngineRunning()) pausedForBridge = true;
            if (!loggedPaused) {
                appendDockLog("helper paused: controller diagnostic or bridge engine is running.");
                loggedPaused = true;
            }
            sleepUnlessStopped(120, shouldStop);
            continue;
        }
        if (loggedPaused) {
            loggedPaused = false;
            if (pausedForBridge) {
                // The bridge may have shown a temporary profile (or restored
                // one); re-read and re-upload whatever is active now.
                lastDisplayed = -1;
                pausedForBridge = false;
            }
            appendDockLog("helper resumed.");
        }
        if (!dock.isOpen()) {
            std::string error;
            if (!dock.open(error)) {
                // The dock itself is gone/replugged: its lighting state is no
                // longer ours, so the next successful upload must happen even
                // if the profile number did not change.
                lastDisplayed = -1;
                if (!loggedWaitingDock) {
                    appendDockLog("helper waiting for dock: " + error);
                    loggedWaitingDock = true;
                }
                sleepUnlessStopped(1500, shouldStop);
                continue;
            }
            loggedWaitingDock = false;
            appendDockLog("helper opened the charging dock.");
        }
        if (!controller) {
            std::string error;
            if (!openProfileController(controller, error)) {
                if (!loggedWaitingController) {
                    appendDockLog("helper waiting for controller: " + error);
                    loggedWaitingController = true;
                }
                sleepUnlessStopped(1500, shouldStop);
                continue;
            }
            loggedWaitingController = false;
            controllerReadFailures = 0;
            loggedProfileError = false;
            appendDockLog("helper opened the controller profile reader.");
        }
        asb::flydigi::ProfileStatus status{};
        std::string error;
        if (controller->readProfileStatus(status, error)) {
            loggedProfileError = false;
            controllerReadFailures = 0;
            const int digit = profileDigit(status);
            if (digit != lastDisplayed) {
                std::string uploadError;
                if (dock.uploadProfileSlot(digit, uploadError)) {
                    lastDisplayed = digit;
                    appendDockLog("active profile digit " + std::to_string(digit) +
                                  " shown on the charging dock" +
                                  (status.switchBank ? " (switch bank)." : "."));
                } else {
                    appendDockLog("dock upload failed: " + uploadError);
                    dock.close();
                    lastDisplayed = -1;
                }
            }
        } else {
            if (!loggedProfileError) {
                appendDockLog("profile read failed: " + error);
                loggedProfileError = true;
            }
            if (++controllerReadFailures >= 3) {
                controller.reset();
                controllerReadFailures = 0;
            }
        }
        sleepUnlessStopped(1000, shouldStop);
    }
    dock.close();
    controller.reset();
    appendDockLog("helper stopped.");
    return 0;
}

} // namespace

int commandDockProfileSync(int argc, char** argv) {
    installConsoleHandler();
    std::uint32_t ownerProcessId = 0;
    std::string stopFile;
    for (int index = 2; index < argc; ++index) {
        const std::string_view argument = argv[index];
        if (argument == "--owner-pid" && index + 1 < argc) {
            try {
                ownerProcessId = static_cast<std::uint32_t>(
                    std::stoul(argv[++index]));
            } catch (...) {
                std::cerr << "--owner-pid expects a process id.\n";
                return 2;
            }
        } else if (argument == "--stop-file" && index + 1 < argc) {
            stopFile = argv[++index];
        } else if (argument == "--help" || argument == "-h") {
            std::cout << "Usage: ApexSenseBridge dock-profile-sync "
                         "[--owner-pid PID] [--stop-file PATH]\n";
            return 0;
        } else {
            std::cerr << "Unknown dock-profile-sync option: " << argument << "\n";
            return 2;
        }
    }
#ifdef _WIN32
    HANDLE helperMutex = CreateMutexW(nullptr, TRUE,
                                      L"Local\\ApexSenseBridge.DockProfileSync.v1");
    if (helperMutex != nullptr && GetLastError() == ERROR_ALREADY_EXISTS) {
        // Another helper already serves this session (for example, the Tray
        // restarted before the previous helper noticed its owner had gone).
        CloseHandle(helperMutex);
        return 0;
    }
#endif
    const int result = runDockProfileSyncLoop(ownerProcessId, stopFile);
#ifdef _WIN32
    if (helperMutex != nullptr) {
        ReleaseMutex(helperMutex);
        CloseHandle(helperMutex);
    }
#endif
    return result;
}

struct BridgeDockProfileSync::Impl {
    explicit Impl(asb::flydigi::Apex5Device& controller) : device(controller) {}

    asb::flydigi::Apex5Device& device;
    std::atomic<bool> stop{false};
    std::thread thread;

    void run() {
        asb::flydigi::ChargingDock dock;
        int lastDisplayed = -1;
        bool loggedWaitingDock = false;
        bool loggedProfileError = false;
        const auto shouldStop = [&]() {
            return stop.load(std::memory_order_relaxed);
        };
        while (!shouldStop()) {
            if (!dock.isOpen()) {
                std::string error;
                if (!dock.open(error)) {
                    if (!loggedWaitingDock) {
                        appendDockLog("bridge: waiting for dock: " + error);
                        loggedWaitingDock = true;
                    }
                    sleepUnlessStopped(2000, shouldStop);
                    continue;
                }
                loggedWaitingDock = false;
                lastDisplayed = -1;
            }
            asb::flydigi::ProfileStatus status{};
            std::string error;
            if (device.readProfileStatus(status, error)) {
                loggedProfileError = false;
                const int digit = profileDigit(status);
                if (digit != lastDisplayed) {
                    std::string uploadError;
                    if (dock.uploadProfileSlot(digit, uploadError)) {
                        lastDisplayed = digit;
                        appendDockLog("bridge: active profile digit " +
                                      std::to_string(digit) +
                                      " shown on the charging dock" +
                                      (status.switchBank ? " (switch bank)." : "."));
                    } else {
                        appendDockLog("bridge: dock upload failed: " + uploadError);
                        dock.close();
                        lastDisplayed = -1;
                    }
                }
            } else if (!loggedProfileError) {
                appendDockLog("bridge: profile read failed: " + error);
                loggedProfileError = true;
            }
            // Keep the controller HID lock free for haptics and audio as much
            // as possible; profile changes during a bridge show within ~4 s.
            sleepUnlessStopped(4000, shouldStop);
        }
        dock.close();
    }
};

BridgeDockProfileSync::BridgeDockProfileSync(asb::flydigi::Apex5Device& device)
    : impl_(std::make_unique<Impl>(device)) {}

BridgeDockProfileSync::~BridgeDockProfileSync() { stop(); }

void BridgeDockProfileSync::start() {
    if (!impl_ || impl_->thread.joinable()) return;
    impl_->stop.store(false, std::memory_order_relaxed);
    impl_->thread = std::thread([this]() { impl_->run(); });
}

void BridgeDockProfileSync::stop() {
    if (!impl_) return;
    impl_->stop.store(true, std::memory_order_relaxed);
    if (impl_->thread.joinable()) impl_->thread.join();
}

} // namespace asb::cli

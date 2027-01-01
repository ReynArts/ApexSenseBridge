#include "cli/DockProfileSync.h"

#include "cli/CommandSupport.h"
#include "flydigi/Apex5Device.h"
#include "flydigi/ChargingDock.h"
#include "flydigi/DockLighting.h"
#include "flydigi/DockPresets.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cctype>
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
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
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

#include "cli/OwnerProcessWatch.h"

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

// The Tray editor writes a short-lived receipt after "Show on dock" succeeds.
// When the editor closes and a sync loop is about to re-upload the active
// profile's preset, a matching receipt means the dock is already showing that
// exact preset (same 1-based preset number and same preset file content). In
// that case the upload is skipped: re-sending a multi-frame animation would
// abruptly restart it and look like flicker. The receipt is always consumed
// once so a later real change is still uploaded normally.
bool consumeEditorPreviewReceiptForPreset(const std::string& receiptFile,
                                          int presetIndex) {
    if (receiptFile.empty()) return false;
    std::error_code error;
    if (!std::filesystem::exists(receiptFile, error)) return false;
    const auto receipt = asb::flydigi::readDockEditorPreviewReceipt(receiptFile);
    std::filesystem::remove(receiptFile, error);
    if (!receipt || presetIndex < 0) return false;
    if (receipt->presetNumber != presetIndex + 1) return false;
    return receipt->contentSignature ==
           asb::flydigi::dockPresetsContentSignature();
}

#ifdef _WIN32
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

bool otherApexProcessRunning(bool& spaceStationRunning) {
    spaceStationRunning = false;
    // The CLI fallback can still host either helper. Ignore this process
    // and only subtract RGB when it shares the main executable's name.
    if (bridgeEngineRunning()) return true;
    const DWORD self = GetCurrentProcessId();
    bool separateRgb = false;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    int count = 0;
    for (BOOL more = Process32FirstW(snapshot, &entry); more;
         more = Process32NextW(snapshot, &entry)) {
        if (entry.th32ProcessID == self) continue;
        if (_wcsicmp(entry.szExeFile, L"Flydigi Space Station.exe") == 0) spaceStationRunning = true;
        if (_wcsicmp(entry.szExeFile, L"ApexSenseBridgeRGB.exe") == 0) separateRgb = true;
        if (_wcsicmp(entry.szExeFile, L"ApexSenseBridge.exe") == 0) ++count;
    }
    CloseHandle(snapshot);
    if (separateRgb || count == 0) return count > 0;
    HANDLE lightbarIdleMutex = OpenMutexW(
        SYNCHRONIZE, FALSE, L"Local\\ApexSenseBridge.LightbarIdle.v1");
    if (lightbarIdleMutex != nullptr) {
        CloseHandle(lightbarIdleMutex);
        --count;
    }
    return count > 0;
}
#else
bool bridgeEngineRunning() { return false; }
bool otherApexProcessRunning(bool&) { return false; }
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

// Refreshes the controller's charging state for the dock-sync loops. The
// wireless controller's charging state is the signal that the dock is playing
// its own charging animation (Space Station "battery display"); while it is
// charging, profile uploads must not replace that animation with a digit.
// Apex 6 exposes charging in its device-info reply, Apex 5 in its identity
// reply. Polls are short and bounded so the dock worker never stalls.
struct ControllerChargeMonitor {
    bool charging = false;
    bool chargingKnown = true;
    bool wired = false;
    bool apex6 = false;
    bool waiting = false;
    int failedProbes = 0;
    std::chrono::steady_clock::time_point nextProbe{};
    std::chrono::steady_clock::time_point deadline{};

    void seed(const asb::flydigi::Apex5Device& device) {
        waiting = false;
        charging = false;
        chargingKnown = true;
        failedProbes = 0;
        wired = false;
        apex6 = false;
        const auto& identity = device.identity();
        const auto now = std::chrono::steady_clock::now();
        if (!identity) {
            nextProbe = now;
            return;
        }
        wired = identity->isWired();
        apex6 = identity->isApex6();
        // An Apex 6 identity read may not contain a battery/charging reading
        // yet. Be conservative (pause) until the first device-info probe
        // answers; an Apex 5 identity read always carries the charge bits.
        chargingKnown = !(apex6 && !identity->hasBatteryLevel());
        charging = !chargingKnown || asb::flydigi::shouldPauseDockSyncForCharging(
            wired, identity->isCharging());
        nextProbe = chargingKnown ? now + std::chrono::seconds(3) : now;
    }

    void tick(asb::flydigi::Apex5Device& device) {
        const auto now = std::chrono::steady_clock::now();
        if (wired) {
            charging = false;
            return;
        }
        std::string error;
        if (!waiting) {
            if (now < nextProbe) return;
            nextProbe = now + std::chrono::seconds(3);
            if (apex6) {
                if (device.requestApex6Info(error)) {
                    waiting = true;
                    deadline = now + std::chrono::milliseconds(350);
                } else if (++failedProbes >= 3) {
                    chargingKnown = true;
                    charging = false;
                }
                return;
            }
            // Apex 5: request the identity/battery reply and read a bounded
            // number of raw vendor reports looking for it.
            if (!device.requestBatteryRefresh(error)) return;
            const auto until = now + std::chrono::milliseconds(300);
            std::array<std::uint8_t, 64> buffer{};
            while (std::chrono::steady_clock::now() < until) {
                std::size_t bytesRead = 0;
                const auto status = device.readRawInputReport(
                    std::span<std::uint8_t>(buffer.data(), buffer.size()),
                    std::chrono::milliseconds(40), bytesRead, error);
                if (status == asb::platform::HidReadStatus::Timeout) continue;
                if (status == asb::platform::HidReadStatus::Error) return;
                const auto parsed = asb::flydigi::Apex5Identity::parseReply(
                    std::span<const std::uint8_t>(buffer.data(), bytesRead));
                if (parsed) {
                    chargingKnown = true;
                    failedProbes = 0;
                    charging = asb::flydigi::shouldPauseDockSyncForCharging(
                        false, parsed->isCharging());
                    return;
                }
            }
            return;
        }
        if (!apex6) {
            waiting = false;
            return;
        }
        std::optional<asb::flydigi::Apex5Identity> reading;
        const auto outcome = device.pollApex6Info(8, reading, error);
        if (outcome == asb::flydigi::Apex6InfoPoll::Reply && reading) {
            if (reading->hasBatteryLevel()) {
                chargingKnown = true;
                charging = asb::flydigi::shouldPauseDockSyncForCharging(
                    false, reading->isCharging());
            }
            failedProbes = 0;
            waiting = false;
        } else if (outcome == asb::flydigi::Apex6InfoPoll::Failed || now >= deadline) {
            waiting = false;
            if (++failedProbes >= 3 && !chargingKnown) {
                chargingKnown = true;
                charging = false;
            }
        }
    }
};

#ifdef _WIN32
bool flydigiSpaceStationAppRunning() {
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    bool found = false;
    for (BOOL more = Process32FirstW(snapshot, &entry); more;
         more = Process32NextW(snapshot, &entry)) {
        if (_wcsicmp(entry.szExeFile, L"Flydigi Space Station.exe") == 0) {
            found = true;
            break;
        }
    }
    CloseHandle(snapshot);
    return found;
}
#else
bool flydigiSpaceStationAppRunning() { return false; }
#endif

// Newest Flydigi Space Station service log. The desktop app logs
// ApplyOnboardConfig IPC commands there; watching it lets the helper follow
// profile switches without sending profile queries that make the app refresh.
std::filesystem::path findSpaceStationServiceLog() {
#ifdef _WIN32
    const wchar_t* roots[] = {L"ProgramFiles", L"ProgramFiles(x86)"};
    std::filesystem::path newest;
    std::filesystem::file_time_type newestTime{};
    bool haveTime = false;
    for (const wchar_t* root : roots) {
        wchar_t base[32768]{};
        const DWORD length = GetEnvironmentVariableW(root, base, 32768);
        if (length == 0 || length >= 32768) continue;
        std::error_code error;
        const auto logs = std::filesystem::path(base) /
                          L"Flydigi Space Station" / L"Logs";
        if (!std::filesystem::is_directory(logs, error)) continue;
        for (std::filesystem::directory_iterator it(logs, error), end;
             !error && it != end; it.increment(error)) {
            const auto name = it->path().filename().wstring();
            if (name.rfind(L"service_log_", 0) != 0) continue;
            if (name.size() < 4 || name.compare(name.size() - 4, 4, L".txt") != 0) {
                continue;
            }
            std::error_code timeError;
            const auto modified = std::filesystem::last_write_time(
                it->path(), timeError);
            if (timeError) continue;
            if (!haveTime || modified > newestTime) {
                newest = it->path();
                newestTime = modified;
                haveTime = true;
            }
        }
        if (haveTime) break;
    }
    return newest;
#else
    return {};
#endif
}

struct SpaceStationLogWatch {
    std::filesystem::path path;
    std::uintmax_t offset = 0;
    std::string pending;
};

void primeSpaceStationLog(SpaceStationLogWatch& watch) {
    watch = {};
    watch.path = findSpaceStationServiceLog();
    if (watch.path.empty()) return;
    std::error_code error;
    const auto size = std::filesystem::file_size(watch.path, error);
    if (!error) watch.offset = size;
}

struct SpaceStationLogEvents {
    int digit = -1;
    bool needRead = false;
};

SpaceStationLogEvents pollSpaceStationLog(SpaceStationLogWatch& watch) {
    SpaceStationLogEvents events;
    const auto current = findSpaceStationServiceLog();
    if (current != watch.path) {
        // First sighting or a new day's log: start at its end so old applies
        // are not replayed onto the dock.
        watch.path = current;
        watch.offset = 0;
        watch.pending.clear();
        if (current.empty()) return events;
        std::error_code sizeError;
        const auto size = std::filesystem::file_size(current, sizeError);
        if (!sizeError) watch.offset = size;
        return events;
    }
    if (watch.path.empty()) return events;
    std::error_code error;
    const auto size = std::filesystem::file_size(watch.path, error);
    if (error) return events;
    if (size < watch.offset) {
        watch.offset = 0;
        watch.pending.clear();
    }
    if (size == watch.offset) return events;
    std::ifstream input(watch.path, std::ios::binary);
    if (!input) return events;
    input.seekg(static_cast<std::streamoff>(watch.offset));
    std::string chunk(static_cast<std::size_t>(size - watch.offset), '\0');
    input.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
    chunk.resize(static_cast<std::size_t>(input.gcount()));
    watch.offset += chunk.size();
    watch.pending += chunk;
    std::size_t start = 0;
    while (true) {
        const auto newline = watch.pending.find('\n', start);
        if (newline == std::string::npos) break;
        const std::string line = watch.pending.substr(start, newline - start);
        start = newline + 1;
        if (line.find("IpcCommandEnum_ApplyOnboardConfig") == std::string::npos) {
            continue;
        }
        const auto cfg = line.find("\"cfgId\"");
        const auto colon = cfg == std::string::npos ? std::string::npos
                                                    : line.find(':', cfg);
        if (colon == std::string::npos) {
            events.needRead = true;
            continue;
        }
        std::size_t position = colon + 1;
        while (position < line.size() &&
               (line[position] == ' ' || line[position] == '\t')) {
            ++position;
        }
        int value = 0;
        bool any = false;
        while (position < line.size() && line[position] >= '0' &&
               line[position] <= '9') {
            value = value * 10 + (line[position] - '0');
            ++position;
            any = true;
            if (value > 7) break;
        }
        if (any && value >= 0 && value < 8) {
            events.digit = (value % 4) + 1;
            events.needRead = false;
        } else {
            events.needRead = true;
        }
    }
    if (start > 0) watch.pending.erase(0, start);
    return events;
}

bool showPreset(asb::flydigi::ChargingDock& dock, const asb::flydigi::DockPreset& preset,
                bool preview, std::string& error) {
    return asb::flydigi::showDockLighting(dock,
        asb::flydigi::buildChargingDockLightingBlob(preset.frames, preset.brightness,
            asb::flydigi::dockPresetPeriod(preset.frameDelayMs)), preview, error);
}

int runDockProfileSyncLoop(std::uint32_t ownerProcessId, const std::string& stopFile,
                           int pollIntervalMs) {
    appendDockLog("helper started (owner_pid=" + std::to_string(ownerProcessId) +
                  (stopFile.empty() ? "" : ", stop_file set") +
                  ", poll_ms=" + std::to_string(pollIntervalMs) + ").");
    const std::string pauseFile = stopFile.empty()
        ? std::string{}
        : (std::filesystem::path(stopFile).parent_path() /
           L"dock_profile_sync.pause").string();
    const std::string editorPauseFile = stopFile.empty()
        ? std::string{}
        : (std::filesystem::path(stopFile).parent_path() /
           L"dock_profile_sync.editor_pause").string();
    const std::string editorPreviewFile = stopFile.empty()
        ? std::string{}
        : (std::filesystem::path(stopFile).parent_path() /
           L"dock_profile_sync.editor_preview").string();
    asb::flydigi::ChargingDock dock;
    std::optional<asb::flydigi::Apex5Device> controller;
    int activeSlot = -1;
    int shownSlot = -1;
    std::string shownPresetSignature;
    int controllerReadFailures = 0;
    bool loggedWaitingDock = false;
    bool loggedWaitingController = false;
    bool loggedProfileError = false;
    bool loggedPaused = false;
    bool loggedCharging = false;
    bool pausedForBridge = false;
    bool pausedForEditor = false;
    bool spaceStationMode = false;
    bool spaceStationPendingRead = false;
    bool loggedOffFallback = false;
    bool loggedSpaceStationFallback = false;
    SpaceStationLogWatch spaceStationWatch;
    auto spaceStationNextFallbackRead = std::chrono::steady_clock::time_point{};
    auto spaceStationNextReadAllowed = std::chrono::steady_clock::time_point{};
    ControllerChargeMonitor chargeMonitor;
    OwnerProcessWatch ownerWatch(ownerProcessId);
    const auto shouldStop = [&]() {
        if (g_stopRequested.load(std::memory_order_relaxed)) return true;
        if (!stopFile.empty()) {
            std::error_code error;
            if (std::filesystem::exists(stopFile, error)) return true;
        }
        return ownerWatch.exited();
    };
    bool spaceStationRunning = false;
    const auto pauseRequested = [&]() {
        if (!pauseFile.empty()) {
            std::error_code error;
            if (std::filesystem::exists(pauseFile, error)) return true;
        }
        if (!editorPauseFile.empty()) {
            std::error_code error;
            if (std::filesystem::exists(editorPauseFile, error)) return true;
        }
        return otherApexProcessRunning(spaceStationRunning);
    };
    const auto showSlot = [&](int slot, const std::string& source) {
        if (slot < 1 || slot > asb::flydigi::kDockPresetOffSlot) return;
        if (slot != asb::flydigi::kDockPresetOffSlot) loggedOffFallback = false;
        const auto signature = asb::flydigi::dockPresetsSignature();
        if (slot == shownSlot && signature == shownPresetSignature) {
            std::error_code receiptError;
            std::filesystem::remove(editorPreviewFile, receiptError);
            return;
        }
        const auto presets = asb::flydigi::loadDockPresets();
        const int presetIndex = asb::flydigi::dockPresetForSlot(presets, slot);
        if (asb::flydigi::dockSlotKeepsLastPreset(slot, presetIndex)) {
            std::error_code receiptError;
            std::filesystem::remove(editorPreviewFile, receiptError);
            if (!loggedOffFallback) {
                appendDockLog("controller is off and the Off profile has no dock "
                              "preset assigned; keeping the last preset.");
                loggedOffFallback = true;
            }
            return;
        }
        if (consumeEditorPreviewReceiptForPreset(editorPreviewFile, presetIndex)) {
            shownSlot = slot;
            shownPresetSignature = signature;
            appendDockLog(
                (slot == asb::flydigi::kDockPresetOffSlot
                     ? "controller off (slot 5)"
                     : "active profile slot " + std::to_string(slot)) +
                " -> preset " + std::to_string(presetIndex + 1) +
                " already shown on the charging dock by the editor preview" +
                source + ".");
            loggedOffFallback = false;
            return;
        }
        std::string uploadError;
        bool uploaded = false;
        if (presetIndex < 0) {
            const asb::flydigi::ChargingDockRgb blank{};
            uploaded = asb::flydigi::showDockLighting(dock,
                asb::flydigi::buildChargingDockLightingBlob(blank, 1, 1), false, uploadError);
            if (uploaded) {
                shownSlot = slot;
                shownPresetSignature = signature;
                appendDockLog("active profile slot " + std::to_string(slot) +
                              " has no dock preset assigned; the dock is dark" +
                              source + ".");
            }
        } else {
            const auto& preset =
                presets.presets[static_cast<std::size_t>(presetIndex)];
            uploaded = showPreset(dock, preset, false, uploadError);
            if (uploaded) {
                shownSlot = slot;
                shownPresetSignature = signature;
                appendDockLog(
                    (slot == asb::flydigi::kDockPresetOffSlot
                         ? "controller off (slot 5)"
                         : "active profile slot " + std::to_string(slot)) +
                    " -> preset " +
                    std::to_string(presetIndex + 1) +
                    " shown on the charging dock" +
                    (presets.fromFile ? "" : " (built-in digits)") + source + ".");
            }
        }
        if (uploaded) loggedOffFallback = false;
        if (!uploaded && !uploadError.empty()) {
            appendDockLog("dock upload failed: " + uploadError);
            dock.close();
            shownSlot = -1;
            shownPresetSignature.clear();
        }
    };
    const auto readActiveDigit = [&](int& digit) {
        asb::flydigi::ProfileStatus status{};
        std::string readError;
        if (controller->readProfileStatus(status, readError)) {
            loggedProfileError = false;
            controllerReadFailures = 0;
            digit = profileDigit(status);
            return true;
        }
        if (!loggedProfileError) {
            appendDockLog("profile read failed: " + readError);
            loggedProfileError = true;
        }
        if (++controllerReadFailures >= 3) {
            controller.reset();
            controllerReadFailures = 0;
        }
        return false;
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
            if (!editorPauseFile.empty()) {
                std::error_code editorError;
                if (std::filesystem::exists(editorPauseFile, editorError)) {
                    pausedForEditor = true;
                }
            }
            if (!loggedPaused) {
                appendDockLog(
                    "helper paused: controller diagnostic, preset editor or bridge engine is running.");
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
                activeSlot = -1;
                shownSlot = -1;
                shownPresetSignature.clear();
                pausedForBridge = false;
                spaceStationPendingRead = true;
            }
            if (pausedForEditor) {
                // The preset editor pauses the helper while it previews arbitrary
                // presets. Redraw the active profile's preset when it closes.
                shownSlot = -1;
                shownPresetSignature.clear();
                pausedForEditor = false;
            }
            appendDockLog("helper resumed.");
        }
        if (!dock.isOpen()) {
            std::string error;
            if (!dock.open(error)) {
                // The dock itself is gone/replugged: its lighting state is no
                // longer ours, so the next successful upload must happen even
                // if the profile number did not change.
                shownSlot = -1;
                shownPresetSignature.clear();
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
                // The controller is off or out of range. Show the dedicated
                // fifth "Off" profile when it has a preset; if it does not,
                // showSlot leaves the last preset on the dock untouched.
                showSlot(asb::flydigi::kDockPresetOffSlot, " (controller off)");
                activeSlot = -1;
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
            chargeMonitor.seed(*controller);
            appendDockLog("helper opened the controller profile reader.");
        }
        // Charging on the dock: Space Station's battery display owns the LEDs
        // (the dock plays its charging animation). Pause uploads and don't even
        // read the profile until charging ends, so a profile digit cannot flash
        // for a second over the charging animation.
        chargeMonitor.tick(*controller);
        if (chargeMonitor.charging) {
            // Keep the already-open dock handle untouched (no reads/writes);
            // closing it here would make the loop reopen it on every slice and
            // flood the log.
            activeSlot = -1;
            shownSlot = -1;
            shownPresetSignature.clear();
            if (chargeMonitor.chargingKnown && !loggedCharging) {
                loggedCharging = true;
                appendDockLog("controller is charging: dock preset uploads paused so the charging animation can play.");
            }
            sleepUnlessStopped(500, shouldStop);
            continue;
        }
        if (loggedCharging) {
            loggedCharging = false;
            activeSlot = -1;
            shownSlot = -1;
            shownPresetSignature.clear();
            appendDockLog("controller charging ended: resuming dock preset sync.");
        }
        // The Space Station 4 desktop page is disturbed by APEX 5 profile
        // status replies on the shared vendor interface (its service turns
        // every 0xA1 reply into DeviceConnectionChanged). APEX 6 uses a
        // different profile protocol and keeps the normal polling path.
        const bool apex6Controller =
            controller && controller->identity() &&
            controller->identity()->isApex6();
        if (!apex6Controller && spaceStationRunning) {
            if (!spaceStationMode) {
                spaceStationMode = true;
                primeSpaceStationLog(spaceStationWatch);
                spaceStationPendingRead = activeSlot < 0;
                spaceStationNextFallbackRead =
                    std::chrono::steady_clock::now() + std::chrono::seconds(10);
                spaceStationNextReadAllowed = std::chrono::steady_clock::now();
                loggedSpaceStationFallback = false;
                appendDockLog(
                    std::string("Space Station desktop detected; ") +
                    (spaceStationWatch.path.empty()
                         ? "service log not found, slow polling."
                         : "watching its service log for profile switches."));
            }
            if (!spaceStationWatch.path.empty()) {
                const auto events = pollSpaceStationLog(spaceStationWatch);
                if (events.digit >= 1) activeSlot = events.digit;
                if (events.needRead) {
                    spaceStationPendingRead = true;
                    spaceStationNextReadAllowed = std::chrono::steady_clock::now();
                }
            } else {
                // The log may appear later (Space Station started while the
                // helper was already running).
                primeSpaceStationLog(spaceStationWatch);
                if (spaceStationWatch.path.empty() &&
                    std::chrono::steady_clock::now() >= spaceStationNextFallbackRead) {
                    spaceStationPendingRead = true;
                    spaceStationNextFallbackRead =
                        std::chrono::steady_clock::now() + std::chrono::seconds(10);
                    if (!loggedSpaceStationFallback) {
                        appendDockLog(
                            "Space Station service log not found; polling the "
                            "active profile every 10 s while the app is open.");
                        loggedSpaceStationFallback = true;
                    }
                }
            }
            if (activeSlot < 0) spaceStationPendingRead = true;
            if (spaceStationPendingRead &&
                std::chrono::steady_clock::now() >= spaceStationNextReadAllowed) {
                int readDigit = -1;
                if (readActiveDigit(readDigit)) {
                    activeSlot = readDigit;
                    spaceStationPendingRead = false;
                } else {
                    spaceStationNextReadAllowed =
                        std::chrono::steady_clock::now() + std::chrono::seconds(2);
                }
            }
            if (activeSlot >= 1) showSlot(activeSlot, " (Space Station)");
            // The desktop app reacts to profile-status replies from any client;
            // watch its log instead of polling while the app is open.
            sleepUnlessStopped(200, shouldStop);
            continue;
        }
        if (spaceStationMode) {
            spaceStationMode = false;
            spaceStationWatch = {};
            spaceStationPendingRead = false;
            appendDockLog(
                "leaving Space Station event-driven mode; resuming periodic profile polling.");
        }
        int digit = -1;
        if (readActiveDigit(digit)) activeSlot = digit;
        if (activeSlot >= 1) showSlot(activeSlot, "");
        sleepUnlessStopped(pollIntervalMs, shouldStop);
    }
    dock.close();
    controller.reset();
    appendDockLog("helper stopped.");
    return 0;
}

} // namespace

int commandDockProfileSync(int argc, char** argv) {
    installConsoleHandler();
    if (argc == 3 && std::string_view(argv[2]) == "--restore") {
        asb::flydigi::ChargingDock dock;
        std::string error;
        const auto reportProgress = [](int percent) {
            std::cout << "restore-progress " << percent << std::endl;
        };
        if (!dock.open(error) || !asb::flydigi::restoreDockLighting(dock, error, reportProgress)) {
            reportProgress(-1);
            appendDockLog("Restore pending: " + error);
            return 1;
        }
        return 0;
    }
    std::uint32_t ownerProcessId = 0;
    std::string stopFile;
    int pollIntervalMs = 1000;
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
        } else if (argument == "--poll-ms" && index + 1 < argc) {
            try {
                const long parsed = std::stol(argv[++index]);
                if (parsed < 100 || parsed > 60000) throw std::out_of_range("poll");
                pollIntervalMs = static_cast<int>(parsed);
            } catch (...) {
                std::cerr << "--poll-ms expects milliseconds from 100 to 60000.\n";
                return 2;
            }
        } else if (argument == "--help" || argument == "-h") {
            std::cout << "Usage: ApexSenseBridge dock-profile-sync "
                         "[--owner-pid PID] [--stop-file PATH] [--poll-ms 100..60000]\n";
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
    const int result = runDockProfileSyncLoop(ownerProcessId, stopFile, pollIntervalMs);
#ifdef _WIN32
    if (helperMutex != nullptr) {
        ReleaseMutex(helperMutex);
        CloseHandle(helperMutex);
    }
#endif
    return result;
}

int commandDockShowPreset(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "Usage: ApexSenseBridge dock-show-preset <1..N>\n";
        return 2;
    }
    int index = 0;
    try {
        const long parsed = std::stol(argv[2]);
        if (parsed < 1 || parsed > static_cast<long>(asb::flydigi::kDockPresetMaxCount)) {
            throw std::out_of_range("preset");
        }
        index = static_cast<int>(parsed - 1);
    } catch (...) {
        std::cerr << "dock-show-preset expects a preset number from 1 to "
                  << asb::flydigi::kDockPresetMaxCount << ".\n";
        return 2;
    }
    const auto presets = asb::flydigi::loadDockPresets();
    if (index < 0 || static_cast<std::size_t>(index) >= presets.presets.size()) {
        std::cerr << "There is no dock preset " << (index + 1) << " (have "
                  << presets.presets.size() << ").\n";
        return 1;
    }
    const auto& preset = presets.presets[static_cast<std::size_t>(index)];
    asb::flydigi::ChargingDock dock;
    std::string error;
    if (!dock.open(error)) {
        std::cerr << error << '\n';
        return 1;
    }
    if (!showPreset(dock, preset, true, error)) {
        std::cerr << "Dock upload failed: " << error << '\n';
        return 1;
    }
    std::cout << "Showing dock preset " << (index + 1) << " ("
              << preset.frames.size() << " frame"
              << (preset.frames.size() == 1 ? "" : "s") << ", brightness "
              << static_cast<unsigned>(preset.brightness) << ", "
              << preset.frameDelayMs << " ms).\n";
    return 0;
}

struct BridgeDockProfileSync::Impl {
    Impl(asb::flydigi::Apex5Device& controller,
         std::function<bool()> charging,
         std::function<bool()> chargingKnown,
         std::function<bool()> off)
        : device(controller),
          controllerCharging(std::move(charging)),
          controllerChargingKnown(std::move(chargingKnown)),
          controllerOff(std::move(off)) {
        const auto presetsPath = asb::flydigi::defaultDockPresetsPath();
        if (!presetsPath.empty()) {
            const auto dataDirectory = presetsPath.parent_path();
            editorPauseFile =
                (dataDirectory / L"dock_profile_sync.editor_pause").string();
            editorPreviewFile =
                (dataDirectory / L"dock_profile_sync.editor_preview").string();
        }
    }

    asb::flydigi::Apex5Device& device;
    std::function<bool()> controllerCharging;
    std::function<bool()> controllerChargingKnown;
    std::function<bool()> controllerOff;
    std::string editorPauseFile;
    std::string editorPreviewFile;
    std::atomic<bool> stop{false};
    std::thread thread;

    void run() {
        asb::flydigi::ChargingDock dock;
        int activeSlot = -1;
        int shownSlot = -1;
        std::string shownPresetSignature;
        bool loggedWaitingDock = false;
        bool loggedProfileError = false;
        bool loggedCharging = false;
        bool loggedOffFallback = false;
        bool loggedEditorPause = false;
        // Space Station 4's desktop page treats every APEX 5 profile-status
        // (0xA1) reply as DeviceConnectionChanged and flashes its loading
        // spinner. While that app is open the in-bridge sync therefore follows
        // its ApplyOnboardConfig log instead of polling the controller every
        // 4 seconds (same event-driven mode as the standalone dock helper).
        bool spaceStationMode = false;
        SpaceStationLogWatch spaceStationWatch;
        bool spaceStationPendingRead = false;
        std::chrono::steady_clock::time_point spaceStationNextFallbackRead{};
        std::chrono::steady_clock::time_point spaceStationNextReadAllowed{};
        bool loggedSpaceStationFallback = false;
        const auto shouldStop = [&]() {
            return stop.load(std::memory_order_relaxed);
        };
        const auto showSlot = [&](int slot) {
            if (slot < 1 || slot > asb::flydigi::kDockPresetOffSlot) return;
            if (slot != asb::flydigi::kDockPresetOffSlot) loggedOffFallback = false;
            const auto signature = asb::flydigi::dockPresetsSignature();
            if (slot == shownSlot && signature == shownPresetSignature) {
                std::error_code receiptError;
                std::filesystem::remove(editorPreviewFile, receiptError);
                return;
            }
            const auto presets = asb::flydigi::loadDockPresets();
            const int presetIndex = asb::flydigi::dockPresetForSlot(presets, slot);
            if (asb::flydigi::dockSlotKeepsLastPreset(slot, presetIndex)) {
                std::error_code receiptError;
                std::filesystem::remove(editorPreviewFile, receiptError);
                if (!loggedOffFallback) {
                    appendDockLog("bridge: controller is off and the Off profile "
                                  "has no dock preset assigned; keeping the last preset.");
                    loggedOffFallback = true;
                }
                return;
            }
            if (consumeEditorPreviewReceiptForPreset(editorPreviewFile, presetIndex)) {
                shownSlot = slot;
                shownPresetSignature = signature;
                appendDockLog(
                    (slot == asb::flydigi::kDockPresetOffSlot
                         ? "bridge: controller off (slot 5)"
                         : "bridge: active profile slot " + std::to_string(slot)) +
                    " -> preset " + std::to_string(presetIndex + 1) +
                    " already shown on the charging dock by the editor preview.");
                loggedOffFallback = false;
                return;
            }
            std::string uploadError;
            bool uploaded = false;
            if (presetIndex < 0) {
                const asb::flydigi::ChargingDockRgb blank{};
                uploaded = asb::flydigi::showDockLighting(dock,
                    asb::flydigi::buildChargingDockLightingBlob(blank, 1, 1), false, uploadError);
                if (uploaded) {
                    shownSlot = slot;
                    shownPresetSignature = signature;
                    appendDockLog("bridge: active profile slot " +
                                  std::to_string(slot) +
                                  " has no dock preset assigned; the dock is dark.");
                }
            } else {
                const auto& preset =
                    presets.presets[static_cast<std::size_t>(presetIndex)];
                uploaded = showPreset(dock, preset, false, uploadError);
                if (uploaded) {
                    shownSlot = slot;
                    shownPresetSignature = signature;
                    appendDockLog((slot == asb::flydigi::kDockPresetOffSlot
                                       ? "bridge: controller off (slot 5)"
                                       : "bridge: active profile slot " +
                                             std::to_string(slot)) +
                                  " -> preset " +
                                  std::to_string(presetIndex + 1) +
                                  " shown on the charging dock" +
                                  (presets.fromFile ? "." : " (built-in digits)."));
                }
            }
            if (uploaded) loggedOffFallback = false;
            if (!uploaded && !uploadError.empty()) {
                appendDockLog("bridge: dock upload failed: " + uploadError);
                dock.close();
                shownSlot = -1;
                shownPresetSignature.clear();
            }
        };
        while (!shouldStop()) {
            if (asb::flydigi::dockSyncDisabled()) {
                dock.close();
                shownSlot = -1;
                activeSlot = -1;
                shownPresetSignature.clear();
                sleepUnlessStopped(500, shouldStop);
                continue;
            }
            // The preset editor owns the dock while it is open. Pause the
            // in-bridge profile sync just like the helper does; otherwise its
            // 4 s loop can overwrite a preview or re-upload the active preset
            // right after a save. For an animated preset every such extra
            // upload restarts the loop and is visible as flicker.
            if (!editorPauseFile.empty()) {
                std::error_code pauseError;
                if (std::filesystem::exists(editorPauseFile, pauseError)) {
                    if (dock.isOpen()) dock.close();
                    activeSlot = -1;
                    shownSlot = -1;
                    shownPresetSignature.clear();
                    if (!loggedEditorPause) {
                        appendDockLog("bridge: preset editor is open; dock preset "
                                      "uploads paused.");
                        loggedEditorPause = true;
                    }
                    sleepUnlessStopped(150, shouldStop);
                    continue;
                }
                if (loggedEditorPause) {
                    loggedEditorPause = false;
                    appendDockLog("bridge: preset editor closed; resuming dock "
                                  "preset sync.");
                }
            }
            bool off = false;
            try {
                off = controllerOff && controllerOff();
            } catch (...) {
                off = false;
            }
            if (off) {
                // The controller is powered off or out of range while the
                // bridge waits for it to return. Show the dedicated fifth
                // profile preset; when that profile has no preset assigned,
                // keep the last preset on the dock rather than blanking it.
                if (!dock.isOpen()) {
                    std::string openError;
                    if (!dock.open(openError)) {
                        if (!loggedWaitingDock) {
                            appendDockLog("bridge: waiting for dock: " + openError);
                            loggedWaitingDock = true;
                        }
                        sleepUnlessStopped(2000, shouldStop);
                        continue;
                    }
                    loggedWaitingDock = false;
                    shownSlot = -1;
                    shownPresetSignature.clear();
                }
                loggedCharging = false;
                activeSlot = -1;
                showSlot(asb::flydigi::kDockPresetOffSlot);
                sleepUnlessStopped(1000, shouldStop);
                continue;
            }
            bool rawCharging = false;
            bool chargingKnown = true;
            try {
                rawCharging = controllerCharging && controllerCharging();
                chargingKnown = !controllerChargingKnown || controllerChargingKnown();
            } catch (...) {
                rawCharging = false;
                chargingKnown = true;
            }
            const bool wired = device.identity() && device.identity()->isWired();
            if (!chargingKnown ||
                asb::flydigi::shouldPauseDockSyncForCharging(wired, rawCharging)) {
                // The dock plays its own charging animation while the
                // wireless controller charges. Leave the dock closed (no
                // reads/writes) so no profile digit flashes over it; the
                // preset is redrawn once charging ends.
                if (dock.isOpen()) dock.close();
                activeSlot = -1;
                shownSlot = -1;
                shownPresetSignature.clear();
                if (chargingKnown && !loggedCharging) {
                    loggedCharging = true;
                    appendDockLog("bridge: controller is charging; dock preset uploads paused so the charging animation can play.");
                }
                sleepUnlessStopped(chargingKnown ? 1500 : 500, shouldStop);
                continue;
            }
            if (loggedCharging) {
                loggedCharging = false;
                activeSlot = -1;
                shownSlot = -1;
                shownPresetSignature.clear();
                appendDockLog("bridge: controller charging ended; resuming dock preset sync.");
            }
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
                shownSlot = -1;
                shownPresetSignature.clear();
            }
            // The Space Station 4 desktop page is disturbed by APEX 5 profile
            // status replies on the shared vendor interface: its service turns
            // every 0xA1 reply into DeviceConnectionChanged, which the page
            // renders as a top-right loading spinner/reload. APEX 6 uses a
            // different profile protocol and keeps the normal polling path.
            const bool apex6Controller =
                device.identity() && device.identity()->isApex6();
            if (!apex6Controller && flydigiSpaceStationAppRunning()) {
                if (!spaceStationMode) {
                    spaceStationMode = true;
                    primeSpaceStationLog(spaceStationWatch);
                    spaceStationPendingRead = activeSlot < 0;
                    spaceStationNextFallbackRead =
                        std::chrono::steady_clock::now() + std::chrono::seconds(10);
                    spaceStationNextReadAllowed = std::chrono::steady_clock::now();
                    loggedSpaceStationFallback = false;
                    appendDockLog(
                        std::string("bridge: Space Station desktop detected; ") +
                        (spaceStationWatch.path.empty()
                             ? "service log not found, slow polling."
                             : "watching its service log for profile switches."));
                }
                if (!spaceStationWatch.path.empty()) {
                    const auto events = pollSpaceStationLog(spaceStationWatch);
                    if (events.digit >= 1) activeSlot = events.digit;
                    if (events.needRead) {
                        spaceStationPendingRead = true;
                        spaceStationNextReadAllowed = std::chrono::steady_clock::now();
                    }
                } else {
                    // The log may appear later (Space Station started while the
                    // bridge was already running).
                    primeSpaceStationLog(spaceStationWatch);
                    if (spaceStationWatch.path.empty() &&
                        std::chrono::steady_clock::now() >= spaceStationNextFallbackRead) {
                        spaceStationPendingRead = true;
                        spaceStationNextFallbackRead =
                            std::chrono::steady_clock::now() + std::chrono::seconds(10);
                        if (!loggedSpaceStationFallback) {
                            appendDockLog(
                                "bridge: Space Station service log not found; polling the "
                                "active profile every 10 s while the app is open.");
                            loggedSpaceStationFallback = true;
                        }
                    }
                }
                if (activeSlot < 0) spaceStationPendingRead = true;
                if (spaceStationPendingRead &&
                    std::chrono::steady_clock::now() >= spaceStationNextReadAllowed) {
                    asb::flydigi::ProfileStatus status{};
                    std::string error;
                    if (device.readProfileStatus(status, error)) {
                        loggedProfileError = false;
                        activeSlot = profileDigit(status);
                        spaceStationPendingRead = false;
                    } else {
                        if (!loggedProfileError) {
                            appendDockLog("bridge: profile read failed: " + error);
                            loggedProfileError = true;
                        }
                        spaceStationNextReadAllowed =
                            std::chrono::steady_clock::now() + std::chrono::seconds(2);
                    }
                }
                if (activeSlot >= 1) showSlot(activeSlot);
                // The desktop app reacts to profile-status replies from any
                // client; watch its log instead of polling while it is open.
                sleepUnlessStopped(200, shouldStop);
                continue;
            }
            if (spaceStationMode) {
                spaceStationMode = false;
                spaceStationWatch = {};
                spaceStationPendingRead = false;
                appendDockLog(
                    "bridge: leaving Space Station event-driven mode; resuming periodic profile polling.");
            }
            asb::flydigi::ProfileStatus status{};
            std::string error;
            if (device.readProfileStatus(status, error)) {
                loggedProfileError = false;
                activeSlot = profileDigit(status);
            } else if (!loggedProfileError) {
                appendDockLog("bridge: profile read failed: " + error);
                loggedProfileError = true;
            }
            if (activeSlot >= 1) showSlot(activeSlot);
            // Keep the controller HID lock free for haptics and audio as much
            // as possible; profile changes during a bridge show within ~4 s.
            sleepUnlessStopped(4000, shouldStop);
        }
        dock.close();
    }
};

BridgeDockProfileSync::BridgeDockProfileSync(
    asb::flydigi::Apex5Device& device,
    std::function<bool()> controllerCharging,
    std::function<bool()> controllerChargingKnown,
    std::function<bool()> controllerOff)
    : impl_(std::make_unique<Impl>(device, std::move(controllerCharging),
                                     std::move(controllerChargingKnown),
                                     std::move(controllerOff))) {}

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

// Experimental dual-bridge supervisor.
//
// One `bridge-dual` process owns the single bridge session (and the global
// session-ownership mutex), takes one HidHide snapshot hiding every selected
// controller, and starts one `bridge-triggers --parallel-child` process per
// controller. Each child creates its own virtual DualSense and drives its own
// physical controller. The supervisor waits for the first child to become
// ready before starting the second so the virtual-DualSense readiness probes
// cannot claim each other's device, reports one combined SessionControl
// status to the Tray/Playnite, and restores HidHide only after all children
// have stopped and restored their own Apex settings.
//
// This is an experimental path: audio routing, dock profile sync, onboard
// Apex profile switching and physical reconnect are disabled in dual mode, and
// there is no per-controller watchdog or live tuning.

#include "cli/Commands.h"
#include "cli/BridgeOptions.h"
#include "cli/CommandSupport.h"
#include "core/DualRumbleMirror.h"
#include "platform/PhysicalControllerIsolation.h"
#include "platform/SessionControl.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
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
#endif

namespace asb::cli {

namespace {

#ifdef _WIN32

std::mutex gOutputMutex;

std::wstring widenAcp(const std::string& value) {
    if (value.empty()) return {};
    const int needed = MultiByteToWideChar(
        CP_ACP, 0, value.data(), static_cast<int>(value.size()), nullptr, 0);
    if (needed <= 0) return {};
    std::wstring result(static_cast<std::size_t>(needed), L'\0');
    MultiByteToWideChar(CP_ACP, 0, value.data(), static_cast<int>(value.size()),
                        result.data(), needed);
    return result;
}

std::string narrowUtf8(const std::wstring& value) {
    if (value.empty()) return {};
    const int needed = WideCharToMultiByte(
        CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0,
        nullptr, nullptr);
    if (needed <= 0) return {};
    std::string result(static_cast<std::size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()),
                        result.data(), needed, nullptr, nullptr);
    return result;
}

std::wstring quoteArgument(const std::wstring& argument) {
    const bool needsQuotes =
        argument.empty() ||
        argument.find_first_of(L" \t\n\v\"") != std::wstring::npos;
    if (!needsQuotes) return argument;
    std::wstring result;
    result.reserve(argument.size() + 2);
    result.push_back(L'"');
    std::size_t backslashes = 0;
    for (wchar_t character : argument) {
        if (character == L'\\') {
            ++backslashes;
            continue;
        }
        if (character == L'"') {
            result.append(backslashes * 2 + 1, L'\\');
            result.push_back(L'"');
            backslashes = 0;
            continue;
        }
        result.append(backslashes, L'\\');
        backslashes = 0;
        result.push_back(character);
    }
    result.append(backslashes * 2, L'\\');
    result.push_back(L'"');
    return result;
}

std::wstring currentExecutablePath() {
    std::vector<wchar_t> buffer(32768, L'\0');
    const DWORD length = GetModuleFileNameW(
        nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (length == 0 || length >= buffer.size()) return {};
    return std::wstring(buffer.data(), length);
}

std::wstring modelName(const asb::HidDeviceInfo& info) {
    const std::string product = narrowAscii(info.product);
    if (product.find("APEX5") != std::string::npos ||
        product.find("APEX 5") != std::string::npos) return L"Apex 5";
    if (product.find("APEX6") != std::string::npos ||
        product.find("APEX 6") != std::string::npos) return L"Apex 6 Pro";
    if (product.find("APEX4") != std::string::npos ||
        product.find("APEX 4") != std::string::npos) return L"Apex 4";
    return L"APEX";
}

std::uint64_t fnv1a64(const std::string& text) noexcept {
    std::uint64_t hash = 1469598103934665603ULL;
    for (const unsigned char byte : text) {
        hash ^= byte;
        hash *= 1099511628211ULL;
    }
    return hash;
}

std::string virtualIdentityFor(const asb::HidDeviceInfo& info, bool sameModel) {
    std::string identity = "apex-" + asb::cli::hex16(info.vendorId) + "-" +
                           asb::cli::hex16(info.productId);
    if (!info.serial.empty()) identity += "-" + asb::cli::narrowAscii(info.serial);
    if (sameModel) {
        // Two controllers of the same model share VID/PID and usually expose no
        // HID serial number. Keep their virtual Steam identities distinct with
        // a stable discriminator from the HID instance path so Steam does not
        // reject the second DualSense as a duplicate serial.
        std::string discriminator = asb::cli::narrowAscii(info.path);
        if (!info.serial.empty()) {
            discriminator = asb::cli::narrowAscii(info.serial) + "|" + discriminator;
        }
        char suffix[24]{};
        std::snprintf(suffix, sizeof(suffix), "-%08llX",
                      static_cast<unsigned long long>(fnv1a64(discriminator) & 0xFFFFFFFFULL));
        identity += suffix;
    }
    return identity;
}

void zeroXInputRumble() noexcept {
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
}

std::filesystem::path makeStopFile(int slot) {
    wchar_t tempBuffer[MAX_PATH + 1]{};
    const DWORD length = GetTempPathW(MAX_PATH, tempBuffer);
    std::filesystem::path directory =
        length > 0 && length <= MAX_PATH
            ? std::filesystem::path(std::wstring(tempBuffer, length))
            : std::filesystem::temp_directory_path();
    return directory /
           (L"ApexSenseBridge-dual-" + std::to_wstring(GetCurrentProcessId()) +
            L"-" + std::to_wstring(slot) + L".stop");
}

// Build the child's argv. In two-controller mode the flags that cannot be
// shared safely by two engines (audio endpoints, dock helper, onboard profile
// switching, physical reconnect, trigger log, telemetry, XInput slot) are
// removed. The coordinator's own IPC arguments are always consumed here.
std::vector<std::wstring> buildChildArguments(
    int argc, char** argv, bool twoControllers,
    const std::filesystem::path& stopFile, DWORD parentProcessId, int index) {
    std::vector<std::wstring> result;
    result.push_back(L"bridge-triggers");
    auto addValue = [&](const std::string& value) {
        result.push_back(widenAcp(value));
    };
    bool skipValue = false;
    for (int i = 2; i < argc; ++i) {
        const std::string value = argv[i];
        if (skipValue) {
            skipValue = false;
            continue;
        }
        if (value == "--parallel-child" || value == "--restore" ||
            value == "--no-rumble-mirror") {
            continue;
        }
        if (value == "--stop-file" || value == "--parent-pid" ||
            value == "--session-token" || value == "--session-owner-pid" ||
            value == "--virtual-identity" || value == "--rumble-mirror-name" ||
            value == "--rumble-mirror-slot") {
            skipValue = true;
            continue;
        }
        if (value == "--release-physical-controller" ||
            value == "--defer-physical-controller-stop") {
            continue;
        }
        if (twoControllers) {
            if (value == "--audio-routing" || value == "--microphone-routing" ||
                value == "--dock-profile-sync" || value == "--dock-sync-standby" ||
                value == "--sync-lightbar") {
                continue;
            }
            if (value == "--audio-output" || value == "--audio-gain" ||
                value == "--microphone-device" || value == "--trigger-log" ||
                value == "--telemetry-json" || value == "--apex-profile" ||
                value == "--lightbar-brightness" || value == "--xinput-index" ||
                value == "--reattach-seconds" ||
                value == "--lightbar-game-color" ||
                value == "--lightbar-default-color" ||
                value == "--lightbar-state-file") {
                skipValue = true;
                continue;
            }
        }
        addValue(value);
    }
    if (twoControllers) {
        // A reconnecting controller would need its HidHide targets refreshed;
        // the experimental supervisor does not do that, so stop the pair if a
        // controller is lost instead of leaving it visible after reattach.
        result.push_back(L"--reattach-seconds");
        result.push_back(L"0");
    }
    result.push_back(std::to_wstring(index));
    result.push_back(L"--parallel-child");
    result.push_back(L"--stop-file");
    result.push_back(stopFile.wstring());
    result.push_back(L"--parent-pid");
    result.push_back(std::to_wstring(parentProcessId));
    return result;
}

struct ChildBridge {
    int index = 0;
    std::string label;
    std::wstring model;
    std::filesystem::path stopFile;
    HANDLE process = nullptr;
    HANDLE stdoutRead = nullptr;
    HANDLE stderrRead = nullptr;
    std::thread stdoutThread;
    std::thread stderrThread;
    std::atomic<bool> ready{false};
    DWORD exitCode = STILL_ACTIVE;
    bool exitKnown = false;
    bool finished = false;
};

void pumpChildPipe(HANDLE pipe, std::string label, bool isError,
                   std::atomic<bool>* ready) {
    std::string pending;
    char buffer[4096];
    DWORD read = 0;
    while (ReadFile(pipe, buffer, sizeof(buffer), &read, nullptr) && read > 0) {
        pending.append(buffer, read);
        std::size_t newline = 0;
        while ((newline = pending.find('\n')) != std::string::npos) {
            std::string line = pending.substr(0, newline);
            pending.erase(0, newline + 1);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            {
                std::lock_guard<std::mutex> lock(gOutputMutex);
                std::ostream& stream = isError ? std::cerr : std::cout;
                stream << "[" << label << "] " << line << '\n';
                stream.flush();
            }
            if (ready != nullptr &&
                line.find("Bridge running") != std::string::npos) {
                ready->store(true, std::memory_order_release);
            }
        }
    }
    if (!pending.empty()) {
        std::lock_guard<std::mutex> lock(gOutputMutex);
        std::ostream& stream = isError ? std::cerr : std::cout;
        stream << "[" << label << "] " << pending << '\n';
        stream.flush();
    }
}

bool startChild(ChildBridge& child, const std::wstring& executablePath,
                const std::vector<std::wstring>& arguments,
                std::string& error) {
    error.clear();
    SECURITY_ATTRIBUTES security{};
    security.nLength = sizeof(security);
    security.bInheritHandle = TRUE;
    HANDLE outRead = nullptr;
    HANDLE outWrite = nullptr;
    HANDLE errRead = nullptr;
    HANDLE errWrite = nullptr;
    HANDLE nul = INVALID_HANDLE_VALUE;
    if (!CreatePipe(&outRead, &outWrite, &security, 0) ||
        !CreatePipe(&errRead, &errWrite, &security, 0)) {
        error = "Could not create bridge child output pipes (Windows error " +
                std::to_string(GetLastError()) + ").";
        if (outRead) CloseHandle(outRead);
        if (outWrite) CloseHandle(outWrite);
        if (errRead) CloseHandle(errRead);
        if (errWrite) CloseHandle(errWrite);
        return false;
    }
    SetHandleInformation(outRead, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(errRead, HANDLE_FLAG_INHERIT, 0);
    nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                      &security, OPEN_EXISTING, 0, nullptr);
    if (nul == INVALID_HANDLE_VALUE) {
        error = "Could not open NUL for the bridge child (Windows error " +
                std::to_string(GetLastError()) + ").";
        CloseHandle(outRead);
        CloseHandle(outWrite);
        CloseHandle(errRead);
        CloseHandle(errWrite);
        return false;
    }

    std::wstring commandLine = quoteArgument(executablePath);
    for (const auto& argument : arguments) {
        commandLine += L' ';
        commandLine += quoteArgument(argument);
    }
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;
    startup.hStdInput = nul;
    startup.hStdOutput = outWrite;
    startup.hStdError = errWrite;
    PROCESS_INFORMATION process{};
    const std::wstring workingDirectory =
        std::filesystem::path(executablePath).parent_path().wstring();
    const BOOL created = CreateProcessW(
        executablePath.c_str(), commandLine.data(), nullptr, nullptr, TRUE,
        CREATE_NO_WINDOW, nullptr,
        workingDirectory.empty() ? nullptr : workingDirectory.c_str(),
        &startup, &process);
    const DWORD createError = created ? ERROR_SUCCESS : GetLastError();
    CloseHandle(outWrite);
    CloseHandle(errWrite);
    CloseHandle(nul);
    if (!created) {
        error = "Could not start the bridge child (Windows error " +
                std::to_string(createError) + ").";
        CloseHandle(outRead);
        CloseHandle(errRead);
        return false;
    }
    CloseHandle(process.hThread);
    child.process = process.hProcess;
    child.stdoutRead = outRead;
    child.stderrRead = errRead;
    const std::string label = child.label;
    std::atomic<bool>* ready = &child.ready;
    child.stdoutThread = std::thread(
        [outRead, label, ready]() { pumpChildPipe(outRead, label, false, ready); });
    child.stderrThread = std::thread(
        [errRead, label]() { pumpChildPipe(errRead, label, true, nullptr); });
    return true;
}

bool childHasExited(ChildBridge& child, DWORD& code) {
    if (child.process == nullptr) return true;
    if (WaitForSingleObject(child.process, 0) != WAIT_OBJECT_0) return false;
    if (!child.exitKnown) {
        GetExitCodeProcess(child.process, &child.exitCode);
        child.exitKnown = true;
    }
    code = child.exitCode;
    return true;
}

bool waitForChildReady(ChildBridge& child, std::chrono::seconds timeout,
                       const std::function<bool()>& stopRequested,
                       std::string& error) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline) {
        if (child.ready.load(std::memory_order_acquire)) return true;
        DWORD code = 0;
        if (childHasExited(child, code)) {
            error = "Bridge child [" + child.label +
                    "] exited before it became ready (exit code " +
                    std::to_string(code) + ").";
            return false;
        }
        if (stopRequested()) {
            error = "Dual bridge startup was cancelled by a stop request.";
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
    }
    error = "Timed out waiting for bridge child [" + child.label +
            "] to become ready.";
    return false;
}

void requestChildStop(ChildBridge& child) {
    if (child.stopFile.empty()) return;
    std::ofstream stop(child.stopFile, std::ios::binary | std::ios::trunc);
    if (stop) stop << "stop\n";
}

bool stopAndFinishChildren(const std::vector<std::unique_ptr<ChildBridge>>& children,
                           std::chrono::milliseconds grace,
                           std::string& error) {
    for (auto& entry : children) {
        ChildBridge& child = *entry;
        if (!child.finished && child.process != nullptr) requestChildStop(child);
    }
    const auto deadline = std::chrono::steady_clock::now() + grace;
    while (std::chrono::steady_clock::now() < deadline) {
        bool allExited = true;
        for (auto& entry : children) {
            ChildBridge& child = *entry;
            if (child.finished || child.process == nullptr) continue;
            DWORD code = 0;
            if (!childHasExited(child, code)) allExited = false;
        }
        if (allExited) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    for (auto& entry : children) {
        ChildBridge& child = *entry;
        if (child.finished || child.process == nullptr) continue;
        DWORD code = 0;
        if (!childHasExited(child, code)) {
            TerminateProcess(child.process, 1);
            WaitForSingleObject(child.process, 3000);
            GetExitCodeProcess(child.process, &child.exitCode);
            child.exitKnown = true;
            error = "A bridge child did not stop cooperatively and was terminated.";
        }
    }
    bool ok = true;
    for (auto& entry : children) {
        ChildBridge& child = *entry;
        if (child.finished) continue;
        if (child.stdoutThread.joinable()) child.stdoutThread.join();
        if (child.stderrThread.joinable()) child.stderrThread.join();
        if (child.stdoutRead != nullptr) CloseHandle(child.stdoutRead);
        if (child.stderrRead != nullptr) CloseHandle(child.stderrRead);
        if (child.process != nullptr) CloseHandle(child.process);
        child.stdoutRead = nullptr;
        child.stderrRead = nullptr;
        child.process = nullptr;
        child.finished = true;
        std::error_code ignored;
        std::filesystem::remove(child.stopFile, ignored);
        if (ok && child.exitKnown && child.exitCode != 0 &&
            child.exitCode != STILL_ACTIVE) {
            ok = false;
        }
    }
    return ok;
}

#endif // _WIN32

} // namespace

int commandDualBridge(int argc, char** argv) {
#ifndef _WIN32
    (void)argc;
    (void)argv;
    std::cerr << "Bridge dual mode is only available on Windows.\n";
    return 1;
#else
    g_stopRequested.store(false, std::memory_order_relaxed);

    bool restoreOnly = false;
    for (int i = 2; i < argc; ++i) {
        if (std::string_view(argv[i]) == "--restore") restoreOnly = true;
    }
    if (restoreOnly) {
        std::string restoreError;
        asb::platform::ControllerRecoveryReport singleReport;
        const bool singleOk =
            asb::platform::TemporaryPhysicalControllerIsolation::recoverPending(
                singleReport, restoreError);
        if (!singleReport.notice.empty()) std::cout << singleReport.notice << '\n';
        std::string dualError;
        const bool dualOk =
            asb::platform::TemporaryDualControllerIsolation::recoverPending(dualError);
        if (!singleOk) {
            std::cerr << "Single-controller recovery failed: " << restoreError << '\n';
        }
        if (!dualOk) {
            std::cerr << "Dual-controller recovery failed: " << dualError << '\n';
        }
        if (singleOk && dualOk) {
            std::cout << "Controller visibility restored.\n";
            return 0;
        }
        return 1;
    }

    BridgeCommandOptions options{};
    std::string error;
    if (!parseBridgeOptions(argc, argv, options, error)) {
        std::cerr << error << '\n' << bridgeCommandUsage() << '\n';
        return 1;
    }
    if (options.deviceIndex || options.devicePath) {
        std::cerr << "bridge-dual selects the connected controllers automatically; "
                     "do not pass a device index or path.\n";
        return 1;
    }
    // The Tray passes these for manual sessions; the supervisor handles
    // visibility itself and never reconnects the USB ports of two controllers.

    std::unique_ptr<asb::platform::SessionControl> sessionControl;
    if (options.sessionToken) {
        sessionControl = asb::platform::connectSessionControl(
            *options.sessionToken, options.sessionOwnerProcessId, error);
        if (!sessionControl) {
            std::cerr << "Dual bridge session IPC connection failed: " << error << '\n';
            return 13;
        }
        if (!sessionControl->publish(asb::platform::SessionPhase::Starting, 0,
                                     "Dual bridge initialization started.", error)) {
            std::string ignored;
            (void)sessionControl->signalReady(ignored);
            std::cerr << "Dual bridge session status initialization failed: " << error << '\n';
            return 13;
        }
    }
    const auto publishFailed = [&sessionControl](int exitCode, std::string_view message) {
        if (sessionControl) {
            std::string ignored;
            (void)sessionControl->publish(asb::platform::SessionPhase::Failed,
                                          exitCode, message, ignored);
            (void)sessionControl->signalReady(ignored);
        }
    };

    std::unique_ptr<asb::platform::GlobalSessionStop> globalStop =
        asb::platform::createGlobalSessionStop(error);
    if (!globalStop) {
        const std::string message = "Bridge session ownership failed: " + error;
        std::cerr << message << '\n';
        publishFailed(13, message);
        return 13;
    }
    const auto stopRequested = [&]() {
        return g_stopRequested.load(std::memory_order_relaxed) ||
               globalStop->stopRequested() ||
               (sessionControl && sessionControl->stopRequested());
    };

    // Recover a stale single-controller snapshot first: the dual isolation
    // class below owns a separate marker and does not touch that registry key.
    {
        asb::platform::ControllerRecoveryReport previous;
        std::string recoveryError;
        if (!asb::platform::TemporaryPhysicalControllerIsolation::recoverPending(
                previous, recoveryError)) {
            std::cerr << "Warning: pending controller recovery is incomplete: "
                      << recoveryError << '\n';
        }
        if (!previous.notice.empty()) std::cout << previous.notice << '\n';
    }

    // If only one controller is visible, wait briefly for the second one to
    // finish re-enumerating (power cycle, dongle reconnect) instead of
    // silently falling back to a single bridge while the user expects two.
    std::vector<asb::HidDeviceInfo> candidates;
    {
        const auto deadline =
            std::chrono::steady_clock::now() + std::chrono::seconds(8);
        for (;;) {
            std::string enumerationError;
            auto found = asb::cli::orderedCandidates(enumerationError);
            error = enumerationError;
            const bool ready = found.size() >= 2 || stopRequested();
            candidates = std::move(found);
            if (ready || std::chrono::steady_clock::now() >= deadline) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }
    }
    if (candidates.empty()) {
        const std::string message =
            error.empty() ? "No APEX 4/5/6 controller found for the dual bridge."
                          : "APEX enumeration failed: " + error;
        std::cerr << message << '\n';
        publishFailed(3, message);
        return 3;
    }
    if (stopRequested()) {
        const std::string message =
            "Dual bridge startup was cancelled by a stop request.";
        publishFailed(10, message);
        return 10;
    }
    if (candidates.size() > 2) {
        const std::string message =
            "bridge-dual supports one or two APEX controllers; found " +
            std::to_string(candidates.size()) +
            ". Unplug the extra controllers or use bridge-triggers <index>.";
        std::cerr << message << '\n';
        publishFailed(3, message);
        return 3;
    }
    if (sessionControl) {
        sessionControl->markProgress(asb::platform::SessionProgress::ControllerVerified);
    }

    const bool twoControllers = candidates.size() == 2;
    const bool sameModel = twoControllers &&
        candidates[0].vendorId == candidates[1].vendorId &&
        candidates[0].productId == candidates[1].productId;
    if (sameModel) {
        std::cout << "Two identical APEX models detected; each child uses its own "
                     "HID/vendor trigger input (XInput slot matching is ambiguous "
                     "for identical models).\n";
    }
    std::vector<std::unique_ptr<ChildBridge>> children;
    children.reserve(2);
    std::vector<std::wstring> models;
    models.reserve(2);

    const std::wstring executablePath = currentExecutablePath();
    std::string cleanupError;
    asb::platform::TemporaryDualControllerIsolation isolation;
    asb::core::DualRumbleMirror rumbleMirror;
    std::string rumbleMirrorName;
    if (twoControllers) {
        bool mirrorEnabled = true;
        for (int i = 2; i < argc; ++i) {
            if (std::string_view(argv[i]) == "--no-rumble-mirror") {
                mirrorEnabled = false;
            }
        }
        if (mirrorEnabled) {
            rumbleMirrorName = "Local\\ApexSenseBridgeDualRumble_" +
                               std::to_string(GetCurrentProcessId());
            if (!rumbleMirror.create(rumbleMirrorName)) {
                std::cerr << "Warning: could not create the dual rumble mirror channel; "
                             "continuing without rumble mirroring.\n";
                rumbleMirrorName.clear();
            } else {
                std::cout << "Dual rumble mirroring enabled for two controllers.\n";
            }
        }
    }
    const auto cleanup = [&]() {
        std::string childStopError;
        const bool childrenOk = stopAndFinishChildren(
            children, std::chrono::seconds(10), childStopError);
        zeroXInputRumble();
        rumbleMirror.close();
        std::string restoreError;
        bool restoreOk = true;
        if (isolation.active()) {
            restoreOk = isolation.restore(restoreError);
        }
        cleanupError.clear();
        if (!childStopError.empty()) cleanupError = childStopError;
        if (!restoreOk) {
            if (!cleanupError.empty()) cleanupError += "; ";
            cleanupError += "controller visibility restore failed: " + restoreError;
        }
        return childrenOk && restoreOk;
    };
    const auto failAfterCleanup = [&](int exitCode, const std::string& message) {
        cleanup();
        std::string finalMessage = message;
        if (!cleanupError.empty()) finalMessage += "; " + cleanupError;
        std::cerr << finalMessage << '\n';
        publishFailed(exitCode, finalMessage);
        return exitCode;
    };

    if (executablePath.empty()) {
        return failAfterCleanup(3, "Could not resolve the ApexSenseBridge executable path.");
    }
    if (!isolation.activate(candidates, error, stopRequested)) {
        if (stopRequested()) {
            return failAfterCleanup(10, "Dual bridge startup was cancelled by a stop request.");
        }
        return failAfterCleanup(11, "Dual controller isolation failed: " + error);
    }
    if (sessionControl) {
        sessionControl->markProgress(asb::platform::SessionProgress::IsolationVerified);
    }

    for (std::size_t index = 0; index < candidates.size(); ++index) {
        auto child = std::make_unique<ChildBridge>();
        child->index = static_cast<int>(index);
        child->model = modelName(candidates[index]);
        child->label = "C" + std::to_string(index) + " " + narrowUtf8(child->model);
        child->stopFile = makeStopFile(child->index);
        std::error_code ignored;
        std::filesystem::remove(child->stopFile, ignored);
        auto arguments = buildChildArguments(
            argc, argv, twoControllers, child->stopFile, GetCurrentProcessId(),
            child->index);
        arguments.push_back(L"--virtual-identity");
        arguments.push_back(widenAcp(virtualIdentityFor(candidates[index], sameModel)));
        if (!rumbleMirrorName.empty()) {
            arguments.push_back(L"--rumble-mirror-name");
            arguments.push_back(widenAcp(rumbleMirrorName));
            arguments.push_back(L"--rumble-mirror-slot");
            arguments.push_back(std::to_wstring(index));
        }
        const std::string label = child->label;
        if (!startChild(*child, executablePath, arguments, error)) {
            std::string finalError = "Could not start bridge child [" + label +
                                     "]: " + error;
            return failAfterCleanup(9, finalError);
        }
        children.push_back(std::move(child));
        if (!waitForChildReady(*children.back(), std::chrono::seconds(60),
                               stopRequested, error)) {
            if (stopRequested()) {
                return failAfterCleanup(10, "Dual bridge startup was cancelled by a stop request.");
            }
            return failAfterCleanup(9, error);
        }
        models.push_back(children.back()->model);
        if (index == 0 && sessionControl) {
            sessionControl->markProgress(asb::platform::SessionProgress::VirtualReady);
        }
    }

    std::string combinedModel;
    for (std::size_t i = 0; i < models.size(); ++i) {
        if (i > 0) combinedModel += " + ";
        combinedModel += narrowUtf8(models[i]);
    }
    if (sessionControl) {
        const bool readyPublished = sessionControl->publish(
            asb::platform::SessionPhase::Ready, 0,
            "ASB_READY|" + combinedModel, error);
        if (readyPublished) {
            sessionControl->markProgress(asb::platform::SessionProgress::RuntimeReady);
        }
        if (!readyPublished || !sessionControl->signalReady(error)) {
            return failAfterCleanup(13, "Bridge session ready signal failed: " + error);
        }
    }
    {
        std::lock_guard<std::mutex> lock(gOutputMutex);
        std::cout << "Dual bridge ready: " << combinedModel << " ("
                  << (twoControllers ? "two virtual DualSense controllers"
                                     : "one virtual DualSense controller")
                  << ")." << std::endl;
    }

    bool allExited = false;
    std::string failureMessage;
    int failureCode = 1;
    auto exitObservedAt = std::chrono::steady_clock::time_point{};
    while (!stopRequested()) {
        bool anyExited = false;
        bool anyAlive = false;
        bool allClean = true;
        std::string exitedLabel;
        DWORD exitedCode = 0;
        for (auto& entry : children) {
            ChildBridge& child = *entry;
            DWORD code = 0;
            if (childHasExited(child, code)) {
                anyExited = true;
                if (code != 0) {
                    allClean = false;
                    if (exitedLabel.empty()) {
                        exitedLabel = child.label;
                        exitedCode = code;
                    }
                }
            } else {
                anyAlive = true;
            }
        }
        if (anyExited && !anyAlive) {
            allExited = true;
            if (!allClean) {
                failureMessage = "Bridge child [" + exitedLabel +
                                 "] stopped unexpectedly (exit code " +
                                 std::to_string(exitedCode) + ").";
                failureCode = static_cast<int>(exitedCode);
            }
            break;
        }
        if (anyExited && anyAlive) {
            if (!allClean) {
                failureMessage = "Bridge child [" + exitedLabel +
                                 "] stopped unexpectedly (exit code " +
                                 std::to_string(exitedCode) +
                                 "); stopping the other bridge.";
                failureCode = static_cast<int>(exitedCode);
                break;
            }
            // --seconds lets both children finish on their own. Wait briefly
            // for the sibling, then treat a lone clean exit as a stop.
            if (exitObservedAt.time_since_epoch().count() == 0) {
                exitObservedAt = std::chrono::steady_clock::now();
            }
            if (std::chrono::steady_clock::now() - exitObservedAt >=
                std::chrono::seconds(3)) {
                failureMessage =
                    "Bridge child [" + exitedLabel +
                    "] stopped while the other bridge is still running.";
                failureCode = 1;
                break;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    if (allExited && failureMessage.empty()) {
        // Both children ended on their own, e.g. because of --seconds.
        std::string restoreError;
        const bool cleaned = cleanup();
        if (!cleaned) {
            const std::string message =
                "Dual bridge stopped, but cleanup failed: " + cleanupError;
            std::cerr << message << '\n';
            publishFailed(1, message);
            return 1;
        }
        if (sessionControl) {
            if (!sessionControl->publish(
                    asb::platform::SessionPhase::Stopped, 0,
                    "Dual bridge stopped and controllers restored.", error)) {
                std::cerr << "Dual bridge completion status failed: " << error << '\n';
                return 13;
            }
        }
        std::cout << "Dual bridge stopped.\n";
        return 0;
    }

    if (!failureMessage.empty()) {
        const bool cleaned = cleanup();
        std::string finalMessage = failureMessage;
        if (!cleaned && !cleanupError.empty()) finalMessage += "; " + cleanupError;
        std::cerr << finalMessage << '\n';
        publishFailed(failureCode == 0 ? 1 : failureCode, finalMessage);
        return failureCode == 0 ? 1 : failureCode;
    }

    if (sessionControl) {
        std::string ignored;
        (void)sessionControl->publish(asb::platform::SessionPhase::Stopping, 0,
                                      "Dual bridge cleanup in progress.", ignored);
    }
    const bool cleaned = cleanup();
    if (!cleaned) {
        const std::string message =
            "Dual bridge stopped, but cleanup failed: " + cleanupError;
        std::cerr << message << '\n';
        publishFailed(1, message);
        return 1;
    }
    if (sessionControl &&
        !sessionControl->publish(asb::platform::SessionPhase::Stopped, 0,
                                 "Dual bridge stopped and controllers restored.",
                                 error)) {
        std::cerr << "Dual bridge completion status failed: " << error << '\n';
        return 13;
    }
    {
        std::lock_guard<std::mutex> lock(gOutputMutex);
        std::cout << "Dual bridge stopped; physical controllers restored.\n";
    }
    return 0;
#endif
}

} // namespace asb::cli

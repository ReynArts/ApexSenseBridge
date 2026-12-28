#include "cli/Commands.h"
#include "cli/BridgeOptions.h"
#include "cli/CommandSupport.h"
#include "cli/DualBridgePlan.h"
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

std::string modelName(const asb::flydigi::Apex5Device& device) {
    const auto& identity = device.identity();
    if (identity && identity->isApex4()) return "Apex 4";
    if (identity && identity->isApex5()) return "Apex 5";
    if (identity && identity->isApex6()) return "Apex 6 Pro";
    return "APEX";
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

struct ChildBridge {
    int index = 0;
    std::string label;
    bool reported = false;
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
        if (ok && !child.reported && child.exitKnown && child.exitCode != 0 &&
            child.exitCode != STILL_ACTIVE) {
            ok = false;
        }
    }
    return ok;
}

struct DualController {
    asb::HidDeviceInfo info;
    std::string model;
};

std::vector<DualController> findControllerPair(
    const std::string& preferredPath, const std::function<bool()>& stopRequested) {
    std::string error;
    const auto interfaces = orderedCandidates(error);
    if (interfaces.size() < 2) return {};
    std::vector<DualBridgeCandidate> candidates;
    std::vector<DualController> controllers;
    for (const auto& info : interfaces) {
        DualBridgeCandidate candidate{narrowAscii(info.path), info.containerId, false};
        DualController controller{info, {}};
        for (int attempt = 0; attempt < 2 && !candidate.answers && !stopRequested(); ++attempt) {
            DeviceOpenFailure failure{};
            auto device = openSelectedPath(candidate.path, stopRequested, error, failure);
            if (!device) continue;
            candidate.answers = true;
            controller.model = modelName(*device);
            std::string notice;
            std::string restoreError;
            if (!asb::platform::TemporaryPhysicalControllerIsolation::applyDeferredApexRestore(
                    *device, notice, restoreError)) {
                std::cerr << "Warning: " << restoreError << '\n';
            }
            if (!notice.empty()) std::cout << notice << '\n';
        }
        if (!candidate.answers) {
            std::cout << "APEX interface skipped by the dual bridge: " << error << '\n';
        }
        candidates.push_back(std::move(candidate));
        controllers.push_back(std::move(controller));
    }
    std::vector<DualController> pair;
    for (const auto index : selectDualBridgePair(candidates, preferredPath)) {
        pair.push_back(controllers[index]);
    }
    return pair;
}

int runSingleBridge(char* program, const std::vector<std::string>& options) {
    auto arguments = singleBridgeArguments(options);
    std::vector<char*> argv{program};
    for (auto& argument : arguments) argv.push_back(argument.data());
    const int argc = static_cast<int>(argv.size());
    argv.push_back(nullptr);
    return commandBridgeTriggers(argc, argv.data());
}

#endif

} // namespace

int commandDualBridge(int argc, char** argv) {
#ifndef _WIN32
    (void)argc;
    (void)argv;
    std::cerr << "bridge-dual is only available on Windows.\n";
    return 1;
#else
    g_stopRequested.store(false, std::memory_order_relaxed);
    const std::vector<std::string> bridgeOptions(argv + 2, argv + argc);

    BridgeCommandOptions options{};
    std::string error;
    if (!parseBridgeOptions(argc, argv, options, error)) {
        std::cerr << error << '\n' << bridgeCommandUsage() << '\n';
        return 1;
    }
    if (options.deviceIndex || options.parallelChild) {
        std::cerr << "bridge-dual accepts neither a device index nor --parallel-child.\n";
        return 1;
    }

    if (options.virtualXbox) return runSingleBridge(argv[0], bridgeOptions);

    auto globalStop = asb::platform::createGlobalSessionStop(error);
    if (!globalStop) return runSingleBridge(argv[0], bridgeOptions);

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

    const auto controllers = findControllerPair(options.devicePath.value_or(""), [&] {
        return g_stopRequested.load(std::memory_order_relaxed) || globalStop->stopRequested();
    });
    const bool stoppedEarly =
        g_stopRequested.load(std::memory_order_relaxed) || globalStop->stopRequested();
    if (controllers.empty() && !stoppedEarly) {
        globalStop.reset();
        return runSingleBridge(argv[0], bridgeOptions);
    }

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
    const auto fail = [&](int exitCode, const std::string& message) {
        std::cerr << message << '\n';
        if (sessionControl) {
            std::string ignored;
            (void)sessionControl->publish(asb::platform::SessionPhase::Failed,
                                          exitCode, message, ignored);
            (void)sessionControl->signalReady(ignored);
        }
        return exitCode;
    };
    const auto stopRequested = [&] {
        return g_stopRequested.load(std::memory_order_relaxed) ||
               globalStop->stopRequested() ||
               (sessionControl && sessionControl->stopRequested());
    };
    const std::string cancelled = "Dual bridge startup was cancelled by a stop request.";
    if (controllers.empty() || stopRequested()) return fail(10, cancelled);
    if (sessionControl) {
        sessionControl->markProgress(asb::platform::SessionProgress::ControllerVerified);
    }

    const std::wstring executablePath = currentExecutablePath();
    if (executablePath.empty()) {
        return fail(3, "Could not resolve the ApexSenseBridge executable path.");
    }
    const bool sameModel =
        controllers[0].info.vendorId == controllers[1].info.vendorId &&
        controllers[0].info.productId == controllers[1].info.productId;

    asb::platform::TemporaryPhysicalControllerIsolation isolation;
    std::vector<std::unique_ptr<ChildBridge>> children;
    asb::core::DualRumbleMirror rumbleMirror;
    std::string rumbleMirrorName;
    if (std::find(bridgeOptions.begin(), bridgeOptions.end(), "--no-rumble-mirror") ==
        bridgeOptions.end()) {
        rumbleMirrorName =
            "Local\\ApexSenseBridgeDualRumble_" + std::to_string(GetCurrentProcessId());
        if (!rumbleMirror.create(rumbleMirrorName)) {
            std::cerr << "Warning: could not create the dual rumble mirror channel.\n";
            rumbleMirrorName.clear();
        }
    }

    std::string cleanupError;
    const auto cleanup = [&] {
        std::string childStopError;
        const bool childrenOk = stopAndFinishChildren(
            children, std::chrono::seconds(10), childStopError);
        zeroXInputRumble();
        rumbleMirror.close();
        std::string restoreError;
        const bool restoreOk = !isolation.active() || isolation.restore(restoreError);
        cleanupError = childStopError;
        if (!childrenOk && cleanupError.empty()) {
            cleanupError = "a bridge child reported an error while stopping";
        }
        if (!restoreOk) {
            if (!cleanupError.empty()) cleanupError += "; ";
            cleanupError += "controller visibility restore failed: " + restoreError;
        }
        return childrenOk && restoreOk;
    };
    const auto failAfterCleanup = [&](int exitCode, std::string message) {
        if (!cleanup()) message += "; " + cleanupError;
        return fail(exitCode, message);
    };

    if (!isolation.activate(controllers[0].info, options.sessionToken.value_or(""),
                            std::nullopt, error, stopRequested) ||
        !isolation.refreshTargets(controllers[1].info, error)) {
        if (stopRequested()) return failAfterCleanup(10, cancelled);
        return failAfterCleanup(11, "Dual controller isolation failed: " + error);
    }
    if (sessionControl) {
        sessionControl->markProgress(asb::platform::SessionProgress::IsolationVerified);
    }

    for (std::size_t index = 0; index < controllers.size(); ++index) {
        const auto& controller = controllers[index];
        auto child = std::make_unique<ChildBridge>();
        child->index = static_cast<int>(index);
        child->label = "C" + std::to_string(index + 1) + " " + controller.model;
        child->stopFile = makeStopFile(child->index);
        std::error_code ignored;
        std::filesystem::remove(child->stopFile, ignored);
        std::vector<std::wstring> arguments;
        for (const auto& argument :
             childBridgeArguments(bridgeOptions, narrowAscii(controller.info.path))) {
            arguments.push_back(widenAcp(argument));
        }
        arguments.push_back(L"--stop-file");
        arguments.push_back(child->stopFile.wstring());
        arguments.push_back(L"--parent-pid");
        arguments.push_back(std::to_wstring(GetCurrentProcessId()));
        arguments.push_back(L"--virtual-identity");
        arguments.push_back(widenAcp(virtualIdentityFor(controller.info, sameModel)));
        if (!rumbleMirrorName.empty()) {
            arguments.push_back(L"--rumble-mirror-name");
            arguments.push_back(widenAcp(rumbleMirrorName));
            arguments.push_back(L"--rumble-mirror-slot");
            arguments.push_back(std::to_wstring(index));
        }
        if (!startChild(*child, executablePath, arguments, error)) {
            return failAfterCleanup(9, "Could not start bridge child [" + child->label +
                                           "]: " + error);
        }
        children.push_back(std::move(child));
        if (!waitForChildReady(*children.back(), std::chrono::seconds(60), stopRequested, error)) {
            if (stopRequested()) return failAfterCleanup(10, cancelled);
            return failAfterCleanup(9, error);
        }
        if (index == 0 && sessionControl) {
            sessionControl->markProgress(asb::platform::SessionProgress::VirtualReady);
        }
    }

    const std::string models = controllers[0].model + " + " + controllers[1].model;
    if (sessionControl) {
        if (!sessionControl->publish(asb::platform::SessionPhase::Ready, 0,
                                     "ASB_READY|" + models, error)) {
            return failAfterCleanup(13, "Bridge session ready status failed: " + error);
        }
        sessionControl->markProgress(asb::platform::SessionProgress::RuntimeReady);
        if (!sessionControl->signalReady(error)) {
            return failAfterCleanup(13, "Bridge session ready signal failed: " + error);
        }
    }
    {
        std::lock_guard<std::mutex> lock(gOutputMutex);
        std::cout << "Dual bridge ready: " << models << '.' << std::endl;
    }

    std::size_t running = children.size();
    std::string failureMessage;
    int failureCode = 0;
    while (running > 0 && !stopRequested()) {
        for (std::size_t index = 0; index < children.size(); ++index) {
            auto& child = *children[index];
            DWORD code = 0;
            if (child.reported || !childHasExited(child, code)) continue;
            child.reported = true;
            --running;
            rumbleMirror.clear(static_cast<int>(index));
            std::lock_guard<std::mutex> lock(gOutputMutex);
            std::cout << "Bridge child [" << child.label << "] stopped (exit code " << code
                      << (running > 0 ? "); the other controller stays bridged." : ").")
                      << std::endl;
            if (code != 0) {
                failureCode = static_cast<int>(code);
                failureMessage = "Bridge child [" + child.label +
                                 "] stopped unexpectedly (exit code " + std::to_string(code) + ").";
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    if (running == 0 && failureCode != 0) return failAfterCleanup(failureCode, failureMessage);

    if (sessionControl) {
        std::string ignored;
        (void)sessionControl->publish(asb::platform::SessionPhase::Stopping, 0,
                                      "Dual bridge cleanup in progress.", ignored);
    }
    if (!cleanup()) return fail(1, "Dual bridge stopped, but cleanup failed: " + cleanupError);
    if (sessionControl &&
        !sessionControl->publish(asb::platform::SessionPhase::Stopped, 0,
                                 "Dual bridge stopped and controllers restored.", error)) {
        std::cerr << "Dual bridge completion status failed: " << error << '\n';
        return 13;
    }
    std::cout << "Dual bridge stopped; physical controllers restored.\n";
    return 0;
#endif
}

} // namespace asb::cli

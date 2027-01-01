#include "cli/Commands.h"
#include "cli/CommandSupport.h"

#include "dualsense/LightbarBridge.h"
#include "flydigi/Apex4Protocol.h"
#include "flydigi/Apex5Device.h"
#include "flydigi/Apex5Identity.h"
#include "flydigi/Apex5Protocol.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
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

#ifdef _WIN32

namespace {

constexpr wchar_t kLightbarIdleMutexName[] =
    L"Local\\ApexSenseBridge.LightbarIdle.v1";
constexpr wchar_t kBridgeEngineMutexName[] =
    L"Local\\ApexSenseBridge.BridgeEngine.v1";
constexpr wchar_t kDockProfileSyncMutexName[] =
    L"Local\\ApexSenseBridge.DockProfileSync.v1";
constexpr std::size_t kMaximumGameRules = 128;
constexpr std::uint64_t kMaximumLogBytes = 1024 * 1024;
constexpr int kDefaultPollIntervalMs = 400;

struct LightbarIdleOptions {
    std::filesystem::path stateFile;
    std::filesystem::path stopFile;
    std::uint32_t ownerProcessId = 0;
    int pollIntervalMs = kDefaultPollIntervalMs;
};

struct LightbarIdleGameRule {
    asb::dualsense::LightbarColor color{};
    std::vector<std::string> patterns;
};

struct LightbarIdleState {
    bool defaultEnabled = false;
    std::optional<asb::dualsense::LightbarColor> defaultColor;
    unsigned apex5Brightness = 100;
    unsigned apex6Brightness = 100;
    std::vector<LightbarIdleGameRule> gameRules;
};

struct RunningProcessInfo {
    std::wstring exeName;
    DWORD processId = 0;
    std::optional<std::wstring> fullPath;
};

struct EffectiveColor {
    std::optional<asb::dualsense::LightbarColor> color;
    bool fromGame = false;
    std::string pattern;
    std::string processName;
};

const char* lightbarIdleUsage() noexcept {
    return "Usage: ApexSenseBridge lightbar-idle --state-file PATH "
           "[--owner-pid PID] [--stop-file PATH] [--poll-ms 100..60000]\n";
}

std::string localTimestamp() {
    const std::time_t now = std::chrono::system_clock::to_time_t(
        std::chrono::system_clock::now());
    std::tm local{};
    localtime_s(&local, &now);
    char timestamp[40]{};
    std::strftime(timestamp, sizeof(timestamp), "%Y-%m-%dT%H:%M:%S", &local);
    return timestamp;
}

std::string pathForLog(const std::filesystem::path& path) {
    const auto utf8 = path.u8string();
    return std::string(reinterpret_cast<const char*>(utf8.data()), utf8.size());
}

std::filesystem::path lightbarIdleLogPath() {
    wchar_t localAppData[32768]{};
    const DWORD length =
        GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData, 32768);
    if (length == 0 || length >= 32768) return {};
    return std::filesystem::path(localAppData) / L"ApexSenseBridge" / L"logs" /
           L"lightbar_idle.log";
}

void appendLightbarIdleLog(const std::string& message) {
    try {
        // Mirror to stderr as well; a direct CLI run then shows the same lines
        // and the Tray's captured output keeps diagnostics when the log folder
        // is not writable.
        std::cerr << "lightbar_idle: " << message << '\n';
        const auto logPath = lightbarIdleLogPath();
        if (logPath.empty()) return;
        std::error_code error;
        std::filesystem::create_directories(logPath.parent_path(), error);
        if (error) {
            std::cerr << "lightbar_idle: could not create log directory "
                      << pathForLog(logPath.parent_path()) << " (error "
                      << error.value() << ")\n";
        }
        const auto size = std::filesystem::file_size(logPath, error);
        if (!error && size > kMaximumLogBytes) {
            std::filesystem::resize_file(logPath, 0, error);
        }
        FILE* file = nullptr;
        const errno_t openResult = _wfopen_s(&file, logPath.c_str(), L"a");
        if (openResult != 0 || file == nullptr) {
            if (file != nullptr) std::fclose(file);
            std::cerr << "lightbar_idle: could not open " << pathForLog(logPath)
                      << " (error " << openResult << ")\n";
            return;
        }
        const auto timestamp = localTimestamp();
        std::fprintf(file, "%s %s\n", timestamp.c_str(), message.c_str());
        std::fclose(file);
    } catch (...) {
        // Best-effort diagnostics; never let logging break the helper.
    }
}

std::string_view trimView(std::string_view text) noexcept {
    const auto isSpace = [](char ch) {
        return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
    };
    while (!text.empty() && isSpace(text.front())) text.remove_prefix(1);
    while (!text.empty() && isSpace(text.back())) text.remove_suffix(1);
    return text;
}

int hexNibble(char ch) noexcept {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

std::optional<asb::dualsense::LightbarColor> parseColorText(
    std::string_view text) noexcept {
    text = trimView(text);
    if (text.size() == 7 && text.front() == '#') text.remove_prefix(1);
    if (text.size() != 6) return std::nullopt;
    std::array<int, 6> nibbles{};
    for (std::size_t index = 0; index < nibbles.size(); ++index) {
        nibbles[index] = hexNibble(text[index]);
        if (nibbles[index] < 0) return std::nullopt;
    }
    return asb::dualsense::LightbarColor{
        static_cast<std::uint8_t>((nibbles[0] << 4) | nibbles[1]),
        static_cast<std::uint8_t>((nibbles[2] << 4) | nibbles[3]),
        static_cast<std::uint8_t>((nibbles[4] << 4) | nibbles[5])};
}

std::string formatColor(const asb::dualsense::LightbarColor& color) {
    static constexpr char kHexDigits[] = "0123456789ABCDEF";
    std::string value;
    value.reserve(7);
    value.push_back('#');
    for (const std::uint8_t channel :
         {color.red, color.green, color.blue}) {
        value.push_back(kHexDigits[(channel >> 4) & 0x0F]);
        value.push_back(kHexDigits[channel & 0x0F]);
    }
    return value;
}

std::optional<long> parseSignedValue(std::string_view text) {
    if (text.empty()) return std::nullopt;
    try {
        const std::string storage(text);
        std::size_t consumed = 0;
        const long value = std::stol(storage, &consumed);
        if (consumed != storage.size()) return std::nullopt;
        return value;
    } catch (...) {
        return std::nullopt;
    }
}

// Reads the Tray-written state file. Every line is parsed independently so a
// torn/malformed line cannot invalidate the rest of the state.
LightbarIdleState readLightbarIdleState(const std::filesystem::path& path) {
    LightbarIdleState state;
    if (path.empty()) return state;
    std::error_code error;
    if (!std::filesystem::exists(path, error)) return state;
    std::ifstream input(path, std::ios::binary);
    if (!input) return state;
    const std::string text((std::istreambuf_iterator<char>(input)),
                           std::istreambuf_iterator<char>());
    bool versionUnsupported = false;
    std::size_t position = 0;
    while (position < text.size()) {
        std::size_t lineEnd = text.find('\n', position);
        if (lineEnd == std::string::npos) lineEnd = text.size();
        std::string_view line(text.data() + position, lineEnd - position);
        position = lineEnd + 1;
        line = trimView(line);
        if (line.empty() || line.front() == '#') continue;
        const auto separator = line.find('=');
        if (separator == std::string_view::npos) continue;
        const std::string_view key = trimView(line.substr(0, separator));
        const std::string_view value = trimView(line.substr(separator + 1));
        if (key == "version") {
            if (value != "1") versionUnsupported = true;
        } else if (key == "defaultEnabled") {
            if (value == "1") {
                state.defaultEnabled = true;
            } else if (value == "0") {
                state.defaultEnabled = false;
            }
        } else if (key == "default") {
            if (const auto color = parseColorText(value)) {
                state.defaultColor = *color;
            }
        } else if (key == "apex5Brightness" || key == "apex6Brightness") {
            const auto parsed = parseSignedValue(value);
            if (parsed) {
                const unsigned brightness = static_cast<unsigned>(
                    (std::clamp)(*parsed, 0L, 100L));
                (key == "apex5Brightness" ? state.apex5Brightness
                                          : state.apex6Brightness) = brightness;
            }
        } else if (key == "game") {
            if (state.gameRules.size() >= kMaximumGameRules) continue;
            const auto firstSeparator = value.find('|');
            const std::string_view colorText = trimView(
                firstSeparator == std::string_view::npos
                    ? value
                    : value.substr(0, firstSeparator));
            const auto color = parseColorText(colorText);
            if (!color) continue;
            LightbarIdleGameRule rule;
            rule.color = *color;
            if (firstSeparator != std::string_view::npos) {
                std::size_t patternStart = firstSeparator + 1;
                while (patternStart <= value.size()) {
                    const auto next = value.find('|', patternStart);
                    std::string_view pattern = trimView(value.substr(
                        patternStart,
                        next == std::string_view::npos
                            ? std::string_view::npos
                            : next - patternStart));
                    if (pattern.size() >= 2 && pattern.front() == '"' &&
                        pattern.back() == '"') {
                        pattern = trimView(
                            pattern.substr(1, pattern.size() - 2));
                    }
                    if (!pattern.empty()) {
                        rule.patterns.emplace_back(pattern);
                    }
                    if (next == std::string_view::npos) break;
                    patternStart = next + 1;
                }
            }
            if (!rule.patterns.empty()) {
                state.gameRules.push_back(std::move(rule));
            }
        }
    }
    if (versionUnsupported) return LightbarIdleState{};
    return state;
}

std::wstring wideFromUtf8(std::string_view text) {
    if (text.empty()) return {};
    const int length = MultiByteToWideChar(
        CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0) {
        std::wstring fallback;
        fallback.reserve(text.size());
        for (const char ch : text) {
            fallback.push_back(
                static_cast<wchar_t>(static_cast<unsigned char>(ch)));
        }
        return fallback;
    }
    std::wstring result(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(),
                        static_cast<int>(text.size()), result.data(), length);
    return result;
}

std::string utf8FromWide(std::wstring_view text) {
    if (text.empty()) return {};
    const int length = WideCharToMultiByte(
        CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0,
        nullptr, nullptr);
    if (length <= 0) {
        std::string fallback;
        fallback.reserve(text.size());
        for (const wchar_t ch : text) {
            fallback.push_back(
                ch >= 32 && ch <= 126 ? static_cast<char>(ch) : '?');
        }
        return fallback;
    }
    std::string result(static_cast<std::size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(),
                        static_cast<int>(text.size()), result.data(), length,
                        nullptr, nullptr);
    return result;
}

bool equalsIgnoreCase(std::wstring_view left, std::wstring_view right) {
    if (left.size() != right.size()) return false;
    const auto fold = [](wchar_t ch) {
        return ch >= L'A' && ch <= L'Z' ? static_cast<wchar_t>(ch - L'A' + L'a')
                                        : ch;
    };
    for (std::size_t index = 0; index < left.size(); ++index) {
        if (fold(left[index]) != fold(right[index])) return false;
    }
    return true;
}

bool hasExeExtension(std::wstring_view name) {
    return name.size() >= 4 &&
           equalsIgnoreCase(name.substr(name.size() - 4), L".exe");
}

bool namedMutexExists(const wchar_t* name) {
    HANDLE mutex = OpenMutexW(SYNCHRONIZE, FALSE, name);
    if (mutex != nullptr) {
        CloseHandle(mutex);
        return true;
    }
    // An access-denied mutex still exists (for example an elevated engine).
    return GetLastError() == ERROR_ACCESS_DENIED;
}

std::vector<std::uint32_t> enumerateApexSenseBridgeProcessIds(
    bool& separateDock, std::vector<RunningProcessInfo>* games) {
    std::vector<std::uint32_t> processIds;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return processIds;
    const DWORD self = GetCurrentProcessId();
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    for (BOOL more = Process32FirstW(snapshot, &entry); more;
         more = Process32NextW(snapshot, &entry)) {
        if (!entry.th32ProcessID || entry.th32ProcessID == self) continue;
        if (games && hasExeExtension(entry.szExeFile)) {
            games->push_back({entry.szExeFile, entry.th32ProcessID, std::nullopt});
        }
        if (equalsIgnoreCase(entry.szExeFile, L"ApexSenseBridgeDock.exe")) separateDock = true;
        if (equalsIgnoreCase(entry.szExeFile, L"ApexSenseBridge.exe")) {
            processIds.push_back(
                static_cast<std::uint32_t>(entry.th32ProcessID));
        }
    }
    CloseHandle(snapshot);
    return processIds;
}

enum class PauseReason {
    None,
    BridgeEngine,
    OtherApexProcess,
};

constexpr auto kOtherApexProcessGracePeriod = std::chrono::milliseconds(1500);

// Tray's controller detection spawns a short-lived "ApexSenseBridge.exe list"
// every ~2 seconds. Pausing for every such probe would restore and re-apply
// the idle color constantly, so other ApexSenseBridge.exe work is only treated
// as busy once the same PID has stayed alive for the grace period. Only
// subtract the dock when it is using the single-executable fallback.
class OtherApexProcessTracker {
public:
    void reset() { entries_.clear(); }

    bool persistentOtherProcessRunning(std::vector<RunningProcessInfo>* games) {
        const auto now = std::chrono::steady_clock::now();
        bool separateDock = false;
        const auto current = enumerateApexSenseBridgeProcessIds(separateDock, games);
        std::vector<Entry> next;
        next.reserve(current.size());
        for (const auto processId : current) {
            const auto existing = std::find_if(
                entries_.begin(), entries_.end(),
                [processId](const Entry& entry) {
                    return entry.processId == processId;
                });
            if (existing != entries_.end()) {
                next.push_back(*existing);
            } else {
                next.push_back(Entry{processId, now});
            }
        }
        entries_ = std::move(next);
        int persistent = 0;
        for (const auto& entry : entries_) {
            if (now - entry.firstSeen >= kOtherApexProcessGracePeriod) {
                ++persistent;
            }
        }
        if (persistent > 0 && !separateDock && namedMutexExists(kDockProfileSyncMutexName)) --persistent;
        return persistent > 0;
    }

private:
    struct Entry {
        std::uint32_t processId = 0;
        std::chrono::steady_clock::time_point firstSeen{};
    };
    std::vector<Entry> entries_;
};

PauseReason currentPauseReason(OtherApexProcessTracker& otherProcesses,
                               const std::filesystem::path& stateFile, LightbarIdleState& state,
                               std::vector<RunningProcessInfo>& games) {
    if (namedMutexExists(kBridgeEngineMutexName)) {
        otherProcesses.reset();
        return PauseReason::BridgeEngine;
    }
    state = readLightbarIdleState(stateFile);
    // Reuse one process snapshot for contention and per-game RGB.
    if (otherProcesses.persistentOtherProcessRunning(state.gameRules.empty() ? nullptr : &games)) {
        return PauseReason::OtherApexProcess;
    }
    return PauseReason::None;
}

const char* pauseReasonText(PauseReason reason) {
    switch (reason) {
    case PauseReason::BridgeEngine:
        return "bridge engine is running";
    case PauseReason::OtherApexProcess:
            return "another ApexSenseBridge process is running";
        case PauseReason::None:
            break;
    }
    return "";
}

// Most rules only specify an EXE name. Query the full path only for a
// matching name and a path-specific rule, at most once per snapshot.
std::wstring queryProcessPath(DWORD processId) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId);
    if (!process) return {};
    std::array<wchar_t, 32768> path;
    DWORD length = static_cast<DWORD>(path.size());
    const bool ok = QueryFullProcessImageNameW(process, 0, path.data(), &length) != FALSE;
    CloseHandle(process);
    if (!ok) return {};
    std::replace(path.begin(), path.begin() + length, L'/', L'\\');
    return std::wstring(path.data(), length);
}

const RunningProcessInfo* findProcessForPattern(
    std::string_view patternView,
    std::vector<RunningProcessInfo>& processes) {
    std::string_view pattern = trimView(patternView);
    if (pattern.size() >= 2 && pattern.front() == '"' &&
        pattern.back() == '"') {
        pattern = trimView(pattern.substr(1, pattern.size() - 2));
    }
    if (pattern.empty()) return nullptr;
    std::wstring widePattern = wideFromUtf8(pattern);
    if (widePattern.empty()) return nullptr;
    const bool pathPattern =
        widePattern.find(L'\\') != std::wstring::npos ||
        widePattern.find(L'/') != std::wstring::npos;
    if (pathPattern) {
        std::replace(widePattern.begin(), widePattern.end(), L'/', L'\\');
        const auto file = std::wstring_view(widePattern).substr(widePattern.find_last_of(L'\\') + 1);
        for (auto& process : processes) {
            if (!equalsIgnoreCase(file, process.exeName)) continue;
            if (!process.fullPath) process.fullPath = queryProcessPath(process.processId);
            if (equalsIgnoreCase(widePattern, *process.fullPath)) return &process;
        }
    } else {
        for (const auto& process : processes) {
            if (equalsIgnoreCase(widePattern, process.exeName)) {
                return &process;
            }
        }
    }
    return nullptr;
}

EffectiveColor chooseEffectiveColor(const LightbarIdleState& state,
                                    std::vector<RunningProcessInfo>& processes) {
    EffectiveColor effective;
    if (!state.gameRules.empty()) {
        for (const auto& rule : state.gameRules) {
            for (const auto& pattern : rule.patterns) {
                const RunningProcessInfo* matched =
                    findProcessForPattern(pattern, processes);
                if (matched != nullptr) {
                    effective.color = rule.color;
                    effective.fromGame = true;
                    effective.pattern = pattern;
                    effective.processName = utf8FromWide(matched->exeName);
                    return effective;
                }
            }
        }
    }
    if (state.defaultEnabled && state.defaultColor) {
        effective.color = *state.defaultColor;
    }
    return effective;
}

bool sameColor(const asb::dualsense::LightbarColor& left,
               const asb::dualsense::LightbarColor& right) noexcept {
    return left.red == right.red && left.green == right.green &&
           left.blue == right.blue;
}

std::string effectiveSourceLabel(const EffectiveColor& effective) {
    std::string label = effective.fromGame ? "game|" : "default|";
    label += formatColor(*effective.color);
    if (effective.fromGame) {
        label += "|";
        label += effective.pattern;
    }
    return label;
}

std::string appliedColorMessage(const EffectiveColor& effective,
                                unsigned brightness, std::uint8_t slot,
                                bool apex6) {
    std::string message = effective.fromGame ? "applied game color "
                                             : "applied default color ";
    message += formatColor(*effective.color);
    if (effective.fromGame) {
        message += " pattern=" + effective.pattern;
        if (!effective.processName.empty()) {
            message += " process=" + effective.processName;
        }
    }
    message += " (brightness=" + std::to_string(brightness) +
               "%, slot=" + std::to_string(static_cast<unsigned>(slot)) +
               ", " + (apex6 ? "Apex 6 Pro" : "Apex 5") + ").";
    return message;
}

std::optional<asb::flydigi::Apex5Device> openRgbCapableController(
    std::string& error, const std::function<bool()>& shouldStop) {
    std::string findError;
    const auto candidates = asb::flydigi::Apex5Device::findCandidates(findError);
    if (candidates.empty()) {
        error = findError.empty() ? "no APEX HID candidates were found"
                                  : findError;
        return std::nullopt;
    }
    std::string lastError;
    for (const auto& candidate : candidates) {
        // A plain Apex 4 has no RGB control. Skip it without an identity
        // exchange so an Apex 4-only setup does not disturb the controller.
        if (asb::flydigi::isApex4Product(candidate.vendorId,
                                        candidate.productId)) {
            lastError = "the connected controller is an Apex 4, which has no "
                        "RGB lightbar control";
            continue;
        }
        std::string openError;
        auto device = asb::flydigi::Apex5Device::open(candidate, openError);
        if (!device) {
            lastError = openError;
            continue;
        }
        openError.clear();
        if (!device->verifyIdentity(openError, shouldStop)) {
            lastError = openError;
            device->closeTransport();
            continue;
        }
        const auto& identity = device->identity();
        if (!identity || (!identity->isApex5() && !identity->isApex6())) {
            lastError = "the connected controller is not RGB-capable";
            device->closeTransport();
            continue;
        }
        error.clear();
        return device;
    }
    error = lastError.empty() ? "no verified RGB-capable controller was found"
                              : lastError;
    return std::nullopt;
}

int runLightbarIdleLoop(const LightbarIdleOptions& options) {
    OwnerProcessWatch ownerWatch(options.ownerProcessId);
    const auto stopReason = [&]() -> const char* {
        if (asb::cli::g_stopRequested.load(std::memory_order_relaxed)) {
            return "console stop requested";
        }
        if (!options.stopFile.empty()) {
            std::error_code error;
            if (std::filesystem::exists(options.stopFile, error)) {
                return "stop file present";
            }
        }
        if (ownerWatch.exited()) return "owner process exited";
        return nullptr;
    };
    const auto sleepInterruptibly = [&](int milliseconds,
                                        bool watchExternalPause = true) {
        const auto deadline = std::chrono::steady_clock::now() +
                              std::chrono::milliseconds(milliseconds);
        while (std::chrono::steady_clock::now() < deadline) {
            if (stopReason() != nullptr) return;
            if (watchExternalPause) {
                // Wake early for a bridge instead of waiting for the next poll.
                // Identity probes do not pause the idle helper: the read-only
                // `identify` command succeeds while this helper holds the
                // controller, and restoring/reapplying around every 30 s
                // reverify made the idle light visibly blink off and on.
                if (namedMutexExists(kBridgeEngineMutexName)) return;
            }
            const auto remaining =
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    deadline - std::chrono::steady_clock::now());
            if (remaining.count() <= 0) return;
            std::this_thread::sleep_for(
                (std::min)(remaining, std::chrono::milliseconds(100)));
        }
    };

    appendLightbarIdleLog(
        "helper started (owner_pid=" + std::to_string(options.ownerProcessId) +
        ", state_file=" + pathForLog(options.stateFile) +
        (options.stopFile.empty()
             ? std::string{}
             : ", stop_file=" + pathForLog(options.stopFile)) +
        ", poll_ms=" + std::to_string(options.pollIntervalMs) + ").");

    std::optional<asb::flydigi::Apex5Device> controller;
    std::unique_ptr<asb::dualsense::LightbarBridge> lightbarBridge;
    std::optional<asb::dualsense::LightbarColor> appliedColor;
    std::string appliedLabel;
    std::uint64_t lastDriftRestoreCount = 0;
    std::uint8_t activeBrightness = 100;
    std::uint8_t activeSlot = 0;
    bool activeApex6 = false;
    std::chrono::steady_clock::time_point nextControllerAttempt{};
    std::string lastControllerError;
    bool pausedLogged = false;
    PauseReason pausedReason = PauseReason::None;
    bool noColorLogged = false;
    OtherApexProcessTracker otherProcesses;

    const auto releaseController = [&](const std::string& reason) {
        const bool hadBridge = lightbarBridge != nullptr;
        if (lightbarBridge) {
            const std::string previousError = lightbarBridge->error();
            lightbarBridge->restore();
            if (lightbarBridge->failed() &&
                lightbarBridge->error() != previousError) {
                appendLightbarIdleLog("restore warning: " +
                                      lightbarBridge->error());
            }
            lightbarBridge.reset();
        }
        controller.reset();
        appliedColor.reset();
        appliedLabel.clear();
        lastDriftRestoreCount = 0;
        activeBrightness = 100;
        activeSlot = 0;
        activeApex6 = false;
        if (hadBridge) {
            appendLightbarIdleLog("restored original lighting (" + reason +
                                  ").");
        }
        nextControllerAttempt = {};
    };

    while (true) {
        if (const char* reason = stopReason()) {
            appendLightbarIdleLog(std::string("stopping: ") + reason + ".");
            break;
        }

        LightbarIdleState state;
        std::vector<RunningProcessInfo> games;
        const PauseReason pauseReason =
            currentPauseReason(otherProcesses, options.stateFile, state, games);
        if (pauseReason != PauseReason::None) {
            if (controller || lightbarBridge) releaseController("paused");
            if (!pausedLogged || pausedReason != pauseReason) {
                appendLightbarIdleLog(std::string("paused: ") +
                                      pauseReasonText(pauseReason) + ".");
                pausedLogged = true;
                pausedReason = pauseReason;
            }
            // Already paused: do not wake early on the same bridge mutex/pause
            // file again or this becomes a busy loop.
            sleepInterruptibly(
                (std::min)(options.pollIntervalMs, 250), false);
            continue;
        }
        if (pausedLogged) {
            pausedLogged = false;
            pausedReason = PauseReason::None;
            appendLightbarIdleLog("resumed.");
        }

        const EffectiveColor effective = chooseEffectiveColor(state, games);

        if (!effective.color) {
            if (controller || lightbarBridge) {
                releaseController("no color configured");
            }
            if (!noColorLogged) {
                appendLightbarIdleLog(
                    "no default or matching game color; nothing to apply.");
                noColorLogged = true;
            }
            lastControllerError.clear();
            sleepInterruptibly(options.pollIntervalMs);
            continue;
        }
        noColorLogged = false;

        if (lightbarBridge && lightbarBridge->failed()) {
            const std::string error = lightbarBridge->error();
            appendLightbarIdleLog("RGB write failed: " + error);
            releaseController("write failure");
            nextControllerAttempt =
                std::chrono::steady_clock::now() +
                std::chrono::milliseconds(1000);
            sleepInterruptibly((std::min)(options.pollIntervalMs, 250));
            continue;
        }

        if (lightbarBridge) {
            const unsigned stateBrightness =
                activeApex6 ? state.apex6Brightness : state.apex5Brightness;
            if (static_cast<std::uint8_t>(stateBrightness) !=
                activeBrightness) {
                releaseController("brightness changed");
                sleepInterruptibly(options.pollIntervalMs);
                continue;
            }
            const std::string label = effectiveSourceLabel(effective);
            if (label != appliedLabel) {
                if (!appliedColor ||
                    !sameColor(*appliedColor, *effective.color)) {
                    lightbarBridge->setSolidColor(
                        effective.color->red, effective.color->green,
                        effective.color->blue);
                }
                appliedColor = *effective.color;
                appliedLabel = label;
                appendLightbarIdleLog(appliedColorMessage(
                    effective, activeBrightness, activeSlot, activeApex6));
            }
            const auto driftRestores = lightbarBridge->stats().driftRestores;
            if (driftRestores != lastDriftRestoreCount) {
                lastDriftRestoreCount = driftRestores;
                appendLightbarIdleLog(
                    "re-applied " + appliedLabel +
                    " after an external lighting change.");
            }
            sleepInterruptibly(options.pollIntervalMs);
            continue;
        }

        const auto now = std::chrono::steady_clock::now();
        if (now < nextControllerAttempt) {
            sleepInterruptibly(options.pollIntervalMs);
            continue;
        }
        const auto shouldStop = [&]() { return stopReason() != nullptr; };
        std::string openError;
        auto opened = openRgbCapableController(openError, shouldStop);
        if (!opened) {
            if (openError != lastControllerError) {
                appendLightbarIdleLog(
                    "waiting for a verified RGB-capable controller: " +
                    openError);
                lastControllerError = openError;
            }
            nextControllerAttempt =
                std::chrono::steady_clock::now() +
                std::chrono::milliseconds(1000);
            sleepInterruptibly((std::min)(options.pollIntervalMs, 250));
            continue;
        }
        lastControllerError.clear();
        controller = std::move(*opened);
        const auto& identity = controller->identity();
        const bool apex6 = identity && identity->isApex6();
        std::uint8_t slot = 0;
        if (!apex6) {
            asb::flydigi::ProfileStatus profile{};
            std::string profileError;
            if (controller->readProfileStatus(profile, profileError)) {
                slot = profile.slot;
            } else {
                appendLightbarIdleLog(
                    "could not read active Apex 5 profile slot; using slot 0: " +
                    profileError);
            }
        }
        const unsigned stateBrightness =
            apex6 ? state.apex6Brightness : state.apex5Brightness;
        const std::uint8_t brightness =
            static_cast<std::uint8_t>((std::min)(stateBrightness, 100U));
        auto bridge = std::make_unique<asb::dualsense::LightbarBridge>(
            *controller, slot, brightness, *effective.color, std::nullopt,
            false);
        if (bridge->failed()) {
            appendLightbarIdleLog("could not initialize RGB control: " +
                                  bridge->error());
            bridge.reset();
            controller.reset();
            nextControllerAttempt =
                std::chrono::steady_clock::now() +
                std::chrono::milliseconds(1000);
            sleepInterruptibly((std::min)(options.pollIntervalMs, 250));
            continue;
        }
        lightbarBridge = std::move(bridge);
        activeBrightness = brightness;
        activeSlot = slot;
        activeApex6 = apex6;
        appliedColor = *effective.color;
        appliedLabel = effectiveSourceLabel(effective);
        lastDriftRestoreCount = 0;
        appendLightbarIdleLog(
            appliedColorMessage(effective, activeBrightness, activeSlot,
                                activeApex6));
        sleepInterruptibly(options.pollIntervalMs);
    }

    releaseController("stopping");
    appendLightbarIdleLog("helper stopped.");
    return 0;
}

} // namespace

int commandLightbarIdle(int argc, char** argv) {
    installConsoleHandler();
    LightbarIdleOptions options;
    for (int index = 2; index < argc; ++index) {
        const std::string_view argument = argv[index];
        if (argument == "--help" || argument == "-h") {
            std::cout << lightbarIdleUsage()
                      << "Keeps the Apex 5 / Apex 6 Pro lightbar at a default "
                         "or per-game color when no bridge is active.\n";
            return 0;
        } else if (argument == "--state-file") {
            if (++index >= argc || argv[index][0] == '\0') {
                std::cerr << "--state-file requires a path.\n";
                return 2;
            }
            options.stateFile = argv[index];
        } else if (argument == "--stop-file") {
            if (++index >= argc || argv[index][0] == '\0') {
                std::cerr << "--stop-file requires a path.\n";
                return 2;
            }
            options.stopFile = argv[index];
        } else if (argument == "--owner-pid") {
            if (++index >= argc) {
                std::cerr << "--owner-pid requires a process id.\n";
                return 2;
            }
            try {
                const std::string_view value = argv[index];
                std::size_t consumed = 0;
                if (value.empty() || value.front() == '-') {
                    throw std::out_of_range("owner-pid");
                }
                const unsigned long long parsed =
                    std::stoull(std::string(value), &consumed);
                if (consumed != value.size() || parsed > 0xFFFFFFFFULL) {
                    throw std::out_of_range("owner-pid");
                }
                options.ownerProcessId =
                    static_cast<std::uint32_t>(parsed);
            } catch (...) {
                std::cerr << "--owner-pid requires a process id.\n";
                return 2;
            }
        } else if (argument == "--poll-ms") {
            if (++index >= argc) {
                std::cerr
                    << "--poll-ms expects milliseconds from 100 to 60000.\n";
                return 2;
            }
            try {
                const std::string_view value = argv[index];
                std::size_t consumed = 0;
                const long parsed = std::stol(std::string(value), &consumed);
                if (consumed != value.size() || parsed < 100 ||
                    parsed > 60000) {
                    throw std::out_of_range("poll-ms");
                }
                options.pollIntervalMs = static_cast<int>(parsed);
            } catch (...) {
                std::cerr
                    << "--poll-ms expects milliseconds from 100 to 60000.\n";
                return 2;
            }
        } else {
            std::cerr << "Unknown lightbar-idle option: " << argument << "\n";
            return 2;
        }
    }
    if (options.stateFile.empty()) {
        std::cerr << lightbarIdleUsage()
                  << "--state-file is required.\n";
        return 2;
    }

    HANDLE helperMutex =
        CreateMutexW(nullptr, TRUE, kLightbarIdleMutexName);
    if (helperMutex != nullptr && GetLastError() == ERROR_ALREADY_EXISTS) {
        // Another helper already serves this session.
        CloseHandle(helperMutex);
        return 0;
    }
    const int result = runLightbarIdleLoop(options);
    if (helperMutex != nullptr) {
        ReleaseMutex(helperMutex);
        CloseHandle(helperMutex);
    }
    return result;
}

#else

int commandLightbarIdle(int, char**) {
    std::cerr << "lightbar-idle is supported only on Windows.\n";
    return 1;
}

#endif

} // namespace asb::cli

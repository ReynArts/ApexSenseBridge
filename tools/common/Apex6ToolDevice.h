#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <tlhelp32.h>

#include "flydigi/Apex5Device.h"
#include "flydigi/Apex6Protocol.h"
#include "platform/HidTransport.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace asb::tools {

inline std::atomic<bool> gStop{false};
inline HANDLE gFinished = nullptr;

inline BOOL WINAPI onConsoleEvent(DWORD type) {
    if (type != CTRL_C_EVENT && type != CTRL_BREAK_EVENT && type != CTRL_CLOSE_EVENT) return FALSE;
    gStop.store(true);
    if (type == CTRL_CLOSE_EVENT && gFinished) WaitForSingleObject(gFinished, 4500);
    return TRUE;
}

class ConsoleStop {
public:
    ConsoleStop() {
        gFinished = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        SetConsoleCtrlHandler(onConsoleEvent, TRUE);
    }
    ConsoleStop(const ConsoleStop&) = delete;
    ConsoleStop& operator=(const ConsoleStop&) = delete;
    ~ConsoleStop() {
        if (gFinished) SetEvent(gFinished);
    }
};

inline std::vector<std::uint32_t> processesNamed(const std::wstring& name) {
    std::vector<std::uint32_t> result;
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return result;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    for (BOOL ok = Process32FirstW(snapshot, &entry); ok; ok = Process32NextW(snapshot, &entry)) {
        if (_wcsicmp(entry.szExeFile, name.c_str()) == 0) result.push_back(entry.th32ProcessID);
    }
    CloseHandle(snapshot);
    return result;
}

inline std::wstring runningPadWriter() {
    for (const auto* name : {L"ApexSenseBridge.exe", L"ApexSenseBridgeTray.exe", L"xHaptics Engine.exe",
                             L"XHaptics.exe", L"x-haptic-engine-fusion.exe"}) {
        if (!processesNamed(name).empty()) return name;
    }
    return {};
}

class HardwareLock {
public:
    HardwareLock() = default;
    HardwareLock(const HardwareLock&) = delete;
    HardwareLock& operator=(const HardwareLock&) = delete;
    ~HardwareLock() { release(); }

    void release() noexcept {
        if (held_) RemoveDirectoryW(path_.c_str());
        held_ = false;
    }

    bool acquire(std::string& error) {
        wchar_t buffer[MAX_PATH] = {};
        ExpandEnvironmentStringsW(L"%LOCALAPPDATA%\\Temp\\asb-apex6-hw.lock", buffer, MAX_PATH);
        path_ = buffer;
        if (!CreateDirectoryW(path_.c_str(), nullptr)) {
            error = "the APEX 6 hardware lock already exists: another session is using the pad "
                    "(%LOCALAPPDATA%\\Temp\\asb-apex6-hw.lock)";
            return false;
        }
        held_ = true;
        return true;
    }

private:
    std::wstring path_;
    bool held_ = false;
};

inline std::unique_ptr<flydigi::Apex5Device> openApex6(std::string& error) {
    namespace apex6 = flydigi::apex6;
    const auto candidates = flydigi::Apex5Device::findCandidates(error);
    const HidDeviceInfo* chosen = nullptr;
    for (const auto& candidate : candidates) {
        if (apex6::isProduct(candidate.vendorId, candidate.productId) &&
            candidate.usagePage == apex6::kUsagePage) {
            chosen = &candidate;
            break;
        }
    }
    if (!chosen) {
        error = "no APEX 6 Pro vendor interface found" + (error.empty() ? "" : ": " + error);
        return nullptr;
    }
    flydigi::TransportPtr transport(platform::createHidTransport(*chosen, error));
    if (!transport || !transport->isOpen()) {
        error = "cannot open the APEX 6 Pro: " + error;
        return nullptr;
    }
    auto device = std::make_unique<flydigi::Apex5Device>(std::move(transport));
    if (!device->verifyIdentity(error) || !device->identity() ||
        !device->identity()->supportsRealtimeHaptics()) {
        error = "identity check failed or realtime haptics unsupported: " + error;
        return nullptr;
    }
    return device;
}

} // namespace asb::tools

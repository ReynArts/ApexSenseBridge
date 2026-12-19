#ifdef _WIN32

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <winioctl.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <initguid.h>
#include <devpkey.h>
#include <combaseapi.h>
#include <shellapi.h>
#include <tlhelp32.h>

#include "platform/PhysicalControllerIsolation.h"

#include "flydigi/Apex4Protocol.h"
#include "flydigi/Apex5Device.h"
#include "flydigi/Apex5Protocol.h"
#include "platform/HidHideClassFilters.h"
#include "platform/HidTransport.h"
#include "platform/SessionControl.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cwchar>
#include <cwctype>
#include <filesystem>
#include <functional>
#include <iomanip>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace asb::platform {
namespace {

constexpr wchar_t kHidHideDevice[] = L"\\\\.\\HidHide";
constexpr const wchar_t* kRecoveryKey = detail::kRecoveryRegistryKey.data();
constexpr const wchar_t* kDeferredRestoreKey =
    detail::kDeferredApexRestoreRegistryKey.data();
constexpr const wchar_t* kDualRecoveryKey =
    detail::kDualRecoveryRegistryKey.data();
constexpr DWORD kDeferredRestoreVersion = 1;
constexpr DWORD kDualRecoveryVersion = 1;
constexpr char kDeferredApexNotice[] =
    "The original Apex 5 profile and input settings will be restored "
    "automatically the next time that controller is awake and connected the "
    "same way (same USB cable or same 2.4 GHz receiver).";
constexpr wchar_t kRunOnceKey[] =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\RunOnce";
constexpr wchar_t kRunOnceValue[] =
    L"!ApexSenseBridgeRestoreControllerVisibility";
constexpr DWORD kRecoveryVersion = 3;
constexpr DWORD kPhasePrepared = 0;
constexpr DWORD kPhaseConfigurationMayHaveChanged = 1;
constexpr wchar_t kUninstallKey[] =
    L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall";
constexpr wchar_t kSpaceStationDisplayName[] = L"Flydigi Space Station";
constexpr wchar_t kSpaceStationPublisher[] = L"Flydigi";
constexpr wchar_t kSpaceStationService[] = L"SpaceStationService.exe";
constexpr wchar_t kGenitechVirtualGamepadRoot[] =
    L"ROOT\\GENITECH_VIRTUAL_GAMEPAD_DEVICE\\";
constexpr wchar_t kGenitechVirtualGamepadService[] = L"hidvirtualdriver";

constexpr DWORD kIoctlGetWhitelist =
    static_cast<DWORD>(CTL_CODE(32769, 2048, METHOD_BUFFERED, FILE_READ_DATA));
constexpr DWORD kIoctlSetWhitelist =
    static_cast<DWORD>(CTL_CODE(32769, 2049, METHOD_BUFFERED, FILE_READ_DATA));
constexpr DWORD kIoctlGetBlacklist =
    static_cast<DWORD>(CTL_CODE(32769, 2050, METHOD_BUFFERED, FILE_READ_DATA));
constexpr DWORD kIoctlSetBlacklist =
    static_cast<DWORD>(CTL_CODE(32769, 2051, METHOD_BUFFERED, FILE_READ_DATA));
constexpr DWORD kIoctlGetActive =
    static_cast<DWORD>(CTL_CODE(32769, 2052, METHOD_BUFFERED, FILE_READ_DATA));
constexpr DWORD kIoctlSetActive =
    static_cast<DWORD>(CTL_CODE(32769, 2053, METHOD_BUFFERED, FILE_READ_DATA));
constexpr DWORD kIoctlGetInverse =
    static_cast<DWORD>(CTL_CODE(32769, 2054, METHOD_BUFFERED, FILE_READ_DATA));
constexpr DWORD kIoctlSetInverse =
    static_cast<DWORD>(CTL_CODE(32769, 2055, METHOD_BUFFERED, FILE_READ_DATA));
// USB hub port reconnect: IOCTL_USB_HUB_CYCLE_PORT with
// USB_CYCLE_PORT_PARAMS { ConnectionIndex, StatusReturned }.
constexpr DWORD kIoctlUsbHubCyclePort = 0x00220444;

class ScopedHandle {
public:
    explicit ScopedHandle(HANDLE handle = INVALID_HANDLE_VALUE) noexcept
        : handle_(handle) {}
    ~ScopedHandle() {
        if (valid()) CloseHandle(handle_);
    }
    ScopedHandle(const ScopedHandle&) = delete;
    ScopedHandle& operator=(const ScopedHandle&) = delete;
    [[nodiscard]] bool valid() const noexcept {
        return handle_ != nullptr && handle_ != INVALID_HANDLE_VALUE;
    }
    [[nodiscard]] HANDLE get() const noexcept { return handle_; }
    void reset(HANDLE handle = INVALID_HANDLE_VALUE) noexcept {
        if (valid()) CloseHandle(handle_);
        handle_ = handle;
    }

private:
    HANDLE handle_;
};

class ScopedDeviceInfoSet {
public:
    explicit ScopedDeviceInfoSet(HDEVINFO value) noexcept : value_(value) {}
    ~ScopedDeviceInfoSet() {
        if (value_ != INVALID_HANDLE_VALUE) SetupDiDestroyDeviceInfoList(value_);
    }
    ScopedDeviceInfoSet(const ScopedDeviceInfoSet&) = delete;
    ScopedDeviceInfoSet& operator=(const ScopedDeviceInfoSet&) = delete;
    [[nodiscard]] HDEVINFO get() const noexcept { return value_; }

private:
    HDEVINFO value_;
};

class ScopedRegistryKey {
public:
    explicit ScopedRegistryKey(HKEY value = nullptr) noexcept : value_(value) {}
    ~ScopedRegistryKey() {
        if (value_) RegCloseKey(value_);
    }
    ScopedRegistryKey(const ScopedRegistryKey&) = delete;
    ScopedRegistryKey& operator=(const ScopedRegistryKey&) = delete;
    [[nodiscard]] HKEY get() const noexcept { return value_; }

private:
    HKEY value_;
};

struct RecoverySnapshot {
    DWORD ownerProcessId = 0;
    DWORD phase = kPhasePrepared;
    bool originalActive = false;
    bool originalInverse = false;
    std::vector<std::wstring> originalWhitelist;
    std::vector<std::wstring> originalBlacklist;
    bool profileRestorePending = false;
    bool inputTransportRestorePending = false;
    bool originalControllerData = true;
    bool originalRawData = false;
    DWORD originalProfileSlot = 0;
    std::wstring apexVendorPath;
    std::wstring apexContainerId;
    DWORD apexVendorId = 0;
    DWORD apexProductId = 0;
    DWORD apexUsagePage = 0;
};

// The dual-bridge marker stores only the HidHide configuration it took over.
// APEX onboard profiles and input-transport settings are restored by the
// per-controller bridge children and are deliberately absent here.
struct DualRecoverySnapshot {
    DWORD ownerProcessId = 0;
    DWORD phase = kPhasePrepared;
    bool originalActive = false;
    bool originalInverse = false;
    std::vector<std::wstring> originalWhitelist;
    std::vector<std::wstring> originalBlacklist;
};

using RestoreOutcome = detail::ApexRestoreOutcome;
constexpr int kRestoreAttempts = 3;
constexpr int kDeferredRestoreAttempts = 1;

bool setRecoveryRegistryString(HKEY key, const wchar_t* name,
                               std::wstring_view value,
                               std::string& error);
bool getRecoveryRegistryString(HKEY key, const wchar_t* name,
                               std::wstring& value,
                               std::string& error);

void appendNotice(std::string& notice, std::string_view text) {
    if (!notice.empty()) notice += ' ';
    notice += text;
}

bool matchesApexRestoreTarget(const detail::ApexSettingsRestore& settings,
                              const HidDeviceInfo& candidate) noexcept {
    return detail::matchesApexProfileRecoveryDevice(
        candidate, settings.vendorPath, settings.containerId,
        settings.vendorId, settings.productId, settings.usagePage);
}

detail::ApexSettingsRestore apexSettings(const RecoverySnapshot& snapshot) {
    detail::ApexSettingsRestore settings{};
    settings.vendorPath = snapshot.apexVendorPath;
    settings.containerId = snapshot.apexContainerId;
    settings.vendorId = static_cast<std::uint16_t>(snapshot.apexVendorId);
    settings.productId = static_cast<std::uint16_t>(snapshot.apexProductId);
    settings.usagePage = static_cast<std::uint16_t>(snapshot.apexUsagePage);
    settings.profilePending = snapshot.profileRestorePending;
    settings.profileSlot = static_cast<std::uint8_t>(snapshot.originalProfileSlot);
    settings.inputTransportPending = snapshot.inputTransportRestorePending;
    settings.controllerData = snapshot.originalControllerData;
    settings.rawData = snapshot.originalRawData;
    return settings;
}

std::string windowsError(std::string_view operation, DWORD code) {
    return std::string(operation) + " failed (Windows error " +
           std::to_string(code) + ')';
}

std::wstring upper(std::wstring value) {
    std::transform(value.begin(), value.end(), value.begin(), [](wchar_t character) {
        return static_cast<wchar_t>(std::towupper(character));
    });
    return value;
}

bool startsWithCaseInsensitive(std::wstring_view value,
                               std::wstring_view prefix) noexcept {
    if (value.size() < prefix.size()) return false;
    return _wcsnicmp(value.data(), prefix.data(), prefix.size()) == 0;
}

bool equalsCaseInsensitive(std::wstring_view left,
                           std::wstring_view right) noexcept {
    return left.size() == right.size() &&
           _wcsnicmp(left.data(), right.data(), left.size()) == 0;
}

bool hasPrefixBoundary(std::wstring_view value,
                       std::wstring_view prefix) noexcept {
    if (!startsWithCaseInsensitive(value, prefix)) return false;
    if (value.size() == prefix.size()) return true;
    const auto next = value[prefix.size()];
    return std::iswspace(next) || next == L',' || next == L'.';
}

bool containsCaseInsensitive(const std::vector<std::wstring>& values,
                             const std::wstring& wanted) {
    return std::any_of(values.begin(), values.end(), [&wanted](const auto& value) {
        return _wcsicmp(value.c_str(), wanted.c_str()) == 0;
    });
}

std::vector<wchar_t> toMultiString(const std::vector<std::wstring>& values) {
    std::vector<wchar_t> buffer;
    for (const auto& value : values) {
        if (value.empty() || value.find(L'\0') != std::wstring::npos) continue;
        buffer.insert(buffer.end(), value.begin(), value.end());
        buffer.push_back(L'\0');
    }
    buffer.push_back(L'\0');
    return buffer;
}

std::vector<std::wstring> fromMultiString(const wchar_t* data,
                                          std::size_t characters) {
    std::vector<std::wstring> values;
    std::size_t start = 0;
    for (std::size_t index = 0; index < characters; ++index) {
        if (data[index] != L'\0') continue;
        if (index > start) values.emplace_back(data + start, index - start);
        start = index + 1;
    }
    return values;
}

std::vector<std::wstring> runningExecutableNames() {
    std::vector<std::wstring> names;
    ScopedHandle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (!snapshot.valid()) return names;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    for (BOOL more = Process32FirstW(snapshot.get(), &entry); more;
         more = Process32NextW(snapshot.get(), &entry)) {
        names.emplace_back(entry.szExeFile);
    }
    return names;
}

// Sleeps in short slices; false when a stop was requested meanwhile.
bool sleepUnlessStopped(std::chrono::milliseconds duration,
                        const std::function<bool()>& stopRequested) {
    const auto deadline = std::chrono::steady_clock::now() + duration;
    for (auto now = std::chrono::steady_clock::now(); now < deadline;
         now = std::chrono::steady_clock::now()) {
        if (stopRequested && stopRequested()) return false;
        std::this_thread::sleep_for(std::min(
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now),
            std::chrono::milliseconds(25)));
    }
    return !(stopRequested && stopRequested());
}

bool readClassUpperFilters(const wchar_t* classGuid,
                           std::vector<std::wstring>& filters) {
    filters.clear();
    std::wstring subKey = L"SYSTEM\\CurrentControlSet\\Control\\Class\\";
    subKey += classGuid;
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, subKey.c_str(), 0, KEY_READ, &key) != ERROR_SUCCESS) {
        return false;
    }
    DWORD type = 0;
    DWORD bytes = 0;
    const LONG queryResult = RegQueryValueExW(
        key, L"UpperFilters", nullptr, &type, nullptr, &bytes);
    if (queryResult == ERROR_FILE_NOT_FOUND) {
        RegCloseKey(key);
        return true; // Key exists, UpperFilters value is missing.
    }
    if (queryResult != ERROR_SUCCESS || (type != REG_MULTI_SZ && type != REG_SZ) || bytes == 0) {
        RegCloseKey(key);
        return true;
    }
    std::vector<wchar_t> buffer(bytes / sizeof(wchar_t) + 2, L'\0');
    if (RegQueryValueExW(key, L"UpperFilters", nullptr, &type,
                         reinterpret_cast<LPBYTE>(buffer.data()), &bytes) == ERROR_SUCCESS) {
        const wchar_t* p = buffer.data();
        while (*p != L'\0') {
            std::wstring entry(p);
            p += entry.size() + 1;
            filters.push_back(std::move(entry));
            if (type == REG_SZ) break;
        }
    }
    RegCloseKey(key);
    return true;
}

bool verifyHidHideUpperFilters(std::string& error) {
    struct ClassCheck {
        const char* name;
        const wchar_t* guid;
    };
    constexpr ClassCheck kRequiredClasses[] = {
        {"HIDClass", L"{745a17a0-74d3-11d0-b6fe-00a0c90f57da}"},
        {"XnaComposite", L"{d61ca365-5af4-4486-998b-9db4734c6ca3}"},
    };
    std::vector<std::string> missing;
    for (const auto& check : kRequiredClasses) {
        std::vector<std::wstring> filters;
        if (!readClassUpperFilters(check.guid, filters)) {
            continue; // Cannot inspect registry; do not false-positive.
        }
        if (!detail::upperFiltersContainHidHide(filters)) {
            missing.emplace_back(check.name);
        }
    }
    if (!missing.empty()) {
        error = detail::describeMissingHidHideUpperFilters(missing);
        return false;
    }
    return true;
}

bool openHidHide(ScopedHandle& device, std::string& error,
                 std::chrono::milliseconds window =
                     detail::kHidHideRecoveryOpenWindow,
                 const std::function<bool()>& stopRequested = {}) {
    const auto started = std::chrono::steady_clock::now();
    DWORD code = ERROR_SUCCESS;
    for (int failures = 0;;) {
        const HANDLE handle = CreateFileW(
            kHidHideDevice, GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle != INVALID_HANDLE_VALUE) {
            device.reset(handle);
            error.clear();
            return true;
        }

        code = GetLastError();
        const bool transient = code == ERROR_ACCESS_DENIED ||
                               code == ERROR_SHARING_VIOLATION ||
                               code == ERROR_LOCK_VIOLATION;
        if (!transient) break;
        const auto delay = detail::nextHidHideOpenDelay(
            ++failures,
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - started),
            window);
        if (delay.count() == 0) break;
        if (!sleepUnlessStopped(delay, stopRequested)) {
            error = "Stop requested while waiting for the HidHide control device.";
            return false;
        }
    }

    if (code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND) {
        error = "HidHide is not installed or Windows has not been restarted "
                "since its installation.";
    } else if (code == ERROR_ACCESS_DENIED || code == ERROR_SHARING_VIOLATION ||
               code == ERROR_LOCK_VIOLATION) {
        error = detail::describeHidHideControlDenied(
            detail::findHidHideControlClients(runningExecutableNames()));
    } else {
        error = windowsError("Opening the HidHide control device", code);
    }
    return false;
}

bool getBoolean(HANDLE device, DWORD controlCode, bool& value,
                std::string_view label, std::string& error) {
    unsigned char raw = 0;
    DWORD returned = 0;
    if (!DeviceIoControl(device, controlCode, nullptr, 0, &raw, sizeof(raw),
                         &returned, nullptr) || returned != sizeof(raw)) {
        error = windowsError(std::string("Reading HidHide ") + std::string(label),
                             GetLastError());
        return false;
    }
    value = raw != 0;
    return true;
}

bool setBoolean(HANDLE device, DWORD controlCode, bool value,
                std::string_view label, std::string& error) {
    unsigned char raw = value ? 1 : 0;
    DWORD returned = 0;
    if (!DeviceIoControl(device, controlCode, &raw, sizeof(raw), nullptr, 0,
                         &returned, nullptr)) {
        error = windowsError(std::string("Writing HidHide ") + std::string(label),
                             GetLastError());
        return false;
    }
    return true;
}

bool getList(HANDLE device, DWORD controlCode,
             std::vector<std::wstring>& values,
             std::string_view label, std::string& error) {
    DWORD requiredBytes = 0;
    if (!DeviceIoControl(device, controlCode, nullptr, 0, nullptr, 0,
                         &requiredBytes, nullptr)) {
        error = windowsError(std::string("Sizing HidHide ") + std::string(label),
                             GetLastError());
        return false;
    }
    if (requiredBytes == 0 || requiredBytes > 1024 * 1024 ||
        requiredBytes % sizeof(wchar_t) != 0) {
        error = "HidHide returned an invalid " + std::string(label) + " size.";
        return false;
    }
    std::vector<wchar_t> buffer(requiredBytes / sizeof(wchar_t), L'\0');
    DWORD returned = 0;
    if (!DeviceIoControl(device, controlCode, nullptr, 0, buffer.data(),
                         requiredBytes, &returned, nullptr) ||
        returned > requiredBytes || returned % sizeof(wchar_t) != 0) {
        error = windowsError(std::string("Reading HidHide ") + std::string(label),
                             GetLastError());
        return false;
    }
    values = fromMultiString(buffer.data(), returned / sizeof(wchar_t));
    return true;
}

bool setList(HANDLE device, DWORD controlCode,
             const std::vector<std::wstring>& values,
             std::string_view label, std::string& error) {
    const auto buffer = toMultiString(values);
    const auto byteSize = static_cast<DWORD>(buffer.size() * sizeof(wchar_t));
    DWORD returned = 0;
    if (!DeviceIoControl(device, controlCode,
                         const_cast<wchar_t*>(buffer.data()), byteSize,
                         nullptr, 0, &returned, nullptr)) {
        error = windowsError(std::string("Writing HidHide ") + std::string(label),
                             GetLastError());
        return false;
    }
    return true;
}

bool setRegistryDword(HKEY key, const wchar_t* name, DWORD value,
                      std::string& error) {
    const auto status = RegSetValueExW(
        key, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof(value));
    if (status != ERROR_SUCCESS) {
        error = windowsError("Writing the controller recovery marker", status);
        return false;
    }
    return true;
}

bool getRegistryDword(HKEY key, const wchar_t* name, DWORD& value,
                      std::string& error) {
    DWORD type = 0;
    DWORD size = sizeof(value);
    const auto status = RegQueryValueExW(
        key, name, nullptr, &type, reinterpret_cast<BYTE*>(&value), &size);
    if (status != ERROR_SUCCESS || type != REG_DWORD || size != sizeof(value)) {
        error = "The controller recovery marker is incomplete or corrupt.";
        return false;
    }
    return true;
}

bool setRegistryList(HKEY key, const wchar_t* name,
                     const std::vector<std::wstring>& values,
                     std::string& error) {
    const auto buffer = toMultiString(values);
    const auto status = RegSetValueExW(
        key, name, 0, REG_MULTI_SZ,
        reinterpret_cast<const BYTE*>(buffer.data()),
        static_cast<DWORD>(buffer.size() * sizeof(wchar_t)));
    if (status != ERROR_SUCCESS) {
        error = windowsError("Writing the controller recovery lists", status);
        return false;
    }
    return true;
}

bool getRegistryList(HKEY key, const wchar_t* name,
                     std::vector<std::wstring>& values,
                     std::string& error) {
    DWORD type = 0;
    DWORD size = 0;
    auto status = RegQueryValueExW(key, name, nullptr, &type, nullptr, &size);
    if (status != ERROR_SUCCESS || type != REG_MULTI_SZ || size == 0 ||
        size > 1024 * 1024 || size % sizeof(wchar_t) != 0) {
        error = "The controller recovery lists are incomplete or corrupt.";
        return false;
    }
    std::vector<wchar_t> buffer(size / sizeof(wchar_t), L'\0');
    status = RegQueryValueExW(key, name, nullptr, &type,
                              reinterpret_cast<BYTE*>(buffer.data()), &size);
    if (status != ERROR_SUCCESS) {
        error = windowsError("Reading the controller recovery lists", status);
        return false;
    }
    values = fromMultiString(buffer.data(), size / sizeof(wchar_t));
    return true;
}

bool recoveryMarkerExists() {
    HKEY key = nullptr;
    const auto status = RegOpenKeyExW(
        HKEY_CURRENT_USER, kRecoveryKey, 0, KEY_QUERY_VALUE, &key);
    if (status == ERROR_SUCCESS) RegCloseKey(key);
    return status == ERROR_SUCCESS;
}

bool writeRecoverySnapshot(const RecoverySnapshot& snapshot, std::string& error) {
    HKEY rawKey = nullptr;
    DWORD disposition = 0;
    const auto status = RegCreateKeyExW(
        HKEY_CURRENT_USER, kRecoveryKey, 0, nullptr, 0,
        KEY_QUERY_VALUE | KEY_SET_VALUE, nullptr, &rawKey, &disposition);
    if (status != ERROR_SUCCESS) {
        error = windowsError("Creating the controller recovery marker", status);
        return false;
    }
    ScopedRegistryKey key(rawKey);
    if (disposition != REG_CREATED_NEW_KEY) {
        error = "A controller recovery marker already exists.";
        return false;
    }
    if (!setRegistryDword(key.get(), L"OwnerProcessId", snapshot.ownerProcessId, error) ||
        !setRegistryDword(key.get(), L"Phase", snapshot.phase, error) ||
        !setRegistryDword(key.get(), L"OriginalActive", snapshot.originalActive ? 1 : 0, error) ||
        !setRegistryDword(key.get(), L"OriginalInverse", snapshot.originalInverse ? 1 : 0, error) ||
        !setRegistryList(key.get(), L"OriginalWhitelist", snapshot.originalWhitelist, error) ||
        !setRegistryList(key.get(), L"OriginalBlacklist", snapshot.originalBlacklist, error) ||
        !setRegistryDword(key.get(), L"ProfileRestorePending",
                          snapshot.profileRestorePending ? 1 : 0, error) ||
        !setRegistryDword(key.get(), L"OriginalProfileSlot",
                          snapshot.originalProfileSlot, error) ||
        !setRegistryDword(key.get(), L"InputTransportRestorePending",
                          snapshot.inputTransportRestorePending ? 1 : 0, error) ||
        !setRegistryDword(key.get(), L"OriginalControllerData",
                          snapshot.originalControllerData ? 1 : 0, error) ||
        !setRegistryDword(key.get(), L"OriginalRawData",
                          snapshot.originalRawData ? 1 : 0, error) ||
        !setRecoveryRegistryString(key.get(), L"ApexVendorPath",
                                   snapshot.apexVendorPath, error) ||
        !setRecoveryRegistryString(key.get(), L"ApexContainerId",
                                   snapshot.apexContainerId, error) ||
        !setRegistryDword(key.get(), L"ApexVendorId", snapshot.apexVendorId, error) ||
        !setRegistryDword(key.get(), L"ApexProductId", snapshot.apexProductId, error) ||
        !setRegistryDword(key.get(), L"ApexUsagePage", snapshot.apexUsagePage, error) ||
        !setRegistryDword(key.get(), L"Version", kRecoveryVersion, error)) {
        RegDeleteTreeW(HKEY_CURRENT_USER, kRecoveryKey);
        return false;
    }
    return true;
}

bool readRecoverySnapshot(RecoverySnapshot& snapshot, bool& exists,
                          std::string& error) {
    exists = false;
    HKEY rawKey = nullptr;
    const auto status = RegOpenKeyExW(
        HKEY_CURRENT_USER, kRecoveryKey, 0, KEY_QUERY_VALUE, &rawKey);
    if (status == ERROR_FILE_NOT_FOUND) return true;
    if (status != ERROR_SUCCESS) {
        error = windowsError("Opening the controller recovery marker", status);
        return false;
    }
    exists = true;
    ScopedRegistryKey key(rawKey);
    DWORD version = 0;
    DWORD active = 0;
    DWORD inverse = 0;
    if (!getRegistryDword(key.get(), L"Version", version, error) ||
        (version < 1 || version > kRecoveryVersion) ||
        !getRegistryDword(key.get(), L"OwnerProcessId", snapshot.ownerProcessId, error) ||
        !getRegistryDword(key.get(), L"Phase", snapshot.phase, error) ||
        !getRegistryDword(key.get(), L"OriginalActive", active, error) ||
        !getRegistryDword(key.get(), L"OriginalInverse", inverse, error) ||
        !getRegistryList(key.get(), L"OriginalWhitelist", snapshot.originalWhitelist, error) ||
        !getRegistryList(key.get(), L"OriginalBlacklist", snapshot.originalBlacklist, error)) {
        if (error.empty()) error = "The controller recovery marker version is unsupported.";
        return false;
    }
    if (version >= 2) {
        DWORD pending = 0;
        if (!getRegistryDword(key.get(), L"ProfileRestorePending", pending, error) ||
            !getRegistryDword(key.get(), L"OriginalProfileSlot",
                              snapshot.originalProfileSlot, error) ||
            !getRecoveryRegistryString(key.get(), L"ApexVendorPath",
                                       snapshot.apexVendorPath, error) ||
            !getRecoveryRegistryString(key.get(), L"ApexContainerId",
                                       snapshot.apexContainerId, error) ||
            !getRegistryDword(key.get(), L"ApexVendorId", snapshot.apexVendorId, error) ||
            !getRegistryDword(key.get(), L"ApexProductId", snapshot.apexProductId, error) ||
            !getRegistryDword(key.get(), L"ApexUsagePage", snapshot.apexUsagePage, error)) {
            return false;
        }
        if (pending > 1 ||
            (pending != 0 &&
             (snapshot.originalProfileSlot >= flydigi::kProfileSlotCount ||
              snapshot.apexVendorPath.empty() ||
              snapshot.apexVendorId > 0xFFFF ||
              snapshot.apexProductId > 0xFFFF ||
              snapshot.apexUsagePage > 0xFFFF))) {
            error = "The Apex profile recovery marker contains invalid values.";
            return false;
        }
        snapshot.profileRestorePending = pending != 0;
    }
    if (version >= 3) {
        DWORD pending = 0;
        DWORD controllerData = 0;
        DWORD rawData = 0;
        if (!getRegistryDword(key.get(), L"InputTransportRestorePending",
                              pending, error) ||
            !getRegistryDword(key.get(), L"OriginalControllerData",
                              controllerData, error) ||
            !getRegistryDword(key.get(), L"OriginalRawData", rawData, error)) {
            return false;
        }
        if (pending > 1 || controllerData > 1 || rawData > 1 ||
            (pending != 0 &&
             (snapshot.apexVendorPath.empty() ||
              snapshot.apexVendorId > 0xFFFF ||
              snapshot.apexProductId > 0xFFFF ||
              snapshot.apexUsagePage > 0xFFFF))) {
            error = "The Apex input-transport recovery marker contains invalid values.";
            return false;
        }
        snapshot.inputTransportRestorePending = pending != 0;
        snapshot.originalControllerData = controllerData != 0;
        snapshot.originalRawData = rawData != 0;
    }
    if (active > 1 || inverse > 1 ||
        (snapshot.phase != kPhasePrepared &&
         snapshot.phase != kPhaseConfigurationMayHaveChanged)) {
        error = "The controller recovery marker contains invalid values.";
        return false;
    }
    snapshot.originalActive = active != 0;
    snapshot.originalInverse = inverse != 0;
    return true;
}

void clearRecoveryRegistration() noexcept {
    HKEY rawRunOnce = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunOnceKey, 0, KEY_SET_VALUE,
                      &rawRunOnce) == ERROR_SUCCESS) {
        RegDeleteValueW(rawRunOnce, kRunOnceValue);
        RegCloseKey(rawRunOnce);
    }
    RegDeleteTreeW(HKEY_CURRENT_USER, kRecoveryKey);
}

std::wstring moduleFileName(std::string& error) {
    std::vector<wchar_t> buffer(32768, L'\0');
    const auto length = GetModuleFileNameW(
        nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (length == 0 || length >= buffer.size()) {
        error = windowsError("Resolving the ApexSenseBridge executable", GetLastError());
        return {};
    }
    return std::wstring(buffer.data(), length);
}

bool registerRunOnce(const std::wstring& executable, std::string& error) {
    HKEY rawKey = nullptr;
    const auto status = RegCreateKeyExW(
        HKEY_CURRENT_USER, kRunOnceKey, 0, nullptr, 0, KEY_SET_VALUE,
        nullptr, &rawKey, nullptr);
    if (status != ERROR_SUCCESS) {
        error = windowsError("Registering controller recovery at next login", status);
        return false;
    }
    ScopedRegistryKey key(rawKey);
    const std::wstring command =
        L"\"" + executable + L"\" restore-controller-visibility";
    const auto setStatus = RegSetValueExW(
        key.get(), kRunOnceValue, 0, REG_SZ,
        reinterpret_cast<const BYTE*>(command.c_str()),
        static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
    if (setStatus != ERROR_SUCCESS) {
        error = windowsError("Registering controller recovery at next login", setStatus);
        return false;
    }
    return true;
}

bool setRecoveryPhase(DWORD phase, std::string& error) {
    HKEY rawKey = nullptr;
    const auto status = RegOpenKeyExW(
        HKEY_CURRENT_USER, kRecoveryKey, 0, KEY_SET_VALUE, &rawKey);
    if (status != ERROR_SUCCESS) {
        error = windowsError("Updating the controller recovery marker", status);
        return false;
    }
    ScopedRegistryKey key(rawKey);
    return setRegistryDword(key.get(), L"Phase", phase, error);
}

bool setProfileRestorePending(bool pending, std::string& error) {
    HKEY rawKey = nullptr;
    const auto status = RegOpenKeyExW(
        HKEY_CURRENT_USER, kRecoveryKey, 0, KEY_SET_VALUE, &rawKey);
    if (status != ERROR_SUCCESS) {
        error = windowsError("Updating the Apex profile recovery marker", status);
        return false;
    }
    ScopedRegistryKey key(rawKey);
    return setRegistryDword(
        key.get(), L"ProfileRestorePending", pending ? 1 : 0, error);
}

bool armInputTransportRestore(bool originalControllerData,
                              bool originalRawData,
                              std::string& error) {
    HKEY rawKey = nullptr;
    const auto status = RegOpenKeyExW(
        HKEY_CURRENT_USER, kRecoveryKey, 0, KEY_SET_VALUE, &rawKey);
    if (status != ERROR_SUCCESS) {
        error = windowsError("Updating the Apex input-transport recovery marker",
                             status);
        return false;
    }
    ScopedRegistryKey key(rawKey);
    // Commit the pending bit last so recovery never consumes partial values.
    return setRegistryDword(key.get(), L"OriginalControllerData",
                            originalControllerData ? 1 : 0, error) &&
           setRegistryDword(key.get(), L"OriginalRawData",
                            originalRawData ? 1 : 0, error) &&
           setRegistryDword(key.get(), L"InputTransportRestorePending", 1,
                            error);
}

bool setInputTransportRestorePending(bool pending, std::string& error) {
    HKEY rawKey = nullptr;
    const auto status = RegOpenKeyExW(
        HKEY_CURRENT_USER, kRecoveryKey, 0, KEY_SET_VALUE, &rawKey);
    if (status != ERROR_SUCCESS) {
        error = windowsError("Updating the Apex input-transport recovery marker",
                             status);
        return false;
    }
    ScopedRegistryKey key(rawKey);
    return setRegistryDword(key.get(), L"InputTransportRestorePending",
                            pending ? 1 : 0, error);
}

bool writeDeferredApexRestore(const detail::ApexSettingsRestore& settings,
                              std::string& error) {
    HKEY rawKey = nullptr;
    const auto status = RegCreateKeyExW(
        HKEY_CURRENT_USER, kDeferredRestoreKey, 0, nullptr, 0, KEY_SET_VALUE,
        nullptr, &rawKey, nullptr);
    if (status != ERROR_SUCCESS) {
        error = windowsError("Saving the deferred Apex 5 settings", status);
        return false;
    }
    ScopedRegistryKey key(rawKey);
    return setRecoveryRegistryString(key.get(), L"ApexVendorPath",
                                     settings.vendorPath, error) &&
           setRecoveryRegistryString(key.get(), L"ApexContainerId",
                                     settings.containerId, error) &&
           setRegistryDword(key.get(), L"ApexVendorId", settings.vendorId, error) &&
           setRegistryDword(key.get(), L"ApexProductId", settings.productId, error) &&
           setRegistryDword(key.get(), L"ApexUsagePage", settings.usagePage, error) &&
           setRegistryDword(key.get(), L"OriginalProfileSlot",
                            settings.profileSlot, error) &&
           setRegistryDword(key.get(), L"OriginalControllerData",
                            settings.controllerData ? 1 : 0, error) &&
           setRegistryDword(key.get(), L"OriginalRawData",
                            settings.rawData ? 1 : 0, error) &&
           setRegistryDword(key.get(), L"ProfileRestorePending",
                            settings.profilePending ? 1 : 0, error) &&
           setRegistryDword(key.get(), L"InputTransportRestorePending",
                            settings.inputTransportPending ? 1 : 0, error) &&
           setRegistryDword(key.get(), L"Version", kDeferredRestoreVersion, error);
}

bool readDeferredApexRestore(std::optional<detail::ApexSettingsRestore>& deferred,
                             bool& replaceable,
                             std::string& error) {
    deferred.reset();
    replaceable = true;
    HKEY rawKey = nullptr;
    const auto status = RegOpenKeyExW(
        HKEY_CURRENT_USER, kDeferredRestoreKey, 0, KEY_QUERY_VALUE, &rawKey);
    if (status == ERROR_FILE_NOT_FOUND) return true;
    replaceable = false;
    if (status != ERROR_SUCCESS) {
        error = windowsError("Opening the deferred Apex 5 settings", status);
        return false;
    }
    ScopedRegistryKey key(rawKey);
    if (RegQueryValueExW(key.get(), L"Version", nullptr, nullptr, nullptr,
                         nullptr) == ERROR_FILE_NOT_FOUND) {
        replaceable = true;
        error = "The deferred Apex 5 settings record is incomplete.";
        return false;
    }
    detail::ApexSettingsRestore settings{};
    DWORD version = 0;
    DWORD vendorId = 0;
    DWORD productId = 0;
    DWORD usagePage = 0;
    DWORD profileSlot = 0;
    DWORD controllerData = 0;
    DWORD rawData = 0;
    DWORD profilePending = 0;
    DWORD inputTransportPending = 0;
    if (!getRegistryDword(key.get(), L"Version", version, error) ||
        !getRecoveryRegistryString(key.get(), L"ApexVendorPath",
                                   settings.vendorPath, error) ||
        !getRecoveryRegistryString(key.get(), L"ApexContainerId",
                                   settings.containerId, error) ||
        !getRegistryDword(key.get(), L"ApexVendorId", vendorId, error) ||
        !getRegistryDword(key.get(), L"ApexProductId", productId, error) ||
        !getRegistryDword(key.get(), L"ApexUsagePage", usagePage, error) ||
        !getRegistryDword(key.get(), L"OriginalProfileSlot", profileSlot, error) ||
        !getRegistryDword(key.get(), L"OriginalControllerData",
                          controllerData, error) ||
        !getRegistryDword(key.get(), L"OriginalRawData", rawData, error) ||
        !getRegistryDword(key.get(), L"ProfileRestorePending",
                          profilePending, error) ||
        !getRegistryDword(key.get(), L"InputTransportRestorePending",
                          inputTransportPending, error)) {
        return false;
    }
    if (version != kDeferredRestoreVersion || settings.vendorPath.empty() ||
        vendorId > 0xFFFF || productId > 0xFFFF || usagePage > 0xFFFF ||
        controllerData > 1 || rawData > 1 || profilePending > 1 ||
        inputTransportPending > 1 ||
        (profilePending == 0 && inputTransportPending == 0) ||
        (profilePending != 0 && profileSlot >= flydigi::kProfileSlotCount)) {
        error = "The deferred Apex 5 settings record contains invalid values.";
        return false;
    }
    settings.vendorId = static_cast<std::uint16_t>(vendorId);
    settings.productId = static_cast<std::uint16_t>(productId);
    settings.usagePage = static_cast<std::uint16_t>(usagePage);
    settings.profilePending = profilePending != 0;
    settings.profileSlot = static_cast<std::uint8_t>(
        profilePending != 0 ? profileSlot : 0);
    settings.inputTransportPending = inputTransportPending != 0;
    settings.controllerData = controllerData != 0;
    settings.rawData = rawData != 0;
    deferred = std::move(settings);
    replaceable = true;
    return true;
}

std::optional<detail::ApexSettingsRestore> loadDeferredApexRestore(
    std::string& notice, bool& replaceable) {
    std::optional<detail::ApexSettingsRestore> deferred;
    std::string error;
    if (readDeferredApexRestore(deferred, replaceable, error)) return deferred;
    appendNotice(notice, "Skipped an unreadable deferred Apex 5 settings record "
                         "and left it unchanged (" + error + ").");
    return std::nullopt;
}

std::optional<detail::ApexSettingsRestore> loadDeferredApexRestore(
    std::string& notice) {
    bool replaceable = false;
    return loadDeferredApexRestore(notice, replaceable);
}

bool recoveryMarkerOwnedBy(DWORD ownerProcessId) {
    std::optional<std::uint32_t> currentOwner;
    HKEY rawKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRecoveryKey, 0, KEY_QUERY_VALUE,
                      &rawKey) == ERROR_SUCCESS) {
        ScopedRegistryKey key(rawKey);
        DWORD owner = 0;
        std::string ignored;
        if (getRegistryDword(key.get(), L"OwnerProcessId", owner, ignored)) {
            currentOwner = owner;
        }
    }
    return detail::recoveryMarkerUnchanged(currentOwner, ownerProcessId);
}

bool processIsRunning(DWORD processId) noexcept {
    if (processId == 0) return false;
    ScopedHandle process(OpenProcess(SYNCHRONIZE, FALSE, processId));
    if (!process.valid()) {
        return GetLastError() != ERROR_INVALID_PARAMETER;
    }
    return WaitForSingleObject(process.get(), 0) == WAIT_TIMEOUT;
}

bool startWatchdog(const std::wstring& executable, DWORD processId,
                   std::string_view sessionToken,
                   std::string& error) {
    std::wstring command = L"\"" + executable + L"\" hidhide-watchdog " +
                           std::to_wstring(processId);
    if (!sessionToken.empty()) {
        command += L" " + std::wstring(sessionToken.begin(), sessionToken.end());
    }
    std::vector<wchar_t> commandBuffer(command.begin(), command.end());
    commandBuffer.push_back(L'\0');
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(executable.c_str(), commandBuffer.data(), nullptr, nullptr,
                        FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
                        &startup, &process)) {
        error = windowsError("Starting the controller recovery watchdog", GetLastError());
        return false;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}

std::wstring imageNtPath(const std::wstring& executable,
                         std::string& error) {
    if (executable.size() < 3 || executable[1] != L':') {
        error = "HidHide isolation currently requires ApexSenseBridge to run "
                "from a drive-letter path.";
        return {};
    }
    const std::wstring drive = executable.substr(0, 2);
    std::array<wchar_t, 32768> devicePath{};
    if (QueryDosDeviceW(drive.c_str(), devicePath.data(),
                        static_cast<DWORD>(devicePath.size())) == 0) {
        error = windowsError("Converting the bridge path for HidHide", GetLastError());
        return {};
    }
    return std::wstring(devicePath.data()) + executable.substr(2);
}

bool isWebConfigurationBrowser(const std::wstring& name) {
    std::wstring lowered = name;
    std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                   [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
    static constexpr std::wstring_view kNames[] = {
        L"firefox.exe", L"msedge.exe", L"chrome.exe", L"brave.exe",
        L"opera.exe", L"vivaldi.exe", L"chromium.exe", L"librewolf.exe",
        L"waterfox.exe", L"floorp.exe",
    };
    for (const auto candidate : kNames) {
        if (lowered == candidate) return true;
    }
    return false;
}

// Browsers that may serve the Flydigi Space Station web configuration app via
// WebHID. They are added to the temporary HidHide whitelist for the session
// only (and restored afterwards) so the controller stays configurable while
// the bridge hides it from games.
std::vector<std::wstring> webConfigurationBrowserPaths() {
    std::vector<std::wstring> candidates;
    ScopedHandle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (snapshot.valid()) {
        PROCESSENTRY32W entry{};
        entry.dwSize = sizeof(entry);
        for (BOOL more = Process32FirstW(snapshot.get(), &entry); more;
             more = Process32NextW(snapshot.get(), &entry)) {
            if (!isWebConfigurationBrowser(entry.szExeFile)) continue;
            ScopedHandle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,
                                             FALSE, entry.th32ProcessID));
            if (!process.valid()) continue;
            std::array<wchar_t, 32768> path{};
            DWORD length = static_cast<DWORD>(path.size());
            if (QueryFullProcessImageNameW(process.get(), 0, path.data(), &length)) {
                candidates.emplace_back(path.data(), length);
            }
        }
    }
    struct BrowserInstall {
        const wchar_t* base;
        const wchar_t* relative;
    };
    constexpr BrowserInstall kInstalls[] = {
        {L"ProgramFiles", L"\\Mozilla Firefox\\firefox.exe"},
        {L"ProgramFiles(x86)", L"\\Mozilla Firefox\\firefox.exe"},
        {L"ProgramFiles(x86)", L"\\Microsoft\\Edge\\Application\\msedge.exe"},
        {L"ProgramFiles", L"\\Microsoft\\Edge\\Application\\msedge.exe"},
        {L"ProgramFiles", L"\\Google\\Chrome\\Application\\chrome.exe"},
        {L"ProgramFiles(x86)", L"\\Google\\Chrome\\Application\\chrome.exe"},
        {L"LOCALAPPDATA", L"\\Google\\Chrome\\Application\\chrome.exe"},
        {L"ProgramFiles", L"\\BraveSoftware\\Brave-Browser\\Application\\brave.exe"},
        {L"LOCALAPPDATA", L"\\BraveSoftware\\Brave-Browser\\Application\\brave.exe"},
        {L"LOCALAPPDATA", L"\\Programs\\Opera\\opera.exe"},
        {L"ProgramFiles", L"\\Opera\\opera.exe"},
        {L"LOCALAPPDATA", L"\\Yandex\\YandexBrowser\\Application\\browser.exe"},
        {L"ProgramFiles", L"\\Yandex\\YandexBrowser\\Application\\browser.exe"},
        {L"LOCALAPPDATA", L"\\Vivaldi\\Application\\vivaldi.exe"},
        {L"ProgramFiles", L"\\Vivaldi\\Application\\vivaldi.exe"},
        {L"LOCALAPPDATA", L"\\Chromium\\Application\\chrome.exe"},
    };
    for (const auto& install : kInstalls) {
        std::array<wchar_t, 32768> base{};
        const DWORD baseLength = GetEnvironmentVariableW(
            install.base, base.data(), static_cast<DWORD>(base.size()));
        if (baseLength == 0 || baseLength >= base.size()) continue;
        std::wstring candidate(base.data(), baseLength);
        candidate += install.relative;
        std::error_code error;
        if (!std::filesystem::is_regular_file(candidate, error)) continue;
        candidates.push_back(std::move(candidate));
    }
    std::vector<std::wstring> ntPaths;
    for (const auto& candidate : candidates) {
        std::string ignored;
        const auto nt = imageNtPath(candidate, ignored);
        if (nt.empty() || containsCaseInsensitive(ntPaths, nt)) continue;
        ntPaths.push_back(nt);
    }
    return ntPaths;
}

bool readRegistryString(HKEY key, const wchar_t* name,
                        std::wstring& value) {
    DWORD type = 0;
    DWORD bytes = 0;
    auto status = RegQueryValueExW(
        key, name, nullptr, &type, nullptr, &bytes);
    if (status != ERROR_SUCCESS ||
        (type != REG_SZ && type != REG_EXPAND_SZ) ||
        bytes < sizeof(wchar_t) || bytes > 64 * 1024 ||
        bytes % sizeof(wchar_t) != 0) {
        return false;
    }

    std::vector<wchar_t> buffer(bytes / sizeof(wchar_t) + 1, L'\0');
    status = RegQueryValueExW(
        key, name, nullptr, &type,
        reinterpret_cast<BYTE*>(buffer.data()), &bytes);
    if (status != ERROR_SUCCESS) return false;
    value.assign(buffer.data());

    if (type == REG_EXPAND_SZ) {
        const auto required = ExpandEnvironmentStringsW(value.c_str(), nullptr, 0);
        if (required == 0 || required > 32768) return false;
        std::vector<wchar_t> expanded(required, L'\0');
        if (ExpandEnvironmentStringsW(
                value.c_str(), expanded.data(), required) != required) {
            return false;
        }
        value.assign(expanded.data());
    }
    return !value.empty();
}

void appendSpaceStationServicesFromRegistry(
    HKEY hive, REGSAM registryView,
    std::vector<std::wstring>& ntPaths) {
    HKEY rawRoot = nullptr;
    if (RegOpenKeyExW(hive, kUninstallKey, 0,
                      KEY_ENUMERATE_SUB_KEYS | registryView,
                      &rawRoot) != ERROR_SUCCESS) {
        return;
    }
    ScopedRegistryKey root(rawRoot);

    for (DWORD index = 0;; ++index) {
        std::array<wchar_t, 256> subkeyName{};
        DWORD nameLength = static_cast<DWORD>(subkeyName.size());
        const auto enumStatus = RegEnumKeyExW(
            root.get(), index, subkeyName.data(), &nameLength,
            nullptr, nullptr, nullptr, nullptr);
        if (enumStatus == ERROR_NO_MORE_ITEMS) break;
        if (enumStatus != ERROR_SUCCESS) continue;

        HKEY rawEntry = nullptr;
        if (RegOpenKeyExW(root.get(), subkeyName.data(), 0,
                          KEY_QUERY_VALUE | registryView,
                          &rawEntry) != ERROR_SUCCESS) {
            continue;
        }
        ScopedRegistryKey entry(rawEntry);
        std::wstring displayName;
        std::wstring publisher;
        std::wstring installLocation;
        if (!readRegistryString(entry.get(), L"DisplayName", displayName) ||
            !readRegistryString(entry.get(), L"Publisher", publisher) ||
            !detail::matchesFlydigiSpaceStationInstall(
                displayName, publisher) ||
            !readRegistryString(
                entry.get(), L"InstallLocation", installLocation)) {
            continue;
        }

        const auto service =
            (std::filesystem::path(installLocation) /
             kSpaceStationService).wstring();
        const auto attributes = GetFileAttributesW(service.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES ||
            (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            continue;
        }

        std::string ignored;
        const auto ntPath = imageNtPath(service, ignored);
        if (!ntPath.empty() &&
            !containsCaseInsensitive(ntPaths, ntPath)) {
            ntPaths.push_back(ntPath);
        }
    }
}

std::vector<std::wstring> flydigiSpaceStationServiceNtPaths() {
    std::vector<std::wstring> paths;
    // Space Station has shipped as both a machine-wide and per-user install.
    // Query both registry views because its installer architecture has also
    // changed between releases.
    for (const auto view : {KEY_WOW64_64KEY, KEY_WOW64_32KEY}) {
        appendSpaceStationServicesFromRegistry(
            HKEY_LOCAL_MACHINE, view, paths);
        appendSpaceStationServicesFromRegistry(
            HKEY_CURRENT_USER, view, paths);
    }
    return paths;
}

std::wstring deviceInstanceId(HDEVINFO devices, SP_DEVINFO_DATA& info) {
    DWORD required = 0;
    SetupDiGetDeviceInstanceIdW(devices, &info, nullptr, 0, &required);
    if (required == 0) return {};
    std::vector<wchar_t> buffer(required + 1, L'\0');
    if (!SetupDiGetDeviceInstanceIdW(
            devices, &info, buffer.data(), static_cast<DWORD>(buffer.size()), nullptr)) {
        return {};
    }
    return buffer.data();
}

std::wstring deviceNodeInstanceId(DEVINST node) {
    ULONG required = 0;
    if (CM_Get_Device_ID_Size(&required, node, 0) != CR_SUCCESS) return {};
    std::vector<wchar_t> buffer(required + 1, L'\0');
    if (CM_Get_Device_IDW(
            node, buffer.data(), static_cast<ULONG>(buffer.size()), 0) != CR_SUCCESS) {
        return {};
    }
    return buffer.data();
}

std::wstring deviceNodeStringProperty(DEVINST node,
                                      const DEVPROPKEY& key) {
    DEVPROPTYPE type = 0;
    ULONG requiredBytes = 0;
    const auto sizing = CM_Get_DevNode_PropertyW(
        node, &key, &type, nullptr, &requiredBytes, 0);
    if (sizing != CR_BUFFER_SMALL || requiredBytes < sizeof(wchar_t)) return {};

    std::vector<BYTE> buffer(requiredBytes + sizeof(wchar_t), 0);
    if (CM_Get_DevNode_PropertyW(
            node, &key, &type, buffer.data(), &requiredBytes, 0) != CR_SUCCESS ||
        type != DEVPROP_TYPE_STRING) {
        return {};
    }
    return reinterpret_cast<const wchar_t*>(buffer.data());
}

bool deviceNodeStarted(DEVINST node) {
    ULONG status = 0;
    ULONG problem = 0;
    if (CM_Get_DevNode_Status(&status, &problem, node, 0) != CR_SUCCESS) {
        return true;
    }
    return (status & DN_STARTED) != 0;
}

bool flydigiVirtualGamepadPaths(std::vector<std::wstring>& paths,
                                std::string& error) {
    // Register the verified bus root even before Space Station publishes a
    // child proxy for the launched game. HidHide then covers late-created
    // DualSense/XInput children instead of taking a one-time startup snapshot.
    const ScopedDeviceInfoSet devices(SetupDiGetClassDevsW(
        nullptr, nullptr, nullptr, DIGCF_ALLCLASSES | DIGCF_PRESENT));
    if (devices.get() == INVALID_HANDLE_VALUE) {
        error = windowsError(
            "Enumerating Flydigi virtual gamepad roots", GetLastError());
        return false;
    }
    for (DWORD index = 0;; ++index) {
        SP_DEVINFO_DATA info{};
        info.cbSize = sizeof(info);
        if (!SetupDiEnumDeviceInfo(devices.get(), index, &info)) {
            if (GetLastError() != ERROR_NO_MORE_ITEMS) {
                error = windowsError(
                    "Enumerating Flydigi virtual gamepad roots", GetLastError());
                return false;
            }
            break;
        }
        const auto instance = deviceInstanceId(devices.get(), info);
        if (!startsWithCaseInsensitive(
                instance, kGenitechVirtualGamepadRoot)) {
            continue;
        }
        const auto service = deviceNodeStringProperty(
            info.DevInst, DEVPKEY_Device_Service);
        const auto state = detail::classifyFlydigiVirtualGamepadRoot(
            instance, service, deviceNodeStarted(info.DevInst));
        if (state == detail::FlydigiVirtualGamepadRootState::Inactive) continue;
        if (state == detail::FlydigiVirtualGamepadRootState::Unexpected) {
            error = detail::describeUnexpectedFlydigiVirtualGamepadRoot(
                instance, service);
            return false;
        }
        if (!containsCaseInsensitive(paths, instance)) {
            paths.push_back(instance);
        }
    }

    std::string enumerationError;
    const auto hidDevices = enumerateHidDevices(enumerationError);
    if (!enumerationError.empty()) {
        error = "Enumerating HID devices for Flydigi virtual gamepads failed: " +
                enumerationError;
        return false;
    }

    for (const auto& hid : hidDevices) {
        if (hid.usagePage != 0x0001 || hid.usage != 0x0005 ||
            hid.instanceId.empty()) {
            continue;
        }

        DEVINST hidNode = 0;
        if (CM_Locate_DevNodeW(
                &hidNode, const_cast<wchar_t*>(hid.instanceId.c_str()),
                CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS) {
            // The interface can disappear while devices are being enumerated.
            // A vanished interface cannot leak duplicate input into the game.
            continue;
        }

        DEVINST directParent = 0;
        if (CM_Get_Parent(&directParent, hidNode, 0) != CR_SUCCESS) continue;
        const auto parentInstance = deviceNodeInstanceId(directParent);
        if (parentInstance.empty()) continue;

        DEVINST ancestor = directParent;
        bool matched = false;
        std::wstring matchedRoot;
        for (unsigned depth = 0; depth < 8; ++depth) {
            const auto rootInstance = deviceNodeInstanceId(ancestor);
            const auto rootService = deviceNodeStringProperty(
                ancestor, DEVPKEY_Device_Service);
            if (detail::matchesFlydigiVirtualGamepadTopology(
                    hid.instanceId, parentInstance, rootInstance, rootService)) {
                matched = true;
                matchedRoot = rootInstance;
                break;
            }

            // A matching GeniTech root with an unexpected service is an
            // ambiguous third-party topology. Refuse broad hiding rather than
            // guessing which virtual controller owns it.
            if (startsWithCaseInsensitive(
                    rootInstance, kGenitechVirtualGamepadRoot)) {
                error = detail::describeUnexpectedFlydigiVirtualGamepadRoot(
                    rootInstance, rootService);
                return false;
            }

            DEVINST parent = 0;
            if (CM_Get_Parent(&parent, ancestor, 0) != CR_SUCCESS) break;
            ancestor = parent;
        }
        if (!matched) continue;

        if (!containsCaseInsensitive(paths, hid.instanceId)) {
            paths.push_back(hid.instanceId);
        }
        if (!containsCaseInsensitive(paths, parentInstance)) {
            paths.push_back(parentInstance);
        }
        // The GeniTech root represents the virtual gamepad bus itself. Adding
        // it covers XUSB/XInput children that do not publish a standard HID
        // gamepad collection, while the verified root/service pair prevents
        // unrelated physical or virtual buses from being selected.
        if (!matchedRoot.empty() &&
            !containsCaseInsensitive(paths, matchedRoot)) {
            paths.push_back(matchedRoot);
        }
    }
    return true;
}

std::optional<std::wstring> deviceClassGuid(const std::wstring& instanceId) {
    DEVINST node = 0;
    if (CM_Locate_DevNodeW(&node, const_cast<wchar_t*>(instanceId.c_str()),
                           CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS) {
        return std::nullopt;
    }
    GUID guid{};
    DEVPROPTYPE type = 0;
    ULONG size = sizeof(guid);
    if (CM_Get_DevNode_PropertyW(node, &DEVPKEY_Device_ClassGuid, &type,
                                 reinterpret_cast<PBYTE>(&guid), &size, 0) != CR_SUCCESS ||
        type != DEVPROP_TYPE_GUID || size != sizeof(guid)) {
        return std::nullopt;
    }
    std::array<wchar_t, 40> text{};
    const int written = std::swprintf(
        text.data(), text.size(),
        L"{%08lX-%04hX-%04hX-%02X%02X-%02X%02X%02X%02X%02X%02X}",
        guid.Data1, guid.Data2, guid.Data3,
        guid.Data4[0], guid.Data4[1], guid.Data4[2], guid.Data4[3],
        guid.Data4[4], guid.Data4[5], guid.Data4[6], guid.Data4[7]);
    if (written != 38) return std::nullopt;
    return std::wstring(text.data(), static_cast<std::size_t>(written));
}

std::optional<hidhide::UpperFiltersValue> readHidHideClassUpperFilters(
    std::wstring_view classGuid) {
    std::wstring subKey = L"SYSTEM\\CurrentControlSet\\Control\\Class\\";
    subKey += classGuid;
    HKEY rawKey = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, subKey.c_str(), 0,
                      KEY_QUERY_VALUE | KEY_WOW64_64KEY, &rawKey) != ERROR_SUCCESS) {
        return std::nullopt;
    }
    ScopedRegistryKey key(rawKey);
    DWORD type = 0;
    DWORD bytes = 0;
    auto status = RegQueryValueExW(
        key.get(), L"UpperFilters", nullptr, &type, nullptr, &bytes);
    if (status == ERROR_FILE_NOT_FOUND) return hidhide::UpperFiltersValue{};
    if (status != ERROR_SUCCESS || bytes > 64 * 1024) return std::nullopt;

    hidhide::UpperFiltersValue value;
    if (type == REG_SZ) {
        value.kind = hidhide::UpperFiltersKind::String;
    } else if (type == REG_MULTI_SZ) {
        value.kind = hidhide::UpperFiltersKind::MultiString;
    } else {
        value.kind = hidhide::UpperFiltersKind::Unsupported;
        return value;
    }
    std::vector<wchar_t> buffer(bytes / sizeof(wchar_t) + 1, L'\0');
    DWORD capacity = static_cast<DWORD>(buffer.size() * sizeof(wchar_t));
    DWORD queriedType = 0;
    status = RegQueryValueExW(
        key.get(), L"UpperFilters", nullptr, &queriedType,
        reinterpret_cast<BYTE*>(buffer.data()), &capacity);
    if (status != ERROR_SUCCESS || queriedType != type) return std::nullopt;
    value.data.assign(buffer.data(), capacity / sizeof(wchar_t));
    return value;
}

bool verifyHidHideClassFilters(const std::vector<std::wstring>& apexPaths,
                               const std::vector<std::wstring>& proxyPaths,
                               std::string& error) {
    std::vector<std::wstring> classGuids;
    for (const auto* paths : {&apexPaths, &proxyPaths}) {
        for (const auto& path : *paths) {
            if (auto guid = deviceClassGuid(path)) {
                classGuids.push_back(std::move(*guid));
            }
        }
    }
    const auto missing = hidhide::classesMissingHidHide(
        hidhide::filteredClassesOf(classGuids), readHidHideClassUpperFilters);
    if (missing.empty()) return true;
    error = hidhide::describeMissingHidHideFilter(missing);
    return false;
}

bool setRecoveryRegistryString(HKEY key, const wchar_t* name,
                               std::wstring_view value,
                               std::string& error) {
    const wchar_t* data = value.empty() ? L"" : value.data();
    const auto status = RegSetValueExW(
        key, name, 0, REG_SZ,
        reinterpret_cast<const BYTE*>(data),
        static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
    if (status != ERROR_SUCCESS) {
        error = windowsError("Writing the controller recovery marker", status);
        return false;
    }
    return true;
}

bool getRecoveryRegistryString(HKEY key, const wchar_t* name,
                               std::wstring& value,
                               std::string& error) {
    DWORD type = 0;
    DWORD bytes = 0;
    auto status = RegQueryValueExW(key, name, nullptr, &type, nullptr, &bytes);
    if (status != ERROR_SUCCESS || type != REG_SZ ||
        bytes < sizeof(wchar_t) || bytes > 64 * 1024 ||
        bytes % sizeof(wchar_t) != 0) {
        error = "The controller recovery marker is incomplete or corrupt.";
        return false;
    }
    std::vector<wchar_t> buffer(bytes / sizeof(wchar_t) + 1, L'\0');
    status = RegQueryValueExW(
        key, name, nullptr, &type,
        reinterpret_cast<BYTE*>(buffer.data()), &bytes);
    if (status != ERROR_SUCCESS) {
        error = windowsError("Reading the controller recovery marker", status);
        return false;
    }
    value.assign(buffer.data());
    return true;
}

bool deviceContainerId(HDEVINFO devices, SP_DEVINFO_DATA& info, GUID& container) {
    DEVPROPTYPE type = 0;
    DWORD required = 0;
    return SetupDiGetDevicePropertyW(
               devices, &info, &DEVPKEY_Device_ContainerId, &type,
               reinterpret_cast<PBYTE>(&container), sizeof(container),
               &required, 0) != FALSE &&
           type == DEVPROP_TYPE_GUID && required == sizeof(container);
}

bool apexGameDevicePaths(const HidDeviceInfo& apexInterface,
                         std::vector<std::wstring>& paths,
                         std::string& error) {
    const ScopedDeviceInfoSet devices(SetupDiGetClassDevsW(
        nullptr, nullptr, nullptr, DIGCF_ALLCLASSES | DIGCF_PRESENT));
    if (devices.get() == INVALID_HANDLE_VALUE) {
        error = windowsError("Enumerating devices for APEX isolation", GetLastError());
        return false;
    }

    GUID selectedContainer{};
    bool selectedFound = false;
    for (DWORD index = 0;; ++index) {
        SP_DEVINFO_DATA info{};
        info.cbSize = sizeof(info);
        if (!SetupDiEnumDeviceInfo(devices.get(), index, &info)) {
            if (GetLastError() != ERROR_NO_MORE_ITEMS) {
                error = windowsError("Enumerating devices for APEX isolation", GetLastError());
                return false;
            }
            break;
        }
        const auto instance = deviceInstanceId(devices.get(), info);
        if (_wcsicmp(instance.c_str(), apexInterface.instanceId.c_str()) == 0) {
            if (!deviceContainerId(devices.get(), info, selectedContainer)) {
                error = "Windows did not expose a container ID for the selected APEX.";
                return false;
            }
            selectedFound = true;
            break;
        }
    }
    if (!selectedFound) {
        error = "The selected APEX device instance disappeared before isolation.";
        return false;
    }

    std::wostringstream id;
    id << L"VID_" << std::hex << std::uppercase << std::setw(4)
       << std::setfill(L'0') << apexInterface.vendorId << L"&PID_"
       << std::setw(4) << apexInterface.productId;
    const auto expectedId = id.str();
    const bool apex4DInput = flydigi::isApex4Product(
        apexInterface.vendorId, apexInterface.productId);
    bool foundHidGamepad = false;
    bool foundUsbGameInterface = false;
    bool foundHidAuxiliaryInput = !apex4DInput;
    bool foundUsbAuxiliaryInput = !apex4DInput;

    for (DWORD index = 0;; ++index) {
        SP_DEVINFO_DATA info{};
        info.cbSize = sizeof(info);
        if (!SetupDiEnumDeviceInfo(devices.get(), index, &info)) break;
        GUID container{};
        if (!deviceContainerId(devices.get(), info, container) ||
            !IsEqualGUID(container, selectedContainer)) {
            continue;
        }
        const auto instance = deviceInstanceId(devices.get(), info);
        const auto normalized = upper(instance);
        if (normalized.find(expectedId) == std::wstring::npos) continue;
        const bool apex4Gamepad = apex4DInput &&
                                  normalized.find(L"&MI_00") != std::wstring::npos;
        // Hide every physical HID collection in the selected controller's
        // container, not only the DirectInput gamepad. Steam's SDL and other
        // HID enumerators also bind the vendor MI_02/MI_03 collections and the
        // auxiliary MI_01 collections, which would otherwise remain visible as
        // a second physical controller beside the virtual DualSense. The
        // bridge executable is whitelisted in HidHide, so its own vendor
        // input, FORCEADAPT and rumble transports keep working.
        const bool apex4AuxiliaryInput = apex4DInput &&
                                         normalized.find(L"&MI_01") != std::wstring::npos;
        const bool hidApexNode = normalized.starts_with(L"HID\\");
        const bool hidGamepad = normalized.starts_with(L"HID\\") &&
            (apex4DInput
                 ? apex4Gamepad || apex4AuxiliaryInput
                 : normalized.find(L"&IG_") != std::wstring::npos);
        const bool usbGameInterface = normalized.starts_with(L"USB\\") &&
            (normalized.find(L"&MI_00") != std::wstring::npos ||
             apex4AuxiliaryInput);
        if (hidApexNode || usbGameInterface) {
            if (!containsCaseInsensitive(paths, instance)) paths.push_back(instance);
            foundHidGamepad = foundHidGamepad ||
                              (hidGamepad && (!apex4DInput || apex4Gamepad));
            foundUsbGameInterface = foundUsbGameInterface ||
                                    (usbGameInterface &&
                                     (!apex4DInput || apex4Gamepad));
            foundHidAuxiliaryInput = foundHidAuxiliaryInput ||
                                     (hidGamepad && apex4AuxiliaryInput);
            foundUsbAuxiliaryInput = foundUsbAuxiliaryInput ||
                                     (usbGameInterface && apex4AuxiliaryInput);
        }
    }
    if (!foundHidGamepad || !foundUsbGameInterface ||
        !foundHidAuxiliaryInput || !foundUsbAuxiliaryInput) {
        error = apex4DInput
            ? "Could not identify the complete APEX 4 MI_00 gamepad and MI_01 "
              "auxiliary-input HID/USB set; refusing to start with partial isolation."
            : "Could not identify the HID gamepad and USB game interfaces of the "
              "selected APEX; refusing to hide a partial controller group. "
              "Reconnect the controller or its 2.4 GHz dongle and retry; if "
              "Windows shows the Apex XInput device with a problem code or a "
              "pending restart, restart Windows with the bridge off.";
        return false;
    }
    return true;
}

bool isAsciiHexDigit(wchar_t character) noexcept {
    return (character >= L'0' && character <= L'9') ||
           (character >= L'a' && character <= L'f') ||
           (character >= L'A' && character <= L'F');
}

std::wstring normalizedContainerId(std::wstring_view value) {
    std::wstring normalized;
    normalized.reserve(value.size());
    for (const wchar_t character : value) {
        if (isAsciiHexDigit(character)) {
            normalized.push_back(static_cast<wchar_t>(std::towupper(character)));
        }
    }
    return normalized;
}

std::wstring normalizedContainerId(const GUID& container) {
    wchar_t text[40]{};
    if (StringFromGUID2(container, text, 40) == 0) {
        return {};
    }
    return normalizedContainerId(text);
}

bool deviceNodeUint32Property(DEVINST node, const DEVPROPKEY& key, ULONG& value) {
    DEVPROPTYPE type = 0;
    ULONG required = sizeof(value);
    if (CM_Get_DevNode_PropertyW(
            node, &key, &type, reinterpret_cast<PBYTE>(&value), &required, 0) !=
            CR_SUCCESS ||
        type != DEVPROP_TYPE_UINT32 || required != sizeof(value)) {
        return false;
    }
    return true;
}

bool findUsbPortForContainer(const std::wstring& containerId,
                             std::wstring& hubInstanceId,
                             ULONG& port,
                             std::string& error) {
    const auto expectedContainer = normalizedContainerId(containerId);
    if (expectedContainer.size() != 32) {
        error = "The selected physical controller has no valid Windows container ID.";
        return false;
    }
    const ScopedDeviceInfoSet devices(SetupDiGetClassDevsW(
        nullptr, nullptr, nullptr, DIGCF_ALLCLASSES | DIGCF_PRESENT));
    if (devices.get() == INVALID_HANDLE_VALUE) {
        error = windowsError("Enumerating the controller's USB topology", GetLastError());
        return false;
    }
    DEVINST composite = 0;
    for (DWORD index = 0;; ++index) {
        SP_DEVINFO_DATA info{};
        info.cbSize = sizeof(info);
        if (!SetupDiEnumDeviceInfo(devices.get(), index, &info)) {
            if (GetLastError() == ERROR_NO_MORE_ITEMS) break;
            error = windowsError("Enumerating the controller's USB topology", GetLastError());
            return false;
        }
        GUID container{};
        if (!deviceContainerId(devices.get(), info, container) ||
            normalizedContainerId(container) != expectedContainer) {
            continue;
        }
        const auto instance = deviceInstanceId(devices.get(), info);
        if (!startsWithCaseInsensitive(instance, L"USB\\")) continue;
        const auto service = deviceNodeStringProperty(
            info.DevInst, DEVPKEY_Device_Service);
        if (_wcsicmp(service.c_str(), L"usbccgp") == 0) {
            composite = info.DevInst;
            break;
        }
    }
    if (composite == 0) {
        error = "No USB composite device was found for the selected controller.";
        return false;
    }
    DEVINST parent = 0;
    if (CM_Get_Parent(&parent, composite, 0) != CR_SUCCESS) {
        error = "The parent USB hub of the selected controller was not found.";
        return false;
    }
    hubInstanceId = deviceNodeInstanceId(parent);
    if (hubInstanceId.empty()) {
        error = "The parent USB hub of the selected controller has no instance ID.";
        return false;
    }
    const auto parentService =
        deviceNodeStringProperty(parent, DEVPKEY_Device_Service);
    if (upper(parentService).find(L"HUB") == std::wstring::npos) {
        error = "The selected controller is not attached to a USB hub.";
        return false;
    }
    if (!deviceNodeUint32Property(composite, DEVPKEY_Device_Address, port) ||
        port == 0 || port > 32) {
        error = "The selected controller's USB port number could not be read.";
        return false;
    }
    return true;
}

bool usbHubInterfacePath(const std::wstring& hubInstanceId,
                         std::wstring& interfacePath,
                         std::string& error) {
    static const GUID kUsbHubInterfaceGuid = {
        0xf18a0e88, 0xc30c, 0x11d0, {0x88, 0x15, 0x00, 0xa0, 0xc9, 0x06, 0xbe, 0xd8}};
    const ScopedDeviceInfoSet devices(SetupDiGetClassDevsW(
        &kUsbHubInterfaceGuid, nullptr, nullptr,
        DIGCF_PRESENT | DIGCF_DEVICEINTERFACE));
    if (devices.get() == INVALID_HANDLE_VALUE) {
        error = windowsError("Enumerating USB hub interfaces", GetLastError());
        return false;
    }
    for (DWORD index = 0;; ++index) {
        SP_DEVICE_INTERFACE_DATA iface{};
        iface.cbSize = sizeof(iface);
        if (!SetupDiEnumDeviceInterfaces(
                devices.get(), nullptr, &kUsbHubInterfaceGuid, index, &iface)) {
            if (GetLastError() == ERROR_NO_MORE_ITEMS) break;
            error = windowsError("Enumerating USB hub interfaces", GetLastError());
            return false;
        }
        SP_DEVINFO_DATA info{};
        info.cbSize = sizeof(info);
        DWORD required = 0;
        (void)SetupDiGetDeviceInterfaceDetailW(
            devices.get(), &iface, nullptr, 0, &required, &info);
        if (required == 0) continue;
        std::vector<BYTE> buffer(required, 0);
        auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(
            buffer.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!SetupDiGetDeviceInterfaceDetailW(
                devices.get(), &iface, detail, required, &required, &info)) {
            continue;
        }
        const auto instance = deviceInstanceId(devices.get(), info);
        if (_wcsicmp(instance.c_str(), hubInstanceId.c_str()) == 0) {
            interfacePath = detail->DevicePath;
            return true;
        }
    }
    error = "The controller's USB hub interface was not found.";
    return false;
}

bool cycleUsbPortForContainer(const std::wstring& containerId,
                              std::string& error) {
    std::wstring hubInstanceId;
    ULONG port = 0;
    if (!findUsbPortForContainer(
            containerId, hubInstanceId, port, error)) {
        return false;
    }
    std::wstring hubPath;
    if (!usbHubInterfacePath(hubInstanceId, hubPath, error)) return false;
    ScopedHandle hub(CreateFileW(
        hubPath.c_str(), GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr));
    if (!hub.valid()) {
        error = windowsError(
            "Opening the USB hub for the controller reconnect", GetLastError());
        return false;
    }
    struct UsbCyclePortParams {
        ULONG ConnectionIndex;
        ULONG StatusReturned;
    } parameters{port, 0};
    DWORD bytesReturned = 0;
    if (!DeviceIoControl(
            hub.get(), kIoctlUsbHubCyclePort, &parameters, sizeof(parameters),
            &parameters, sizeof(parameters), &bytesReturned, nullptr)) {
        error = windowsError(
            "Reconnecting the physical controller USB port", GetLastError());
        return false;
    }
    return true;
}

bool restartDeviceNodeByInstanceId(const std::wstring& instanceId,
                                   std::string& error) {
    const ScopedDeviceInfoSet devices(SetupDiGetClassDevsW(
        nullptr, nullptr, nullptr, DIGCF_ALLCLASSES | DIGCF_PRESENT));
    if (devices.get() == INVALID_HANDLE_VALUE) {
        error = windowsError("Enumerating devices for the controller restart",
                             GetLastError());
        return false;
    }
    for (DWORD index = 0;; ++index) {
        SP_DEVINFO_DATA info{};
        info.cbSize = sizeof(info);
        if (!SetupDiEnumDeviceInfo(devices.get(), index, &info)) {
            if (GetLastError() == ERROR_NO_MORE_ITEMS) break;
            error = windowsError("Enumerating devices for the controller restart",
                                 GetLastError());
            return false;
        }
        const auto current = deviceInstanceId(devices.get(), info);
        if (_wcsicmp(current.c_str(), instanceId.c_str()) != 0) continue;

        SP_PROPCHANGE_PARAMS parameters{};
        parameters.ClassInstallHeader.cbSize = sizeof(SP_CLASSINSTALL_HEADER);
        parameters.ClassInstallHeader.InstallFunction = DIF_PROPERTYCHANGE;
        parameters.StateChange = DICS_PROPCHANGE;
        parameters.Scope = DICS_FLAG_GLOBAL;
        if (!SetupDiSetClassInstallParamsW(
                devices.get(), &info, &parameters.ClassInstallHeader,
                sizeof(parameters))) {
            error = windowsError("Preparing a physical controller node restart",
                                 GetLastError());
            return false;
        }
        if (!SetupDiCallClassInstaller(DIF_PROPERTYCHANGE, devices.get(), &info)) {
            error = windowsError("Restarting a physical controller node",
                                 GetLastError());
            return false;
        }
        return true;
    }
    error = "A physical controller node disappeared before it could be restarted.";
    return false;
}

bool physicalControllerReleaseTargets(const std::wstring& containerId,
                                      std::vector<std::wstring>& targets,
                                      std::string& error) {
    const auto expectedContainer = normalizedContainerId(containerId);
    if (expectedContainer.size() != 32) {
        error = "The selected physical controller has no valid Windows container ID.";
        return false;
    }
    struct Target {
        std::wstring instanceId;
        int rank = 0;
    };
    std::vector<Target> found;
    const ScopedDeviceInfoSet devices(SetupDiGetClassDevsW(
        nullptr, nullptr, nullptr, DIGCF_ALLCLASSES | DIGCF_PRESENT));
    if (devices.get() == INVALID_HANDLE_VALUE) {
        error = windowsError("Enumerating physical controller nodes", GetLastError());
        return false;
    }
    for (DWORD index = 0;; ++index) {
        SP_DEVINFO_DATA info{};
        info.cbSize = sizeof(info);
        if (!SetupDiEnumDeviceInfo(devices.get(), index, &info)) {
            if (GetLastError() == ERROR_NO_MORE_ITEMS) break;
            error = windowsError("Enumerating physical controller nodes",
                                 GetLastError());
            return false;
        }
        GUID container{};
        if (!deviceContainerId(devices.get(), info, container) ||
            normalizedContainerId(container) != expectedContainer) {
            continue;
        }
        const auto instance = deviceInstanceId(devices.get(), info);
        if (instance.empty()) continue;
        const auto normalized = upper(instance);
        int rank = -1;
        if (normalized.starts_with(L"HID\\")) {
            if (normalized.find(L"&IG_") != std::wstring::npos) {
                rank = 0;
            } else if (normalized.find(L"&MI_02") != std::wstring::npos) {
                rank = 2;
            } else if (normalized.find(L"&MI_03") != std::wstring::npos) {
                rank = 3;
            } else {
                rank = 4;
            }
        } else if (normalized.starts_with(L"USB\\")) {
            const auto service = deviceNodeStringProperty(
                info.DevInst, DEVPKEY_Device_Service);
            if (_wcsicmp(service.c_str(), L"xusb22") == 0) {
                rank = 1;
            }
        }
        if (rank < 0) continue;
        const bool duplicate = std::any_of(
            found.begin(), found.end(), [&instance](const Target& target) {
                return _wcsicmp(target.instanceId.c_str(), instance.c_str()) == 0;
            });
        if (!duplicate) found.push_back(Target{instance, rank});
    }
    std::sort(found.begin(), found.end(), [](const Target& left, const Target& right) {
        if (left.rank != right.rank) return left.rank < right.rank;
        return _wcsicmp(left.instanceId.c_str(), right.instanceId.c_str()) < 0;
    });
    targets.clear();
    for (const auto& target : found) targets.push_back(target.instanceId);
    if (targets.empty()) {
        error = "No physical APEX HID or XInput nodes were found for the selected controller.";
        return false;
    }
    return true;
}

detail::ApexRestoreTarget selectRecoveryCandidate(
    const detail::ApexSettingsRestore& settings,
    HidDeviceInfo& selected,
    std::string_view purpose,
    std::string& error) {
    std::string enumerationError;
    const auto candidates = flydigi::Apex5Device::findCandidates(enumerationError);
    const auto target = detail::locateApexRestoreTarget(
        settings, candidates, !enumerationError.empty());
    if (target == detail::ApexRestoreTarget::Absent) {
        error = "The saved Apex 5 " + std::string(purpose) +
                " interface is unavailable; "
                "wake the controller and retry recovery";
        return target;
    }
    if (target == detail::ApexRestoreTarget::Unknown) {
        error = "Could not enumerate the saved Apex 5 " + std::string(purpose) +
                " interface: " + enumerationError;
        return target;
    }

    std::vector<HidDeviceInfo> matches;
    for (const auto& candidate : candidates) {
        if (matchesApexRestoreTarget(settings, candidate)) {
            matches.push_back(candidate);
        }
    }
    const auto exact = std::find_if(
        matches.begin(), matches.end(), [&settings](const HidDeviceInfo& candidate) {
            return equalsCaseInsensitive(candidate.path, settings.vendorPath);
        });
    if (exact == matches.end() && matches.size() != 1) {
        error = "Several Apex 5 interfaces match the saved " +
                std::string(purpose) + " container; "
                "refusing to restore an ambiguous controller";
        return detail::ApexRestoreTarget::Unknown;
    }
    selected = exact != matches.end() ? *exact : matches.front();
    return target;
}

bool applyApexProfile(flydigi::Apex5Device& device, std::uint8_t slot, int attempt,
                      std::string& error) {
    std::string applyError;
    const bool acknowledged = device.applyProfile(slot, applyError);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    flydigi::ProfileStatus status{};
    std::string statusError;
    const bool statusRead = device.readProfileStatus(status, statusError);
    if (statusRead && !status.switchBank && status.slot == slot) return true;

    std::ostringstream detail;
    detail << "Apex 5 profile restore attempt " << attempt << " failed";
    if (!acknowledged && !applyError.empty()) {
        detail << ": " << applyError;
    } else if (!statusRead && !statusError.empty()) {
        detail << ": " << statusError;
    } else if (statusRead) {
        detail << ": controller reported raw slot "
               << static_cast<unsigned int>(status.rawSlot);
    }
    error = detail.str();
    return false;
}

bool applyApexInputTransport(flydigi::Apex5Device& device, bool controllerData,
                             bool rawData, int attempt, std::string& error) {
    std::string transportError;
    if (device.setInputTransport(controllerData, rawData, transportError)) return true;
    error = "Apex 5 input-transport restore attempt " + std::to_string(attempt) +
            " failed: " + transportError;
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    return false;
}

RestoreOutcome restoreApexProfile(const detail::ApexSettingsRestore& settings,
                                  int attempts, std::string& error) {
    HidDeviceInfo selected{};
    const auto target =
        selectRecoveryCandidate(settings, selected, "profile-recovery", error);
    if (target == detail::ApexRestoreTarget::Absent) return RestoreOutcome::Absent;
    if (target != detail::ApexRestoreTarget::Present) return RestoreOutcome::Failed;

    std::string lastError;
    for (int attempt = 1; attempt <= attempts; ++attempt) {
        std::string openError;
        auto device = flydigi::Apex5Device::open(selected, openError);
        if (!device || !device->verifyIdentity(openError) ||
            !device->identity() || !device->identity()->supportsProfileSlots()) {
            lastError = openError.empty()
                ? "The saved recovery interface is not a verified Apex 5 or Apex 6 Pro"
                : openError;
            if (attempt < attempts) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            continue;
        }
        if (applyApexProfile(*device, settings.profileSlot, attempt, lastError)) {
            return RestoreOutcome::Restored;
        }
    }
    error = lastError;
    return RestoreOutcome::Unresponsive;
}

RestoreOutcome restoreApexInputTransport(const detail::ApexSettingsRestore& settings,
                                         int attempts, std::string& error) {
    HidDeviceInfo selected{};
    const auto target = selectRecoveryCandidate(
        settings, selected, "input-transport recovery", error);
    if (target == detail::ApexRestoreTarget::Absent) return RestoreOutcome::Absent;
    if (target != detail::ApexRestoreTarget::Present) return RestoreOutcome::Failed;

    std::string lastError;
    for (int attempt = 1; attempt <= attempts; ++attempt) {
        std::string openError;
        auto device = flydigi::Apex5Device::open(selected, openError);
        if (!device || !device->verifyIdentity(openError) ||
            !device->identity() || !device->identity()->isApex5()) {
            lastError = openError.empty()
                ? "The saved input-transport interface is not a verified Apex 5"
                : openError;
            if (attempt < attempts) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            continue;
        }
        if (applyApexInputTransport(*device, settings.controllerData,
                                    settings.rawData, attempt, lastError)) {
            return RestoreOutcome::Restored;
        }
    }
    error = lastError;
    return RestoreOutcome::Unresponsive;
}

RestoreOutcome restorePendingApexProfile(const detail::ApexSettingsRestore& settings,
                                         DWORD owner, std::string& error) {
    auto outcome = restoreApexProfile(settings, kRestoreAttempts, error);
    if (outcome == RestoreOutcome::Restored && recoveryMarkerOwnedBy(owner) &&
        !setProfileRestorePending(false, error)) {
        outcome = RestoreOutcome::Failed;
    }
    return outcome;
}

RestoreOutcome restorePendingApexInputTransport(
    const detail::ApexSettingsRestore& settings, DWORD owner, std::string& error) {
    auto outcome = restoreApexInputTransport(settings, kRestoreAttempts, error);
    if (outcome == RestoreOutcome::Restored && recoveryMarkerOwnedBy(owner) &&
        !setInputTransportRestorePending(false, error)) {
        outcome = RestoreOutcome::Failed;
    }
    return outcome;
}

bool settleDeferredApexRestore(const detail::ApexSettingsRestore& deferred,
                               bool profileRestored,
                               bool inputTransportRestored,
                               std::string& notice) {
    const auto remaining = detail::remainingDeferredApexRestore(
        deferred, profileRestored, inputTransportRestored);
    if (!remaining) {
        RegDeleteTreeW(HKEY_CURRENT_USER, kDeferredRestoreKey);
        appendNotice(notice, "Restored the original Apex 5 profile and input "
                             "settings saved by an earlier session.");
        return true;
    }
    if (remaining->profilePending != deferred.profilePending ||
        remaining->inputTransportPending != deferred.inputTransportPending) {
        std::string ignored;
        (void)writeDeferredApexRestore(*remaining, ignored);
    }
    return false;
}

void applyDeferredApexRestore(std::string& notice) {
    const auto deferred = loadDeferredApexRestore(notice);
    if (!deferred) return;
    std::string error;
    auto profile = RestoreOutcome::Restored;
    if (deferred->profilePending) {
        profile = restoreApexProfile(*deferred, kDeferredRestoreAttempts, error);
    }
    auto inputTransport = RestoreOutcome::Restored;
    if (profile == RestoreOutcome::Restored && deferred->inputTransportPending) {
        inputTransport =
            restoreApexInputTransport(*deferred, kDeferredRestoreAttempts, error);
    }
    const bool profileRestored = profile == RestoreOutcome::Restored;
    if (settleDeferredApexRestore(*deferred, profileRestored,
                                  profileRestored &&
                                      inputTransport == RestoreOutcome::Restored,
                                  notice)) {
        return;
    }
    if (profile == RestoreOutcome::Absent || inputTransport == RestoreOutcome::Absent) {
        appendNotice(notice, kDeferredApexNotice);
    } else {
        appendNotice(notice, "The original Apex 5 settings saved by an earlier "
                             "session could not be restored yet (" + error + ").");
    }
}

bool deferApexRestore(const detail::ApexSettingsRestore& pending,
                      std::string& notice,
                      std::string& error) {
    bool replaceable = false;
    auto deferred = loadDeferredApexRestore(notice, replaceable);
    if (!replaceable) {
        appendNotice(notice, "The newer pending Apex 5 settings were discarded "
                             "because an unreadable deferred Apex 5 settings "
                             "record is already saved.");
        return true;
    }
    if (!detail::mergeDeferredApexRestore(deferred, pending)) {
        appendNotice(notice, "Only one set of deferred Apex 5 settings can be "
                             "kept: the settings already waiting for another "
                             "Apex 5 connection were kept and the newer pending "
                             "Apex 5 settings were discarded.");
        return true;
    }
    if (!writeDeferredApexRestore(*deferred, error)) return false;
    appendNotice(notice, kDeferredApexNotice);
    return true;
}

bool recoverSnapshot(const RecoverySnapshot& snapshot,
                     detail::ApexRecoveryMode mode,
                     ControllerRecoveryReport& report,
                     bool& deferredNow,
                     std::string& error) {
    const auto apex = apexSettings(snapshot);
    const auto owner = snapshot.ownerProcessId;
    const bool restoreApex = mode != detail::ApexRecoveryMode::SessionActivation;

    auto profile = RestoreOutcome::Restored;
    std::string profileError;
    if (snapshot.profileRestorePending) {
        profile = restoreApex ? restorePendingApexProfile(apex, owner, profileError)
                              : RestoreOutcome::NotAttempted;
    }

    // A profile restore can rewrite the input-routing bits.
    auto inputTransport = RestoreOutcome::Restored;
    std::string inputTransportError;
    if (snapshot.inputTransportRestorePending) {
        inputTransport = restoreApex
            ? restorePendingApexInputTransport(apex, owner, inputTransportError)
            : RestoreOutcome::NotAttempted;
    }

    bool visibilityRestored = true;
    std::string visibilityError;
    if (snapshot.phase != kPhasePrepared && recoveryMarkerOwnedBy(owner)) {
        ScopedHandle device;
        visibilityRestored = openHidHide(device, visibilityError);
        if (visibilityRestored) {
            visibilityRestored =
                setBoolean(device.get(), kIoctlSetActive, false,
                           "active state", visibilityError) &&
                setList(device.get(), kIoctlSetBlacklist,
                        snapshot.originalBlacklist,
                        "device list", visibilityError) &&
                setList(device.get(), kIoctlSetWhitelist,
                        snapshot.originalWhitelist,
                        "application list", visibilityError) &&
                setBoolean(device.get(), kIoctlSetInverse,
                           snapshot.originalInverse,
                           "inverse state", visibilityError) &&
                setBoolean(device.get(), kIoctlSetActive,
                           snapshot.originalActive,
                           "active state", visibilityError);
        }
        if (visibilityRestored && recoveryMarkerOwnedBy(owner) &&
            !setRecoveryPhase(kPhasePrepared, visibilityError)) {
            visibilityRestored = false;
        }
    }

    // A manually launched recovery executable might not be on the saved
    // HidHide whitelist (for example after an in-place update). Once visibility
    // is restored, retry the profile recovery immediately instead of requiring
    // the user to run the command a second time.
    if (restoreApex && profile != RestoreOutcome::Restored && visibilityRestored) {
        profileError.clear();
        profile = restorePendingApexProfile(apex, owner, profileError);
    }
    if (restoreApex && inputTransport != RestoreOutcome::Restored && visibilityRestored) {
        inputTransportError.clear();
        inputTransport =
            restorePendingApexInputTransport(apex, owner, inputTransportError);
    }
    report.visibilityRestored = visibilityRestored;

    auto deferred = apex;
    deferred.profilePending = detail::defersApexRestore(mode, profile);
    deferred.inputTransportPending = detail::defersApexRestore(mode, inputTransport);
    const bool profileSettled =
        profile == RestoreOutcome::Restored || deferred.profilePending;
    const bool inputTransportSettled =
        inputTransport == RestoreOutcome::Restored || deferred.inputTransportPending;
    if (visibilityRestored && profileSettled && inputTransportSettled) {
        const std::string unanswered = profile == RestoreOutcome::Unresponsive
            ? profileError
            : inputTransport == RestoreOutcome::Unresponsive ? inputTransportError
                                                            : std::string();
        if (!unanswered.empty()) {
            appendNotice(report.notice, "The saved Apex 5 controller did not answer (" +
                                            unanswered + ").");
        }
        if (deferred.profilePending || deferred.inputTransportPending) {
            if (!deferApexRestore(deferred, report.notice, error)) return false;
            deferredNow = true;
        }
        if (recoveryMarkerOwnedBy(owner)) clearRecoveryRegistration();
        report.recovered = true;
        return true;
    }

    error.clear();
    if (inputTransport != RestoreOutcome::Restored) error = inputTransportError;
    if (profile != RestoreOutcome::Restored) {
        if (!error.empty()) error += "; ";
        error += profileError;
    }
    if (!visibilityRestored) {
        if (!error.empty()) error += "; ";
        error += visibilityError;
    }
    return false;
}

bool recoverPendingImpl(detail::ApexRecoveryMode mode,
                        ControllerRecoveryReport& report,
                        std::string& error) {
    report = ControllerRecoveryReport{};
    RecoverySnapshot snapshot{};
    bool exists = false;
    if (!readRecoverySnapshot(snapshot, exists, error)) {
        report.visibilityRestored = false;
        return false;
    }
    bool deferredNow = false;
    const bool recovered =
        !exists || recoverSnapshot(snapshot, mode, report, deferredNow, error);
    if (mode == detail::ApexRecoveryMode::StaleSession && !deferredNow) {
        applyDeferredApexRestore(report.notice);
    }
    return recovered;
}

bool writeDualRecoverySnapshot(const DualRecoverySnapshot& snapshot,
                               std::string& error) {
    HKEY rawKey = nullptr;
    DWORD disposition = 0;
    const auto status = RegCreateKeyExW(
        HKEY_CURRENT_USER, kDualRecoveryKey, 0, nullptr, 0,
        KEY_QUERY_VALUE | KEY_SET_VALUE, nullptr, &rawKey, &disposition);
    if (status != ERROR_SUCCESS) {
        error = windowsError("Creating the dual-controller recovery marker", status);
        return false;
    }
    ScopedRegistryKey key(rawKey);
    if (disposition != REG_CREATED_NEW_KEY) {
        error = "A dual-controller recovery marker already exists.";
        return false;
    }
    if (!setRegistryDword(key.get(), L"Version", kDualRecoveryVersion, error) ||
        !setRegistryDword(key.get(), L"OwnerProcessId", snapshot.ownerProcessId, error) ||
        !setRegistryDword(key.get(), L"Phase", snapshot.phase, error) ||
        !setRegistryDword(key.get(), L"OriginalActive",
                          snapshot.originalActive ? 1 : 0, error) ||
        !setRegistryDword(key.get(), L"OriginalInverse",
                          snapshot.originalInverse ? 1 : 0, error) ||
        !setRegistryList(key.get(), L"OriginalWhitelist", snapshot.originalWhitelist,
                         error) ||
        !setRegistryList(key.get(), L"OriginalBlacklist", snapshot.originalBlacklist,
                         error)) {
        RegDeleteTreeW(HKEY_CURRENT_USER, kDualRecoveryKey);
        return false;
    }
    return true;
}

bool readDualRecoverySnapshot(DualRecoverySnapshot& snapshot, bool& exists,
                              std::string& error) {
    exists = false;
    HKEY rawKey = nullptr;
    const auto status = RegOpenKeyExW(
        HKEY_CURRENT_USER, kDualRecoveryKey, 0, KEY_QUERY_VALUE, &rawKey);
    if (status == ERROR_FILE_NOT_FOUND) return true;
    if (status != ERROR_SUCCESS) {
        error = windowsError("Opening the dual-controller recovery marker", status);
        return false;
    }
    exists = true;
    ScopedRegistryKey key(rawKey);
    DWORD version = 0;
    DWORD active = 0;
    DWORD inverse = 0;
    if (!getRegistryDword(key.get(), L"Version", version, error) ||
        !getRegistryDword(key.get(), L"OwnerProcessId", snapshot.ownerProcessId, error) ||
        !getRegistryDword(key.get(), L"Phase", snapshot.phase, error) ||
        !getRegistryDword(key.get(), L"OriginalActive", active, error) ||
        !getRegistryDword(key.get(), L"OriginalInverse", inverse, error) ||
        !getRegistryList(key.get(), L"OriginalWhitelist", snapshot.originalWhitelist,
                         error) ||
        !getRegistryList(key.get(), L"OriginalBlacklist", snapshot.originalBlacklist,
                         error)) {
        return false;
    }
    if (version != kDualRecoveryVersion) {
        error = "The dual-controller recovery marker version is unsupported.";
        return false;
    }
    if (active > 1 || inverse > 1 || snapshot.ownerProcessId == 0 ||
        (snapshot.phase != kPhasePrepared &&
         snapshot.phase != kPhaseConfigurationMayHaveChanged)) {
        error = "The dual-controller recovery marker contains invalid values.";
        return false;
    }
    snapshot.originalActive = active != 0;
    snapshot.originalInverse = inverse != 0;
    return true;
}

bool setDualRecoveryPhase(DWORD phase, std::string& error) {
    HKEY rawKey = nullptr;
    const auto status = RegOpenKeyExW(
        HKEY_CURRENT_USER, kDualRecoveryKey, 0, KEY_SET_VALUE, &rawKey);
    if (status != ERROR_SUCCESS) {
        error = windowsError("Updating the dual-controller recovery marker", status);
        return false;
    }
    ScopedRegistryKey key(rawKey);
    return setRegistryDword(key.get(), L"Phase", phase, error);
}

void clearDualRecoveryRegistration() noexcept {
    RegDeleteTreeW(HKEY_CURRENT_USER, kDualRecoveryKey);
}

bool finalizeDualRecovery(DWORD ownerProcessId, std::string& error) {
    DualRecoverySnapshot current{};
    bool exists = false;
    if (!readDualRecoverySnapshot(current, exists, error)) return false;
    if (!exists) return true;
    if (current.ownerProcessId != ownerProcessId) {
        error = "The dual-controller recovery marker was replaced by another "
                "process; refusing to delete it.";
        return false;
    }
    clearDualRecoveryRegistration();
    return true;
}

bool samePathSetCaseInsensitive(const std::vector<std::wstring>& expected,
                                const std::vector<std::wstring>& actual) {
    const auto contained = [](const std::vector<std::wstring>& left,
                              const std::vector<std::wstring>& right) {
        return std::all_of(left.begin(), left.end(), [&right](const auto& path) {
            return containsCaseInsensitive(right, path);
        });
    };
    return contained(expected, actual) && contained(actual, expected);
}

bool writeAndVerifyOriginalHidHide(const DualRecoverySnapshot& snapshot,
                                   std::string& error) {
    ScopedHandle device;
    if (!openHidHide(device, error)) return false;
    for (int attempt = 1; attempt <= kRestoreAttempts; ++attempt) {
        std::string attemptError;
        const bool written =
            setBoolean(device.get(), kIoctlSetActive, false, "active state",
                       attemptError) &&
            setList(device.get(), kIoctlSetBlacklist, snapshot.originalBlacklist,
                    "device list", attemptError) &&
            setList(device.get(), kIoctlSetWhitelist, snapshot.originalWhitelist,
                    "application list", attemptError) &&
            setBoolean(device.get(), kIoctlSetInverse, snapshot.originalInverse,
                       "inverse state", attemptError) &&
            setBoolean(device.get(), kIoctlSetActive, snapshot.originalActive,
                       "active state", attemptError);
        if (!written) {
            error = attemptError;
            continue;
        }
        bool effectiveActive = false;
        bool effectiveInverse = false;
        std::vector<std::wstring> effectiveWhitelist;
        std::vector<std::wstring> effectiveBlacklist;
        if (!getBoolean(device.get(), kIoctlGetActive, effectiveActive,
                        "active state after restore", attemptError) ||
            !getBoolean(device.get(), kIoctlGetInverse, effectiveInverse,
                        "inverse state after restore", attemptError) ||
            !getList(device.get(), kIoctlGetWhitelist, effectiveWhitelist,
                     "application list after restore", attemptError) ||
            !getList(device.get(), kIoctlGetBlacklist, effectiveBlacklist,
                     "device list after restore", attemptError)) {
            error = attemptError;
            continue;
        }
        if (effectiveActive == snapshot.originalActive &&
            effectiveInverse == snapshot.originalInverse &&
            samePathSetCaseInsensitive(snapshot.originalWhitelist,
                                       effectiveWhitelist) &&
            samePathSetCaseInsensitive(snapshot.originalBlacklist,
                                       effectiveBlacklist)) {
            return true;
        }
        error = "HidHide did not retain the complete original configuration "
                "after restore.";
    }
    return false;
}

bool restoreDualHidHideConfiguration(const DualRecoverySnapshot& snapshot,
                                     std::string& error) {
    // A marker written before any HidHide change was applied only proves a
    // crash during activation; the original state is still in effect, so leave
    // a configuration changed afterwards by the user alone.
    if (snapshot.phase != kPhasePrepared &&
        !writeAndVerifyOriginalHidHide(snapshot, error)) {
        return false;
    }
    return finalizeDualRecovery(snapshot.ownerProcessId, error);
}

} // namespace

bool restartPhysicalControllerInputs(
    std::wstring_view containerId,
    std::string& error,
    const std::function<bool()>& stopRequested) {
    try {
        // A real USB port reconnect is the cleanest handoff: Steam/SDL receive
        // a device removal at the composite level and release the physical
        // controller instead of keeping a stale XInput/HID entry. Fall back to
        // restarting individual nodes for Bluetooth or unusual hubs.
        std::string cycleError;
        if (cycleUsbPortForContainer(
                std::wstring(containerId), cycleError)) {
            return true;
        }
        if (stopRequested && stopRequested()) {
            error = "Physical controller release was cancelled.";
            return false;
        }
        std::vector<std::wstring> targets;
        if (!physicalControllerReleaseTargets(
                std::wstring(containerId), targets, error)) {
            if (!cycleError.empty()) {
                error = cycleError + "; fallback node restart failed: " + error;
            }
            return false;
        }
        unsigned int restarted = 0;
        std::string failures;
        for (const auto& target : targets) {
            if (stopRequested && stopRequested()) {
                error = "Physical controller release was cancelled.";
                return false;
            }
            std::string targetError;
            if (restartDeviceNodeByInstanceId(target, targetError)) {
                ++restarted;
            } else {
                if (!failures.empty()) failures += "; ";
                failures += targetError;
            }
        }
        if (restarted == 0) {
            error = failures.empty()
                        ? "No physical controller input nodes were restarted."
                        : failures;
            if (!cycleError.empty()) {
                error = cycleError + "; fallback node restart failed: " + error;
            }
            return false;
        }
        if (!failures.empty()) {
            error = "Not all physical controller input nodes were restarted: " +
                    failures;
            if (!cycleError.empty()) {
                error = cycleError + "; fallback node restart failed: " + error;
            }
            return false;
        }
        return true;
    } catch (...) {
        error = "Unexpected failure while restarting physical controller inputs.";
        return false;
    }
}

bool reconnectConnectedPhysicalController(std::string& error) {
    try {
        std::string findError;
        const auto candidates =
            flydigi::Apex5Device::findCandidates(findError);
        if (candidates.empty()) {
            error = findError.empty()
                        ? "No connected Apex controller was found."
                        : findError;
            return false;
        }
        std::vector<std::wstring> containers;
        for (const auto& candidate : candidates) {
            if (candidate.containerId.empty()) continue;
            const auto normalized = normalizedContainerId(candidate.containerId);
            if (normalized.size() != 32) continue;
            if (std::find(containers.begin(), containers.end(), normalized) ==
                containers.end()) {
                containers.push_back(normalized);
            }
        }
        if (containers.empty()) {
            error = "The connected Apex controller has no Windows container ID.";
            return false;
        }
        if (containers.size() > 1) {
            error = "Several Apex controllers are connected; the reconnect target is ambiguous.";
            return false;
        }
        return restartPhysicalControllerInputs(containers.front(), error);
    } catch (...) {
        error = "Unexpected failure while reconnecting the physical controller.";
        return false;
    }
}

PhysicalControllerReleaseStatus requestPhysicalControllerRelease(
    std::wstring_view containerId,
    const std::function<bool()>& stopRequested) {
    PhysicalControllerReleaseStatus status;
    if (normalizedContainerId(containerId).size() != 32) {
        status.error = "The selected physical controller has no valid Windows container ID.";
        return status;
    }
    std::vector<wchar_t> executable(32768, L'\0');
    const DWORD length = GetModuleFileNameW(
        nullptr, executable.data(), static_cast<DWORD>(executable.size()));
    if (length == 0 || length >= executable.size()) {
        status.error = windowsError("Resolving the bridge executable", GetLastError());
        return status;
    }
    const std::wstring parameters =
        L"release-physical-controller --container \"" +
        std::wstring(containerId) + L"\"";
    const std::wstring executablePath(executable.data());
    const std::wstring workingDirectory =
        std::filesystem::path(executablePath).parent_path().wstring();
    SHELLEXECUTEINFOW launch{};
    launch.cbSize = sizeof(launch);
    launch.fMask = SEE_MASK_NOCLOSEPROCESS;
    launch.lpVerb = L"runas";
    launch.lpFile = executable.data();
    launch.lpParameters = parameters.c_str();
    launch.lpDirectory = workingDirectory.c_str();
    launch.nShow = SW_HIDE;
    if (!ShellExecuteExW(&launch)) {
        const DWORD code = GetLastError();
        if (code == ERROR_CANCELLED) {
            status.error = "Administrator approval for the physical controller reconnect was cancelled.";
        } else {
            status.error = windowsError("Launching the elevated physical-controller helper",
                                        code);
        }
        return status;
    }
    if (!launch.hProcess) {
        status.error = "The elevated physical-controller helper did not start.";
        return status;
    }
    status.helperStarted = true;
    constexpr auto kHelperTimeout = std::chrono::seconds(60);
    const auto deadline = std::chrono::steady_clock::now() + kHelperTimeout;
    for (;;) {
        if (stopRequested && stopRequested()) {
            status.stopRequested = true;
            status.error = "The physical controller reconnect was cancelled while the helper was running.";
            CloseHandle(launch.hProcess);
            return status;
        }
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) {
            status.error = "Timed out waiting for the elevated physical-controller helper.";
            CloseHandle(launch.hProcess);
            return status;
        }
        const auto remaining =
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
        const DWORD step = static_cast<DWORD>((std::min)(remaining, static_cast<long long>(200)));
        const DWORD wait = WaitForSingleObject(launch.hProcess, step);
        if (wait == WAIT_OBJECT_0) break;
        if (wait == WAIT_FAILED) {
            status.error = windowsError("Waiting for the elevated physical-controller helper",
                                        GetLastError());
            CloseHandle(launch.hProcess);
            return status;
        }
    }
    DWORD exitCode = 1;
    if (GetExitCodeProcess(launch.hProcess, &exitCode)) {
        status.helperCompleted = true;
        status.helperSucceeded = exitCode == 0;
        if (!status.helperSucceeded) {
            status.error = "The elevated helper exited with code " +
                           std::to_string(exitCode) + ".";
        }
    } else {
        status.error = windowsError("Reading the elevated helper exit code", GetLastError());
    }
    CloseHandle(launch.hProcess);
    return status;
}

struct TemporaryPhysicalControllerIsolation::Impl {
    bool active = false;
    bool recovered = false;
    bool profileRecoveryArmed = false;
};

TemporaryPhysicalControllerIsolation::TemporaryPhysicalControllerIsolation()
    : impl_(std::make_unique<Impl>()) {}

TemporaryPhysicalControllerIsolation::~TemporaryPhysicalControllerIsolation() {
    std::string ignored;
    (void)restore(ignored);
}

bool TemporaryPhysicalControllerIsolation::activate(
    const HidDeviceInfo& apexInterface,
    std::string_view sessionToken,
    std::optional<std::uint8_t> originalApexProfile,
    std::string& error,
    const std::function<bool()>& stopRequested) {
    if (impl_->active) return true;

    RecoverySnapshot stale{};
    bool staleExists = false;
    if (!readRecoverySnapshot(stale, staleExists, error)) return false;
    if (staleExists && processIsRunning(stale.ownerProcessId)) {
        error = "Another ApexSenseBridge process owns the active controller isolation.";
        return false;
    }
    ControllerRecoveryReport staleRecovery;
    if (!recoverPendingImpl(detail::ApexRecoveryMode::SessionActivation,
                            staleRecovery, error)) {
        return false;
    }
    impl_->recovered = staleRecovery.recovered;
    std::string deferredNotice;
    const auto deferred = loadDeferredApexRestore(deferredNotice);
    if (deferred && detail::deferredApexRestoreBlocksSession(*deferred, apexInterface)) {
        error = "The original Apex 5 settings saved by an earlier session must be "
                "restored on this controller before it is isolated; start the "
                "session again to restore them.";
        return false;
    }

    ScopedHandle device;
    if (!openHidHide(device, error, detail::kHidHideActivationOpenWindow,
                     stopRequested)) {
        return false;
    }
    if (!verifyHidHideUpperFilters(error)) {
        return false;
    }
    RecoverySnapshot snapshot{};
    snapshot.ownerProcessId = GetCurrentProcessId();
    if (apexInterface.path.empty()) {
        error = "The Apex recovery target is invalid.";
        return false;
    }
    snapshot.apexVendorPath = apexInterface.path;
    snapshot.apexContainerId = apexInterface.containerId;
    snapshot.apexVendorId = apexInterface.vendorId;
    snapshot.apexProductId = apexInterface.productId;
    snapshot.apexUsagePage = apexInterface.usagePage;
    if (originalApexProfile) {
        if (*originalApexProfile >= flydigi::kProfileSlotCount) {
            error = "The Apex profile recovery target is invalid.";
            return false;
        }
        snapshot.profileRestorePending = true;
        snapshot.originalProfileSlot = *originalApexProfile;
    }
    if (!getBoolean(device.get(), kIoctlGetActive, snapshot.originalActive,
                    "active state", error) ||
        !getBoolean(device.get(), kIoctlGetInverse, snapshot.originalInverse,
                    "inverse state", error) ||
        !getList(device.get(), kIoctlGetWhitelist, snapshot.originalWhitelist,
                 "application list", error) ||
        !getList(device.get(), kIoctlGetBlacklist, snapshot.originalBlacklist,
                 "device list", error)) {
        return false;
    }
    const bool userManagedHidHide =
        snapshot.originalActive || snapshot.originalInverse;
    if (userManagedHidHide) {
        // The snapshot already holds the user's state and the recovery path
        // restores it on clean stop, rollback, watchdog or next start. Take the
        // configuration over temporarily instead of refusing to start: a
        // leftover cloaking state (or a HidHide Client setup that hides the
        // physical controller) must not make ApexSenseBridge permanently
        // unusable. In inverse mode the saved blacklist is an allow-list, so it
        // is not carried into the normal-mode temporary blacklist.
        std::cerr << "Notice: HidHide already has a user-managed "
                  << (snapshot.originalInverse ? "inverse " : "")
                  << "configuration; ApexSenseBridge takes it over temporarily "
                     "and restores it when the session ends.\n";
    }

    std::vector<std::wstring> apexPaths;
    if (!apexGameDevicePaths(apexInterface, apexPaths, error)) return false;
    std::vector<std::wstring> flydigiProxyPaths;
    if (!flydigiVirtualGamepadPaths(flydigiProxyPaths, error)) return false;
    if (!verifyHidHideClassFilters(apexPaths, flydigiProxyPaths, error)) return false;
    const auto executable = moduleFileName(error);
    if (executable.empty()) return false;
    const auto ntExecutable = imageNtPath(executable, error);
    if (ntExecutable.empty()) return false;

    auto temporaryWhitelist = snapshot.originalWhitelist;
    if (!containsCaseInsensitive(temporaryWhitelist, ntExecutable)) {
        temporaryWhitelist.push_back(ntExecutable);
    }
    // Flydigi's service turns the auxiliary buttons configured in Space
    // Station into virtual keyboard/mouse shortcuts. It must retain read
    // access to the selected physical APEX while HidHide keeps that controller
    // unavailable to the game. The virtual shortcut devices are distinct and
    // remain visible, so this does not reintroduce physical gamepad input.
    for (const auto& service : flydigiSpaceStationServiceNtPaths()) {
        if (!containsCaseInsensitive(temporaryWhitelist, service)) {
            temporaryWhitelist.push_back(service);
        }
    }
    const auto webBrowserPaths = webConfigurationBrowserPaths();
    for (const auto& browser : webBrowserPaths) {
        if (!containsCaseInsensitive(temporaryWhitelist, browser)) {
            temporaryWhitelist.push_back(browser);
        }
    }
    if (!webBrowserPaths.empty()) {
        std::cerr << "Notice: WebHID browsers (" << webBrowserPaths.size()
                  << ") are allowed to see the controller during this session "
                     "for the Flydigi Space Station web configuration app.\n";
    }
    auto temporaryBlacklist = snapshot.originalInverse
        ? std::vector<std::wstring>{}
        : snapshot.originalBlacklist;
    for (const auto& path : apexPaths) {
        if (!containsCaseInsensitive(temporaryBlacklist, path)) {
            temporaryBlacklist.push_back(path);
        }
    }
    // Space Station's GeniTech bus can expose DualSense and XInput proxies.
    // Hide only gamepad collections under that fully verified bus so games see
    // VIIPER's current-firmware DualSense without duplicate controller input.
    for (const auto& path : flydigiProxyPaths) {
        if (!containsCaseInsensitive(temporaryBlacklist, path)) {
            temporaryBlacklist.push_back(path);
        }
    }

    if (!writeRecoverySnapshot(snapshot, error)) return false;
    if (!registerRunOnce(executable, error) ||
        !startWatchdog(executable, snapshot.ownerProcessId, sessionToken, error) ||
        !setRecoveryPhase(kPhaseConfigurationMayHaveChanged, error)) {
        clearRecoveryRegistration();
        return false;
    }

    bool configured =
        setBoolean(device.get(), kIoctlSetInverse, false,
                   "inverse state", error) &&
        setList(device.get(), kIoctlSetWhitelist, temporaryWhitelist,
                "application list", error) &&
        setList(device.get(), kIoctlSetBlacklist, temporaryBlacklist,
                "device list", error) &&
        setBoolean(device.get(), kIoctlSetActive, true, "active state", error);

    // Do not report Ready based only on successful IOCTL return values. Read
    // the effective state back so a driver/service race cannot launch the game
    // with the physical or Space Station proxy controllers still exposed.
    bool effectiveActive = false;
    bool effectiveInverse = false;
    std::vector<std::wstring> effectiveWhitelist;
    std::vector<std::wstring> effectiveBlacklist;
    if (configured) {
        configured =
            getBoolean(device.get(), kIoctlGetActive, effectiveActive,
                       "active state after activation", error) &&
            getBoolean(device.get(), kIoctlGetInverse, effectiveInverse,
                       "inverse state after activation", error) &&
            getList(device.get(), kIoctlGetWhitelist, effectiveWhitelist,
                    "application list after activation", error) &&
            getList(device.get(), kIoctlGetBlacklist, effectiveBlacklist,
                    "device list after activation", error);
    }
    if (configured) {
        const bool whitelistComplete = std::all_of(
            temporaryWhitelist.begin(), temporaryWhitelist.end(),
            [&effectiveWhitelist](const auto& path) {
                return containsCaseInsensitive(effectiveWhitelist, path);
            });
        const bool blacklistComplete = std::all_of(
            temporaryBlacklist.begin(), temporaryBlacklist.end(),
            [&effectiveBlacklist](const auto& path) {
                return containsCaseInsensitive(effectiveBlacklist, path);
            });
        configured = effectiveActive && !effectiveInverse &&
                     whitelistComplete && blacklistComplete;
        if (!configured) {
            error = "HidHide did not retain the complete temporary controller "
                    "isolation configuration; refusing to report the bridge Ready.";
        }
    }

    if (!configured) {
        const auto activationError = error;
        ControllerRecoveryReport rollback;
        std::string recoveryError;
        if (!recoverPendingImpl(detail::ApexRecoveryMode::OwnSession, rollback,
                                recoveryError)) {
            error = activationError + "; automatic rollback also failed: " + recoveryError;
        } else {
            error = activationError;
        }
        return false;
    }

    impl_->active = true;
    impl_->profileRecoveryArmed = originalApexProfile.has_value();
    return true;
}

bool TemporaryPhysicalControllerIsolation::armApexInputTransportRestore(
    bool originalControllerData,
    bool originalRawData,
    std::string& error) noexcept {
    if (!impl_ || !impl_->active) {
        error = "Physical controller isolation must be active before changing "
                "the Apex 5 input transport.";
        return false;
    }
    try {
        return armInputTransportRestore(
            originalControllerData, originalRawData, error);
    } catch (...) {
        error = "Unexpected failure while arming Apex 5 input-transport recovery.";
        return false;
    }
}

bool TemporaryPhysicalControllerIsolation::confirmApexProfileRestored(
    std::string& error) noexcept {
    if (!impl_ || !impl_->profileRecoveryArmed) return true;
    try {
        if (!setProfileRestorePending(false, error)) return false;
        impl_->profileRecoveryArmed = false;
        return true;
    } catch (...) {
        error = "Unexpected failure while confirming the restored Apex 5 profile.";
        return false;
    }
}

bool TemporaryPhysicalControllerIsolation::refreshTargets(
    const HidDeviceInfo& apexInterface, std::string& error) noexcept {
    if (!impl_ || !impl_->active) return true;
    try {
        std::vector<std::wstring> required;
        if (!apexGameDevicePaths(apexInterface, required, error)) return false;
        std::vector<std::wstring> flydigiProxyPaths;
        if (!flydigiVirtualGamepadPaths(flydigiProxyPaths, error)) return false;
        required.insert(required.end(), flydigiProxyPaths.begin(),
                        flydigiProxyPaths.end());

        RecoverySnapshot snapshot{};
        bool markerExists = false;
        if (!readRecoverySnapshot(snapshot, markerExists, error)) return false;
        if (!markerExists || snapshot.ownerProcessId != GetCurrentProcessId() ||
            snapshot.phase != kPhaseConfigurationMayHaveChanged) {
            error = "The controller recovery marker no longer belongs to this "
                    "session; refusing to change HidHide for the reconnected "
                    "controller.";
            return false;
        }

        ScopedHandle device;
        if (!openHidHide(device, error, detail::kHidHideRefreshOpenWindow)) {
            return false;
        }
        bool hidHideActive = false;
        bool hidHideInverse = false;
        std::vector<std::wstring> blacklist;
        if (!getBoolean(device.get(), kIoctlGetActive, hidHideActive,
                        "active state", error) ||
            !getBoolean(device.get(), kIoctlGetInverse, hidHideInverse,
                        "inverse state", error) ||
            !getList(device.get(), kIoctlGetBlacklist, blacklist,
                     "device list", error)) {
            return false;
        }
        if (!hidHideActive || hidHideInverse) {
            error = "HidHide is no longer active or was switched to inverse mode "
                    "during the session; ApexSenseBridge will not re-enable it to "
                    "hide the reconnected controller.";
            return false;
        }

        const auto merged = detail::mergeMissingIsolationTargets(blacklist, required);
        if (!merged) return true;
        if (!setList(device.get(), kIoctlSetBlacklist, *merged, "device list",
                     error)) {
            return false;
        }

        bool effectiveActive = false;
        bool effectiveInverse = false;
        std::vector<std::wstring> effectiveBlacklist;
        if (!getBoolean(device.get(), kIoctlGetActive, effectiveActive,
                        "active state after refresh", error) ||
            !getBoolean(device.get(), kIoctlGetInverse, effectiveInverse,
                        "inverse state after refresh", error) ||
            !getList(device.get(), kIoctlGetBlacklist, effectiveBlacklist,
                     "device list after refresh", error)) {
            return false;
        }
        const bool blacklistComplete = std::all_of(
            merged->begin(), merged->end(),
            [&effectiveBlacklist](const auto& path) {
                return containsCaseInsensitive(effectiveBlacklist, path);
            });
        if (!effectiveActive || effectiveInverse || !blacklistComplete) {
            error = "HidHide did not retain the refreshed controller isolation "
                    "targets; the reconnected controller may be visible to games.";
            return false;
        }
        return true;
    } catch (...) {
        error = "Unexpected failure while refreshing the controller isolation targets.";
        return false;
    }
}

bool TemporaryPhysicalControllerIsolation::restore(std::string& error,
                                                   bool controllerAbsent) noexcept {
    if (!impl_ || (!impl_->active && !recoveryMarkerExists())) return true;
    try {
        ControllerRecoveryReport report;
        const auto mode = controllerAbsent
            ? detail::ApexRecoveryMode::OwnSessionControllerAbsent
            : detail::ApexRecoveryMode::OwnSession;
        if (!recoverPendingImpl(mode, report, error)) {
            return false;
        }
    } catch (...) {
        error = "Unexpected failure while restoring physical controller visibility.";
        return false;
    }
    impl_->active = false;
    impl_->profileRecoveryArmed = false;
    return true;
}

bool TemporaryPhysicalControllerIsolation::active() const noexcept {
    return impl_ && impl_->active;
}

bool TemporaryPhysicalControllerIsolation::recoveredStaleIsolation() const noexcept {
    return impl_ && impl_->recovered;
}

bool TemporaryPhysicalControllerIsolation::recoverPending(
    ControllerRecoveryReport& report, std::string& error) noexcept {
    try {
        return recoverPendingImpl(detail::ApexRecoveryMode::StaleSession, report, error);
    } catch (...) {
        report.recovered = false;
        report.visibilityRestored = false;
        error = "Unexpected failure while restoring physical controller visibility.";
        return false;
    }
}

bool TemporaryPhysicalControllerIsolation::applyDeferredApexRestore(
    flydigi::Apex5Device& device, std::string& notice, std::string& error) noexcept {
    try {
        const auto deferred = loadDeferredApexRestore(notice);
        if (!deferred ||
            !detail::deferredApexRestoreBlocksSession(*deferred, device.info())) {
            return true;
        }
        if (!device.identity() || !device.identity()->supportsProfileSlots()) {
            error = "The controller matching the deferred Apex settings is not a "
                    "verified Apex 5 or Apex 6 Pro.";
            return false;
        }
        std::string restoreError;
        bool profileRestored = !deferred->profilePending;
        for (int attempt = 1; !profileRestored && attempt <= kRestoreAttempts; ++attempt) {
            profileRestored =
                applyApexProfile(device, deferred->profileSlot, attempt, restoreError);
        }
        bool inputTransportRestored = !deferred->inputTransportPending;
        for (int attempt = 1;
             profileRestored && !inputTransportRestored && attempt <= kRestoreAttempts;
             ++attempt) {
            inputTransportRestored = applyApexInputTransport(
                device, deferred->controllerData, deferred->rawData, attempt,
                restoreError);
        }
        if (settleDeferredApexRestore(*deferred, profileRestored,
                                      profileRestored && inputTransportRestored,
                                      notice)) {
            return true;
        }
        error = "The original Apex 5 settings saved by an earlier session could not "
                "be restored on this controller: " + restoreError;
        return false;
    } catch (...) {
        error = "Unexpected failure while restoring the deferred Apex 5 settings.";
        return false;
    }
}

struct TemporaryDualControllerIsolation::Impl {
    bool active = false;
};

TemporaryDualControllerIsolation::TemporaryDualControllerIsolation()
    : impl_(std::make_unique<Impl>()) {}

TemporaryDualControllerIsolation::~TemporaryDualControllerIsolation() {
    std::string ignored;
    (void)restore(ignored);
}

bool TemporaryDualControllerIsolation::activate(
    const std::vector<HidDeviceInfo>& apexInterfaces,
    std::string& error,
    const std::function<bool()>& stopRequested) {
    error.clear();
    if (!impl_) return false;
    if (impl_->active) return true;

    if (apexInterfaces.empty()) {
        error = "Dual-controller isolation requires at least one APEX interface.";
        return false;
    }
    for (const auto& apexInterface : apexInterfaces) {
        if (apexInterface.instanceId.empty()) {
            error = "The Apex dual-isolation target is invalid.";
            return false;
        }
    }

    // Reject a live owner before touching any marker. A stale single-controller
    // snapshot is unwound before a stale dual snapshot: a single session
    // started after a crashed dual session saved the dual configuration as its
    // "original", so restoring it first lets the dual snapshot restore the true
    // original configuration afterwards.
    DualRecoverySnapshot staleDual{};
    bool staleDualExists = false;
    if (!readDualRecoverySnapshot(staleDual, staleDualExists, error)) return false;
    if (staleDualExists && processIsRunning(staleDual.ownerProcessId)) {
        error = "Another ApexSenseBridge process owns the active dual-controller "
                "isolation.";
        return false;
    }
    RecoverySnapshot staleSingle{};
    bool staleSingleExists = false;
    if (!readRecoverySnapshot(staleSingle, staleSingleExists, error)) return false;
    if (staleSingleExists && processIsRunning(staleSingle.ownerProcessId)) {
        error = "Another ApexSenseBridge process owns the active controller isolation.";
        return false;
    }
    if (staleSingleExists) {
        ControllerRecoveryReport staleRecovery;
        if (!recoverPendingImpl(detail::ApexRecoveryMode::StaleSession,
                                staleRecovery, error)) {
            return false;
        }
        if (!staleRecovery.notice.empty()) std::cerr << staleRecovery.notice << '\n';
    }
    if (staleDualExists) {
        std::string recoveryError;
        if (!restoreDualHidHideConfiguration(staleDual, recoveryError)) {
            error = "Recovering the previous dual-controller isolation failed: " +
                    recoveryError;
            return false;
        }
    }

    ScopedHandle device;
    if (!openHidHide(device, error, detail::kHidHideActivationOpenWindow,
                     stopRequested)) {
        return false;
    }
    if (!verifyHidHideUpperFilters(error)) return false;

    DualRecoverySnapshot snapshot{};
    snapshot.ownerProcessId = GetCurrentProcessId();
    if (!getBoolean(device.get(), kIoctlGetActive, snapshot.originalActive,
                    "active state", error) ||
        !getBoolean(device.get(), kIoctlGetInverse, snapshot.originalInverse,
                    "inverse state", error) ||
        !getList(device.get(), kIoctlGetWhitelist, snapshot.originalWhitelist,
                 "application list", error) ||
        !getList(device.get(), kIoctlGetBlacklist, snapshot.originalBlacklist,
                 "device list", error)) {
        return false;
    }
    if (snapshot.originalActive || snapshot.originalInverse) {
        // Same takeover policy as the single-controller isolation: the snapshot
        // already holds the user's state and recovery restores it on clean
        // stop, rollback or next start. In inverse mode the saved blacklist is
        // an allow-list, so it is not carried into the normal-mode temporary
        // blacklist.
        std::cerr << "Notice: HidHide already has a user-managed "
                  << (snapshot.originalInverse ? "inverse " : "")
                  << "configuration; ApexSenseBridge takes it over temporarily "
                     "and restores it when the dual-bridge session ends.\n";
    }

    std::vector<std::wstring> apexPaths;
    for (const auto& apexInterface : apexInterfaces) {
        if (!apexGameDevicePaths(apexInterface, apexPaths, error)) return false;
    }
    std::vector<std::wstring> flydigiProxyPaths;
    if (!flydigiVirtualGamepadPaths(flydigiProxyPaths, error)) return false;
    if (!verifyHidHideClassFilters(apexPaths, flydigiProxyPaths, error)) return false;
    const auto executable = moduleFileName(error);
    if (executable.empty()) return false;
    const auto ntExecutable = imageNtPath(executable, error);
    if (ntExecutable.empty()) return false;

    auto temporaryWhitelist = snapshot.originalWhitelist;
    if (!containsCaseInsensitive(temporaryWhitelist, ntExecutable)) {
        temporaryWhitelist.push_back(ntExecutable);
    }
    for (const auto& service : flydigiSpaceStationServiceNtPaths()) {
        if (!containsCaseInsensitive(temporaryWhitelist, service)) {
            temporaryWhitelist.push_back(service);
        }
    }
    const auto webBrowserPaths = webConfigurationBrowserPaths();
    for (const auto& browser : webBrowserPaths) {
        if (!containsCaseInsensitive(temporaryWhitelist, browser)) {
            temporaryWhitelist.push_back(browser);
        }
    }
    if (!webBrowserPaths.empty()) {
        std::cerr << "Notice: WebHID browsers (" << webBrowserPaths.size()
                  << ") are allowed to see the controllers during this session "
                     "for the Flydigi Space Station web configuration app.\n";
    }
    auto temporaryBlacklist = snapshot.originalInverse
        ? std::vector<std::wstring>{}
        : snapshot.originalBlacklist;
    for (const auto& path : apexPaths) {
        if (!containsCaseInsensitive(temporaryBlacklist, path)) {
            temporaryBlacklist.push_back(path);
        }
    }
    // Space Station's GeniTech bus can expose DualSense and XInput proxies.
    // Hide only gamepad collections under that fully verified bus so games see
    // VIIPER's current-firmware DualSense without duplicate controller input.
    for (const auto& path : flydigiProxyPaths) {
        if (!containsCaseInsensitive(temporaryBlacklist, path)) {
            temporaryBlacklist.push_back(path);
        }
    }

    if (stopRequested && stopRequested()) {
        error = "Dual-controller isolation was cancelled.";
        return false;
    }
    if (!writeDualRecoverySnapshot(snapshot, error)) return false;
    if (!setDualRecoveryPhase(kPhaseConfigurationMayHaveChanged, error)) {
        clearDualRecoveryRegistration();
        return false;
    }
    snapshot.phase = kPhaseConfigurationMayHaveChanged;

    bool configured =
        setBoolean(device.get(), kIoctlSetInverse, false,
                   "inverse state", error) &&
        setList(device.get(), kIoctlSetWhitelist, temporaryWhitelist,
                "application list", error) &&
        setList(device.get(), kIoctlSetBlacklist, temporaryBlacklist,
                "device list", error) &&
        setBoolean(device.get(), kIoctlSetActive, true, "active state", error);

    // Do not report Ready based only on successful IOCTL return values. Read
    // the effective state back so a driver/service race cannot start the
    // virtual DualSenses with the physical or Space Station proxy controllers
    // still exposed.
    bool effectiveActive = false;
    bool effectiveInverse = false;
    std::vector<std::wstring> effectiveWhitelist;
    std::vector<std::wstring> effectiveBlacklist;
    if (configured) {
        configured =
            getBoolean(device.get(), kIoctlGetActive, effectiveActive,
                       "active state after activation", error) &&
            getBoolean(device.get(), kIoctlGetInverse, effectiveInverse,
                       "inverse state after activation", error) &&
            getList(device.get(), kIoctlGetWhitelist, effectiveWhitelist,
                    "application list after activation", error) &&
            getList(device.get(), kIoctlGetBlacklist, effectiveBlacklist,
                    "device list after activation", error);
    }
    if (configured) {
        const bool whitelistComplete = std::all_of(
            temporaryWhitelist.begin(), temporaryWhitelist.end(),
            [&effectiveWhitelist](const auto& path) {
                return containsCaseInsensitive(effectiveWhitelist, path);
            });
        const bool blacklistComplete = std::all_of(
            temporaryBlacklist.begin(), temporaryBlacklist.end(),
            [&effectiveBlacklist](const auto& path) {
                return containsCaseInsensitive(effectiveBlacklist, path);
            });
        configured = effectiveActive && !effectiveInverse &&
                     whitelistComplete && blacklistComplete;
        if (!configured) {
            error = "HidHide did not retain the complete temporary dual-controller "
                    "isolation configuration; refusing to report the bridge Ready.";
        }
    }

    if (!configured) {
        const auto activationError = error;
        // Release the control device before reopening it for the rollback.
        device.reset();
        std::string rollbackError;
        if (!restoreDualHidHideConfiguration(snapshot, rollbackError)) {
            error = activationError + "; automatic rollback also failed: " +
                    rollbackError;
        } else {
            error = activationError;
        }
        return false;
    }

    impl_->active = true;
    return true;
}

bool TemporaryDualControllerIsolation::restore(std::string& error) noexcept {
    if (!impl_) return true;
    error.clear();
    try {
        DualRecoverySnapshot snapshot{};
        bool exists = false;
        if (!readDualRecoverySnapshot(snapshot, exists, error)) return false;
        if (!exists) {
            impl_->active = false;
            return true;
        }
        if (snapshot.ownerProcessId != GetCurrentProcessId()) {
            error = "The dual-controller recovery marker belongs to another "
                    "ApexSenseBridge process; refusing to restore its isolation.";
            return false;
        }
        if (!restoreDualHidHideConfiguration(snapshot, error)) return false;
        impl_->active = false;
        return true;
    } catch (...) {
        error = "Unexpected failure while restoring dual-controller visibility.";
        return false;
    }
}

bool TemporaryDualControllerIsolation::active() const noexcept {
    return impl_ && impl_->active;
}

bool TemporaryDualControllerIsolation::recoverPending(std::string& error) noexcept {
    error.clear();
    try {
        DualRecoverySnapshot snapshot{};
        bool exists = false;
        if (!readDualRecoverySnapshot(snapshot, exists, error)) return false;
        if (!exists) return true;
        if (processIsRunning(snapshot.ownerProcessId)) {
            error = "Another ApexSenseBridge process owns the active dual-controller "
                    "isolation.";
            return false;
        }
        return restoreDualHidHideConfiguration(snapshot, error);
    } catch (...) {
        error = "Unexpected failure while restoring dual-controller visibility.";
        return false;
    }
}

namespace {

HANDLE createApex6TriggerParkEvent(std::uint32_t processId) noexcept {
    try {
        const auto name = L"Local\\ApexSenseBridge.Apex6TriggerPark." + std::to_wstring(processId);
        return CreateEventW(nullptr, TRUE, FALSE, name.c_str());
    } catch (...) {
        return nullptr;
    }
}

void releaseParkedApex6Triggers() noexcept {
    try {
        std::string error;
        for (const auto& info : flydigi::Apex5Device::findCandidates(error)) {
            if (!flydigi::apex6::isProduct(info.vendorId, info.productId)) continue;
            std::string deviceError;
            auto device = flydigi::Apex5Device::open(info, deviceError);
            if (!device || !device->verifyIdentity(deviceError) || !device->identity() ||
                !device->identity()->isApex6()) {
                continue;
            }
            (void)device->disableApex6Haptics(deviceError);
        }
    } catch (...) {
    }
}

}

void publishApex6TriggerPark(bool parked) noexcept {
    static const HANDLE event = createApex6TriggerParkEvent(GetCurrentProcessId());
    if (!event) return;
    if (parked) {
        SetEvent(event);
    } else {
        ResetEvent(event);
    }
}

int TemporaryPhysicalControllerIsolation::watchAndRecover(
    std::uint32_t ownerProcessId,
    std::string_view sessionToken,
    std::string& error) noexcept {
    ScopedHandle apex6TriggerPark(createApex6TriggerParkEvent(ownerProcessId));
    ScopedHandle playniteStopEvent;
    if (!sessionToken.empty()) {
        if (!isValidSessionToken(sessionToken)) {
            error = "The recovery watchdog received an invalid Playnite session token.";
            return 1;
        }
        const auto stopNameAscii = sessionStopEventName(sessionToken);
        const std::wstring stopName(stopNameAscii.begin(), stopNameAscii.end());
        playniteStopEvent.reset(OpenEventW(SYNCHRONIZE, FALSE, stopName.c_str()));
        if (!playniteStopEvent.valid()) {
            error = windowsError(
                "Opening the Playnite stop event from the recovery watchdog",
                GetLastError());
            // Keep the controller hidden. RunOnce/manual recovery remains
            // available, but restoring here could expose it to a running game.
            return 1;
        }
    }

    ScopedHandle owner(OpenProcess(SYNCHRONIZE, FALSE, ownerProcessId));
    if (!owner.valid()) {
        const auto code = GetLastError();
        if (code != ERROR_INVALID_PARAMETER) {
            error = windowsError("Opening the bridge process from the recovery watchdog", code);
            return 1;
        }
    } else if (WaitForSingleObject(owner.get(), INFINITE) != WAIT_OBJECT_0) {
        error = windowsError("Waiting for the bridge process", GetLastError());
        return 1;
    }

    // An unexpected engine exit must remain fail-closed while its Playnite
    // game session is active. Normal shutdown has already signalled this event,
    // so it passes through without adding latency.
    if (playniteStopEvent.valid() &&
        WaitForSingleObject(playniteStopEvent.get(), INFINITE) != WAIT_OBJECT_0) {
        error = windowsError("Waiting for the Playnite game to stop", GetLastError());
        return 1;
    }

    if (apex6TriggerPark.valid() &&
        WaitForSingleObject(apex6TriggerPark.get(), 0) == WAIT_OBJECT_0) {
        releaseParkedApex6Triggers();
    }

    ControllerRecoveryReport report;
    return recoverPending(report, error) ? 0 : 2;
}

namespace detail {

bool matchesFlydigiSpaceStationInstall(
    std::wstring_view displayName,
    std::wstring_view publisher) noexcept {
    // Permit the version/company suffixes used by the official installer,
    // but reject unrelated products whose names merely share these prefixes.
    return hasPrefixBoundary(displayName, kSpaceStationDisplayName) &&
           hasPrefixBoundary(publisher, kSpaceStationPublisher);
}

bool matchesFlydigiVirtualGamepadTopology(
    std::wstring_view hidInstanceId,
    std::wstring_view parentInstanceId,
    std::wstring_view rootInstanceId,
    std::wstring_view rootService) noexcept {
    return startsWithCaseInsensitive(hidInstanceId, L"HID\\") &&
           !parentInstanceId.empty() &&
           matchesFlydigiVirtualGamepadRoot(rootInstanceId, rootService);
}

bool matchesFlydigiVirtualGamepadRoot(
    std::wstring_view rootInstanceId,
    std::wstring_view rootService) noexcept {
    return rootInstanceId.size() >
               (sizeof(kGenitechVirtualGamepadRoot) / sizeof(wchar_t)) - 1 &&
           startsWithCaseInsensitive(
               rootInstanceId, kGenitechVirtualGamepadRoot) &&
           equalsCaseInsensitive(rootService, kGenitechVirtualGamepadService);
}

FlydigiVirtualGamepadRootState classifyFlydigiVirtualGamepadRoot(
    std::wstring_view rootInstanceId,
    std::wstring_view rootService,
    bool started) noexcept {
    if (matchesFlydigiVirtualGamepadRoot(rootInstanceId, rootService)) {
        return FlydigiVirtualGamepadRootState::Verified;
    }
    return started ? FlydigiVirtualGamepadRootState::Unexpected
                   : FlydigiVirtualGamepadRootState::Inactive;
}

std::string describeUnexpectedFlydigiVirtualGamepadRoot(
    std::wstring_view rootInstanceId,
    std::wstring_view rootService) {
    const auto ascii = [](std::wstring_view text) {
        std::string result;
        result.reserve(text.size());
        for (const auto character : text) {
            result.push_back(character >= 0x20 && character < 0x7F
                                 ? static_cast<char>(character)
                                 : '?');
        }
        return result;
    };
    std::string message(kSpaceStationProxyUnverifiedMarker);
    message += rootService.empty()
                   ? std::string("driver service none")
                   : "driver service \"" + ascii(rootService.substr(0, 64)) + '"';
    message += ", expected hidvirtualdriver, on ";
    message += ascii(rootInstanceId.substr(0, 200));
    message += ". Refusing temporary hiding: reinstall Flydigi Space Station, "
               "or remove that device in Device Manager, then retry.";
    return message;
}

bool matchesApexProfileRecoveryDevice(
    const HidDeviceInfo& candidate,
    std::wstring_view originalPath,
    std::wstring_view originalContainerId,
    std::uint16_t vendorId,
    std::uint16_t productId,
    std::uint16_t usagePage) noexcept {
    if (candidate.vendorId != vendorId ||
        candidate.productId != productId ||
        candidate.usagePage != usagePage) {
        return false;
    }
    if (!originalPath.empty() &&
        equalsCaseInsensitive(candidate.path, originalPath)) {
        return true;
    }
    return !originalContainerId.empty() && !candidate.containerId.empty() &&
           equalsCaseInsensitive(candidate.containerId, originalContainerId);
}

ApexRestoreTarget locateApexRestoreTarget(
    const ApexSettingsRestore& settings,
    const std::vector<HidDeviceInfo>& candidates,
    bool enumerationFailed) noexcept {
    const bool present = std::any_of(
        candidates.begin(), candidates.end(),
        [&settings](const HidDeviceInfo& candidate) {
            return matchesApexRestoreTarget(settings, candidate);
        });
    if (present) return ApexRestoreTarget::Present;
    return enumerationFailed ? ApexRestoreTarget::Unknown : ApexRestoreTarget::Absent;
}

bool defersApexRestore(ApexRecoveryMode mode, ApexRestoreOutcome outcome) noexcept {
    if (outcome == ApexRestoreOutcome::Restored || mode == ApexRecoveryMode::OwnSession) {
        return false;
    }
    if (mode == ApexRecoveryMode::SessionActivation) return true;
    return outcome == ApexRestoreOutcome::Absent ||
           outcome == ApexRestoreOutcome::Unresponsive;
}

std::optional<ApexSettingsRestore> remainingDeferredApexRestore(
    const ApexSettingsRestore& deferred,
    bool profileRestored,
    bool inputTransportRestored) {
    auto remaining = deferred;
    if (profileRestored) remaining.profilePending = false;
    if (inputTransportRestored) remaining.inputTransportPending = false;
    if (!remaining.profilePending && !remaining.inputTransportPending) return std::nullopt;
    return remaining;
}

bool recoveryMarkerUnchanged(std::optional<std::uint32_t> currentOwnerProcessId,
                             std::uint32_t expectedOwnerProcessId) noexcept {
    return currentOwnerProcessId.has_value() &&
           *currentOwnerProcessId == expectedOwnerProcessId;
}

bool mergeDeferredApexRestore(
    std::optional<ApexSettingsRestore>& deferred,
    const ApexSettingsRestore& pending) {
    if (!deferred) {
        deferred = pending;
        return true;
    }
    HidDeviceInfo pendingInterface{};
    pendingInterface.path = pending.vendorPath;
    pendingInterface.containerId = pending.containerId;
    pendingInterface.vendorId = pending.vendorId;
    pendingInterface.productId = pending.productId;
    pendingInterface.usagePage = pending.usagePage;
    if (!matchesApexRestoreTarget(*deferred, pendingInterface)) return false;
    if (!deferred->profilePending && pending.profilePending) {
        deferred->profilePending = true;
        deferred->profileSlot = pending.profileSlot;
    }
    if (!deferred->inputTransportPending && pending.inputTransportPending) {
        deferred->inputTransportPending = true;
        deferred->controllerData = pending.controllerData;
        deferred->rawData = pending.rawData;
    }
    return true;
}

bool deferredApexRestoreBlocksSession(
    const ApexSettingsRestore& deferred,
    const HidDeviceInfo& sessionInterface) noexcept {
    return matchesApexRestoreTarget(deferred, sessionInterface);
}

std::optional<std::vector<std::wstring>> mergeMissingIsolationTargets(
    const std::vector<std::wstring>& current,
    const std::vector<std::wstring>& required) {
    auto merged = current;
    for (const auto& path : required) {
        if (!path.empty() && !containsCaseInsensitive(merged, path)) {
            merged.push_back(path);
        }
    }
    if (merged.size() == current.size()) return std::nullopt;
    return merged;
}

namespace {

struct KnownHidHideClient {
    std::string_view executable;
    std::string_view display;
};

// Add applications that hold the HidHide control device here.
constexpr KnownHidHideClient kKnownHidHideClients[] = {
    {"DSX.exe", "DSX"},
    {"DualSenseX.exe", "DualSenseX"},
    {"HidHideClient.exe", "HidHide Configuration Client"},
    {"HidHideCLI.exe", "HidHide CLI"},
    {"DS4Windows.exe", "DS4Windows"},
    {"BetterJoy.exe", "BetterJoy"},
};

} // namespace

std::vector<std::string> findHidHideControlClients(
    const std::vector<std::wstring>& runningExecutables) {
    std::vector<std::string> found;
    for (const auto& client : kKnownHidHideClients) {
        const std::wstring wide(client.executable.begin(), client.executable.end());
        if (containsCaseInsensitive(runningExecutables, wide)) {
            found.emplace_back(client.executable);
        }
    }
    return found;
}

std::string describeHidHideControlDenied(
    const std::vector<std::string>& runningClients) {
    if (runningClients.empty()) {
        return std::string(kHidHideBusyMarker) +
               "another application is holding the HidHide control device and "
               "none of the known ones (DSX, DS4Windows, HidHide Configuration "
               "Client...) was detected. Close any application that uses "
               "HidHide, then retry. If none is running, restart Windows; if "
               "this persists, repair HidHide 1.5.230.";
    }
    std::string names;
    for (const auto& executable : runningClients) {
        std::string display = executable;
        for (const auto& client : kKnownHidHideClients) {
            if (client.executable == executable) display = std::string(client.display);
        }
        if (!names.empty()) names += ", ";
        names += display + " (" + executable + ")";
    }
    const bool several = runningClients.size() > 1;
    return std::string(kHidHideBusyMarker) + names +
           (several ? " are holding" : " is holding") +
           " the HidHide control device. Close " +
           (several ? "them" : "it") + " or disable " +
           (several ? "their" : "its") + " HidHide integration, then retry.";
}

std::chrono::milliseconds nextHidHideOpenDelay(
    int failedAttempts,
    std::chrono::milliseconds elapsed,
    std::chrono::milliseconds window) noexcept {
    if (elapsed >= window) return std::chrono::milliseconds(0);
    const int shift = std::clamp(failedAttempts - 1, 0, 3);
    const auto backoff = std::min(std::chrono::milliseconds(100 << shift),
                                  std::chrono::milliseconds(500));
    return std::min(backoff, window - elapsed);
}

bool upperFiltersContainHidHide(const std::vector<std::wstring>& filters) noexcept {
    for (const auto& entry : filters) {
        if (upper(entry) == L"HIDHIDE") return true;
    }
    return false;
}

std::string describeMissingHidHideUpperFilters(
    const std::vector<std::string>& missingClasses) {
    std::string joined;
    for (const auto& name : missingClasses) {
        if (!joined.empty()) joined += ", ";
        joined += name;
    }
    return "HidHide filter driver is not attached to UpperFilters for " +
           (joined.empty() ? std::string("required controller device classes") : joined) +
           ". Physical controller hiding will not take effect and games may see double input "
           "(Xbox + PlayStation prompts flickering, missing haptics). Repair HidHide 1.5.230 "
           "and reconnect your controller (or restart Windows), then retry.";
}

} // namespace detail

} // namespace asb::platform

#endif // _WIN32

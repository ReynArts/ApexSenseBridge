#include "flydigi/ChargingDock.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <hidsdi.h>
#include <hidpi.h>
#include <setupapi.h>
#endif

namespace asb::flydigi {

namespace {

struct Segment {
    double x1;
    double y1;
    double x2;
    double y2;
    double thickness;
};

// Seven-segment style coordinates in LED-grid units: x in column pitches
// around the row centre, y in row indices from the top of the dock. Digits 2,
// 3 and 4 use standard segments; the triangle narrows towards the bottom, so
// the lower vertical strokes step inwards and the bottom bar is shorter.
constexpr Segment kSegmentA{-2.7, 1.15, 2.7, 1.15, 0.80};
constexpr Segment kSegmentB{2.9, 1.7, 2.9, 5.8, 0.78};
constexpr Segment kSegmentC{2.35, 7.0, 2.35, 11.2, 0.78};
constexpr Segment kSegmentD{-2.2, 11.85, 2.2, 11.85, 0.85};
constexpr Segment kSegmentE{-2.35, 7.0, -2.35, 11.2, 0.78};
constexpr Segment kSegmentF{-2.9, 1.7, -2.9, 5.8, 0.78};
constexpr Segment kSegmentG{-2.7, 6.45, 2.7, 6.45, 0.82};

double distanceToSegment(double px, double py, const Segment& segment) noexcept {
    const double dx = segment.x2 - segment.x1;
    const double dy = segment.y2 - segment.y1;
    const double lengthSquared = dx * dx + dy * dy;
    double t = 0.0;
    if (lengthSquared > 0.0) {
        t = ((px - segment.x1) * dx + (py - segment.y1) * dy) / lengthSquared;
        t = std::clamp(t, 0.0, 1.0);
    }
    const double qx = segment.x1 + t * dx;
    const double qy = segment.y1 + t * dy;
    return std::hypot(px - qx, py - qy);
}

bool lit(int digit, double x, double y) noexcept {
    if (digit == 1) {
        // Large centred 1 with a top flag and a wide base.
        constexpr Segment kStem{0.45, 1.15, 0.45, 11.55, 0.90};
        constexpr Segment kFlag{-1.65, 2.15, 0.45, 1.15, 0.80};
        constexpr Segment kBase{-1.95, 11.85, 2.15, 11.85, 0.90};
        return distanceToSegment(x, y, kStem) <= kStem.thickness ||
               distanceToSegment(x, y, kFlag) <= kFlag.thickness ||
               distanceToSegment(x, y, kBase) <= kBase.thickness;
    }
    std::array<const Segment*, 5> segments{};
    std::size_t count = 0;
    switch (digit) {
    case 2:
        segments = {&kSegmentA, &kSegmentB, &kSegmentG, &kSegmentE, &kSegmentD};
        count = 5;
        break;
    case 3:
        segments = {&kSegmentA, &kSegmentB, &kSegmentG, &kSegmentC, &kSegmentD};
        count = 5;
        break;
    case 4:
        segments = {&kSegmentF, &kSegmentG, &kSegmentB, &kSegmentC, nullptr};
        count = 4;
        break;
    default:
        return false;
    }
    for (std::size_t index = 0; index < count; ++index) {
        if (distanceToSegment(x, y, *segments[index]) <= segments[index]->thickness) {
            return true;
        }
    }
    return false;
}

} // namespace

ChargingDockRgb renderChargingDockProfileDigit(int digit) noexcept {
    const int clamped = std::clamp(digit, 1, 4);
    ChargingDockRgb rgb{};
    std::size_t led = 0;
    for (int row = 0; row < kChargingDockRowCount; ++row) {
        const int length = kChargingDockRowLengths[static_cast<std::size_t>(row)];
        for (int col = 0; col < length; ++col) {
            const double x = static_cast<double>(col) -
                             static_cast<double>(length - 1) / 2.0;
            const double y = static_cast<double>(row);
            if (lit(clamped, x, y)) {
                const double t = std::clamp((y - 1.0) / 11.0, 0.0, 1.0);
                rgb[led * 3 + 0] = static_cast<std::uint8_t>(std::lround(150.0 + (45.0 - 150.0) * t));
                rgb[led * 3 + 1] = static_cast<std::uint8_t>(std::lround(225.0 + (120.0 - 225.0) * t));
                rgb[led * 3 + 2] = static_cast<std::uint8_t>(std::lround(255.0 + (255.0 - 255.0) * t));
            }
            ++led;
        }
    }
    return rgb;
}

ChargingDockRgb renderChargingDockOffFrame() noexcept {
    ChargingDockRgb rgb{};
    std::size_t led = 0;
    for (int row = 0; row < kChargingDockRowCount; ++row) {
        const int length = kChargingDockRowLengths[static_cast<std::size_t>(row)];
        for (int col = 0; col < length; ++col) {
            const double x = static_cast<double>(col) -
                             static_cast<double>(length - 1) / 2.0;
            const double y = static_cast<double>(row);
            const double dx = x;
            const double dy = y - 7.5;
            // Power symbol: a ring broken at the top with a vertical stem.
            const bool ring = std::fabs(std::hypot(dx, dy) - 4.15) <= 0.78 &&
                              !(y < 5.4 && std::fabs(x) < 1.55);
            const bool stem = std::fabs(x) <= 0.62 && y >= 1.2 && y <= 7.0;
            if (ring || stem) {
                const double t = std::clamp((y - 2.0) / 9.0, 0.0, 1.0);
                rgb[led * 3 + 0] = static_cast<std::uint8_t>(
                    std::lround(255.0 + (255.0 - 255.0) * t));
                rgb[led * 3 + 1] = static_cast<std::uint8_t>(
                    std::lround(205.0 + (95.0 - 205.0) * t));
                rgb[led * 3 + 2] = static_cast<std::uint8_t>(
                    std::lround(125.0 + (55.0 - 125.0) * t));
            }
            ++led;
        }
    }
    return rgb;
}

std::vector<std::uint8_t> buildChargingDockLightingBlob(
    const ChargingDockRgb& rgb, std::uint8_t brightness, std::uint8_t period) {
    return buildChargingDockLightingBlob(std::vector<ChargingDockRgb>{rgb},
                                         brightness, period);
}

std::vector<std::uint8_t> buildChargingDockLightingBlob(
    const std::vector<ChargingDockRgb>& frames, std::uint8_t brightness,
    std::uint8_t period) {
    if (frames.empty()) {
        return buildChargingDockLightingBlob(ChargingDockRgb{}, brightness, period);
    }
    std::vector<std::uint8_t> blob;
    const std::size_t frameCount = std::clamp<std::size_t>(frames.size(), 1, 255);
    blob.reserve(6 + frameCount * kChargingDockLedCount * 3);
    blob.push_back(static_cast<std::uint8_t>(frameCount));
    blob.push_back(period == 0 ? 1 : period);
    blob.push_back(brightness == 0 ? kChargingDockProfileBrightness
                                   : std::min<std::uint8_t>(brightness, 100));
    blob.push_back(3); // custom mode
    blob.push_back(0); // direction
    blob.push_back(0); // palette size (custom)
    for (std::size_t frame = 0; frame < frameCount; ++frame) {
        const auto& rgb = frames[frame];
        blob.insert(blob.end(), rgb.begin(), rgb.end());
    }
    return blob;
}

struct ChargingDock::Impl {
#ifdef _WIN32
    HANDLE handle = INVALID_HANDLE_VALUE;
    HANDLE ioEvent = nullptr;
    int outputLength = 65;
    int inputLength = 65;
#endif
};

ChargingDock::ChargingDock() : impl_(std::make_unique<Impl>()) {}
ChargingDock::~ChargingDock() { close(); }
ChargingDock::ChargingDock(ChargingDock&&) noexcept = default;
ChargingDock& ChargingDock::operator=(ChargingDock&&) noexcept = default;

#ifdef _WIN32

namespace {

std::string windowsErrorText(const char* what, DWORD code) {
    return std::string(what) + " (Windows error " + std::to_string(code) + ")";
}

struct DockLocation {
    std::wstring path;
    int outputLength = 65;
    int inputLength = 65;
};

bool findChargingDock(DockLocation& out, std::string& error) {
    GUID hidGuid{};
    HidD_GetHidGuid(&hidGuid);
    HDEVINFO devices = SetupDiGetClassDevsW(
        &hidGuid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (devices == INVALID_HANDLE_VALUE) {
        error = windowsErrorText("Enumerating HID interfaces for the charging dock", GetLastError());
        return false;
    }
    bool found = false;
    SP_DEVICE_INTERFACE_DATA interfaceData{};
    interfaceData.cbSize = sizeof(interfaceData);
    for (DWORD index = 0; !found &&
         SetupDiEnumDeviceInterfaces(devices, nullptr, &hidGuid, index, &interfaceData);
         ++index) {
        DWORD required = 0;
        SetupDiGetDeviceInterfaceDetailW(devices, &interfaceData, nullptr, 0, &required, nullptr);
        if (required == 0) continue;
        std::vector<char> buffer(required);
        auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buffer.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!SetupDiGetDeviceInterfaceDetailW(
                devices, &interfaceData, detail, required, nullptr, nullptr)) {
            continue;
        }
        const std::wstring path = detail->DevicePath;
        // Zero access is enough for attributes and caps and never blocks
        // another open handle (Space Station may hold the dock open).
        HANDLE probe = CreateFileW(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                   nullptr, OPEN_EXISTING, 0, nullptr);
        if (probe == INVALID_HANDLE_VALUE) continue;
        HIDD_ATTRIBUTES attributes{};
        attributes.Size = sizeof(attributes);
        const bool matches = HidD_GetAttributes(probe, &attributes) &&
                             attributes.VendorID == 0x37D7 &&
                             attributes.ProductID == 0x6001;
        if (matches) {
            PHIDP_PREPARSED_DATA preparsed = nullptr;
            if (HidD_GetPreparsedData(probe, &preparsed)) {
                HIDP_CAPS caps{};
                if (HidP_GetCaps(preparsed, &caps) == HIDP_STATUS_SUCCESS &&
                    caps.OutputReportByteLength >= 33) {
                    out.path = path;
                    out.outputLength = std::max<int>(65, caps.OutputReportByteLength);
                    out.inputLength = std::max<int>(65, caps.InputReportByteLength);
                    found = true;
                }
                HidD_FreePreparsedData(preparsed);
            }
        }
        CloseHandle(probe);
    }
    SetupDiDestroyDeviceInfoList(devices);
    if (!found) error = "The Flydigi Charging Dock 2 Pro is not connected.";
    return found;
}

constexpr std::size_t kDockReportBytes = 65;

bool waitDockIo(HANDLE handle, HANDLE event, OVERLAPPED& overlapped,
                DWORD timeoutMs, DWORD& transferred, const char* what,
                std::string& error) {
    (void)event;
    const DWORD wait = WaitForSingleObject(overlapped.hEvent, timeoutMs);
    if (wait != WAIT_OBJECT_0) {
        CancelIoEx(handle, &overlapped);
        DWORD ignored = 0;
        GetOverlappedResult(handle, &overlapped, &ignored, TRUE);
        error = std::string(what) + " timed out.";
        return false;
    }
    transferred = 0;
    if (!GetOverlappedResult(handle, &overlapped, &transferred, FALSE)) {
        error = windowsErrorText(what, GetLastError());
        return false;
    }
    return true;
}

bool writeDockReport(HANDLE handle, HANDLE event, const std::uint8_t* data,
                     std::size_t size, std::string& error) {
    std::array<std::uint8_t, kDockReportBytes> report{};
    const auto copySize = std::min(size, report.size());
    std::copy_n(data, copySize, report.begin());
    OVERLAPPED overlapped{};
    overlapped.hEvent = event;
    ResetEvent(event);
    DWORD written = 0;
    const BOOL started = WriteFile(handle, report.data(),
                                   static_cast<DWORD>(report.size()), &written, &overlapped);
    if (!started && GetLastError() != ERROR_IO_PENDING) {
        error = windowsErrorText("Writing to the charging dock", GetLastError());
        return false;
    }
    if (!waitDockIo(handle, event, overlapped, 1000, written,
                    "Writing to the charging dock", error)) {
        return false;
    }
    if (written != report.size()) {
        error = "The charging dock accepted a short report write.";
        return false;
    }
    return true;
}

bool readDockReport(HANDLE handle, HANDLE event, DWORD timeoutMs,
                    std::vector<std::uint8_t>& reply, std::string& error) {
    std::array<std::uint8_t, kDockReportBytes> buffer{};
    OVERLAPPED overlapped{};
    overlapped.hEvent = event;
    ResetEvent(event);
    DWORD read = 0;
    const BOOL started = ReadFile(handle, buffer.data(),
                                  static_cast<DWORD>(buffer.size()), &read, &overlapped);
    if (!started && GetLastError() != ERROR_IO_PENDING) {
        error = windowsErrorText("Reading from the charging dock", GetLastError());
        return false;
    }
    if (!waitDockIo(handle, event, overlapped, timeoutMs, read,
                    "Reading from the charging dock", error)) {
        return false;
    }
    if (read <= 1) {
        error = "The charging dock returned an empty report.";
        return false;
    }
    // Input reports include the report-id byte at [0]; HID framing starts at [1].
    reply.assign(buffer.begin() + 1, buffer.begin() + read);
    return true;
}

} // namespace

bool ChargingDock::open(std::string& error) {
    if (impl_->handle != INVALID_HANDLE_VALUE) return true;
    DockLocation location;
    if (!findChargingDock(location, error)) return false;
    HANDLE handle = CreateFileW(
        location.path.c_str(), GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
        FILE_FLAG_OVERLAPPED, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        error = windowsErrorText("Opening the charging dock", GetLastError());
        return false;
    }
    HANDLE ioEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (ioEvent == nullptr) {
        error = windowsErrorText("Creating the charging dock event", GetLastError());
        CloseHandle(handle);
        return false;
    }
    impl_->handle = handle;
    impl_->ioEvent = ioEvent;
    impl_->outputLength = location.outputLength;
    impl_->inputLength = location.inputLength;
    return true;
}

void ChargingDock::close() noexcept {
    if (!impl_) return;
    if (impl_->handle != INVALID_HANDLE_VALUE) {
        CancelIoEx(impl_->handle, nullptr);
        CloseHandle(impl_->handle);
        impl_->handle = INVALID_HANDLE_VALUE;
    }
    if (impl_->ioEvent != nullptr) {
        CloseHandle(impl_->ioEvent);
        impl_->ioEvent = nullptr;
    }
}

bool ChargingDock::isOpen() const noexcept {
    return impl_ && impl_->handle != INVALID_HANDLE_VALUE;
}

bool ChargingDock::query(std::uint8_t command, std::vector<std::uint8_t>& payload,
                         std::string& error) {
    if (!isOpen()) {
        error = "The charging dock is not open.";
        return false;
    }
    std::array<std::uint8_t, kDockReportBytes> report{};
    report[1] = 0x5A;
    report[2] = 0xA5;
    report[3] = command;
    report[4] = 2;
    report[5] = static_cast<std::uint8_t>(command + 2);
    if (!writeDockReport(impl_->handle, impl_->ioEvent, report.data(),
                         report.size(), error)) {
        return false;
    }
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(1);
    while (std::chrono::steady_clock::now() < deadline) {
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
            deadline - std::chrono::steady_clock::now());
        std::vector<std::uint8_t> reply;
        if (!readDockReport(impl_->handle, impl_->ioEvent,
                            static_cast<DWORD>(std::max<long long>(1, remaining.count())),
                            reply, error)) {
            return false;
        }
        if (reply.size() >= 5 && reply[0] == 0x5A && reply[1] == 0xA5 &&
            reply[2] == command && reply[3] >= 2 && reply.size() >= 3u + reply[3]) {
            std::uint8_t checksum = 0;
            for (std::size_t i = 2; i < 2u + reply[3]; ++i) checksum += reply[i];
            if (checksum != reply[2 + reply[3]]) continue;
            payload.assign(reply.begin() + 4, reply.begin() + 2 + reply[3]);
            return true;
        }
    }
    error = "The charging dock did not answer the LED configuration query.";
    return false;
}

#else

bool ChargingDock::open(std::string& error) {
    error = "The Flydigi Charging Dock 2 Pro is supported on Windows only.";
    return false;
}

void ChargingDock::close() noexcept {}
bool ChargingDock::isOpen() const noexcept { return false; }

bool ChargingDock::query(std::uint8_t, std::vector<std::uint8_t>&, std::string& error) {
    error = "The Flydigi Charging Dock 2 Pro is supported on Windows only.";
    return false;
}

#endif

bool ChargingDock::uploadFrames(const std::vector<ChargingDockRgb>& frames,
                                std::uint8_t brightness, std::uint8_t period,
                                std::string& error) {
    if (frames.empty() || frames.size() > 255) {
        error = "The charging dock animation must have between 1 and 255 frames.";
        return false;
    }
    return uploadLighting(buildChargingDockLightingBlob(frames, brightness, period), error);
}

bool ChargingDock::uploadLighting(const std::vector<std::uint8_t>& blob, std::string& error,
                                  const UploadProgress& progress) {
#ifdef _WIN32
    if (!isOpen()) {
        error = "The charging dock is not open.";
        return false;
    }
    if (blob.size() < 6 || !blob[0] || blob[2] > 100 || blob[3] > 9 || blob[5] > 18 ||
        blob.size() != 6u + 3u * blob[5] + sizeof(ChargingDockRgb) * blob[0]) {
        error = "Invalid dock lighting data.";
        return false;
    }
    constexpr std::size_t kPackBytes = 50;
    const std::size_t total = (blob.size() + kPackBytes - 1) / kPackBytes;
    if (total == 0 || total > 0xFFFF) {
        error = "The charging dock lighting frame is too large.";
        return false;
    }
    auto sendCommand = [&](std::uint8_t command, const std::vector<std::uint8_t>& payload,
                           std::size_t reportSize, DWORD timeoutMs,
                           std::vector<std::uint8_t>& reply, std::string& commandError) {
        std::array<std::uint8_t, kDockReportBytes> report{};
        report[1] = 0x5A;
        report[2] = 0xA5;
        report[3] = command;
        report[4] = static_cast<std::uint8_t>(2 + payload.size());
        std::copy(payload.begin(), payload.end(), report.begin() + 5);
        std::uint8_t checksum = 0;
        for (std::size_t index = 3; index < 3 + 2 + payload.size(); ++index) {
            checksum = static_cast<std::uint8_t>(checksum + report[index]);
        }
        report[3 + 2 + payload.size()] = checksum;
        if (!writeDockReport(impl_->handle, impl_->ioEvent, report.data(),
                             reportSize + 1, commandError)) {
            return false;
        }
        const auto deadline = std::chrono::steady_clock::now() +
                              std::chrono::milliseconds(timeoutMs);
        while (std::chrono::steady_clock::now() < deadline) {
            const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
                deadline - std::chrono::steady_clock::now());
            if (!readDockReport(impl_->handle, impl_->ioEvent,
                                static_cast<DWORD>(std::max<long long>(
                                    1, remaining.count())),
                                reply, commandError)) {
                return false;
            }
            if (reply.size() >= 5 && reply[0] == 0x5A && reply[1] == 0xA5 &&
                reply[2] == command) {
                if (command == 97 && !dockUploadStartAccepted(reply)) {
                    commandError = "Dock rejected lighting upload.";
                    return false;
                }
                if (command == 98 && (reply.size() < 10 || reply[3] != 7 ||
                    !std::equal(payload.begin(), payload.begin() + 4, reply.begin() + 4) ||
                    reply[8] != 0)) {
                    commandError = "Dock rejected lighting packet.";
                    return false;
                }
                return true;
            }
        }
        commandError = "The charging dock did not acknowledge lighting command " +
                       std::to_string(static_cast<unsigned>(command)) + ".";
        return false;
    };

    std::vector<std::uint8_t> startPayload{
        0x0A, 0, 0,
        static_cast<std::uint8_t>((total >> 8) & 0xFF),
        static_cast<std::uint8_t>(total & 0xFF),
    };
    std::vector<std::uint8_t> reply;
    if (!sendCommand(97, startPayload, 32, 1000, reply, error)) return false;
    int lastPercent = 0;
    if (progress) progress(lastPercent);
    for (std::size_t index = 0; index < total; ++index) {
        const auto begin = index * kPackBytes;
        const auto end = std::min(blob.size(), begin + kPackBytes);
        std::vector<std::uint8_t> payload;
        payload.reserve(5 + (end - begin));
        payload.push_back(static_cast<std::uint8_t>((total >> 8) & 0xFF));
        payload.push_back(static_cast<std::uint8_t>(total & 0xFF));
        payload.push_back(static_cast<std::uint8_t>((index >> 8) & 0xFF));
        payload.push_back(static_cast<std::uint8_t>(index & 0xFF));
        payload.push_back(static_cast<std::uint8_t>(end - begin));
        payload.insert(payload.end(), blob.begin() + static_cast<std::ptrdiff_t>(begin),
                       blob.begin() + static_cast<std::ptrdiff_t>(end));
        bool acknowledged = false;
        for (int attempt = 0; attempt < 3 && !acknowledged; ++attempt) {
            std::string packError;
            acknowledged = sendCommand(98, payload, 64, 600, reply, packError);
            if (!acknowledged) error = packError;
        }
        if (!acknowledged) {
            error = "The charging dock stopped responding at lighting pack " +
                    std::to_string(index + 1) + " of " + std::to_string(total) + ".";
            return false;
        }
        const int percent = static_cast<int>((index + 1) * 100 / total);
        if (progress && percent != lastPercent) {
            lastPercent = percent;
            progress(percent);
        }
    }
    return true;
#else
    (void)blob;
    (void)progress;
    error = "The Flydigi Charging Dock 2 Pro is supported on Windows only.";
    return false;
#endif
}

bool ChargingDock::uploadRgb(const ChargingDockRgb& rgb, std::uint8_t brightness,
                             std::string& error) {
    return uploadFrames(std::vector<ChargingDockRgb>{rgb}, brightness, 1, error);
}

bool ChargingDock::uploadProfileSlot(int slot, std::string& error) {
    if (slot < 1 || slot > 4) {
        error = "The charging dock profile digit must be between 1 and 4.";
        return false;
    }
    return uploadRgb(renderChargingDockProfileDigit(slot),
                     kChargingDockProfileBrightness, error);
}

} // namespace asb::flydigi

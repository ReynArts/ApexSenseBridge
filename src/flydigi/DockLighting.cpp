#include "flydigi/DockLighting.h"
#include "flydigi/DockPresets.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <numbers>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace asb::flydigi {
namespace {

using Byte = std::uint8_t;
using View = std::span<const Byte>;
using Rgb = std::array<Byte, 3>;
namespace fs = std::filesystem;

bool validConfig(View c) {
    return c.size() >= 5 && c[0] <= 9 && c[1] <= 100 && c[4] <= 18 &&
           c.size() == 5u + c[4] * 3u;
}

DockBytes header(View c) {
    DockBytes result{0, c[2], c[1], c[0], c[3], c[4]};
    result.insert(result.end(), c.begin() + 5, c.end());
    return result;
}

Rgb hue(double turns) {
    Rgb rgb{};
    for (int i = 0; i < 3; ++i) {
        double phase = std::fmod(turns * 6 + 6 - 2 * i, 6.);
        rgb[i] = static_cast<Byte>(std::lround(255 * std::clamp(std::abs(phase - 3) - 1, 0., 1.)));
    }
    return rgb;
}

// Space Station stores its default artwork and optional local animation frames
// as length-delimited protobuf messages. Only visit the lighting/frame/RGB fields.
bool varint(View& data, unsigned& result) {
    result = 0;
    for (int shift = 0; shift <= 28 && !data.empty(); shift += 7) {
        unsigned b = data.front();
        data = data.subspan(1);
        if (shift == 28 && b > 15) return false;
        result |= (b & 127) << shift;
        if (b < 128) return true;
    }
    return false;
}

template<class Visitor>
bool fields(View data, Visitor visit) {
    while (!data.empty()) {
        unsigned tag, value;
        if (!varint(data, tag) || tag < 8 || !varint(data, value)) return false;
        if ((tag & 7) == 0) {
            if (!visit(tag >> 3, value, View{})) return false;
        } else if ((tag & 7) == 2 && value <= data.size()) {
            if (!visit(tag >> 3, 0, data.first(value))) return false;
            data = data.subspan(value);
        } else return false;
    }
    return true;
}

bool decodeFrame(View frame, DockBytes& result) {
    const auto start = result.size();
    return fields(frame, [&](unsigned field, unsigned, View pixel) {
        if (field != 2) return true;
        Rgb color{};
        if (!fields(pixel, [&](unsigned channel, unsigned value, View) {
            if (channel > 3 || value > 255) return false;
            color[channel - 1] = static_cast<Byte>(value);
            return true;
        })) return false;
        result.insert(result.end(), color.begin(), color.end());
        return result.size() - start <= sizeof(ChargingDockRgb);
    }) && result.size() - start == sizeof(ChargingDockRgb);
}
} // namespace

DockBytes readDockMapping(View mapping, View config) {
    if (!validConfig(config)) return {};
    auto result = header(config);
    bool found = false;
    const bool ok = fields(mapping, [&](unsigned field, unsigned, View lighting) {
        if (field != 7) return true;
        if (found) return false;
        found = true;
        unsigned mode = 0, period = 0, brightness = 0;
        if (!fields(lighting, [&](unsigned id, unsigned value, View frame) {
            if (id == 1) mode = value;
            if (id == 2) period = value;
            if (id == 3) brightness = value;
            if (id == 7) {
                if (result[0] == 255 || !decodeFrame(frame, result)) return false;
                ++result[0];
            }
            return true;
        })) return false;
        return mode == config[0] && (mode == 2 ||
               (period == config[2] && brightness == config[1]));
    });
    return ok && result[0] ? result : DockBytes{};
}

DockBytes renderDockEffect(View c) {
    if (!validConfig(c)) return {};
    const int mode = c[0], direction = c[3];
    if (mode == 2 || mode == 3) return {}; // Stored image / custom animation
    if ((mode == 1 || mode == 5 || mode == 9) && !c[4]) return {};
    if ((mode == 4 || mode == 7) && c[4] < 2) return {};
    auto result = header(c);
    // Breath uses a progressively faster fade followed by its mirror.
    std::vector<Rgb> fade;
    if (mode == 5) {
        Rgb color{c[5], c[6], c[7]};
        fade.push_back(color);
        for (int step = 1; color != Rgb{}; ++step) {
            for (auto& ch : color) ch = static_cast<Byte>(ch * (50 - step) / 50);
            fade.push_back(color);
        }
        for (int i = static_cast<int>(fade.size()) - 2; i > 0; --i) fade.push_back(fade[i]);
    }
    result[0] = mode <= 1 ? 1 : mode == 5 ? static_cast<Byte>(fade.size()) : 50;
    result.reserve(result.size() + result[0] * sizeof(ChargingDockRgb));
    constexpr double tau = 2 * std::numbers::pi;
    constexpr double rowPitch = std::numbers::sqrt3 / 2;
    const double radius = std::hypot(6.5, 8 * rowPitch);
    for (int f = 0; f < result[0]; ++f) {
        const double time = f / 50.;
        for (int row = 0; row < kChargingDockRowCount; ++row) {
            int width = kChargingDockRowLengths[row];
            for (int col = 0; col < width; ++col) {
                const double x = col - (width - 1) * .5, y = (row - 8) * rowPitch;
                const bool vertical = direction == 3 || direction == 4;
                const int pos = vertical ? row : col, count = vertical ? 16 : width;
                const bool reverse = direction == 4 || direction == 2;
                Rgb color{};
                if (mode == 5) color = fade[f];
                else if (mode == 6 || mode == 8) {
                    const double offset = static_cast<double>(pos) / count;
                    color = hue(time + (mode == 6 ? 0 : reverse ? offset : 1 - offset));
                } else if (mode != 0) {
                    double mix = 0, intensity = 1;
                    if (mode == 4)
                        mix = 1 - std::abs(2 * std::fmod(time + std::atan2(y, x) / tau + 1.5, 1.) - 1);
                    if (mode == 7) {
                        mix = static_cast<double>(reverse ? count - 1 - pos : pos) / (count - 1);
                        intensity = .5 + .5 * std::sin(tau * time + .3 * (reverse ? pos : count - 1 - pos));
                    }
                    if (mode == 9)
                        intensity = .5 + .5 * std::sin(tau * time - 10 * std::hypot(x, y) / radius);
                    for (int ch = 0; ch < 3; ++ch) {
                        const int a = c[5 + ch], b = c[4] > 1 ? c[8 + ch] : a;
                        color[ch] = static_cast<Byte>(std::lround(std::round(a + (b - a) * mix) * intensity));
                    }
                }
                result.insert(result.end(), color.begin(), color.end());
            }
        }
    }
    return result;
}

namespace {
fs::path directory() {
    return defaultDockPresetsPath().parent_path();
}

DockBytes readBytes(const fs::path& path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input) return {};
    const std::streamoff length = input.tellg();
    if (length <= 0 || length > 2 * 1024 * 1024) return {};
    DockBytes bytes(static_cast<std::size_t>(length));
    input.seekg(0);
    if (!input.read(reinterpret_cast<char*>(bytes.data()), length)) return {};
    return bytes;
}

// One writer across the idle helper, in-game bridge and editor preview.
struct LightingLock {
#ifdef _WIN32
    HANDLE handle = CreateMutexW(nullptr, FALSE, L"Local\\ApexSenseBridge.DockLighting.v1");
    DWORD result = handle ? WaitForSingleObject(handle, 15000) : WAIT_FAILED;
    bool held = result == WAIT_OBJECT_0 || result == WAIT_ABANDONED;
    ~LightingLock() {
        if (held) ReleaseMutex(handle);
        if (handle) CloseHandle(handle);
    }
#else
    bool held = false;
#endif
};

bool saveBytes(const fs::path& path, const DockBytes& bytes) {
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    if (ec) return false;
    auto temp = path;
    temp += ".tmp";
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    out.close();
    if (!out) return false;
    fs::rename(temp, path, ec);
    return !ec;
}

struct State {
    std::string uid;
    DockBytes config;
    fs::path path;
    DockBytes saved;

    bool load(DockLightingTransport& dock, std::string& error) {
        DockBytes id;
        if (directory().empty() || !dock.query(4, id, error) || id.size() < 15 ||
            !dock.query(20, config, error) || !validConfig(config)) {
            if (error.empty()) error = "Cannot read the dock identity or active lighting.";
            return false;
        }
        constexpr char hex[] = "0123456789abcdef";
        for (int i = 2; i < 15; ++i) {
            uid += hex[id[i] >> 4];
            uid += hex[id[i] & 15];
        }
        path = directory() / ("dock_restore_" + uid + ".bin");
        saved = readBytes(path);
        return true;
    }

    bool stillShowingProfile() const {
        // Prefix is the brightness and period of our most recent custom upload.
        return saved.size() >= 8 && config[0] == 3 && config[4] == 0 &&
               config[1] == saved[0] && config[2] == saved[1];
    }

    // Starting a transfer freezes playback before the reported mode changes.
    // If the transfer stopped there, re-send the saved frames on disable.
    bool reportsOriginalLighting() const {
        return saved.size() >= 8 && saved[5] == config[0] && saved[4] == config[1] &&
               saved[3] == config[2] && saved[6] == config[3] && saved[7] == config[4] &&
               saved.size() >= 8u + 3u * config[4] &&
               std::equal(config.begin() + 5, config.end(), saved.begin() + 8);
    }

    DockBytes original(DockLightingTransport& dock) const {
        if (stillShowingProfile()) return {saved.begin() + 2, saved.end()};
        if (config[0] != 2 && config[0] != 3) return renderDockEffect(config);
        if (config[0] == 3) {
            // The Tray extracts the latest verified web animation for this UID.
            const auto web = directory() / ("dock_web_" + uid + ".bin");
            std::error_code ec;
            const auto written = fs::last_write_time(web, ec);
            if (!ec && fs::file_time_type::clock::now() - written < std::chrono::seconds(60)) {
                auto blob = readBytes(web);
                if (blob.size() >= 6 && blob[0] && blob[1] == config[2] &&
                    blob[2] == config[1] && blob[3] == config[0] && blob[4] == config[3] &&
                    blob[5] == config[4] &&
                    blob.size() == 6u + 3u * blob[5] + sizeof(ChargingDockRgb) * blob[0] &&
                    std::equal(config.begin() + 5, config.end(), blob.begin() + 6))
                    return blob;
            }
        }
#ifdef _WIN32
        DockBytes details;
        std::string ignored;
        if (config[0] == 3 || (dock.query(1, details, ignored) && details.size() >= 3)) {
            for (const auto* variable : {L"ProgramFiles", L"ProgramFiles(x86)"}) {
                wchar_t buffer[1024]{};
                auto size = GetEnvironmentVariableW(variable, buffer, 1024);
                if (!size || size >= 1024) continue;
                auto base = fs::path(buffer) / L"Flydigi Space Station/Configs/Charger/cd2";
                if (config[0] == 2) {
                    const auto file = "default_mapping_" + std::to_string(details[2]) + ".dat";
                    auto blob = readDockMapping(readBytes(base / "default" / file), config);
                    if (!blob.empty()) return blob;
                } else {
                    auto blob = readDockMapping(readBytes(base / "cache" / (uid + ".dat")), config);
                    if (!blob.empty()) return blob;
                }
            }
        }
#else
        (void)dock;
#endif
        return {};
    }
};
} // namespace

bool dockSyncDisabled() {
    std::error_code ec;
    return fs::exists(directory() / "dock_profile_sync.disabled", ec);
}

bool showDockLighting(DockLightingTransport& dock, const DockBytes& blob, bool preview,
                      std::string& error) {
    if (blob.size() < 6 || !blob[0] || blob[3] != 3 || blob[5] ||
        blob.size() != 6u + sizeof(ChargingDockRgb) * blob[0]) {
        error = "Invalid dock preset.";
        return false;
    }
    LightingLock lock;
    if (!lock.held) { error = "The dock is busy."; return false; }
    if (dockSyncDisabled()) {
        if (preview) return dock.uploadLighting(blob, error);
        error = "Dock profile sync disabled.";
        return false;
    }
    State state;
    if (!state.load(dock, error)) return false;
    const auto unavailable = directory() / "dock_profile_sync.needs_preset";
    std::error_code ec;
    auto original = state.original(dock);
    if (original.empty()) {
        // A custom GIF supplied by the web UI is not readable over HID.
        original = readBytes(directory() / "dock_fallback.bin");
        if (original.size() < 6 || !original[0] || original[3] != 3 || original[5] ||
            original.size() != 6u + sizeof(ChargingDockRgb) * original[0]) {
            if (preview || !fs::exists(unavailable, ec)) {
                std::ofstream(unavailable).put('1');
                error = "No recoverable lighting frames. Choose a fallback preset in dock settings.";
            }
            return false;
        }
    }
    fs::remove(unavailable, ec);
    original.insert(original.begin(), {blob[2], blob[1]});
    if (original != state.saved && !saveBytes(state.path, original)) {
        error = "Could not save the previous dock lighting.";
        return false;
    }
    // The Tray can switch sync off while a slow identity/config read is in flight.
    if (dockSyncDisabled()) {
        if (state.stillShowingProfile()) saveBytes(state.path, state.saved);
        else fs::remove(state.path, ec);
        error = "Dock profile sync disabled.";
        return false;
    }
    if (dock.uploadLighting(blob, error)) return true;
    // Keep the older ownership marker when a failed transfer left the previous
    // profile on the dock. A missing ACK does not necessarily mean it failed.
    DockBytes current;
    std::string ignored;
    if (state.stillShowingProfile() && dock.query(20, current, ignored) &&
        current == state.config) saveBytes(state.path, state.saved);
    return false;
}

bool restoreDockLighting(DockLightingTransport& dock, std::string& error,
                         const DockLightingTransport::UploadProgress& progress) {
    LightingLock lock;
    if (!lock.held) { error = "The dock is busy."; return false; }
    if (!dockSyncDisabled()) return true; // Re-enabled before the restore ran.
    State state;
    if (!state.load(dock, error)) return false;
    if (state.saved.empty()) return true;
    // Leave newer changes from Space Station alone.
    if ((state.stillShowingProfile() || state.reportsOriginalLighting()) &&
        !dock.uploadLighting({state.saved.begin() + 2, state.saved.end()}, error, progress)) return false;
    std::error_code ec;
    fs::remove(state.path, ec);
    if (ec) { error = ec.message(); return false; }
    return true;
}
} // namespace asb::flydigi

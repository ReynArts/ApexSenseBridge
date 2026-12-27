#include "flydigi/Apex5Device.h"
#include "flydigi/Apex6Lighting.h"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string_view>
#include <thread>

namespace {
using namespace asb::flydigi;
using namespace std::chrono_literals;
using Bytes = std::vector<std::uint8_t>;
std::atomic_bool cancelled{false};

BOOL WINAPI stopPreview(DWORD event) {
    if (event != CTRL_C_EVENT && event != CTRL_BREAK_EVENT) return FALSE;
    cancelled = true;
    return TRUE;
}

int fail(const std::string& message) {
    std::cerr << "Gradient preview: " << message << '\n';
    return 1;
}

int run(std::string_view action) {
    std::string error;
    auto devices = Apex5Device::findCandidates(error);
    std::erase_if(devices, [](const auto& d) {
        return !apex6::isProduct(d.vendorId, d.productId) || d.usagePage != apex6::kUsagePage;
    });
    if (devices.size() != 1) return fail("Connect exactly one Apex 6 Pro. " + error);
    auto pad = Apex5Device::open(devices.front(), error);
    if (!pad || !pad->verifyIdentity(error)) return fail(error);
    const auto& id = pad->identity();
    if (!id || !id->isApex6() || !apex6::isProDeviceType(id->deviceType()))
        return fail("This is not an Apex 6 Pro.");
    std::cout << id->describe() << std::endl;

    ProfileStatus profile;
    if (!pad->readProfileStatus(profile, error)) return fail(error);
    const auto read = [&](Bytes& bytes) {
        ProfileStatus status;
        if (!pad->readApex6Ram(apex6::kRamLighting, bytes, error) ||
            !pad->readProfileStatus(status, error)) return false;
        if (status.rawSlot == profile.rawSlot) return true;
        error = "Profile changed. Return to the original profile before restoring.";
        return false;
    };
    Bytes current;
    if (!read(current)) return fail(error);
    auto config = apex6::parseLightingRam(current);
    if (!config || current[8] != 2 || current[9] != 0) return fail("Unsupported LGHT block.");
    std::cout << "Slot " << unsigned(profile.slot) + 1 << ", mode " << unsigned(config->mode)
              << ", brightness " << int(config->brightness.value_or(0))
              << ", CRC32 " << std::hex << apex6::crc32(current) << std::dec << std::endl;
    if (action == "--read") return 0;

    const auto backup = std::filesystem::path("apex6-gradient-slot-" +
        std::to_string(unsigned(profile.rawSlot) + 1) + ".bin");
    const bool restoring = action == "--restore";
    if (!restoring && !std::filesystem::exists(backup)) {
        std::ofstream out(backup, std::ios::binary);
        out.write(reinterpret_cast<const char*>(current.data()), current.size());
        out.close();
        if (!out) return fail("Cannot save the original lighting.");
    }
    std::ifstream in(backup, std::ios::binary);
    if (!in || std::filesystem::file_size(backup) > apex6::kRamMaximumSize)
        return fail("Missing or invalid lighting backup.");
    const Bytes original(std::istreambuf_iterator<char>{in}, {});
    config = apex6::parseLightingRam(original);
    if (!config || original[8] != 2 || original[9] != 0 || (!restoring && original != current))
        return fail("Backup does not match. Use a separate working directory for a new preview.");
    std::cout << "Backup: " << std::filesystem::absolute(backup) << std::endl;
    const auto level = std::clamp<int>(config->brightness.value_or(25), 10, 100);
    const auto preview = apex6::buildTwoColorGradientRam(
        {255, 0, 0}, {0, 0, 255}, static_cast<std::uint8_t>(level), 0, config->vibration);
    if (!restoring) {
        if (cancelled || preview == original) return fail("Cancelled or already set.");
        const bool acknowledged = pad->writeApex6Ram(apex6::kRamLighting, preview, error);
        if (!acknowledged) std::cerr << "Write warning: " << error << std::endl;
        if (!read(current)) return fail(error + " Check the pad and run --restore.");
        if (current != preview) return fail("Preview readback mismatch. Backup retained.");
        std::cout << "Verified red/blue, speed 0. Preview for 60 s. Keep the profile active." << std::endl;
        const auto end = std::chrono::steady_clock::now() + 60s;
        while (!cancelled && std::chrono::steady_clock::now() < end)
            std::this_thread::sleep_for(100ms);
        if (!read(current)) return fail(error + " Check the pad and run --restore.");
    }
    // Never overwrite an unrelated edit made during the preview.
    if (current != original) {
        if (current != preview) return fail("Lighting changed externally. Backup retained.");
        if (!pad->writeApex6Ram(apex6::kRamLighting, original, error))
            std::cerr << "Restore warning: " << error << std::endl;
        if (!read(current) || current != original) return fail("Restore unverified. Run --restore. " + error);
    }
    std::cout << "Restored and verified the original lighting." << std::endl;
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    const std::string_view action = argc == 2 ? argv[1] : "";
    if (action != "--preview" && action != "--read" && action != "--restore")
        return fail("Use --read, --preview or --restore from the same directory.");
    // Let the tray helpers finish any pending restore and yield the controller.
    HANDLE marker = CreateMutexW(nullptr, FALSE, L"Local\\ApexSenseBridge.BridgeEngine.v1");
    if (!marker || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (marker) CloseHandle(marker);
        return fail("Cannot reserve the controller. Stop the bridge first.");
    }
    SetConsoleCtrlHandler(stopPreview, TRUE);
    std::this_thread::sleep_for(2500ms);
    const int result = run(action);
    CloseHandle(marker);
    return result;
}

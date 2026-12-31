#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "dualsense/VirtualDualSense.h"
#include "dualsense/XboxPadState.h"
#include "platform/windows/WindowsVirtualDualSenseBackends.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace asb::dualsense {
namespace {

using ViiperHandle = std::uintptr_t;
using ViiperBool = std::uint8_t;

struct ServerConfig {
    char* address;
    std::uint64_t connectionTimeoutMilliseconds;
    std::uint64_t deviceHandlerConnectTimeoutMilliseconds;
    std::uint32_t writeBatchFlushIntervalMilliseconds;
};

struct DeviceState {
    std::uint32_t buttons;
    std::uint8_t leftTrigger;
    std::uint8_t rightTrigger;
    std::int16_t leftX;
    std::int16_t leftY;
    std::int16_t rightX;
    std::int16_t rightY;
    std::uint8_t reserved[6];
};
static_assert(sizeof(DeviceState) == 20);

using RumbleCallback = void(__cdecl*)(ViiperHandle, std::uint8_t, std::uint8_t);
using NewServer = ViiperBool(__cdecl*)(ServerConfig*, ViiperHandle*, void*);
using CloseServer = ViiperBool(__cdecl*)(ViiperHandle);
using CreateBus = ViiperBool(__cdecl*)(ViiperHandle, std::uint32_t*);
using RemoveBus = ViiperBool(__cdecl*)(ViiperHandle, std::uint32_t);
using CreateDevice = ViiperBool(__cdecl*)(ViiperHandle, ViiperHandle*, std::uint32_t, ViiperBool,
                                          std::uint16_t, std::uint16_t, std::uint8_t);
using SetState = ViiperBool(__cdecl*)(ViiperHandle, DeviceState);
using SetRumbleCallback = ViiperBool(__cdecl*)(ViiperHandle, RumbleCallback);
using RemoveDevice = ViiperBool(__cdecl*)(ViiperHandle);
using PatchVersion = std::uint32_t(__cdecl*)();

std::filesystem::path defaultLibrary() {
    std::vector<wchar_t> buffer(32768);
    const DWORD length =
        GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (length == 0 || length >= buffer.size()) return L"libVIIPER.dll";
    return std::filesystem::path(std::wstring(buffer.data(), length)).parent_path() /
           L"libVIIPER.dll";
}

class LibViiperVirtualXbox360 final : public VirtualDualSense {
public:
    explicit LibViiperVirtualXbox360(VirtualDualSenseOptions options)
        : options_(std::move(options)) {}

    ~LibViiperVirtualXbox360() override { close(); }

    bool open(std::string& error, FeedbackHandler handler) override {
        close();
        if (libViiperCleanupFailed()) {
            error = kLibViiperCleanupFailedMessage;
            return false;
        }
        inputUpdates_ = 0;
        outputReports_ = 0;
        rumbleReports_ = 0;
        const auto path =
            options_.viiperLibrary.empty() ? defaultLibrary() : options_.viiperLibrary;
        library_ = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (!library_) {
            error = "Could not load integrated libVIIPER.dll (Win32 error " +
                    std::to_string(GetLastError()) + ").";
            return false;
        }
        if (!resolveAll(error)) return false;

        char address[] = ":0";
        ServerConfig config{address, 30000, 5000, 1};
        if (!newServer_(&config, &server_, nullptr) || server_ == 0) {
            return failOpen("Integrated libVIIPER could not start its in-process USB server.", error);
        }
        if (!createBus_(server_, &bus_) || bus_ == 0) {
            return failOpen("Integrated libVIIPER could not create a virtual USB bus.", error);
        }
        if (!createDevice_(server_, &device_, bus_, 1, 0, 0, 0) || device_ == 0) {
            return failOpen("Integrated libVIIPER could not create or attach the virtual Xbox "
                            "controller. Verify the usbip-win2 UDE driver.", error);
        }
        {
            std::lock_guard lock(callbackMutex());
            handler_ = std::move(handler);
            active() = this;
        }
        if (!setRumbleCallback_(device_, &LibViiperVirtualXbox360::onRumble)) {
            return failOpen("Integrated libVIIPER could not enable Xbox vibration feedback.", error);
        }
        const auto patchVersion =
            reinterpret_cast<PatchVersion>(GetProcAddress(library_, "GetVIIPERASBPatchVersion"));
        backendVersion_ = "libVIIPER v0.9.0" +
            (patchVersion ? "-asb" + std::to_string(patchVersion()) : std::string{}) +
            " (integrated, Xbox 360)";
        connected_ = true;
        return updateInput({}, error);
    }

    void close() noexcept override {
        connected_ = false;
        if (device_ != 0 && setRumbleCallback_) (void)setRumbleCallback_(device_, nullptr);
        {
            std::lock_guard lock(callbackMutex());
            if (active() == this) active() = nullptr;
            handler_ = {};
        }
        if (device_ != 0 && !removeDevice_(device_)) {
            std::cerr << "VIIPER: the virtual Xbox controller could not be detached.\n";
        }
        if (bus_ != 0 && !removeBus_(server_, bus_)) {
            std::cerr << "VIIPER: the virtual USB bus could not be removed.\n";
        }
        if (server_ != 0 && !closeServer_(server_)) {
            reportLibViiperCleanupFailure();
            std::cerr << "VIIPER: the virtual USB server could not be closed.\n";
        }
        device_ = 0;
        bus_ = 0;
        server_ = 0;
        library_ = nullptr;
    }

    bool updateInput(const DualSenseInputState& state, std::string& error) override {
        const auto pad = buildXboxPadState(state);
        DeviceState raw{};
        raw.buttons = pad.buttons;
        raw.leftTrigger = pad.leftTrigger;
        raw.rightTrigger = pad.rightTrigger;
        raw.leftX = pad.leftX;
        raw.leftY = pad.leftY;
        raw.rightX = pad.rightX;
        raw.rightY = pad.rightY;
        std::lock_guard lock(inputMutex_);
        if (!connected_ || !setState_(device_, raw)) {
            error = "The virtual Xbox controller input is not connected.";
            return false;
        }
        ++inputUpdates_;
        error.clear();
        return true;
    }

    [[nodiscard]] bool connected() const noexcept override { return connected_; }

    VirtualDualSenseStats stats() const override {
        VirtualDualSenseStats result{};
        result.connected = connected_;
        result.inputUpdates = inputUpdates_;
        result.outputReports = outputReports_;
        result.rumbleReports = rumbleReports_;
        result.backendVersion = backendVersion_;
        return result;
    }

private:
    static std::mutex& callbackMutex() {
        static std::mutex mutex;
        return mutex;
    }

    static LibViiperVirtualXbox360*& active() {
        static LibViiperVirtualXbox360* instance = nullptr;
        return instance;
    }

    static void __cdecl onRumble(ViiperHandle, std::uint8_t left, std::uint8_t right) noexcept {
        std::lock_guard lock(callbackMutex());
        auto* self = active();
        if (!self) return;
        ++self->outputReports_;
        ++self->rumbleReports_;
        try {
            if (self->handler_) self->handler_(xboxRumbleFeedback(left, right));
        } catch (...) {
        }
    }

    bool failOpen(const char* message, std::string& error) {
        error = message;
        close();
        return false;
    }

    template <typename Function>
    bool resolve(const char* name, Function& function, std::string& error) {
        function = reinterpret_cast<Function>(GetProcAddress(library_, name));
        if (function) return true;
        error = std::string("Integrated libVIIPER is missing the required ") + name + " export.";
        return false;
    }

    bool resolveAll(std::string& error) {
        return resolve("NewUSBServerASBLoopback", newServer_, error) &&
               resolve("CloseUSBServer", closeServer_, error) &&
               resolve("CreateUSBBus", createBus_, error) &&
               resolve("RemoveUSBBus", removeBus_, error) &&
               resolve("CreateXbox360Device", createDevice_, error) &&
               resolve("SetXbox360DeviceState", setState_, error) &&
               resolve("SetXbox360RumbleCallback", setRumbleCallback_, error) &&
               resolve("RemoveXbox360Device", removeDevice_, error);
    }

    VirtualDualSenseOptions options_;
    HMODULE library_ = nullptr;
    ViiperHandle server_ = 0;
    ViiperHandle device_ = 0;
    std::uint32_t bus_ = 0;
    NewServer newServer_ = nullptr;
    CloseServer closeServer_ = nullptr;
    CreateBus createBus_ = nullptr;
    RemoveBus removeBus_ = nullptr;
    CreateDevice createDevice_ = nullptr;
    SetState setState_ = nullptr;
    SetRumbleCallback setRumbleCallback_ = nullptr;
    RemoveDevice removeDevice_ = nullptr;
    FeedbackHandler handler_;
    std::string backendVersion_;
    std::mutex inputMutex_;
    std::atomic_bool connected_{false};
    std::atomic_uint64_t inputUpdates_{0};
    std::atomic_uint64_t outputReports_{0};
    std::atomic_uint64_t rumbleReports_{0};
};

} // namespace

std::unique_ptr<VirtualDualSense> createVirtualXbox360(VirtualDualSenseOptions options) {
    return std::make_unique<LibViiperVirtualXbox360>(std::move(options));
}

} // namespace asb::dualsense

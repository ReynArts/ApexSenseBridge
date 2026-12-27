#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "platform/windows/WindowsVirtualDualSenseBackends.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace asb::dualsense {
namespace {

using ViiperHandle = std::uintptr_t;
using ViiperBool = std::uint8_t;

struct USBServerConfig {
    char* address;
    std::uint64_t connectionTimeoutMilliseconds;
    std::uint64_t deviceHandlerConnectTimeoutMilliseconds;
    std::uint32_t writeBatchFlushIntervalMilliseconds;
};

// Layout of DSMetaState in libVIIPER's C API (lib/viiper/dualsense.go).
// Steam/SDL identify PlayStation pads by the pairing MAC (feature report 0x09)
// and the serial (feature report 0x81); the libVIIPER C API creates the device
// directly without the TCP API's duplicate-serial dedupe, so every child
// process must provide its own identity or Steam merges both virtual pads.
struct DSMetaState {
    const char* serialNumber;
    const char* macAddress;
    const char* board;
    std::uint8_t batteryStatus;
    double temperatureCelsius;
    double batteryVoltage;
    const char* shellColor;
};

using RawOutputCallback = void(__cdecl*)(std::uintptr_t,
                                         const std::uint8_t*,
                                         std::uint32_t);
using NewUSBServerFn = ViiperBool(__cdecl*)(USBServerConfig*, ViiperHandle*, void*);
using CloseUSBServerFn = ViiperBool(__cdecl*)(ViiperHandle);
using CreateUSBBusFn = ViiperBool(__cdecl*)(ViiperHandle, std::uint32_t*);
using RemoveUSBBusFn = ViiperBool(__cdecl*)(ViiperHandle, std::uint32_t);
using CreateDualSenseDeviceFn = ViiperBool(__cdecl*)(ViiperHandle,
                                                     ViiperHandle*,
                                                     std::uint32_t,
                                                     ViiperBool,
                                                     std::uint16_t,
                                                     std::uint16_t,
                                                     void*);
using SetDualSenseASBInputStateFn = ViiperBool(__cdecl*)(ViiperHandle,
                                                        const std::uint8_t*,
                                                        std::uint32_t);
using SetDualSenseASBRawOutputCallbackFn = ViiperBool(__cdecl*)(
    ViiperHandle,
    RawOutputCallback,
    std::uintptr_t);
using SetDualSenseASBMicrophoneAudioFn = ViiperBool(__cdecl*)(
    ViiperHandle,
    const std::uint8_t*,
    std::uint32_t);
using GetDualSenseASBMicrophoneActiveFn = ViiperBool(__cdecl*)(ViiperHandle);
using RemoveDualSenseDeviceFn = ViiperBool(__cdecl*)(ViiperHandle);
using GetASBPatchVersionFn = std::uint32_t(__cdecl*)();

std::filesystem::path executableDirectory() {
    std::vector<wchar_t> buffer(32768);
    const DWORD length = GetModuleFileNameW(nullptr,
                                            buffer.data(),
                                            static_cast<DWORD>(buffer.size()));
    if (length == 0 || length >= buffer.size()) {
        return std::filesystem::current_path();
    }
    return std::filesystem::path(std::wstring(buffer.data(), length)).parent_path();
}

bool regularFileExists(const std::filesystem::path& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
           (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

std::string win32ErrorMessage(DWORD code) {
    std::ostringstream message;
    message << "Win32 error " << code;
    return message.str();
}

std::uint64_t virtualIdentityHash(const std::string& identity) {
    std::uint64_t hash = 1469598103934665603ULL;
    for (const unsigned char byte : identity) {
        hash ^= byte;
        hash *= 1099511628211ULL;
    }
    return hash;
}

std::string makeVirtualDualSenseSerial(const std::string& identity) {
    if (!identity.empty()) {
        const auto hash = virtualIdentityHash(identity);
        char buffer[32]{};
        std::snprintf(buffer, sizeof(buffer), "ASB%015llX",
                      static_cast<unsigned long long>(hash & 0x0FFFFFFFFFFFFFFFULL));
        return std::string(buffer);
    }
    static std::atomic<std::uint32_t> sequence{0};
    const auto now = static_cast<std::uint64_t>(
        std::chrono::steady_clock::now().time_since_epoch().count());
    std::uint64_t value =
        (static_cast<std::uint64_t>(GetCurrentProcessId()) << 32) ^ now ^
        (static_cast<std::uint64_t>(sequence.fetch_add(1, std::memory_order_relaxed)) *
         0x9E3779B97F4A7C15ULL);
    value &= 0x0FFFFFFFFFFFFFFFULL;
    char buffer[32]{};
    std::snprintf(buffer, sizeof(buffer), "ASB%015llX",
                  static_cast<unsigned long long>(value));
    return std::string(buffer);
}

std::string makeVirtualDualSenseMac(const std::string& identity) {
    if (!identity.empty()) {
        const auto hash = virtualIdentityHash(identity);
        // Locally administered unicast MAC derived from the same stable seed.
        char buffer[32]{};
        std::snprintf(buffer, sizeof(buffer), "02:41:53:%02X:%02X:%02X",
                      static_cast<unsigned>((hash >> 16) & 0xFF),
                      static_cast<unsigned>((hash >> 8) & 0xFF),
                      static_cast<unsigned>(hash & 0xFF));
        return std::string(buffer);
    }
    static std::atomic<std::uint32_t> sequence{0};
    const auto pid = static_cast<std::uint32_t>(GetCurrentProcessId());
    const auto extra = sequence.fetch_add(1, std::memory_order_relaxed);
    const std::uint8_t bytes[6] = {
        0x02,
        0x41,
        0x53,
        static_cast<std::uint8_t>((pid >> 16) & 0xFF),
        static_cast<std::uint8_t>((pid >> 8) & 0xFF),
        static_cast<std::uint8_t>((pid + extra * 37) & 0xFF),
    };
    char buffer[32]{};
    std::snprintf(buffer, sizeof(buffer), "%02X:%02X:%02X:%02X:%02X:%02X",
                  bytes[0], bytes[1], bytes[2], bytes[3], bytes[4], bytes[5]);
    return std::string(buffer);
}

template <typename Function>
bool resolve(HMODULE library, const char* name, Function& function, std::string& error) {
    function = reinterpret_cast<Function>(GetProcAddress(library, name));
    if (function) {
        return true;
    }
    error = std::string("Integrated libVIIPER is missing the required ") + name +
            " export.";
    return false;
}

class LibViiperVirtualDualSense final : public VirtualDualSense {
public:
    explicit LibViiperVirtualDualSense(VirtualDualSenseOptions options)
        : options_(std::move(options)) {}

    ~LibViiperVirtualDualSense() override {
        close();
    }

    bool open(std::string& error, FeedbackHandler handler) override {
        close();
        resetStats();
        handler_ = std::move(handler);
        const auto elapsedMicroseconds = [](const auto startedAt) {
            return static_cast<std::uint64_t>(
                std::chrono::duration_cast<std::chrono::microseconds>(
                    std::chrono::steady_clock::now() - startedAt).count());
        };

        std::filesystem::path libraryPath = options_.viiperLibrary;
        if (libraryPath.empty()) {
            libraryPath = executableDirectory() / L"libVIIPER.dll";
        }
        if (!regularFileExists(libraryPath)) {
            error = "Integrated libVIIPER.dll was not found at: " +
                    libraryPath.string();
            handler_ = {};
            return false;
        }

        const auto bootstrapStartedAt = std::chrono::steady_clock::now();
        library_ = LoadLibraryExW(libraryPath.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        if (!library_) {
            error = "Could not load integrated libVIIPER.dll (" +
                    win32ErrorMessage(GetLastError()) + ").";
            handler_ = {};
            return false;
        }
        if (!resolveFunctions(error)) {
            close();
            return false;
        }
        initializationBootstrapUs_ = elapsedMicroseconds(bootstrapStartedAt);

        std::array<char, 3> address{':', '0', '\0'};
        USBServerConfig config{};
        config.address = address.data();
        config.connectionTimeoutMilliseconds = 30000;
        config.deviceHandlerConnectTimeoutMilliseconds = 5000;
        config.writeBatchFlushIntervalMilliseconds = 1;
        const auto serverStartedAt = std::chrono::steady_clock::now();
        if (!newUSBServerASBLoopback_(&config, &serverHandle_, nullptr) || serverHandle_ == 0) {
            error = "Integrated libVIIPER could not start its in-process USB server.";
            close();
            return false;
        }
        initializationServerUs_ = elapsedMicroseconds(serverStartedAt);

        const auto busStartedAt = std::chrono::steady_clock::now();
        if (!createUSBBus_(serverHandle_, &busId_) || busId_ == 0) {
            error = "Integrated libVIIPER could not create a virtual USB bus.";
            close();
            return false;
        }
        initializationBusUs_ = elapsedMicroseconds(busStartedAt);

        const std::string virtualSerial =
            makeVirtualDualSenseSerial(options_.virtualIdentity);
        const std::string virtualMac =
            makeVirtualDualSenseMac(options_.virtualIdentity);
        DSMetaState meta{};
        meta.serialNumber = virtualSerial.c_str();
        meta.macAddress = virtualMac.c_str();
        meta.board = nullptr;
        meta.batteryStatus = 0;
        meta.temperatureCelsius = 0.0;
        meta.batteryVoltage = 0.0;
        meta.shellColor = "01";
        const auto deviceStartedAt = std::chrono::steady_clock::now();
        if (!createDualSenseDevice_(serverHandle_,
                                    &deviceHandle_,
                                    busId_,
                                    1,
                                    0,
                                    0,
                                    &meta) ||
            deviceHandle_ == 0) {
            error = "Integrated libVIIPER could not create or attach the virtual "
                    "DualSense. Verify the usbip-win2 UDE driver.";
            close();
            return false;
        }
        initializationDeviceUs_ = elapsedMicroseconds(deviceStartedAt);

        const auto feedbackStartedAt = std::chrono::steady_clock::now();
        callbacksEnabled_.store(true, std::memory_order_release);
        if (!setRawOutputCallback_(deviceHandle_,
                                   &LibViiperVirtualDualSense::rawOutputThunk,
                                   reinterpret_cast<std::uintptr_t>(this))) {
            error = "Integrated libVIIPER could not enable complete DualSense feedback.";
            close();
            return false;
        }
        initializationFeedbackUs_ = elapsedMicroseconds(feedbackStartedAt);

        const auto neutral = buildNeutralViiperInput();
        const auto inputStartedAt = std::chrono::steady_clock::now();
        if (!setInputState_(deviceHandle_, neutral.data(),
                            static_cast<std::uint32_t>(neutral.size()))) {
            error = "Integrated libVIIPER could not initialize neutral controller input.";
            close();
            return false;
        }
        initializationInputUs_ = elapsedMicroseconds(inputStartedAt);

        audioWorkerRunning_ = true;
        try {
            audioWorker_ = std::thread(&LibViiperVirtualDualSense::audioLoop, this);
        } catch (...) {
            error = "Could not start integrated VIIPER's audio-haptics worker.";
            close();
            return false;
        }

        const auto patchVersion = reinterpret_cast<GetASBPatchVersionFn>(
            GetProcAddress(library_, "GetVIIPERASBPatchVersion"));
        backendVersion_ = patchVersion
            ? "libVIIPER v0.9.0-asb" + std::to_string(patchVersion()) + " (integrated)"
            : "libVIIPER v0.9.0 (integrated, ASB patch version unavailable)";
        connected_.store(true, std::memory_order_release);
        error.clear();
        return true;
    }

    void close() noexcept override {
        connected_.store(false, std::memory_order_release);
        callbacksEnabled_.store(false, std::memory_order_release);

        if (deviceHandle_ != 0 && setRawOutputCallback_) {
            (void)setRawOutputCallback_(deviceHandle_, nullptr, 0);
        }
        {
            // Wait for a callback that entered just before the callback was
            // cleared. The Go frame memory is copied before this lock leaves.
            std::lock_guard callbackLock(callbackMutex_);
        }

        {
            std::lock_guard audioLock(audioMutex_);
            audioWorkerRunning_ = false;
        }
        audioCondition_.notify_all();
        if (audioWorker_.joinable()) {
            audioWorker_.join();
        }

        if (deviceHandle_ != 0 && removeDualSenseDevice_) {
            (void)removeDualSenseDevice_(deviceHandle_);
            deviceHandle_ = 0;
        }
        if (busId_ != 0 && serverHandle_ != 0 && removeUSBBus_) {
            (void)removeUSBBus_(serverHandle_, busId_);
            busId_ = 0;
        }
        if (serverHandle_ != 0 && closeUSBServer_) {
            (void)closeUSBServer_(serverHandle_);
            serverHandle_ = 0;
        }

        // A c-shared Go DLL owns a process-wide Go runtime. Windows unloading
        // is not a supported session boundary for that runtime, so keep the
        // module resident until ApexSenseBridge exits. All USB resources and
        // callbacks above are still stopped and released for every session.
        library_ = nullptr;
        clearFunctions();
        {
            std::lock_guard handlerLock(handlerMutex_);
            handler_ = {};
        }
        pendingAudio_.reset();
    }

    bool updateInput(const DualSenseInputState& state, std::string& error) override {
        if (!connected_.load(std::memory_order_acquire) || deviceHandle_ == 0 ||
            !setInputState_) {
            error = "Integrated virtual DualSense input is not connected.";
            return false;
        }
        const auto input = buildViiperInput(
            state, options_.captureAudioHapticsWaveform,
            options_.captureAudioHapticsWaveform2k);
        std::lock_guard inputLock(inputMutex_);
        const auto updateStartedAt = std::chrono::steady_clock::now();
        if (!setInputState_(deviceHandle_, input.data(),
                            static_cast<std::uint32_t>(input.size()))) {
            error = "Integrated libVIIPER could not update controller input.";
            return false;
        }
        const auto elapsedUs = static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now() - updateStartedAt).count());
        auto currentMax = maxInputUpdateDurationUs_.load(std::memory_order_relaxed);
        while (elapsedUs > currentMax &&
               !maxInputUpdateDurationUs_.compare_exchange_weak(
                   currentMax, elapsedUs, std::memory_order_relaxed)) {
        }
        if (elapsedUs >= 10000) {
            inputUpdateBlockEvents_.fetch_add(1, std::memory_order_relaxed);
        }
        inputUpdates_.fetch_add(1, std::memory_order_relaxed);
        error.clear();
        return true;
    }

    [[nodiscard]] bool connected() const noexcept override {
        return connected_.load(std::memory_order_acquire);
    }

    [[nodiscard]] bool supportsMicrophoneAudio() const noexcept override {
        return microphoneSupported_;
    }

    bool submitMicrophoneAudio(std::span<const std::int16_t> samples) override {
        if (!connected_.load(std::memory_order_acquire) || deviceHandle_ == 0 ||
            !setMicrophoneAudio_ || samples.empty() ||
            samples.size() > 4800 * 2 || (samples.size() & 1U) != 0) {
            return false;
        }
        return setMicrophoneAudio_(
                   deviceHandle_,
                   reinterpret_cast<const std::uint8_t*>(samples.data()),
                   static_cast<std::uint32_t>(samples.size() * sizeof(std::int16_t))) != 0;
    }

    [[nodiscard]] bool microphoneStreaming() const noexcept override {
        return connected_.load(std::memory_order_acquire) && deviceHandle_ != 0 &&
               getMicrophoneActive_ &&
               getMicrophoneActive_(deviceHandle_) != 0;
    }

    VirtualDualSenseStats stats() const override {
        VirtualDualSenseStats result{};
        result.connected = connected_.load(std::memory_order_relaxed);
        result.inputUpdates = inputUpdates_.load(std::memory_order_relaxed);
        result.outputReports = outputReports_.load(std::memory_order_relaxed);
        result.triggerReports = triggerReports_.load(std::memory_order_relaxed);
        result.rumbleReports = rumbleReports_.load(std::memory_order_relaxed);
        result.audioHapticsFrames = audioHapticsFrames_.load(std::memory_order_relaxed);
        result.audioHapticsDelivered =
            audioHapticsDelivered_.load(std::memory_order_relaxed);
        result.audioHapticsCoalesced =
            audioHapticsCoalesced_.load(std::memory_order_relaxed);
        result.malformedFrames = malformedFrames_.load(std::memory_order_relaxed);
        result.unknownFrames = unknownFrames_.load(std::memory_order_relaxed);
        result.initializationBootstrapUs = initializationBootstrapUs_;
        result.initializationServerUs = initializationServerUs_;
        result.initializationBusUs = initializationBusUs_;
        result.initializationDeviceUs = initializationDeviceUs_;
        result.initializationFeedbackUs = initializationFeedbackUs_;
        result.initializationInputUs = initializationInputUs_;
        result.maxInputUpdateDurationUs =
            maxInputUpdateDurationUs_.load(std::memory_order_relaxed);
        result.inputUpdateBlockEvents =
            inputUpdateBlockEvents_.load(std::memory_order_relaxed);
        result.backendVersion = backendVersion_;
        return result;
    }

private:
    static void __cdecl rawOutputThunk(std::uintptr_t context,
                                       const std::uint8_t* frame,
                                       std::uint32_t frameLength) noexcept {
        if (context == 0) return;
        reinterpret_cast<LibViiperVirtualDualSense*>(context)->onRawOutput(
            frame, frameLength);
    }

    void onRawOutput(const std::uint8_t* frame, std::uint32_t frameLength) noexcept {
        std::lock_guard callbackLock(callbackMutex_);
        if (!callbacksEnabled_.load(std::memory_order_acquire) || !frame ||
            frameLength < 3) {
            return;
        }

        const std::uint16_t payloadSize = static_cast<std::uint16_t>(frame[1]) |
                                          (static_cast<std::uint16_t>(frame[2]) << 8);
        if (payloadSize == 0 || frameLength != static_cast<std::uint32_t>(payloadSize) + 3) {
            malformedFrames_.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        const std::uint8_t frameType = frame[0];
        if (frameType != 0x01 && frameType != 0x02 && frameType != 0x03 &&
            frameType != 0x04) {
            unknownFrames_.fetch_add(1, std::memory_order_relaxed);
            return;
        }

        DualSenseFeedback feedback{};
        if (!decodeViiperFeedbackFrame(
                frameType,
                std::span<const std::uint8_t>(frame + 3, payloadSize),
                feedback)) {
            malformedFrames_.fetch_add(1, std::memory_order_relaxed);
            return;
        }

        if (feedback.kind == FeedbackKind::HidOutput) {
            outputReports_.fetch_add(1, std::memory_order_relaxed);
            if (feedback.hasTriggerEffect()) {
                triggerReports_.fetch_add(1, std::memory_order_relaxed);
            }
            if (feedback.requestsRumbleUpdate()) {
                rumbleReports_.fetch_add(1, std::memory_order_relaxed);
            }
            deliver(feedback);
            return;
        }

        if (feedback.kind == FeedbackKind::AudioHapticWaveform ||
            feedback.kind == FeedbackKind::AudioHapticWaveform2k) {
            audioHapticsFrames_.fetch_add(1, std::memory_order_relaxed);
            deliver(feedback);
            audioHapticsDelivered_.fetch_add(1, std::memory_order_relaxed);
            return;
        }

        audioHapticsFrames_.fetch_add(1, std::memory_order_relaxed);
        const auto now = std::chrono::steady_clock::now();
        std::optional<DualSenseFeedback> expired;
        {
            std::lock_guard audioLock(audioMutex_);
            constexpr auto kAudioWindow = std::chrono::milliseconds(5);
            if (!pendingAudio_) {
                pendingAudio_ = feedback;
                audioWindowStarted_ = now;
            } else if (now - audioWindowStarted_ < kAudioWindow) {
                mergeAudio(*pendingAudio_, feedback);
                audioHapticsCoalesced_.fetch_add(1, std::memory_order_relaxed);
            } else {
                expired = pendingAudio_;
                pendingAudio_ = feedback;
                audioWindowStarted_ = now;
            }
        }
        if (expired) {
            deliverAudio(*expired);
        }
        audioCondition_.notify_one();
    }

    static void mergeAudio(DualSenseFeedback& target,
                           const DualSenseFeedback& source) noexcept {
        target.audioSequence = source.audioSequence;
        target.leftEnergy = (std::max)(target.leftEnergy, source.leftEnergy);
        target.rightEnergy = (std::max)(target.rightEnergy, source.rightEnergy);
        target.leftPeak = (std::max)(target.leftPeak, source.leftPeak);
        target.rightPeak = (std::max)(target.rightPeak, source.rightPeak);
        target.leftTransient = (std::max)(target.leftTransient, source.leftTransient);
        target.rightTransient = (std::max)(target.rightTransient, source.rightTransient);
    }

    void deliver(const DualSenseFeedback& feedback) noexcept {
        std::lock_guard handlerLock(handlerMutex_);
        if (!handler_) return;
        try {
            handler_(feedback);
        } catch (...) {
            // A bridge callback must never cross the libVIIPER C ABI.
        }
    }

    void deliverAudio(const DualSenseFeedback& feedback) noexcept {
        deliver(feedback);
        audioHapticsDelivered_.fetch_add(1, std::memory_order_relaxed);
    }

    void audioLoop() noexcept {
        std::unique_lock lock(audioMutex_);
        for (;;) {
            audioCondition_.wait(lock, [this] {
                return !audioWorkerRunning_ || pendingAudio_.has_value();
            });
            if (!audioWorkerRunning_) {
                auto finalAudio = std::move(pendingAudio_);
                pendingAudio_.reset();
                lock.unlock();
                if (finalAudio) deliverAudio(*finalAudio);
                return;
            }

            const auto deadline = audioWindowStarted_ + std::chrono::milliseconds(5);
            if (audioCondition_.wait_until(lock, deadline, [this] {
                    return !audioWorkerRunning_;
                })) {
                continue;
            }
            if (std::chrono::steady_clock::now() < deadline || !pendingAudio_) {
                continue;
            }
            auto audio = std::move(pendingAudio_);
            pendingAudio_.reset();
            lock.unlock();
            deliverAudio(*audio);
            lock.lock();
        }
    }

    bool resolveFunctions(std::string& error) {
        if (!(resolve(library_, "NewUSBServerASBLoopback",
                      newUSBServerASBLoopback_, error) &&
              resolve(library_, "CloseUSBServer", closeUSBServer_, error) &&
              resolve(library_, "CreateUSBBus", createUSBBus_, error) &&
              resolve(library_, "RemoveUSBBus", removeUSBBus_, error) &&
              resolve(library_, "CreateDualSenseDevice", createDualSenseDevice_, error) &&
              resolve(library_, "SetDualSenseASBInputState", setInputState_, error) &&
              resolve(library_, "SetDualSenseASBRawOutputCallback",
                      setRawOutputCallback_, error) &&
              resolve(library_, "RemoveDualSenseDevice", removeDualSenseDevice_, error))) {
            return false;
        }
        // Microphone injection is optional so ASB can still use an older
        // libVIIPER that only provides the controller and haptics extension.
        setMicrophoneAudio_ = reinterpret_cast<SetDualSenseASBMicrophoneAudioFn>(
            GetProcAddress(library_, "SetDualSenseASBMicrophoneAudio"));
        getMicrophoneActive_ = reinterpret_cast<GetDualSenseASBMicrophoneActiveFn>(
            GetProcAddress(library_, "GetDualSenseASBMicrophoneActive"));
        microphoneSupported_ = setMicrophoneAudio_ != nullptr && getMicrophoneActive_ != nullptr;
        return true;
    }

    void clearFunctions() noexcept {
        newUSBServerASBLoopback_ = nullptr;
        closeUSBServer_ = nullptr;
        createUSBBus_ = nullptr;
        removeUSBBus_ = nullptr;
        createDualSenseDevice_ = nullptr;
        setInputState_ = nullptr;
        setRawOutputCallback_ = nullptr;
        setMicrophoneAudio_ = nullptr;
        getMicrophoneActive_ = nullptr;
        microphoneSupported_ = false;
        removeDualSenseDevice_ = nullptr;
    }

    void resetStats() noexcept {
        connected_.store(false, std::memory_order_relaxed);
        inputUpdates_.store(0, std::memory_order_relaxed);
        outputReports_.store(0, std::memory_order_relaxed);
        triggerReports_.store(0, std::memory_order_relaxed);
        rumbleReports_.store(0, std::memory_order_relaxed);
        audioHapticsFrames_.store(0, std::memory_order_relaxed);
        audioHapticsDelivered_.store(0, std::memory_order_relaxed);
        audioHapticsCoalesced_.store(0, std::memory_order_relaxed);
        malformedFrames_.store(0, std::memory_order_relaxed);
        unknownFrames_.store(0, std::memory_order_relaxed);
        initializationBootstrapUs_ = 0;
        initializationServerUs_ = 0;
        initializationBusUs_ = 0;
        initializationDeviceUs_ = 0;
        initializationFeedbackUs_ = 0;
        initializationInputUs_ = 0;
        maxInputUpdateDurationUs_.store(0, std::memory_order_relaxed);
        inputUpdateBlockEvents_.store(0, std::memory_order_relaxed);
        backendVersion_.clear();
    }

    VirtualDualSenseOptions options_;
    HMODULE library_ = nullptr;
    ViiperHandle serverHandle_ = 0;
    std::uint32_t busId_ = 0;
    ViiperHandle deviceHandle_ = 0;

    NewUSBServerFn newUSBServerASBLoopback_ = nullptr;
    CloseUSBServerFn closeUSBServer_ = nullptr;
    CreateUSBBusFn createUSBBus_ = nullptr;
    RemoveUSBBusFn removeUSBBus_ = nullptr;
    CreateDualSenseDeviceFn createDualSenseDevice_ = nullptr;
    SetDualSenseASBInputStateFn setInputState_ = nullptr;
    SetDualSenseASBRawOutputCallbackFn setRawOutputCallback_ = nullptr;
    SetDualSenseASBMicrophoneAudioFn setMicrophoneAudio_ = nullptr;
    GetDualSenseASBMicrophoneActiveFn getMicrophoneActive_ = nullptr;
    RemoveDualSenseDeviceFn removeDualSenseDevice_ = nullptr;
    bool microphoneSupported_ = false;

    FeedbackHandler handler_;
    std::string backendVersion_;
    std::mutex inputMutex_;
    std::mutex callbackMutex_;
    std::mutex handlerMutex_;
    std::mutex audioMutex_;
    std::condition_variable audioCondition_;
    std::thread audioWorker_;
    bool audioWorkerRunning_ = false;
    std::optional<DualSenseFeedback> pendingAudio_;
    std::chrono::steady_clock::time_point audioWindowStarted_{};

    std::atomic_bool callbacksEnabled_{false};
    std::atomic_bool connected_{false};
    std::atomic_uint64_t inputUpdates_{0};
    std::atomic_uint64_t outputReports_{0};
    std::atomic_uint64_t triggerReports_{0};
    std::atomic_uint64_t rumbleReports_{0};
    std::atomic_uint64_t audioHapticsFrames_{0};
    std::atomic_uint64_t audioHapticsDelivered_{0};
    std::atomic_uint64_t audioHapticsCoalesced_{0};
    std::atomic_uint64_t malformedFrames_{0};
    std::atomic_uint64_t unknownFrames_{0};
    std::atomic_uint64_t maxInputUpdateDurationUs_{0};
    std::atomic_uint64_t inputUpdateBlockEvents_{0};
    std::uint64_t initializationBootstrapUs_ = 0;
    std::uint64_t initializationServerUs_ = 0;
    std::uint64_t initializationBusUs_ = 0;
    std::uint64_t initializationDeviceUs_ = 0;
    std::uint64_t initializationFeedbackUs_ = 0;
    std::uint64_t initializationInputUs_ = 0;
};

} // namespace

std::unique_ptr<VirtualDualSense> createLibViiperVirtualDualSense(
    VirtualDualSenseOptions options) {
    return std::make_unique<LibViiperVirtualDualSense>(std::move(options));
}

} // namespace asb::dualsense

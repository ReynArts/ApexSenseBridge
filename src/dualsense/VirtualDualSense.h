#pragma once

#include "dualsense/DualSenseFeedback.h"
#include "dualsense/DualSenseInput.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <span>
#include <string>

namespace asb::dualsense {

enum class VirtualDualSenseBackend {
    Auto,
    Integrated,
    Sidecar,
};

struct VirtualDualSenseOptions {
    std::filesystem::path viiperExecutable;
    std::filesystem::path viiperLibrary;
    // Stable identity used to derive the virtual DualSense serial number and
    // pairing MAC. Steam remembers controller names/configs by that identity,
    // so it must not change between bridge sessions for the same controller.
    std::string virtualIdentity;
    std::uint16_t apiPort = 3242;
    VirtualDualSenseBackend backend = VirtualDualSenseBackend::Auto;
    bool captureAudioHapticsWaveform = false;
    bool captureAudioHapticsWaveform2k = false;
};

struct VirtualDualSenseStats {
    bool connected = false;
    std::uint64_t inputUpdates = 0;
    std::uint64_t outputReports = 0;
    std::uint64_t triggerReports = 0;
    std::uint64_t rumbleReports = 0;
    std::uint64_t audioHapticsFrames = 0;
    std::uint64_t audioHapticsDelivered = 0;
    std::uint64_t audioHapticsCoalesced = 0;
    std::uint64_t malformedFrames = 0;
    std::uint64_t unknownFrames = 0;
    std::uint64_t initializationBootstrapUs = 0;
    std::uint64_t initializationServerUs = 0;
    std::uint64_t initializationBusUs = 0;
    std::uint64_t initializationDeviceUs = 0;
    std::uint64_t initializationFeedbackUs = 0;
    std::uint64_t initializationInputUs = 0;
    std::uint64_t maxInputUpdateDurationUs = 0;
    std::uint64_t inputUpdateBlockEvents = 0;
    std::string backendVersion;
};

class VirtualDualSense {
public:
    using FeedbackHandler = std::function<void(const DualSenseFeedback&)>;

    virtual ~VirtualDualSense() = default;
    virtual bool open(std::string& error, FeedbackHandler handler = {}) = 0;
    virtual void close() noexcept = 0;
    virtual bool updateInput(const DualSenseInputState& state, std::string& error) = 0;
    [[nodiscard]] virtual bool connected() const noexcept = 0;
    virtual VirtualDualSenseStats stats() const = 0;

    // Optional microphone bridge used by the integrated libVIIPER backend.
    // Samples are interleaved stereo signed 16-bit PCM at 48 kHz.
    [[nodiscard]] virtual bool supportsMicrophoneAudio() const noexcept { return false; }
    virtual bool submitMicrophoneAudio(std::span<const std::int16_t> samples) {
        (void)samples;
        return false;
    }
    [[nodiscard]] virtual bool microphoneStreaming() const noexcept { return false; }
};

std::unique_ptr<VirtualDualSense> createVirtualDualSense(VirtualDualSenseOptions options = {});

} // namespace asb::dualsense

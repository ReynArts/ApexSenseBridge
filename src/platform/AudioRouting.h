#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace asb::platform {

enum class AudioRoutingDeviceDirection {
    Playback,
    Recording,
};

struct AudioRoutingDevice {
    std::string id;
    std::string name;
    bool isDefault = false;
};

// Enumerates active Windows audio endpoints usable as routing destinations.
// Virtual DualSense endpoints are excluded because routing a controller back
// into itself would create an echo or feedback loop.
[[nodiscard]] bool enumerateAudioRoutingDevices(
    AudioRoutingDeviceDirection direction,
    std::vector<AudioRoutingDevice>& devices,
    std::string& error);

struct AudioRoutingConfig {
    bool speakerEnabled = false;
    // Empty selects the current Windows default playback endpoint. A concrete
    // ID is never replaced by another device when that endpoint is unavailable.
    std::string speakerOutputDeviceId;
    // 0..200 percent, where 100 is the original signal level.
    unsigned speakerGainPercent = 50;
    bool microphoneEnabled = false;
    // Empty selects the current Windows default recording endpoint.
    std::string microphoneDeviceId;
};

struct AudioRoutingStats {
    std::uint64_t speakerFrames = 0;
    std::uint64_t speakerOverruns = 0;
    std::uint64_t microphoneFrames = 0;
    std::uint64_t microphoneChunks = 0;
    std::string speakerStatus = "stopped";
    std::string microphoneStatus = "stopped";
};

using AudioRoutingLog = std::function<void(std::string_view)>;
// Interleaved stereo signed 16-bit PCM at 48 kHz for the virtual microphone.
using MicrophoneAudioSink = std::function<bool(std::span<const std::int16_t>)>;
// Returns true while an application is capturing from the virtual microphone.
using MicrophoneStreamingQuery = std::function<bool()>;

// Routes the virtual DualSense speaker endpoint to a real Windows playback
// device (WASAPI loopback capture plus render) and a real microphone into the
// virtual DualSense microphone (WASAPI capture plus the VIIPER microphone API).
class VirtualDualSenseAudioRouter {
public:
    VirtualDualSenseAudioRouter();
    ~VirtualDualSenseAudioRouter();

    VirtualDualSenseAudioRouter(const VirtualDualSenseAudioRouter&) = delete;
    VirtualDualSenseAudioRouter& operator=(const VirtualDualSenseAudioRouter&) = delete;

    bool start(const AudioRoutingConfig& config,
               std::wstring virtualSpeakerEndpointId,
               MicrophoneAudioSink microphoneSink,
               MicrophoneStreamingQuery microphoneStreaming,
               AudioRoutingLog log,
               std::string& error);
    void stop() noexcept;

    [[nodiscard]] bool active() const noexcept;
    [[nodiscard]] AudioRoutingStats stats() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace asb::platform

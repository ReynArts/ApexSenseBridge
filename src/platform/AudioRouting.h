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

[[nodiscard]] bool enumerateAudioRoutingDevices(
    AudioRoutingDeviceDirection direction,
    std::vector<AudioRoutingDevice>& devices,
    std::string& error);

struct AudioRoutingConfig {
    bool speakerEnabled = false;
    std::string speakerOutputDeviceId;
    unsigned speakerGainPercent = 100;
    bool microphoneEnabled = false;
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
using MicrophoneAudioSink = std::function<bool(std::span<const std::int16_t>)>;
using MicrophoneStreamingQuery = std::function<bool()>;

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

}

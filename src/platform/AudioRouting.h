#pragma once

#include <algorithm>
#include <cmath>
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

// ---------------------------------------------------------------------------
// Gamepad diagnostics audio tests
// ---------------------------------------------------------------------------

enum class AudioTestDeviceMode {
    // The selected Windows endpoint (or the Windows default when deviceId is
    // empty). This is a direct test of speakers / microphone and works without
    // an active bridge.
    Direct,
    // The virtual DualSense speaker / microphone exposed by an active bridge.
    // A speaker tone exercises the complete virtual speaker -> routing ->
    // playback path, and microphone capture exercises physical microphone ->
    // routing -> virtual microphone.
    VirtualDualSense,
};

struct AudioTestToneOptions {
    AudioTestDeviceMode deviceMode = AudioTestDeviceMode::Direct;
    std::string deviceId;
    unsigned seconds = 2;
};

struct AudioTestToneResult {
    std::string deviceName;
    std::uint64_t frames = 0;
};

[[nodiscard]] bool playAudioTestTone(
    const AudioTestToneOptions& options,
    AudioTestToneResult& result,
    std::string& error);

struct AudioTestMicrophoneOptions {
    AudioTestDeviceMode deviceMode = AudioTestDeviceMode::Direct;
    std::string deviceId;
    unsigned seconds = 4;
};

struct AudioTestMicrophoneLevel {
    float rms = 0.0f;
    float peak = 0.0f;
    unsigned elapsedMilliseconds = 0;
};

using AudioTestMicrophoneLevelCallback =
    std::function<void(const AudioTestMicrophoneLevel&)>;

struct AudioTestMicrophoneResult {
    std::string deviceName;
    std::uint64_t frames = 0;
    float peak = 0.0f;
    float rms = 0.0f;
};

[[nodiscard]] bool captureAudioTestMicrophone(
    const AudioTestMicrophoneOptions& options,
    AudioTestMicrophoneLevelCallback onLevel,
    AudioTestMicrophoneResult& result,
    std::string& error);

// Small, allocation-free meter shared by the microphone diagnostic and its
// unit tests. Samples are normalised to [-1, 1].
struct AudioTestMeter {
    void observe(float sample) noexcept {
        const float magnitude = sample < 0.0f ? -sample : sample;
        if (magnitude > peak) peak = magnitude;
        sumSquares += static_cast<double>(sample) * static_cast<double>(sample);
        ++samples;
    }

    [[nodiscard]] float rms() const noexcept {
        return samples == 0 ? 0.0f
                            : static_cast<float>(std::sqrt(sumSquares / samples));
    }

    float peak = 0.0f;
    double sumSquares = 0.0;
    std::uint64_t samples = 0;
};

struct AudioTestToneFrame {
    float left = 0.0f;
    float right = 0.0f;
};

// Pure generator for the stereo diagnostic chime. Time is the exact audio
// stream position in milliseconds, so consecutive WASAPI buffers stay phase
// continuous. Notes: C5 left, E5 right, then G5 on both channels, with a
// 300 ms gap per 1.5 s cycle and a smooth fade over the final 120 ms.
[[nodiscard]] inline AudioTestToneFrame audioTestToneFrame(
    double timeMilliseconds, double totalMilliseconds) noexcept {
    AudioTestToneFrame output;
    if (timeMilliseconds < 0.0 || timeMilliseconds >= totalMilliseconds) {
        return output;
    }
    if (timeMilliseconds >= 1500.0) return output;
    const double cycle = std::fmod(timeMilliseconds, 1500.0);
    double start = 0.0;
    double end = 0.0;
    double frequency = 0.0;
    int channel = 0; // 1 left, 2 right, 3 both
    if (cycle < 350.0) {
        start = 0.0;
        end = 350.0;
        frequency = 523.25;
        channel = 1;
    } else if (cycle < 700.0) {
        start = 350.0;
        end = 700.0;
        frequency = 659.25;
        channel = 2;
    } else if (cycle < 1200.0) {
        start = 700.0;
        end = 1200.0;
        frequency = 783.99;
        channel = 3;
    } else {
        return output;
    }

    const double localSeconds = (cycle - start) / 1000.0;
    const double remainingSeconds = (end - cycle) / 1000.0;
    const double attack = (std::min)(1.0, localSeconds / 0.012);
    const double release = (std::min)(1.0, remainingSeconds / 0.045);
    const double tailFade = (std::min)(
        1.0, (totalMilliseconds - timeMilliseconds) / 120.0);
    const double envelope = (std::min)((std::min)(attack, release), tailFade);
    constexpr double kTwoPi = 6.28318530717958647692;
    const float sample = static_cast<float>(
        std::sin(kTwoPi * frequency * localSeconds) * 0.20 * envelope);
    if (channel == 1) {
        output.left = sample;
    } else if (channel == 2) {
        output.right = sample;
    } else {
        output.left = sample;
        output.right = sample;
    }
    return output;
}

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

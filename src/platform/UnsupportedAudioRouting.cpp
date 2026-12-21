#include "platform/AudioRouting.h"

namespace asb::platform {

bool enumerateAudioRoutingDevices(
    AudioRoutingDeviceDirection,
    std::vector<AudioRoutingDevice>& devices,
    std::string& error) {
    devices.clear();
    error = "Audio routing is available only on Windows.";
    return false;
}

struct VirtualDualSenseAudioRouter::Impl {};

VirtualDualSenseAudioRouter::VirtualDualSenseAudioRouter()
    : impl_(std::make_unique<Impl>()) {}

VirtualDualSenseAudioRouter::~VirtualDualSenseAudioRouter() = default;

bool VirtualDualSenseAudioRouter::start(
    const AudioRoutingConfig&,
    std::wstring,
    MicrophoneAudioSink,
    MicrophoneStreamingQuery,
    AudioRoutingLog,
    std::string& error) {
    error = "Audio routing is available only on Windows.";
    return false;
}

void VirtualDualSenseAudioRouter::stop() noexcept {}

bool VirtualDualSenseAudioRouter::active() const noexcept {
    return false;
}

AudioRoutingStats VirtualDualSenseAudioRouter::stats() const {
    return {};
}

bool playAudioTestTone(const AudioTestToneOptions&, AudioTestToneResult&,
                       std::string& error) {
    error = "Audio tests are available only on Windows.";
    return false;
}

bool captureAudioTestMicrophone(const AudioTestMicrophoneOptions&,
                                AudioTestMicrophoneLevelCallback,
                                AudioTestMicrophoneResult&,
                                std::string& error) {
    error = "Audio tests are available only on Windows.";
    return false;
}

} // namespace asb::platform

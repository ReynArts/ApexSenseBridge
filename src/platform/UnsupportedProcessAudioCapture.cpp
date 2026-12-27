#include "platform/ProcessAudioCapture.h"

namespace asb::platform {

struct ProcessAudioCapture::Impl {};

ProcessAudioCapture::ProcessAudioCapture() = default;
ProcessAudioCapture::~ProcessAudioCapture() = default;

bool ProcessAudioCapture::start(std::uint32_t, Handler, std::string& error) {
    error = "process audio capture is only supported on Windows";
    return false;
}

void ProcessAudioCapture::stop() noexcept {}
bool ProcessAudioCapture::running() const noexcept { return false; }
bool ProcessAudioCapture::processExited() const noexcept { return false; }
bool ProcessAudioCapture::monitorsExit() const noexcept { return false; }
std::string ProcessAudioCapture::error() const { return {}; }
ProcessAudioCaptureStats ProcessAudioCapture::stats() const noexcept { return {}; }

} // namespace asb::platform

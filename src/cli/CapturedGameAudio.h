#pragma once

#include "dualsense/Apex6AudioHapticSession.h"
#include "platform/ProcessAudioCapture.h"

#include <cstdint>
#include <string>
#include <utility>

namespace asb::cli {

class CapturedGameAudio final : public asb::dualsense::GameAudioSource {
public:
    bool start(std::uint32_t processId, Handler handler, std::string& error) override {
        return capture_.start(processId, std::move(handler), error);
    }
    void stop() noexcept override { capture_.stop(); }
    bool running() const noexcept override { return capture_.running(); }
    bool processExited() const noexcept override { return capture_.processExited(); }
    std::string error() const override { return capture_.error(); }

private:
    asb::platform::ProcessAudioCapture capture_;
};

} // namespace asb::cli

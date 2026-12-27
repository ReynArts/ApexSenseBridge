#include "cli/BridgeRuntimeSupport.h"
#include "cli/CapturedGameAudio.h"
#include "cli/CommandSupport.h"
#include "cli/Commands.h"
#include "dualsense/Apex6AudioHapticSession.h"
#include "dualsense/Apex6HapticBridge.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace asb::cli {
namespace {

constexpr auto kLongestTest = std::chrono::minutes(2);

class TestInput {
public:
    [[nodiscard]] bool closed() const noexcept { return closed_; }

    [[nodiscard]] std::optional<AudioHapticTestValues> read() {
#ifdef _WIN32
        const auto input = GetStdHandle(STD_INPUT_HANDLE);
        if (input == nullptr || GetFileType(input) != FILE_TYPE_PIPE) return std::nullopt;
        DWORD available = 0;
        if (!PeekNamedPipe(input, nullptr, 0, nullptr, &available, nullptr)) {
            closed_ = true;
            return std::nullopt;
        }
        char bytes[256];
        DWORD received = 0;
        if (available == 0 ||
            !ReadFile(input, bytes, (std::min)(available, static_cast<DWORD>(sizeof(bytes))),
                      &received, nullptr)) {
            return std::nullopt;
        }
        pending_.append(bytes, received);
#endif
        std::optional<AudioHapticTestValues> latest;
        for (auto end = pending_.find('\n'); end != std::string::npos; end = pending_.find('\n')) {
            if (const auto values = parseAudioHapticTestValues(std::string_view(pending_).substr(0, end))) {
                latest = values;
            }
            pending_.erase(0, end + 1);
        }
        return latest;
    }

private:
    std::string pending_;
    bool closed_ = false;
};

} // namespace

int commandTestAudioHaptics(int argc, char** argv) {
    std::optional<std::size_t> deviceIndex;
    std::filesystem::path requestedModel;
    asb::dualsense::Apex6AudioHapticSettings settings;
    settings.enabled = true;
    unsigned vibrationStrength = 100;
    unsigned sampleRate = 2000;
    try {
        for (int index = 2; index < argc; ++index) {
            const std::string_view option = argv[index];
            const bool hasValue = index + 1 < argc;
            if (option == "--pid" && hasValue) {
                settings.processId = static_cast<std::uint32_t>(std::stoul(argv[++index]));
            } else if (option == "--delay" && hasValue) {
                settings.delayMs = static_cast<unsigned>(std::stoul(argv[++index]));
            } else if (option == "--strength" && hasValue) {
                settings.strengthPercent = static_cast<unsigned>(std::stoul(argv[++index]));
            } else if (option == "--vibration-strength" && hasValue) {
                vibrationStrength = (std::min)(static_cast<unsigned>(std::stoul(argv[++index])), 200U);
            } else if (option == "--apex6-rate" && hasValue) {
                sampleRate = std::stoul(argv[++index]) == 1000UL ? 1000U : 2000U;
            } else if (option == "--model" && hasValue) {
                requestedModel = argv[++index];
            } else if (!option.empty() && option.front() != '-' && !deviceIndex) {
                deviceIndex = static_cast<std::size_t>(std::stoul(std::string(option)));
            } else {
                std::cerr << "Unknown test-audio-haptics option: " << option << '\n';
                return 1;
            }
        }
    } catch (...) {
        std::cerr << "test-audio-haptics received an invalid number.\n";
        return 1;
    }
    if (settings.processId == 0) {
        std::cerr << "test-audio-haptics requires --pid with the process to listen to.\n";
        return 1;
    }

    std::filesystem::path modelPath;
    auto model = readAudioHapticModel(requestedModel, modelPath);
    if (model.empty()) {
        std::cerr << "The sound recognition model is missing.\n";
        return 5;
    }

    std::string error;
    auto device = openSelectedIndex(deviceIndex, error);
    if (!device) {
        std::cerr << "Error: " << error << '\n';
        return 3;
    }
    if (!device->identity() || !device->identity()->isApex6()) {
        std::cerr << "test-audio-haptics supports Apex 6 Pro only.\n";
        return 3;
    }

    asb::dualsense::Apex6HapticBridge bridge(*device, {}, true, 100, vibrationStrength, 100, 0, 100,
                                             sampleRate);
    if (!bridge.start(error)) {
        std::cerr << "Could not start the Apex 6 haptic stream: " << error << '\n';
        return 12;
    }

    int result = 0;
    {
        asb::dualsense::Apex6AudioHapticSession session(
            [&bridge](const asb::dualsense::DualSenseFeedback& feedback) { bridge.handle(feedback); },
            std::move(model), [] { return std::make_unique<CapturedGameAudio>(); },
            [](const std::string& message) { std::cerr << message << '\n'; });
        session.update(settings);
        TestInput input;
        const auto deadline = std::chrono::steady_clock::now() + kLongestTest;
        while (std::chrono::steady_clock::now() < deadline && !input.closed() && !bridge.failed() &&
               !g_stopRequested.load(std::memory_order_relaxed)) {
            if (const auto values = input.read()) {
                settings.delayMs = values->delayMs;
                settings.strengthPercent = values->strengthPercent;
                session.update(settings);
            }
            if (session.status().state == asb::dualsense::Apex6AudioHapticState::ModelMissing) {
                result = 5;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        session.stop();
    }
    const bool failed = bridge.failed();
    if (!bridge.stop(error)) {
        std::cerr << "WARNING: Apex 6 haptic stop failed: " << error
                  << "\nPower-cycle the controller before continuing.\n";
        return 12;
    }
    if (failed) {
        std::cerr << "Apex 6 haptic stream failed: " << bridge.error() << '\n';
        return 12;
    }
    return result;
}

} // namespace asb::cli

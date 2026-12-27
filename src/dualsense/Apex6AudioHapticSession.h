#pragma once

#include "dualsense/Apex6FusedHaptics.h"
#include "dualsense/Apex6HapticArbiter.h"
#include "dualsense/Apex6RecognizedHaptics.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace asb::dualsense {

struct Apex6AudioHapticSettings {
    static constexpr unsigned kMaximumStrengthPercent = 200;
    static constexpr unsigned kMaximumDelayMs = 400;
    static constexpr unsigned kMaximumHoovesPercent = 100;

    bool enabled = false;
    std::uint32_t processId = 0;
    unsigned strengthPercent = 100;
    unsigned delayMs = 104;
    unsigned hoovesPercent = 80;
    bool keepGameVibration = true;

    bool operator==(const Apex6AudioHapticSettings&) const = default;
};

enum class Apex6AudioHapticState : std::uint8_t {
    Off = 0,
    WaitingForGame = 1,
    Listening = 2,
    GameHaptics = 3,
    Failed = 4,
    ModelMissing = 5,
};

struct Apex6AudioHapticStatus {
    Apex6AudioHapticState state = Apex6AudioHapticState::Off;
    std::uint32_t processId = 0;

    bool operator==(const Apex6AudioHapticStatus&) const = default;
};

class GameAudioSource {
public:
    using Handler = std::function<void(const float* interleavedStereo, std::size_t frames)>;

    virtual ~GameAudioSource() = default;
    [[nodiscard]] virtual bool start(std::uint32_t processId, Handler handler, std::string& error) = 0;
    virtual void stop() noexcept = 0;
    [[nodiscard]] virtual bool running() const noexcept = 0;
    [[nodiscard]] virtual bool processExited() const noexcept = 0;
    [[nodiscard]] virtual std::string error() const = 0;
};

[[nodiscard]] Apex6RecognizedHapticsConfig apex6AudioHapticConfig(
    const Apex6AudioHapticSettings& settings);

class Apex6AudioHapticSession {
public:
    using SourceFactory = std::function<std::unique_ptr<GameAudioSource>()>;
    using Log = std::function<void(const std::string&)>;

    Apex6AudioHapticSession(Apex6HapticArbiter::Sink sink, std::vector<std::uint8_t> model,
                            SourceFactory factory, Log log = {},
                            std::chrono::milliseconds retryDelay = std::chrono::seconds(5));
    ~Apex6AudioHapticSession();
    Apex6AudioHapticSession(const Apex6AudioHapticSession&) = delete;
    Apex6AudioHapticSession& operator=(const Apex6AudioHapticSession&) = delete;

    void update(const Apex6AudioHapticSettings& settings);
    void native(const DualSenseFeedback& feedback);
    void stop() noexcept;
    [[nodiscard]] Apex6AudioHapticStatus status() const;

private:
    using Clock = std::chrono::steady_clock;

    struct RumbleChange {
        Clock::time_point at;
        Apex6GameRumble rumble;
    };

    static constexpr std::size_t kLongestRumbleQueue = 512;

    void run();
    void rebuild(const Apex6AudioHapticSettings& settings);
    void process(const float* interleavedStereo, std::size_t frames);
    void setState(Apex6AudioHapticState state, std::uint32_t processId);

    Apex6HapticArbiter arbiter_;
    std::vector<std::uint8_t> model_;
    SourceFactory factory_;
    Log log_;
    std::chrono::milliseconds retryDelay_;

    mutable std::mutex mutex_;
    std::condition_variable changed_;
    Apex6AudioHapticSettings settings_;
    Apex6AudioHapticStatus status_;
    bool stopping_ = false;
    bool dirty_ = false;
    std::thread worker_;

    std::mutex pipelineMutex_;
    std::unique_ptr<Apex6FusedHaptics> pipeline_;
    std::deque<RumbleChange> heardRumble_;
    Apex6GameRumble playedRumble_;

    std::mutex rumbleMutex_;
    std::deque<RumbleChange> rumbleQueue_;
    Apex6GameRumble latestRumble_;

    std::atomic_uint32_t strengthPercent_{100};
    std::atomic_bool keepGameVibration_{true};
};

} // namespace asb::dualsense

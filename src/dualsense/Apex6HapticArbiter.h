#pragma once

#include "dualsense/DualSenseFeedback.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>

namespace asb::dualsense {

class Apex6HapticArbiter {
public:
    using Clock = std::chrono::steady_clock;
    using Sink = std::function<void(const DualSenseFeedback&)>;

    static constexpr int kGameHapticPeak = 328;
    static constexpr unsigned kGameHapticBlocks = 25;
    static constexpr std::chrono::milliseconds kGameHapticHold{2000};
    static constexpr std::chrono::milliseconds kTranslatedTimeout{200};

    explicit Apex6HapticArbiter(Sink sink);

    void native(const DualSenseFeedback& feedback, Clock::time_point now = Clock::now());
    void translated(const DualSenseFeedback& feedback, Clock::time_point now = Clock::now());
    void keepGameVibration(bool keep);
    void beginTranslation();
    void endTranslation();
    [[nodiscard]] bool gameOwnsHaptics() const;

private:
    [[nodiscard]] std::uint32_t nativeSequence(std::uint32_t sequence);

    Sink sink_;
    mutable std::mutex mutex_;
    bool translating_ = false;
    bool gameOwnsHaptics_ = false;
    bool keepGameVibration_ = true;
    unsigned gameBlocks_ = 0;
    std::optional<Clock::time_point> holdUntil_;
    std::optional<Clock::time_point> translatedAt_;
    std::optional<std::uint32_t> lastNative_;
    std::optional<std::uint32_t> lastOutput_;
};

} // namespace asb::dualsense

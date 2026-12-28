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
    static constexpr unsigned kGameHapticBlocks = 125;
    static constexpr std::chrono::milliseconds kGameHapticHold{2000};
    static constexpr std::chrono::milliseconds kGameHapticGap{10000};
    static constexpr std::chrono::milliseconds kGameHapticSilence{20000};
    static constexpr std::chrono::milliseconds kTranslatedTimeout{200};

    explicit Apex6HapticArbiter(Sink sink);

    void native(const DualSenseFeedback& feedback, Clock::time_point now = Clock::now());
    void translated(const DualSenseFeedback& feedback, Clock::time_point now = Clock::now());
    void beginTranslation();
    void endTranslation();
    void refresh(Clock::time_point now = Clock::now());
    [[nodiscard]] bool gameOwnsHaptics(Clock::time_point now = Clock::now()) const;
    [[nodiscard]] int gameHapticPeak() const;

private:
    [[nodiscard]] bool gameOwns(Clock::time_point now) const noexcept;
    [[nodiscard]] std::uint32_t nativeSequence(std::uint32_t sequence);
    [[nodiscard]] bool replacesRumble(Clock::time_point now) const noexcept;
    void settleRumble(Clock::time_point now);

    Sink sink_;
    mutable std::mutex mutex_;
    bool translating_ = false;
    bool gameOwnsHaptics_ = false;
    bool rumblePassed_ = true;
    std::uint8_t rumbleLeft_ = 0;
    std::uint8_t rumbleRight_ = 0;
    unsigned gameBlocks_ = 0;
    int gameHapticPeak_ = 0;
    std::optional<Clock::time_point> gameHeardAt_;
    std::optional<Clock::time_point> holdUntil_;
    std::optional<Clock::time_point> translatedAt_;
    std::optional<std::uint32_t> lastNative_;
    std::optional<std::uint32_t> lastOutput_;
};

} // namespace asb::dualsense

#include "dualsense/Apex6HapticArbiter.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace asb::dualsense {
namespace {

bool isWaveform(const DualSenseFeedback& feedback) noexcept {
    return feedback.kind == FeedbackKind::AudioHapticWaveform ||
           feedback.kind == FeedbackKind::AudioHapticWaveform2k;
}

int waveformPeak(const DualSenseFeedback& feedback) noexcept {
    int peak = 0;
    const auto measure = [&peak](const auto& samples) {
        for (const auto sample : samples) peak = (std::max)(peak, std::abs(static_cast<int>(sample)));
    };
    if (feedback.kind == FeedbackKind::AudioHapticWaveform2k) {
        measure(feedback.leftHapticSamples2k);
        measure(feedback.rightHapticSamples2k);
    } else {
        measure(feedback.leftHapticSamples);
        measure(feedback.rightHapticSamples);
    }
    return peak;
}

} // namespace

Apex6HapticArbiter::Apex6HapticArbiter(Sink sink) : sink_(std::move(sink)) {}

std::uint32_t Apex6HapticArbiter::nativeSequence(std::uint32_t sequence) {
    if (!lastNative_) {
        const auto output = lastOutput_ ? *lastOutput_ + 1U : sequence;
        lastNative_ = sequence;
        lastOutput_ = output;
        return output;
    }
    const auto delta = sequence - *lastNative_;
    const auto output = lastOutput_.value_or(*lastNative_) + delta;
    if (delta != 0U && delta < 0x80000000U) {
        lastNative_ = sequence;
        lastOutput_ = output;
    }
    return output;
}

bool Apex6HapticArbiter::gameOwns(Clock::time_point now) const noexcept {
    return gameOwnsHaptics_ && gameHeardAt_ && now - *gameHeardAt_ < kGameHapticSilence;
}

bool Apex6HapticArbiter::replacesRumble(Clock::time_point now) const noexcept {
    return translating_ && !gameOwns(now) && !(holdUntil_ && now < *holdUntil_) &&
           translatedAt_ && now - *translatedAt_ < kTranslatedTimeout;
}

void Apex6HapticArbiter::settleRumble(Clock::time_point now) {
    const bool pass = !replacesRumble(now);
    if (pass == rumblePassed_) return;
    rumblePassed_ = pass;
    if (rumbleLeft_ == 0 && rumbleRight_ == 0) return;
    DualSenseFeedback report{};
    report.enableBits1 = 0x01;
    if (pass) {
        report.rumbleLeft = rumbleLeft_;
        report.rumbleRight = rumbleRight_;
    }
    sink_(report);
}

void Apex6HapticArbiter::native(const DualSenseFeedback& feedback, Clock::time_point now) {
    std::lock_guard lock(mutex_);
    const bool translatorHeard = translatedAt_ && now - *translatedAt_ < kTranslatedTimeout;
    if (!isWaveform(feedback)) {
        if (!feedback.requestsRumbleUpdate()) {
            sink_(feedback);
            return;
        }
        rumbleLeft_ = feedback.rumbleLeft;
        rumbleRight_ = feedback.rumbleRight;
        rumblePassed_ = !replacesRumble(now);
        if (rumblePassed_ || (rumbleLeft_ == 0 && rumbleRight_ == 0)) {
            sink_(feedback);
            return;
        }
        auto still = feedback;
        still.rumbleLeft = 0;
        still.rumbleRight = 0;
        sink_(still);
        return;
    }
    const int peak = waveformPeak(feedback);
    if (peak >= kGameHapticPeak && (translating_ || gameOwns(now))) {
        if (!gameOwns(now)) {
            if (gameOwnsHaptics_ || !gameHeardAt_ || now - *gameHeardAt_ >= kGameHapticGap) {
                gameBlocks_ = 0;
                gameHapticPeak_ = 0;
            }
            gameOwnsHaptics_ = ++gameBlocks_ >= kGameHapticBlocks;
        }
        gameHapticPeak_ = (std::max)(gameHapticPeak_, peak);
        gameHeardAt_ = now;
        holdUntil_ = now + kGameHapticHold;
        settleRumble(now);
    }
    if (translating_ && !gameOwns(now)) {
        const bool held = holdUntil_ && now < *holdUntil_;
        if (!held && translatorHeard) {
            if (!lastNative_ || feedback.audioSequence - *lastNative_ < 0x80000000U) {
                lastNative_ = feedback.audioSequence;
            }
            return;
        }
    }
    const auto sequence = nativeSequence(feedback.audioSequence);
    if (sequence == feedback.audioSequence) {
        sink_(feedback);
        return;
    }
    auto numbered = feedback;
    numbered.audioSequence = sequence;
    sink_(numbered);
}

void Apex6HapticArbiter::translated(const DualSenseFeedback& feedback, Clock::time_point now) {
    std::lock_guard lock(mutex_);
    if (!translating_ || gameOwns(now) || (holdUntil_ && now < *holdUntil_)) {
        settleRumble(now);
        return;
    }
    if (!isWaveform(feedback)) {
        sink_(feedback);
        return;
    }
    translatedAt_ = now;
    settleRumble(now);
    auto numbered = feedback;
    numbered.audioSequence = lastOutput_ ? *lastOutput_ + 1U : feedback.audioSequence;
    lastOutput_ = numbered.audioSequence;
    sink_(numbered);
}

void Apex6HapticArbiter::beginTranslation() {
    std::lock_guard lock(mutex_);
    translating_ = true;
    gameOwnsHaptics_ = false;
    gameBlocks_ = 0;
    gameHapticPeak_ = 0;
    gameHeardAt_.reset();
    holdUntil_.reset();
    translatedAt_.reset();
}

void Apex6HapticArbiter::endTranslation() {
    std::lock_guard lock(mutex_);
    translating_ = false;
    settleRumble(Clock::now());
}

void Apex6HapticArbiter::refresh(Clock::time_point now) {
    std::lock_guard lock(mutex_);
    settleRumble(now);
}

bool Apex6HapticArbiter::gameOwnsHaptics(Clock::time_point now) const {
    std::lock_guard lock(mutex_);
    return gameOwns(now);
}

int Apex6HapticArbiter::gameHapticPeak() const {
    std::lock_guard lock(mutex_);
    return gameHapticPeak_;
}

} // namespace asb::dualsense

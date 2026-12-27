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

bool reachesPeak(const DualSenseFeedback& feedback, int peak) noexcept {
    const auto loud = [peak](std::int16_t sample) { return std::abs(static_cast<int>(sample)) >= peak; };
    if (feedback.kind == FeedbackKind::AudioHapticWaveform2k) {
        return std::any_of(feedback.leftHapticSamples2k.begin(), feedback.leftHapticSamples2k.end(), loud) ||
               std::any_of(feedback.rightHapticSamples2k.begin(), feedback.rightHapticSamples2k.end(), loud);
    }
    return std::any_of(feedback.leftHapticSamples.begin(), feedback.leftHapticSamples.end(), loud) ||
           std::any_of(feedback.rightHapticSamples.begin(), feedback.rightHapticSamples.end(), loud);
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

bool Apex6HapticArbiter::replacesRumble(Clock::time_point now) const noexcept {
    return translating_ && !gameOwnsHaptics_ && !(holdUntil_ && now < *holdUntil_) &&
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
    if (translating_ && !gameOwnsHaptics_) {
        if (reachesPeak(feedback, kGameHapticPeak)) {
            holdUntil_ = now + kGameHapticHold;
            gameOwnsHaptics_ = ++gameBlocks_ >= kGameHapticBlocks;
            settleRumble(now);
        }
        const bool held = holdUntil_ && now < *holdUntil_;
        if (!gameOwnsHaptics_ && !held && translatorHeard) {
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
    if (!translating_ || gameOwnsHaptics_ || (holdUntil_ && now < *holdUntil_)) {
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

bool Apex6HapticArbiter::gameOwnsHaptics() const {
    std::lock_guard lock(mutex_);
    return gameOwnsHaptics_;
}

} // namespace asb::dualsense

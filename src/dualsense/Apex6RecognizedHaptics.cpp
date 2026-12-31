#include "dualsense/Apex6RecognizedHaptics.h"

namespace asb::dualsense {

Apex6AudioHapticConfig Apex6RecognizedHaptics::rhythmConfig(const Apex6RecognizedHapticsConfig& config) {
    auto haptics = config.haptics;
    haptics.translator.eventFocus = config.rhythmFocus;
    haptics.translator.eventReleaseFocus = config.rhythmReleaseFocus;
    return haptics;
}

Apex6RecognizedHaptics::Apex6RecognizedHaptics(const Apex6RecognizedHapticsConfig& config)
    : config_(config), action_(config.haptics), rhythm_(rhythmConfig(config)), gate_(config.gate) {}

bool Apex6RecognizedHaptics::load(const std::string& path, std::string& error) {
    return recognizer_.load(path, error);
}

bool Apex6RecognizedHaptics::parse(const std::vector<std::uint8_t>& bytes, std::string& error) {
    return recognizer_.parse(bytes, error);
}

void Apex6RecognizedHaptics::reset() {
    action_.reset();
    rhythm_.reset();
    recognizer_.reset();
    gate_.reset();
    gears_.reset();
}

void Apex6RecognizedHaptics::process(const float* interleavedStereo, std::size_t frames, const Sink& sink) {
    if (!recognizes()) {
        action_.process(interleavedStereo, frames, sink);
        return;
    }
    scores_.clear();
    rhythmScores_.clear();
    effectScores_.clear();
    recognizer_.process(interleavedStereo, frames, scores_, rhythmic() ? &rhythmScores_ : nullptr,
                        expressive() ? &effectScores_ : nullptr);
    gate_.addScores(scores_, rhythmScores_, effectScores_);
    if (!rhythmic()) {
        action_.process(interleavedStereo, frames, [&](const DualSenseFeedback& feedback) {
            gate_.handle(feedback, sink);
        });
        return;
    }
    rhythmMessages_.clear();
    rhythm_.process(interleavedStereo, frames, [&](const DualSenseFeedback& feedback) {
        rhythmMessages_.push_back(feedback);
    });
    if (expressive()) {
        const auto& left = rhythm_.leftMoments();
        const auto& right = rhythm_.rightMoments();
        for (std::size_t index = 0; index < left.size(); ++index) gate_.addSound(left[index].low, right[index].low);
        gearShifts_.clear();
        gears_.process(interleavedStereo, frames, gate_.voices().driving(), gearShifts_);
        for (const auto at : gearShifts_) gate_.addGearShift(at);
    }
    std::size_t next = 0;
    bool awake = false;
    action_.processLike(rhythm_, [&](const DualSenseFeedback& feedback) {
        if (feedback.kind != FeedbackKind::AudioHapticWaveform) {
            awake = true;
            gate_.handle(feedback, sink);
            return;
        }
        const DualSenseFeedback* softer = nullptr;
        while (next < rhythmMessages_.size() && !softer) {
            const auto& message = rhythmMessages_[next++];
            if (message.kind == FeedbackKind::AudioHapticWaveform) softer = &message;
            else if (!awake) gate_.handle(message, sink);
        }
        awake = false;
        gate_.handle(feedback, sink, softer);
    });
}

} // namespace asb::dualsense

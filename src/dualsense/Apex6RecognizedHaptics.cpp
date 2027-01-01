#include "dualsense/Apex6RecognizedHaptics.h"

namespace asb::dualsense {

Apex6AudioHapticConfig Apex6RecognizedHaptics::rhythmConfig(const Apex6RecognizedHapticsConfig& config) {
    auto haptics = config.haptics;
    haptics.translator.eventFocus = config.rhythmFocus;
    haptics.translator.eventReleaseFocus = config.rhythmReleaseFocus;
    return haptics;
}

namespace {

constexpr double kGrainGainDb = 9.0;
constexpr double kPunchMs = 25.0;

Apex6AudioHapticConfig actionConfig(const Apex6RecognizedHapticsConfig& config) {
    auto haptics = config.haptics;
    haptics.translator.midEnabled = true;
    haptics.translator.midGainDb = kGrainGainDb;
    haptics.translator.grainAfterMs = kPunchMs;
    return haptics;
}

Apex6EventGate::Texture textureOf(const Apex6AudioTranslator::Moment& left,
                                  const Apex6AudioTranslator::Moment& right) {
    const auto deep = [](const Apex6AudioTranslator::Moment& moment) { return moment.low * moment.low; };
    const auto crisp = [](const Apex6AudioTranslator::Moment& moment) {
        return moment.envelopes[0] * moment.envelopes[0] + moment.envelopes[1] * moment.envelopes[1];
    };
    return {{deep(left) + left.mid * left.mid + crisp(left), deep(right) + right.mid * right.mid + crisp(right)},
            deep(left) + deep(right), crisp(left) + crisp(right), {crisp(left), crisp(right)}};
}

} // namespace

Apex6RecognizedHaptics::Apex6RecognizedHaptics(const Apex6RecognizedHapticsConfig& config)
    : config_(config), action_(actionConfig(config)), rhythm_(rhythmConfig(config)), gate_(config.gate) {}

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
        for (std::size_t index = 0; index < left.size(); ++index) {
            gate_.addSound(left[index].low, right[index].low);
            gate_.addTexture(textureOf(left[index], right[index]));
        }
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

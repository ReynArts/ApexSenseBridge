#pragma once

#include "dualsense/Apex6AudioHapticPipeline.h"
#include "dualsense/Apex6EventRecognizer.h"

#include <string>
#include <vector>

namespace asb::dualsense {

struct Apex6RecognizedHapticsConfig {
    Apex6AudioHapticConfig haptics{};
    Apex6EventGateConfig gate{};
    double rhythmFocus = 2.0;
    double rhythmReleaseFocus = 1.2;
};

class Apex6RecognizedHaptics {
public:
    using Sink = Apex6AudioHapticPipeline::Sink;

    explicit Apex6RecognizedHaptics(const Apex6RecognizedHapticsConfig& config = {});

    [[nodiscard]] bool load(const std::string& path, std::string& error);
    [[nodiscard]] bool parse(const std::vector<std::uint8_t>& bytes, std::string& error);
    [[nodiscard]] bool recognizes() const noexcept { return recognizer_.loaded(); }
    [[nodiscard]] bool rhythmic() const noexcept {
        return recognizer_.hasRhythm() && (config_.gate.rhythmStrength > 0.0 || expressive());
    }
    [[nodiscard]] bool expressive() const noexcept {
        return recognizer_.hasEffects() && config_.gate.effectStrength > 0.0;
    }
    void process(const float* interleavedStereo, std::size_t frames, const Sink& sink);
    [[nodiscard]] Apex6AudioHapticStats stats() const noexcept { return action_.stats(); }
    [[nodiscard]] const Apex6EventGate& gate() const noexcept { return gate_; }
    void reset();

private:
    [[nodiscard]] static Apex6AudioHapticConfig rhythmConfig(const Apex6RecognizedHapticsConfig& config);

    Apex6RecognizedHapticsConfig config_;
    Apex6AudioHapticPipeline action_;
    Apex6AudioHapticPipeline rhythm_;
    Apex6EventRecognizer recognizer_;
    Apex6EventGate gate_;
    Apex6GearShiftDetector gears_;
    std::vector<std::uint64_t> gearShifts_;
    std::vector<float> scores_;
    std::vector<float> rhythmScores_;
    std::vector<Apex6EffectScores> effectScores_;
    std::vector<DualSenseFeedback> rhythmMessages_;
};

} // namespace asb::dualsense

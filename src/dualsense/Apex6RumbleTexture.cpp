#include "dualsense/Apex6RumbleTexture.h"

#include <algorithm>
#include <cmath>

namespace asb::dualsense {
namespace {

constexpr double kTurn = 6.283185307179586;
constexpr double kBodyScale = 112.0;
constexpr double kPeak = 112.0;
constexpr double kKnee = 84.0;
constexpr double kAttackMs = 3.0;
constexpr double kReferenceRiseMs = 60.0;
constexpr double kReferenceFallMs = 20.0;
constexpr double kOnsetThreshold = 0.06;
constexpr double kOnsetGapMs = 35.0;
constexpr double kOnsetCurve = 0.75;
constexpr double kBodyBehindOnset = 0.6;
constexpr double kOvertoneRatio = 1.62;
constexpr double kGrainMs = 6.0;
constexpr double kSeamMs = 2.0;
constexpr double kSilence = 0.002;
constexpr std::uint32_t kSeed = 0x6A09E667U;

double follow(double stepMs, double timeMs) noexcept {
    return timeMs <= 0.0 ? 1.0 : 1.0 - std::exp(-stepMs / timeMs);
}

double turn(double& phase, double frequency, double stepMs) noexcept {
    const double value = std::sin(phase * kTurn);
    phase += frequency * stepMs / 1000.0;
    phase -= std::floor(phase);
    return value;
}

std::int8_t quantize(double value) noexcept {
    double magnitude = std::abs(value);
    if (magnitude > kKnee) {
        const double excess = (magnitude - kKnee) / (kPeak - kKnee);
        magnitude = kKnee + (kPeak - kKnee) * std::tanh(excess);
    }
    const auto rounded = std::clamp(std::lround(magnitude), 0L, 112L);
    return static_cast<std::int8_t>(value < 0.0 ? -rounded : rounded);
}

} // namespace

Apex6RumbleTextureConfig apex6RumbleTextureConfig(Apex6RumbleStyle style) noexcept {
    Apex6RumbleTextureConfig config;
    config.low = {65.0, 65.0, 80.0};
    config.high = {150.0, 150.0, 170.0};
    if (style == Apex6RumbleStyle::Classic || style == Apex6RumbleStyle::Crisp) return config;
    config.low = {80.0, 58.0, 72.0};
    config.high = {190.0, 135.0, 165.0};
    config.onsetStrength = 0.85;
    config.onsetDecayMs = 26.0;
    config.sustain = 0.58;
    config.sustainMs = 200.0;
    config.releaseMs = 45.0;
    config.overtone = 0.35;
    config.grain = 0.35;
    if (style == Apex6RumbleStyle::Wide) {
        config.onsetStrength = 0.75;
        config.onsetDecayMs = 34.0;
        config.grain = 0.2;
        config.spread = 0.45;
    }
    return config;
}

Apex6RumbleTexture::Apex6RumbleTexture(const Apex6RumbleTextureConfig& config,
                                       unsigned sampleRateHz) noexcept
    : config_(config), stepMs_(1000.0 / static_cast<double>((std::max)(sampleRateHz, 1U))) {
    attack_ = follow(stepMs_, kAttackMs);
    release_ = follow(stepMs_, config_.releaseMs);
    referenceRise_ = follow(stepMs_, kReferenceRiseMs);
    referenceFall_ = follow(stepMs_, kReferenceFallMs);
    tire_ = follow(stepMs_, config_.sustainMs);
    onsetKeep_ = 1.0 - follow(stepMs_, config_.onsetDecayMs);
    seamKeep_ = 1.0 - follow(stepMs_, kSeamMs);
    grainFollow_ = follow(stepMs_, kGrainMs);
    grainScale_ = std::sqrt(3.0 * (2.0 - grainFollow_) / grainFollow_);
    reset();
}

void Apex6RumbleTexture::reset() noexcept {
    low_ = {};
    high_ = {};
    random_ = kSeed;
}

double Apex6RumbleTexture::noise() noexcept {
    random_ ^= random_ << 13U;
    random_ ^= random_ >> 17U;
    random_ ^= random_ << 5U;
    return static_cast<double>(random_) / 2147483647.5 - 1.0;
}

double Apex6RumbleTexture::advance(Motor& motor, const Apex6RumbleMotorConfig& tone,
                                   std::uint8_t requested) noexcept {
    const double target = static_cast<double>(requested) / 255.0;
    motor.sinceOnsetMs += stepMs_;
    const double rise = target - motor.reference;
    if (rise > kOnsetThreshold && motor.sinceOnsetMs >= kOnsetGapMs) {
        motor.onset = (std::max)(motor.onset, config_.onsetStrength * std::pow(rise, kOnsetCurve));
        motor.onsetPhase = 0.0;
        motor.bodyPhase = 0.0;
        motor.overtonePhase = 0.0;
        motor.seam = motor.output;
        motor.sinceOnsetMs = 0.0;
        motor.reference = target;
        motor.fatigue = 0.0;
    } else {
        motor.reference += rise * (rise > 0.0 ? referenceRise_ : referenceFall_);
    }
    motor.level += (target - motor.level) * (target > motor.level ? attack_ : release_);
    if (requested == 0 && motor.level < kSilence && motor.onset < kSilence) {
        const double reference = motor.reference;
        const double since = motor.sinceOnsetMs;
        motor = {};
        motor.reference = reference;
        motor.sinceOnsetMs = since;
        return 0.0;
    }
    motor.fatigue += (1.0 - motor.fatigue) * tire_;
    motor.grain += (noise() - motor.grain) * grainFollow_;

    const double frequency = tone.lightHz + (tone.strongHz - tone.lightHz) * motor.level;
    const double body = (turn(motor.bodyPhase, frequency, stepMs_) +
                         config_.overtone * turn(motor.overtonePhase, frequency * kOvertoneRatio, stepMs_)) /
                        std::sqrt(1.0 + config_.overtone * config_.overtone);
    const double grain = std::clamp(1.0 + config_.grain * motor.grain * grainScale_,
                                    1.0 - config_.grain * 2.0, 1.0 + config_.grain * 2.0);
    const double held = 1.0 - (1.0 - config_.sustain) * motor.fatigue;
    const double onset = motor.onset * turn(motor.onsetPhase, tone.onsetHz, stepMs_);
    const double behind = 1.0 - kBodyBehindOnset * (std::min)(motor.onset, 1.0);
    motor.onset *= onsetKeep_;
    motor.output = motor.level * held * grain * behind * body + onset + motor.seam;
    motor.seam *= seamKeep_;
    return motor.output;
}

Apex6RumbleSample Apex6RumbleTexture::next(std::uint8_t low, std::uint8_t high) noexcept {
    const double deep = advance(low_, config_.low, low) * kBodyScale;
    const double sharp = advance(high_, config_.high, high) * kBodyScale;
    return {quantize(deep + config_.spread * sharp), quantize(sharp + config_.spread * deep)};
}

} // namespace asb::dualsense

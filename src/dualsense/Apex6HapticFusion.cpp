#include "dualsense/Apex6HapticFusion.h"

#include <algorithm>
#include <cmath>

namespace asb::dualsense {
namespace {

constexpr double kFullScale = 112.0;
constexpr double kLargest = 127.0;
constexpr double kKnee = 84.0;
constexpr double kRumbleRise = 0.06;
constexpr double kRumbleGapMs = 35.0;
constexpr double kSoundRise = 2.0;
constexpr double kSoundRearm = 1.6;
constexpr double kSoundFloor = 5.0;
constexpr double kEnvelopeRelease = 1.0 / 40.0;
constexpr double kBackgroundRise = 1.0 / 900.0;
constexpr double kBackgroundFall = 1.0 / 250.0;
constexpr double kForegroundRise = 1.0 / 200.0;
constexpr double kSoundPatienceMs = 25.0;
constexpr double kPeakRelease = 1.0 / 1500.0;
constexpr double kBlendIn = 1.0 / 2.0;
constexpr double kBlendOut = 1.0 / 40.0;
constexpr double kEventEnd = 0.08;
constexpr double kTailMs = 100.0;
constexpr double kTailPerRumble = 3.0;
constexpr double kLongestEventMs = 4000.0;
constexpr double kAloneChange = 1.0 / 1000.0;
constexpr double kMixedLevel = 8.0;
constexpr std::size_t kLookAheadMs = 104;

double level(std::uint8_t low, std::uint8_t high) noexcept {
    return (std::max)(static_cast<double>(low), 0.8 * static_cast<double>(high)) / 255.0;
}

double limited(double alone, double added) noexcept {
    const double value = alone + added;
    double magnitude = std::abs(value);
    if (magnitude > kKnee) {
        const double softer = kKnee + (kFullScale - kKnee) * std::tanh((magnitude - kKnee) / (kFullScale - kKnee));
        magnitude += (softer - magnitude) * (std::min)(std::abs(added) / kMixedLevel, 1.0);
    }
    return std::copysign((std::min)(magnitude, kLargest), value);
}

} // namespace

Apex6HapticFusion::Apex6HapticFusion(const Apex6FusionConfig& config)
    : config_(config), texture_(apex6RumbleTextureConfig(config.base), 1000),
      line_((std::max)(config.delayMs, 1U)) {}

bool Apex6HapticFusion::rumbleNear() const noexcept {
    if (sinceDelayedOnsetMs_ <= config_.matchMs) return true;
    const auto ahead = (std::min)(static_cast<std::size_t>(config_.matchMs), line_.size());
    for (std::size_t index = 0; index < ahead; ++index) {
        if (line_[(head_ + index) % line_.size()].onset) return true;
    }
    return false;
}

double Apex6HapticFusion::strongestAhead() const noexcept {
    double strongest = 0.0;
    for (std::size_t index = 0; index < line_.size() && index < kLookAheadMs; ++index) {
        const auto& entry = line_[(head_ + index) % line_.size()];
        strongest = (std::max)(strongest, level(entry.low, entry.high));
    }
    return strongest;
}

void Apex6HapticFusion::setSoundStrength(double strength) noexcept {
    soundStrength_ = std::clamp(strength, 0.0, 2.0);
}

Apex6FusionSample Apex6HapticFusion::next(const Apex6FusionInput& input) noexcept {
    const auto delayed = line_[head_];
    const double requested = level(input.low, input.high);
    sinceOnsetMs_ += 1.0;
    const double rise = requested - reference_;
    const bool onset = rise > kRumbleRise && sinceOnsetMs_ >= kRumbleGapMs;
    if (onset) {
        sinceOnsetMs_ = 0.0;
        reference_ = requested;
        ++stats_.rumbleOnsets;
    } else {
        reference_ += rise * (rise > 0.0 ? 1.0 / 60.0 : 1.0 / 20.0);
    }
    line_[head_] = {input.low, input.high, onset};
    head_ = (head_ + 1) % line_.size();

    sinceDelayedOnsetMs_ += 1.0;
    if (delayed.onset) {
        if (waiting_) ++stats_.unmatched;
        sinceDelayedOnsetMs_ = 0.0;
        waiting_ = true;
    }

    const double magnitude = (std::max)(std::abs(input.sound[0]), std::abs(input.sound[1]));
    envelope_ += (magnitude - envelope_) * (magnitude > envelope_ ? 1.0 : kEnvelopeRelease);
    background_ += (envelope_ - background_) * (envelope_ > background_ ? kBackgroundRise : kBackgroundFall);
    const double front = (std::max)(std::abs(input.foreground[0]), std::abs(input.foreground[1]));
    foreground_ += (front - foreground_) * (front > foreground_ ? 1.0 : kEnvelopeRelease);
    const bool loud = foreground_ > kSoundFloor;
    sinceLoudMs_ = loud ? 0.0 : sinceLoudMs_ + 1.0;
    if (foreground_ < foregroundBackground_ * kSoundRearm || !loud) soundArmed_ = true;
    const bool struck = loud && soundArmed_ && foreground_ > foregroundBackground_ * kSoundRise;
    foregroundBackground_ += (foreground_ - foregroundBackground_) *
        (foreground_ > foregroundBackground_ ? kForegroundRise : kBackgroundFall);
    sinceSoundMs_ += 1.0;
    if (struck) {
        soundArmed_ = false;
        sinceSoundMs_ = 0.0;
    }

    const bool near = rumbleNear();
    const bool late = waiting_ && sinceDelayedOnsetMs_ >= kSoundPatienceMs && sinceLoudMs_ <= kSoundPatienceMs;
    const bool heard = sinceSoundMs_ <= config_.matchMs && sinceLoudMs_ <= kSoundPatienceMs;
    if ((struck && near) || (delayed.onset && heard) || late) {
        if (!event_) {
            eventBackground_ = (std::min)(background_, envelope_ * 0.7);
            eventPeak_ = kSoundFloor;
        }
        force_ = strongestAhead();
        event_ = true;
        eventMs_ = 0.0;
        rumbleMs_ = 0.0;
        sinceRumbleMs_ = 0.0;
        ++stats_.matched;
        waiting_ = false;
        sinceDelayedOnsetMs_ = config_.matchMs + 1.0;
        if (struck) {
            for (std::size_t index = 0; index < line_.size() && index < config_.matchMs; ++index) {
                line_[(head_ + index) % line_.size()].onset = false;
            }
        }
    }
    if (waiting_ && sinceDelayedOnsetMs_ > config_.matchMs) {
        waiting_ = false;
        ++stats_.unmatched;
    }

    const double delayedLevel = level(delayed.low, delayed.high);
    const double above = (std::max)(envelope_ - eventBackground_, 0.0);
    std::array<double, 2> shaped{};
    if (event_) {
        eventMs_ += 1.0;
        if (delayedLevel > 0.1) {
            rumbleMs_ += 1.0;
            sinceRumbleMs_ = 0.0;
        } else {
            sinceRumbleMs_ += 1.0;
        }
        eventPeak_ = (std::max)(eventPeak_ - eventPeak_ * kPeakRelease, (std::max)(above, kSoundFloor));
        force_ = (std::max)(force_, strongestAhead());
        const double clean = envelope_ > 0.0 ? above / envelope_ : 0.0;
        const double gain = kFullScale * std::pow(force_, 0.7) * clean / eventPeak_;
        shaped = {input.sound[0] * gain, input.sound[1] * gain};
        const double patience = kTailMs + kTailPerRumble * rumbleMs_;
        const double end = kEventEnd + 0.5 * sinceRumbleMs_ / patience;
        const double earliest = static_cast<double>((std::min)(line_.size(), kLookAheadMs));
        if (eventMs_ > kLongestEventMs ||
            (eventMs_ > earliest && delayedLevel == 0.0 && above < eventPeak_ * end)) {
            event_ = false;
        }
    }
    blend_ += ((event_ ? 1.0 : 0.0) - blend_) * (event_ ? kBlendIn : kBlendOut);

    const auto base = config_.immediateShock ? texture_.next(input.low, input.high)
                                             : texture_.next(delayed.low, delayed.high);
    const double covered = event_ ? std::clamp(above / eventPeak_ / 0.35, 0.0, 1.0) : 0.0;
    const double baseGain =
        1.0 - (1.0 - config_.baseUnderSound) * covered * blend_ * (std::min)(soundStrength_, 1.0);
    if (stats_.rumbleOnsets != 0) alone_ += (config_.heardOnly - alone_) * kAloneChange;
    const double alone = soundStrength_ * alone_ * (1.0 - blend_);
    const double event = soundStrength_ * blend_;
    return {limited(input.recognized[0] * alone, shaped[0] * event + base.left * baseGain),
            limited(input.recognized[1] * alone, shaped[1] * event + base.right * baseGain)};
}

} // namespace asb::dualsense

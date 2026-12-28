#include "dualsense/Apex6EffectVoices.h"

#include <algorithm>
#include <cmath>

namespace asb::dualsense {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kQuietEngine = 0.15;
constexpr double kEngineRange = 0.75;
constexpr double kEngineLowestHz = 36.0;
constexpr double kEngineRangeHz = 46.0;
constexpr double kEngineSmallest = 5.0;
constexpr double kEngineLargest = 30.0;
constexpr double kEngineRise = 0.012;
constexpr double kEngineFall = 0.006;
constexpr double kFarFoot = 0.45;
constexpr double kSmallestDrop = 3.0;
constexpr double kDropRange = 4.0;
constexpr double kRainRise = 0.0015;
constexpr double kRainFall = 0.006;
constexpr std::uint32_t kRainSeed = 0x2F6E2B1U;

struct Loudness {
    double base;
    double perLevel;
    double largest;
};

constexpr std::array<Loudness, static_cast<std::size_t>(Apex6Effect::Engine)> kLoudness{{
    {34.0, 1.6, 105.0},
    {26.0, 1.8, 100.0},
    {14.0, 0.7, 34.0},
    {48.0, 1.2, 90.0},
    {11.25, 0.625, 21.25},
}};

double shape(std::size_t effect, double time) {
    const auto tone = [&](double hertz) { return std::sin(2.0 * kPi * hertz * time / 1000.0); };
    switch (static_cast<Apex6Effect>(effect)) {
    case Apex6Effect::Clash:
        return tone(150.0) * std::exp(-time / 9.0) + 0.45 * tone(95.0) * std::exp(-time / 45.0);
    case Apex6Effect::Strike:
        return tone(62.0) * std::exp(-time / 22.0);
    case Apex6Effect::Swing: {
        const double window = std::sin(kPi * (std::min)(time / 130.0, 1.0));
        return tone(90.0 + 0.5 * time) * window * window;
    }
    case Apex6Effect::Shot:
        return tone(95.0) * std::exp(-time / 11.0);
    default:
        return tone(78.0) * std::exp(-time / 10.0);
    }
}

} // namespace

bool Apex6BeatDetector::add(double score) noexcept {
    const double smooth = 0.25 * raw_[0] + 0.5 * raw_[1] + 0.25 * score;
    raw_ = {raw_[1], score};
    if (count_++ == 0) return false;
    ++sinceBeat_;
    const double earlier = smooth_[0];
    smooth_ = {smooth_[1], smooth_[2], smooth};
    if (smooth < threshold_ * 0.7 || (sinceBeat_ > 3 && earlier < threshold_ && smooth > earlier + 0.25)) armed_ = true;
    if (!armed_ || smooth < threshold_ || sinceBeat_ < kSmallestGap) return false;
    armed_ = false;
    sinceBeat_ = 0;
    return true;
}

void Apex6BeatDetector::reset() noexcept { *this = Apex6BeatDetector(threshold_); }

Apex6EffectVoices::Apex6EffectVoices(const Apex6EffectVoicesConfig& config) : config_(config) {
    for (auto& strength : config_.strength) strength = std::clamp(strength, 0.0, 2.0);
    config_.engineScores = (std::max)(config_.engineScores, std::size_t{1});
    config_.engineSureScores = std::clamp(config_.engineSureScores, std::size_t{1}, config_.engineScores);
    for (std::size_t effect = 0; effect < kShapes; ++effect) {
        detectors_[effect] = Apex6BeatDetector(std::clamp(config_.threshold[effect], 0.01, 1.0));
        double highest = 0.0;
        for (std::size_t index = 0; index < kShapeSamples; ++index) {
            shapes_[effect][index] = shape(effect, static_cast<double>(index));
            highest = (std::max)(highest, std::fabs(shapes_[effect][index]));
        }
        for (auto& value : shapes_[effect]) value /= highest;
    }
    for (std::size_t index = 0; index < kDropSamples; ++index) {
        const double time = static_cast<double>(index);
        dropShape_[index] = std::sin(2.0 * kPi * 140.0 * (time + 1.0) / 1000.0) * std::exp(-time / 5.0);
    }
    const double tallest = *std::max_element(dropShape_.begin(), dropShape_.end());
    for (auto& value : dropShape_) value /= tallest;
    reset();
}

void Apex6EffectVoices::reset() {
    for (auto& detector : detectors_) detector.reset();
    voices_.clear();
    engine_.clear();
    played_ = {};
    score_ = 0;
    lastHit_ = 0;
    lastHoof_ = 0;
    clashes_ = {};
    sureSteps_ = {};
    lastStep_ = 0;
    stepScores_ = {};
    stepValley_ = 1.0;
    lastBang_ = 0;
    blastStart_ = 0;
    rumble_ = 0.0;
    bangInQuiet_ = false;
    engineSum_ = 0.0;
    engineSureSum_ = 0.0;
    engineWanted_ = 0.0;
    engineLevel_ = 0.0;
    phase_ = 0.0;
    driving_ = false;
    leftFoot_ = false;
    drops_ = {};
    rain_ = 0.0;
    rainWanted_ = 0.0;
    rainLevel_ = 0.0;
    random_ = kRainSeed;
    raining_ = false;
}

void Apex6EffectVoices::followEngine(double score) noexcept {
    engine_.push_back(score);
    engineSum_ += score;
    engineSureSum_ += score;
    if (engine_.size() > config_.engineSureScores)
        engineSureSum_ -= engine_[engine_.size() - 1 - config_.engineSureScores];
    if (engine_.size() > config_.engineScores) {
        engineSum_ -= engine_.front();
        engine_.pop_front();
    }
    const double mean = engineSum_ / static_cast<double>(config_.engineScores);
    const bool fencing =
        clashes_[0] != 0 && score_ - clashes_[0] <= kFencingGap && score_ - clashes_[3] <= kFencingPause;
    const double sure = engineSureSum_ / static_cast<double>(config_.engineSureScores);
    driving_ = !fencing && (driving_ ? mean >= config_.engineOffScore || sure >= config_.engineOffScore
                                     : mean >= config_.engineOnScore || sure >= config_.engineSureScore);
    engineWanted_ = driving_ ? std::clamp((score - kQuietEngine) / kEngineRange, 0.0, 1.0) : 0.0;
}

void Apex6EffectVoices::followRain(double score, double opening) noexcept {
    rain_ += (score - rain_) * kRainSmoothing;
    raining_ = rain_ >= (raining_ ? config_.rainOffScore : config_.rainOnScore);
    rainWanted_ = raining_ && !driving_ && blastStart_ == 0 && opening < config_.busyOpening ? 1.0 : 0.0;
}

double Apex6EffectVoices::chance() noexcept {
    random_ ^= random_ << 13;
    random_ ^= random_ >> 17;
    random_ ^= random_ << 5;
    return static_cast<double>(random_) / 4294967296.0;
}

bool Apex6EffectVoices::hearStep(double score, bool sure) noexcept {
    const double smooth = 0.25 * stepScores_[0] + 0.5 * stepScores_[1] + 0.25 * score;
    const double before = stepScores_[2];
    const double peak = stepScores_[3];
    stepScores_ = {stepScores_[1], score, peak, smooth};
    stepValley_ = (std::min)(stepValley_, peak);
    bool step = sure;
    if (sure) {
        sureSteps_ = {sureSteps_[1], score_};
    } else {
        const bool walking = sureSteps_[0] != 0 && score_ - sureSteps_[0] <= kWalkScores;
        step = walking && score_ - lastStep_ >= kFaintStepGap && peak >= kFaintStep && peak > smooth &&
               peak >= before && peak - stepValley_ >= kFaintStepRise;
    }
    if (step) {
        lastStep_ = score_;
        stepValley_ = smooth;
    }
    return step;
}

void Apex6EffectVoices::followBlast(double opening, double rumble) noexcept {
    if (opening >= kBangOpening) {
        if (lastBang_ == 0 || score_ - lastBang_ > kBangGap) bangInQuiet_ = rumble_ < kQuietRumble;
        lastBang_ = score_;
    }
    rumble_ += (rumble - rumble_) * kRumbleSmoothing;
    if (blastStart_ != 0) {
        if (driving_ || rumble < kBlastEnd || score_ - blastStart_ > kLongestBlast) {
            blastStart_ = 0;
            lastBang_ = 0;
        }
    } else if (!driving_ && bangInQuiet_ && lastBang_ != 0 && score_ - lastBang_ <= kBlastWait &&
               rumble >= kBlastRumble) {
        blastStart_ = score_;
    }
}

std::optional<Apex6Effect> Apex6EffectVoices::add(const Apex6EffectScores& scores, double opening, bool hooves) {
    ++score_;
    if (hooves) lastHoof_ = score_;
    std::array<bool, kShapes> heard{};
    for (std::size_t effect = 0; effect < kShapes; ++effect) {
        heard[effect] = detectors_[effect].add(static_cast<double>(scores[effect])) && config_.strength[effect] > 0.0;
    }
    if (heard[static_cast<std::size_t>(Apex6Effect::Clash)]) {
        clashes_ = {clashes_[1], clashes_[2], clashes_[3], score_};
    }
    followEngine(static_cast<double>(scores[static_cast<std::size_t>(Apex6Effect::Engine)]));
    const auto step = static_cast<std::size_t>(Apex6Effect::Step);
    heard[step] = hearStep(static_cast<double>(scores[step]), heard[step]) && config_.strength[step] > 0.0;
    followBlast(opening, static_cast<double>(scores[static_cast<std::size_t>(Apex6Effect::Engine)]));
    followRain(static_cast<double>(scores[static_cast<std::size_t>(Apex6Effect::Rain)]), opening);
    const auto is = [&](Apex6Effect effect) { return heard[static_cast<std::size_t>(effect)]; };
    const bool busy = opening >= config_.busyOpening;
    const bool afterHit = lastHit_ != 0 && score_ - lastHit_ <= kHitGap;
    const bool riding = lastHoof_ != 0 && score_ - lastHoof_ <= kHoofGap;
    if ((is(Apex6Effect::Clash) && opening < config_.fullOpening) || (is(Apex6Effect::Strike) && !busy && !riding)) {
        lastHit_ = score_;
        return is(Apex6Effect::Clash) && opening < config_.fullOpening ? Apex6Effect::Clash : Apex6Effect::Strike;
    }
    if (driving_ || busy) return std::nullopt;
    if (is(Apex6Effect::Shot) && !afterHit && !riding) return Apex6Effect::Shot;
    if (is(Apex6Effect::Swing)) return Apex6Effect::Swing;
    if (is(Apex6Effect::Step) && !afterHit && !riding) return Apex6Effect::Step;
    return std::nullopt;
}

void Apex6EffectVoices::play(Apex6Effect effect, double left, double right) {
    const auto index = static_cast<std::size_t>(effect);
    if (index >= kShapes) return;
    const double level = (std::max)(left, right);
    const auto& loudness = kLoudness[index];
    const double strength =
        (std::min)(loudness.largest, loudness.base + loudness.perLevel * level) * config_.strength[index];
    double leftShare = 0.7 + 0.3 * left / (std::max)(level, 0.001);
    double rightShare = 0.7 + 0.3 * right / (std::max)(level, 0.001);
    if (effect == Apex6Effect::Step) {
        leftFoot_ = !leftFoot_;
        leftShare = leftFoot_ ? 1.0 : kFarFoot;
        rightShare = leftFoot_ ? kFarFoot : 1.0;
    }
    voices_.push_back({index, 0, strength * leftShare, strength * rightShare});
    ++played_[index];
}

std::array<double, 2> Apex6EffectVoices::next() noexcept {
    std::array<double, 2> output{};
    for (auto& voice : voices_) {
        const double value = shapes_[voice.shape][voice.age++];
        output[0] += voice.left * value;
        output[1] += voice.right * value;
    }
    std::erase_if(voices_, [](const Voice& voice) { return voice.age >= kShapeSamples; });
    engineLevel_ += (engineWanted_ - engineLevel_) * (engineWanted_ > engineLevel_ ? kEngineRise : kEngineFall);
    if (engineLevel_ > 0.02) {
        phase_ += 2.0 * kPi * (kEngineLowestHz + kEngineRangeHz * engineLevel_) / 1000.0;
        if (phase_ > 4.0 * kPi) phase_ -= 4.0 * kPi;
        const double amplitude = (kEngineSmallest + kEngineLargest * engineLevel_) *
                                 (std::min)(engineLevel_ / 0.05, 1.0) *
                                 config_.strength[static_cast<std::size_t>(Apex6Effect::Engine)];
        const double value = (std::sin(phase_) + 0.35 * std::sin(0.5 * phase_)) / 1.2 * amplitude;
        output[0] += value;
        output[1] += value;
    }
    rainLevel_ += (rainWanted_ - rainLevel_) * (rainWanted_ > rainLevel_ ? kRainRise : kRainFall);
    if (rainLevel_ > 0.02) {
        for (std::size_t side = 0; side < drops_.size(); ++side) {
            auto& drop = drops_[side];
            if (drop.age >= kDropSamples) {
                if (chance() >= kRainDropChance) continue;
                drop = {0, kSmallestDrop + kDropRange * chance()};
            }
            output[side] += drop.strength * dropShape_[drop.age++] * rainLevel_ *
                            config_.strength[static_cast<std::size_t>(Apex6Effect::Rain)];
        }
    }
    return output;
}

} // namespace asb::dualsense

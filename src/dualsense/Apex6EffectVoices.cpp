#include "dualsense/Apex6EffectVoices.h"

#include <algorithm>
#include <cmath>

namespace asb::dualsense {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kQuietEngine = 0.15;
constexpr double kEngineRange = 0.75;
constexpr double kHeldEngine = 0.6;
constexpr double kDrivenSmoothing = 1.0 / 3000.0;
constexpr double kEngineLowestHz = 36.0;
constexpr double kEngineRangeHz = 46.0;
constexpr double kEngineSmallest = 5.0;
constexpr double kEngineLargest = 30.0;
constexpr double kEngineRise = 0.012;
constexpr double kEngineFall = 0.006;
constexpr double kEngineSoundLowestHz = 28.0;
constexpr double kEngineSoundHighestHz = 170.0;
constexpr double kEngineSoundRms = 29.0;
constexpr double kEngineSoundPeak = 58.0;
constexpr double kEngineBurst = 1.15;
constexpr double kEngineBurstRiseMs = 4.0;
constexpr double kEngineBurstFallMs = 30.0;
constexpr double kEngineUsualRiseMs = 4000.0;
constexpr double kEngineUsualFallMs = 150.0;
constexpr double kQuietestEngineSound = 0.003;
constexpr double kQuietestSound = -70.0;
constexpr double kUsualRise = 0.027;
constexpr double kUsualFall = 0.003;
constexpr double kFirstSpeed = 30.0;
constexpr double kFullForce = -8.0;
constexpr double kSmallestForce = -16.0;
constexpr double kQuietForce = 0.35;
constexpr double kGearCutStep = 1.0 / 16.0;
constexpr double kLargestEngine = 110.0;
constexpr double kGearSampleRate = 4000.0;
constexpr double kGearLowestHz = 90.0;
constexpr double kGearBinsPerOctave = 48.0;
constexpr double kGearSmallestMatch = 0.42;
constexpr double kGearSmallestGain = 0.45;
constexpr std::uint64_t kGearQuietFrames = 25;
constexpr double kFarFoot = 0.45;
constexpr double kSmallestDrop = 3.0;
constexpr double kDropRange = 4.0;
constexpr double kRainRise = 0.0015;
constexpr double kRainFall = 0.006;
constexpr std::uint32_t kRainSeed = 0x2F6E2B1U;
constexpr std::array<double, 5> kDetune{1.0, 0.9, 1.1, 0.95, 1.06};
constexpr double kShapeEndMs = 360.0;
constexpr double kShapeFadeMs = 40.0;
constexpr double kToeAfterMs = 28.0;
constexpr double kLeastGrain = 0.5;
constexpr double kGrainRange = 1.0;
constexpr double kSlowestVoice = 0.8;
constexpr double kVoiceSpeedRange = 0.45;
constexpr double kShortFadeMs = 45.0;
constexpr double kTailLevel = 0.3;
constexpr double kTailRiseMs = 12.0;
constexpr double kTailFallMs = 85.0;
constexpr double kDebrisChance = 0.035;
constexpr double kDebrisSmallest = 5.0;
constexpr double kDebrisRange = 17.0;
constexpr double kDebrisFall = 1.0 / 700.0;
constexpr double kEngineGrain = 0.45;
constexpr double kLeastEngineEffort = 0.6;
constexpr double kMostEngineEffort = 1.6;
constexpr std::array<double, 6> kDropHz{140.0, 185.0, 115.0, 240.0, 160.0, 310.0};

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

double body(std::size_t effect, std::size_t variant, double time) {
    const double detune = kDetune[variant];
    const auto tone = [&](double hertz) { return std::sin(2.0 * kPi * hertz * detune * time / 1000.0); };
    const auto fall = [&](double ms) { return std::exp(-time / ms); };
    switch (static_cast<Apex6Effect>(effect)) {
    case Apex6Effect::Clash:
        return tone(150.0) * fall(9.0) + 0.35 * tone(95.0) * fall(45.0) +
               (1.0 - fall(6.0)) * (0.3 * tone(171.0) + 0.24 * tone(128.0) + 0.2 * tone(247.0)) * fall(130.0);
    case Apex6Effect::Strike:
        return tone(62.0) * fall(22.0) + 0.45 * (1.0 - fall(8.0)) * tone(50.0) * fall(70.0);
    case Apex6Effect::Swing: {
        const double window = std::sin(kPi * std::pow((std::min)(time / 210.0, 1.0), 1.25));
        return 0.65 * tone(90.0 + 0.3 * time) * window * window;
    }
    case Apex6Effect::Shot:
        return tone(95.0) * fall(11.0);
    default:
        return tone(78.0) * fall(10.0);
    }
}

double grainOf(std::size_t effect, std::size_t variant, double time) {
    const std::size_t seed = effect * 16 + variant;
    const auto fall = [&](double ms) { return std::exp(-time / ms); };
    switch (static_cast<Apex6Effect>(effect)) {
    case Apex6Effect::Clash:
        return 0.25 * apex6Grain(220.0, 420.0, seed, time) * fall(30.0);
    case Apex6Effect::Strike:
        return 0.4 * apex6Grain(90.0, 240.0, seed, time) * fall(28.0);
    case Apex6Effect::Swing: {
        const double window = std::sin(kPi * std::pow((std::min)(time / 210.0, 1.0), 1.25));
        return 0.45 * apex6Grain(110.0, 300.0, seed, time) * window * window;
    }
    case Apex6Effect::Shot:
        return 0.45 * (1.0 - fall(5.0)) * apex6Grain(45.0, 110.0, seed, time) * fall(48.0) +
               0.3 * apex6Grain(140.0, 300.0, seed + 7, time) * fall(14.0);
    default: {
        const double late = time - kToeAfterMs - 3.0 * static_cast<double>(variant);
        const double toe = late > 0.0 ? 0.5 * std::exp(-late / 9.0) : 0.0;
        return 0.45 * apex6Grain(150.0, 400.0, seed, time) * (fall(12.0) + toe);
    }
    }
}

} // namespace

double apex6Grain(double lowestHz, double highestHz, std::size_t seed, double timeMs) noexcept {
    constexpr int kPartials = 8;
    std::uint32_t state = 0x9E3779B9U * static_cast<std::uint32_t>(seed + 1);
    const auto draw = [&] {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return static_cast<double>(state) / 4294967296.0;
    };
    double sum = 0.0;
    for (int partial = 0; partial < kPartials; ++partial) {
        const double hertz = lowestHz + (highestHz - lowestHz) * (partial + draw()) / kPartials;
        const double phase = draw();
        sum += std::sin(2.0 * kPi * (hertz * timeMs / 1000.0 + phase));
    }
    return sum / 2.0;
}

void Apex6UsualLoudness::add(double left, double right) noexcept {
    power_ += std::isfinite(left) && std::isfinite(right) ? (left * left + right * right) / 2.0 : 0.0;
    if (++samples_ % kWindow == 0) {
        loudest_ = (std::max)(loudest_, power_ / static_cast<double>(kWindow));
        power_ = 0.0;
    }
    if (samples_ < kBlock) return;
    const double level = 10.0 * std::log10(loudest_ + 1e-12);
    if (level > kQuietestSound) {
        const double speed = blocks_ < kFirstBlocks ? kFirstSpeed : 1.0;
        if (blocks_ < kFirstBlocks) ++blocks_;
        usual_ += (level > usual_ ? kUsualRise : -kUsualFall) * speed;
    }
    loudest_ = 0.0;
    samples_ = 0;
}

double Apex6UsualLoudness::force(const std::deque<std::array<double, 2>>& sound) const noexcept {
    if (sound.size() < kWindow) return 1.0;
    double loudest = 0.0;
    for (std::size_t start = 0; start + kWindow <= (std::min)(sound.size(), kAhead); start += kWindow) {
        double power = 0.0;
        for (std::size_t at = start; at < start + kWindow; ++at) {
            power += (sound[at][0] * sound[at][0] + sound[at][1] * sound[at][1]) / 2.0;
        }
        loudest = (std::max)(loudest, power / static_cast<double>(kWindow));
    }
    const double level = 10.0 * std::log10(loudest + 1e-12) - usual_;
    const double share = std::clamp((level - kSmallestForce) / (kFullForce - kSmallestForce), 0.0, 1.0);
    return kQuietForce + (1.0 - kQuietForce) * share;
}

void Apex6UsualLoudness::reset() noexcept { *this = {}; }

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

Apex6EngineSound::Apex6EngineSound() noexcept {
    const auto design = [](double hertz, double q, bool high) {
        const double w0 = 2.0 * kPi * hertz / 1000.0;
        const double cosine = std::cos(w0);
        const double alpha = std::sin(w0) / (2.0 * q);
        const double a0 = 1.0 + alpha;
        const double edge = (high ? 1.0 + cosine : 1.0 - cosine) / a0;
        return Stage{edge / 2.0, high ? -edge : edge, edge / 2.0, -2.0 * cosine / a0, (1.0 - alpha) / a0};
    };
    stages_ = {design(kEngineSoundLowestHz, 0.5412, true), design(kEngineSoundLowestHz, 1.3066, true),
               design(kEngineSoundHighestHz, 0.5412, false), design(kEngineSoundHighestHz, 1.3066, false)};
}

void Apex6EngineSound::reset() noexcept {
    memory_ = {};
    for (auto& grain : grain_) grain.reset();
    power_ = 0.0;
    usual_ = 0.0;
}

std::array<double, 2> Apex6EngineSound::next(const std::array<double, 2>& sound) noexcept {
    std::array<double, 2> output{};
    for (std::size_t side = 0; side < output.size(); ++side) {
        double value = std::isfinite(sound[side]) ? sound[side] : 0.0;
        for (std::size_t index = 0; index < kStages; ++index) {
            const auto& stage = stages_[index];
            auto& memory = memory_[side][index];
            const double result = stage.b0 * value + memory[0];
            memory[0] = stage.b1 * value - stage.a1 * result + memory[1];
            memory[1] = stage.b2 * value - stage.a2 * result;
            value = result;
        }
        output[side] = value;
    }
    const double power = (output[0] * output[0] + output[1] * output[1]) / 2.0;
    power_ += (power - power_) / (power > power_ ? kEngineBurstRiseMs : kEngineBurstFallMs);
    usual_ += (power_ - usual_) / (power_ > usual_ ? kEngineUsualRiseMs : kEngineUsualFallMs);
    const double usual = (std::max)(std::sqrt(usual_), kQuietestEngineSound);
    const double now = std::sqrt(power_);
    const double gain = kEngineSoundRms / usual * (std::min)(1.0, kEngineBurst * usual / (std::max)(now, 1e-9));
    const double effort = now > kQuietestEngineSound
        ? std::clamp(now / usual, kLeastEngineEffort, kMostEngineEffort) : 0.0;
    for (std::size_t side = 0; side < output.size(); ++side) {
        const double value = output[side] * gain;
        const double noise = grain_[side].next();
        const double grained = value > 0.0 ? value * (std::max)(0.0, 1.0 + kEngineGrain * effort * noise) : value;
        output[side] = kEngineSoundPeak * std::tanh(grained / kEngineSoundPeak);
    }
    return output;
}

Apex6GearShiftDetector::Apex6GearShiftDetector() : cosines_(kBins * kWindow / 2), sines_(kBins * kWindow / 2) {
    const double middle = static_cast<double>(kTaps - 1) / 2.0;
    double sum = 0.0;
    std::array<double, kTaps> filter{};
    for (std::size_t tap = 0; tap < kTaps; ++tap) {
        const double at = static_cast<double>(tap) - middle;
        const double turn = 2.0 * kPi * static_cast<double>(tap) / static_cast<double>(kTaps - 1);
        const double cutoff = 2.0 * 1900.0 / 48000.0;
        const double ideal = at == 0.0 ? cutoff : std::sin(kPi * cutoff * at) / (kPi * at);
        filter[tap] = ideal * (0.42 - 0.5 * std::cos(turn) + 0.08 * std::cos(2.0 * turn));
        sum += filter[tap];
    }
    for (std::size_t tap = 0; tap < kTaps; ++tap) filter_[tap] = static_cast<float>(filter[tap] / sum);
    for (std::size_t bin = 0; bin < kBins; ++bin) {
        const double hertz = kGearLowestHz * std::exp2(static_cast<double>(bin) / kGearBinsPerOctave);
        for (std::size_t index = 0; index < kWindow / 2; ++index) {
            const double at = static_cast<double>(index) + 0.5;
            const double window = 0.5 + 0.5 * std::cos(2.0 * kPi * at / static_cast<double>(kWindow - 1));
            const double angle = 2.0 * kPi * hertz * at / kGearSampleRate;
            cosines_[bin * kWindow / 2 + index] = static_cast<float>(window * std::cos(angle));
            sines_[bin * kWindow / 2 + index] = static_cast<float>(window * std::sin(angle));
        }
    }
    reset();
}

void Apex6GearShiftDetector::reset() noexcept {
    input_ = {};
    inputAt_ = 0;
    heard_ = 0;
    kept_ = 0;
    samples_ = {};
    spectra_.clear();
    before_ = 0.0;
    quietFrames_ = 0;
}

Apex6GearShiftDetector::Spectrum Apex6GearShiftDetector::spectrum() const {
    constexpr std::size_t half = kWindow / 2;
    std::array<float, half> even{};
    std::array<float, half> odd{};
    const auto first = static_cast<std::size_t>(kept_ % kWindow);
    for (std::size_t index = 0; index < half; ++index) {
        const float after = samples_[(first + half + index) % kWindow];
        const float earlier = samples_[(first + half - 1 - index) % kWindow];
        even[index] = after + earlier;
        odd[index] = after - earlier;
    }
    std::array<double, kBins> level{};
    for (std::size_t bin = 0; bin < kBins; ++bin) {
        const float* cosine = &cosines_[bin * half];
        const float* sine = &sines_[bin * half];
        std::array<float, 8> real{};
        std::array<float, 8> imaginary{};
        for (std::size_t index = 0; index < half; index += 8) {
            for (std::size_t lane = 0; lane < 8; ++lane) {
                real[lane] += even[index + lane] * cosine[index + lane];
                imaginary[lane] += odd[index + lane] * sine[index + lane];
            }
        }
        double r = 0.0;
        double i = 0.0;
        for (std::size_t lane = 0; lane < 8; ++lane) {
            r += real[lane];
            i += imaginary[lane];
        }
        level[bin] = std::log(std::sqrt(r * r + i * i) + 1e-3);
    }
    Spectrum result{};
    constexpr int reach = 24;
    constexpr int last = static_cast<int>(kBins) - 1;
    for (int bin = 0; bin <= last; ++bin) {
        double around = 0.0;
        for (int near = bin - reach; near <= bin + reach; ++near)
            around += level[static_cast<std::size_t>(std::clamp(near, 0, last))];
        const auto at = static_cast<std::size_t>(bin);
        result[at] = static_cast<float>(std::clamp(level[at] - around / (2.0 * reach + 1.0), -1.0, 2.0));
    }
    return result;
}

double Apex6GearShiftDetector::shift() const {
    std::array<double, kBins> before{};
    std::array<double, kBins> after{};
    for (std::size_t bin = 0; bin < kBins; ++bin) {
        for (std::size_t frame = 0; frame < 8; ++frame) before[bin] += spectra_[frame][bin] / 8.0;
        for (std::size_t frame = kFrames - 3; frame < kFrames; ++frame) after[bin] += spectra_[frame][bin] / 3.0;
    }
    const auto match = [&](std::size_t lag) {
        const auto count = static_cast<double>(kBins - lag);
        double a = 0.0;
        double b = 0.0;
        double aa = 0.0;
        double bb = 0.0;
        double ab = 0.0;
        for (std::size_t bin = 0; bin + lag < kBins; ++bin) {
            const double u = before[bin + lag];
            const double v = after[bin];
            a += u;
            b += v;
            aa += u * u;
            bb += v * v;
            ab += u * v;
        }
        const double spread = (std::max)(aa / count - a * a / (count * count), 0.0) *
                              (std::max)(bb / count - b * b / (count * count), 0.0);
        return (ab / count - a * b / (count * count)) / (std::sqrt(spread) + 1e-6);
    };
    const auto best = [&](std::size_t first, std::size_t last) {
        double highest = -1.0;
        for (std::size_t lag = first; lag <= last; ++lag) highest = (std::max)(highest, match(lag));
        return highest;
    };
    const double moved = best(6, 14);
    if (moved < kGearSmallestMatch) return 0.0;
    const double gain = moved - best(0, 4);
    return gain >= kGearSmallestGain && moved >= best(19, 35) ? gain : 0.0;
}

void Apex6GearShiftDetector::process(const float* interleavedStereo, std::size_t frames, bool driving,
                                     std::vector<std::uint64_t>& shiftsMs) {
    if (!driving) {
        spectra_.clear();
        before_ = 0.0;
    }
    for (std::size_t frame = 0; frame < frames; ++frame) {
        const float mono = (interleavedStereo[2 * frame] + interleavedStereo[2 * frame + 1]) / 2.0F;
        input_[inputAt_] = std::isfinite(mono) ? mono : 0.0F;
        inputAt_ = (inputAt_ + 1) % kTaps;
        if (++heard_ % kDecimation != 0) continue;
        float value = 0.0F;
        for (std::size_t tap = 0; tap < kTaps; ++tap) value += filter_[tap] * input_[(inputAt_ + tap) % kTaps];
        samples_[static_cast<std::size_t>(kept_ % kWindow)] = value;
        ++kept_;
        if (kept_ % kHop != 0 || !driving || kept_ < kWindow) continue;
        if (quietFrames_ > 0) --quietFrames_;
        spectra_.push_back(spectrum());
        if (spectra_.size() > kFrames) spectra_.pop_front();
        if (spectra_.size() < kFrames) continue;
        const double now = shift();
        if (before_ > 0.0 && now <= before_ && quietFrames_ == 0) {
            const std::uint64_t heardMs = heard_ / 48;
            shiftsMs.push_back(heardMs - (std::min)(heardMs, kBehindMs));
            quietFrames_ = kGearQuietFrames;
        }
        before_ = now;
    }
}

Apex6EffectVoices::Apex6EffectVoices(const Apex6EffectVoicesConfig& config) : config_(config) {
    for (auto& strength : config_.strength) strength = std::clamp(strength, 0.0, 2.0);
    config_.engineScores = (std::max)(config_.engineScores, std::size_t{1});
    config_.engineSureScores = std::clamp(config_.engineSureScores, std::size_t{1}, config_.engineScores);
    config_.engineResumeScores = std::clamp(config_.engineResumeScores, std::size_t{1}, config_.engineScores);
    for (std::size_t effect = 0; effect < kShapes; ++effect) {
        detectors_[effect] = Apex6BeatDetector(std::clamp(config_.threshold[effect], 0.01, 1.0));
        for (std::size_t variant = 0; variant < kVariants; ++variant) {
            auto& deep = bodies_[effect][variant];
            auto& grain = grains_[effect][variant];
            double highest = 0.0;
            for (std::size_t index = 0; index < kShapeSamples; ++index) {
                const auto time = static_cast<double>(index);
                const double end = std::clamp((kShapeEndMs - time) / kShapeFadeMs, 0.0, 1.0);
                deep[index] = body(effect, variant, time) * end;
                grain[index] = grainOf(effect, variant, time) * end;
                highest = (std::max)(highest, std::fabs(deep[index] + grain[index]));
            }
            for (auto& value : deep) value /= highest;
            for (auto& value : grain) value /= highest;
        }
    }
    for (std::size_t which = 0; which < kDropShapes; ++which) {
        auto& drop = dropShapes_[which];
        for (std::size_t index = 0; index < kDropSamples; ++index) {
            const double time = static_cast<double>(index);
            drop[index] = std::sin(2.0 * kPi * kDropHz[which] * (time + 1.0) / 1000.0) * std::exp(-time / 5.0);
        }
        const double tallest = *std::max_element(drop.begin(), drop.end());
        for (auto& value : drop) value /= tallest;
    }
    for (std::size_t index = kGearKick; index < kGearSamples; ++index) {
        const double time = static_cast<double>(index - kGearKick);
        gearKick_[index] = 95.0 * std::sin(2.0 * kPi * 62.0 * time / 1000.0) * std::exp(-time / 26.0) +
                           40.0 * std::sin(2.0 * kPi * 140.0 * time / 1000.0) * std::exp(-time / 8.0) +
                           24.0 * apex6Grain(180.0, 400.0, 131, time) * std::exp(-time / 30.0);
    }
    reset();
}

void Apex6EffectVoices::reset() {
    for (auto& detector : detectors_) detector.reset();
    voices_.clear();
    engine_.clear();
    played_ = {};
    lastVariant_ = {};
    score_ = 0;
    lastHit_ = 0;
    lastHoof_ = 0;
    clashes_ = {};
    sureHits_ = {};
    hitPeaks_ = {};
    lastFaintHit_ = 0;
    hitForce_ = 1.0;
    sureSteps_ = {};
    lastStep_ = 0;
    stepGaps_ = {};
    earlySteps_ = 0;
    earlyStep_ = false;
    stepScores_ = {};
    stepValley_ = 1.0;
    lastBang_ = 0;
    blastStart_ = 0;
    rumble_ = 0.0;
    bangInQuiet_ = false;
    engineSum_ = 0.0;
    engineSureSum_ = 0.0;
    engineResumeSum_ = 0.0;
    engineRan_ = 0;
    engineWanted_ = 0.0;
    driven_ = 0.0;
    drivenForCertain_ = 0.0;
    engineLost_ = 0;
    engineHeld_ = false;
    engineLevel_ = 0.0;
    phase_ = 0.0;
    engineSound_.reset();
    gearAge_ = kGearSamples;
    gearCut_ = 1.0;
    gearShifts_ = 0;
    driving_ = false;
    leftFoot_ = false;
    drops_ = {};
    debris_ = {};
    debrisLevel_ = 0.0;
    tailNoise_.reset();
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
    engineResumeSum_ += score;
    if (engine_.size() > config_.engineSureScores)
        engineSureSum_ -= engine_[engine_.size() - 1 - config_.engineSureScores];
    if (engine_.size() > config_.engineResumeScores)
        engineResumeSum_ -= engine_[engine_.size() - 1 - config_.engineResumeScores];
    if (engine_.size() > config_.engineScores) {
        engineSum_ -= engine_.front();
        engine_.pop_front();
    }
    const double mean = engineSum_ / static_cast<double>(config_.engineScores);
    const bool fencing =
        clashes_[0] != 0 && score_ - clashes_[0] <= kFencingGap && score_ - clashes_[3] <= kFencingPause;
    const double sure = engineSureSum_ / static_cast<double>(config_.engineSureScores);
    const double latest = engineResumeSum_ / static_cast<double>(config_.engineResumeScores);
    const bool resuming = engineRan_ >= config_.engineResumeAfter && engineLost_ <= config_.engineResumeWithin &&
                          latest >= config_.engineResumeScore && sure >= config_.engineOffScore;
    driving_ = !fencing && (driving_ ? mean >= config_.engineOffScore || sure >= config_.engineOffScore
                                     : mean >= config_.engineOnScore || sure >= config_.engineSureScore || resuming);
    engineRan_ = driving_ ? engineRan_ + 1 : engineLost_ > config_.engineResumeWithin ? 0 : engineRan_;
    driven_ += ((driving_ ? 1.0 : 0.0) - driven_) * kDrivenSmoothing;
    const bool certain = driving_ && sure >= config_.engineCertainScore;
    drivenForCertain_ += ((certain ? 1.0 : 0.0) - drivenForCertain_) * kDrivenSmoothing;
    const bool settled =
        driven_ >= config_.engineHoldAfter && drivenForCertain_ >= config_.engineCertainShare * driven_;
    engineLost_ = driving_ ? 0 : engineLost_ + 1;
    engineHeld_ = !driving_ && !fencing && (engineHeld_ || engineLost_ == 1) && settled &&
                  engineLost_ <= config_.engineLongestHold && mean >= config_.engineHoldScore;
    const double level = std::clamp((score - kQuietEngine) / kEngineRange, 0.0, 1.0);
    engineWanted_ = driving_ ? level : engineHeld_ ? (std::max)(level, kHeldEngine) : 0.0;
}

void Apex6EffectVoices::followRain(double score, double opening) noexcept {
    rain_ += (score - rain_) * kRainSmoothing;
    raining_ = rain_ >= (raining_ ? config_.rainOffScore : config_.rainOnScore);
    rainWanted_ = raining_ && !driving_ && !engineHeld_ && blastStart_ == 0 && opening < config_.busyOpening ? 1.0 : 0.0;
}

double Apex6EffectVoices::chance() noexcept {
    random_ ^= random_ << 13;
    random_ ^= random_ >> 17;
    random_ ^= random_ << 5;
    return static_cast<double>(random_) / 4294967296.0;
}

double Apex6EffectVoices::pace() const noexcept {
    auto gaps = stepGaps_;
    std::sort(gaps.begin(), gaps.end());
    const double usual = gaps[1];
    if (usual < kFastestPace || usual > kSlowestPace) return 0.0;
    if (usual - gaps[0] > kPaceSpread * usual || gaps[2] - usual > kPaceSpread * usual) return 0.0;
    return static_cast<double>(score_ - lastStep_) <= kPaceMemory * usual ? usual : 0.0;
}

bool Apex6EffectVoices::hearStep(double score, bool sure) noexcept {
    const double smooth = 0.25 * stepScores_[0] + 0.5 * stepScores_[1] + 0.25 * score;
    const double before = stepScores_[2];
    const double peak = stepScores_[3];
    stepScores_ = {stepScores_[1], score, peak, smooth};
    stepValley_ = (std::min)(stepValley_, peak);
    const auto gap = static_cast<double>(score_ - lastStep_);
    const double usual = pace();
    bool step = sure;
    if (sure) {
        sureSteps_ = {sureSteps_[1], score_};
    } else {
        const bool walking = sureSteps_[0] != 0 && score_ - sureSteps_[0] <= kWalkScores;
        const double beats = usual > 0.0 ? std::round(gap / usual) : 0.0;
        const bool expected = beats >= 1.0 && std::fabs(gap / usual - beats) <= kPaceWindow;
        step = walking && score_ - lastStep_ >= kFaintStepGap && peak >= (expected ? kExpectedStep : kFaintStep) &&
               peak > smooth && peak >= before &&
               peak - stepValley_ >= (expected ? kExpectedStepRise : kFaintStepRise);
    }
    if (step && gap < kEarlyStep * usual && earlySteps_ < kMostEarlySteps) {
        ++earlySteps_;
        earlyStep_ = true;
        stepValley_ = smooth;
        return false;
    }
    if (step) {
        if (lastStep_ != 0) stepGaps_ = {stepGaps_[1], stepGaps_[2], gap};
        if (!earlyStep_) earlySteps_ = 0;
        earlyStep_ = false;
        lastStep_ = score_;
        stepValley_ = smooth;
    }
    return step;
}

double Apex6EffectVoices::faintPeak(ScorePeak& follower, double score) noexcept {
    const double smooth = 0.25 * follower.scores[0] + 0.5 * follower.scores[1] + 0.25 * score;
    const double before = follower.scores[2];
    const double peak = follower.scores[3];
    follower.scores = {follower.scores[1], score, peak, smooth};
    follower.valley = (std::min)(follower.valley, peak);
    if (peak < kFaintHit || peak <= smooth || peak < before || peak - follower.valley < kFaintHitRise) return 0.0;
    follower.valley = smooth;
    return peak;
}

std::optional<Apex6Effect> Apex6EffectVoices::hearFaintHit(const Apex6EffectScores& scores) noexcept {
    std::optional<Apex6Effect> hit;
    double highest = 0.0;
    for (const auto effect : {Apex6Effect::Clash, Apex6Effect::Strike}) {
        const auto index = static_cast<std::size_t>(effect);
        const double peak = faintPeak(hitPeaks_[index], static_cast<double>(scores[index]));
        if (peak <= highest || peak >= config_.threshold[index] || config_.strength[index] <= 0.0) continue;
        highest = peak;
        hit = effect;
    }
    const bool fighting = sureHits_.front() != 0 && score_ - sureHits_.front() <= kFightScores;
    const bool tooSoon = (lastHit_ != 0 && score_ - lastHit_ <= kHitGap) ||
                         (lastFaintHit_ != 0 && score_ - lastFaintHit_ <= kHitGap);
    if (!hit || !fighting || tooSoon) return std::nullopt;
    hitForce_ = kFaintHitForce + highest;
    return hit;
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
    hitForce_ = 1.0;
    const auto faintHit = hearFaintHit(scores);
    for (const auto effect : {Apex6Effect::Clash, Apex6Effect::Strike}) {
        if (!heard[static_cast<std::size_t>(effect)]) continue;
        std::rotate(sureHits_.begin(), sureHits_.begin() + 1, sureHits_.end());
        sureHits_.back() = score_;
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
        hitForce_ = 1.0;
        return is(Apex6Effect::Clash) && opening < config_.fullOpening ? Apex6Effect::Clash : Apex6Effect::Strike;
    }
    if (driving_ || busy) return std::nullopt;
    if (is(Apex6Effect::Shot) && !afterHit && !riding) return Apex6Effect::Shot;
    if (is(Apex6Effect::Swing)) return Apex6Effect::Swing;
    if (faintHit && !riding && !engineHeld_) {
        lastFaintHit_ = score_;
        return faintHit;
    }
    if (is(Apex6Effect::Step) && !afterHit && !riding) return Apex6Effect::Step;
    return std::nullopt;
}

void Apex6EffectVoices::play(Apex6Effect effect, double left, double right, double force, const Apex6Timbre& timbre) {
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
    if (effect == Apex6Effect::Clash || effect == Apex6Effect::Strike) force *= hitForce_;
    const auto variant =
        (lastVariant_[index] + 1 + static_cast<std::size_t>(chance() * (kVariants - 1))) % kVariants;
    lastVariant_[index] = variant;
    if (effect != Apex6Effect::Step) {
        force *= 0.85 + 0.15 * chance();
        for (auto& voice : voices_) {
            if (voice.shape != static_cast<std::size_t>(Apex6Effect::Step) && voice.cut == 0) voice.cut = kCutSamples;
        }
    }
    const double crisp = std::clamp(timbre.crisp, 0.0, 1.0);
    const double tail = std::clamp(timbre.tail, 0.0, 1.0);
    const bool small = effect == Apex6Effect::Step || effect == Apex6Effect::Swing;
    voices_.push_back({.shape = index,
                       .variant = variant,
                       .speed = kSlowestVoice + kVoiceSpeedRange * crisp,
                       .tail = small ? 0.0 : kTailLevel * tail,
                       .fadeStep = small ? 1.0 : std::exp(-(std::max)(0.0, 0.5 - tail) / kShortFadeMs),
                       .grain = kLeastGrain + kGrainRange * crisp,
                       .left = strength * force * leftShare,
                       .right = strength * force * rightShare});
    ++played_[index];
}

void Apex6EffectVoices::shiftGear(std::size_t lateMs) noexcept {
    if (!driving_ || gearAge_ < kGearSamples) return;
    gearAge_ = (std::min)(lateMs, kLatestGear);
    ++gearShifts_;
}

std::array<double, 2> Apex6EffectVoices::next(const std::array<double, 2>* sound) noexcept {
    std::array<double, 2> output{};
    const double tailNoise = tailNoise_.next();
    for (auto& voice : voices_) {
        const auto at = static_cast<std::size_t>(voice.age);
        const double part = voice.age - static_cast<double>(at);
        const auto& deep = bodies_[voice.shape][voice.variant];
        const auto& fine = grains_[voice.shape][voice.variant];
        const auto next = (std::min)(at + 1, kShapeSamples - 1);
        double value = (deep[at] + voice.grain * fine[at]) * (1.0 - part) + (deep[next] + voice.grain * fine[next]) * part;
        value *= voice.fade;
        voice.fade *= voice.fadeStep;
        if (voice.tail > 0.0) {
            value += voice.tail * tailNoise * (1.0 - std::exp(-voice.age / kTailRiseMs)) *
                     std::exp(-voice.age / kTailFallMs) * std::clamp((kShapeEndMs - voice.age) / kShapeFadeMs, 0.0, 1.0);
        }
        voice.age += voice.speed;
        if (voice.cut > 0) {
            value *= static_cast<double>(--voice.cut) / static_cast<double>(kCutSamples);
            if (voice.cut == 0) voice.age = kShapeEndMs;
        }
        output[0] += voice.left * value;
        output[1] += voice.right * value;
    }
    std::erase_if(voices_, [](const Voice& voice) { return voice.age >= kShapeEndMs; });
    engineLevel_ += (engineWanted_ - engineLevel_) * (engineWanted_ > engineLevel_ ? kEngineRise : kEngineFall);
    const auto engineSound = sound ? engineSound_.next(*sound) : std::array<double, 2>{};
    const double gearWanted = gearAge_ < kGearCut ? 0.0 : 1.0;
    gearCut_ += std::clamp(gearWanted - gearCut_, -kGearCutStep, kGearCutStep);
    const double kick = gearAge_ < kGearSamples ? gearKick_[gearAge_] : 0.0;
    if (gearAge_ < kGearSamples) ++gearAge_;
    if (engineLevel_ > 0.02 && sound) {
        const double strength = engineLevel_ * config_.strength[static_cast<std::size_t>(Apex6Effect::Engine)];
        for (std::size_t side = 0; side < output.size(); ++side)
            output[side] += std::clamp(engineSound[side] * gearCut_ + kick, -kLargestEngine, kLargestEngine) * strength;
    } else if (engineLevel_ > 0.02) {
        phase_ += 2.0 * kPi * (kEngineLowestHz + kEngineRangeHz * engineLevel_) / 1000.0;
        if (phase_ > 4.0 * kPi) phase_ -= 4.0 * kPi;
        const double amplitude = (kEngineSmallest + kEngineLargest * engineLevel_) *
                                 (std::min)(engineLevel_ / 0.05, 1.0) *
                                 config_.strength[static_cast<std::size_t>(Apex6Effect::Engine)];
        const double value = (std::sin(phase_) + 0.35 * std::sin(0.5 * phase_)) / 1.2 * amplitude;
        output[0] += value;
        output[1] += value;
    }
    debrisLevel_ = blasting() ? 1.0 : (std::max)(0.0, debrisLevel_ - kDebrisFall);
    if (debrisLevel_ > 0.0) {
        for (std::size_t index = 0; index < debris_.size(); ++index) {
            auto& bit = debris_[index];
            if (bit.age >= kDropSamples) {
                if (chance() >= kDebrisChance * debrisLevel_ * debrisLevel_) continue;
                bit = {0, static_cast<std::size_t>(chance() * kDropShapes) % kDropShapes,
                       (kDebrisSmallest + kDebrisRange * chance() * chance()) * debrisLevel_};
            }
            const double value = bit.strength * dropShapes_[bit.shape][bit.age++];
            output[index % 2] += value;
            output[1 - index % 2] += value * kFarFoot;
        }
    }
    rainLevel_ += (rainWanted_ - rainLevel_) * (rainWanted_ > rainLevel_ ? kRainRise : kRainFall);
    if (rainLevel_ > 0.02) {
        for (std::size_t side = 0; side < drops_.size(); ++side) {
            auto& drop = drops_[side];
            if (drop.age >= kDropSamples) {
                if (chance() >= kRainDropChance) continue;
                drop = {0, static_cast<std::size_t>(chance() * kDropShapes) % kDropShapes,
                        kSmallestDrop + kDropRange * chance()};
            }
            output[side] += drop.strength * dropShapes_[drop.shape][drop.age++] * rainLevel_ *
                            config_.strength[static_cast<std::size_t>(Apex6Effect::Rain)];
        }
    }
    return output;
}

} // namespace asb::dualsense

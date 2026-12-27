#include "dualsense/Apex6EventRecognizer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <utility>

namespace asb::dualsense {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr std::array<std::uint8_t, 4> kMagic{'A', 'S', 'B', 'E'};
constexpr std::uint32_t kSingleVersion = 1;
constexpr std::uint32_t kRhythmVersion = 2;
constexpr std::uint32_t kEffectVersion = 3;
constexpr std::uint32_t kSecondActionVersion = 4;
constexpr std::uint32_t kMaximumWidth = 512;
constexpr float kLogOffset = 0.001F;
constexpr double kWaveformFullScale = 32767.0;
constexpr double kMotorFullScale = 127.0;
constexpr double kSmallestBeatLevel = 2.0;
constexpr double kSmallestThump = 18.0;
constexpr double kThumpPerLevel = 2.2;
constexpr double kLargestThump = 110.0;
constexpr std::uint64_t kGallopScores = 200;
constexpr std::uint64_t kStepScores = 12;
constexpr double kFaintBlast = 0.001;

double melScale(double frequency) { return 1127.0 * std::log(1.0 + frequency / 700.0); }

double motorLevel(std::int16_t left, std::int16_t right) {
    return (std::max)(std::fabs(static_cast<double>(left)), std::fabs(static_cast<double>(right))) *
           kMotorFullScale / kWaveformFullScale;
}

float sigmoid(float value) { return 1.0F / (1.0F + std::exp(-value)); }

void multiply(const std::vector<float>& weights, const float* input, std::size_t inputs,
              const std::vector<float>& bias, std::vector<float>& output) {
    for (std::size_t row = 0; row < output.size(); ++row) {
        const float* line = weights.data() + row * inputs;
        float sum = bias[row];
        for (std::size_t column = 0; column < inputs; ++column) sum += line[column] * input[column];
        output[row] = sum;
    }
}

} // namespace

Apex6EventRecognizer::Apex6EventRecognizer() : melWeights_(kMels * kBins) {
    constexpr double kCutoff = 0.94 / 3.0;
    double total = 0.0;
    std::array<double, kTaps> taps{};
    for (std::size_t index = 0; index < kTaps; ++index) {
        const double offset = static_cast<double>(index) - static_cast<double>(kTaps - 1) / 2.0;
        const double sinc = offset == 0.0 ? 1.0 : std::sin(kPi * kCutoff * offset) / (kPi * kCutoff * offset);
        const double phase = 2.0 * kPi * static_cast<double>(index) / static_cast<double>(kTaps - 1);
        taps[index] = sinc * (0.42 - 0.5 * std::cos(phase) + 0.08 * std::cos(2.0 * phase));
        total += taps[index];
    }
    for (std::size_t index = 0; index < kTaps; ++index) taps_[index] = static_cast<float>(taps[index] / total);
    for (std::size_t index = 0; index < kWindow; ++index) {
        hann_[index] = static_cast<float>(
            0.5 - 0.5 * std::cos(2.0 * kPi * static_cast<double>(index) / static_cast<double>(kWindow)));
    }
    for (std::size_t index = 0; index < kTransform / 2; ++index) {
        const double angle = 2.0 * kPi * static_cast<double>(index) / static_cast<double>(kTransform);
        cosine_[index] = static_cast<float>(std::cos(angle));
        sine_[index] = static_cast<float>(-std::sin(angle));
    }
    const double lowest = melScale(125.0);
    const double step = (melScale(7500.0) - lowest) / static_cast<double>(kMels + 1);
    for (std::size_t band = 0; band < kMels; ++band) {
        const double lower = lowest + step * static_cast<double>(band);
        for (std::size_t bin = 1; bin < kBins; ++bin) {
            const double position = melScale(static_cast<double>(bin) * 16000.0 / static_cast<double>(kTransform));
            const double weight = (std::min)((position - lower) / step, (lower + 2.0 * step - position) / step);
            melWeights_[band * kBins + bin] = static_cast<float>((std::max)(0.0, weight));
        }
    }
    reset();
}

void Apex6EventRecognizer::reset() {
    input_.assign((kTaps - 1) / 2, 0.0F);
    decimated_.clear();
    hasPrevious_ = false;
    std::fill(state_.begin(), state_.end(), 0.0F);
}

bool Apex6EventRecognizer::load(const std::string& path, std::string& error) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        error = "cannot read " + path;
        return false;
    }
    const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    return parse(bytes, error);
}

bool Apex6EventRecognizer::parse(const std::vector<std::uint8_t>& bytes, std::string& error) {
    constexpr std::size_t kSmallestHeader = 32;
    const auto word = [&](std::size_t offset) {
        return static_cast<std::uint32_t>(bytes[offset]) | static_cast<std::uint32_t>(bytes[offset + 1]) << 8 |
               static_cast<std::uint32_t>(bytes[offset + 2]) << 16 |
               static_cast<std::uint32_t>(bytes[offset + 3]) << 24;
    };
    const auto real = [&](std::size_t offset) {
        const std::uint32_t bits = word(offset);
        float value = 0.0F;
        std::memcpy(&value, &bits, sizeof(value));
        return value;
    };
    if (bytes.size() < kSmallestHeader + sizeof(std::uint32_t) ||
        !std::equal(kMagic.begin(), kMagic.end(), bytes.begin()) ||
        word(4) < kSingleVersion || word(4) > kSecondActionVersion) {
        error = "this is not a sound recognition model";
        return false;
    }
    const bool secondAction = word(4) >= kSecondActionVersion;
    const bool effects = word(4) >= kEffectVersion;
    const bool rhythmic = word(4) >= kRhythmVersion;
    const std::size_t named = (rhythmic ? 1 : 0) + (effects ? kApex6EffectCount : 0) + (secondAction ? 1 : 0);
    const std::size_t header = kSmallestHeader + named * sizeof(std::uint32_t);
    if (bytes.size() < header) {
        error = "the sound recognition model is truncated";
        return false;
    }
    const std::size_t inputs = word(8);
    const std::size_t projection = word(12);
    const std::size_t hidden = word(16);
    const std::size_t outputs = word(20);
    const std::size_t rhythmOutput = rhythmic ? word(kSmallestHeader) : outputs;
    std::array<std::size_t, kApex6EffectCount> effectOutputs{};
    bool effectsFit = true;
    for (std::size_t effect = 0; effects && effect < kApex6EffectCount; ++effect) {
        effectOutputs[effect] = word(kSmallestHeader + (effect + 1) * sizeof(std::uint32_t));
        effectsFit = effectsFit && effectOutputs[effect] + 1 < outputs;
    }
    const std::size_t secondActionOutput =
        secondAction ? word(kSmallestHeader + (kApex6EffectCount + 1) * sizeof(std::uint32_t)) : outputs;
    const float mean = real(24);
    const float deviation = real(28);
    if (inputs != 2 * kMels || projection == 0 || projection > kMaximumWidth || hidden == 0 ||
        hidden > kMaximumWidth || outputs == 0 || outputs > kMaximumWidth ||
        (rhythmic && rhythmOutput + 1 >= outputs) || !effectsFit ||
        (secondAction && secondActionOutput + 1 >= outputs) || !std::isfinite(mean) ||
        !std::isfinite(deviation) || deviation <= 0.0F) {
        error = "the sound recognition model has an unexpected shape";
        return false;
    }
    const std::array<std::size_t, 8> sizes{projection * inputs, projection, 3 * hidden * projection,
                                           3 * hidden * hidden, 3 * hidden, 3 * hidden, outputs * hidden, outputs};
    std::size_t count = 0;
    for (const auto size : sizes) count += size;
    if (bytes.size() != header + count * sizeof(float)) {
        error = "the sound recognition model is truncated";
        return false;
    }
    std::array<std::vector<float>, 8> values;
    std::size_t offset = header;
    for (std::size_t index = 0; index < sizes.size(); ++index) {
        values[index].resize(sizes[index]);
        for (auto& value : values[index]) {
            value = real(offset);
            offset += sizeof(float);
            if (!std::isfinite(value)) {
                error = "the sound recognition model holds invalid numbers";
                return false;
            }
        }
    }
    projectionWeights_ = std::move(values[0]);
    projectionBias_ = std::move(values[1]);
    inputWeights_ = std::move(values[2]);
    stateWeights_ = std::move(values[3]);
    inputBias_ = std::move(values[4]);
    stateBias_ = std::move(values[5]);
    outputWeights_ = std::move(values[6]);
    outputBias_ = std::move(values[7]);
    projection_ = projection;
    hidden_ = hidden;
    outputs_ = outputs;
    rhythmOutput_ = rhythmOutput;
    effectOutputs_ = effectOutputs;
    hasEffects_ = effects;
    secondActionOutput_ = secondActionOutput;
    mean_ = mean;
    deviation_ = deviation;
    projected_.assign(projection, 0.0F);
    state_.assign(hidden, 0.0F);
    fromInput_.assign(3 * hidden, 0.0F);
    fromState_.assign(3 * hidden, 0.0F);
    reset();
    return true;
}

void Apex6EventRecognizer::analyse(const float* window) {
    std::size_t reversed = 0;
    for (std::size_t index = 0; index < kTransform; ++index) {
        real_[reversed] = index < kWindow ? window[index] * hann_[index] : 0.0F;
        imaginary_[reversed] = 0.0F;
        std::size_t bit = kTransform >> 1;
        while (bit != 0 && (reversed & bit) != 0) {
            reversed ^= bit;
            bit >>= 1;
        }
        reversed |= bit;
    }
    for (std::size_t size = 2; size <= kTransform; size *= 2) {
        const std::size_t half = size / 2;
        const std::size_t stride = kTransform / size;
        for (std::size_t start = 0; start < kTransform; start += size) {
            for (std::size_t index = 0; index < half; ++index) {
                const float c = cosine_[index * stride];
                const float s = sine_[index * stride];
                const std::size_t upper = start + index;
                const std::size_t lower = upper + half;
                const float re = real_[lower] * c - imaginary_[lower] * s;
                const float im = real_[lower] * s + imaginary_[lower] * c;
                real_[lower] = real_[upper] - re;
                imaginary_[lower] = imaginary_[upper] - im;
                real_[upper] += re;
                imaginary_[upper] += im;
            }
        }
    }
    std::array<float, kBins> magnitude{};
    for (std::size_t bin = 0; bin < kBins; ++bin) {
        magnitude[bin] = std::sqrt(real_[bin] * real_[bin] + imaginary_[bin] * imaginary_[bin]);
    }
    for (std::size_t band = 0; band < kMels; ++band) {
        const float* weights = melWeights_.data() + band * kBins;
        float sum = 0.0F;
        for (std::size_t bin = 0; bin < kBins; ++bin) sum += weights[bin] * magnitude[bin];
        mel_[band] = (std::log(sum + kLogOffset) - mean_) / deviation_;
    }
}

void Apex6EventRecognizer::advance() {
    std::array<float, 2 * kMels> features{};
    for (std::size_t band = 0; band < kMels; ++band) {
        features[band] = mel_[band];
        features[kMels + band] = hasPrevious_ ? mel_[band] - previousMel_[band] : 0.0F;
    }
    previousMel_ = mel_;
    hasPrevious_ = true;
    multiply(projectionWeights_, features.data(), features.size(), projectionBias_, projected_);
    for (auto& value : projected_) value = (std::max)(value, 0.0F);
    multiply(inputWeights_, projected_.data(), projection_, inputBias_, fromInput_);
    multiply(stateWeights_, state_.data(), hidden_, stateBias_, fromState_);
    for (std::size_t unit = 0; unit < hidden_; ++unit) {
        const float resetGate = sigmoid(fromInput_[unit] + fromState_[unit]);
        const float updateGate = sigmoid(fromInput_[hidden_ + unit] + fromState_[hidden_ + unit]);
        const float candidate = std::tanh(fromInput_[2 * hidden_ + unit] + resetGate * fromState_[2 * hidden_ + unit]);
        state_[unit] = (1.0F - updateGate) * candidate + updateGate * state_[unit];
    }
}

float Apex6EventRecognizer::score(std::size_t output) const {
    const float* weights = outputWeights_.data() + output * hidden_;
    float sum = outputBias_[output];
    for (std::size_t unit = 0; unit < hidden_; ++unit) sum += weights[unit] * state_[unit];
    return sigmoid(sum);
}

void Apex6EventRecognizer::process(
    const float* interleavedStereo, std::size_t frames, std::vector<float>& scores, std::vector<float>* rhythm,
    std::vector<Apex6EffectScores>* effects) {
    if (!loaded()) return;
    for (std::size_t frame = 0; frame < frames; ++frame) {
        const float value = (interleavedStereo[frame * 2] + interleavedStereo[frame * 2 + 1]) * 0.5F;
        input_.push_back(std::isfinite(value) ? value : 0.0F);
    }
    std::size_t position = 0;
    for (; position + kTaps <= input_.size(); position += kDecimation) {
        float sum = 0.0F;
        for (std::size_t tap = 0; tap < kTaps; ++tap) sum += taps_[tap] * input_[position + tap];
        decimated_.push_back(sum);
    }
    input_.erase(input_.begin(), input_.begin() + static_cast<std::ptrdiff_t>((std::min)(position, input_.size())));
    std::size_t start = 0;
    for (; start + kWindow <= decimated_.size(); start += kHop) {
        analyse(decimated_.data() + start);
        advance();
        const float action = score(outputs_ - 1);
        scores.push_back(secondActionOutput_ < outputs_ ? (std::max)(action, score(secondActionOutput_)) : action);
        if (rhythm && hasRhythm()) rhythm->push_back(score(rhythmOutput_));
        if (effects && hasEffects_) {
            auto& heard = effects->emplace_back();
            for (std::size_t effect = 0; effect < kApex6EffectCount; ++effect) {
                heard[effect] = score(effectOutputs_[effect]);
            }
        }
    }
    decimated_.erase(decimated_.begin(), decimated_.begin() + static_cast<std::ptrdiff_t>(start));
}

Apex6EventGate::Apex6EventGate(const Apex6EventGateConfig& config)
    : config_(config), detector_(std::clamp(config.rhythmScore, 0.01, 1.0)), voices_(config.effects) {
    const auto block = static_cast<double>(DualSenseFeedback{}.leftHapticSamples.size());
    config_.delayMs = (std::max)(config_.delayMs, 0.0);
    config_.floor = std::clamp(config_.floor, 0.0, 1.0);
    config_.highScore = (std::max)(config_.highScore, config_.lowScore + 0.001);
    config_.rhythmStrength = std::clamp(config_.rhythmStrength, 0.0, 1.0);
    config_.effectStrength = std::clamp(config_.effectStrength, 0.0, 2.0);
    config_.rhythmFrequencyHz = std::clamp(config_.rhythmFrequencyHz, 20.0, 400.0);
    config_.rhythmDecayMs = std::clamp(config_.rhythmDecayMs, 2.0, 60.0);
    delayBlocks_ = static_cast<std::size_t>(std::ceil(config_.delayMs / block));
    double highest = 0.0;
    for (std::size_t index = 0; index < thumpShape_.size(); ++index) {
        const double time = static_cast<double>(index);
        thumpShape_[index] = std::sin(2.0 * kPi * config_.rhythmFrequencyHz * time / 1000.0) *
                             std::exp(-time / config_.rhythmDecayMs);
        highest = (std::max)(highest, std::fabs(thumpShape_[index]));
    }
    for (auto& value : thumpShape_) value /= highest;
    reset();
}

void Apex6EventGate::reset() {
    queue_.clear();
    scores_.clear();
    rhythmScores_.clear();
    effectScores_.clear();
    voices_.reset();
    queuedBlocks_ = 0;
    firstScore_ = 0;
    sample_ = 0;
    quietSamples_ = static_cast<std::uint64_t>(config_.quietMs);
    activeSamples_ = 0;
    openSamples_ = 0;
    nextBeatScore_ = 0;
    beatBefore_ = {};
    lastStep_ = 0;
    expressive_ = false;
    beats_ = 0;
    current_ = 0.0;
    blast_ = 0.0;
    detector_.reset();
    thumps_.clear();
    rhythmHistory_.clear();
}

double Apex6EventGate::delayMs() const noexcept {
    return static_cast<double>(delayBlocks_ * DualSenseFeedback{}.leftHapticSamples.size());
}

double Apex6EventGate::openPercent() const noexcept {
    return activeSamples_ == 0 ? 0.0 : 100.0 * static_cast<double>(openSamples_) / static_cast<double>(activeSamples_);
}

double Apex6EventGate::beatsPerSecond() const noexcept {
    return sample_ == 0 ? 0.0 : 1000.0 * static_cast<double>(beats_) / static_cast<double>(sample_);
}

void Apex6EventGate::addScores(const std::vector<float>& scores, const std::vector<float>& rhythm,
                               const std::vector<Apex6EffectScores>& effects) {
    expressive_ = expressive_ || !effects.empty();
    scores_.insert(scores_.end(), scores.begin(), scores.end());
    for (std::size_t index = 0; index < scores.size(); ++index) {
        rhythmScores_.push_back(index < rhythm.size() ? rhythm[index] : 0.0F);
        effectScores_.push_back(index < effects.size() ? effects[index] : Apex6EffectScores{});
    }
}

std::uint64_t Apex6EventGate::heardScores() const noexcept {
    const double heardUntil = static_cast<double>(sample_) + config_.delayMs -
                              static_cast<double>(Apex6EventRecognizer::kAvailableAfterMs);
    return heardUntil < 0.0 ? 0 : static_cast<std::uint64_t>(heardUntil) / Apex6EventRecognizer::kHopMs + 1;
}

double Apex6EventGate::opening() const noexcept {
    const auto heard = heardScores();
    if (scores_.empty() || heard == 0) return 0.0;
    const auto wanted = heard - 1;
    const auto index = wanted <= firstScore_ ? std::size_t{0}
        : (std::min)(static_cast<std::size_t>(wanted - firstScore_), scores_.size() - 1);
    return std::clamp((static_cast<double>(scores_[index]) - config_.lowScore) /
                          (config_.highScore - config_.lowScore), 0.0, 1.0);
}

std::array<double, 2> Apex6EventGate::loudness(const Pending& pending, std::size_t index) const {
    double left = 0.0;
    double right = 0.0;
    std::size_t count = 0;
    for (const auto& sample : rhythmHistory_) {
        left += sample[0] * sample[0];
        right += sample[1] * sample[1];
        ++count;
    }
    std::size_t ahead = 0;
    const auto listen = [&](const Pending& block, std::size_t first) {
        if (block.action.kind != FeedbackKind::AudioHapticWaveform) return;
        for (std::size_t at = first; at < block.rhythm.leftHapticSamples.size() && ahead < kLevelAfter; ++at) {
            const double l = block.rhythm.leftHapticSamples[at] * kMotorFullScale / kWaveformFullScale;
            const double r = block.rhythm.rightHapticSamples[at] * kMotorFullScale / kWaveformFullScale;
            left += l * l;
            right += r * r;
            ++ahead;
        }
    };
    listen(pending, index);
    for (const auto& next : queue_) {
        if (ahead >= kLevelAfter) break;
        listen(next, 0);
    }
    count += ahead;
    return {std::sqrt(left / static_cast<double>(count)), std::sqrt(right / static_cast<double>(count))};
}

bool Apex6EventGate::followsGallop() noexcept {
    const auto now = nextBeatScore_ + 1;
    const bool gallop = beatBefore_[0] != 0 && now - beatBefore_[0] <= kGallopScores;
    beatBefore_ = {beatBefore_[1], beatBefore_[2], beatBefore_[3], now};
    return gallop;
}

void Apex6EventGate::startThump(const Pending& pending, std::size_t index) {
    const auto [left, right] = loudness(pending, index);
    const double level = (std::max)(left, right);
    if (level < kSmallestBeatLevel) return;
    const double strength = (std::min)(kLargestThump, kSmallestThump + kThumpPerLevel * level) *
                            config_.rhythmStrength * kWaveformFullScale / kMotorFullScale;
    thumps_.push_back({0, strength * (0.6 + 0.4 * left / level), strength * (0.6 + 0.4 * right / level)});
    ++beats_;
}

void Apex6EventGate::release(Pending pending, const Sink& sink) {
    auto& feedback = pending.action;
    if (feedback.kind == FeedbackKind::AudioHapticWaveform) {
        for (std::size_t index = 0; index < feedback.leftHapticSamples.size(); ++index) {
            auto& left = feedback.leftHapticSamples[index];
            auto& right = feedback.rightHapticSamples[index];
            const double level = motorLevel(left, right);
            const double open = voices_.blasting() ? 1.0 : opening();
            const double wanted = config_.floor + (1.0 - config_.floor) * open;
            if (level >= config_.activeLevel) {
                if (static_cast<double>(quietSamples_) >= config_.quietMs) current_ = wanted;
                quietSamples_ = 0;
                ++activeSamples_;
                if (wanted >= 0.5) ++openSamples_;
            } else {
                ++quietSamples_;
            }
            current_ += (wanted - current_) * config_.smoothing;
            blast_ += ((voices_.blasting() ? 1.0 : 0.0) - blast_) * config_.smoothing;
            const auto heard = (std::min)(heardScores(), firstScore_ + rhythmScores_.size());
            for (; nextBeatScore_ < heard; ++nextBeatScore_) {
                const auto at = static_cast<std::size_t>(nextBeatScore_ - firstScore_);
                const bool beat = detector_.add(rhythmScores_[at]);
                const bool gallop = beat && followsGallop();
                if (beat && (gallop || !expressive_)) startThump(pending, index);
                auto effect = voices_.add(effectScores_[at], opening(), gallop);
                if (beat && !gallop && expressive_ && !effect && opening() < config_.effects.busyOpening &&
                    !voices_.driving()) {
                    effect = Apex6Effect::Step;
                }
                if (effect == Apex6Effect::Step) {
                    if (lastStep_ != 0 && nextBeatScore_ + 1 - lastStep_ < kStepScores) effect.reset();
                    else lastStep_ = nextBeatScore_ + 1;
                }
                if (effect) {
                    const auto [effectLeft, effectRight] = loudness(pending, index);
                    voices_.play(*effect, effectLeft, effectRight);
                }
            }
            rhythmHistory_.push_back({pending.rhythm.leftHapticSamples[index] * kMotorFullScale / kWaveformFullScale,
                                      pending.rhythm.rightHapticSamples[index] * kMotorFullScale / kWaveformFullScale});
            if (rhythmHistory_.size() > kLevelBefore) rhythmHistory_.pop_front();
            double beatLeft = 0.0;
            double beatRight = 0.0;
            for (auto& thump : thumps_) {
                beatLeft += thump.left * thumpShape_[thump.age];
                beatRight += thump.right * thumpShape_[thump.age];
                ++thump.age;
            }
            std::erase_if(thumps_, [](const Thump& thump) { return thump.age >= kThumpSamples; });
            const auto effect = voices_.next();
            const double effectScale = config_.effectStrength * kWaveformFullScale / kMotorFullScale;
            const auto mix = [&](std::int16_t action, std::int16_t soft, double beat, double voice) {
                const double sound = blast_ < kFaintBlast
                    ? static_cast<double>(action)
                    : static_cast<double>(action) * (1.0 - blast_) + static_cast<double>(soft) * blast_;
                const double value = sound * current_ + beat * (1.0 - current_) + voice * effectScale;
                return static_cast<std::int16_t>(std::clamp(value, -kWaveformFullScale, kWaveformFullScale));
            };
            left = mix(left, pending.rhythm.leftHapticSamples[index], beatLeft, effect[0]);
            right = mix(right, pending.rhythm.rightHapticSamples[index], beatRight, effect[1]);
            ++sample_;
        }
        const auto heard = heardScores();
        const auto keep = heard == 0 ? std::uint64_t{0} : heard - 1;
        while (scores_.size() > 1 && firstScore_ < keep && firstScore_ < nextBeatScore_) {
            scores_.pop_front();
            rhythmScores_.pop_front();
            effectScores_.pop_front();
            ++firstScore_;
        }
    }
    if (sink) sink(feedback);
}

void Apex6EventGate::handle(const DualSenseFeedback& feedback, const Sink& sink, const DualSenseFeedback* rhythm) {
    queue_.push_back({feedback, rhythm ? *rhythm : DualSenseFeedback{}});
    if (feedback.kind != FeedbackKind::AudioHapticWaveform) return;
    ++queuedBlocks_;
    while (queuedBlocks_ > delayBlocks_) {
        const auto next = queue_.front();
        queue_.pop_front();
        if (next.action.kind == FeedbackKind::AudioHapticWaveform) --queuedBlocks_;
        release(next, sink);
    }
}

} // namespace asb::dualsense

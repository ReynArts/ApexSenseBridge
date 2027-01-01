#include "dualsense/Apex6EventRecognizer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <utility>

namespace asb::dualsense {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr std::array<std::uint8_t, 4> kMagic{'A', 'S', 'B', 'E'};
constexpr std::uint32_t kSingleVersion = 1;
constexpr std::uint32_t kRhythmVersion = 2;
constexpr std::uint32_t kEffectVersion = 3;
constexpr std::uint32_t kSecondActionVersion = 4;
constexpr std::uint32_t kRainVersion = 5;
constexpr std::uint32_t kVoteVersion = 6;
constexpr std::uint32_t kHalfVersion = 7;
constexpr std::size_t kFirstEffects = static_cast<std::size_t>(Apex6Effect::Rain);
constexpr std::uint32_t kMaximumWidth = 512;
constexpr std::uint32_t kMaximumNetworks = 8;
constexpr float kLogOffset = 0.001F;
constexpr double kWaveformFullScale = 32767.0;
constexpr std::uint64_t kGearCutAfterMs = 52;
constexpr double kMotorFullScale = 127.0;
constexpr double kSmallestBeatLevel = 2.0;
constexpr double kSmallestThump = 18.0;
constexpr double kThumpPerLevel = 2.2;
constexpr double kLargestThump = 110.0;
constexpr std::uint64_t kGallopScores = 200;
constexpr std::uint64_t kGallopStart = 80;
constexpr std::uint64_t kStepScores = 12;
constexpr double kFaintBlast = 0.001;
constexpr double kCertainOpening = 0.6;
constexpr double kDoubtfulOpening = 0.3;
constexpr double kStrictDecay = 0.96;
constexpr std::uint64_t kCertainSamples = 20;
constexpr std::size_t kColumnsAtOnce = 4;
constexpr double kSideNearMs = 20.0;
constexpr double kSideUsualMs = 600.0;
constexpr double kSideAttackMs = 12.0;
constexpr double kSideReleaseMs = 150.0;
constexpr double kSideRise = 0.5;
constexpr double kSideFaintest = 1e-9;
constexpr double kSideLeast = 0.03;
constexpr double kSideStartDb = 0.8;
constexpr double kSideRangeDb = 5.0;
constexpr double kLastingMs = 60.0;
constexpr double kLastingStartDb = 2.0;
constexpr double kLastingRangeDb = 5.0;
constexpr double kLastingFaintest = 1e-8;
constexpr double kLastingAttackMs = 40.0;
constexpr int kFeltSample = 1500;
constexpr double kSmallestLean = 0.3;
constexpr double kStayMs = 5000.0;
constexpr double kLongestStayMs = 5400.0;
constexpr double kReturnSpeed = 4.0;
constexpr std::uint64_t kQuietSideMs = 1000;
constexpr double kRecentreMs = 6000.0;
constexpr double kLeanAgainMs = 500.0;
constexpr double kStepFade = 0.1;
constexpr std::uint64_t kStepMs = 90;
constexpr double kDullSoundDb = -14.0;
constexpr double kCrispRangeDb = 20.0;
constexpr double kShortTailDb = -24.0;
constexpr double kTailRangeDb = 18.0;
constexpr double kThumpGrain = 0.35;
constexpr double kBlastGrain = 0.4;
constexpr double kBlastFollowMs = 12.0;
constexpr double kRumbleNowMs = 30.0;
constexpr double kRumbleUsualMs = 1500.0;
constexpr double kRumbleForgetMs = 3000.0;
constexpr double kBangForgetMs = 12000.0;
constexpr double kRumblePeakMs = 1500.0;
constexpr double kRumbleRise = 2.0;
constexpr double kRumbleStart = 0.05;
constexpr double kRumbleEnd = 0.02;
constexpr double kFaintRumble = 1e-6;
constexpr double kRumbleStrength = 24.0;
constexpr double kRumbleInMs = 20.0;
constexpr double kRumbleOutMs = 90.0;
constexpr double kRumbleBang = 0.4;
constexpr double kBangDeep = 3.0;
constexpr double kRumbleRebound = 2.0;
constexpr std::uint64_t kShortestBangMs = 300;
constexpr std::uint64_t kRumbleWaitMs = 320;
constexpr std::uint64_t kLongestRumbleMs = 3000;

double melScale(double frequency) { return 1127.0 * std::log(1.0 + frequency / 700.0); }

double motorLevel(std::int16_t left, std::int16_t right) {
    return (std::max)(std::fabs(static_cast<double>(left)), std::fabs(static_cast<double>(right))) *
           kMotorFullScale / kWaveformFullScale;
}

float sigmoid(float value) { return 1.0F / (1.0F + std::exp(-value)); }

void addColumns(float* __restrict output, const std::array<const float*, kColumnsAtOnce>& columns,
                const std::array<float, kColumnsAtOnce>& scale, std::size_t first, std::size_t last) {
    const float* __restrict a = columns[0];
    const float* __restrict b = columns[1];
    const float* __restrict c = columns[2];
    const float* __restrict d = columns[3];
    const float scaleA = scale[0];
    const float scaleB = scale[1];
    const float scaleC = scale[2];
    const float scaleD = scale[3];
    for (std::size_t row = first; row < last; ++row) {
        output[row] = (((output[row] + a[row] * scaleA) + b[row] * scaleB) + c[row] * scaleC) + d[row] * scaleD;
    }
}

void addColumn(float* __restrict output, const float* __restrict column, float scale, std::size_t first,
               std::size_t last) {
    for (std::size_t row = first; row < last; ++row) output[row] += column[row] * scale;
}

float halfToFloat(std::uint16_t bits) {
    const int exponent = (bits >> 10) & 0x1F;
    const int fraction = bits & 0x3FF;
    float value = 0.0F;
    if (exponent == 0x1F) {
        value = fraction == 0 ? std::numeric_limits<float>::infinity() : std::numeric_limits<float>::quiet_NaN();
    } else if (exponent == 0) {
        value = std::ldexp(static_cast<float>(fraction), -24);
    } else {
        value = std::ldexp(static_cast<float>(fraction + 0x400), exponent - 25);
    }
    return (bits & 0x8000) != 0 ? -value : value;
}

} // namespace

void Apex6EventRecognizer::Layer::assign(const std::vector<float>& rowMajor, std::vector<float> bias,
                                         std::size_t inputs, std::size_t parts) {
    const std::size_t outputs = bias.size();
    const std::size_t rows = outputs / parts;
    inputs_ = inputs;
    parts_ = parts;
    bias_ = std::move(bias);
    columns_.resize(rowMajor.size());
    spans_.assign(inputs * parts, Span{});
    active_.reserve(inputs);
    for (std::size_t column = 0; column < inputs; ++column) {
        for (std::size_t row = 0; row < outputs; ++row) {
            const float weight = rowMajor[row * inputs + column];
            columns_[column * outputs + row] = weight;
            if (weight == 0.0F) continue;
            auto& span = spans_[column * parts + row / rows];
            if (span.last == 0) span.first = static_cast<std::uint32_t>(row);
            span.last = static_cast<std::uint32_t>(row + 1);
        }
    }
}

void Apex6EventRecognizer::Layer::multiply(const float* input, std::vector<float>& output) {
    const std::size_t outputs = bias_.size();
    std::copy(bias_.begin(), bias_.end(), output.begin());
    active_.clear();
    for (std::size_t column = 0; column < inputs_; ++column) {
        if (input[column] != 0.0F) active_.push_back(static_cast<std::uint32_t>(column));
    }
    std::size_t next = 0;
    for (; next + kColumnsAtOnce <= active_.size(); next += kColumnsAtOnce) {
        std::array<const float*, kColumnsAtOnce> columns{};
        std::array<float, kColumnsAtOnce> scale{};
        for (std::size_t index = 0; index < kColumnsAtOnce; ++index) {
            const std::size_t column = active_[next + index];
            columns[index] = columns_.data() + column * outputs;
            scale[index] = input[column];
        }
        for (std::size_t part = 0; part < parts_; ++part) {
            std::uint32_t first = static_cast<std::uint32_t>(outputs);
            std::uint32_t last = 0;
            for (std::size_t index = 0; index < kColumnsAtOnce; ++index) {
                const auto& span = spans_[active_[next + index] * parts_ + part];
                if (span.last == 0) continue;
                first = (std::min)(first, span.first);
                last = (std::max)(last, span.last);
            }
            if (first < last) addColumns(output.data(), columns, scale, first, last);
        }
    }
    for (; next < active_.size(); ++next) {
        const std::size_t column = active_[next];
        for (std::size_t part = 0; part < parts_; ++part) {
            const auto& span = spans_[column * parts_ + part];
            addColumn(output.data(), columns_.data() + column * outputs, input[column], span.first, span.last);
        }
    }
}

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
            if (melWeights_[band * kBins + bin] == 0.0F) continue;
            if (melSpans_[band].last == 0) melSpans_[band].first = static_cast<std::uint32_t>(bin);
            melSpans_[band].last = static_cast<std::uint32_t>(bin + 1);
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
        word(4) < kSingleVersion || word(4) > kHalfVersion) {
        error = "this is not a sound recognition model";
        return false;
    }
    const bool half = word(4) >= kHalfVersion;
    const bool vote = word(4) >= kVoteVersion;
    const bool rain = word(4) >= kRainVersion;
    const bool secondAction = word(4) >= kSecondActionVersion;
    const bool effects = word(4) >= kEffectVersion;
    const bool rhythmic = word(4) >= kRhythmVersion;
    const std::size_t named = (rhythmic ? 1 : 0) + (effects ? kFirstEffects : 0) + (secondAction ? 1 : 0) +
                              (rain ? 1 : 0);
    const std::size_t shapes = kSmallestHeader + named * sizeof(std::uint32_t);
    if (bytes.size() < shapes + (vote ? sizeof(std::uint32_t) : 0)) {
        error = "the sound recognition model is truncated";
        return false;
    }
    const std::size_t networkCount = vote ? word(shapes) : 1;
    if (networkCount == 0 || networkCount > kMaximumNetworks) {
        error = "the sound recognition model has an unexpected shape";
        return false;
    }
    const std::size_t header = shapes + (vote ? (1 + 2 * networkCount) * sizeof(std::uint32_t) : 0);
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
    effectOutputs.fill(outputs);
    bool effectsFit = true;
    for (std::size_t effect = 0; effects && effect < kFirstEffects; ++effect) {
        effectOutputs[effect] = word(kSmallestHeader + (effect + 1) * sizeof(std::uint32_t));
        effectsFit = effectsFit && effectOutputs[effect] + 1 < outputs;
    }
    const std::size_t secondActionOutput =
        secondAction ? word(kSmallestHeader + (kFirstEffects + 1) * sizeof(std::uint32_t)) : outputs;
    if (rain) {
        const std::size_t rainOutput = word(kSmallestHeader + (kFirstEffects + 2) * sizeof(std::uint32_t));
        effectOutputs[static_cast<std::size_t>(Apex6Effect::Rain)] = rainOutput;
        effectsFit = effectsFit && rainOutput + 1 < outputs;
    }
    const float mean = real(24);
    const float deviation = real(28);
    std::vector<std::array<std::size_t, 2>> widths{{projection, hidden}};
    bool widthsFit = true;
    if (vote) {
        widths.clear();
        std::size_t projections = 0;
        std::size_t states = 0;
        for (std::size_t network = 0; network < networkCount; ++network) {
            const std::size_t at = shapes + (1 + 2 * network) * sizeof(std::uint32_t);
            widths.push_back({word(at), word(at + sizeof(std::uint32_t))});
            projections += widths.back()[0];
            states += widths.back()[1];
        }
        widthsFit = projections == projection && states == hidden;
    }
    for (const auto& width : widths) {
        widthsFit = widthsFit && width[0] != 0 && width[0] <= kMaximumWidth && width[1] != 0 &&
                    width[1] <= kMaximumWidth;
    }
    if (inputs != 2 * kMels || !widthsFit || outputs == 0 || outputs > kMaximumWidth ||
        (rhythmic && rhythmOutput + 1 >= outputs) || !effectsFit ||
        (secondAction && secondActionOutput + 1 >= outputs) || !std::isfinite(mean) ||
        !std::isfinite(deviation) || deviation <= 0.0F) {
        error = "the sound recognition model has an unexpected shape";
        return false;
    }
    std::vector<std::size_t> sizes;
    for (const auto& [wide, units] : widths) {
        sizes.insert(sizes.end(),
                     {wide * inputs, wide, 3 * units * wide, 3 * units * units, 3 * units, 3 * units});
    }
    sizes.insert(sizes.end(), {outputs * hidden, outputs});
    std::size_t count = 0;
    for (const auto size : sizes) count += size;
    const std::size_t weightSize = half ? sizeof(std::uint16_t) : sizeof(float);
    if (bytes.size() != header + count * weightSize) {
        error = "the sound recognition model is truncated";
        return false;
    }
    std::vector<std::vector<float>> values(sizes.size());
    std::size_t offset = header;
    for (std::size_t index = 0; index < sizes.size(); ++index) {
        values[index].resize(sizes[index]);
        for (auto& value : values[index]) {
            value = half ? halfToFloat(static_cast<std::uint16_t>(bytes[offset] | bytes[offset + 1] << 8))
                         : real(offset);
            offset += weightSize;
            if (!std::isfinite(value)) {
                error = "the sound recognition model holds invalid numbers";
                return false;
            }
        }
    }
    networks_.clear();
    std::size_t firstState = 0;
    for (std::size_t index = 0; index < widths.size(); ++index) {
        const auto [wide, units] = widths[index];
        auto* own = &values[index * 6];
        auto& network = networks_.emplace_back();
        network.hidden = units;
        network.firstState = firstState;
        network.projectionLayer.assign(own[0], std::move(own[1]), inputs, 1);
        network.inputLayer.assign(own[2], std::move(own[4]), wide, 3);
        network.stateLayer.assign(own[3], std::move(own[5]), units, 3);
        network.projected.assign(wide, 0.0F);
        network.fromInput.assign(3 * units, 0.0F);
        network.fromState.assign(3 * units, 0.0F);
        firstState += units;
    }
    outputLayer_.assign(values[values.size() - 2], std::move(values.back()), hidden, 1);
    hidden_ = hidden;
    outputs_ = outputs;
    rhythmOutput_ = rhythmOutput;
    effectOutputs_ = effectOutputs;
    hasEffects_ = effects;
    secondActionOutput_ = secondActionOutput;
    mean_ = mean;
    deviation_ = deviation;
    state_.assign(hidden, 0.0F);
    answers_.assign(outputs, 0.0F);
    reset();
    return true;
}

void Apex6EventRecognizer::decimate() {
    if (input_.size() < kTaps) return;
    const std::size_t made = (input_.size() - kTaps) / kDecimation + 1;
    for (std::size_t phase = 0; phase < kDecimation; ++phase) {
        phases_[phase].clear();
        for (std::size_t index = phase; index < input_.size(); index += kDecimation) {
            phases_[phase].push_back(input_[index]);
        }
    }
    const std::size_t before = decimated_.size();
    decimated_.resize(before + made, 0.0F);
    for (std::size_t tap = 0; tap < kTaps; ++tap) {
        addColumn(decimated_.data() + before, phases_[tap % kDecimation].data() + tap / kDecimation, taps_[tap], 0,
                  made);
    }
    input_.erase(input_.begin(), input_.begin() + static_cast<std::ptrdiff_t>(made * kDecimation));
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
        for (std::size_t bin = melSpans_[band].first; bin < melSpans_[band].last; ++bin) {
            sum += weights[bin] * magnitude[bin];
        }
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
    for (auto& network : networks_) {
        const std::size_t hidden = network.hidden;
        const auto& input = network.fromInput;
        const auto& before = network.fromState;
        float* state = state_.data() + network.firstState;
        network.projectionLayer.multiply(features.data(), network.projected);
        for (auto& value : network.projected) value = (std::max)(value, 0.0F);
        network.inputLayer.multiply(network.projected.data(), network.fromInput);
        network.stateLayer.multiply(state, network.fromState);
        for (std::size_t unit = 0; unit < hidden; ++unit) {
            const float resetGate = sigmoid(input[unit] + before[unit]);
            const float updateGate = sigmoid(input[hidden + unit] + before[hidden + unit]);
            const float candidate = std::tanh(input[2 * hidden + unit] + resetGate * before[2 * hidden + unit]);
            state[unit] = (1.0F - updateGate) * candidate + updateGate * state[unit];
        }
    }
    outputLayer_.multiply(state_.data(), answers_);
}

float Apex6EventRecognizer::score(std::size_t output) const {
    return sigmoid(answers_[output]);
}

void Apex6EventRecognizer::process(
    const float* interleavedStereo, std::size_t frames, std::vector<float>& scores, std::vector<float>* rhythm,
    std::vector<Apex6EffectScores>* effects) {
    if (!loaded()) return;
    for (std::size_t frame = 0; frame < frames; ++frame) {
        const float value = (interleavedStereo[frame * 2] + interleavedStereo[frame * 2 + 1]) * 0.5F;
        input_.push_back(std::isfinite(value) ? value : 0.0F);
    }
    decimate();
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
                if (effectOutputs_[effect] < outputs_) heard[effect] = score(effectOutputs_[effect]);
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
    config_.farHandLevel = std::clamp(config_.farHandLevel, 0.0, 1.0);
    config_.rhythmFrequencyHz = std::clamp(config_.rhythmFrequencyHz, 20.0, 400.0);
    config_.rhythmDecayMs = std::clamp(config_.rhythmDecayMs, 2.0, 60.0);
    delayBlocks_ = static_cast<std::size_t>(std::ceil(config_.delayMs / block));
    for (std::size_t which = 0; which < kThumpShapes; ++which) {
        auto& thump = thumpShapes_[which];
        double highest = 0.0;
        for (std::size_t index = 0; index < kThumpSamples; ++index) {
            const double time = static_cast<double>(index);
            thump[index] = std::sin(2.0 * kPi * config_.rhythmFrequencyHz * time / 1000.0) *
                               std::exp(-time / config_.rhythmDecayMs) +
                           kThumpGrain * apex6Grain(150.0, 360.0, 200 + which, time) * std::exp(-time / 12.0);
            highest = (std::max)(highest, std::fabs(thump[index]));
        }
        for (auto& value : thump) value /= highest;
    }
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
    galloping_ = false;
    lastStep_ = 0;
    expressive_ = false;
    beats_ = 0;
    current_ = 0.0;
    blast_ = 0.0;
    strictLevel_ = 0.0;
    certainSamples_ = 0;
    starved_ = false;
    detector_.reset();
    thumps_.clear();
    rhythmHistory_.clear();
    sound_.clear();
    textures_.clear();
    usualTexture_ = {};
    sideNear_ = {};
    sideLasting_ = {};
    side_ = 0.0;
    sideFree_ = 1.0;
    stepFree_ = 1.0;
    stayed_ = 0.0;
    stayedSide_ = 0.0;
    lastFelt_ = 0;
    footUntil_ = 0;
    nextThump_ = 0;
    for (auto& grain : blastGrain_) grain.reset();
    blastLevel_ = {};
    for (auto& grain : rumbleGrain_) grain.reset();
    powerNow_ = 0.0;
    powerUsual_ = 0.0;
    powerBefore_ = 0.0;
    powerPeak_ = 0.0;
    deepPeak_ = 0.0;
    ceiling_ = 0.0;
    rumble_ = 0.0;
    bang_ = 0;
    bangMs_ = 0;
    rumbling_ = false;
    usual_.reset();
    gearShifts_.clear();
}

void Apex6EventGate::addSound(double left, double right) {
    sound_.push_back({left, right});
    usual_.add(left, right);
}

void Apex6EventGate::followSide() noexcept {
    if (textures_.empty()) {
        side_ -= side_ / kSideReleaseMs;
        return;
    }
    const auto& ahead = textures_[(std::min)(kSideAhead, textures_.size() - 1)];
    const auto& now = textures_.front();
    std::array<double, 2> fresh{};
    for (std::size_t hand = 0; hand < fresh.size(); ++hand) {
        sideNear_[hand] += (ahead.power[hand] - sideNear_[hand]) / kSideNearMs;
        usualTexture_.power[hand] += (now.power[hand] - usualTexture_.power[hand]) / kSideUsualMs;
        fresh[hand] = (std::max)(sideNear_[hand] - usualTexture_.power[hand], 0.0);
        sideLasting_[hand] += (ahead.crispSides[hand] - sideLasting_[hand]) / kLastingMs;
    }
    usualTexture_.deep += (now.deep - usualTexture_.deep) / kSideUsualMs;
    usualTexture_.crisp += (now.crisp - usualTexture_.crisp) / kSideUsualMs;
    textures_.pop_front();
    const auto lean = [](const std::array<double, 2>& hands, double start, double range) {
        const double least = kSideLeast * (hands[0] + hands[1]);
        const double apart = 10.0 * std::log10((hands[0] + least) / (hands[1] + least));
        return std::copysign(std::clamp((std::fabs(apart) - start) / range, 0.0, 1.0), apart);
    };
    const double total = fresh[0] + fresh[1];
    const bool sudden = total > kSideFaintest &&
                        total > kSideRise * (usualTexture_.power[0] + usualTexture_.power[1]);
    const double lasting = sideLasting_[0] + sideLasting_[1] > kLastingFaintest
        ? lean(sideLasting_, kLastingStartDb, kLastingRangeDb) : 0.0;
    if (sudden) {
        side_ += (lean(fresh, kSideStartDb, kSideRangeDb) - side_) / kSideAttackMs;
    } else {
        side_ += (lasting - side_) / (std::fabs(lasting) > std::fabs(side_) ? kLastingAttackMs : kSideReleaseMs);
    }
}

void Apex6EventGate::leanToSide(std::int16_t& left, std::int16_t& right) noexcept {
    if (config_.farHandLevel >= 1.0) return;
    const bool felt = (std::max)(std::abs(static_cast<int>(left)), std::abs(static_cast<int>(right))) > kFeltSample;
    if (felt) lastFelt_ = sample_;
    if (felt && (std::fabs(side_) < kSmallestLean || side_ * stayedSide_ < 0.0)) {
        stayed_ = (std::max)(0.0, stayed_ - kReturnSpeed);
    } else if (sample_ - lastFelt_ < kQuietSideMs) {
        stayed_ = (std::min)(kLongestStayMs, stayed_ + 1.0);
    } else {
        stayed_ = (std::max)(0.0, stayed_ - 1.0);
    }
    if (stayed_ <= 1.0 && std::fabs(side_) >= kSmallestLean) stayedSide_ = side_;
    sideFree_ = std::clamp(sideFree_ + (stayed_ > kStayMs ? -1.0 / kRecentreMs : 1.0 / kLeanAgainMs), 0.0, 1.0);
    const double eased = sideFree_ * sideFree_ * (3.0 - 2.0 * sideFree_);
    const double stepWanted = sample_ < footUntil_ ? 0.0 : 1.0;
    stepFree_ += std::clamp(stepWanted - stepFree_, -kStepFade, kStepFade);
    const double lean = std::fabs(side_) * eased * stepFree_;
    const double far = 1.0 - (1.0 - config_.farHandLevel) * lean;
    const double near = std::sqrt(2.0 / (1.0 + far * far));
    const auto play = [](std::int16_t value, double share) {
        return static_cast<std::int16_t>(std::clamp(value * share, -kWaveformFullScale, kWaveformFullScale));
    };
    left = play(left, near * (side_ < 0.0 ? far : 1.0));
    right = play(right, near * (side_ > 0.0 ? far : 1.0));
}

Apex6Timbre Apex6EventGate::timbre() const noexcept {
    Apex6Timbre result;
    const auto samples = (std::min)(kTimbreSamples, textures_.size());
    double deep = 0.0;
    double crisp = 0.0;
    double loudest = 0.0;
    double after = 0.0;
    std::size_t lasting = 0;
    for (std::size_t index = 0; index < samples; ++index) {
        const double low = (std::max)(0.0, textures_[index].deep - usualTexture_.deep);
        const double high = (std::max)(0.0, textures_[index].crisp - usualTexture_.crisp);
        if (index < kCrispSamples) {
            deep = (std::max)(deep, low);
            crisp = (std::max)(crisp, high);
        }
        if (index < kTailFrom) loudest = (std::max)(loudest, low + high);
        else {
            after += low + high;
            ++lasting;
        }
    }
    if (deep + crisp <= kSideFaintest) return result;
    const double apart = 10.0 * std::log10((crisp + kSideFaintest) / (deep + kSideFaintest));
    result.crisp = std::clamp((apart - kDullSoundDb) / kCrispRangeDb, 0.0, 1.0);
    if (lasting < kTailFrom / 2) return result;
    const double fall = 10.0 * std::log10((after / static_cast<double>(lasting) + kSideFaintest) / (loudest + kSideFaintest));
    result.tail = std::clamp((fall - kShortTailDb) / kTailRangeDb, 0.0, 1.0);
    return result;
}

void Apex6EventGate::addGearShift(std::uint64_t atMs) { gearShifts_.push_back(atMs + kGearCutAfterMs); }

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
    const auto span = beatBefore_[0] == 0 ? kGallopScores + 1 : now - beatBefore_[0];
    galloping_ = span <= (galloping_ ? kGallopScores : kGallopStart);
    beatBefore_ = {beatBefore_[1], beatBefore_[2], beatBefore_[3], now};
    return galloping_;
}

void Apex6EventGate::followCertainty(double open, double level) noexcept {
    strictLevel_ = (std::max)(level, strictLevel_ * kStrictDecay);
    certainSamples_ = open >= kCertainOpening ? certainSamples_ + 1 : 0;
    starved_ = starved_ ? open >= kDoubtfulOpening
                        : certainSamples_ >= kCertainSamples && strictLevel_ < config_.activeLevel;
}

void Apex6EventGate::startRumble() noexcept {
    if (bang_ == 0) {
        powerBefore_ = powerUsual_;
        powerPeak_ = powerNow_;
        deepPeak_ = 0.0;
        bangMs_ = 0;
    }
    ceiling_ = powerNow_ * kRumbleRebound;
    if (bang_ != sample_ + 1) ++bangMs_;
    bang_ = sample_ + 1;
}

void Apex6EventGate::followRumble() noexcept {
    const double power = textures_.empty() ? 0.0
        : (std::max)(0.0, textures_.front().power[0] + textures_.front().power[1] - textures_.front().deep);
    powerNow_ += (power - powerNow_) / kRumbleNowMs;
    const double deep = textures_.empty() ? 0.0 : textures_.front().deep;
    double wanted = 0.0;
    if (bang_ == 0) {
        powerUsual_ += (powerNow_ - powerUsual_) / kRumbleUsualMs;
    } else {
        const auto since = sample_ + 1 - bang_;
        powerPeak_ = (std::max)(powerNow_, powerPeak_ - powerPeak_ / kRumblePeakMs);
        deepPeak_ = (std::max)(deep, deepPeak_ - deepPeak_ / kRumblePeakMs);
        ceiling_ = (std::min)(ceiling_, powerNow_ * kRumbleRebound);
        powerBefore_ += (std::max)(0.0, powerNow_ - powerBefore_) / (since > 1 ? kRumbleForgetMs : kBangForgetMs);
        const double least = (std::max)({kRumbleRise * powerBefore_, kFaintRumble,
                                         (rumbling_ ? kRumbleEnd : kRumbleStart) * powerPeak_});
        const bool blast = bangMs_ >= kShortestBangMs && deepPeak_ >= kBangDeep * powerPeak_;
        const double level = (std::min)(powerNow_, ceiling_);
        rumbling_ = !voices_.driving() && since < kLongestRumbleMs && level >= least && blast &&
                    (rumbling_ || since < kRumbleWaitMs);
        if (rumbling_) {
            const double fade = 1.0 - static_cast<double>(since) / static_cast<double>(kLongestRumbleMs);
            wanted = std::sqrt((level - powerBefore_) / (std::max)(powerPeak_ - powerBefore_, kFaintRumble) * fade);
        } else if (since >= kRumbleWaitMs) {
            bang_ = 0;
            powerUsual_ = powerBefore_;
        }
    }
    wanted = (std::min)(wanted, 1.0);
    rumble_ += (wanted - rumble_) / (wanted > rumble_ ? kRumbleInMs : kRumbleOutMs);
}

void Apex6EventGate::startThump(const Pending& pending, std::size_t index) {
    const auto [left, right] = loudness(pending, index);
    const double level = (std::max)(left, right);
    if (level < kSmallestBeatLevel) return;
    const double strength = (std::min)(kLargestThump, kSmallestThump + kThumpPerLevel * level) *
                            config_.rhythmStrength * kWaveformFullScale / kMotorFullScale;
    nextThump_ = (nextThump_ + 1) % kThumpShapes;
    footUntil_ = sample_ + kStepMs;
    thumps_.push_back({nextThump_, 0, strength * (0.6 + 0.4 * left / level), strength * (0.6 + 0.4 * right / level)});
    ++beats_;
}

void Apex6EventGate::release(Pending pending, const Sink& sink) {
    auto& feedback = pending.action;
    if (feedback.kind == FeedbackKind::AudioHapticWaveform) {
        for (std::size_t index = 0; index < feedback.leftHapticSamples.size(); ++index) {
            auto& left = feedback.leftHapticSamples[index];
            auto& right = feedback.rightHapticSamples[index];
            const double level = motorLevel(left, right);
            if (opening() >= kRumbleBang) startRumble();
            followRumble();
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
            if (pending.rhythm.kind == FeedbackKind::AudioHapticWaveform) followCertainty(open, level);
            blast_ += ((voices_.blasting() || starved_ ? 1.0 : 0.0) - blast_) * config_.smoothing;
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
                    const double force = *effect == Apex6Effect::Step ? 1.0 : usual_.force(sound_);
                    voices_.play(*effect, effectLeft, effectRight, force, timbre());
                    if (*effect == Apex6Effect::Step) footUntil_ = sample_ + kStepMs;
                    if (*effect == Apex6Effect::Shot || *effect == Apex6Effect::Strike ||
                        *effect == Apex6Effect::Clash) {
                        startRumble();
                    }
                }
            }
            rhythmHistory_.push_back({pending.rhythm.leftHapticSamples[index] * kMotorFullScale / kWaveformFullScale,
                                      pending.rhythm.rightHapticSamples[index] * kMotorFullScale / kWaveformFullScale});
            if (rhythmHistory_.size() > kLevelBefore) rhythmHistory_.pop_front();
            double beatLeft = 0.0;
            double beatRight = 0.0;
            for (auto& thump : thumps_) {
                beatLeft += thump.left * thumpShapes_[thump.shape][thump.age];
                beatRight += thump.right * thumpShapes_[thump.shape][thump.age];
                ++thump.age;
            }
            std::erase_if(thumps_, [](const Thump& thump) { return thump.age >= kThumpSamples; });
            if (!gearShifts_.empty() && gearShifts_.front() <= sample_) {
                voices_.shiftGear(static_cast<std::size_t>(sample_ - gearShifts_.front()));
                gearShifts_.pop_front();
            }
            const auto effect = voices_.next(sound_.empty() ? nullptr : &sound_.front());
            if (!sound_.empty()) sound_.pop_front();
            const double effectScale = config_.effectStrength * kWaveformFullScale / kMotorFullScale;
            const auto mix = [&](std::size_t hand, std::int16_t action, std::int16_t soft, double beat, double voice) {
                auto& loud = blastLevel_[hand];
                loud = (std::max)(std::fabs(static_cast<double>(soft)), loud - loud / kBlastFollowMs);
                const double sound = blast_ < kFaintBlast
                    ? static_cast<double>(action)
                    : static_cast<double>(action) * (1.0 - blast_) +
                          (static_cast<double>(soft) + kBlastGrain * loud * blastGrain_[hand].next()) * blast_;
                const double rumble = rumble_ < kFaintBlast ? 0.0
                    : rumble_ * kRumbleStrength * rumbleGrain_[hand].next() * effectScale;
                const double value = sound * current_ + (beat + rumble) * (1.0 - current_) + voice * effectScale;
                return static_cast<std::int16_t>(std::clamp(value, -kWaveformFullScale, kWaveformFullScale));
            };
            left = mix(0, left, pending.rhythm.leftHapticSamples[index], beatLeft, effect[0]);
            right = mix(1, right, pending.rhythm.rightHapticSamples[index], beatRight, effect[1]);
            followSide();
            leanToSide(left, right);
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

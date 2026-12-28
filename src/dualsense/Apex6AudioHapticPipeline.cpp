#include "dualsense/Apex6AudioHapticPipeline.h"

#include <algorithm>
#include <cmath>

namespace asb::dualsense {
namespace {

constexpr double kFullScale = 32767.0;
constexpr double kMotorFullScale = 127.0;
constexpr double kLimitedLevel = 0.95;
constexpr double kFeltRms = 6.0;

double smoothing(double elapsedMs, double timeConstantMs) noexcept {
    if (timeConstantMs <= 0.0) return 1.0;
    return 1.0 - std::exp(-elapsedMs / timeConstantMs);
}

} // namespace

Apex6MakeupGain::Apex6MakeupGain(const Apex6MakeupGainConfig& config) : config_(config) {
    config_.minimumGain = (std::max)(config_.minimumGain, 0.0);
    config_.maximumGain = (std::max)(config_.maximumGain, config_.minimumGain);
    reset();
}

void Apex6MakeupGain::reset() noexcept {
    gain_ = config_.enabled
        ? std::clamp(config_.initialGain, config_.minimumGain, config_.maximumGain)
        : config_.initialGain;
    power_ = 0.0;
    measuredMs_ = 0.0;
}

double Apex6MakeupGain::update(double blockPower, double blockMs) noexcept {
    if (!config_.enabled) return gain_;
    if (!(blockPower >= config_.gateRms * config_.gateRms)) return gain_;
    measuredMs_ = (std::min)(measuredMs_ + blockMs, config_.measureMs);
    const double weight = (std::max)(smoothing(blockMs, config_.measureMs), blockMs / measuredMs_);
    power_ += (std::min)(weight, 1.0) * (blockPower - power_);
    const double wanted = std::clamp(config_.targetRms / std::sqrt(power_),
                                     config_.minimumGain, config_.maximumGain);
    const double timeConstant = wanted > gain_ ? config_.riseMs : config_.fallMs;
    gain_ *= std::pow(wanted / gain_, smoothing(blockMs, timeConstant));
    return gain_;
}

Apex6AudioHapticPipeline::Apex6AudioHapticPipeline(const Apex6AudioHapticConfig& config)
    : config_(config), left_(config.translator), right_(config.translator),
      makeup_(config.makeup), previousGain_(makeup_.gain()) {
    stats_.minimumGain = stats_.maximumGain = makeup_.gain();
}

void Apex6AudioHapticPipeline::reset() noexcept {
    left_.reset();
    right_.reset();
    makeup_.reset();
    leftPending_.clear();
    rightPending_.clear();
    previousGain_ = makeup_.gain();
    sumSquares_ = 0.0;
    awakeBlocks_ = 0;
    stats_ = {};
    stats_.minimumGain = stats_.maximumGain = makeup_.gain();
}

std::int16_t Apex6AudioHapticPipeline::limit(double value) noexcept {
    const double shaped = std::tanh(value);
    if (std::fabs(shaped) >= kLimitedLevel) ++stats_.limitedSamples;
    const double output = shaped * config_.translator.outputPeak;
    sumSquares_ += output * output;
    stats_.outputPeak = (std::max)(stats_.outputPeak, std::fabs(output));
    const double scaled = std::round(output / kMotorFullScale * kFullScale);
    return static_cast<std::int16_t>(std::clamp(scaled, -kFullScale, kFullScale));
}

void Apex6AudioHapticPipeline::emitBlock(const Sink& sink) {
    double power = 0.0;
    for (std::size_t index = 0; index < kBlockSamples; ++index) {
        power += leftPending_[index] * leftPending_[index];
        power += rightPending_[index] * rightPending_[index];
    }
    power /= static_cast<double>(2 * kBlockSamples);
    const double gain = makeup_.update(power, static_cast<double>(kBlockSamples));
    const double step = (gain - previousGain_) / static_cast<double>(kBlockSamples);

    DualSenseFeedback feedback{};
    feedback.kind = FeedbackKind::AudioHapticWaveform;
    feedback.audioSequence = ++sequence_;
    bool silent = true;
    const double before = sumSquares_;
    for (std::size_t index = 0; index < kBlockSamples; ++index) {
        const double current =
            (previousGain_ + step * static_cast<double>(index + 1)) * config_.translator.drive;
        feedback.leftHapticSamples[index] = limit(leftPending_[index] * current);
        feedback.rightHapticSamples[index] = limit(rightPending_[index] * current);
        silent = silent && feedback.leftHapticSamples[index] == 0 &&
                 feedback.rightHapticSamples[index] == 0;
    }
    previousGain_ = gain;
    stats_.gain = gain;
    stats_.minimumGain = (std::min)(stats_.minimumGain, gain);
    stats_.maximumGain = (std::max)(stats_.maximumGain, gain);
    ++stats_.blocks;
    if (silent) ++stats_.silentBlocks;
    if (sumSquares_ - before >= kFeltRms * kFeltRms * 2.0 * kBlockSamples) ++stats_.feltBlocks;
    if (!silent) {
        awakeBlocks_ = static_cast<std::uint64_t>((std::max)(config_.keepAwakeMs, 0.0) / kBlockSamples);
    }
    if (!sink) return;
    if (awakeBlocks_ != 0) {
        --awakeBlocks_;
        DualSenseFeedback awake{};
        awake.kind = FeedbackKind::AudioHaptics;
        awake.audioSequence = sequence_;
        sink(awake);
    }
    sink(feedback);
}

void Apex6AudioHapticPipeline::process(
    const float* interleavedStereo, std::size_t frames, const Sink& sink) {
    leftMoments_.clear();
    rightMoments_.clear();
    lastFrames_ = 0;
    lastReplaced_ = 0;
    if (!valid() || frames == 0) return;
    leftInput_.resize(frames);
    rightInput_.resize(frames);
    for (std::size_t frame = 0; frame < frames; ++frame) {
        float left = interleavedStereo[frame * 2];
        float right = interleavedStereo[frame * 2 + 1];
        if (!std::isfinite(left)) {
            left = 0.0F;
            ++lastReplaced_;
        }
        if (!std::isfinite(right)) {
            right = 0.0F;
            ++lastReplaced_;
        }
        leftInput_[frame] = left;
        rightInput_[frame] = right;
    }
    lastFrames_ = frames;
    left_.analyse(leftInput_.data(), frames, leftMoments_);
    right_.analyse(rightInput_.data(), frames, rightMoments_);
    emitMoments(*this, sink);
}

void Apex6AudioHapticPipeline::processLike(const Apex6AudioHapticPipeline& source, const Sink& sink) {
    if (!valid() || source.lastFrames_ == 0) return;
    emitMoments(source, sink);
}

void Apex6AudioHapticPipeline::emitMoments(const Apex6AudioHapticPipeline& source, const Sink& sink) {
    stats_.inputFrames += source.lastFrames_;
    stats_.replacedSamples += source.lastReplaced_;
    left_.render(source.leftMoments_, leftPending_);
    right_.render(source.rightMoments_, rightPending_);
    while (leftPending_.size() >= kBlockSamples) {
        emitBlock(sink);
        leftPending_.erase(leftPending_.begin(), leftPending_.begin() + kBlockSamples);
        rightPending_.erase(rightPending_.begin(), rightPending_.begin() + kBlockSamples);
    }
}

Apex6AudioHapticStats Apex6AudioHapticPipeline::stats() const noexcept {
    auto result = stats_;
    const auto samples = stats_.blocks * kBlockSamples * 2;
    result.outputRms = samples == 0 ? 0.0 : std::sqrt(sumSquares_ / static_cast<double>(samples));
    return result;
}

} // namespace asb::dualsense

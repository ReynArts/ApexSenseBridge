#include "dualsense/Apex6FusedHaptics.h"

#include <algorithm>
#include <cmath>

namespace asb::dualsense {
namespace {

constexpr double kWaveformFullScale = 32767.0;
constexpr double kMotorFullScale = 127.0;
constexpr double kMotorScale = kMotorFullScale / kWaveformFullScale;
constexpr double kTextureScale = 4.0 * 112.0 / kWaveformFullScale;
constexpr float kTextureInput = 0.15F;
constexpr unsigned kAwakeBlocks = 625;
constexpr std::uint64_t kFramesPerMillisecond = 48;

std::int16_t waveform(double value) noexcept {
    return static_cast<std::int16_t>(std::clamp(
        std::round(value / kMotorScale), -kWaveformFullScale, kWaveformFullScale));
}

std::size_t delayBlocks(double delayMs) noexcept {
    return static_cast<std::size_t>(std::ceil(
        (std::max)(delayMs, 0.0) / static_cast<double>(Apex6AudioHapticPipeline::kBlockSamples)));
}

} // namespace

Apex6AudioHapticConfig Apex6FusedHaptics::textureConfig(const Apex6RecognizedHapticsConfig& config) {
    auto haptics = config.haptics;
    haptics.translator.eventFocus = 0.0;
    haptics.makeup.enabled = false;
    return haptics;
}

Apex6FusionConfig Apex6FusedHaptics::fusionConfig(std::size_t delayBlocks) {
    Apex6FusionConfig config;
    config.delayMs = static_cast<unsigned>(delayBlocks * Apex6AudioHapticPipeline::kBlockSamples);
    return config;
}

Apex6FusedHaptics::Apex6FusedHaptics(const Apex6RecognizedHapticsConfig& config)
    : delayBlocks_(delayBlocks(config.gate.delayMs)), recognized_(config), foreground_(config.haptics),
      texture_(textureConfig(config)), fusion_(fusionConfig(delayBlocks_)) {}

bool Apex6FusedHaptics::parse(const std::vector<std::uint8_t>& bytes, std::string& error) {
    return recognized_.parse(bytes, error);
}

void Apex6FusedHaptics::append(std::deque<Block>& line, const DualSenseFeedback& feedback, double scale) {
    if (feedback.kind != FeedbackKind::AudioHapticWaveform) return;
    auto& block = line.emplace_back();
    for (std::size_t index = 0; index < block.size(); ++index) {
        block[index] = {feedback.leftHapticSamples[index] * scale, feedback.rightHapticSamples[index] * scale};
    }
}

Apex6FusedHaptics::Block Apex6FusedHaptics::take(std::deque<Block>& line) {
    if (line.empty()) return {};
    const auto block = line.front();
    line.pop_front();
    return block;
}

void Apex6FusedHaptics::process(
    const float* interleavedStereo, std::size_t frames, const RumbleAt& rumbleAt, const Sink& sink) {
    quieter_.resize(frames * 2);
    std::transform(interleavedStereo, interleavedStereo + frames * 2, quieter_.begin(),
                   [](float value) { return value * kTextureInput; });
    const auto earlier = foregroundLine_.size();
    inputFrames_ += frames;
    const auto heardMilliseconds = inputFrames_ / kFramesPerMillisecond;
    recognized_.process(interleavedStereo, frames, [this](const DualSenseFeedback& feedback) {
        append(recognizedLine_, feedback, kMotorScale);
    });
    foreground_.process(interleavedStereo, frames, [this](const DualSenseFeedback& feedback) {
        append(foregroundLine_, feedback, kMotorScale);
    });
    texture_.process(quieter_.data(), frames, [this](const DualSenseFeedback& feedback) {
        append(textureLine_, feedback, kTextureScale);
    });

    for (auto waiting = foregroundLine_.size() - earlier; waiting > 0; --waiting) {
        const bool heard = foregroundLine_.size() - waiting >= delayBlocks_;
        const auto recognized = heard ? take(recognizedLine_) : Block{};
        const auto foreground = heard ? take(foregroundLine_) : Block{};
        const auto texture = heard ? take(textureLine_) : Block{};
        DualSenseFeedback feedback{};
        feedback.kind = FeedbackKind::AudioHapticWaveform;
        feedback.audioSequence = ++sequence_;
        bool silent = true;
        for (std::size_t index = 0; index < recognized.size(); ++index) {
            ++playedMilliseconds_;
            const auto later = heardMilliseconds > playedMilliseconds_ ? heardMilliseconds - playedMilliseconds_ : 0;
            const auto rumble = rumbleAt ? rumbleAt(static_cast<unsigned>(later)) : Apex6GameRumble{};
            const auto sample = fusion_.next(
                {texture[index], foreground[index], recognized[index], rumble.low, rumble.high});
            feedback.leftHapticSamples[index] = waveform(sample.left);
            feedback.rightHapticSamples[index] = waveform(sample.right);
            silent = silent && feedback.leftHapticSamples[index] == 0 && feedback.rightHapticSamples[index] == 0;
        }
        if (!silent) awakeBlocks_ = kAwakeBlocks;
        if (!sink) continue;
        if (awakeBlocks_ != 0) {
            --awakeBlocks_;
            DualSenseFeedback awake{};
            awake.kind = FeedbackKind::AudioHaptics;
            awake.audioSequence = sequence_;
            sink(awake);
        }
        sink(feedback);
    }
}

} // namespace asb::dualsense

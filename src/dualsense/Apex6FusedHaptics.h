#pragma once

#include "dualsense/Apex6HapticFusion.h"
#include "dualsense/Apex6RecognizedHaptics.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <vector>

namespace asb::dualsense {

struct Apex6GameRumble {
    std::uint8_t low = 0;
    std::uint8_t high = 0;

    bool operator==(const Apex6GameRumble&) const = default;
};

class Apex6FusedHaptics {
public:
    using Sink = Apex6AudioHapticPipeline::Sink;
    using RumbleAt = std::function<Apex6GameRumble(unsigned millisecondsAgo)>;

    explicit Apex6FusedHaptics(const Apex6RecognizedHapticsConfig& config = {});

    [[nodiscard]] bool parse(const std::vector<std::uint8_t>& bytes, std::string& error);
    void setStrength(double strength) noexcept { fusion_.setSoundStrength(strength); }
    void process(const float* interleavedStereo, std::size_t frames, const RumbleAt& rumbleAt, const Sink& sink);
    [[nodiscard]] const Apex6FusionStats& stats() const noexcept { return fusion_.stats(); }

private:
    using Block = std::array<std::array<double, 2>, Apex6AudioHapticPipeline::kBlockSamples>;

    [[nodiscard]] static Apex6AudioHapticConfig textureConfig(const Apex6RecognizedHapticsConfig& config);
    [[nodiscard]] static Apex6FusionConfig fusionConfig(std::size_t delayBlocks);
    static void append(std::deque<Block>& line, const DualSenseFeedback& feedback, double scale);
    [[nodiscard]] static Block take(std::deque<Block>& line);

    std::size_t delayBlocks_;
    Apex6RecognizedHaptics recognized_;
    Apex6AudioHapticPipeline foreground_;
    Apex6AudioHapticPipeline texture_;
    Apex6HapticFusion fusion_;
    std::vector<float> quieter_;
    std::deque<Block> recognizedLine_;
    std::deque<Block> foregroundLine_;
    std::deque<Block> textureLine_;
    std::uint64_t inputFrames_ = 0;
    std::uint64_t playedMilliseconds_ = 0;
    std::uint32_t sequence_ = 0;
    unsigned awakeBlocks_ = 0;
};

} // namespace asb::dualsense

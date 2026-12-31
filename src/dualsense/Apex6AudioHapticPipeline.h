#pragma once

#include "dualsense/Apex6AudioTranslator.h"
#include "dualsense/DualSenseFeedback.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace asb::dualsense {

struct Apex6MakeupGainConfig {
    bool enabled = true;
    double initialGain = 2.0;
    double minimumGain = 1.0;
    double maximumGain = 8.0;
    double targetRms = 0.2;
    double gateRms = 0.01;
    double measureMs = 1500.0;
    double riseMs = 4000.0;
    double fallMs = 300.0;
};

class Apex6MakeupGain {
public:
    explicit Apex6MakeupGain(const Apex6MakeupGainConfig& config = {});

    [[nodiscard]] double update(double blockPower, double blockMs) noexcept;
    [[nodiscard]] double gain() const noexcept { return gain_; }
    void reset() noexcept;

private:
    Apex6MakeupGainConfig config_;
    double gain_ = 1.0;
    double power_ = 0.0;
    double measuredMs_ = 0.0;
};

struct Apex6AudioHapticConfig {
    Apex6TranslatorConfig translator{};
    Apex6MakeupGainConfig makeup{};
    double keepAwakeMs = 5000.0;
};

struct Apex6AudioHapticStats {
    std::uint64_t inputFrames = 0;
    std::uint64_t blocks = 0;
    std::uint64_t silentBlocks = 0;
    std::uint64_t feltBlocks = 0;
    std::uint64_t limitedSamples = 0;
    std::uint64_t replacedSamples = 0;
    double outputRms = 0.0;
    double outputPeak = 0.0;
    double gain = 1.0;
    double minimumGain = 1.0;
    double maximumGain = 1.0;
};

class Apex6AudioHapticPipeline {
public:
    static constexpr std::size_t kBlockSamples = 8;
    using Sink = std::function<void(const DualSenseFeedback&)>;

    explicit Apex6AudioHapticPipeline(const Apex6AudioHapticConfig& config = {});

    [[nodiscard]] bool valid() const noexcept { return left_.valid() && right_.valid(); }
    void process(const float* interleavedStereo, std::size_t frames, const Sink& sink);
    void processLike(const Apex6AudioHapticPipeline& source, const Sink& sink);
    [[nodiscard]] Apex6AudioHapticStats stats() const noexcept;
    [[nodiscard]] const std::vector<Apex6AudioTranslator::Moment>& leftMoments() const noexcept { return leftMoments_; }
    [[nodiscard]] const std::vector<Apex6AudioTranslator::Moment>& rightMoments() const noexcept { return rightMoments_; }
    void reset() noexcept;

private:
    void emitBlock(const Sink& sink);
    void emitMoments(const Apex6AudioHapticPipeline& source, const Sink& sink);
    [[nodiscard]] std::int16_t limit(double value) noexcept;

    Apex6AudioHapticConfig config_;
    Apex6AudioTranslator left_;
    Apex6AudioTranslator right_;
    Apex6MakeupGain makeup_;
    std::vector<float> leftInput_;
    std::vector<float> rightInput_;
    std::vector<Apex6AudioTranslator::Moment> leftMoments_;
    std::vector<Apex6AudioTranslator::Moment> rightMoments_;
    std::uint64_t lastFrames_ = 0;
    std::uint64_t lastReplaced_ = 0;
    std::vector<double> leftPending_;
    std::vector<double> rightPending_;
    std::uint32_t sequence_ = 0;
    std::uint64_t awakeBlocks_ = 0;
    double previousGain_ = 1.0;
    double sumSquares_ = 0.0;
    Apex6AudioHapticStats stats_{};
};

} // namespace asb::dualsense

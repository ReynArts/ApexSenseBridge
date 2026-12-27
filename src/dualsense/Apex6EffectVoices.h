#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <vector>

namespace asb::dualsense {

enum class Apex6Effect : std::uint8_t { Clash, Strike, Swing, Shot, Step, Engine };

inline constexpr std::size_t kApex6EffectCount = 6;

using Apex6EffectScores = std::array<float, kApex6EffectCount>;

class Apex6BeatDetector {
public:
    explicit Apex6BeatDetector(double threshold = 0.5) : threshold_(threshold) {}

    [[nodiscard]] bool add(double score) noexcept;
    void reset() noexcept;

private:
    static constexpr std::uint64_t kSmallestGap = 7;

    double threshold_;
    std::array<double, 2> raw_{};
    std::array<double, 3> smooth_{};
    std::uint64_t count_ = 0;
    std::uint64_t sinceBeat_ = kSmallestGap;
    bool armed_ = true;
};

struct Apex6EffectVoicesConfig {
    std::array<double, kApex6EffectCount> strength{1.0, 1.0, 1.0, 1.0, 1.0, 1.0};
    std::array<double, kApex6EffectCount> threshold{0.5, 0.5, 0.5, 0.5, 0.35, 0.0};
    double engineOnScore = 0.75;
    double engineOffScore = 0.5;
    std::size_t engineScores = 400;
    double busyOpening = 0.5;
    double fullOpening = 0.95;
};

class Apex6EffectVoices {
public:
    explicit Apex6EffectVoices(const Apex6EffectVoicesConfig& config = {});

    [[nodiscard]] std::optional<Apex6Effect> add(const Apex6EffectScores& scores, double opening, bool hooves);
    void play(Apex6Effect effect, double left, double right);
    [[nodiscard]] std::array<double, 2> next() noexcept;
    [[nodiscard]] bool driving() const noexcept { return driving_; }
    [[nodiscard]] std::uint64_t played(Apex6Effect effect) const noexcept {
        return played_[static_cast<std::size_t>(effect)];
    }
    void reset();

private:
    static constexpr std::size_t kShapes = kApex6EffectCount - 1;
    static constexpr std::size_t kShapeSamples = 240;
    static constexpr std::uint64_t kHitGap = 7;
    static constexpr std::uint64_t kHoofGap = 150;
    static constexpr std::uint64_t kFencingGap = 1500;

    struct Voice {
        std::size_t shape = 0;
        std::size_t age = 0;
        double left = 0.0;
        double right = 0.0;
    };

    void followEngine(double score) noexcept;

    Apex6EffectVoicesConfig config_;
    std::array<std::array<double, kShapeSamples>, kShapes> shapes_{};
    std::array<Apex6BeatDetector, kShapes> detectors_;
    std::vector<Voice> voices_;
    std::deque<double> engine_;
    std::array<std::uint64_t, kApex6EffectCount> played_{};
    std::uint64_t score_ = 0;
    std::uint64_t lastHit_ = 0;
    std::uint64_t lastHoof_ = 0;
    std::uint64_t lastClash_ = 0;
    std::uint64_t earlierClash_ = 0;
    double engineSum_ = 0.0;
    double engineWanted_ = 0.0;
    double engineLevel_ = 0.0;
    double phase_ = 0.0;
    bool driving_ = false;
    bool leftFoot_ = false;
};

} // namespace asb::dualsense

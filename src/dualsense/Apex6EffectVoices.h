#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <vector>

namespace asb::dualsense {

enum class Apex6Effect : std::uint8_t { Clash, Strike, Swing, Shot, Step, Engine, Rain };

inline constexpr std::size_t kApex6EffectCount = 7;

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
    std::array<double, kApex6EffectCount> strength{1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0};
    std::array<double, kApex6EffectCount> threshold{0.5, 0.5, 0.5, 0.5, 0.35, 0.0, 0.0};
    double engineOnScore = 0.75;
    double engineOffScore = 0.5;
    std::size_t engineScores = 400;
    double engineSureScore = 0.85;
    std::size_t engineSureScores = 100;
    double rainOnScore = 0.6;
    double rainOffScore = 0.35;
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
    [[nodiscard]] bool blasting() const noexcept { return blastStart_ != 0; }
    [[nodiscard]] bool raining() const noexcept { return raining_; }
    [[nodiscard]] std::uint64_t played(Apex6Effect effect) const noexcept {
        return played_[static_cast<std::size_t>(effect)];
    }
    void reset();

private:
    static constexpr std::size_t kShapes = static_cast<std::size_t>(Apex6Effect::Engine);
    static constexpr std::size_t kShapeSamples = 240;
    static constexpr std::uint64_t kHitGap = 7;
    static constexpr std::uint64_t kHoofGap = 150;
    static constexpr std::uint64_t kFencingGap = 1500;
    static constexpr std::uint64_t kFencingPause = 400;
    static constexpr std::uint64_t kWalkScores = 200;
    static constexpr std::uint64_t kFaintStepGap = 15;
    static constexpr double kFaintStep = 0.12;
    static constexpr double kFaintStepRise = 0.08;
    static constexpr std::uint64_t kBangGap = 40;
    static constexpr std::uint64_t kBlastWait = 100;
    static constexpr std::uint64_t kLongestBlast = 300;
    static constexpr double kBangOpening = 0.375;
    static constexpr double kQuietRumble = 0.45;
    static constexpr double kRumbleSmoothing = 0.02;
    static constexpr double kBlastRumble = 0.6;
    static constexpr double kBlastEnd = 0.45;

    static constexpr double kRainSmoothing = 0.008;
    static constexpr double kRainDropChance = 0.018;
    static constexpr std::size_t kDropSamples = 24;

    struct Drop {
        std::size_t age = kDropSamples;
        double strength = 0.0;
    };

    struct Voice {
        std::size_t shape = 0;
        std::size_t age = 0;
        double left = 0.0;
        double right = 0.0;
    };

    void followEngine(double score) noexcept;
    void followRain(double score, double opening) noexcept;
    [[nodiscard]] double chance() noexcept;
    void followBlast(double opening, double rumble) noexcept;
    [[nodiscard]] bool hearStep(double score, bool sure) noexcept;

    Apex6EffectVoicesConfig config_;
    std::array<std::array<double, kShapeSamples>, kShapes> shapes_{};
    std::array<Apex6BeatDetector, kShapes> detectors_;
    std::vector<Voice> voices_;
    std::deque<double> engine_;
    std::array<std::uint64_t, kApex6EffectCount> played_{};
    std::uint64_t score_ = 0;
    std::uint64_t lastHit_ = 0;
    std::uint64_t lastHoof_ = 0;
    std::array<std::uint64_t, 4> clashes_{};
    std::array<std::uint64_t, 2> sureSteps_{};
    std::uint64_t lastStep_ = 0;
    std::array<double, 4> stepScores_{};
    double stepValley_ = 1.0;
    std::uint64_t lastBang_ = 0;
    std::uint64_t blastStart_ = 0;
    double rumble_ = 0.0;
    bool bangInQuiet_ = false;
    double engineSum_ = 0.0;
    double engineSureSum_ = 0.0;
    double engineWanted_ = 0.0;
    double engineLevel_ = 0.0;
    double phase_ = 0.0;
    bool driving_ = false;
    bool leftFoot_ = false;
    std::array<double, kDropSamples> dropShape_{};
    std::array<Drop, 2> drops_{};
    double rain_ = 0.0;
    double rainWanted_ = 0.0;
    double rainLevel_ = 0.0;
    std::uint32_t random_ = 1;
    bool raining_ = false;
};

} // namespace asb::dualsense

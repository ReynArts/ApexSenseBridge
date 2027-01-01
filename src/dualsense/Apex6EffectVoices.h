#pragma once

#include "dualsense/Apex6GrainNoise.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <vector>

namespace asb::dualsense {

enum class Apex6Effect : std::uint8_t { Clash, Strike, Swing, Shot, Step, Engine, Rain };

inline constexpr std::size_t kApex6EffectCount = 7;

struct Apex6Timbre {
    double crisp = 0.5;
    double tail = 0.5;
};

using Apex6EffectScores = std::array<float, kApex6EffectCount>;

[[nodiscard]] double apex6Grain(double lowestHz, double highestHz, std::size_t seed, double timeMs) noexcept;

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
    double engineResumeScore = 0.6;
    std::size_t engineResumeScores = 50;
    std::uint64_t engineResumeAfter = 200;
    std::uint64_t engineResumeWithin = 1500;
    double engineHoldScore = 0.15;
    double engineHoldAfter = 0.33;
    double engineCertainScore = 0.95;
    double engineCertainShare = 0.2;
    std::uint64_t engineLongestHold = 1000;
    double rainOnScore = 0.6;
    double rainOffScore = 0.35;
    double busyOpening = 0.5;
    double fullOpening = 0.95;
};

class Apex6EngineSound {
public:
    Apex6EngineSound() noexcept;

    [[nodiscard]] std::array<double, 2> next(const std::array<double, 2>& sound) noexcept;
    void reset() noexcept;

private:
    static constexpr std::size_t kStages = 4;

    struct Stage {
        double b0 = 1.0;
        double b1 = 0.0;
        double b2 = 0.0;
        double a1 = 0.0;
        double a2 = 0.0;
    };

    std::array<Stage, kStages> stages_{};
    std::array<std::array<std::array<double, 2>, kStages>, 2> memory_{};
    std::array<Apex6GrainNoise, 2> grain_{Apex6GrainNoise(0x6D2B79F5U), Apex6GrainNoise(0x1B873593U)};
    double power_ = 0.0;
    double usual_ = 0.0;
};

class Apex6UsualLoudness {
public:
    void add(double left, double right) noexcept;
    [[nodiscard]] double force(const std::deque<std::array<double, 2>>& sound) const noexcept;
    void reset() noexcept;

private:
    static constexpr std::size_t kWindow = 10;
    static constexpr std::size_t kBlock = 100;
    static constexpr std::size_t kAhead = 100;
    static constexpr std::size_t kFirstBlocks = 300;

    double power_ = 0.0;
    double loudest_ = 0.0;
    std::size_t samples_ = 0;
    std::size_t blocks_ = 0;
    double usual_ = -90.0;
};

class Apex6GearShiftDetector {
public:
    Apex6GearShiftDetector();

    void process(const float* interleavedStereo, std::size_t frames, bool driving,
                 std::vector<std::uint64_t>& shiftsMs);
    void reset() noexcept;

private:
    static constexpr std::size_t kTaps = 255;
    static constexpr std::size_t kDecimation = 12;
    static constexpr std::size_t kWindow = 512;
    static constexpr std::size_t kHop = 80;
    static constexpr std::size_t kBins = 192;
    static constexpr std::size_t kFrames = 17;
    static constexpr std::uint64_t kBehindMs = 167;

    using Spectrum = std::array<float, kBins>;

    void look();
    [[nodiscard]] Spectrum spectrum() const;
    [[nodiscard]] double shift() const;

    std::array<float, kTaps> filter_{};
    std::vector<float> cosines_;
    std::vector<float> sines_;
    std::array<float, kTaps> input_{};
    std::size_t inputAt_ = 0;
    std::uint64_t heard_ = 0;
    std::uint64_t kept_ = 0;
    std::array<float, kWindow> samples_{};
    std::deque<Spectrum> spectra_;
    double before_ = 0.0;
    std::uint64_t quietFrames_ = 0;
};

class Apex6EffectVoices {
public:
    explicit Apex6EffectVoices(const Apex6EffectVoicesConfig& config = {});

    [[nodiscard]] std::optional<Apex6Effect> add(const Apex6EffectScores& scores, double opening, bool hooves);
    void play(Apex6Effect effect, double left, double right, double force = 1.0, const Apex6Timbre& timbre = {});
    void shiftGear(std::size_t lateMs) noexcept;
    [[nodiscard]] std::array<double, 2> next(const std::array<double, 2>* sound = nullptr) noexcept;
    [[nodiscard]] std::uint64_t gearShifts() const noexcept { return gearShifts_; }
    [[nodiscard]] bool driving() const noexcept { return driving_; }
    [[nodiscard]] bool holdingEngine() const noexcept { return engineHeld_; }
    [[nodiscard]] bool blasting() const noexcept { return blastStart_ != 0; }
    [[nodiscard]] bool raining() const noexcept { return raining_; }
    [[nodiscard]] std::uint64_t played(Apex6Effect effect) const noexcept {
        return played_[static_cast<std::size_t>(effect)];
    }
    void reset();

private:
    static constexpr std::size_t kShapes = static_cast<std::size_t>(Apex6Effect::Engine);
    static constexpr std::size_t kShapeSamples = 360;
    static constexpr std::size_t kVariants = 5;
    static constexpr std::size_t kCutSamples = 14;
    static constexpr std::size_t kDropShapes = 6;
    static constexpr std::uint64_t kHitGap = 7;
    static constexpr std::uint64_t kHoofGap = 150;
    static constexpr std::uint64_t kFencingGap = 1500;
    static constexpr std::uint64_t kFencingPause = 400;
    static constexpr std::uint64_t kWalkScores = 200;
    static constexpr std::uint64_t kFaintStepGap = 15;
    static constexpr double kFaintStep = 0.12;
    static constexpr double kFaintStepRise = 0.08;
    static constexpr double kExpectedStep = 0.05;
    static constexpr double kExpectedStepRise = 0.03;
    static constexpr double kFastestPace = 18.0;
    static constexpr double kSlowestPace = 70.0;
    static constexpr double kPaceSpread = 0.25;
    static constexpr double kEarlyStep = 0.7;
    static constexpr double kPaceWindow = 0.2;
    static constexpr double kPaceMemory = 2.6;
    static constexpr int kMostEarlySteps = 3;
    static constexpr std::size_t kFightHits = 6;
    static constexpr std::uint64_t kFightScores = 1000;
    static constexpr double kFaintHit = 0.2;
    static constexpr double kFaintHitRise = 0.08;
    static constexpr double kFaintHitForce = 0.3;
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
    static constexpr std::size_t kGearCut = 110;
    static constexpr std::size_t kGearKick = 98;
    static constexpr std::size_t kGearSamples = 340;
    static constexpr std::size_t kLatestGear = 40;

    struct Drop {
        std::size_t age = kDropSamples;
        std::size_t shape = 0;
        double strength = 0.0;
    };

    struct ScorePeak {
        std::array<double, 4> scores{};
        double valley = 1.0;
    };

    struct Voice {
        std::size_t shape = 0;
        std::size_t variant = 0;
        double age = 0.0;
        double speed = 1.0;
        double tail = 0.0;
        double fade = 1.0;
        double fadeStep = 1.0;
        std::size_t cut = 0;
        double grain = 1.0;
        double left = 0.0;
        double right = 0.0;
    };

    void followEngine(double score) noexcept;
    void followRain(double score, double opening) noexcept;
    [[nodiscard]] double chance() noexcept;
    void followBlast(double opening, double rumble) noexcept;
    [[nodiscard]] bool hearStep(double score, bool sure) noexcept;
    [[nodiscard]] double pace() const noexcept;
    [[nodiscard]] static double faintPeak(ScorePeak& follower, double score) noexcept;
    [[nodiscard]] std::optional<Apex6Effect> hearFaintHit(const Apex6EffectScores& scores) noexcept;

    Apex6EffectVoicesConfig config_;
    using Shape = std::array<double, kShapeSamples>;

    std::array<std::array<Shape, kVariants>, kShapes> bodies_{};
    std::array<std::array<Shape, kVariants>, kShapes> grains_{};
    std::array<std::size_t, kShapes> lastVariant_{};
    std::array<double, kGearSamples> gearKick_{};
    std::array<Apex6BeatDetector, kShapes> detectors_;
    std::vector<Voice> voices_;
    std::deque<double> engine_;
    std::array<std::uint64_t, kApex6EffectCount> played_{};
    std::uint64_t score_ = 0;
    std::uint64_t lastHit_ = 0;
    std::uint64_t lastHoof_ = 0;
    std::array<std::uint64_t, 4> clashes_{};
    std::array<std::uint64_t, kFightHits> sureHits_{};
    std::array<ScorePeak, 2> hitPeaks_{};
    std::uint64_t lastFaintHit_ = 0;
    double hitForce_ = 1.0;
    std::array<std::uint64_t, 2> sureSteps_{};
    std::uint64_t lastStep_ = 0;
    std::array<double, 3> stepGaps_{};
    int earlySteps_ = 0;
    bool earlyStep_ = false;
    std::array<double, 4> stepScores_{};
    double stepValley_ = 1.0;
    std::uint64_t lastBang_ = 0;
    std::uint64_t blastStart_ = 0;
    double rumble_ = 0.0;
    bool bangInQuiet_ = false;
    double engineSum_ = 0.0;
    double engineSureSum_ = 0.0;
    double engineResumeSum_ = 0.0;
    double engineWanted_ = 0.0;
    double driven_ = 0.0;
    double drivenForCertain_ = 0.0;
    std::uint64_t engineLost_ = 0;
    std::uint64_t engineRan_ = 0;
    bool engineHeld_ = false;
    double engineLevel_ = 0.0;
    double phase_ = 0.0;
    Apex6EngineSound engineSound_;
    std::size_t gearAge_ = kGearSamples;
    double gearCut_ = 1.0;
    std::uint64_t gearShifts_ = 0;
    bool driving_ = false;
    bool leftFoot_ = false;
    std::array<std::array<double, kDropSamples>, kDropShapes> dropShapes_{};
    std::array<Drop, 2> drops_{};
    std::array<Drop, 4> debris_{};
    double debrisLevel_ = 0.0;
    Apex6GrainNoise tailNoise_{0x3C6EF372U, 110.0, 330.0};
    double rain_ = 0.0;
    double rainWanted_ = 0.0;
    double rainLevel_ = 0.0;
    std::uint32_t random_ = 1;
    bool raining_ = false;
};

} // namespace asb::dualsense

#pragma once

#include "dualsense/Apex6EffectVoices.h"
#include "dualsense/DualSenseFeedback.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <vector>

namespace asb::dualsense {

class Apex6EventRecognizer {
public:
    static constexpr std::size_t kInputRate = 48000;
    static constexpr std::size_t kHopMs = 10;
    static constexpr std::size_t kAvailableAfterMs = 27;

    Apex6EventRecognizer();

    [[nodiscard]] bool load(const std::string& path, std::string& error);
    [[nodiscard]] bool parse(const std::vector<std::uint8_t>& bytes, std::string& error);
    [[nodiscard]] bool loaded() const noexcept { return hidden_ != 0; }
    [[nodiscard]] bool hasRhythm() const noexcept { return rhythmOutput_ < outputs_; }
    [[nodiscard]] bool hasEffects() const noexcept { return hasEffects_; }
    void process(const float* interleavedStereo, std::size_t frames, std::vector<float>& scores,
                 std::vector<float>* rhythm = nullptr, std::vector<Apex6EffectScores>* effects = nullptr);
    void reset();

private:
    static constexpr std::size_t kTaps = 145;
    static constexpr std::size_t kDecimation = 3;
    static constexpr std::size_t kWindow = 400;
    static constexpr std::size_t kHop = 160;
    static constexpr std::size_t kTransform = 512;
    static constexpr std::size_t kBins = kTransform / 2 + 1;
    static constexpr std::size_t kMels = 64;

    struct Span {
        std::uint32_t first = 0;
        std::uint32_t last = 0;
    };

    class Layer {
    public:
        void assign(const std::vector<float>& rowMajor, std::vector<float> bias, std::size_t inputs, std::size_t parts);
        void multiply(const float* input, std::vector<float>& output);

    private:
        std::size_t inputs_ = 0;
        std::size_t parts_ = 1;
        std::vector<float> columns_;
        std::vector<float> bias_;
        std::vector<Span> spans_;
        std::vector<std::uint32_t> active_;
    };

    struct Network {
        std::size_t hidden = 0;
        std::size_t firstState = 0;
        Layer projectionLayer;
        Layer inputLayer;
        Layer stateLayer;
        std::vector<float> projected;
        std::vector<float> fromInput;
        std::vector<float> fromState;
    };

    void decimate();
    void analyse(const float* window);
    void advance();
    [[nodiscard]] float score(std::size_t output) const;

    std::array<float, kTaps> taps_{};
    std::array<float, kWindow> hann_{};
    std::vector<float> melWeights_;
    std::array<Span, kMels> melSpans_{};
    std::array<float, kTransform / 2> cosine_{};
    std::array<float, kTransform / 2> sine_{};
    std::array<float, kTransform> real_{};
    std::array<float, kTransform> imaginary_{};
    std::array<float, kMels> mel_{};
    std::array<float, kMels> previousMel_{};
    bool hasPrevious_ = false;

    std::vector<float> input_;
    std::array<std::vector<float>, kDecimation> phases_;
    std::vector<float> decimated_;

    std::size_t hidden_ = 0;
    std::size_t outputs_ = 0;
    std::size_t rhythmOutput_ = 0;
    std::size_t secondActionOutput_ = 0;
    std::array<std::size_t, kApex6EffectCount> effectOutputs_{};
    bool hasEffects_ = false;
    float mean_ = 0.0F;
    float deviation_ = 1.0F;
    std::vector<Network> networks_;
    Layer outputLayer_;
    std::vector<float> state_;
    std::vector<float> answers_;
};

struct Apex6EventGateConfig {
    double lowScore = 0.1;
    double highScore = 0.5;
    double floor = 0.0;
    double delayMs = 180.0;
    double activeLevel = 8.0;
    double quietMs = 48.0;
    double smoothing = 0.03;
    double rhythmScore = 0.5;
    double rhythmStrength = 0.8;
    double rhythmFrequencyHz = 70.0;
    double rhythmDecayMs = 16.0;
    double effectStrength = 1.0;
    double farHandLevel = 0.25;
    Apex6EffectVoicesConfig effects{};
};

class Apex6EventGate {
public:
    using Sink = std::function<void(const DualSenseFeedback&)>;

    struct Texture {
        std::array<double, 2> power{};
        double deep = 0.0;
        double crisp = 0.0;
        std::array<double, 2> crispSides{};
    };

    explicit Apex6EventGate(const Apex6EventGateConfig& config = {});

    void addScores(const std::vector<float>& scores, const std::vector<float>& rhythm = {},
                   const std::vector<Apex6EffectScores>& effects = {});
    void addSound(double left, double right);
    void addTexture(const Texture& texture) { textures_.push_back(texture); }
    void addGearShift(std::uint64_t atMs);
    void handle(const DualSenseFeedback& feedback, const Sink& sink, const DualSenseFeedback* rhythm = nullptr);
    [[nodiscard]] double delayMs() const noexcept;
    [[nodiscard]] double side() const noexcept { return side_; }
    [[nodiscard]] bool rumbling() const noexcept { return rumbling_; }
    [[nodiscard]] double openPercent() const noexcept;
    [[nodiscard]] double beatsPerSecond() const noexcept;
    [[nodiscard]] const Apex6EffectVoices& voices() const noexcept { return voices_; }
    void reset();

private:
    struct Pending {
        DualSenseFeedback action;
        DualSenseFeedback rhythm;
    };

    struct Thump {
        std::size_t shape = 0;
        std::size_t age = 0;
        double left = 0.0;
        double right = 0.0;
    };

    static constexpr std::size_t kThumpSamples = 70;
    static constexpr std::size_t kThumpShapes = 4;
    static constexpr std::size_t kCrispSamples = 40;
    static constexpr std::size_t kTimbreSamples = 100;
    static constexpr std::size_t kTailFrom = 50;
    static constexpr std::size_t kLevelBefore = 15;
    static constexpr std::size_t kLevelAfter = 50;
    static constexpr std::size_t kSideAhead = 30;

    void release(Pending pending, const Sink& sink);
    void followSide() noexcept;
    [[nodiscard]] Apex6Timbre timbre() const noexcept;
    void leanToSide(std::int16_t& left, std::int16_t& right) noexcept;
    void startThump(const Pending& pending, std::size_t index);
    void startRumble() noexcept;
    void followRumble() noexcept;
    [[nodiscard]] bool followsGallop() noexcept;
    void followCertainty(double open, double level) noexcept;
    [[nodiscard]] std::array<double, 2> loudness(const Pending& pending, std::size_t index) const;
    [[nodiscard]] std::uint64_t heardScores() const noexcept;
    [[nodiscard]] double opening() const noexcept;

    Apex6EventGateConfig config_;
    std::size_t delayBlocks_ = 0;
    std::size_t queuedBlocks_ = 0;
    std::deque<Pending> queue_;
    std::deque<float> scores_;
    std::deque<float> rhythmScores_;
    std::deque<Apex6EffectScores> effectScores_;
    std::uint64_t firstScore_ = 0;
    std::uint64_t sample_ = 0;
    std::uint64_t quietSamples_ = 0;
    std::uint64_t activeSamples_ = 0;
    std::uint64_t openSamples_ = 0;
    std::uint64_t nextBeatScore_ = 0;
    std::array<std::uint64_t, 4> beatBefore_{};
    bool galloping_ = false;
    std::uint64_t lastStep_ = 0;
    bool expressive_ = false;
    std::uint64_t beats_ = 0;
    double current_ = 0.0;
    double blast_ = 0.0;
    double strictLevel_ = 0.0;
    std::uint64_t certainSamples_ = 0;
    bool starved_ = false;
    Apex6BeatDetector detector_;
    std::array<std::array<double, kThumpSamples>, kThumpShapes> thumpShapes_{};
    std::size_t nextThump_ = 0;
    std::array<Apex6GrainNoise, 2> blastGrain_{Apex6GrainNoise(0x2545F491U), Apex6GrainNoise(0x5BD1E995U)};
    std::array<double, 2> blastLevel_{};
    std::array<Apex6GrainNoise, 2> rumbleGrain_{Apex6GrainNoise(0x41C64E6DU, 60.0, 170.0),
                                                Apex6GrainNoise(0x6C078965U, 60.0, 170.0)};
    double powerNow_ = 0.0;
    double powerUsual_ = 0.0;
    double powerBefore_ = 0.0;
    double powerPeak_ = 0.0;
    double deepPeak_ = 0.0;
    double ceiling_ = 0.0;
    double rumble_ = 0.0;
    std::uint64_t bang_ = 0;
    std::uint64_t bangMs_ = 0;
    bool rumbling_ = false;
    std::vector<Thump> thumps_;
    Apex6EffectVoices voices_;
    std::deque<std::array<double, 2>> rhythmHistory_;
    std::deque<std::array<double, 2>> sound_;
    std::deque<Texture> textures_;
    Texture usualTexture_{};
    std::array<double, 2> sideNear_{};
    std::array<double, 2> sideLasting_{};
    double side_ = 0.0;
    double sideFree_ = 1.0;
    double stepFree_ = 1.0;
    double stayed_ = 0.0;
    double stayedSide_ = 0.0;
    std::uint64_t lastFelt_ = 0;
    std::uint64_t footUntil_ = 0;
    Apex6UsualLoudness usual_;
    std::deque<std::uint64_t> gearShifts_;
};

} // namespace asb::dualsense

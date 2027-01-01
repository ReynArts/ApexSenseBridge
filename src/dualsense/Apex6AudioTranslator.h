#pragma once

#include "dualsense/Apex6GrainNoise.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace asb::dualsense {

struct Apex6TranslatorBand {
    double lowHz;
    double highHz;
    double carrierHz;
    double gainDb;
    double releaseMs;
};

struct Apex6TranslatorConfig {
    double sampleRate = 48000.0;
    double lowPassHz = 220.0;
    double lowGainDb = 0.0;
    double attackMs = 1.0;
    double envelopeScale = 1.0;
    std::array<Apex6TranslatorBand, 3> bands{{
        {1000.0, 3000.0, 60.0, 6.0, 20.0},
        {3000.0, 6000.0, 90.0, 8.0, 10.0},
        {6000.0, 12000.0, 170.0, 10.0, 5.0},
    }};
    bool punchPhaseReset = true;
    double punchThreshold = 0.02;
    double drive = 1.0;
    double outputPeak = 112.0;
    double eventFocus = 0.0;
    double eventReleaseFocus = 1.5;
    double backgroundRiseDbPerSecond = 6.0;
    double backgroundFallDbPerSecond = 12.0;
    double sustainedMs = 2500.0;
    double lowEnvelopeReleaseMs = 60.0;
    double midHighHz = 420.0;
    double midGainDb = 0.0;
    bool midEnabled = false;
    double grainAfterMs = 0.0;
};

class Apex6AudioTranslator {
public:
    explicit Apex6AudioTranslator(const Apex6TranslatorConfig& config = {});

    [[nodiscard]] bool valid() const noexcept { return decimation_ != 0; }
    [[nodiscard]] std::size_t decimation() const noexcept { return decimation_; }
    [[nodiscard]] const Apex6TranslatorConfig& config() const noexcept { return config_; }

    struct Moment {
        double low = 0.0;
        double lowEnvelope = 0.0;
        std::array<double, 3> envelopes{};
        double mid = 0.0;
    };

    void render(const float* input, std::size_t count, std::vector<double>& output);
    void analyse(const float* input, std::size_t count, std::vector<Moment>& moments);
    void render(const std::vector<Moment>& moments, std::vector<double>& output);
    void process(const float* input, std::size_t count, std::vector<std::int8_t>& output);
    [[nodiscard]] std::int8_t quantize(double value) const noexcept;
    void reset() noexcept;

private:
    struct Biquad {
        double b0 = 1.0;
        double b1 = 0.0;
        double b2 = 0.0;
        double a1 = 0.0;
        double a2 = 0.0;
        double z1 = 0.0;
        double z2 = 0.0;

        double step(double x) noexcept {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };

    struct Tracker {
        double trigger = 0.0;
        double release = 0.0;
        double rise = 1.0;
        double fall = 1.0;
        double learn = 0.0;
        unsigned sustainedSamples = 0;
    };

    struct Background {
        double level = 0.0;
        unsigned above = 0;
        bool started = false;
        bool open = false;

        double keep(double envelope, const Tracker& tracker) noexcept;
    };

    struct Band {
        std::array<Biquad, 2> highPass{};
        std::array<Biquad, 2> lowPass{};
        bool useLowPass = true;
        double releaseCoefficient = 0.0;
        double gain = 1.0;
        double carrierStep = 0.0;
        double envelope = 0.0;
        Background background{};
        double phase = 0.0;
        bool active = false;
        double smooth = 0.0;
        Apex6GrainNoise grain{};
    };

    static Biquad makeLowPass(double sampleRate, double frequency, double q) noexcept;
    static Biquad makeHighPass(double sampleRate, double frequency, double q) noexcept;
    [[nodiscard]] double emit(const Moment& moment) noexcept;

    Apex6TranslatorConfig config_;
    std::size_t decimation_ = 0;
    std::size_t counter_ = 0;
    std::array<Biquad, 4> low_{};
    std::array<Biquad, 2> midHighPass_{};
    std::array<Biquad, 4> midLowPass_{};
    double midGain_ = 1.0;
    double lowGain_ = 1.0;
    double attackCoefficient_ = 0.0;
    double lowEnvelope_ = 0.0;
    double lowReleaseCoefficient_ = 0.0;
    Tracker tracker_{};
    Background lowBackground_{};
    std::array<Band, 3> bands_{};
    std::vector<Moment> moments_;
};

} // namespace asb::dualsense

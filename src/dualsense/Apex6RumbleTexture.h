#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace asb::dualsense {

enum class Apex6RumbleStyle : std::uint8_t {
    Classic,
    Crisp,
    Textured,
    Wide,
};

inline constexpr std::array kApex6RumbleStyles{
    Apex6RumbleStyle::Classic, Apex6RumbleStyle::Crisp,
    Apex6RumbleStyle::Textured, Apex6RumbleStyle::Wide,
};

[[nodiscard]] constexpr std::string_view apex6RumbleStyleName(Apex6RumbleStyle style) noexcept {
    switch (style) {
    case Apex6RumbleStyle::Classic: return "classic";
    case Apex6RumbleStyle::Crisp: return "crisp";
    case Apex6RumbleStyle::Textured: return "textured";
    case Apex6RumbleStyle::Wide: return "wide";
    }
    return "unknown";
}

[[nodiscard]] constexpr std::optional<Apex6RumbleStyle> apex6RumbleStyleFromName(
    std::string_view name) noexcept {
    for (const auto style : kApex6RumbleStyles) {
        if (apex6RumbleStyleName(style) == name) return style;
    }
    return std::nullopt;
}

struct Apex6RumbleMotorConfig {
    double lightHz = 65.0;
    double strongHz = 65.0;
    double onsetHz = 80.0;
};

struct Apex6RumbleTextureConfig {
    Apex6RumbleMotorConfig low{};
    Apex6RumbleMotorConfig high{};
    double onsetStrength = 1.0;
    double onsetDecayMs = 22.0;
    double sustain = 0.65;
    double sustainMs = 120.0;
    double releaseMs = 25.0;
    double overtone = 0.0;
    double grain = 0.0;
    double spread = 0.0;
};

[[nodiscard]] Apex6RumbleTextureConfig apex6RumbleTextureConfig(Apex6RumbleStyle style) noexcept;

struct Apex6RumbleSample {
    std::int8_t left = 0;
    std::int8_t right = 0;
};

class Apex6RumbleTexture {
public:
    explicit Apex6RumbleTexture(const Apex6RumbleTextureConfig& config = {},
                                unsigned sampleRateHz = 1000) noexcept;

    [[nodiscard]] Apex6RumbleSample next(std::uint8_t low, std::uint8_t high) noexcept;
    void reset() noexcept;

private:
    struct Motor {
        double level = 0.0;
        double reference = 0.0;
        double fatigue = 0.0;
        double onset = 0.0;
        double sinceOnsetMs = 1000.0;
        double onsetPhase = 0.0;
        double bodyPhase = 0.0;
        double overtonePhase = 0.0;
        double grain = 0.0;
        double output = 0.0;
        double seam = 0.0;
    };

    [[nodiscard]] double advance(Motor& motor, const Apex6RumbleMotorConfig& tone,
                                 std::uint8_t requested) noexcept;
    [[nodiscard]] double noise() noexcept;

    Apex6RumbleTextureConfig config_;
    double stepMs_ = 1.0;
    double attack_ = 0.0;
    double release_ = 0.0;
    double referenceRise_ = 0.0;
    double referenceFall_ = 0.0;
    double tire_ = 0.0;
    double onsetKeep_ = 0.0;
    double seamKeep_ = 0.0;
    double grainFollow_ = 0.0;
    double grainScale_ = 0.0;
    Motor low_{};
    Motor high_{};
    std::uint32_t random_ = 1;
};

} // namespace asb::dualsense

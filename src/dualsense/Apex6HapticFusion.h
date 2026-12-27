#pragma once

#include "dualsense/Apex6RumbleTexture.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace asb::dualsense {

struct Apex6FusionConfig {
    unsigned delayMs = 104;
    unsigned matchMs = 80;
    bool immediateShock = false;
    Apex6RumbleStyle base = Apex6RumbleStyle::Textured;
    double heardOnly = 0.6;
    double baseUnderSound = 0.25;
};

struct Apex6FusionInput {
    std::array<double, 2> sound{};
    std::array<double, 2> foreground{};
    std::array<double, 2> recognized{};
    std::uint8_t low = 0;
    std::uint8_t high = 0;
};

struct Apex6FusionSample {
    double left = 0.0;
    double right = 0.0;
};

struct Apex6FusionStats {
    std::uint64_t rumbleOnsets = 0;
    std::uint64_t matched = 0;
    std::uint64_t unmatched = 0;
};

class Apex6HapticFusion {
public:
    explicit Apex6HapticFusion(const Apex6FusionConfig& config = {});

    void setSoundStrength(double strength) noexcept;
    [[nodiscard]] Apex6FusionSample next(const Apex6FusionInput& input) noexcept;
    [[nodiscard]] bool matched() const noexcept { return event_; }
    [[nodiscard]] const Apex6FusionStats& stats() const noexcept { return stats_; }

private:
    struct Rumble {
        std::uint8_t low = 0;
        std::uint8_t high = 0;
        bool onset = false;
    };

    [[nodiscard]] bool rumbleNear() const noexcept;
    [[nodiscard]] double strongestAhead() const noexcept;

    Apex6FusionConfig config_;
    Apex6RumbleTexture texture_;
    std::vector<Rumble> line_;
    std::size_t head_ = 0;
    double reference_ = 0.0;
    double sinceOnsetMs_ = 1000.0;
    double sinceDelayedOnsetMs_ = 1000.0;
    double envelope_ = 0.0;
    double background_ = 0.0;
    double foreground_ = 0.0;
    double foregroundBackground_ = 0.0;
    double sinceLoudMs_ = 1000.0;
    double eventBackground_ = 0.0;
    double sinceSoundMs_ = 1000.0;
    bool soundArmed_ = true;
    bool waiting_ = false;
    bool event_ = false;
    double eventMs_ = 0.0;
    double rumbleMs_ = 0.0;
    double sinceRumbleMs_ = 0.0;
    double eventPeak_ = 0.0;
    double force_ = 0.0;
    double blend_ = 0.0;
    double soundStrength_ = 1.0;
    double alone_ = 1.0;
    Apex6FusionStats stats_{};
};

} // namespace asb::dualsense

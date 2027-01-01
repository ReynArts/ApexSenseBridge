#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace asb::dualsense {

class Apex6GrainNoise {
public:
    explicit Apex6GrainNoise(std::uint32_t seed = 1, double lowestHz = 200.0, double highestHz = 420.0) noexcept
        : seed_(seed), state_(seed) {
        double middle = 0.0;
        for (std::size_t index = 0; index < stages_.size(); ++index) {
            const bool high = index == 0;
            const double w0 = 2.0 * 3.14159265358979323846 * (high ? lowestHz : highestHz) / 1000.0;
            const double cosine = std::cos(w0);
            const double alpha = std::sin(w0) / (2.0 * 0.7071);
            const double a0 = 1.0 + alpha;
            const double edge = (high ? 1.0 + cosine : 1.0 - cosine) / a0;
            stages_[index] = {edge / 2.0, high ? -edge : edge, edge / 2.0, -2.0 * cosine / a0, (1.0 - alpha) / a0};
        }
        for (int sample = 0; sample < 2000; ++sample) {
            const double value = filtered(sample == 0 ? 1.0 : 0.0);
            middle += value * value;
        }
        gain_ = std::sqrt(3.0 / middle);
        memory_ = {};
    }

    [[nodiscard]] double next() noexcept {
        state_ ^= state_ << 13;
        state_ ^= state_ >> 17;
        state_ ^= state_ << 5;
        return filtered(static_cast<double>(state_) / 2147483648.0 - 1.0) * gain_;
    }

    void reset() noexcept {
        state_ = seed_;
        memory_ = {};
    }

private:
    double filtered(double value) noexcept {
        for (std::size_t index = 0; index < stages_.size(); ++index) {
            const auto& stage = stages_[index];
            auto& memory = memory_[index];
            const double result = stage[0] * value + memory[0];
            memory[0] = stage[1] * value - stage[3] * result + memory[1];
            memory[1] = stage[2] * value - stage[4] * result;
            value = result;
        }
        return value;
    }

    std::uint32_t seed_;
    std::uint32_t state_;
    double gain_ = 1.0;
    std::array<std::array<double, 5>, 2> stages_{};
    std::array<std::array<double, 2>, 2> memory_{};
};

} // namespace asb::dualsense

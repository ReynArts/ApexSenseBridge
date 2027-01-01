#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <optional>

namespace asb::platform {

class AudioFloodDetector {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr double kMaximumSurplusSeconds = 1.0;

    explicit AudioFloodDetector(std::uint32_t sampleRate) noexcept : sampleRate_(sampleRate) {}

    [[nodiscard]] bool observe(std::uint32_t frames, Clock::time_point now) noexcept {
        if (last_) {
            const std::chrono::duration<double> elapsed = now - *last_;
            surplusSeconds_ = (std::max)(0.0, surplusSeconds_ - elapsed.count());
        }
        last_ = now;
        surplusSeconds_ += static_cast<double>(frames) / sampleRate_;
        return surplusSeconds_ > kMaximumSurplusSeconds;
    }

private:
    double sampleRate_;
    double surplusSeconds_ = 0.0;
    std::optional<Clock::time_point> last_;
};

}

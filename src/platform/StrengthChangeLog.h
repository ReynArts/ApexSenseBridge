#pragma once

#include <chrono>
#include <optional>
#include <string>

namespace asb::platform {

struct SessionStrengths {
    unsigned int triggerPercent = 100;
    unsigned int vibrationPercent = 100;
    bool triggerEffectsOff = false;
    bool gripMute = false;

    bool operator==(const SessionStrengths&) const = default;
};

class StrengthChangeLog {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr auto kSettleTime = std::chrono::milliseconds(1000);

    explicit StrengthChangeLog(const SessionStrengths& initial) noexcept
        : logged_(initial), current_(initial) {}

    void observe(const SessionStrengths& strengths, Clock::time_point now) noexcept {
        if (strengths == current_) return;
        current_ = strengths;
        changedAt_ = now;
    }

    [[nodiscard]] std::optional<std::string> settled(Clock::time_point now) {
        if (!changedAt_ || now - *changedAt_ < kSettleTime) return std::nullopt;
        return flush();
    }

    [[nodiscard]] std::optional<std::string> flush() {
        changedAt_.reset();
        if (current_ == logged_) return std::nullopt;
        auto line = "Live strength change: triggers " +
            describe(logged_.triggerPercent, logged_.triggerEffectsOff,
                     current_.triggerPercent, current_.triggerEffectsOff) +
            ", vibration " +
            describe(logged_.vibrationPercent, logged_.gripMute,
                     current_.vibrationPercent, current_.gripMute);
        logged_ = current_;
        return line;
    }

private:
    [[nodiscard]] static std::string value(unsigned int percent, bool off) {
        return std::to_string(percent) + (off ? "% (off)" : "%");
    }

    [[nodiscard]] static std::string describe(unsigned int oldPercent, bool oldOff,
                                              unsigned int newPercent, bool newOff) {
        if (oldPercent == newPercent && oldOff == newOff) return value(newPercent, newOff);
        return value(oldPercent, oldOff) + " -> " + value(newPercent, newOff);
    }

    SessionStrengths logged_;
    SessionStrengths current_;
    std::optional<Clock::time_point> changedAt_;
};

}

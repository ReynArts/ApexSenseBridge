#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <utility>

namespace asb::dualsense {

struct LightbarColor {
    std::uint8_t red = 0;
    std::uint8_t green = 0;
    std::uint8_t blue = 0;

    bool operator==(const LightbarColor&) const noexcept = default;
};

using LightbarPalette = std::array<LightbarColor, 2>;

// Track transitions at feedback arrival time, independently of slow HID writes.
class LightbarCycle {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr int tolerance = 6;
    static constexpr auto timeout = std::chrono::seconds(2);

    void reset() noexcept { *this = {}; }

    void observe(LightbarColor color, Clock::time_point now) noexcept {
        if (color == LightbarColor{}) {
            reset();
            return;
        }
        expire(now);
        if (state_ != State::Empty && close(color, last_)) return;
        if (state_ == State::Pair && close(color, previous_)) {
            // Keep both reference colors and the palette order stable, even
            // when the game sends slightly different intensities each time.
            std::swap(previous_, last_);
            if (!palette_) palette_ = LightbarPalette{last_, previous_};
        } else {
            // Hold A while B is unconfirmed. A third distinct color is
            // displayed immediately and becomes the next starting point.
            state_ = state_ == State::Single ? State::Pair : State::Single;
            previous_ = last_;
            last_ = color;
            palette_.reset();
        }
        deadline_ = now + timeout;
    }

    void expire(Clock::time_point now) noexcept {
        if (state_ != State::Empty && now >= deadline_) reset();
    }

    [[nodiscard]] Clock::time_point deadline() const noexcept {
        return state_ == State::Pair ? deadline_ : (Clock::time_point::max)();
    }

    [[nodiscard]] bool pending() const noexcept { return state_ == State::Pair && !palette_; }
    [[nodiscard]] LightbarColor solidTarget(LightbarColor latest) const noexcept {
        return pending() ? previous_ : latest;
    }
    [[nodiscard]] const std::optional<LightbarPalette>& palette() const noexcept {
        return palette_;
    }

private:
    static bool close(LightbarColor a, LightbarColor b) noexcept {
        return std::abs(a.red - b.red) < tolerance &&
               std::abs(a.green - b.green) < tolerance &&
               std::abs(a.blue - b.blue) < tolerance;
    }

    enum class State { Empty, Single, Pair };
    State state_ = State::Empty;
    LightbarColor last_{}, previous_{};
    Clock::time_point deadline_{};
    std::optional<LightbarPalette> palette_;
};

} // namespace asb::dualsense

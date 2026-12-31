#pragma once

#include <cstdint>
#include <cstdlib>
#include <optional>

namespace asb::dualsense {

using LightbarColor = std::uint32_t;

[[nodiscard]] constexpr LightbarColor packLightbarColor(
    std::uint8_t red, std::uint8_t green, std::uint8_t blue) noexcept {
    return static_cast<LightbarColor>(red) << 16U | static_cast<LightbarColor>(green) << 8U | blue;
}

[[nodiscard]] constexpr std::uint8_t lightbarChannel(LightbarColor color, unsigned shift) noexcept {
    return static_cast<std::uint8_t>(color >> shift & 0xFFU);
}

class LightbarColorSelector {
public:
    LightbarColorSelector(bool followGame, std::optional<LightbarColor> chosen, int tolerance) noexcept
        : followGame_(followGame), chosen_(chosen), tolerance_(tolerance) {}

    void setTolerance(int tolerance) noexcept { tolerance_ = tolerance; }
    [[nodiscard]] bool followsGame() const noexcept { return followGame_; }

    bool observeGame(LightbarColor color) noexcept {
        if (game_ && similar(*game_, color) &&
            !(chosen_ && (*game_ == 0) != (color == 0))) {
            return false;
        }
        const auto before = selected();
        game_ = color;
        return selected() != before;
    }

    bool choose(std::optional<LightbarColor> color) noexcept {
        const auto before = selected();
        chosen_ = color;
        return selected() != before;
    }

    [[nodiscard]] std::optional<LightbarColor> selected() const noexcept {
        if (followGame_ && game_ && (*game_ != 0 || !chosen_)) return game_;
        return chosen_;
    }

private:
    [[nodiscard]] bool similar(LightbarColor left, LightbarColor right) const noexcept {
        for (const unsigned shift : {0U, 8U, 16U}) {
            const int difference = static_cast<int>(lightbarChannel(left, shift)) -
                                   static_cast<int>(lightbarChannel(right, shift));
            if (std::abs(difference) >= tolerance_) return false;
        }
        return true;
    }

    bool followGame_ = true;
    std::optional<LightbarColor> chosen_;
    std::optional<LightbarColor> game_;
    int tolerance_ = 0;
};

} // namespace asb::dualsense

#pragma once

#include "Common.h"

#include <windows.h>

#include <memory>

namespace asb::icons {

// A picture of the game, 4 bytes for each point: blue, green, red and one that says nothing.
struct Picture {
    int width = 0;
    int height = 0;
    Bytes pixels;
    [[nodiscard]] std::size_t points() const { return static_cast<std::size_t>(width) * static_cast<std::size_t>(height); }
};

// A picture and the pad that was the active one.
struct Shot {
    Pad side = Pad::Xbox;
    Picture picture;
};

// Where the pictures come from. Tests put in a made-up one.
class PictureSource {
public:
    virtual ~PictureSource() = default;
    virtual const Picture& grab(int wait) = 0; // the newest one, after at most `wait` ms; good until the next call
};

// The part of the monitor that a window covers (Desktop Duplication). The program has to be aware of the DPI of each monitor.
class Screen : public PictureSource {
public:
    explicit Screen(HWND window);
    ~Screen() override;
    const Picture& grab(int wait) override; // throws Lost when the picture does not come back after a change of the display mode

private:
    struct Duplication;
    long open();
    long take(int wait);

    HWND window_;
    std::unique_ptr<Duplication> duplication_;
    int width_ = 0, height_ = 0; // of the monitor
    RECT box_{};                 // the window, counted from the corner of the monitor
    Picture picture_;
    bool any_ = false;
};

// Tells Xbox icons from PlayStation icons by the pixels that follow the active pad.
class Eye {
public:
    struct Score { double xbox = 0, same = 0; }; // 1 = all icons Xbox .. 0 = all PlayStation; share of the unchanging picture that is still the same

    explicit Eye(std::unique_ptr<PictureSource> source) : source_(std::move(source)) {}

    const Picture& grab(int wait = 60) { return source_->grab(wait); } // good until the next call: copy what has to stay

    // Icon pixels: every Xbox picture differs from every PlayStation picture there. area, a byte for each point: nowhere else. Returns the number of points.
    int learn(std::span<const Shot> shots, const Bytes* area = nullptr);
    [[nodiscard]] Score score(const Picture& picture) const;

    [[nodiscard]] bool learnt() const { return !mask_.empty(); }
    [[nodiscard]] const Bytes& mask() const { return mask_; }   // 4 bytes for each point like the picture, 1 = belongs to an icon; the fourth is 0
    [[nodiscard]] const Bytes& still() const { return still_; } // the same, 1 = looked the same in every picture; the fourth is 1
    void learnStill(std::span<const Picture> pictures);         // only still(), from pictures between which nothing was pressed; the icons are forgotten

private:
    struct Point { std::uint32_t at; std::uint8_t cut; bool up; }; // up: brighter with the DualSense

    std::unique_ptr<PictureSource> source_;
    Bytes mask_, still_, reference_;
    std::vector<Point> some_; // enough of the icon pixels for a score
    int width_ = 0, height_ = 0;
};

} // namespace asb::icons

#pragma once

#include "PadRouter.h"
#include "Screen.h"

#include <random>

namespace asb::icons {

// The icons stopped following the pad.
struct Deaf : std::runtime_error { using std::runtime_error::runtime_error; };
struct Closed : std::runtime_error { using std::runtime_error::runtime_error; }; // the menu is gone, and it was the search

// How long a press of the pad and the pause after it take, in seconds.
struct Press { double hold = 0, rest = 0; bool operator==(const Press&) const = default; };
inline constexpr Press kLongPress{.08, .06}; // every game sees it

inline const std::vector<std::string> kInputs{"rstick", "rstick_up", "r3", "dpad", "lstick"};

// The open menu of a game: which pad speaks, what the icons show then, and does the menu still answer?
class Menu {
public:
    using Open = std::function<std::unique_ptr<PictureSource>(HWND)>;
    Menu(GameProcess& game, HWND window, Pads& pads, KeysAndMouse& keys, Log log, Open open = [](HWND w) { return std::make_unique<Screen>(w); })
        : game_(game), window_(window), pads_(pads), keys_(keys), log_(std::move(log)), open_(std::move(open)) {}

    // What a search sets and reads. look() finds the first two, pace() the third.
    std::string kind = "rstick"; // the input that makes a pad the active one, see inputOf()
    double settle = .25;         // seconds from a press to the new icons
    Press quick = kLongPress;
    bool busy = false;           // breakpoints are set: frames are long, and so are the presses
    bool focus = true;           // false: a test window in the background
    bool stay = false;           // the search came by itself: it may not close the menu of the player (Closed)
    std::vector<std::string> wakeKeys = kWakeKeys;
    std::mt19937 random{std::random_device{}()};

    [[nodiscard]] HWND window() const { return window_; }
    [[nodiscard]] Eye& eye(); // opens the screen when it is not open yet
    [[nodiscard]] bool front() const { return !focus || game_.inFront(); }
    void wait(double seconds = 300); // until the game is in front; throws Lost when it does not come or ends

    // ---- the icons
    void to(Pad side, std::optional<double> settle = {}); // makes `side` the pad that spoke last; throws Lost when another window is in front
    Eye::Score icons();                                   // 1 = Xbox .. 0 = PlayStation, and the share of the picture that is the same
    void sure(Pad side, std::optional<double> settle = {}); // a switch the screen confirms; throws Deaf
    void level();                                         // a menu that was used in between can look a little different
    bool look(const std::vector<double>& pauses = {}, const std::vector<std::string>& kinds = kInputs); // do the icons follow the pad? An empty list: the pause as it is, then .7 s
    bool lookOnce();                                      // the same with this kind and this pause
    bool pace();                                          // measures how soon the icons follow a press and waits only as long as this game needs; false: they do not follow, so these were no icons

    // ---- does the menu still hear the pad? Tells frozen icons from a dead pad
    bool learnAnswer();                          // finds a press that moves something here and is taken back by the opposite one, or a key that brings the icons of the keyboard
    std::optional<bool> answers();               // does the menu still move with the PlayStation pad? Nothing = not known on this screen
    [[nodiscard]] const std::string& answerKey() const { return key_; }  // what learnAnswer() found: this key, empty = none
    [[nodiscard]] bool answerPress() const { return pressed_.has_value(); } // or a press

    void wake(const std::string& key);           // one of wakeKeys
    bool keyboard(const Picture& before);        // brings the keyboard icons; before = the picture now
    double changed(const Picture& before);       // share of the icon pixels that look different from this picture, not a number when no icons are learnt
    Picture tap(std::uint32_t button);           // the picture after it
    void home(Pad side);                         // the cursor of the menu goes back to where it stood at the start
    Bytes apart(const Picture& a, const Picture& b); // a byte for each point: 1 = differs, where the picture was still so far

private:
    bool learnKey(std::size_t from, std::size_t to);
    Bytes chosen(const Picture& picture) const; // the points in moved_
    static double nearer(const Bytes& picture, const Bytes& wanted, const Bytes& other); // share of the points that look more like `wanted`

    GameProcess& game_;
    HWND window_;
    Pads& pads_;
    KeysAndMouse& keys_;
    Log log_;
    Open open_;
    std::unique_ptr<Eye> eye_;
    struct { double low = 0, high = 1; } span_; // what the icons of this menu show with the DualSense and with the Xbox pad
    bool again_ = false;
    std::string key_;
    std::optional<std::pair<std::uint32_t, std::uint32_t>> pressed_; // the press that moves the cursor, and the way back
    Bytes moved_, rest_, gone_; // where the picture changes with it, a byte for each point; the colours there before and after it
};

} // namespace asb::icons

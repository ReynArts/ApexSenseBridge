#pragma once

#include "Search.h"

namespace asb::icons {

// Games that do not care which pad speaks. They ask whether a DualSense is plugged in, once: when the pad takes over from the keyboard, or when a level is loaded (Pacific Drive). So the search
// takes the DualSense off the bus and puts it back, and a key of the keyboard with the next press of the pad makes the game decide anew. The change is tried with the DualSense plugged in all
// the time.
class Replug : public Search {
public:
    // alone: only one pad on the bus at a time. A game may listen to the pad that came first and be deaf for the next one (Mortal Shell II).
    Replug(GameProcess& game, Menu& menu, Pads& pads, Log log, std::filesystem::path folder, double seconds, bool alone);

    bool look(); // does this way fit the game?

protected:
    void be(Pad side) override;
    void tour() override { fresh(); fresh(); }
    Action turn(Pad side) override;
    Action again() override { keys(); return [this] { press(); }; }
    std::array<Pad, 2> sides(int) override { return {side_, side_ == Pad::Xbox ? Pad::DualSense : Pad::Xbox}; } // a change takes a second or two: as few as possible
    std::pair<Bytes, Bytes> blocks(const Addresses& places, const Bytes& original) override;
    void kindly() override {}                                                                // a press of either pad says nothing here
    Outcome trial(const Points& points, bool spread = false, bool ask = false) override;
    std::optional<bool> swapped(const Points&) override { return std::nullopt; }             // the key makes the game decide anew each time: no icons that merely stay
    // How much follows says little here: about half of what a choice does always follows it. The play decides.
    bool closeEnough(const WorkingPlace& q, bool mustLast) override { return good(q, canAnswer()) && (!mustLast || lasting(q, oneIcon())); }

private:
    void press();
    void keys();  // the icons of the keyboard
    void fresh() { keys(); press(); }
    void bus(Pad side);
    void plug(Pad side);

    std::string key_;              // brings the icons of the keyboard
    std::optional<Picture> board_; // the picture with them
    Pad side_ = Pad::DualSense;
};

// The part of both areas (a byte for each point) that lies beside the other one too. An icon is where a key changes the picture with either pad. Under a window over the menu ("controller
// disconnected", as soon as the DualSense is gone) nothing changes with it: the icons are only dark there, and seemed to follow the pad on the bus (Silent Hill 2).
Bytes atBoth(const Bytes& a, const Bytes& b, int width, int height);

// The working places, by the way that fits the game; none when the icons on this screen follow neither the pad that speaks nor the pads that are plugged in.
std::vector<Found> findIcons(GameProcess& game, Menu& menu, Pads& pads, const Log& log, const std::filesystem::path& folder, double seconds = 100, std::size_t least = 40);

} // namespace asb::icons

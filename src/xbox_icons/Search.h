#pragma once

#include "Answers.h"
#include "GameCode.h"
#include "Menu.h"
#include "Traps.h"
#include "Values.h"

#include <set>

namespace asb::icons {

double clockSeconds();

// The code of the running game, as the rules of Values.h see it.
class GameView : public CodeView {
public:
    explicit GameView(Code& code);
    std::optional<Range> region(Address at) const override { return code_.region(at); }
    std::optional<Part> inside(Address at) const override;
    std::span<const std::uint8_t> bytes(Address at, std::size_t size) const override { return code_.bytes(at, size); }
    bool whole(Address start) const override { return std::ranges::binary_search(code_.whole(), start); }
    bool sound(Address at) override { return code_.sound(at); }
    const std::unordered_set<Address>& heads() const override { return code_.heads(); }
    std::span<const Address> switches(Address jump) const override;

private:
    Code& code_;
    std::unordered_map<Address, std::span<const Address>> switches_;
};

// The parts of a picture (68 rows) where something changed.
struct Grid {
    int rows = 0, columns = 0;
    Bytes cells;
    [[nodiscard]] std::size_t count() const { return static_cast<std::size_t>(std::ranges::count(cells, 1)); }
};

// A working place and what the next launch needs to find it again.
struct Found {
    WorkingPlace place;
    std::vector<SavedPlace> saved;
    std::string wakeKey; // a game that asks for the pad only after a key of the keyboard
};

std::string toJson(const std::vector<Found>& found); // as places.json and the entry "exchange" of known.json hold it

// The general search: where on the way to the picture does the pad type sit in a register? One place at a time gets the Xbox value instead of the DualSense value; the icons on the screen
// decide. Knows nothing about any game.
class Search {
public:
    Search(GameProcess& game, Menu& menu, Pads& pads, Log log, std::filesystem::path folder, double seconds);
    virtual ~Search() = default;
    Search(const Search&) = delete;
    Search& operator=(const Search&) = delete;

    // The chain of working places, best to start with first: high up (right on every screen), but not where the whole game follows.
    std::vector<Found> run();
    std::size_t least = 40; // places in one test; the tests with the fake game make it small
    void begin(double seconds) { begin_ = clockSeconds(); end_ = begin_ + seconds; enough_ = seconds * .4; } // the time counts from now on

protected:
    using Action = std::function<void()>;
    using Addresses = std::vector<Address>;
    struct Outcome { double icons = 0; Points behind; std::optional<bool> hears; };
    struct Way { std::string go, back; std::optional<Grid> on; std::size_t much = 0; }; // what the stick or the buttons move in this menu. No `on`: a pointer, it never comes back exactly

    // How the pads are used, so that Replug can do it in its own way.
    virtual void be(Pad side);
    virtual void tour();
    virtual Action turn(Pad side); // everything ready for the change to `side`; the change itself
    virtual Action again();        // the same for the DualSense while an exchange is in
    virtual std::array<Pad, 2> sides(int round);
    virtual std::pair<Bytes, Bytes> blocks(const Addresses& places, const Bytes& original); // which run all the time, which when the pad changes?
    virtual void kindly();
    // Icons with the DualSense while these points show the Xbox value (1 = Xbox). spread: also the places that show the Xbox value now, and does the menu still answer? ask: only the latter.
    virtual Outcome trial(const Points& points, bool spread = false, bool ask = false);
    // With both values exchanged for each other the Xbox pad must bring PlayStation icons and then the DualSense Xbox icons: true.
    virtual std::optional<bool> swapped(const Points& points);
    std::optional<bool> chosen(const Points& points);
    virtual bool closeEnough(const WorkingPlace& q, bool mustLast);

    std::vector<std::int64_t> runs(const Addresses& places, const Bytes& original, const Action& action, double least, double most, bool deep = false);
    Traps::Shots shot(const Addresses& places, const Bytes& original, const Action& action = {}, double least = .12, double most = 1.2, std::size_t times = 1);
    Points behind(const std::vector<CodeChange>& code); // points that show the Xbox value although the DualSense is active
    std::vector<CodeChange> change(const Points& points, bool bothWays = false);
    void put(const std::vector<CodeChange>& code);
    void back(const std::vector<CodeChange>& code);
    template <class F> void during(const std::vector<CodeChange>& code, F action); // action() while the code is in, which goes out again whatever happens
    void remember(const Points& points); // in trying.json: when the search ends in the middle of this test, its places come last the next time
    void forget() const;
    template <class F> auto patient(F f); // with long presses: for what nobody checks, and for a verdict against a place, which one lost press would bring as well

    [[nodiscard]] double passed() const;
    [[nodiscard]] bool late() const;
    [[nodiscard]] bool canAnswer() const { return !menu_.answerKey().empty() || menu_.answerPress(); }
    [[nodiscard]] double when(const Point& p) const;
    [[nodiscard]] bool oneIcon() const { return oneIcon_; }

    GameProcess& game_;
    Menu& menu_;
    Pads& pads_;
    Log log_;
    std::string wakeKey_;
    bool alone_ = false; // only one pad on the bus at a time
    bool stale_ = true;  // Xbox icons with the DualSense active, the next press would be no change
    double begin_, end_, enough_;
    int tests_ = 0;
    std::unique_ptr<Traps> traps_;
    std::vector<Way> ways_;                                // what moves the menu
    std::vector<std::pair<std::string, std::string>> kin_; // other kinds of input that change the icons

private:
    class Sample;
    void places();
    void hunt();
    void explore(const Points& group);
    void higher();
    std::vector<Points> sooner(const Point& p);
    std::vector<Points> nearby(const Points& points);
    Points births(const Points& points);
    struct Ask { Address function = 0; int times = 0; Points ends; bool reads = false; };
    std::vector<Ask> answerers();
    std::optional<Address> target(Address call, const Traps::Registers* registers);
    bool isBurnt(const Point& p);
    std::string names(const Points& points);
    [[nodiscard]] std::size_t close(bool mustLast = true);
    Bytes firstBytes(const Addresses& places) const;

    // What the pad does on this screen, to compare with.
    struct Stirred { Grid what; std::string go, back; bool exact = false; };
    Stirred stir(std::string go, std::string back, double wait = .25);
    std::vector<bool> moved();
    std::array<Picture, 2> both(const std::array<Picture, 2>* before = nullptr);
    void home(const Picture& before, const std::pair<std::string, std::string>* pressed = nullptr);
    bool same(const Picture& before, const Grid& on, double part = .3);
    Picture lean(const std::string& kind);
    Wrong wrong(const Points& points);

    std::filesystem::path trying_, burntFile_;
    std::set<std::pair<std::string, int>> burnt_; // places a game went down with
    std::unique_ptr<Code> code_;
    std::unique_ptr<GameView> view_;
    std::unique_ptr<ValueRules> rules_;
    Caves caves_;
    Points points_, usable_;
    std::unordered_map<Address, std::pair<double, int>> ranks_; // who came first in each reading
    std::unordered_map<Address, double> order_;
    std::unordered_set<Address> sound_; // places that ran in a thread that feeds the sound
    std::vector<WorkingPlace> chain_;
    std::set<Points> tried_;
    std::set<Point> asked_;
    std::set<std::pair<std::uint64_t, std::uint64_t>> banned_;
    bool oneIcon_ = false;
    Grid noise_;
    bool astray_ = false;           // the cursor cannot be put back here
    double fade_ = .7, slow_ = 0;   // how long is waited for a picture; the longest it took so far
};

template <class F> void Search::during(const std::vector<CodeChange>& code, F action) {
    try { put(code); action(); } // writing can fail half way: the first places have to go back too
    catch (...) { try { back(code); } catch (const std::exception&) {} throw; }
    back(code);
}

template <class F> auto Search::patient(F f) {
    struct Long { Press& quick; Press was; explicit Long(Press& q) : quick(q), was(q) { quick = kLongPress; } ~Long() { quick = was; } Long(const Long&) = delete; Long& operator=(const Long&) = delete; } hold(menu_.quick);
    return f();
}

} // namespace asb::icons

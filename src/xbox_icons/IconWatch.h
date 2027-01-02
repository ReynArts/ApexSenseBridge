#pragma once

#include "Menu.h"
#include "Search.h"
#include "Toast.h"

#include <atomic>

namespace asb::icons {

// ---- which programs

// Why this program is left alone, or nothing. Only names of files are looked at: a game with an anti-cheat is never touched, not even opened for reading.
[[nodiscard]] std::optional<std::string> refused(const std::filesystem::path& exe);

// The line of games.json for this program, by the Steam number of its folder, else by the name of the folder or the program; null for anything else.
[[nodiscard]] const Json& gameOf(const Json& games, const std::filesystem::path& exe);

// How many menus without an answer are looked at before this game is given up. 0: it is never searched by itself, only with F9.
[[nodiscard]] int menusToTry(const Json& games, const std::filesystem::path& exe);

// Says yes once when the key has been held for a second: short presses belong to the game (quick load and the like).
class HeldKey {
public:
    bool held(bool down, double now);

private:
    std::optional<double> since_;
    bool said_ = false;
};

// A key with Ctrl, Shift and Alt, as the player has chosen it.
struct KeyCombination {
    int key = 0; // VK_...
    bool ctrl = true, shift = true, alt = false;
    std::string name; // as the player reads it
};

// settings.json, written by the app: {"language": "ru", "search": {"key": 120, "ctrl": true, "shift": true, "alt": false, "name": "Ctrl + Shift + F9"}, "original": {...}}
struct WatchSettings {
    std::string language = windowsLanguage(); // of the cards
    KeyCombination search{VK_F9, true, true, false, "Ctrl + Shift + F9"}, original{VK_F10, true, true, false, "Ctrl + Shift + F10"};
    bool held = true; // F9 and F10 alone, held for a second, do the same: only as long as nobody has chosen keys
};
[[nodiscard]] WatchSettings watchSettings(const Json& file);

// The key together with its modifiers, or (held) the key alone for a second: says yes once for each press.
class Command {
public:
    bool given(bool key, bool modifiers, double now, bool held = true);

private:
    HeldKey held_;
    bool down_ = false, chord_ = false;
};

// ---- answers

// What a search has found, as known.json holds it: without the places whose icons only stay what they were, when there are others.
[[nodiscard]] Json::Array answerOf(const std::vector<Found>& found);

// The answer for the next launch, by the name of the program. Every other entry stays as it is.
void keepAnswer(const std::filesystem::path& file, const std::filesystem::path& exe, const Json::Array& places);

// The places of an answer after the game was closed with one of them in. fell: it ended with an error, soon after that place was put in. Such a place is taken out at once, one with which effects were
// felt at the second time in a row: a game also goes down for reasons of its own.
[[nodiscard]] Json::Array afterTheEnd(const Json::Array& places, const std::string& where, bool fell);

// An answer with which nobody has felt a trigger effect yet, while the game is played. Triggers pulled for a while and no effect? Then the original code takes a turn. None either: there is
// nothing to feel in this scene. Effects now: the place gets a second chance right away, in the same scene; without effects again it switches them off, and the next one is tried. The first
// place with real effects is the answer.
class Tryout {
public:
    Tryout(Json::Array places, double seconds, Log log) : places_(std::move(places)), seconds_(seconds), log_(std::move(log)) {}
    virtual ~Tryout() = default;
    void begin() { use(0); }
    bool step(); // often; true: nothing more to find out
    [[nodiscard]] std::string where() const { return places_[at_]["where"].text(); } // the place it is about now
    [[nodiscard]] bool done() const { return done_; }

protected: // the game and the bridge; tests put in made-up ones
    [[nodiscard]] const Json::Array& places() const { return places_; }
    virtual void put(std::optional<std::size_t> place) = 0; // this place in, or the original code; then the game has to think again which pad is there
    [[nodiscard]] virtual std::uint64_t effects() const = 0; // how many real ones the game has sent
    [[nodiscard]] virtual std::string felt() const = 0;      // the last one, for the log
    [[nodiscard]] virtual bool squeezed() const = 0;
    [[nodiscard]] virtual double now() const = 0;
    virtual void keep() = 0;                                 // places() for the next launch

private:
    void use(std::optional<std::size_t> place);

    Json::Array places_;
    double seconds_;
    Log log_;
    std::size_t at_ = 0;
    int turns_ = 0;
    bool on_ = false, doubt_ = false, done_ = false;
    double last_ = 0, pulled_ = 0;
    std::uint64_t before_ = 0;
};

// ---- one search

struct MenuSearch {
    bool quiet = false;      // only when the player has opened the settings, and it ends at the first touch of the player
    bool focus = true;       // false: a test window in the background
    double settle = .25;     // see Menu
    std::size_t group = 40;  // places in one test
    std::function<bool()> twoPads; // quiet: brings the virtual Xbox pad as soon as there is a screen to search in. Empty: it only has to be plugged in
};

enum class SearchEnd { Done = 0, Failed = 1, Touched = 3, NoMenu = 4, Closed = 5 }; // the codes of IconFinder search. NoMenu: no settings are open, or the game is gone. Closed: the search by itself has closed the menu, so it ended

// The search in the menu that is open now. The working places come into `found` and into places.json of the folder, every line of the log also into log.txt there.
SearchEnd searchMenu(const Running& game, HWND window, const MenuSearch& how, const std::filesystem::path& folder, const std::atomic<bool>& stop, const Log& log, std::vector<Found>& found);

// ---- all the time

struct WatchOptions {
    std::filesystem::path folder;  // known.json, quiet.json, settings.json, run_<exe>/ (log.txt, places.json, trying.json, burnt.json), and games.json: which games are searched by themselves
    bool focus = true;             // false: a test window in the background
    std::function<bool()> twoPads; // before a search, when the virtual Xbox pad is needed; false = the controller sleeps
    std::function<void()> onePad;  // the game was closed, the Xbox pad may leave. Both may be empty: then the pads are there already
    std::function<void(const Notice&)> notify; // what the player should know about a search (Toast); may be empty
};

class Play;

// Xbox icons with working triggers, for as long as it runs:
// - A game in known.json gets its icons at the start. An answer nobody has felt effects with yet is watched during the play (Tryout).
// - A game of games.json is searched by itself, while nobody touches anything and the settings are open.
// - Any other game: open a menu with button prompts, press Ctrl + Shift + F9 and leave the pad alone for a minute.
// Ctrl + Shift + F10 in the game: original icons until it is closed. Other keys: WatchSettings, read again as soon as they change.
class IconWatch {
public:
    IconWatch(WatchOptions options, Log log);
    virtual ~IconWatch();
    IconWatch(const IconWatch&) = delete;
    IconWatch& operator=(const IconWatch&) = delete;

    void run(const std::atomic<bool>& stop); // until stop is true; then everything that was only on trial is undone

protected: // the world around it; tests put in a made-up one
    virtual const std::vector<Running>& processes() { return list_.update(); }
    [[nodiscard]] virtual DWORD front() const;
    [[nodiscard]] virtual bool shown(const Running& game) const;  // has a window
    [[nodiscard]] virtual bool isGame(const Running& game) const; // fills a whole monitor and listens to game pads
    [[nodiscard]] virtual std::uint64_t heartbeat() const;        // of the bridge, 0 = it is not there
    [[nodiscard]] virtual double idle() const;                    // seconds without a touch of pad, mouse and keyboard
    virtual SearchEnd search(const Running& game, bool quiet, std::vector<Found>& found);

private:
    struct Program {
        Running running;
        std::string name, key;      // as it is, and as known.json has it
        bool met = false, left = false, pads = false; // looked at; has an answer, but is left alone; has needed the two pads
        std::optional<std::optional<std::string>> refusal; // asked only once, and only for a game
        std::unique_ptr<Play> play; // of a known game
        std::optional<Turn> turn;   // searched by itself
        bool original = false; // the player wanted the icons of the game itself back
        double shownAt = 0, guestAt = 0; // its window, and the Xbox pad that only comes to be seen: see guestWasThere()
        bool guestLeft = false;
        std::shared_ptr<void> process; // of a game with an answer in: how did it end?
    };

    void round();
    void readKnown();
    void readSettings();
    [[nodiscard]] bool answered(const Program& p) const;
    const std::optional<std::string>& refusal(Program& p);
    void meet(Program& p);
    void tryQuietly(Program& p);
    void play(Program& p);
    bool guestWasThere(Program& p);
    void closed(Program& p);
    void keys();
    bool twoPads(Program& p);
    void onePad(const std::string& why);
    SearchEnd tune(Program& p, bool quiet);
    SearchEnd look(Program& p, bool quiet); // the same, without a word at the end
    void tell(const Program& p, Notice::Kind kind, Notice::Why why = Notice::Why::Nothing);

    WatchOptions options_;
    Log log_;
    KeysAndMouse keys_;
    Hands hands_{keys_};
    ProcessList list_;
    Json known_{Json::Object{}}, games_;
    std::filesystem::file_time_type read_{}, unreadable_{}, chosen_{};
    WatchSettings settings_;
    std::set<std::string> skipped_; // said already
    std::map<DWORD, Program> programs_;
    const std::atomic<bool>* stop_ = nullptr;
    Command search_, undo_;
    bool told_ = false; // the player knows of the search that runs now
    std::uint64_t beat_ = 0;
    int silent_ = 0;                // rounds without a sign of the bridge
    bool two_ = false, asleep_ = false;
    double askAgain_ = 0;
};

} // namespace asb::icons

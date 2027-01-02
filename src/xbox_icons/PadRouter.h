#pragma once

#include "GameProcess.h"

#include <atomic>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <thread>

namespace asb::icons {

using Log = std::function<void(const std::string&)>; // the same as in Answers.h

void sleepExactly(double seconds); // Sleep() counts in steps of 16 ms, the presses of Menu::pace() are as short as 35

// ---- the pads

// XInput bits of the buttons the search presses.
namespace button { inline constexpr std::uint32_t up = 1, down = 2, left = 4, right = 8, leftStick = 0x40, rightStick = 0x80, leftShoulder = 0x100; }

struct PadInput {
    std::uint32_t buttons = 0;
    std::int16_t lx = 0, ly = 0, rx = 0, ry = 0;
    std::uint8_t lt = 0, rt = 0;
    bool operator==(const PadInput&) const = default;
};

const PadInput& inputOf(std::string_view kind); // "rstick", "r3", "dpad" ...: the kinds of known.json; throws for a name it does not know

struct Plugged { bool dualSense = false, xbox = false; };

// The two virtual pads as the search uses them. Tests put in made-up ones.
class Pads {
public:
    virtual ~Pads() = default;
    virtual void side(Pad side) = 0;
    virtual void extra(const PadInput& input) = 0;     // stays pressed until the next call; {} = nothing
    virtual void plug(bool dualSense, bool xbox) = 0;  // which of the two are on the bus
    [[nodiscard]] virtual Plugged plugged() const = 0; // and which of them the bridge reports there
    virtual void nudge(Pad side, std::string_view kind, double hold = .08, double rest = .06); // makes `side` the pad that spoke last
    virtual void onlyDualSense(); // the game listens to the DualSense, and so to the real controller
};

// The shared memory of the pad router in the bridge (dualsense/PadRouterControl.h there).
struct PadRouterControl {
    std::uint32_t magic;
    std::uint32_t side;        // in: 0 = Xbox pad, 1 = DualSense
    std::uint32_t passthrough; // in: 1 = the real controller drives the active pad
    std::uint32_t buttons;     // in: XInput button bits added on the active pad
    std::int16_t lx, ly, rx, ry;
    std::uint8_t lt, rt;
    std::uint8_t unplug;       // in: bit 0 = take the DualSense off the bus, bit 1 = the Xbox pad
    std::uint8_t reserved[5];
    std::uint64_t heartbeat;
    std::uint64_t triggerReports;
    std::uint64_t activeReports;
    std::uint8_t effects[22];  // out: last right and left trigger blocks
    std::uint8_t pulled[2];    // out: how far the left and right triggers are pulled now
    std::uint32_t xboxReady;
    std::uint32_t dualSenseReady;
    std::uint64_t userTick;    // out: GetTickCount64 when the real controller was last moved or pressed
};
static_assert(offsetof(PadRouterControl, unplug) == 26 && offsetof(PadRouterControl, heartbeat) == 32 && offsetof(PadRouterControl, effects) == 56);
static_assert(offsetof(PadRouterControl, xboxReady) == 80 && offsetof(PadRouterControl, userTick) == 88);

class PadRouter : public Pads {
public:
    struct Counters { std::uint64_t heartbeat = 0, triggerReports = 0, activeEffects = 0; };
    struct Effects { Bytes right, left; }; // 11 bytes each

    PadRouter(); // the environment variable PAD_ROUTER names another block: that keeps test runs apart
    ~PadRouter() override;
    PadRouter(const PadRouter&) = delete;
    PadRouter& operator=(const PadRouter&) = delete;

    [[nodiscard]] bool ready() const;
    void side(Pad side) override;
    void extra(const PadInput& input) override;
    void plug(bool dualSense, bool xbox) override;
    [[nodiscard]] Plugged plugged() const override;
    void passthrough(bool on); // the real controller drives the active pad
    [[nodiscard]] Counters counters() const;
    [[nodiscard]] Effects effects() const;
    [[nodiscard]] std::pair<int, int> pulled() const; // left and right trigger, 0 to 255: pulled by the player or by extra()
    [[nodiscard]] std::uint64_t lastTouch() const;    // of the real controller, as GetTickCount64 counts

private:
    HANDLE mapping_ = nullptr;
    volatile PadRouterControl* control_ = nullptr;
};

// ---- keyboard and mouse

// Every key and every move of the mouse the search makes goes through here, so that Quiet can tell them from the player's. Tests put in a made-up one.
class KeysAndMouse {
public:
    virtual ~KeysAndMouse() = default;
    void key(int vk, bool up) { if (listener) listener(vk); sendKey(vk, up); }
    void move(int dx) { if (listener) listener(0); sendMove(dx); }
    [[nodiscard]] virtual std::set<int> down() const; // without the buttons of a pad, which are keys for Windows too
    [[nodiscard]] virtual POINT spot() const;
    std::function<void(int vk)> listener; // 0 = the mouse

protected:
    virtual void sendKey(int vk, bool up);
    virtual void sendMove(int dx);
};

// The keys that bring the icons of the keyboard; a game that only now and then asks which pad is there asks again after one.
inline const std::vector<std::string> kWakeKeys{"F13", "left shift", "the mouse"};
void pressWakeKey(const std::string& name, KeysAndMouse& keys);
void pressWakeKey(const std::string& name);

// ---- the search without the player: it only runs while pad, mouse and keyboard are untouched and ends at the first touch

struct Touched : std::runtime_error { Touched() : std::runtime_error("the player is back") {} };

double upSeconds(); // since the start of Windows, the clock of PadRouter::lastTouch()

// When mouse and keyboard were last touched; look() several times a second. Not by GetLastInputInfo: it also counts a virtual Xbox pad, and a game that keeps putting
// the mouse in the middle (Phantom Blade Zero).
class Hands {
public:
    explicit Hands(const KeysAndMouse& keys) : keys_(keys), was_(keys.spot()) {}
    void look(bool own = false); // own: what the search itself has moved
    [[nodiscard]] double idle(const PadRouter& pads) const; // seconds without a touch of pad, mouse and keyboard
    double last = upSeconds();

private:
    const KeysAndMouse& keys_;
    POINT was_;
};

// The pads for such a search. A touch gives the game back within a few hundredths of a second, the search itself notices at its next press: that throws Touched.
// What it cleans up afterwards goes through.
class Quiet : public PadRouter {
public:
    explicit Quiet(KeysAndMouse& keys);
    ~Quiet() override { stop(); }
    void stop();
    void own(int vk = VK_LBUTTON, double hold = 0); // this key is pressed by the search. hold: a click of ours, and the game moves the mouse itself after it
    [[nodiscard]] bool touched() const { return touched_; }
    [[nodiscard]] std::string why() const { return touched_ ? why_ : std::string(); }

    void nudge(Pad side, std::string_view kind, double hold = .08, double rest = .06) override { go(); PadRouter::nudge(side, kind, hold, rest); }
    void extra(const PadInput& input) override { if (input != PadInput{}) go(); PadRouter::extra(input); }
    void plug(bool dualSense, bool xbox) override { if (!dualSense) go(); PadRouter::plug(dualSense, xbox); }
    void onlyDualSense() override { if (touched_) PadRouter::plug(true, false); else PadRouter::onlyDualSense(); }

private:
    void go() const { if (touched_) throw Touched(); }
    void watch(POINT was);

    KeysAndMouse& keys_;
    const std::uint64_t born_ = GetTickCount64();
    std::mutex lock_; // mine_ and free_: the search writes, the watching thread reads
    std::set<int> mine_{VK_LBUTTON};
    double free_ = 0; // until then a move of the mouse is ours
    std::string why_; // written once, before touched_
    std::atomic<bool> touched_ = false, over_ = false;
    std::thread thread_;
};

// When to search in one game. `limit` menus without an answer, over all launches, are the end for this version of it: quiet.json, the same file for both tools.
class Turn {
public:
    enum class End { Touched, NoMenu, Nothing, Other, Closed }; // Closed: a key of the search closes the settings of this game. Never again by itself, or the player could not use them
    Turn(const std::wstring& name, std::uintmax_t size, std::filesystem::path file, int limit = 12);
    bool due(double now, double still); // still: seconds without a touch
    void done(double now, End how);

private:
    [[nodiscard]] std::map<std::string, std::int64_t> count() const;

    std::string key_;
    std::filesystem::path file_;
    int limit_;
    std::optional<double> next_;
    double born_ = 0;
};

// ---- the virtual Xbox pad as the first player

// Many games listen to one player: the pad in the first XInput slot (Eriksholm, Unreal Engine 5). While the real controller is awake it holds that slot, hidden from the
// game, and the virtual Xbox pad gets the next one. Whatever that pad says is not heard, and the icons seem to follow nothing. So the game's own XInput functions are told
// to take one slot for the other. This stays until the game ends: it is harmless, and a pad that disappears again could open a "controller disconnected" window.
bool hearXboxPad(GameProcess& game, HWND window, Pads& pads, const Log& log); // true: two slots have changed places
// Both slots as they are, while no pad is on the bus. Some games keep a record for the slot in which a pad came and make another one only for one more pad: with the slots exchanged they ask where it no
// longer is, and never hear it again (A Plague Tale: Requiem, 2027-01-02, with the real controller awake).
void ownSlots(GameProcess& game, Pads& pads, const Log& log);

void arrive(Pads& pads, double notice = 1); // the Xbox pad comes back to the DualSense (it is away after some searches)
std::optional<int> xboxSlot(Pads& pads);    // of the virtual Xbox pad. The real controller is hidden from this program too

struct SlotTrade { std::vector<CodeChange> changes; int functions = 0; };
SlotTrade slotTrade(GameProcess& game, int slot); // this slot and slot 0 change places for the game; 0 takes that back. The added code is written, the jumps are not yet

} // namespace asb::icons

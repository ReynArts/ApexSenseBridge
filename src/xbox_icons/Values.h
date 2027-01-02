#pragma once

#include "Disassembler.h"
#include "GameProcess.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <compare>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace asb::icons {

// The rules that need no running game.

inline constexpr std::array<const char*, 16> RegisterNames{"rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi", "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15"};
inline constexpr int NoRegister = 16;
int familyOf(x86_reg reg); // eax, ax, al, ah -> 0 ...; NoRegister for anything that is none of the sixteen

// One register at one place that tells the pads apart.
struct Point {
    Address at = 0;
    int reg = 0;
    int width = 8;
    std::uint64_t from = 0; // with the DualSense
    std::uint64_t to = 0;   // with the Xbox pad
    bool always = false;    // the place runs all the time, not only when the pad changes

    [[nodiscard]] std::uint64_t biggest() const { return std::max(from, to); }
    auto operator<=>(const Point&) const = default;
};
using Points = std::vector<Point>;

// The code of a game as the rules see it. GameCode is the real one.
class CodeView {
public:
    struct Part {
        Address begin = 0;
        Address end = 0;
        std::span<const std::uint8_t> bytes;
        Address module = 0;
    };

    virtual ~CodeView() = default;
    [[nodiscard]] virtual std::optional<Range> region(Address at) const = 0; // the function around it; nothing: a small one Windows has no record of
    [[nodiscard]] virtual std::optional<Part> inside(Address at) const = 0;  // the part of the code it lies in
    [[nodiscard]] virtual std::span<const std::uint8_t> bytes(Address at, std::size_t size) const = 0; // fewer at the end of a part, none outside
    [[nodiscard]] virtual bool whole(Address start) const = 0;               // does a whole function start there, not a later piece of one?
    [[nodiscard]] virtual bool sound(Address at) = 0;                        // is it the start of an instruction?
    [[nodiscard]] virtual const std::unordered_set<Address>& heads() const = 0; // the starts of the blocks
    [[nodiscard]] virtual std::span<const Address> switches(Address jump) const = 0; // where a jump through a table can go; empty: not known
};

enum class Kind : std::uint8_t { Plain, Call, Ret, Jump, Branch, Pop }; // Ret: int3 and ud2 as well
enum class Verb : std::uint8_t { Other, Mov, Movzx, MovOther, Lea, Add, Sub, Imul, Shl, Shift, Lock, Ret }; // only what the rules ask for; MovOther: everything else that starts with mov; Shift: the other shifts

struct Operand {
    std::uint8_t type = 0; // X86_OP_REG, X86_OP_IMM, X86_OP_MEM
    std::uint8_t size = 0;
    std::uint8_t reg = NoRegister, base = NoRegister, index = NoRegister;
    bool indexed = false;
    int scale = 1;
    std::int64_t value = 0; // a number, or the distance in [base + index * scale + distance]
};

struct Step {
    Address at = 0;
    Address next = 0;
    std::optional<Address> to;             // where a call or a jump goes, when that is written in the code
    std::uint16_t read = 0, written = 0;   // bit n = register n
    Kind kind = Kind::Plain;
    Verb verb = Verb::Other;
    std::uint8_t count = 0;                // of its operands
    std::uint32_t first = 0;
};

// One function, in the order of the addresses.
class Body {
public:
    [[nodiscard]] const std::vector<Step>& steps() const { return steps_; }
    [[nodiscard]] const Step* find(Address at) const;
    [[nodiscard]] std::span<const Operand> operands(const Step& step) const { return {operands_.data() + step.first, step.count}; }

private:
    friend class ValueRules;
    std::vector<Step> steps_;
    std::vector<Operand> operands_;
};

// What does the game do with a value? Place: it leads to a place in memory, and a wrong one ends the game. Table: a small number that picks from a table. PadKind: compared, calculated with,
// stored, handed on or given back, like the type of a pad.
enum class Use { PadKind, Table, Place };

using Fits = std::function<Bytes(Address)>; // Caves::fits: the bytes a jump at a place would cover

// What groups() has to know about this search.
struct Findings {
    std::map<Point, Use> uses;
    std::unordered_map<Address, double> order; // when a place ran after a change of the pad, the first one 0
    std::function<bool(const Point&)> burnt;   // a game went down with it; empty: none did
    std::size_t room = 0;                      // how many added pieces still find room near the code
    bool oneIcon = false;                      // there is only one icon on this screen
    bool alone = false;                        // only one pad on the bus at a time
};

struct Groups {
    std::vector<Points> tests; // none although there are points: no room for added code
    std::vector<Points> pairs; // the points of each pair of values, the most frequent pair first
    std::size_t later = 0;     // points that may be numbers of the devices
};

class ValueRules {
public:
    // mapped: can the game read this address?
    ValueRules(CodeView& code, std::function<bool(Address)> mapped) : code_(code), mapped_(std::move(mapped)) {}

    const Body& body(Address start, Address end); // stays valid as long as the rules
    bool alive(Address at, int reg);              // does the function itself put this value to use?
    std::optional<Range> leaf(Address at) const;  // a small function that Windows has no record of
    bool tiny(const Point& p);                    // a value of one byte?
    bool number(const Point& p, bool alone);      // perhaps the number of a device?
    Use use(const Point& p);
    Groups groups(const Points& points, const Findings& known, const Fits& fits, std::size_t least = 40);
    [[nodiscard]] Address functionOf(Address at) const; // its start, or the place itself when there is no record

private:
    CodeView& code_;
    std::function<bool(Address)> mapped_;
    Disassembler disassembler_;
    std::unordered_map<Address, Body> bodies_;
};

// The points in groups that can be exchanged together: what lies under the jump of another place gets a turn of its own.
std::vector<Points> layers(Points part, const Fits& fits);
// A test with several pairs of values that changes the icons, but not into the right ones: one pair may be right while another one spoils it (A Plague Tale: Requiem: the kind of the pad 0x2->0x6
// shared its test with the number of a picture, and without the picture there were no icons at all). So half of the pairs, then the other half. Nothing for a single pair.
std::vector<Points> halves(const Points& group);
std::string values(const Points& points); // "0x3->0x1, 0x5->0x9 and 2 more"

enum class Wrong { Nothing, Icons, Stick }; // Icons: they come back with another kind of input; Stick: the stick or the buttons no longer move the menu

// Places that bring the Xbox icons.
struct WorkingPlace {
    Points points;
    double icons = 0;          // how much of the icons is Xbox with the DualSense active
    double share = 0;          // how many of the other registers follow
    std::optional<bool> hears; // does the menu still answer to the pad? Nothing: not known
    std::optional<bool> anew;  // does it also work the other way round? false: the icons only stay what they were
    Wrong wrong = Wrong::Nothing;
    std::string where;
    std::string kind;          // the press that changes the pad
    int asked = 0;             // the end of a function: how many places ask it
    std::vector<std::pair<Address, int>> after; // places and registers that follow
};

// canAnswer: this screen can show that the game hears a key or the pad. oneIcon: there is only one icon on it.
bool heard(const WorkingPlace& q, bool canAnswer);
bool good(const WorkingPlace& q, bool canAnswer);
bool thing(const WorkingPlace& q, bool oneIcon);
bool lasting(const WorkingPlace& q, bool oneIcon);
// Good, and not where the whole game takes the pad for another one; less strict when the search takes long. mustLast: also after the next launch.
bool close(const WorkingPlace& q, bool canAnswer, bool oneIcon, double seconds, double enough, bool mustLast = true);

using Rank = std::tuple<bool, bool, bool, bool, bool, bool, double, double>;
// The smallest first. leads: how many of the other working places follow this one.
Rank rank(const WorkingPlace& q, bool thing, bool lasting, int leads);

using Trial = std::function<double(const Points&)>; // how much of the icons is Xbox with these points; below 0: the game no longer hears the pad
using Deadline = std::chrono::steady_clock::time_point;

// One place that does it alone, else the fewest that do it together (single: only the former). The points are known to work. No more than `most` tests for the latter. Empty: nothing.
Points fewest(const Points& points, const Trial& trial, Deadline end, bool single = false, int most = 1000);
// Halving down to one place, or empty. least: the smallest part that was seen to work.
Points narrow(Points points, bool sure, Points& least, const Trial& trial, Deadline end);
// A few places that only do it together.
Points handful(const Points& points, const Trial& trial);
// One place that makes the game deaf for the DualSense: a number of the device, a loop over the devices ...
Point deafener(Points group, const Trial& trial);

} // namespace asb::icons

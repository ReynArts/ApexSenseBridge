#pragma once

#include "Disassembler.h"
#include "GameProcess.h"

#include <set>
#include <unordered_map>
#include <unordered_set>

namespace asb::icons {

// Where the code comes from: a running game, or (in the tests) files laid out as in memory.
struct CodeSource {
    struct Loaded { Module module; std::wstring path; };
    std::function<Bytes(Address, std::size_t)> read; // empty when one byte of it cannot be read
    std::function<std::vector<Range>(const Module&)> ownCode;
    std::vector<Loaded> modules; // the exe first
    std::wstring program;        // path of the exe

    static CodeSource of(GameProcess& game);
};

// The game's own machine code, read once from the running game and decoded where needed.
class Code {
public:
    // One instruction, as much of it as it takes to follow the code.
    struct Step {
        enum class Kind : std::uint8_t { Other, Move, Lea, Compare, Call, Jump, Branch, End, Halt }; // Move: mov, movsxd. Branch: every other j... End: ret, int3, ud2
        Address address = 0;
        std::int64_t number = 0;          // the last operand when it is a number: where a jump or a call goes, what cmp compares with
        std::int64_t away = 0;            // [base + index * scale + away]
        x86_reg into = X86_REG_INVALID;   // the first operand when it is a register
        x86_reg base = X86_REG_INVALID;
        x86_reg index = X86_REG_INVALID;
        std::uint8_t scale = 0;
        std::uint8_t size = 0;
        Kind kind = Kind::Other;
        bool numbered = false;            // number is there
        bool memory = false;              // an operand lies in memory
        bool loads = false;               // any kind of mov from memory into a general register: behind it the register may hold something new

        [[nodiscard]] Address end() const { return address + size; }
    };
    struct Part { Address begin = 0; Address end = 0; Bytes bytes; Address module = 0; };
    struct TwoWays { Address at = 0; std::uint8_t size = 0; Address target = 0; Address next = 0; };
    struct Switch { Address at = 0; std::vector<Address> targets; };

    explicit Code(GameProcess& game) : Code(CodeSource::of(game)) {}
    explicit Code(CodeSource source);

    [[nodiscard]] const std::vector<Part>& parts() const { return parts_; }
    [[nodiscard]] const std::vector<Range>& functions() const { return functions_; } // every piece Windows knows about, sorted
    [[nodiscard]] const std::vector<Address>& whole() const { return whole_; }       // starts of whole functions, sorted: a breakpoint is safe there
    [[nodiscard]] const std::unordered_set<Address>& data() const { return data_; }  // jump tables between the code

    [[nodiscard]] const Part* inside(Address a) const;
    [[nodiscard]] std::span<const std::uint8_t> bytes(Address a, std::size_t size) const; // fewer at the end of a part, none outside
    [[nodiscard]] std::optional<Range> region(Address a) const;                           // the function around a

    // Functions that were running already: their return addresses lay on the stacks.
    [[nodiscard]] std::set<Address> callers(std::span<const Address> places);
    // Is a the start of an instruction? Judged by reading its function from the start: a wrong guess (the end of a jump table) would put a breakpoint into the middle
    // of an instruction and crash the game.
    [[nodiscard]] bool sound(Address a);
    // The instruction at a, nullptr when there is none. Stays where it is as long as this object lives.
    [[nodiscard]] const Step* at(Address a);
    // The instructions from a up to the next branch or the next known block.
    [[nodiscard]] std::vector<Step> block(Address a, std::size_t most = 400);

    // Follows the code from the given places: block heads, two-way branches, switches.
    void walk(std::span<const Address> begin);
    [[nodiscard]] const std::unordered_set<Address>& heads() const { return heads_; }
    [[nodiscard]] const std::vector<TwoWays>& jumps() const { return jumps_; }
    [[nodiscard]] const std::vector<Switch>& switches() const { return switches_; }

private:
    struct Known { Step step; bool line = false; }; // line: reached by reading its function from the start
    void addModule(const Module& module);
    void findData(const Part& part);
    [[nodiscard]] std::uint32_t number(Address at) const;
    [[nodiscard]] Bytes loose(Address at, std::size_t size) const;
    void decode(Address a, std::size_t size, bool line);
    [[nodiscard]] std::vector<Address> table(std::span<const Step* const> path);

    CodeSource source_;
    Disassembler disassembler_;
    std::vector<Part> parts_;
    std::vector<Range> functions_;
    std::vector<Address> whole_;
    std::unordered_set<Address> data_;
    std::unordered_map<Address, Known> steps_;
    std::unordered_set<Address> done_; // functions that were read from the start
    std::unordered_set<Address> heads_;
    std::vector<TwoWays> jumps_;
    std::vector<Switch> switches_;
};

} // namespace asb::icons

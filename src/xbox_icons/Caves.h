#pragma once

#include "Disassembler.h"
#include "GameProcess.h"

#include <map>
#include <optional>
#include <unordered_set>

namespace asb::icons {

// The parts that need no game.
Bytes exchangeCode(const Exchange& exchange, bool bothWays = false);
// The instructions that a jump of 5 bytes at `at` covers, or nothing when they cannot be moved. heads: places that other code jumps to.
std::optional<std::vector<Instruction>> coveredByJump(const Disassembler& disassembler, Address at, std::span<const std::uint8_t> code, const std::unordered_set<Address>& heads = {});
// The same instructions for another address, with the way back behind them.
Bytes movedCode(std::span<const Instruction> instructions, Address to);

// A jump at the start of a block leads to a small piece of added code: it turns one register value into another one (the DualSense number into the Xbox number),
// runs the instructions the jump covers and goes back. Any other value passes untouched.
//
// The room for these pieces lies within reach of the game's code: memory of our own near it, or, when the game has filled everything around its code, the unused
// bytes between its functions and the list that was only needed to load it. Memory of our own stays until the game ends: a thread may still be in there.
class Caves {
public:
    explicit Caves(GameProcess& game, std::size_t size = 1 << 22) : game_(game), size_(size) {}

    // The bytes a jump at `at` would cover, empty when they cannot be moved.
    Bytes fits(Address at, const std::unordered_set<Address>& heads = {});
    // The added pieces are written, the jumps are not yet. Places that cannot be moved are left out.
    std::vector<CodeChange> build(const std::map<Address, std::vector<Exchange>>& places, const std::unordered_set<Address>& heads = {}, bool bothWays = false);

    // For a search, which builds new pieces for every test.
    void fresh();                                                 // the pieces of the last test are out of use, so their room may be taken again
    std::size_t left(Address around);                             // how many pieces still find room
    bool end(Address at, const std::unordered_set<Address>& heads = {}); // does the jump there lie on the end of a function and the filling behind it?

private:
    struct Gap { std::size_t size; Address at; auto operator<=>(const Gap&) const = default; };
    void reserve(Address around);
    void findFillings(Address around);
    std::vector<Gap> relocationList(const Module& module) const;
    std::optional<Address> room(Address around, std::size_t size);

    GameProcess& game_;
    Disassembler disassembler_;
    std::size_t size_;
    Address own_ = 0; // memory of our own
    std::size_t used_ = 0;
    std::optional<std::vector<Gap>> free_; // the other kind of room
    std::vector<Gap> all_;                 // and all there was of it
    std::map<Address, std::optional<std::vector<Instruction>>> covered_;
};

} // namespace asb::icons

#pragma once

#include "GameCode.h"

#include <array>
#include <atomic>

namespace asb::icons {

// Which of these places run? One-shot breakpoints: each place costs one stop per round, then runs at full speed. The game takes them away itself (TrapHandler.asm), no
// debugger is needed: a stop costs microseconds and only the thread that ran into it, and the game lives on when this tool dies.
// As long as this object lives the code of the game is writable and the handler sits in the game.
class Traps {
public:
    using Registers = std::array<std::uint64_t, 16>; // rax rcx rdx rbx rsp rbp rsi rdi r8 .. r15, the numbers of Exchange::reg

    // What was seen at each place, in the order of the places.
    struct Shots {
        std::size_t times = 1;
        std::vector<Registers> registers; // `times` for each place, only the first count[place] of them are filled
        std::vector<int> count;           // how often it ran, up to `times`
        std::vector<std::int64_t> first;  // time stamp of the first run, 0 = did not run: who came first?

        [[nodiscard]] bool ran(std::size_t place, std::size_t time = 0) const { return count[place] > static_cast<int>(time); }
        [[nodiscard]] const Registers& at(std::size_t place, std::size_t time = 0) const { return registers[place * times + time]; }
    };
    // An error of the game: access 0 = reading, 1 = writing, 8 = running; stack: the top two values, only after an access violation.
    struct Error { std::uint64_t code, place, access, address, time, thread, rsp, rax, rcx; std::array<std::uint64_t, 2> stack; };

    Traps(GameProcess& game, const Code& code); // throws when the handler could not be put into the game
    ~Traps();
    Traps(const Traps&) = delete;
    Traps& operator=(const Traps&) = delete;

    // When did each place run first (time stamp, -1 = not at all) while action() was done and until hardly anything new turns up? Seconds: at least, at most.
    // places: sorted, original: the first byte of each. deep: also collect what looks like a return address on the stacks, for stack().
    std::vector<std::int64_t> run(std::span<const Address> places, std::span<const std::uint8_t> original, const std::function<void()>& action = {}, double least = .15, double most = 3., bool deep = false);
    // The registers of up to `times` runs of each place from now on.
    Shots shot(std::span<const Address> places, std::span<const std::uint8_t> original, const std::function<void()>& action = {}, double least = .12, double most = 1.2, std::size_t times = 1);

    // True while action() is called: breakpoints are set, frames are long, a press of the pad has to be a long one.
    [[nodiscard]] bool busy() const { return busy_; }
    [[nodiscard]] std::vector<Address> stack() const; // sorted
    // What went wrong inside the game since the handler is in, oldest first (the last 256), also when the game is gone.
    [[nodiscard]] std::vector<Error> errors() const;
    // Why did the game end? In words, for the log.
    [[nodiscard]] std::string ending() const;

private:
    struct Data { std::uint64_t n, places, original, when, hits, deep, low, high, found, room, list, add, remove, handle, registers, errors; }; // blob_data of TrapHandler.asm
    struct Writable { Address at; std::size_t size; DWORD old; };

    bool open(const Code& code);
    void close();
    void lock();
    bool call(const std::uint8_t* what) const;
    [[nodiscard]] Address field(std::size_t offset) const;
    bool get(Address from, void* to, std::size_t size) const;
    std::uint64_t set(std::span<const Address> places, std::span<const std::uint8_t> original, bool deep) const;
    std::int64_t clear(std::span<const Address> places, std::span<const std::uint8_t> original, std::span<std::int64_t> when) const;
    [[nodiscard]] std::int64_t hits() const;
    void sample(std::span<const Address> places, Shots& shots, std::vector<std::uint64_t>& all, const std::atomic<bool>& stop) const;
    std::vector<std::int64_t> watch(std::span<const Address> places, std::span<const std::uint8_t> original, const std::function<void()>& action, double least, double most, bool deep, Shots* shots);

    GameProcess& game_;
    HANDLE process_;
    std::size_t most_;      // places at a time
    Data data_{};           // as it was put into the game
    Address code_ = 0;      // the handler
    Address tables_ = 0;
    Address registers_ = 0;
    HANDLE section_ = nullptr;
    std::uint64_t* errors_ = nullptr; // shared with the game: can still be read when the game is gone
    std::vector<Writable> writable_;
    std::atomic<bool> busy_ = false;
};

} // namespace asb::icons

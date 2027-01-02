#pragma once

#include "Common.h"

#include <windows.h>

#include <filesystem>
#include <optional>

namespace asb::icons {

struct Module {
    Address base = 0;
    std::uint32_t size = 0;
    std::wstring name;
    bool system = false; // belongs to Windows
};

struct Range {
    Address begin = 0;
    Address end = 0;
};

// Old and new bytes of one place in the code.
struct CodeChange {
    Address address = 0;
    Bytes before;
    Bytes after;
};

// A running game: its memory, its modules, its window.
class GameProcess {
public:
    explicit GameProcess(DWORD pid); // throws std::runtime_error when it cannot be opened
    ~GameProcess();
    GameProcess(const GameProcess&) = delete;
    GameProcess& operator=(const GameProcess&) = delete;

    [[nodiscard]] DWORD pid() const { return pid_; }
    [[nodiscard]] HANDLE handle() const { return handle_; }
    [[nodiscard]] bool running() const;
    [[nodiscard]] bool inFront() const;
    [[nodiscard]] bool alive(HWND window) const; // asked directly: IsHungAppWindow still says yes when the game has just come back from a long frame

    [[nodiscard]] Bytes read(Address at, std::size_t size) const; // empty when one byte of it cannot be read
    bool write(Address at, std::span<const std::uint8_t> bytes) const;

    [[nodiscard]] const std::vector<Module>& modules(bool again = false);
    [[nodiscard]] const Module* moduleOf(Address at);
    [[nodiscard]] std::string where(Address at); // "game.exe+0x12"
    [[nodiscard]] bool mapped(Address at) const { return at >= 0x10000 && at < Address{1} << 47 && !read(at, 1).empty(); }
    // The stacks of the threads that feed the sound: way back into the sound libraries of Windows lie on them. Not the thread of the window: it may have started the sound once.
    [[nodiscard]] std::vector<Range> soundStacks(HWND window);
    // The game's own code in a module. Code that writes itself belongs to a copy protection: then only the part with the most functions counts.
    [[nodiscard]] std::vector<Range> ownCode(const Module& module);

    // All places at once, while every thread of the game stands still and none of them stands inside the bytes. Throws when that does not work out.
    void change(std::span<const CodeChange> changes, bool undo = false) const;

private:
    DWORD pid_ = 0;
    HANDLE handle_ = nullptr;
    std::vector<Module> modules_;
};

struct Running {
    DWORD pid = 0;
    std::filesystem::path path;
};

std::pair<DWORD, HWND> windowOf(const std::wstring& exe, DWORD pid = 0); // the biggest window of a running game; pid 0 = whichever has this name

// Every process that may be looked at. Only those that were not there the last time are opened.
class ProcessList {
public:
    const std::vector<Running>& update();

private:
    std::vector<Running> all_;
};

} // namespace asb::icons

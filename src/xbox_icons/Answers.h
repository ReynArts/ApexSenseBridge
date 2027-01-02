#pragma once

#include "Caves.h"
#include "Json.h"

#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>

namespace asb::icons {

// One place of an answer, counted from the start of its module.
struct SavedPlace {
    std::wstring module;
    std::uint32_t offset = 0;
    Bytes before;                    // the code that has to be there
    Bytes after;                     // either: other bytes in its place
    std::vector<Exchange> exchanges; // or: register values that are exchanged there
};

// What is known about a game: its entry in known.json, written by the search.
struct KnownGame {
    std::uintmax_t size = 0; // of the program file: another one = the game was updated
    std::vector<SavedPlace> places;
    std::string wakeKey; // a game that asks for the pad only after a key of the keyboard
};

std::vector<SavedPlace> savedPlaces(const Json& saved); // what one answer holds under "saved"; both throw when it has another form
KnownGame knownGame(const Json& entry);

// The places of an answer in this run of the game. Nothing: the code is not unpacked yet, or it is another version.
struct Located {
    std::vector<CodeChange> changes;
    std::map<Address, std::vector<Exchange>> exchanges;
};
std::optional<Located> locate(GameProcess& game, const std::vector<SavedPlace>& places);

using Log = std::function<void(const std::string&)>;

// One launch of a known game. step() is called some three times a second.
class Launch {
public:
    Launch(DWORD pid, std::filesystem::path path, const KnownGame& known, Log log) : pid_(pid), path_(std::move(path)), known_(known), log_(std::move(log)) {}

    void step();
    [[nodiscard]] bool switched() const { return !changes_.empty(); }
    [[nodiscard]] bool over() const { return over_; }
    void undo(); // the original icons, and nothing more happens in this launch

private:
    void start();
    void end(const std::string& why);

    DWORD pid_;
    std::filesystem::path path_;
    KnownGame known_;
    Log log_;
    std::unique_ptr<GameProcess> game_;
    std::unique_ptr<Caves> caves_;
    std::vector<CodeChange> changes_;
    std::chrono::steady_clock::time_point born_ = std::chrono::steady_clock::now(), next_{};
    int errors_ = 0;
    bool over_ = false;
};

} // namespace asb::icons

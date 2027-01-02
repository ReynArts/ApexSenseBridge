#include "Answers.h"

#include "PadRouter.h"

#include <algorithm>
#include <charconv>

namespace asb::icons {
namespace {

std::wstring wide(const std::string& text) {
    std::wstring out(static_cast<std::size_t>(MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), static_cast<int>(out.size())); return out;
}

std::string nameOf(const std::filesystem::path& exe) { const auto name = exe.filename().u8string(); return {name.begin(), name.end()}; } // string() throws for a letter that the code page does not have

std::uint32_t hexNumber(std::string_view text) {
    if (text.starts_with("0x")) text.remove_prefix(2);
    std::uint32_t value = 0;
    if (text.empty() || std::from_chars(text.data(), text.data() + text.size(), value, 16).ptr != text.data() + text.size()) throw std::runtime_error("known games: no number: " + std::string(text));
    return value;
}

Bytes hexBytes(std::string_view text) {
    Bytes out;
    if (text.size() % 2) throw std::runtime_error("known games: half a byte");
    for (std::size_t i = 0; i < text.size(); i += 2) out.push_back(static_cast<std::uint8_t>(hexNumber(text.substr(i, 2))));
    return out;
}

} // namespace

std::vector<SavedPlace> savedPlaces(const Json& saved) {
    std::vector<SavedPlace> out;
    for (const Json& p : saved.array()) {
        const auto& v = p.array();
        if (v.size() != 4) throw std::runtime_error("known games: a place has another form");
        SavedPlace place{wide(v[0].text()), hexNumber(v[1].text()), hexBytes(v[2].text()), {}, {}};
        for (const Json& e : v[3].array()) {
            const auto& n = e.array();
            if (n.size() != 4) throw std::runtime_error("known games: an exchange has another form");
            place.exchanges.push_back({static_cast<int>(n[0].number()), static_cast<int>(n[1].number()), static_cast<std::uint32_t>(n[2].number()), static_cast<std::uint32_t>(n[3].number())});
        }
        out.push_back(std::move(place));
    }
    return out;
}

KnownGame knownGame(const Json& entry) {
    KnownGame game; game.size = static_cast<std::uintmax_t>(entry["size"].number());
    if (const auto& ways = entry["exchange"].array(); !ways.empty()) { game.wakeKey = ways[0]["key"].text(); game.places = savedPlaces(ways[0]["saved"]); return game; } // the first one is the best one
    for (const Json& p : entry["change"].array()) {
        const auto& v = p.array();
        if (v.size() != 4) throw std::runtime_error("known games: a place has another form");
        game.places.push_back({wide(v[0].text()), hexNumber(v[1].text()), hexBytes(v[2].text()), hexBytes(v[3].text()), {}});
    }
    return game;
}

std::optional<Located> locate(GameProcess& game, const std::vector<SavedPlace>& places) {
    const auto& modules = game.modules(true); Located out;
    for (const SavedPlace& p : places) {
        const auto m = std::ranges::find(modules, p.module, &Module::name);
        if (m == modules.end() || game.read(m->base + p.offset, p.before.size()) != p.before) return std::nullopt;
        if (p.exchanges.empty()) out.changes.push_back({m->base + p.offset, p.before, p.after});
        else out.exchanges.emplace(m->base + p.offset, p.exchanges);
    }
    return out;
}

void Launch::end(const std::string& why) { log_(nameOf(path_) + ": " + why); over_ = true; }

void Launch::step() {
    using namespace std::chrono_literals;
    const auto now = std::chrono::steady_clock::now();
    if (over_ || switched() || now < next_) return;
    next_ = now + 300ms;
    try { start(); }
    catch (const std::exception& e) { // the game is closing, or too busy: never the end for the other games
        next_ = now + 5s; log_(nameOf(path_) + ": " + e.what());
        if (++errors_ >= 5) end("given up after 5 errors");
    }
}

void Launch::start() {
    using namespace std::chrono_literals;
    if (std::filesystem::file_size(path_) != known_.size) return end("another program with this name, or the game was updated: left alone");
    if (!game_) game_ = std::make_unique<GameProcess>(pid_);
    auto there = locate(*game_, known_.places);
    if (!there) {
        if (std::chrono::steady_clock::now() - born_ > 60s) end("other code than expected: left alone, search again");
        return;
    }
    std::vector<CodeChange> changes = std::move(there->changes);
    if (const auto& exchanges = there->exchanges; !exchanges.empty()) {
        if (!caves_) caves_ = std::make_unique<Caves>(*game_, 1 << 16);
        changes = caves_->build(exchanges);
        if (changes.size() != exchanges.size()) return end("a place cannot be changed");
    }
    game_->change(changes); changes_ = std::move(changes);
    if (!known_.wakeKey.empty() && game_->inFront()) pressWakeKey(known_.wakeKey);
    log_(nameOf(path_) + ": icons switched to Xbox, " + std::to_string(changes_.size()) + " place(s)");
}

void Launch::undo() {
    if (!switched() || !game_->running()) return;
    game_->change(changes_, true); changes_.clear(); over_ = true;
}

} // namespace asb::icons

#include "IconWatch.h"

#include "Replug.h"
#include "Words.h"

#include <array>
#include <format>
#include <fstream>
#include <iterator>

namespace asb::icons {
namespace {

std::string utf8(const std::filesystem::path& p) { const auto text = p.u8string(); return {text.begin(), text.end()}; }
std::wstring lower(std::wstring text) { CharLowerBuffW(text.data(), static_cast<DWORD>(text.size())); return text; }

std::string textOf(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) throw std::runtime_error(utf8(file.filename()) + " cannot be read");
    return {std::istreambuf_iterator<char>(in), {}};
}

bool fits(std::wstring_view name, std::wstring_view pattern) { // * = any letters
    const auto star = pattern.find(L'*');
    if (star == std::wstring_view::npos) return name == pattern;
    if (!name.starts_with(pattern.substr(0, star))) return false;
    for (name.remove_prefix(star);; name.remove_prefix(1)) { if (fits(name, pattern.substr(star + 1))) return true; if (name.empty()) return false; }
}

// Only a to z and the digits: a title and the name of a folder differ in the rest.
std::string plain(std::string_view text) {
    std::string out;
    for (const char c : text) { if (c >= 'A' && c <= 'Z') out += static_cast<char>(c + 32); else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) out += c; }
    return out;
}

// "name"  "value" in a file of Steam.
std::string valueOf(const std::string& text, const std::string& name) {
    const std::string key = '"' + name + '"';
    for (auto at = text.find(key); at != std::string::npos; at = text.find(key, at + 1)) {
        const auto behind = at + key.size(), from = text.find_first_not_of(" \t\r\n", behind);
        if (from == std::string::npos || from == behind || text[from] != '"') continue;
        if (const auto end = text.find('"', from + 1); end != std::string::npos) return text.substr(from + 1, end - from - 1);
    }
    return {};
}

// Does an Unreal game have its Xbox icons by its own settings file already?
bool iconsByFile(const std::filesystem::path& exe) {
    const std::filesystem::path kind = exe.parent_path(), binaries = kind.parent_path(); const std::wstring name = lower(kind.filename().wstring()); wchar_t local[MAX_PATH]; const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
    if ((name != L"win64" && name != L"wingdk") || lower(binaries.filename().wstring()) != L"binaries" || !length || length >= MAX_PATH) return false;
    for (const wchar_t* const platform : {L"Windows", L"WindowsNoEditor", L"WinGDK"}) {
        const auto folder = std::filesystem::path(local) / binaries.parent_path().filename() / L"Saved" / L"Config" / platform; std::error_code none;
        if (!std::filesystem::is_directory(folder, none)) continue;
        return std::filesystem::exists(folder / L"Game.ini", none) && textOf(folder / L"Game.ini").find("bEnableAutomaticGamepadTypeDetection=False") != std::string::npos;
    }
    return false;
}

// Can this entry be put into a game? The places of the first tool ("store") cannot, they need the two pads at every launch.
bool usable(const Json& entry) { return !entry["exchange"].array().empty() || !entry["change"].array().empty(); }

} // namespace

// ---- which programs

std::optional<std::string> refused(const std::filesystem::path& exe) {
    static const std::set<std::wstring> programs{L"chrome.exe", L"msedge.exe", L"firefox.exe", L"explorer.exe", L"discord.exe", L"claude.exe", L"code.exe", L"steam.exe", L"steamwebhelper.exe", L"python.exe", L"pythonw.exe", L"windowsterminal.exe", L"telegram.exe"};
    static const std::set<std::wstring> never{L"cs2.exe", L"dota2.exe", L"deadlock.exe", L"project8.exe", L"tslgame.exe", L"r5apex.exe", L"valorant-win64-shipping.exe", L"fortniteclient-win64-shipping.exe", L"bf2042.exe"};
    static const std::array antiCheat{L"*easyanticheat*", L"*eac*.dll", L"*battleye*", L"*beservice*", L"vgk*", L"*punkbuster*", L"*equ8*", L"*nprotect*", L"*xigncode*", L"*anticheat*"};
    const std::wstring name = lower(exe.filename().wstring());
    if (name.empty() || programs.contains(name)) return "not a game";
    if (never.contains(name)) return "an online game with an anti-cheat";
    std::filesystem::path top = exe.parent_path(), so; // the folder of the whole game in Steam, the program may lie deep inside
    for (auto part = exe.begin(); part != exe.end(); ++part) { so /= *part; if (const auto next = std::next(part); lower(part->wstring()) == L"common" && next != exe.end()) { top = so / *next; break; } }
    std::vector<std::filesystem::path> level{top};
    for (int depth = 0; depth < 4; ++depth) {
        std::vector<std::filesystem::path> deeper;
        for (const auto& folder : level) {
            std::error_code none;
            for (std::filesystem::directory_iterator it(folder, std::filesystem::directory_options::skip_permission_denied, none), end; !none && it != end; it.increment(none)) {
                const std::wstring file = lower(it->path().filename().wstring()); std::error_code unknown;
                if (std::ranges::any_of(antiCheat, [&](const wchar_t* pattern) { return fits(file, pattern); })) return "an anti-cheat: " + utf8(it->path().filename());
                if (it->is_directory(unknown)) deeper.push_back(it->path());
            }
        }
        level = std::move(deeper);
    }
    return std::nullopt;
}

const Json& gameOf(const Json& games, const std::filesystem::path& exe) {
    static const Json none; const auto& all = games.array(); std::vector<std::filesystem::path> parts(exe.begin(), exe.end()); std::vector<std::string> names;
    if (exe.has_root_directory()) parts.erase(parts.begin() + exe.has_root_name()); // "C:" and "\" are two parts here
    if (parts.size() < 2) return none;
    const auto last = parts.end() - 1, common = std::find_if(parts.begin(), last - 1, [](const auto& p) { return lower(p.wstring()) == L"common"; });
    for (auto p = parts.begin() + 1; p != last; ++p) names.push_back(plain(utf8(*p)));
    if (common != last - 1) {
        names = {plain(utf8(*(common + 1)))}; std::filesystem::path steam = exe.root_path(); std::error_code bad;
        for (auto p = parts.begin() + 1; p < common; ++p) steam /= *p;
        for (std::filesystem::directory_iterator it(steam, bad), end; !bad && it != end; it.increment(bad)) {
            if (!fits(lower(it->path().filename().wstring()), L"appmanifest_*.acf")) continue;
            const std::string text = textOf(it->path()), folder = valueOf(text, "installdir"), number = valueOf(text, "appid");
            if (folder.empty() || lower(wide(folder)) != lower((common + 1)->wstring())) continue;
            const auto hit = std::ranges::find_if(all, [&](const Json& q) { return std::to_string(static_cast<std::int64_t>(q["steam"].number())) == number; });
            if (hit != all.end()) return *hit;
        }
    }
    names.push_back(plain(utf8(exe.stem())));
    const auto hit = std::ranges::find_if(all, [&](const Json& q) { // a demo has a number of its own
        const std::string& title = q["title"].text(); const std::string small = plain(title), tail = title.size() > 4 ? plain(title.substr(title.size() - 4)) : "";
        return std::ranges::find(names, small) != names.end() || std::ranges::find(names, tail == "demo" ? small : small + "demo") != names.end();
    });
    return hit == all.end() ? none : *hit;
}

int menusToTry(const Json& games, const std::filesystem::path& exe) {
    const std::wstring name = lower(exe.filename().wstring()); // programs beside the game are not the game
    if (name.starts_with(L"crs-")) return 0;
    for (const wchar_t* const helper : {L"crash", L"cefsub", L"webhelper", L"prereq", L"redist", L"uploader", L"installer", L"setup"}) if (name.find(helper) != std::wstring::npos) return 0;
    const std::string& way = gameOf(games, exe)["way"].text();
    if (way == "unreal" && iconsByFile(exe)) return 2; // the icons may be Xbox already, then no search finds anything
    return way == "f9" || way == "unreal" || way == "option" ? 12 : 0;
}

bool HeldKey::held(bool down, double now) {
    if (!down) { since_.reset(); said_ = false; return false; }
    if (!since_) since_ = now;
    if (said_ || now - *since_ < 1) return false;
    return said_ = true;
}

WatchSettings watchSettings(const Json& file) {
    WatchSettings out; if (const std::string& l = file["language"].text(); !l.empty()) out.language = l;
    for (const auto& [name, to] : {std::pair{"search", &out.search}, {"original", &out.original}}) {
        const Json& q = file[name]; const int key = static_cast<int>(q["key"].number()); if (key < 1 || key > 254) continue;
        *to = {key, q["ctrl"].boolean(), q["shift"].boolean(), q["alt"].boolean(), q["name"].text()}; out.held = false;
    }
    return out;
}

bool Command::given(bool key, bool modifiers, double now, bool held) {
    const bool was = std::exchange(down_, key), fresh = key && !was;
    if (!key) chord_ = false; else if (fresh && modifiers) return chord_ = true;
    return held_.held(held && key && !chord_ && !modifiers, now);
}

// ---- answers

Json::Array answerOf(const std::vector<Found>& found) {
    Json::Array all = Json::parse(toJson(found)).array(), good;
    for (Json& q : all) for (const char* const key : {"icons", "share"}) { const double value = q[key].number(); q.set(key, Json{value}); } // 1.0 and not 1
    std::ranges::copy_if(all, std::back_inserter(good), [](const Json& q) { return q["anew"].isNull() || q["anew"].boolean(); });
    return good.empty() ? all : good;
}

static void writeKnown(const std::filesystem::path& file, const Json& known);

void keepAnswer(const std::filesystem::path& file, const std::filesystem::path& exe, const Json::Array& places) {
    Json known{Json::Object{}}, entry{Json::Object{}}; SYSTEMTIME today; GetLocalTime(&today); const std::string& kind = places.at(0)["kind"].text();
    if (std::filesystem::exists(file)) known = Json::parse(textOf(file));
    entry.set("size", Json{static_cast<std::int64_t>(std::filesystem::file_size(exe))}); entry.set("found", Json{std::format("{:04}-{:02}-{:02}", today.wYear, today.wMonth, today.wDay)});
    entry.set("change", Json{Json::Array{}}); entry.set("store", Json{Json::Array{}}); entry.set("kind", Json{kind.empty() ? std::string("rstick") : kind}); entry.set("text", places[0]["where"]); entry.set("exchange", Json{places});
    known.set(utf8(lower(exe.filename().wstring())), std::move(entry)); writeKnown(file, known);
}

void writeKnown(const std::filesystem::path& file, const Json& known) {
    const std::filesystem::path fresh = file.wstring() + L".tmp";
    std::ofstream out(fresh); out << known.dump(); out.close();
    if (!out) throw std::runtime_error("known.json cannot be written");
    for (int i = 0;; ++i) { // somebody reads the old one just now: a virus scanner, a backup
        std::error_code error; std::filesystem::rename(fresh, file, error);
        if (!error) return;
        if (i == 20) throw std::runtime_error("known.json cannot be replaced: " + error.message());
        Sleep(100);
    }
}

Json::Array afterTheEnd(const Json::Array& places, const std::string& where, bool fell) {
    Json::Array out = places; const auto it = std::ranges::find_if(out, [&](const Json& q) { return q["where"].text() == where; });
    if (it == out.end()) return out;
    const double times = fell ? (*it)["fell"].number() + 1 : 0;
    if (fell && times >= ((*it)["triggers"].boolean() ? 2 : 1)) out.erase(it);
    else if (fell || !(*it)["fell"].isNull()) it->set("fell", Json{static_cast<std::int64_t>(times)});
    return out;
}

// ---- effects

void Tryout::use(std::optional<std::size_t> place) {
    on_ = false; put(place); on_ = place.has_value(); last_ = now(); pulled_ = 0; before_ = effects();
    log_(place ? std::format("place {} of {}: {}", *place + 1, places_.size(), places_[*place]["where"].text()) : "original code");
}

bool Tryout::step() {
    const double t = now(); const bool real = effects() > before_; pulled_ += std::min(t - last_, .5) * squeezed(); last_ = t;
    if (done_) return true;
    if (on_ && real) {
        log_("the game sends real effects: " + felt()); std::rotate(places_.begin(), places_.begin() + static_cast<std::ptrdiff_t>(at_), places_.begin() + static_cast<std::ptrdiff_t>(at_) + 1); at_ = 0;
        places_[0].set("triggers", Json{true}); keep(); done_ = true; log_("kept for the next launch");
    } else if (!on_ && real) { doubt_ = true; log_("effects with the original code"); use(at_); }
    else if (on_ && doubt_ && pulled_ > seconds_) { places_[at_].set("triggers", Json{false}); doubt_ = false; at_ = (at_ + 1) % places_.size(); log_("this place switches the effects off"); use(at_); }
    // With a single place there is nothing to choose from, and where nothing else follows the place the triggers do not either: no PlayStation icons in the middle of the game for nothing (Stellar Blade).
    else if (const Json& share = places_[at_]["share"]; pulled_ > seconds_ && places_.size() > 1 && (share.isNull() || share.number() >= .02)) {
        if (!on_) { seconds_ *= 1.5; ++turns_; }
        use(on_ ? std::nullopt : std::optional(at_));
        if (turns_ >= 5 && on_) { log_("no effects with the original code either, five times: nothing to compare with"); places_[0].set("quiet", Json{true}); keep(); done_ = true; }
    }
    return done_;
}

// ---- one search

namespace {

// The pads of a search that also ends when the watch is told to stop, in the same way as at a touch of the player: with the next press. What it cleans up afterwards goes through.
template <class Base> class Stoppable : public Base {
public:
    template <class... Args> explicit Stoppable(const std::atomic<bool>& stop, Args&... args) : Base(args...), stop_(stop) {}
    void nudge(Pad side, std::string_view kind, double hold = .08, double rest = .06) override { go(); Base::nudge(side, kind, hold, rest); }
    void extra(const PadInput& input) override { if (input != PadInput{}) go(); Base::extra(input); }
    void plug(bool dualSense, bool xbox) override { if (!dualSense) go(); Base::plug(dualSense, xbox); }
    void onlyDualSense() override { if (stop_) Base::plug(true, false); else Base::onlyDualSense(); }

private:
    void go() const { if (stop_) throw std::runtime_error("told to stop"); }
    const std::atomic<bool>& stop_;
};

} // namespace

SearchEnd searchMenu(const Running& running, HWND window, const MenuSearch& how, const std::filesystem::path& folder, const std::atomic<bool>& stop, const Log& tell, std::vector<Found>& found) {
    std::filesystem::create_directories(folder); std::ofstream file(folder / "log.txt", std::ios::app | std::ios::binary); SYSTEMTIME t; GetLocalTime(&t);
    const double begin = clockSeconds(); const Log log = [&](const std::string& text) { const std::string line = std::format("{:6.1f}  {}", clockSeconds() - begin, text); tell(line); file << line << '\n' << std::flush; };
    log(std::format("--- {:04}-{:02}-{:02} {:02}:{:02}:{:02} {}, the general search, native", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, utf8(running.path.filename()))); KeysAndMouse keys; SearchEnd end = SearchEnd::Done; GameProcess game(running.pid);
    if (how.focus && !game.inFront()) { keys.key(VK_MENU, false); SetForegroundWindow(window); keys.key(VK_MENU, true); sleepExactly(.6); } // before Quiet watches: the change of the window is no touch of the player
    std::unique_ptr<PadRouter> pads; if (how.quiet) pads = std::make_unique<Stoppable<Quiet>>(stop, keys); else pads = std::make_unique<Stoppable<PadRouter>>(stop);
    Menu menu(game, window, *pads, keys, log); menu.focus = how.focus; menu.settle = how.settle; menu.stay = how.quiet;
    if (!pads->ready()) { log("the pad router is not running"); return SearchEnd::Failed; }
    try {
        if (how.quiet) {
            pads->plug(true, false); menu.eye().grab(500); const Picture& p = menu.eye().grab(200); // the Xbox pad comes when there is a screen to search in
            const auto lines = words(p.pixels, p.width, p.height); bool open = settings(lines); log(std::format("{} readings of text here, {}", lines.size(), open ? "the settings are open" : "no screen of settings"));
            if (open && how.twoPads) open = how.twoPads();
            if (open) { pads->plug(true, true); sleepExactly(1.5); } else end = SearchEnd::NoMenu;
        }
        pads->passthrough(end == SearchEnd::NoMenu);
        if (end == SearchEnd::Done) {
            found = findIcons(game, menu, *pads, log, folder, 100, how.group); std::ofstream(folder / "places.json", std::ios::binary) << toJson(found);
            for (std::size_t i = 0; i < found.size(); ++i) log(std::format("PLACE {} {} share {:.0f}%", i, found[i].place.where, 100 * found[i].place.share));
        }
    } catch (const Touched&) { end = SearchEnd::Touched; log("TOUCHED: the player is back, " + dynamic_cast<Quiet&>(*pads).why()); }
    catch (const Closed& e) { end = SearchEnd::Closed; log(std::string("STOP: ") + e.what()); }
    catch (const Lost&) { end = SearchEnd::NoMenu; log("the game is not in front any more"); }
    catch (const std::exception& e) { end = SearchEnd::Failed; log(std::string("STOP: ") + e.what()); }
    if (const auto q = dynamic_cast<Quiet*>(pads.get())) q->stop();
    pads->extra({}); pads->side(Pad::DualSense); pads->passthrough(true); DWORD code = 0; GetExitCodeProcess(game.handle(), &code);
    log(std::format("end, game alive: {}{}", game.alive(window), game.running() ? "" : std::format(", it ended with code {:#x}", code))); return end;
}

// ---- one launch of a known game

namespace {

// Tryout with the real game and the real bridge.
class LiveTryout final : public Tryout {
public:
    LiveTryout(GameProcess& game, HWND window, bool focus, const Json& entry, std::filesystem::path known, std::filesystem::path exe, const Log& log)
        : Tryout(entry["exchange"].array(), 4, log), game_(game), caves_(game, 1 << 16), menu_(game, window, pads_, keys_, log), known_(std::move(known)), exe_(std::move(exe)), wakeKey_(entry["exchange"].array()[0]["key"].text()) {
        menu_.focus = focus;
        if (const std::string& kind = entry["exchange"].array()[0]["kind"].text(); !kind.empty()) menu_.kind = kind;
    }

    void off() { // the original code
        if (in_.empty()) return;
        if (game_.running()) game_.change(in_, true);
        in_.clear();
    }

protected:
    void put(std::optional<std::size_t> place) override {
        off();
        if (place) {
            auto& code = codes_[*place];
            if (code.empty()) {
                const auto there = locate(game_, savedPlaces(places()[*place]["saved"]));
                if (there) code = caves_.build(there->exchanges);
                if (!there || code.size() != there->exchanges.size()) { code.clear(); throw std::runtime_error("the game was updated: other code at this place"); }
            }
            in_ = code; game_.change(in_); // in this order: writing can fail half way
        }
        const struct Hold { // without the player's hands on the pad; they come back whatever happens
            PadRouter& pads;
            explicit Hold(PadRouter& p) : pads(p) { pads.passthrough(false); }
            ~Hold() { pads.extra({}); pads.side(Pad::DualSense); pads.passthrough(true); }
            Hold(const Hold&) = delete;
            Hold& operator=(const Hold&) = delete;
        } hold(pads_);
        if (wakeKey_.empty()) pads_.nudge(Pad::Xbox, menu_.kind); else menu_.wake(wakeKey_);
        sleepExactly(.3); pads_.nudge(Pad::DualSense, menu_.kind);
    }
    std::uint64_t effects() const override { return pads_.counters().activeEffects; }
    std::string felt() const override {
        const auto text = [](const Bytes& bytes) { std::string out; for (const auto b : bytes) out += std::format("{}{:02x}", out.empty() ? "" : " ", b); return out; }; const auto now = pads_.effects();
        return "right " + text(now.right) + ", left " + text(now.left);
    }
    bool squeezed() const override { const auto [left, right] = pads_.pulled(); return std::max(left, right) > 60; }
    double now() const override { return clockSeconds(); }
    void keep() override { keepAnswer(known_, exe_, places()); }

private:
    GameProcess& game_;
    PadRouter pads_;
    KeysAndMouse keys_;
    Caves caves_;
    Menu menu_; // only for its keys: a test window in the background gets them in another way
    std::filesystem::path known_, exe_;
    std::string wakeKey_;
    std::map<std::size_t, std::vector<CodeChange>> codes_;
    std::vector<CodeChange> in_; // in the game now
};

// Can the game be made to think again which pad is there? By the Xbox pad, or by a key. The bridge alone is not enough: it takes the Xbox pad off the bus between the searches, and then an answer
// has to be in before the game asks for the first time.
bool canThinkAgain(bool byKey) { try { const PadRouter pads; return pads.ready() && (byKey || pads.plugged().xbox); } catch (const std::exception&) { return false; } }

} // namespace

// An answer nobody has felt effects with yet is watched while the two pads are there; any other one is only put in (Launch).
class Play {
public:
    Play(const WatchOptions& options, const Running& running, std::string name, const Json& entry, const Log& log) : options_(options), running_(running), name_(std::move(name)), entry_(entry), log_(log) {}

    void step() { // three times a second
        if (launch_) { launch_->step(); return; }
        if (trial_ || over_ || clockSeconds() < next_) return;
        next_ = clockSeconds() + .3; careful([&] { start(); });
    }

    void listen() { // as often as the triggers need it
        if (!trial_ || over_ || trial_->done() || clockSeconds() < next_ || !game_->running() || (options_.focus && !game_->inFront())) return; // a key must not go to another window
        careful([&] { trial_->step(); });
    }

    [[nodiscard]] bool switched() const { return launch_ ? launch_->switched() : trial_ != nullptr; }
    [[nodiscard]] std::string where() const { return trial_ ? trial_->where() : entry_["exchange"].array().empty() ? std::string() : entry_["exchange"].array()[0]["where"].text(); } // the place that is in now
    double switchedAt = 0; // the watch sets it
    void undo() { if (launch_) launch_->undo(); else remove(); over_ = true; }
    void leave() { if (launch_) launch_->undo(); else remove(); } // the watch ends: the next one, with the next session of the bridge, would not know its own code again and could neither undo it nor search

private:
    void end(const std::string& why) { log_(name_ + ": " + why); over_ = true; }
    void remove() { if (trial_) trial_->off(); trial_.reset(); }

    template <class F> void careful(F f) {
        try { f(); }
        catch (const Lost&) {} // another window is in front
        catch (const std::exception& e) { // the game is closing, or too busy: never the end for the other games
            next_ = clockSeconds() + 5; log_(name_ + ": " + e.what());
            if (++errors_ < 5) return;
            end("given up after 5 errors");
            try { remove(); } catch (const std::exception& last) { log_(name_ + ": " + last.what()); }
        }
    }

    void start() {
        const auto& ways = entry_["exchange"].array();
        if (ways.empty() || ways[0]["triggers"].boolean() || ways[0]["quiet"].boolean() || !canThinkAgain(!ways[0]["key"].text().empty())) { launch_ = std::make_unique<Launch>(running_.pid, running_.path, knownGame(entry_), log_); launch_->step(); return; }
        if (std::filesystem::file_size(running_.path) != static_cast<std::uintmax_t>(entry_["size"].number())) return end("the game was updated: left alone, press F9 in a menu");
        const HWND window = windowOf(running_.path.filename().wstring(), running_.pid).second;
        if (!window) return;
        if (!game_) game_ = std::make_unique<GameProcess>(running_.pid);
        if (options_.focus && !game_->inFront()) return;
        if (!locate(*game_, savedPlaces(ways[0]["saved"]))) { if (clockSeconds() - born_ > 60) end("other code than expected: left alone, search again"); return; }
        trial_ = std::make_unique<LiveTryout>(*game_, window, options_.focus, entry_, options_.folder / "known.json", running_.path, [log = log_, name = name_](const std::string& text) { log(name + ": " + text); });
        try { trial_->begin(); } catch (const std::exception&) { remove(); throw; }
    }

    const WatchOptions& options_;
    Running running_;
    std::string name_;
    Json entry_;
    Log log_;
    std::unique_ptr<Launch> launch_;
    std::unique_ptr<GameProcess> game_;
    std::unique_ptr<LiveTryout> trial_; // after game_: it goes first
    double born_ = clockSeconds(), next_ = 0;
    int errors_ = 0;
    bool over_ = false;
};

// ---- all the time

namespace {

bool down(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }
bool modifiers(const KeyCombination& k) { return down(VK_CONTROL) == k.ctrl && down(VK_SHIFT) == k.shift && down(VK_MENU) == k.alt; }
bool together(const KeyCombination& k) { return down(k.key) && modifiers(k); }
bool anyModifier(const KeyCombination& k) { return (k.ctrl && down(VK_CONTROL)) || (k.shift && down(VK_SHIFT)) || (k.alt && down(VK_MENU)); }

} // namespace

IconWatch::IconWatch(WatchOptions options, Log log) : options_(std::move(options)), log_(std::move(log)) {}
IconWatch::~IconWatch() = default;

DWORD IconWatch::front() const { DWORD pid = 0; GetWindowThreadProcessId(GetForegroundWindow(), &pid); return pid; }
bool IconWatch::shown(const Running& game) const { return windowOf(game.path.filename().wstring(), game.pid).second != nullptr; }
std::uint64_t IconWatch::heartbeat() const { try { const PadRouter pads; return pads.ready() ? pads.counters().heartbeat : 0; } catch (const std::exception&) { return 0; } }
double IconWatch::idle() const { return hands_.idle(PadRouter()); }

bool IconWatch::isGame(const Running& running) const {
    if (!options_.focus) return true;
    const HWND window = windowOf(running.path.filename().wstring(), running.pid).second; RECT r{}; MONITORINFO monitor{sizeof monitor};
    if (!window || !GetWindowRect(window, &r) || !GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor)) return false;
    if (const RECT& all = monitor.rcMonitor; r.left > all.left || r.top > all.top || r.right < all.right || r.bottom < all.bottom) return false;
    GameProcess game(running.pid);
    return std::ranges::any_of(game.modules(), [](const Module& m) { const std::wstring name = lower(m.name); return std::ranges::any_of(std::array{L"xinput", L"gameinput", L"dinput", L"hid.dll", L"libscepad", L"windows.gaming.input"}, [&](const wchar_t* pads) { return name.starts_with(pads); }); });
}

SearchEnd IconWatch::search(const Running& game, bool quiet, std::vector<Found>& found) {
    const HWND window = windowOf(game.path.filename().wstring(), game.pid).second;
    if (!window) { log_("  the game has no window"); return SearchEnd::NoMenu; }
    return searchMenu(game, window, {quiet, options_.focus, .25, 40, [&] { Program& p = programs_.at(game.pid); const bool two = twoPads(p); if (two) tell(p, Notice::Kind::Searching); return two; }}, options_.folder / (L"run_" + game.path.stem().wstring()), *stop_, [&](const std::string& line) { log_("  " + line.substr(0, 260)); }, found);
}

void IconWatch::run(const std::atomic<bool>& stop) {
    const auto before = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2); // windows are compared with monitors: real pixels, whatever the program around it does
    stop_ = &stop;
    if (const auto list = options_.folder / "games.json"; std::filesystem::exists(list)) { try { games_ = Json::parse(textOf(list)); } catch (const std::exception& e) { log_(std::string("games.json: ") + e.what()); } }
    if (games_.array().empty()) log_("no games.json in the folder (it comes from xbox_icon_games.json beside the program): no game is searched by itself, only with Ctrl + Shift + F9");
    beat_ = heartbeat(); readSettings(); log_("ready: " + settings_.search.name + " in a menu with button prompts");
    while (!stop) {
        try { round(); } catch (const std::exception& e) { log_(std::string("error: ") + e.what()); }
        for (int i = 0; i < 10 && !stop; ++i) { // three times a second for the games, more often for the keys and the triggers
            sleepExactly(.03); bool turns = false;
            for (auto& [_, p] : programs_) { if (p.play) p.play->listen(); turns |= p.turn.has_value(); }
            if (turns) hands_.look();
            keys();
        }
    }
    for (auto& [_, p] : programs_) if (p.play) { try { p.play->leave(); } catch (const std::exception& e) { log_(p.name + ": " + e.what()); } }
    programs_.clear();
    if (two_) onePad("told to stop"); else log_("told to stop");
    SetThreadDpiAwarenessContext(before);
}

void IconWatch::readKnown() {
    const auto file = options_.folder / "known.json"; std::error_code none; const auto written = std::filesystem::last_write_time(file, none);
    if (none || written == read_) return;
    try { known_ = Json::parse(textOf(file)); read_ = written; } // a search has just kept an answer
    catch (const std::exception& e) { if (std::exchange(unreadable_, written) != written) log_(std::string("known.json: ") + e.what()); return; } // being written at the moment: the next round
    std::string names;
    for (const auto& [name, entry] : known_.object()) {
        if (usable(entry)) names += (names.empty() ? "" : ", ") + name;
        else if (skipped_.insert(name).second) log_(name + ": its answer is of the first tool (\"store\"), skipped");
    }
    log_("known games: " + names);
}

void IconWatch::readSettings() {
    const auto file = options_.folder / "settings.json"; std::error_code none; const auto written = std::filesystem::last_write_time(file, none);
    if (none || written == chosen_) return;
    try { settings_ = watchSettings(Json::parse(textOf(file))); chosen_ = written; log_("keys: " + settings_.search.name + ", original icons: " + settings_.original.name + "; language " + settings_.language); }
    catch (const std::exception&) {} // being written at the moment: the next round
}

bool IconWatch::answered(const Program& p) const {
    const Json& entry = known_[p.key]; std::error_code none;
    return usable(entry) && std::filesystem::file_size(p.running.path, none) == static_cast<std::uintmax_t>(entry["size"].number());
}

const std::optional<std::string>& IconWatch::refusal(Program& p) {
    if (!p.refusal) p.refusal = gameOf(games_, p.running.path)["way"].text() == "hands off" ? std::optional<std::string>("the list says hands off: an anti-cheat or an online game") : refused(p.running.path);
    return *p.refusal;
}

void IconWatch::round() {
    readKnown(); readSettings(); const auto& now = processes();
    std::erase_if(programs_, [&](auto& p) {
        if (std::ranges::find(now, p.first, &Running::pid) != now.end()) return false;
        try { closed(p.second); } catch (const std::exception& e) { log_(p.second.name + ": " + e.what()); }
        return true;
    });
    for (const Running& r : now) {
        if (r.path.empty()) continue;
        if (const auto [it, fresh] = programs_.try_emplace(r.pid); fresh) { it->second.running = r; it->second.name = utf8(r.path.filename()); it->second.key = utf8(lower(r.path.filename().wstring())); }
    }
    const auto beat = heartbeat(); silent_ = beat && beat != std::exchange(beat_, beat) ? 0 : silent_ + 1;
    if (two_ && std::ranges::none_of(programs_, [](const auto& p) { return p.second.pads; })) onePad("no game needs the virtual Xbox pad any more, it may leave");
    else if (two_ && silent_ >= 12) { askAgain_ = clockSeconds() + 5; onePad("the controller sleeps, the virtual Xbox pad may leave"); } // a few seconds without a sign
    for (auto& [_, p] : programs_) if (!p.met) { p.met = true; try { meet(p); } catch (const std::exception& e) { log_(p.name + ": " + e.what()); } }
    for (auto& [_, p] : programs_) if (p.turn) { try { tryQuietly(p); } catch (const std::exception& e) { log_(p.name + ": " + e.what()); p.turn.reset(); } }
    for (auto& [_, p] : programs_) play(p);
}

// It has just started: is it a game that is searched by itself?
void IconWatch::meet(Program& p) {
    const int menus = menusToTry(games_, p.running.path);
    if (!menus || answered(p)) return; // another size of the program = the game was updated: searched again
    if (const auto& why = refusal(p)) return log_(p.name + ": left alone, " + *why);
    p.turn.emplace(p.running.path.filename().wstring(), std::filesystem::file_size(p.running.path), options_.folder / "quiet.json", menus);
}

void IconWatch::tryQuietly(Program& p) {
    if (answered(p)) return p.turn.reset();
    if (silent_) { // no bridge yet: asked for early, while the game loads; never for a helper without a window (crs-handler.exe of Stellar Blade)
        if (options_.twoPads && !two_ && clockSeconds() >= askAgain_ && shown(p.running) && twoPads(p)) PadRouter().plug(true, false);
        return;
    }
    if ((options_.focus && front() != p.running.pid) || !p.turn->due(clockSeconds(), idle()) || !isGame(p.running)) return;
    SearchEnd end = SearchEnd::Failed;
    std::atomic<bool> asked = false; // the player asks for a search while this one runs: the first of the keys already ends it, and nobody would see the others
    {
        const std::jthread ear([&, k = settings_.search](const std::stop_token& over) { for (; !over.stop_requested() && !asked; Sleep(10)) asked = together(k); });
        try { end = tune(p, true); } catch (const std::exception& e) { log_(p.name + ": " + e.what()); }
        if (end == SearchEnd::Touched) for (const double t = clockSeconds(); !asked && clockSeconds() - t < 1.5 && anyModifier(settings_.search); Sleep(10)) {}
    }
    if (*stop_) return; // no fault of this menu
    hands_.look(true); // the search moves the mouse a little
    if (end == SearchEnd::Touched) hands_.last = upSeconds();
    readKnown();
    if (asked && end == SearchEnd::Touched) { tune(p, false); readKnown(); hands_.look(true); return; }
    p.turn->done(clockSeconds(), end == SearchEnd::Touched ? Turn::End::Touched : end == SearchEnd::NoMenu ? Turn::End::NoMenu : end == SearchEnd::Closed ? Turn::End::Closed : answered(p) ? Turn::End::Other : Turn::End::Nothing);
}

void IconWatch::play(Program& p) {
    if (!p.play) {
        const Json& entry = known_[p.key];
        if (p.left || !usable(entry)) return;
        if (const auto& why = refusal(p)) { p.left = true; log_(p.name + ": left alone, " + *why); return; }
        if (std::ranges::any_of(entry["exchange"].array(), [](const Json& q) { return q["guest"].boolean(); }) && !guestWasThere(p)) return;
        p.play = std::make_unique<Play>(options_, p.running, p.name, entry, log_);
        p.process = {OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, p.running.pid), [](void* h) { if (h) CloseHandle(h); }};
    }
    p.play->step();
    if (!p.play->switchedAt && p.play->switched()) p.play->switchedAt = clockSeconds();
}

// An answer from a game that looks at the pads that are plugged in was found while the Xbox pad came and went. It can be the number of that pad in a list of the game, and at the next launch, without any
// Xbox pad, there is no such number: A Plague Tale: Requiem ended itself at the first press. So the pad comes as a guest first. After the DualSense: it is the first one that plays.
bool IconWatch::guestWasThere(Program& p) {
    const double now = clockSeconds();
    if (p.guestLeft) return true;
    if (p.guestAt) {
        if (now < p.guestAt + 5) return false; // a game looks for new pads about once a second
        PadRouter().plug(true, false); p.guestLeft = true; p.pads = false; return true;
    }
    if (!p.shownAt && shown(p.running)) p.shownAt = now;
    if (!p.shownAt || now < p.shownAt + 6 || now < askAgain_ || !twoPads(p)) return false;
    try { PadRouter().plug(true, true); } catch (const std::exception&) { askAgain_ = now + 2; return false; } // the bridge starts just now
    p.guestAt = clockSeconds(); log_(p.name + ": the Xbox pad comes as a guest, before its answer"); return false;
}

// It has ended. With an error, and soon after the answer was put in? Then that answer must not wait for the next launch.
void IconWatch::closed(Program& p) {
    DWORD code = 0;
    if (!p.play || !p.play->switchedAt || !p.process || !GetExitCodeProcess(p.process.get(), &code)) return;
    readKnown(); const Json entry = known_[p.key]; const Json::Array& places = entry["exchange"].array(); const std::string where = p.play->where(); const double after = clockSeconds() - p.play->switchedAt;
    const bool fell = code && after < 300; const Json::Array left = afterTheEnd(places, where, fell);
    if (fell) log_(std::format("{}: ended with code {:#x}, {:.0f} s after the icons were switched{}", p.name, code, after, left.size() < places.size() ? ": this place is left out from now on" : ""));
    if (Json{left}.dump() == Json{places}.dump()) return;
    if (left.size() < places.size()) { // the next search takes them last, and never as an answer
        const auto folder = options_.folder / (L"run_" + p.running.path.stem().wstring()); std::filesystem::create_directories(folder); Json::Array gone;
        for (const Json& q : places) if (q["where"].text() == where) for (const SavedPlace& s : savedPlaces(q["saved"])) for (const Exchange& e : s.exchanges) gone.push_back(Json{Json::Array{Json{std::format("{}+{:#x}", utf8(s.module), s.offset)}, Json{static_cast<std::int64_t>(e.reg)}}});
        std::ofstream(folder / "trying.json", std::ios::binary) << Json{std::move(gone)}.dump(); std::ofstream(folder / "fallen.txt", std::ios::app | std::ios::binary) << where << '\n';
    }
    if (!left.empty()) return keepAnswer(options_.folder / "known.json", p.running.path, left);
    Json::Object others; for (const auto& [name, q] : known_.object()) if (name != p.key) others.emplace_back(name, q);
    writeKnown(options_.folder / "known.json", Json{std::move(others)});
}

void IconWatch::keys() {
    const double now = clockSeconds();
    const auto pressed = [&](Command& command, const KeyCombination& k) { return command.given(down(k.key), modifiers(k), now, settings_.held); };
    const bool back = pressed(undo_, settings_.original), begin = pressed(search_, settings_.search); DWORD pid = back || begin ? front() : 0;
    const auto tool = options_.folder / "icons.stop.key"; std::error_code none; // a tool of the tests holds F9: the number of the process
    if (std::filesystem::exists(tool, none)) { std::ifstream(tool) >> pid; std::filesystem::remove(tool, none); }
    const auto it = programs_.find(pid);
    if (!pid || it == programs_.end()) return;
    Program& p = it->second;
    try {
        // The answer that was switched off comes back first. A search of a minute for it is only wanted by who presses the keys while it is in.
        if (!back && p.original) { p.original = false; p.play.reset(); log_(p.name + ": its answer again"); tell(p, Notice::Kind::Found); }
        else if (!back) tune(p, false);
        else if (p.play && p.play->switched()) { p.play->undo(); p.original = true; log_(p.name + ": original icons until the game is closed"); tell(p, Notice::Kind::Original); }
    } catch (const std::exception& e) { log_(p.name + ": " + e.what()); }
}

bool IconWatch::twoPads(Program& p) {
    p.pads = true;
    if (two_ || !options_.twoPads) return true;
    if (!options_.twoPads()) { askAgain_ = clockSeconds() + 5; if (!std::exchange(asleep_, true)) log_("the virtual Xbox pad does not come: is the controller awake?"); return false; }
    two_ = true; asleep_ = false; silent_ = 0; log_("two pads for " + p.name); return true;
}

void IconWatch::onePad(const std::string& why) {
    two_ = false; log_(why);
    if (options_.onePad) options_.onePad();
}

// The search in the menu that is open now. quiet: by itself, and only while nobody touches anything.
SearchEnd IconWatch::tune(Program& p, bool quiet) {
    told_ = false; SearchEnd end = SearchEnd::Failed; std::exception_ptr error;
    try { end = look(p, quiet); } catch (...) { error = std::current_exception(); }
    if (told_) { // the card still says that the search is running
        using K = Notice::Kind; using W = Notice::Why;
        if (error || end == SearchEnd::Failed) tell(p, K::Failed, W::Error); else if (end == SearchEnd::NoMenu) tell(p, K::Failed, W::Gone); else if (end == SearchEnd::Touched) tell(p, K::Stopped);
    }
    if (error) std::rethrow_exception(error);
    return end;
}

// Its name in the list, else the one in the title of its window.
void IconWatch::tell(const Program& p, Notice::Kind kind, Notice::Why why) {
    if (!options_.notify) return;
    const HWND window = windowOf(p.running.path.filename().wstring(), p.running.pid).second; std::string name = gameOf(games_, p.running.path)["title"].text();
    if (wchar_t title[128]; name.empty() && window && GetWindowTextW(window, title, 128)) name = utf8(title);
    if (name.empty()) name = utf8(p.running.path.stem());
    told_ = kind == Notice::Kind::Searching; options_.notify({kind, std::move(name), window, why, settings_.language, settings_.search.name});
}

SearchEnd IconWatch::look(Program& p, bool quiet) {
    using K = Notice::Kind; using W = Notice::Why; const auto no = [&](W why) { if (!quiet || told_) tell(p, K::Failed, why); return SearchEnd::Failed; };
    if (const auto& why = refusal(p)) { log_(p.name + ": left alone, " + *why); return no(W::AntiCheat); }
    if (!quiet && !isGame(p.running)) { log_(p.name + ": left alone, no game in full screen"); return no(W::NoGame); }
    if (!quiet) tell(p, K::Searching);
    const bool started = silent_ && options_.twoPads && !two_;
    if (!quiet && !twoPads(p)) return no(W::Asleep);
    if (started) sleepExactly(3); // the game has to notice the new pads
    const auto was = heartbeat(); sleepExactly(.2);
    if (const auto is = heartbeat(); !is || is == was) { log_("the bridge with the two pads is not running"); return no(W::NoBridge); }
    if (p.play) { p.play->undo(); p.play.reset(); } // the next round puts the new answer in, or the old one again
    log_(p.name + (quiet ? ": search by itself" : ": search begins")); const double begin = clockSeconds(); std::vector<Found> found; const SearchEnd end = search(p.running, quiet, found);
    if (end == SearchEnd::Done) log_(std::format("{}: {} place(s) found in {:.0f} s", p.name, found.size(), clockSeconds() - begin));
    if (std::ifstream in(options_.folder / (L"run_" + p.running.path.stem().wstring()) / "fallen.txt", std::ios::binary); in) {
        std::set<std::string> fallen; for (std::string line; std::getline(in, line);) fallen.insert(line);
        if (std::erase_if(found, [&](const Found& f) { return fallen.contains(f.place.where); })) log_(p.name + ": the game went down with what was found");
    }
    if (end == SearchEnd::Done) p.guestLeft = true; // it has just been there
    if (!found.empty()) { keepAnswer(options_.folder / "known.json", p.running.path, answerOf(found)); readKnown(); }
    p.original = false;
    if (told_ && end == SearchEnd::Done) tell(p, found.empty() && !usable(known_[p.key]) ? K::NotFound : K::Found); // nothing new, but the answer from before goes in again: the icons are Xbox
    return end;
}

} // namespace asb::icons

// The decisions of IconWatch with a made-up list of processes and a made-up search: no window, no game, no bridge, no key.
// "loop <folder>" is the test; the other words print one rule each for what comes in.
#include "IconWatch.h"

#include <cstdio>
#include <format>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <sstream>

#include <dwrite.h>
#include <wrl/client.h>

using namespace asb::icons;

namespace {

std::filesystem::path pathOf(const std::string& text) { return std::u8string(text.begin(), text.end()); }
std::string textOf(const std::filesystem::path& file) { std::ifstream in(file, std::ios::binary); return {std::istreambuf_iterator<char>(in), {}}; }

class MadeUpTryout : public Tryout {
public:
    MadeUpTryout(Json::Array places, double seconds) : Tryout(std::move(places), seconds, [](const std::string& text) { std::cout << "say " << text << '\n'; }) {}
    double clock = 1000;
    std::uint64_t sent = 0;
    bool pulled = false;

protected:
    void put(std::optional<std::size_t> place) override { std::cout << "put " << (place ? static_cast<int>(*place) : -1) << '\n'; }
    std::uint64_t effects() const override { return sent; }
    std::string felt() const override { return "right x, left x"; }
    bool squeezed() const override { return pulled; }
    double now() const override { return clock; }
    void keep() override { std::string text = Json{places()}.dump(); std::erase(text, '\n'); std::cout << "keep " << text << '\n'; }
};

int tryout() {
    std::string line;
    while (std::getline(std::cin, line)) {
        const auto cut = line.find(" | "); MadeUpTryout t(Json::parse(line.substr(0, cut)).array(), 1); std::istringstream in(line.substr(cut + 3)); double dt = 0; int more = 0;
        t.begin();
        while (!t.done() && in >> dt >> t.pulled >> more) { t.clock += dt; t.sent += static_cast<std::uint64_t>(more); t.step(); }
        std::cout << "done " << t.done() << '\n';
    }
    return 0;
}

int turn(const std::filesystem::path& file) {
    std::map<std::string, Turn> turns; std::string line;
    while (std::getline(std::cin, line)) {
        std::istringstream in(line); std::string what, name, how; double now = 0, still = 0; int limit = 0; std::uintmax_t size = 0; in >> what >> name;
        if (what == "new") { in >> size >> limit; turns.erase(name); turns.emplace(name, Turn(pathOf(name).wstring(), size, file, limit)); }
        else if (what == "due") { in >> now >> still; std::cout << turns.at(name).due(now, still) << '\n'; }
        else { in >> now >> how; turns.at(name).done(now, how == "touched" ? Turn::End::Touched : how == "menu" ? Turn::End::NoMenu : how == "nothing" ? Turn::End::Nothing : Turn::End::Other); }
    }
    return 0;
}

// What a search gives: two places, the second one only stays what it was.
std::vector<Found> madeUp() {
    Found a, b; a.place.points = {{0x7FF612345678, 1, 8, 3, 0, true}}; a.place.icons = 1; a.place.share = .00012; a.place.hears = true; a.place.anew = true; a.place.where = "Gäme.exe+0x1234 rcx/8 0x3->0x0"; a.place.kind = "r3"; a.place.asked = 5; a.wakeKey = "left shift";
    a.saved = {{L"Gäme.exe", 0x1234, {0x48, 0x89, 0x0f}, {}, {{1, 8, 3, 0}}}}; b = a; b.place.anew = false; b.place.icons = .987654321; b.place.asked = 0; b.wakeKey.clear(); return {b, a};
}

// This very program is the game: a place of an answer is found in it, and not when its code is another one.
int located() {
    GameProcess self(GetCurrentProcessId()); const Module m = self.modules().front(); const auto code = self.ownCode(m).front().begin; std::string hex; for (const auto b : self.read(code, 48)) hex += std::format("{:02x}", b);
    const auto name = std::filesystem::path(m.name).u8string(); const std::string module(name.begin(), name.end());
    const auto entry = [&](const std::string& of, const std::string& bytes) { return Json::parse(std::format(R"({{"size": 7, "exchange": [{{"key": "F13", "saved": [["{}", "{:#x}", "{}", [[1, 8, 3, 0], [9, 4, 236403, 231881]]]]}}]}})", of, code - m.base, bytes)); };
    const KnownGame game = knownGame(entry(module, hex)); const auto there = locate(self, game.places); std::string other = hex; other[90] = other[90] == '0' ? '1' : '0';
    const bool good = game.size == 7 && game.wakeKey == "F13" && there && there->changes.empty() && there->exchanges.size() == 1 && there->exchanges.contains(code) && there->exchanges.at(code).size() == 2 && there->exchanges.at(code)[1].from == 236403;
    const KnownGame changed = knownGame(Json::parse(std::format(R"({{"size": 7, "change": [["{}", "{:#x}", "{}", "90"]], "store": []}})", module, code - m.base, hex.substr(0, 2)))); const auto plain = locate(self, changed.places);
    const bool right = good && plain && plain->exchanges.empty() && plain->changes.size() == 1 && plain->changes[0].address == code && plain->changes[0].after == Bytes{0x90} && !locate(self, knownGame(entry(module, other)).places) && !locate(self, knownGame(entry("gone.dll", hex)).places);
    std::puts(right ? "PASS" : "FAIL"); return !right;
}

int bad = 0;
void check(const char* name, bool good) { bad += !good; std::printf("%s %s\n", good ? "PASS" : "FAIL", name); std::fflush(stdout); }

constexpr DWORD no = 4000000000; // no process has such a number

// The loop in a made-up world: processes that do not exist, a bridge that counts when it is told to, a search that only takes notes.
struct World : IconWatch {
    World(WatchOptions o, std::vector<std::string>& lines) : IconWatch(std::move(o), [&lines, this](const std::string& line) { const std::lock_guard guard(lock); lines.push_back(line); }) {}
    mutable std::mutex lock;
    std::vector<Running> all, given;
    std::set<DWORD> windows;
    DWORD inFront = 0;
    bool beating = false;
    mutable std::uint64_t beats = 0;
    double still = 0;
    SearchEnd answer = SearchEnd::Touched;
    std::vector<Found> places;
    std::vector<std::pair<DWORD, bool>> searches;

protected:
    const std::vector<Running>& processes() override { const std::lock_guard guard(lock); return given = all; }
    DWORD front() const override { const std::lock_guard guard(lock); return inFront; }
    bool shown(const Running& game) const override { const std::lock_guard guard(lock); return windows.contains(game.pid); }
    bool isGame(const Running&) const override { return true; }
    std::uint64_t heartbeat() const override { const std::lock_guard guard(lock); return beating ? ++beats : beats; }
    double idle() const override { const std::lock_guard guard(lock); return still; }
    SearchEnd search(const Running& game, bool quiet, std::vector<Found>& found) override { const std::lock_guard guard(lock); searches.emplace_back(game.pid, quiet); found = places; return answer; }
};

int loop(const std::filesystem::path& folder) {
    std::vector<std::string> lines; int asked = 0, left = 0; bool awake = false; World* w = nullptr;
    const auto file = [&](const char* name, const std::string& text) { const auto p = folder / "common" / name; std::filesystem::create_directories(p.parent_path()); std::ofstream(p, std::ios::binary) << text; return p; };
    std::ofstream(folder / "games.json") << R"([{"title": "Deathloop", "steam": 1, "way": "f9"}, {"title": "Apex Legends", "steam": 2, "way": "f9"}, {"title": "Cheat Game", "steam": 3, "way": "f9"}, {"title": "By Hand", "steam": 4, "way": "none"}, {"title": "Second Game", "steam": 5, "way": "option"}, {"title": "Online Game", "steam": 6, "way": "hands off"}])";
    std::ofstream(folder / "known.json") << R"({"old.exe": {"size": 1, "change": [], "store": [["old.exe", "0x1", "90"]]}, "guarded.exe": {"size": 1, "change": [["guarded.exe", "0x1", "90", "91"]]}, "updated.exe": {"size": 99, "change": [["updated.exe", "0x1", "90", "91"]]}, "broken.exe": {"size": 1, "change": [["broken.exe", "0x1"]]}})";
    WatchOptions options{folder, true, [&] { const std::lock_guard guard(w->lock); ++asked; w->beating = awake; return awake; }, [&] { const std::lock_guard guard(w->lock); ++left; w->beating = false; }};
    std::vector<Notice> told; options.notify = [&](const Notice& n) { const std::lock_guard guard(w->lock); told.push_back(n); };
    World world(options, lines); w = &world; std::atomic<bool> stop = false; std::thread thread([&] { world.run(stop); });
    const auto set = [&](auto f) { const std::lock_guard guard(world.lock); f(); }; const auto wait = [&](auto f, double most) { for (const double t = clockSeconds(); clockSeconds() - t < most; Sleep(20)) { const std::lock_guard guard(world.lock); if (f()) return true; } return false; };
    const auto said = [&](const char* part) { return std::ranges::count_if(lines, [&](const std::string& l) { return l.find(part) != std::string::npos; }); };
    check("an answer of the first tool is skipped with one line", wait([&] { return said("old.exe: its answer is of the first tool") == 1 && said("known games: guarded.exe, updated.exe, broken.exe") == 1; }, 2));
    file("Guarded/EasyAntiCheat.dll", "x"); file("Cheat Game/bin/EasyAntiCheat/x.txt", "x");
    set([&] { world.all = {{no + 5, L"C:\\Windows\\notepad.exe"}, {no + 6, file("Guarded/guarded.exe", "x")}, {no + 7, file("Cheat Game/cheat.exe", "x")}, {no + 8, file("Apex Legends/r5apex.exe", "x")}, {no + 9, file("Deathloop/launcher.exe", "x")}, {no + 11, file("By Hand/hand.exe", "x")}, {no + 12, file("Updated/updated.exe", "x")}, {no + 13, file("Broken/broken.exe", "x")}, {no + 14, L""}}; world.still = 9; awake = true; });
    Sleep(1000);
    set([&] {
        check("an anti-cheat beside it: a known game is left alone, said once", said("guarded.exe: left alone, an anti-cheat: EasyAntiCheat.dll") == 1); check("and a game of the list is not searched", said("cheat.exe: left alone, an anti-cheat: EasyAntiCheat") == 1 && said("r5apex.exe: left alone, an online game") == 1);
        check("an updated game is left alone", said("updated.exe: another program with this name, or the game was updated: left alone") == 1); check("an entry without sense harms nobody", said("broken.exe: known games: a place has another form") == 1);
        check("a helper without a window: no pads for it", asked == 0); awake = false; std::erase_if(world.all, [](const Running& r) { return r.pid == no + 9; });
        world.all.push_back({no + 10, file("Deathloop/Deathloop.exe", "x")}); world.windows = {no + 10}; world.inFront = no + 10;
    });
    check("a game of the list: the pads are asked for", wait([&] { return asked == 1; }, 2)); Sleep(1000);
    set([&] { check("the controller sleeps: said once, no search", asked == 1 && said("is the controller awake?") == 1 && world.searches.empty()); awake = true; world.still = 0; });
    check("it wakes up: two pads", wait([&] { return asked == 2 && said("two pads for Deathloop.exe") == 1; }, 7)); Sleep(4000); // the game has to be there for 8 seconds as well
    set([&] { check("somebody plays: no search", world.searches.empty() && asked == 2); world.still = 9; });
    check("a quiet moment: it is searched by itself", wait([&] { return world.searches == std::vector<std::pair<DWORD, bool>>{{no + 10, true}}; }, 9)); Sleep(1000);
    set([&] { check("the player was back: not again at once, and it does not count", world.searches.size() == 1 && !std::filesystem::exists(folder / "quiet.json")); world.beating = false; });
    check("the bridge is silent for some seconds: the pads may leave", wait([&] { return left == 1; }, 6)); set([&] { world.answer = SearchEnd::Done; world.places = madeUp(); });
    check("and they come again, for the next search", wait([&] { return asked == 3; }, 8) && wait([&] { return world.searches.size() == 2; }, 12));
    check("found: kept and used at once", wait([&] { return said("known games: guarded.exe, updated.exe, broken.exe, deathloop.exe") == 1; }, 2)); Sleep(1000);
    const Json known = Json::parse(textOf(folder / "known.json")); check("the other entries stay", known.object().size() == 5 && known.object()[0].first == "old.exe" && known["deathloop.exe"]["exchange"].array().size() == 1);
    set([&] { check("nothing is said about a search that never had a menu", told.empty()); });
    std::ofstream(folder / "icons.stop.key") << no + 11; check("F9: searched as well, without waiting for a quiet moment", wait([&] { return world.searches.size() == 3 && world.searches[2] == std::pair<DWORD, bool>{no + 11, false}; }, 2));
    check("the player is told: searching, found, with the name of the game", wait([&] { return told.size() == 2 && told[0].kind == Notice::Kind::Searching && told[1].kind == Notice::Kind::Found && told[1].game == "By Hand"; }, 2));
    set([&] { world.places.clear(); }); std::ofstream(folder / "icons.stop.key") << no + 11; check("searched once more, nothing new: the answer from before stays, and nobody says that there are no icons", wait([&] { return told.size() == 4 && told[3].kind == Notice::Kind::Found; }, 2));
    std::ofstream(folder / "settings.json") << R"({"language": "ko", "search": {"key": 74, "ctrl": true, "shift": false, "alt": true, "name": "Ctrl + Alt + J"}})"; check("the app has chosen other keys: known at once", wait([&] { return said("keys: Ctrl + Alt + J, original icons: Ctrl + Shift + F10; language ko") == 1; }, 2));
    std::ofstream(folder / "icons.stop.key") << no + 8; check("F9 in a game with an anti-cheat: never", wait([&] { return said("r5apex.exe: left alone") == 2; }, 2)); set([&] { check("no search there", world.searches.size() == 4); check("and the player is told why", told.size() == 5 && told[4].kind == Notice::Kind::Failed && told[4].why == Notice::Why::AntiCheat && told[4].game == "Apex Legends"); check("in the language of the app, with its keys", told.size() == 5 && told[4].language == "ko" && told[4].keys == "Ctrl + Alt + J"); world.all.clear(); });
    { const auto answer = [](bool felt, int fell) { Json q{Json::Object{}}; q.set("where", Json{std::string("x")}); if (felt) q.set("triggers", Json{true}); if (fell) q.set("fell", Json{std::int64_t{fell}}); return Json::Array{q}; };
      check("the game went down with an answer nobody has felt effects with: gone at once", afterTheEnd(answer(false, 0), "x", true).empty());
      const auto once = afterTheEnd(answer(true, 0), "x", true); check("a proven one: only at the second time in a row", once.size() == 1 && once[0]["fell"].number() == 1 && afterTheEnd(once, "x", true).empty() && afterTheEnd(afterTheEnd(once, "x", false), "x", true).size() == 1);
      check("a good end, or another place: nothing changes", Json{afterTheEnd(answer(true, 0), "x", false)}.dump() == Json{answer(true, 0)}.dump() && afterTheEnd(answer(false, 0), "y", true).size() == 1); }
    check("the games are closed: the pads may leave", wait([&] { return left == 2; }, 2));
    set([&] { world.beating = true; world.answer = SearchEnd::NoMenu; world.places.clear(); world.searches.clear(); world.all = {{no + 15, file("Second Game/second.exe", "x")}}; world.windows = {no + 15}; world.inFront = no + 15; });
    check("the bridge is there already: looked at after 8 seconds without asking for the Xbox pad", wait([&] { return world.searches.size() == 1; }, 11) && asked == 3); check("no settings are open: again after 5 seconds", wait([&] { return world.searches.size() == 2; }, 7) && asked == 3 && !std::filesystem::exists(folder / "quiet.json"));
    set([&] { check("two looks without settings: not a word", told.size() == 5); });
    std::size_t before = 0; set([&] { world.all = {{no + 16, file("Online Game/online.exe", "x")}}; world.windows = {no + 16}; world.inFront = no + 16; }); Sleep(1000); set([&] { before = world.searches.size(); }); std::ofstream(folder / "icons.stop.key") << no + 16;
    check("F9 in a game that the list marks as hands off: never, without any file of an anti-cheat", wait([&] { return said("online.exe: left alone") == 1; }, 2)); set([&] { check("no search there either, and the player is told why", world.searches.size() == before && told.size() == 6 && told[5].kind == Notice::Kind::Failed && told[5].why == Notice::Why::AntiCheat && told[5].game == "Online Game"); });
    stop = true; thread.join(); check("it ends when it is told to", said("told to stop") == 1 && left == 2);
    if (bad) for (const auto& l : lines) std::printf("  %s\n", l.c_str());
    std::printf(bad ? "FAILED\n" : "ALL PASS\n"); return bad;
}

int texts() {
    using K = Notice::Kind; using W = Notice::Why; using Microsoft::WRL::ComPtr; ComPtr<IDWriteFactory> write; DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(write.GetAddressOf()));
    const auto width = [&](const std::wstring& text, float size, DWRITE_FONT_WEIGHT weight, const std::string& language) {
        ComPtr<IDWriteTextFormat> format; ComPtr<IDWriteTextLayout> layout; DWRITE_TEXT_METRICS m{}; write->CreateTextFormat(L"Segoe UI", nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, wide(language).c_str(), &format);
        write->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format.Get(), 4096, 100, &layout); layout->GetMetrics(&m); return m.width;
    };
    const std::vector<std::pair<K, W>> all = {{K::Searching, W::Nothing}, {K::Found, W::Nothing}, {K::NotFound, W::Nothing}, {K::Stopped, W::Nothing}, {K::Original, W::Nothing}, {K::Failed, W::AntiCheat}, {K::Failed, W::NoGame}, {K::Failed, W::Asleep}, {K::Failed, W::NoBridge}, {K::Failed, W::Gone}, {K::Failed, W::Error}};
    check("the nine languages of the app", cardLanguages() == std::vector<std::string>{"en", "fr", "es", "pt", "ru", "vi", "ja", "ko", "zh"});
    for (const std::string& language : cardLanguages()) {
        bool there = true, fits = true; std::set<std::wstring> seen; const auto text = [&](K kind, W why, const std::string& in) { return cardText({kind, "", nullptr, why, in, "Ctrl + Shift + F9"}); };
        for (const auto& [kind, why] : all) {
            const CardText t = text(kind, why, language), english = text(kind, why, "en"); there &= !t.title.empty() && !t.hint.empty() && t.hint.find(L'{') == std::wstring::npos && seen.insert(t.hint).second && (language == "en" || (t.title != english.title && t.hint != english.hint));
            const float title = width(t.title, kCardTitleSize, DWRITE_FONT_WEIGHT_SEMI_BOLD, language) / kCardTitleWidth, hint = width(t.hint, kCardTextSize, DWRITE_FONT_WEIGHT_NORMAL, language) / kCardHintWidth;
            if (title > 1 || hint > 1) { fits = false; const auto words = std::filesystem::path(t.title + L" / " + t.hint).u8string(); std::printf("  %s %.2f %.2f %s\n", language.c_str(), title, hint, reinterpret_cast<const char*>(words.c_str())); }
        }
        check((language + ": every text is there, and another one than in English").c_str(), there); check((language + ": every text fits").c_str(), fits);
    }
    check("the chosen keys are named", cardText({K::Stopped, "", nullptr, W::Nothing, "ru", "Alt + K"}).hint.ends_with(L": Alt + K")); check("an unknown language: English", cardText({K::Found, "", nullptr, W::Nothing, "xx", ""}).title == L"Xbox icons are on"); return bad;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    SetEnvironmentVariableW(L"PAD_ROUTER", L"Local\\ApexSenseBridgeIconWatchTest"); SetPriorityClass(GetCurrentProcess(), IDLE_PRIORITY_CLASS);
    try {
        const std::wstring what = argc > 1 ? argv[1] : L""; std::string line;
        if (what == L"json") { std::ofstream(argv[3]) << Json::parse(textOf(argv[2])).dump(); return 0; }
        if (what == L"refused") { while (std::getline(std::cin, line)) std::cout << refused(pathOf(line)).value_or("-") << '\n'; return 0; }
        if (what == L"games") { const Json games = Json::parse(textOf(argv[2])); while (std::getline(std::cin, line)) std::cout << menusToTry(games, pathOf(line)) << ' ' << gameOf(games, pathOf(line))["title"].text() << '\n'; return 0; }
        if (what == L"keep") { keepAnswer(argv[2], argv[3], Json::parse(textOf(argv[4])).array()); return 0; }
        if (what == L"busy") { // known.json is held open by another program for half a second
            const HANDLE h = CreateFileW(argv[2], GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr); std::thread later([h] { Sleep(500); CloseHandle(h); });
            keepAnswer(argv[2], argv[3], Json::parse(textOf(argv[4])).array()); later.join(); return 0;
        }
        if (what == L"found") { keepAnswer(argv[2], argv[3], answerOf(madeUp())); return 0; }
        if (what == L"tryout") return tryout();
        if (what == L"turn") return turn(argv[2]);
        if (what == L"held") { HeldKey key; int down = 0; double now = 0; while (std::cin >> down >> now) std::cout << key.held(down != 0, now) << '\n'; return 0; }
        if (what == L"command") { // key and modifiers, second by second
            const auto count = [](std::initializer_list<std::tuple<bool, bool, double>> steps) { Command c; int n = 0; for (const auto& [key, modifiers, now] : steps) n += c.given(key, modifiers, now); return n; };
            check("Ctrl + Shift + F9: at once, and once", count({{false, true, 0}, {true, true, .1}, {true, true, .2}, {true, true, 1.5}, {false, false, 1.6}}) == 1); check("twice pressed, twice said", count({{true, true, 0}, {false, true, .1}, {true, true, .2}}) == 2);
            check("the modifiers let go first: still one", count({{true, true, 0}, {true, false, .1}, {true, false, 2}, {false, false, 2.1}}) == 1); check("a short F9 belongs to the game", count({{true, false, 0}, {true, false, .5}, {false, false, .6}}) == 0);
            check("F9 held for a second", count({{true, false, 0}, {true, false, 1.1}, {true, false, 3}}) == 1); check("the modifiers alone: nothing", count({{false, true, 0}, {false, true, 5}}) == 0); check("the modifiers come after the key: nothing at once", count({{true, false, 0}, {true, true, .2}, {false, false, .4}}) == 0);
            return bad;
        }
        if (what == L"card") { // the same share of every screen, in the corner, and never on the monitor beside it
            const CardPlace full = cardPlace({0, 0, 1920, 1080}); const auto share = [](const CardPlace& p, LONG lines) { return static_cast<double>(p.window.bottom - p.window.top) / lines; }; const double want = share(full, 1080); bool same = full.scale == 1, corner = true;
            for (const RECT m : {RECT{0, 0, 1280, 720}, {0, 0, 1600, 900}, {0, 0, 2560, 1440}, {-3840, 0, 0, 2160}, {0, 0, 3840, 2160}, {3840, 200, 7280, 1640}, {0, 0, 5120, 1440}}) { const CardPlace p = cardPlace(m); same &= std::abs(share(p, m.bottom - m.top) - want) < .0015; corner &= p.window.right == m.right && p.window.bottom == m.bottom && p.window.left > m.left; }
            check("the card takes the same share of every screen", same); check("in the corner of its own monitor", corner); const CardPlace upright = cardPlace({0, 0, 1080, 1920}); check("an upright screen: not wider than on a wide one", std::abs(static_cast<double>(upright.window.right - upright.window.left) / 1080 - static_cast<double>(full.window.right - full.window.left) / 1920) < .0015);
            return bad;
        }
        if (what == L"settings") {
            const WatchSettings none = watchSettings(Json::parse("{}")), mine = watchSettings(Json::parse(R"({"language": "ja", "search": {"key": 74, "ctrl": true, "shift": false, "alt": true, "name": "Ctrl + Alt + J"}, "original": {"key": 0, "name": "-"}})"));
            check("nothing chosen: Ctrl + Shift + F9 and F10, and held for a second as well", none.search.key == VK_F9 && none.search.ctrl && none.search.shift && !none.search.alt && none.original.key == VK_F10 && none.held && std::ranges::count(cardLanguages(), none.language) == 1);
            check("the chosen keys", mine.search.key == 'J' && mine.search.ctrl && !mine.search.shift && mine.search.alt && mine.search.name == "Ctrl + Alt + J" && !mine.held); check("a key that is none: the usual one", mine.original.key == VK_F10 && mine.original.shift); check("the chosen language", mine.language == "ja");
            bool sense = true; for (const char* text : {"[]", "3", R"({"search": 5, "language": 7})", R"({"search": {"key": "F9"}})", R"({"search": {"key": 999999}})"}) sense &= watchSettings(Json::parse(text)).search.key == VK_F9;
            check("a file without sense: the usual keys", sense); Command c; int n = 0; for (const auto& [key, now] : {std::pair{true, 0.}, {true, 1.5}, {false, 2.}}) n += c.given(key, false, now, false); check("keys were chosen: the key alone does nothing, however long it is held", n == 0);
            return bad;
        }
        if (what == L"texts") return texts();
        if (what == L"located") return located();
        if (what == L"loop") return loop(argv[2]);
        return 2;
    } catch (const std::exception& e) { std::fprintf(stderr, "%s\n", e.what()); return 1; }
}

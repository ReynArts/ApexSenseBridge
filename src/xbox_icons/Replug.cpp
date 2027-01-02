#include "Replug.h"

#include <cmath>
#include <format>

namespace asb::icons {
namespace {

double wanted(Pad side) { return side == Pad::Xbox ? 1. : 0.; }
std::size_t count(const Bytes& flags) { return static_cast<std::size_t>(std::ranges::count(flags, 1)); }
Bytes inBoth(Bytes a, const Bytes& b) { for (std::size_t i = 0; i < a.size(); ++i) a[i] &= b[i]; return a; }
Bytes without(Bytes a, const Bytes& b) { for (std::size_t i = 0; i < a.size(); ++i) a[i] &= static_cast<std::uint8_t>(b[i] ^ 1); return a; }

template <class F> bool until(F f, double most) {
    for (const double t = clockSeconds();;) { if (f()) return true; if (clockSeconds() - t >= most) return false; }
}

} // namespace

Bytes atBoth(const Bytes& a, const Bytes& b, int width, int height) {
    const int n = std::max(4, height / 100), rows = (height + n - 1) / n, columns = (width + n - 1) / n;
    const auto wide = [&](const Bytes& q) { // the blocks with something in them, and those around them
        Bytes out(static_cast<std::size_t>(rows) * static_cast<std::size_t>(columns)); std::size_t i = 0;
        for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x, ++i) if (q[i]) for (int r = std::max(0, y / n - 1); r <= std::min(rows - 1, y / n + 1); ++r) for (int c = std::max(0, x / n - 1); c <= std::min(columns - 1, x / n + 1); ++c) out[static_cast<std::size_t>(r * columns + c)] = 1;
        return out;
    };
    const Bytes nearA = wide(a), nearB = wide(b); Bytes out(a.size()); std::size_t i = 0;
    for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x, ++i) { const auto block = static_cast<std::size_t>(y / n * columns + x / n); out[i] = (a[i] | b[i]) & nearA[block] & nearB[block]; }
    return out;
}

Replug::Replug(GameProcess& game, Menu& menu, Pads& pads, Log log, std::filesystem::path folder, double seconds, bool alone) : Search(game, menu, pads, std::move(log), std::move(folder), seconds) { alone_ = alone; }

// One press of the pad. In a long frame it can be lost: then the icons of the keyboard are still there, and it is done again.
void Replug::press() {
    for (const double hold : {.06, .1, .2}) {
        pads_.nudge(side_, menu_.kind, hold, .02);
        if (!board_) { sleepExactly(.25); return; }
        if (until([&] { return menu_.changed(*board_) > .3; }, .3)) return;
    }
}

void Replug::keys() {
    for (int i = 0; i < 3; ++i) {
        if (!menu_.front()) throw Lost();
        menu_.wake(key_);
        if (!board_) { sleepExactly(.35); return; }
        if (until([&] { return menu_.changed(*board_) < .1; }, .4)) return;
    }
}

// The pads that belong to this side. Alone: first none at all, so that the game takes the next one for its player.
void Replug::bus(Pad side) {
    if (alone_) { pads_.plug(false, false); sleepExactly(.7); } // a game that looks for pads now and then must not miss it
    pads_.plug(side == Pad::DualSense, !alone_ || side == Pad::Xbox);
}

// Only what this side stands for: the DualSense on the bus or not. The game needs a second to notice, so the icons tell when it did.
void Replug::plug(Pad side) {
    if (side_ == side) return;
    side_ = side; pads_.side(side); bus(side); const double t = clockSeconds(); sleepExactly(.4);
    while (clockSeconds() - t < 8) { fresh(); if (!menu_.eye().learnt() || until([&] { return std::abs(menu_.icons().xbox - wanted(side)) < .2; }, .2)) return; }
    throw Deaf("the icons do not change with the DualSense any more");
}

void Replug::be(Pad side) {
    plug(side);
    for (int again = 0; again < 1 + alone_; ++again) {
        if (again) { bus(side); sleepExactly(1); } // a wrong number of the device may have stayed in the game: then it is deaf until the pad comes anew
        for (int i = 0; i < 4; ++i) { if (until([&] { return std::abs(menu_.icons().xbox - wanted(side)) < .2; }, .2)) return; fresh(); }
    }
    throw Deaf("the icons of the pad do not come back after a key");
}

Search::Action Replug::turn(Pad side) { be(side); return again(); }

std::pair<Bytes, Bytes> Replug::blocks(const Addresses& places, const Bytes& original) {
    be(Pad::DualSense); Bytes hold(places.size()), change(places.size()); const auto note = [](Bytes& into, const std::vector<std::int64_t>& first) { for (std::size_t i = 0; i < into.size(); ++i) into[i] |= first[i] >= 0; };
    note(hold, runs(places, original, {}, .3, 1.5)); for (int i = 0; i < 2; ++i) note(change, runs(places, original, turn(Pad::DualSense), .3, 1.5));
    return {std::move(hold), std::move(change)};
}

// The icons with the DualSense plugged in while these points show the Xbox value. Icons of a pad at all = the game has heard the press after the key.
Search::Outcome Replug::trial(const Points& points, bool spread, bool) {
    plug(Pad::DualSense); const auto code = change(points); ++tests_;
    if (code.empty()) return {};
    if (stale_) be(Pad::DualSense);
    stale_ = true; Outcome out; remember(points);
    during(code, [&] {
        const auto xbox = [&] { return menu_.icons().xbox > .8; };
        fresh(); until(xbox, .15); out.icons = menu_.icons().xbox;
        if (out.icons > .1 && out.icons <= .8) { until(xbox, .7); out.icons = menu_.icons().xbox; } // they fade in
        if (spread) { out.behind = behind(code); if (out.icons > .8) out.hears = true; }
    });
    if (!game_.alive(menu_.window())) throw Lost();
    forget(); stale_ = out.icons > .1; return out;
}

bool Replug::look() {
    Eye& e = menu_.eye(); menu_.settle = std::max(menu_.settle, .25); bus(Pad::DualSense); pads_.side(Pad::DualSense);
    for (const double t = clockSeconds();; sleepExactly(.05)) {
        const Plugged now = pads_.plugged(); if (now.dualSense && now.xbox == !alone_) break;
        if (clockSeconds() - t > 3) { log_("this bridge cannot take the DualSense off the bus"); return false; }
    }
    if (alone_) sleepExactly(2); // the game looks for a new pad about once a second
    const auto learnStill = [&] { std::vector<Picture> quiet; for (int i = 0; i < 9; ++i) { quiet.push_back(e.grab()); sleepExactly(.2); } e.learnStill(quiet); }; // long enough for a line that glows slowly
    learnStill();
    Picture a, b; Bytes mine; std::size_t n = 0;
    for (const std::string& key : menu_.wakeKeys) {
        key_ = key;
        for (const char* const kind : {"r3", "rstick", "dpad"}) {
            menu_.kind = kind; press(); sleepExactly(.2); a = e.grab(); keys(); sleepExactly(.1); b = e.grab(); const Bytes changed = menu_.apart(a, b); n = count(changed);
            if (n < 100) break; // this key brings nothing here
            press(); sleepExactly(.2); mine = without(changed, menu_.apart(a, e.grab())); // the icons, not what glows or plays by itself
            const auto many = [&] { return static_cast<double>(count(mine)) > std::max(100., static_cast<double>(n) / 4); };
            if (many()) { // once more: birds in the sky and the messages of Steam do not come and go at the same spot again with the key (S.T.A.L.K.E.R. Clear Sky)
                const Picture c = e.grab(); keys(); sleepExactly(.1); const Picture d = e.grab(); const Bytes again = menu_.apart(c, d); press(); sleepExactly(.2);
                mine = inBoth(std::move(mine), without(again, menu_.apart(c, e.grab()))); if (many()) break;
            } else if (n > a.points() / 3) { // the key has closed this menu: the keyboard takes over, and the game builds its menu anew
                log_(key_ + " closes this menu"); if (menu_.stay) throw Closed("a key of the search closes the menu of this game");
                learnStill();
            }
            n = 0;
        }
        if (n >= 100) break;
    }
    if (n < 100) { log_("no key brings the keyboard icons on this screen"); return false; }
    const std::size_t most = a.points() / 8, icons = count(mine); std::vector<Shot> shots; std::array<Bytes, 2> area;
    for (const Pad side : {Pad::DualSense, Pad::Xbox, Pad::DualSense}) { // a change takes a game some seconds, and the search goes on with the DualSense
        plug(side);
        for (int i = 0; i < 2; ++i) {
            bool ok = false, heard = false; std::size_t same = 0; Picture q;
            for (const double t = clockSeconds(); !ok && clockSeconds() - t < 3;) { // how long the game needs to notice is not known yet
                fresh(); sleepExactly(.2); q = e.grab(); heard = 2 * count(inBoth(menu_.apart(b, q), mine)) > icons; same = count(inBoth(menu_.apart(a, q), mine));
                ok = heard && (alone_ || (side == Pad::DualSense ? same < 40 : 40 <= same && same < most));
            }
            if (!ok) {
                log_(key_ + " brings the keyboard icons, but " + (alone_ ? std::format("the game does not hear the {} when it is alone", side == Pad::DualSense ? "DualSense" : "Xbox pad")
                    : heard ? std::format("it makes no difference whether a DualSense is plugged in ({} pixels)", same) : "the game is deaf for one of the two pads"));
                plug(Pad::DualSense); return false;
            }
            keys(); sleepExactly(.1); Bytes here = menu_.apart(q, e.grab()); Bytes& all = area[static_cast<std::size_t>(side)]; all = all.empty() ? std::move(here) : inBoth(std::move(all), here); // where a key changes the icons. Not the message of Steam that a pad has come: it names the pad
            shots.push_back({side, std::move(q)});
        }
    }
    const Bytes where = atBoth(area[0], area[1], a.width, a.height); const int pixels = e.learn(shots, &where); bool ok = pixels >= 40; std::string list;
    for (const Shot& s : shots) { const double r = e.score(s.picture).xbox; ok = ok && std::abs(r - wanted(s.side)) < .1; list += std::format("{}{:.2f}", list.empty() ? "" : ", ", r); }
    log_(std::format("{} brings the keyboard icons, {} the icons of the pad; {} pixels follow the DualSense on the bus -> {}", key_, menu_.kind, pixels, ok ? "the icons follow what is plugged in" : pixels ? "no clear change [" + list + "]" : "these are no icons, or they stay the same"));
    plug(Pad::DualSense); wakeKey_ = key_;
    if (ok) { menu_.wake(key_); sleepExactly(.4); board_ = e.grab(); press(); } // from now on nothing waits longer than the game needs
    return ok;
}

std::vector<Found> findIcons(GameProcess& game, Menu& menu, Pads& pads, const Log& log, const std::filesystem::path& folder, double seconds, std::size_t least) {
    std::vector<Found> found; bool alone = false; const double pause = menu.settle;
    const auto search = [&]() -> std::vector<Found> {
        bool traded = hearXboxPad(game, menu.window(), pads, log);
        const auto speaks = [&](const std::vector<double>& pauses, const std::vector<std::string>& kinds) {
            if (!menu.look(pauses, kinds)) return false;
            menu.learnAnswer(); Search s(game, menu, pads, log, folder, seconds); s.least = least; found = s.run(); return true;
        };
        // in some ninety searches the first input showed it 50 times, the pads that are plugged in 20 times, the second and the third input 6 times (the first press was lost), the direction buttons and the left stick never
        const std::vector<std::string> first(kInputs.begin(), kInputs.begin() + 3), last(kInputs.begin() + 3, kInputs.end());
        if (speaks({pause}, first)) return found;
        for (const bool one : {false, true}) while (true) {
            alone = one; menu.settle = pause; Replug s(game, menu, pads, log, folder, seconds + 20, one); s.least = least;
            if (s.look()) { s.begin(seconds + 20); return found = s.run(); }
            if (!one || !traded) break; // every game shows the icons of a pad that is alone: when it does not, the exchanged slots may be to blame
            ownSlots(game, pads, log); traded = false;
        }
        alone = false; pads.plug(true, true); sleepExactly(1);
        if (speaks({pause}, last) || speaks({.7}, kInputs)) return found;
        log("NO CHANGE on this screen"); return {};
    };
    const auto leave = [&] { if (!found.empty() && !alone) pads.plug(true, true); else pads.onlyDualSense(); };
    try { found = search(); } catch (...) { try { leave(); } catch (const std::exception&) {} throw; }
    leave(); return found;
}

} // namespace asb::icons

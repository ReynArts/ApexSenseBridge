#include "Menu.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <numeric>

namespace asb::icons {
namespace {

double seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
Pad other(Pad side) { return side == Pad::Xbox ? Pad::DualSense : Pad::Xbox; }
double wanted(Pad side) { return side == Pad::Xbox ? 1. : 0.; }
std::size_t count(const Bytes& flags) { return std::accumulate(flags.begin(), flags.end(), std::size_t{0}); }
const char* nameOf(std::uint32_t b) { return b == button::up ? "up" : b == button::down ? "down" : b == button::left ? "left" : "right"; }

} // namespace

Eye& Menu::eye() {
    if (!eye_) eye_ = std::make_unique<Eye>(open_(window_));
    return *eye_;
}

void Menu::wait(double most) {
    log_("waiting for the game window");
    for (const double begin = seconds(); seconds() - begin < most && game_.running(); sleepExactly(.2)) {
        if (!front()) continue;
        sleepExactly(1.5); const HWND now = GetForegroundWindow();
        if (focus && now != window_ && front() && !(eye_ && eye_->learnt())) { window_ = now; eye_.reset(); } // a launcher was replaced by the game
        return;
    }
    throw Lost();
}

// ---- the icons

void Menu::to(Pad side, std::optional<double> pause) {
    if (!front()) throw Lost();
    const Press press = busy ? kLongPress : quick; pads_.nudge(side, kind, press.hold, press.rest); sleepExactly(pause.value_or(settle));
}

Eye::Score Menu::icons() {
    Eye& e = eye(); Eye::Score q = e.score(e.grab()); q.xbox = std::min(1., std::max(0., (q.xbox - span_.low) / (span_.high - span_.low))); return q;
}

// Some icons gone, some moved: what the rest of them show with each pad is the new 0 and 1.
void Menu::level() {
    span_ = {}; std::array<double, 4> q{}; constexpr std::array sides{Pad::Xbox, Pad::DualSense, Pad::Xbox, Pad::DualSense};
    for (std::size_t i = 0; i < 4; ++i) { to(sides[i]); sleepExactly(.1); q[i] = icons().xbox; }
    const double high = std::min(q[0], q[2]), low = std::max(q[1], q[3]);
    if (high - low > .5) { span_ = {low, high}; return; }
    log_(std::format("the menu looks different now ({:.2f} .. {:.2f}): the icons are learnt again", q[1], q[0]));
    if (!look({std::max(settle, .25)})) throw Deaf("the icons no longer follow the pad");
}

// One press can fall into a long frame, or the menu may be gone.
void Menu::sure(Pad side, std::optional<double> pause) {
    Eye::Score q;
    for (int i = 0; i < 6; ++i) {
        to(side, i ? std::nullopt : pause); q = icons(); // the short pause only once: icons that fade in would be missed again and again
        if (std::abs(q.xbox - wanted(side)) < .2) return;
        if (i == 1 || i == 4) to(other(side)); // the game may take this pad for the active one already, with the icons of the other: a real change helps
        if (i == 2) home(side);
        if (i == 3 && !key_.empty()) { wake(key_); sleepExactly(settle + .1); } // the icons of the keyboard, then the pad again: a game that keeps wrong icons chooses anew
        if (i > 2) sleepExactly(.4); // busy with something
    }
    if (!again_) { // a test may leave a part of the menu wrong until it is opened anew (Phantom Blade Zero: a text without its icons): what is left of the icons will do
        log_(std::format("  the menu looks different now (score {:.2f} for {}, picture same {:.2f}): the icons are learnt again", q.xbox, side == Pad::DualSense ? "PS" : "Xbox", q.same));
        const struct Once { bool& flag; explicit Once(bool& f) : flag(f) { flag = true; } ~Once() { flag = false; } Once(const Once&) = delete; Once& operator=(const Once&) = delete; } once(again_);
        if (look({std::max(settle, .25)})) { sure(side, pause); return; }
    }
    throw Deaf(std::format("the icons stopped following the pad (score {:.2f}, picture same {:.2f})", q.xbox, q.same));
}

// The harmless kinds of input first: r3 is a button, and a menu can do a lot when it is pressed.
bool Menu::look(const std::vector<double>& pauses, const std::vector<std::string>& kinds) {
    for (const double pause : pauses.empty() ? std::vector<double>{settle, .7} : pauses)
        for (const std::string& k : kinds) { kind = k; settle = pause; if (lookOnce()) return true; }
    return false;
}

bool Menu::lookOnce() {
    span_ = {}; quick = kLongPress; Eye& e = eye(); std::vector<Shot> shots, more; std::vector<double> seen; int n = 0; bool ok = false; // seen: DualSense, Xbox, DualSense, Xbox
    const auto take = [&](std::vector<Shot>& into, Pad side) { to(side); into.push_back({side, e.grab()}); };
    std::array order{Pad::Xbox, Pad::DualSense, Pad::Xbox, Pad::DualSense, Pad::Xbox, Pad::DualSense}; std::ranges::shuffle(order, random); // no fixed order, here and in the check below: something that pulses by itself must not fit it
    for (const Pad side : order) {
        take(shots, side);
        if (shots.size() == 4 && (n = e.learn(shots)) < 40) break; // nothing moves, and more pictures only make it less: do not waste time
    }
    if (shots.size() > 4) n = e.learn(shots);
    for (int round = 0; round < 4; ++round) { // a moving background leaves false icon pixels: the pictures of a failed check make them fewer
        // after six pictures of a menu that flickers everywhere most of it can look like icons (Metro): four more first
        if (n < 40 || ok || (!seen.empty() && shots.size() >= 10 && (seen[1] + seen[3] - seen[0] - seen[2]) / 2 < .4)) break;
        if (!seen.empty()) { std::ranges::move(more, std::back_inserter(shots)); n = e.learn(shots); }
        more.clear(); std::array check{Pad::DualSense, Pad::Xbox, Pad::DualSense, Pad::Xbox}; std::ranges::shuffle(check, random);
        for (const Pad side : check) take(more, side);
        seen.assign(4, 0.); std::size_t dual = 0, xbox = 1;
        for (const Shot& s : more) { std::size_t& at = s.side == Pad::Xbox ? xbox : dual; seen[at] = e.score(s.picture).xbox; at += 2; }
        ok = n >= 40 && seen[0] < .1 && seen[1] > .9 && seen[2] < .1 && seen[3] > .9;
    }
    std::string list; for (const double s : seen) list += std::format("{}{:.2f}", list.empty() ? "" : ", ", s);
    log_(std::format("input {}, pause {} s: icon pixels {}, check PS/Xbox/PS/Xbox [{}] -> {}", kind, settle, n, list, ok ? "icons follow the pad" : "no clear change"));
    if (ok && !pace()) { ok = false; log_(std::format("input {}: a moment later nothing follows the pad any more -> no clear change", kind)); }
    return ok;
}

bool Menu::pace() {
    double late = 0; const double before = settle;
    for (const Pad side : {Pad::Xbox, Pad::DualSense, Pad::Xbox, Pad::DualSense}) {
        pads_.side(side); pads_.extra(inputOf(kind)); const double begin = seconds();
        while (std::abs(icons().xbox - wanted(side)) > .2 && seconds() - begin < 1) {}
        late = std::max(late, seconds() - begin); pads_.extra({}); sleepExactly(.06);
    }
    if (late >= 1) return false; // one of four presses changed nothing for a whole second (a menu of Silent Hill 2)
    const double hold = std::min(.08, std::max(.035, late + .01)); quick = {hold, .02};
    settle = std::min(before, std::max(.03, std::min(late * 1.5 + .03, std::max(.2, late * 1.3)) - hold - .02));
    for (int i = 0; i < 8; ++i) { // a search changes the pad some two hundred times: presses as short as the game can follow
        const Pad side = i % 2 ? Pad::DualSense : Pad::Xbox; to(side);
        if (std::abs(icons().xbox - wanted(side)) > .2) { settle = std::min(before, std::max(.06, late * 1.3 - .14)); quick = kLongPress; break; }
    }
    log_(std::format("the icons follow after {:.0f} ms, a press takes {:.2f} s now", late * 1000, quick.hold + quick.rest + settle));
    return true;
}

// ---- does the menu still hear the pad?

bool Menu::learnAnswer() {
    pressed_.reset(); key_.clear(); double most = 0;
    if (learnKey(0, 2)) return true; // quick; the cursor of the menu stays where it is
    constexpr std::pair<std::uint32_t, std::uint32_t> ways[]{{button::down, button::up}, {button::up, button::down}, {button::right, button::left}, {button::left, button::right}};
    for (const auto& [go, back] : ways) {
        sure(Pad::DualSense); const Picture a = eye().grab(), b = tap(go); Picture c = tap(back);
        most = std::max(most, static_cast<double>(std::max(count(apart(a, b)), count(apart(a, c)))));
        const auto away = [&](const Picture& q) { return static_cast<double>(count(apart(a, q))) >= std::max(300., most / 4); }; // a small sign may be gone after the way back
        if (away(c)) c = tap(away(b) ? back : go); // a press was lost, or the cursor stood at the edge and only the second press moved it
        if (away(c)) {
            log_("the cursor did not come back: the icons are learnt again where it is now");
            if (!look()) break;
            continue;
        }
        Bytes moved = apart(a, b); const Bytes stays = apart(a, c);
        for (std::size_t i = 0; i < moved.size(); ++i) moved[i] &= stays[i] ^ 1;
        const std::size_t n = count(moved);
        if (n < 300 || n > moved.size() / 25) continue; // half the screen changes with the cursor: too much goes on there
        pressed_ = {go, back}; moved_ = std::move(moved); rest_ = chosen(a); gone_ = chosen(b);
        const bool ok = answers().value_or(false) && answers().value_or(false); home(Pad::Xbox); home(Pad::DualSense);
        if (ok) { log_(std::format("the menu answers to {} / {}: {} pixels", nameOf(go), nameOf(back), n)); return true; }
    }
    pressed_.reset();
    if (learnKey(2, wakeKeys.size())) return true;
    sure(Pad::DualSense); log_("nothing in this menu moves with the direction buttons: a dead pad cannot be told from an answer here"); return false;
}

// A key that means nothing to the game brings its keyboard icons, and the next press of the pad the pad icons again. A real change of the icons in the middle of a test, so
// only for single places: many at once ended a game this way.
bool Menu::learnKey(std::size_t from, std::size_t to) {
    for (std::size_t i = from; i < std::min(to, wakeKeys.size()); ++i) {
        sure(Pad::DualSense); key_ = wakeKeys[i];
        if (front() && answers().value_or(false)) { log_(key_ + " brings the keyboard icons, a press of the pad takes them away"); return true; }
    }
    key_.clear(); return false;
}

std::optional<bool> Menu::answers() {
    if (!key_.empty()) {
        const Picture a = eye().grab();
        if (!keyboard(a) && !keyboard(a)) return std::nullopt; // not known: no keyboard icons this time
        to(Pad::DualSense); const double begin = seconds(); double left = 0;
        while ((left = changed(a)) > .2 && seconds() - begin < settle + .5) to(Pad::DualSense, 0.);
        return left <= .2;
    }
    if (!pressed_) return std::nullopt;
    pads_.side(Pad::DualSense); const Bytes a = chosen(tap(pressed_->first)), b = chosen(tap(pressed_->second));
    return nearer(a, gone_, rest_) > .7 && nearer(b, rest_, gone_) > .7;
}

void Menu::wake(const std::string& key) {
    if (focus) { pressWakeKey(key, keys_); return; }
    if (const int vk = key == "F13" ? VK_F13 : key == "left shift" ? VK_LSHIFT : 0) PostMessageW(window_, WM_KEYDOWN, static_cast<WPARAM>(vk), 0); // a test window in the background
}

bool Menu::keyboard(const Picture& before) {
    wake(key_); const double begin = seconds(); double gone = 0;
    while ((gone = changed(before)) < .4 && seconds() - begin < settle + .5) {}
    return gone >= .4;
}

double Menu::changed(const Picture& before) {
    const Picture& now = eye().grab(); const Bytes& mask = eye().mask(); std::size_t all = 0, different = 0;
    if (mask.size() != before.pixels.size() || mask.size() != now.pixels.size()) throw std::runtime_error("the screen size changed, start again");
    for (std::size_t i = 0; i < mask.size(); ++i) if (mask[i]) { ++all; different += std::abs(now.pixels[i] - before.pixels[i]) > 24; }
    return static_cast<double>(different) / static_cast<double>(all); // no icons: 0 / 0, which is neither more nor less than anything
}

Picture Menu::tap(std::uint32_t pressed) {
    pads_.extra({.buttons = pressed}); sleepExactly(.08); pads_.extra({}); sleepExactly(.35); return eye().grab();
}

// A press of answers() may be lost in a long frame, and in some games each pad has a cursor of its own.
void Menu::home(Pad side) {
    if (!pressed_) return;
    to(side); sleepExactly(.4);
    if (nearer(chosen(eye().grab()), gone_, rest_) > .9) { log_("  the cursor of the menu is one step off: moved back"); tap(pressed_->second); }
}

Bytes Menu::apart(const Picture& a, const Picture& b) {
    const Bytes& still = eye().still(); Bytes out(a.points());
    if (a.pixels.size() != b.pixels.size() || a.pixels.size() != still.size()) throw std::runtime_error("the screen size changed, start again");
    const std::uint8_t *const x = a.pixels.data(), *const y = b.pixels.data(), *const s = still.data();
    const auto differs = [&](std::size_t i) { return std::abs(x[i] - y[i]) > 24; };
    for (std::size_t p = 0, i = 0; p < out.size(); ++p, i += 4) out[p] = static_cast<std::uint8_t>((differs(i) | differs(i + 1) | differs(i + 2)) & s[i] & s[i + 1] & s[i + 2]);
    return out;
}

Bytes Menu::chosen(const Picture& picture) const {
    if (picture.points() != moved_.size()) throw std::runtime_error("the screen size changed, start again");
    Bytes out;
    for (std::size_t p = 0; p < moved_.size(); ++p) if (moved_[p]) for (std::size_t c = 0; c < 3; ++c) out.push_back(picture.pixels[4 * p + c]);
    return out;
}

double Menu::nearer(const Bytes& picture, const Bytes& wanted, const Bytes& other) {
    std::size_t hits = 0;
    for (std::size_t i = 0; i < picture.size(); i += 3) {
        int toWanted = 0, toOther = 0;
        for (std::size_t c = i; c < i + 3; ++c) { toWanted += std::abs(picture[c] - wanted[c]); toOther += std::abs(picture[c] - other[c]); }
        hits += toWanted < toOther;
    }
    return static_cast<double>(hits) / static_cast<double>(picture.size() / 3);
}

} // namespace asb::icons

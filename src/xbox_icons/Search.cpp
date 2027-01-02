#include "Search.h"

#include "Json.h"

#include <cmath>
#include <deque>
#include <format>
#include <fstream>
#include <numeric>

namespace asb::icons {
namespace {

constexpr int kStackPointer = 4, kResult = 0, kFirstArgument = 1;
constexpr std::array<int, 3> kWidths{8, 4, 1};
constexpr std::uint64_t maskOf(int width) { return width == 8 ? ~0ull : (1ull << 8 * width) - 1; }
double wanted(Pad side) { return side == Pad::Xbox ? 1. : 0.; }
std::pair<std::uint64_t, std::uint64_t> pairOf(const Point& p) { return {p.from, p.to}; }
Points sorted(Points points) { std::ranges::sort(points); return points; }
bool contains(const Points& points, const Point& p) { return std::ranges::find(points, p) != points.end(); }

// Flags of the processor while a pad test holds them: breakpoints are set, frames are long, and so are the presses.
struct Busy { bool& flag; explicit Busy(bool& f) : flag(f) { flag = true; } ~Busy() { flag = false; } Busy(const Busy&) = delete; Busy& operator=(const Busy&) = delete; };

std::string quoted(const std::string& text) { std::string out = "\""; for (const char c : text) { if (c == '"' || c == '\\') out += '\\'; out += c; } return out + '"'; }

Grid cellsOf(int height, int width, const std::function<bool(int, int)>& changed) {
    const int n = std::max(4, height / 68), most = n > 7 ? 2 : 1; Grid out{height / n, width / n, {}}; out.cells.resize(static_cast<std::size_t>(out.rows) * static_cast<std::size_t>(out.columns));
    std::vector<int> sums(static_cast<std::size_t>(out.columns));
    for (int row = 0; row < out.rows; ++row) {
        std::ranges::fill(sums, 0);
        for (int y = row * n; y < (row + 1) * n; ++y) for (int x = 0; x < out.columns * n; ++x) sums[static_cast<std::size_t>(x / n)] += changed(y, x);
        for (int c = 0; c < out.columns; ++c) out.cells[static_cast<std::size_t>(row) * static_cast<std::size_t>(out.columns) + static_cast<std::size_t>(c)] = sums[static_cast<std::size_t>(c)] > most;
    }
    return out;
}

Grid tiles(const Picture& a, const Picture& b) {
    if (a.pixels.size() != b.pixels.size()) throw std::runtime_error("the screen size changed, start again");
    const int k = std::max(1, a.height / 540);
    return cellsOf((a.height + k - 1) / k, (a.width + k - 1) / k, [&](int y, int x) {
        const std::size_t at = (static_cast<std::size_t>(y * k) * static_cast<std::size_t>(a.width) + static_cast<std::size_t>(x * k)) * 4;
        for (std::size_t c = 0; c < 3; ++c) if (std::abs(a.pixels[at + c] - b.pixels[at + c]) > 24) return true;
        return false;
    });
}

template <class F> Grid joined(const Grid& a, const Grid& b, F f) { Grid out = a; for (std::size_t i = 0; i < out.cells.size(); ++i) out.cells[i] = f(a.cells[i], b.cells[i]); return out; }
Grid both(const Grid& a, const Grid& b) { return joined(a, b, [](auto x, auto y) { return static_cast<std::uint8_t>(x & y); }); }
Grid either(const Grid& a, const Grid& b) { return joined(a, b, [](auto x, auto y) { return static_cast<std::uint8_t>(x | y); }); }
Grid without(const Grid& a, const Grid& b) { return joined(a, b, [](auto x, auto y) { return static_cast<std::uint8_t>(x & (y ^ 1)); }); }

const char* said(std::optional<bool> hears) { return !hears ? "" : *hears ? ", the menu still answers to the pad" : ", the pad is DEAD"; }
const char* itself(std::optional<bool> anew) { return !anew ? "" : *anew ? ", and the other way round" : ", but the icons only STAY what they were"; }
const char* said(Wrong w) { return w == Wrong::Icons ? ", but only for one kind of input" : w == Wrong::Stick ? ", but the stick or the buttons no longer move the menu" : ""; }

} // namespace

double clockSeconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

GameView::GameView(Code& code) : code_(code) { for (const Code::Switch& s : code.switches()) switches_[s.at] = s.targets; }

std::optional<CodeView::Part> GameView::inside(Address at) const {
    const Code::Part* const p = code_.inside(at);
    return p ? std::optional<Part>({p->begin, p->end, p->bytes, p->module}) : std::nullopt;
}

std::span<const Address> GameView::switches(Address jump) const { const auto it = switches_.find(jump); return it == switches_.end() ? std::span<const Address>{} : it->second; }

Search::Search(GameProcess& game, Menu& menu, Pads& pads, Log log, std::filesystem::path folder, double seconds)
    : game_(game), menu_(menu), pads_(pads), log_(std::move(log)), begin_(clockSeconds()), end_(begin_ + seconds), enough_(seconds * .35), trying_(folder / "trying.json"), burntFile_(folder / "burnt.json"), caves_(game) {
    const auto load = [&](const std::filesystem::path& file) {
        std::ifstream in(file, std::ios::binary); const std::string text{std::istreambuf_iterator<char>(in), {}};
        if (!text.empty()) for (const Json all = Json::parse(text); const Json& q : all.array()) if (q.array().size() == 2) burnt_.emplace(q.array()[0].text(), static_cast<int>(q.array()[1].number()));
    };
    load(burntFile_);
    if (!std::filesystem::exists(trying_)) return;
    load(trying_); std::string text; for (const auto& [where, reg] : burnt_) text += std::format("{}[{}, {}]", text.empty() ? "[" : ", ", quoted(where), reg);
    std::ofstream(burntFile_, std::ios::binary) << (text.empty() ? "[" : text) << "]"; std::filesystem::remove(trying_);
    log_(std::format("the last search ended in the middle of a test: its {} places come last now", burnt_.size()));
}

double Search::passed() const { return clockSeconds() - begin_; }
bool Search::late() const { return clockSeconds() >= end_; }
double Search::when(const Point& p) const { const auto it = order_.find(p.at); return it == order_.end() ? 1e9 : it->second; }
bool Search::isBurnt(const Point& p) { return burnt_.contains({game_.where(p.at), p.reg}); }
bool Search::closeEnough(const WorkingPlace& q, bool mustLast) { return asb::icons::close(q, canAnswer(), oneIcon_, passed(), enough_, mustLast); }
std::size_t Search::close(bool mustLast) { return static_cast<std::size_t>(std::ranges::count_if(chain_, [&](const WorkingPlace& q) { return closeEnough(q, mustLast); })); }
Bytes Search::firstBytes(const Addresses& places) const { Bytes out; out.reserve(places.size()); for (const Address a : places) out.push_back(code_->bytes(a, 1)[0]); return out; }

std::string Search::names(const Points& points) {
    std::string out; for (const Point& p : points) out += std::format("{}{} {}/{} {:#x}->{:#x}", out.empty() ? "" : " + ", game_.where(p.at), RegisterNames[static_cast<std::size_t>(p.reg)], p.width, p.from, p.to);
    return out;
}

std::vector<std::int64_t> Search::runs(const Addresses& places, const Bytes& original, const Action& action, double from, double most, bool deep) {
    const Busy busy(menu_.busy); return traps_->run(places, original, action, from, most, deep);
}
Traps::Shots Search::shot(const Addresses& places, const Bytes& original, const Action& action, double from, double most, std::size_t times) {
    const Busy busy(menu_.busy); return traps_->shot(places, original, action, from, most, times);
}

// ---- how the pads are used

void Search::be(Pad side) { if (std::abs(menu_.icons().xbox - wanted(side)) > .2) menu_.sure(side); }
void Search::tour() { for (const Pad side : {Pad::DualSense, Pad::Xbox, Pad::DualSense, Pad::Xbox}) menu_.to(side); }
Search::Action Search::turn(Pad side) { be(side == Pad::Xbox ? Pad::DualSense : Pad::Xbox); return [this, side] { menu_.to(side); }; }
Search::Action Search::again() { patient([&] { menu_.to(Pad::Xbox); }); return [this] { menu_.to(Pad::DualSense); }; }
std::array<Pad, 2> Search::sides(int) { return menu_.random() & 1 ? std::array{Pad::Xbox, Pad::DualSense} : std::array{Pad::DualSense, Pad::Xbox}; }

std::pair<Bytes, Bytes> Search::blocks(const Addresses& places, const Bytes& original) {
    Bytes hold(places.size()), change(places.size()); const auto note = [](Bytes& into, const std::vector<std::int64_t>& first) { for (std::size_t i = 0; i < into.size(); ++i) into[i] |= first[i] >= 0; };
    for (const Pad side : {Pad::DualSense, Pad::Xbox}) { be(side); note(hold, runs(places, original, {}, .2, 1.5)); note(change, runs(places, original, turn(side == Pad::Xbox ? Pad::DualSense : Pad::Xbox), .2, 1.5)); }
    return {std::move(hold), std::move(change)};
}

// ---- which places have a register that tells the pads apart?

// The readings of one kind of places: those that run all the time, or those that only run when the pad changes.
class Search::Sample {
public:
    Sample(Search& s, Addresses places, bool always) : s_(s), places_(std::move(places)), original_(s.firstBytes(places_)), keep_(places_.size()), always_(always), stacks_(places_.size()) {
        std::iota(keep_.begin(), keep_.end(), std::size_t{0}); for (Side& q : side_) { q.value.resize(places_.size()); q.same.assign(places_.size(), {}); q.times.resize(places_.size()); for (auto& w : q.same) w.fill(7); }
        high_.resize(places_.size());
    }

    void read(int round, Pad side) {
        const std::size_t times = keep_.size() > 8000 ? 3 : 16; Addresses places; Bytes original; for (const std::size_t i : keep_) { places.push_back(places_[i]); original.push_back(original_[i]); }
        for (int again = 0; again < 1 + round / 2 && !places.empty(); ++again) {
            Traps::Shots shots;
            if (always_) { s_.be(side); shots = s_.shot(places, original, {}, .12, 1.2, times); }
            else {
                const Action go = s_.turn(side); shots = s_.shot(places, original, go, .25, 1.2, times);
                if (std::abs(s_.menu_.icons().xbox - wanted(side)) > .2) continue; // the press was lost
                std::vector<std::pair<std::int64_t, std::size_t>> first; for (std::size_t i = 0; i < places.size(); ++i) if (shots.first[i]) first.emplace_back(shots.first[i], i);
                std::ranges::sort(first); for (std::size_t i = 0; i < first.size(); ++i) { auto& q = s_.ranks_[places[first[i].second]]; q.first += static_cast<double>(i); ++q.second; } // who came first?
            }
            Side& q = side_[static_cast<std::size_t>(side)];
            for (std::size_t i = 0; i < places.size(); ++i) for (std::size_t t = 0; t < times && shots.ran(i, t); ++t) add(q, keep_[i], shots.at(i, t));
        }
    }

    // Only what can still tell them apart goes into the next round.
    void narrow() { std::erase_if(keep_, [&](std::size_t i) { for (int r = 0; r < 16; ++r) for (std::size_t w = 0; w < 3; ++w) if (differs(i, r, w)) return false; return true; }); }

    void finish(const std::vector<Range>& soundStacks) {
        for (std::size_t i = 0; i < places_.size(); ++i) if (std::ranges::any_of(stacks_[i], [&](Address page) { return std::ranges::any_of(soundStacks, [&](const Range& r) { return page >= (r.begin & ~Address{4095}) && page < r.end; }); })) s_.sound_.insert(places_[i]);
        for (const std::size_t i : keep_) for (int r = 0; r < 16; ++r) {
            if (r == kStackPointer) continue;
            for (std::size_t w = 0; w < 3; ++w) {
                if (w && high_[i] >> r & 1) break; // an address: half of another one would crash the game
                if (!differs(i, r, w)) continue;
                const std::uint64_t ps = value(Pad::DualSense, i, r, w), xbox = value(Pad::Xbox, i, r, w);
                if (!w && besideStack(ps, value(Pad::DualSense, i, kStackPointer, 0)) && besideStack(xbox, value(Pad::Xbox, i, kStackPointer, 0))) break; // a place on the stack
                if (!w && std::max(ps, xbox) >= 1ull << 31) continue; // does not fit into the instruction: 32 bits are tried next
                s_.points_.push_back({places_[i], r, kWidths[w], ps, xbox, always_}); break;
            }
        }
    }

private:
    struct Side { std::vector<Traps::Registers> value; std::vector<std::array<std::uint8_t, 16>> same; std::vector<int> times; }; // the first value, was it always the same (a bit for each width), how often seen
    static bool besideStack(std::uint64_t v, std::uint64_t stack) { return (v > stack ? v - stack : stack - v) < 1 << 20; }
    void add(Side& q, std::size_t i, const Traps::Registers& now) {
        if (!q.times[i]++) q.value[i] = now;
        else for (std::size_t r = 0; r < 16; ++r) for (std::size_t w = 0; w < 3; ++w) if ((now[r] ^ q.value[i][r]) & maskOf(kWidths[w])) q.same[i][r] &= static_cast<std::uint8_t>(~(1u << w));
        for (std::size_t r = 0; r < 16; ++r) high_[i] |= static_cast<std::uint16_t>((now[r] >> 32 != 0) << r);
        const Address page = now[kStackPointer] & ~Address{4095}; if (std::ranges::find(stacks_[i], page) == stacks_[i].end()) stacks_[i].push_back(page);
    }
    [[nodiscard]] std::uint64_t value(Pad side, std::size_t i, int r, std::size_t w) const { return side_[static_cast<std::size_t>(side)].value[i][static_cast<std::size_t>(r)] & maskOf(kWidths[w]); }
    // The same in every reading of a pad (two at least), and not the same for both.
    [[nodiscard]] bool differs(std::size_t i, int r, std::size_t w) const {
        for (const Side& q : side_) if (q.times[i] < 2 || !(q.same[i][static_cast<std::size_t>(r)] >> w & 1)) return false;
        return value(Pad::Xbox, i, r, w) != value(Pad::DualSense, i, r, w);
    }

    Search& s_;
    Addresses places_;
    Bytes original_;
    std::vector<std::size_t> keep_;
    bool always_;
    std::array<Side, 2> side_;
    std::vector<std::uint16_t> high_;          // registers that held more than 32 bits
    std::vector<std::vector<Address>> stacks_; // the pages its stack pointer was seen in
};

void Search::places() {
    code_ = std::make_unique<Code>(game_); Code& c = *code_; std::size_t bytes = 0; for (const auto& p : c.parts()) bytes += p.bytes.size();
    log_(std::format("{} functions in {} MB of code", c.functions().size(), bytes >> 20));
    const auto real = [&](Addresses a) { std::erase_if(a, [&](Address x) { return c.bytes(x, 1).empty() || c.bytes(x, 1)[0] == 0xCC; }); return a; };
    Addresses a = real(c.whole()); traps_ = std::make_unique<Traps>(game_, c); const auto first = runs(a, firstBytes(a), [&] { tour(); }, .6, 3, true); const auto stack = traps_->stack(); std::set<Address> up = c.callers(stack);
    Addresses ran; for (std::size_t i = 0; i < a.size(); ++i) if (first[i] >= 0) { ran.push_back(a[i]); up.erase(a[i]); }
    const std::size_t functions = ran.size(); ran.insert(ran.end(), up.begin(), up.end()); c.walk(ran);
    a.assign(c.heads().begin(), c.heads().end()); std::ranges::sort(a); a = real(std::move(a)); const auto [hold, change] = blocks(a, firstBytes(a));
    std::map<Address, bool> kind; std::size_t count = 0; // place -> runs all the time (true) or only when the pad changes
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (!hold[i] && !change[i]) continue;
        ++count; kind[a[i]] = hold[i]; const auto block = c.block(a[i]);
        for (std::size_t k = 0; k + 1 < block.size(); ++k) if (block[k].kind == Code::Step::Kind::Call || block[k].loads) kind[block[k + 1].address] = hold[i];
    }
    log_(std::format("{} functions and {} of {} blocks run in this menu, {:.1f} s", functions, count, a.size(), passed()));
    std::vector<std::unique_ptr<Sample>> kinds;
    for (const bool always : {true, false}) { Addresses q; for (const auto& [at, h] : kind) if (h == always) q.push_back(at); q = real(std::move(q)); if (!q.empty()) kinds.push_back(std::make_unique<Sample>(*this, std::move(q), always)); }
    for (int round = 0; round < 3; ++round) { // both kinds of places for one pad, then for the other: a change of the pad can take seconds (Replug)
        for (const Pad side : sides(round)) for (const auto& q : kinds) q->read(round, side);
        if (round) for (const auto& q : kinds) q->narrow();
    }
    const auto stacks = game_.soundStacks(menu_.window()); for (const auto& q : kinds) q->finish(stacks);
    log_(std::format("{} registers tell the pads apart, {:.1f} s", points_.size(), passed()));
}

// ---- the exchange

// All points together, several registers at one place in one piece, no jump over another.
std::vector<CodeChange> Search::change(const Points& points, bool bothWays) {
    std::map<Address, std::vector<Exchange>> by; Address end = 0; caves_.fresh();
    for (const Point& p : points) by[p.at].push_back({p.reg, p.width, static_cast<std::uint32_t>(p.from), static_cast<std::uint32_t>(p.to)});
    for (auto it = by.begin(); it != by.end();) { if (it->first < end) it = by.erase(it); else { end = it->first + caves_.fits(it->first, code_->heads()).size(); ++it; } }
    return caves_.build(by, code_->heads(), bothWays);
}

void Search::put(const std::vector<CodeChange>& code) { if (!code.empty()) game_.change(code); }
void Search::back(const std::vector<CodeChange>& code) { if (!code.empty() && game_.running()) game_.change(code, true); }

void Search::remember(const Points& points) {
    std::string text; for (const Point& p : points) text += std::format("{}[{}, {}]", text.empty() ? "[" : ", ", quoted(game_.where(p.at)), p.reg);
    std::ofstream(trying_, std::ios::binary) << text << "]";
}
void Search::forget() const { std::error_code none; std::filesystem::remove(trying_, none); }

Search::Outcome Search::trial(const Points& points, bool spread, bool ask) {
    const auto code = change(points); ++tests_;
    if (code.empty()) return {};
    if (spread || stale_) menu_.sure(Pad::Xbox); else be(Pad::Xbox);
    stale_ = true; Outcome out; remember(points);
    during(code, [&] {
        menu_.to(Pad::DualSense, .05); double q = 1;
        for (int i = 0; i < 2; ++i) { // the icons are Xbox still: a place that does nothing shows quickly
            for (const double t = clockSeconds(); q > .2 && clockSeconds() - t < menu_.settle + .06;) q = menu_.icons().xbox;
            if (q > .2) menu_.to(Pad::DualSense, 0.);
        }
        if (q > .2) q = menu_.icons().xbox;
        if (spread) out.behind = behind(code);
        if (spread || (ask && q > .8 && menu_.answerKey().empty())) out.hears = menu_.answers();
        out.icons = q;
    });
    if (!game_.alive(menu_.window())) throw Lost();
    stale_ = out.icons > .2; forget();
    if (spread) { menu_.sure(Pad::Xbox, .05); menu_.sure(Pad::DualSense); } // an effect only counts when it goes away with the change
    else if (out.hears == false) out.icons = -1; // the icons are Xbox because the game no longer hears the DualSense
    return out;
}

// Icons that never move: false, the exchange only keeps the game from noticing which pad it is, and the icons stay what they were; after a launch PlayStation. Nothing = the exchange does
// nothing for the Xbox pad, and chosen() does not know either. Only for a single place: two on the same way would take back each other's exchange.
std::optional<bool> Search::swapped(const Points& points) {
    const auto code = change(points, true); ++tests_;
    if (code.empty()) return std::nullopt;
    if (menu_.icons().xbox > .2) { menu_.sure(Pad::Xbox, .05); menu_.sure(Pad::DualSense); }
    stale_ = true; bool plain = false, works = false; remember(points);
    const auto becomes = [&](double want, double most) { for (const double t = clockSeconds();;) { if (std::abs(menu_.icons().xbox - want) < .2) return true; if (clockSeconds() - t >= most) return false; } };
    during(code, [&] {
        menu_.to(Pad::Xbox); plain = becomes(1, .06); menu_.to(Pad::DualSense, .05);
        if (plain) { works = !becomes(0, 2 * menu_.settle + .1); return; }
        works = becomes(1, menu_.settle + .1);
        if (!works) { menu_.to(Pad::DualSense, 0.); works = becomes(1, menu_.settle + .1); }
    });
    if (!game_.alive(menu_.window())) throw Lost();
    forget();
    if (plain) return chosen(points);
    if (works || menu_.quick == kLongPress) return works;
    return patient([&] { return swapped(points); });
}

// As at the next launch: the icons were PlayStation before the exchange. Now a key brings the icons of the keyboard, and the DualSense the ones the game chooses for it: Xbox, true; still
// PlayStation, false (Phantom Blade Zero: a number it does not know any more, and it keeps the pad it had). Nothing = no such key in this menu.
std::optional<bool> Search::chosen(const Points& points) {
    if (menu_.answerKey().empty()) return std::nullopt;
    menu_.sure(Pad::Xbox, .05); menu_.sure(Pad::DualSense);
    const Picture before = menu_.eye().grab(); const auto code = change(points); ++tests_; stale_ = true; std::optional<bool> out; remember(points);
    during(code, [&] {
        if (!menu_.keyboard(before) && !menu_.keyboard(before)) return; // no keyboard icons this time
        const double t = clockSeconds(); menu_.to(Pad::DualSense);
        while (!(out = menu_.icons().xbox > .8).value() && clockSeconds() - t < 2 * menu_.settle + .5) menu_.to(Pad::DualSense, 0.);
    });
    if (!game_.alive(menu_.window())) throw Lost();
    forget(); return out;
}

// The same value where it turned up first: the game may compare it with the one before it gets to p, and come here only when it is another one. The first place of each function that has it
// counts, p's own function first, then the ones that ran first of all.
std::vector<Points> Search::sooner(const Point& p) {
    Points before; for (const Point& q : usable_) if (pairOf(q) == pairOf(p) && !q.always && when(q) < when(p)) before.push_back(q);
    std::ranges::stable_sort(before, {}, [&](const Point& q) { return when(q); }); std::set<Address> seen; std::erase_if(before, [&](const Point& q) { return !seen.insert(rules_->functionOf(q.at)).second; });
    const Address own = rules_->functionOf(p.at); std::ranges::stable_partition(before, [&](const Point& q) { return rules_->functionOf(q.at) == own; });
    if (before.size() > 8) before.resize(8);
    for (const Point& q : before) {
        if (late() || !asked_.insert(q).second) continue;
        const auto r = swapped({q}); log_(std::format("    sooner: {} {}{}", game_.where(q.at), RegisterNames[static_cast<std::size_t>(q.reg)], itself(r)));
        if (r == true) return {{q}};
    }
    return {};
}

// The game compares something there to find out which pad it is; what it makes of it runs right after. Numbers that look like places in memory come last.
std::vector<Points> Search::nearby(const Points& points) {
    double t = 0; for (const Point& p : points) t = std::max(t, when(p));
    Points after; for (const Point& q : usable_) if (const auto it = order_.find(q.at); !q.always && it != order_.end() && t < it->second) after.push_back(q);
    std::ranges::stable_sort(after, {}, [&](const Point& q) { return when(q); }); if (after.size() > 240) after.resize(240);
    const auto risky = [](const Point& q) { return q.biggest() >> 32 != 0 || (q.from % 8 == 0 && q.to % 8 == 0 && q.biggest() > 8); }; std::vector<Points> out;
    for (const bool kind : {false, true}) {
        Points part; std::ranges::copy_if(after, std::back_inserter(part), [&](const Point& q) { return risky(q) == kind; });
        for (std::size_t i = 0; i < part.size(); i += 60) { const auto more = layers(Points(part.begin() + static_cast<std::ptrdiff_t>(i), part.begin() + static_cast<std::ptrdiff_t>(std::min(part.size(), i + 60))), [&](Address a) { return caves_.fits(a, code_->heads()); }); out.insert(out.end(), more.begin(), more.end()); }
    }
    return out;
}

Points Search::behind(const std::vector<CodeChange>& code) {
    const auto covered = [&](Address a) { return std::ranges::any_of(code, [&](const CodeChange& c) { return a >= c.address && a < c.address + c.before.size(); }); }; Points out;
    for (const bool always : {true, false}) {
        Points points; std::ranges::copy_if(points_, std::back_inserter(points), [&](const Point& p) { return p.always == always && !covered(p.at); }); Addresses a; for (const Point& p : points) a.push_back(p.at);
        if (a.empty()) continue;
        std::ranges::sort(a); a.erase(std::ranges::unique(a).begin(), a.end());
        const Action go = always ? Action{} : again(); // these run only when the pad changes
        const auto shots = shot(a, firstBytes(a), go, always ? .15 : .25);
        for (const Point& p : points) { const auto i = static_cast<std::size_t>(std::ranges::lower_bound(a, p.at) - a.begin()); if (shots.ran(i) && (shots.at(i)[static_cast<std::size_t>(p.reg)] & maskOf(p.width)) == p.to) out.push_back(p); }
    }
    return out;
}

// ---- the hunt

void Search::hunt() {
    { // is there only one icon on this screen?
        const Bytes& mask = menu_.eye().mask(); const Picture& p = menu_.eye().grab(); std::vector<int> xs, ys;
        for (int y = 0; y < p.height; ++y) for (int x = 0; x < p.width; ++x) { const std::size_t i = (static_cast<std::size_t>(y) * static_cast<std::size_t>(p.width) + static_cast<std::size_t>(x)) * 4; if (mask[i] | mask[i + 1] | mask[i + 2]) { ys.push_back(y); xs.push_back(x); } }
        const auto middle = [](std::vector<int> v) { const auto half = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2); std::ranges::nth_element(v, half); return *half; };
        if (!xs.empty()) { const int mx = middle(xs), my = middle(ys); std::size_t n = 0; for (std::size_t i = 0; i < xs.size(); ++i) n += std::max(std::abs(xs[i] - mx), std::abs(ys[i] - my)) < p.height / 20; oneIcon_ = static_cast<double>(n) > .9 * static_cast<double>(xs.size()); }
        if (oneIcon_) log_("there is only one icon on this screen");
    }
    view_ = std::make_unique<GameView>(*code_); rules_ = std::make_unique<ValueRules>(*view_, [&](Address a) { return game_.mapped(a); });
    for (const auto& [at, q] : ranks_) order_[at] = q.first / q.second;
    const Fits fits = [&](Address a) { return caves_.fits(a, code_->heads()); }; Findings known; Points used, loud; std::size_t lead = 0;
    for (const Point& p : points_) if (rules_->alive(p.at, p.reg)) used.push_back(p);
    for (const Point& p : used) {
        const Use use = rules_->use(p); known.uses[p] = use; lead += use == Use::Place;
        if (use == Use::Place || fits(p.at).empty() || caves_.end(p.at, code_->heads())) continue;
        (sound_.contains(p.at) ? loud : usable_).push_back(p);
    }
    known.order = order_; known.oneIcon = oneIcon_; known.alone = alone_; if (!burnt_.empty()) known.burnt = [&](const Point& p) { return isBurnt(p); };
    if (!usable_.empty()) known.room = caves_.left(usable_[0].at);
    Groups found = rules_->groups(usable_, known, fits, least);
    if (found.tests.empty() && !usable_.empty()) log_("no room for added code near the code of this game: nothing can be exchanged");
    for (std::size_t i = 0; i < loud.size(); i += 6) found.tests.emplace_back(loud.begin() + static_cast<std::ptrdiff_t>(i), loud.begin() + static_cast<std::ptrdiff_t>(std::min(loud.size(), i + 6)));
    std::string often; for (std::size_t i = 0; i < std::min<std::size_t>(8, found.pairs.size()); ++i) often += std::format("{}{:#x}->{:#x} {}", i ? ", " : "", found.pairs[i][0].from, found.pairs[i][0].to, found.pairs[i].size());
    log_(std::format("{} of them are put to use there, {} lead to places in memory and stay as they are, {} can be exchanged, {} belong to the sound and come last, {} pairs of values in {} groups, {:.1f} s; {}{} only when the pad changes; most often {}",
        used.size(), lead, usable_.size(), loud.size(), found.pairs.size(), found.tests.size(), passed(), found.later ? std::format("{} may be numbers of the devices and come late, ", found.later) : "", std::ranges::count(usable_, false, &Point::always), often));
    std::deque<Points> todo(found.tests.begin(), found.tests.end());
    while (!todo.empty()) {
        Points group = std::move(todo.front()); todo.pop_front(); double q = 0;
        while (true) {
            if (late()) { log_("  time is over"); return; }
            std::erase_if(group, [&](const Point& p) { return banned_.contains(pairOf(p)); });
            if (group.empty() || (q = trial(group, false, true).icons) >= 0) break;
            const Point one = deafener(group, [&](const Points& p) { return trial(p, false, true).icons; });
            log_(std::format("  {} places, {}: the game no longer hears the pad because of {} {} {:#x}->{:#x}: these values are left out", group.size(), values(group), game_.where(one.at), RegisterNames[static_cast<std::size_t>(one.reg)], one.from, one.to)); banned_.insert(pairOf(one));
        }
        if (!group.empty() && q > .1) log_(std::format("  {} places, {}: icons {:.2f}", group.size(), values(group), q));
        if (!group.empty() && q > .8) explore(group);
        if (!group.empty() && q > .1 && q <= .8) { const auto parts = halves(group); todo.insert(todo.begin(), parts.begin(), parts.end()); }
        if (close() || (passed() > enough_ && close(false))) return; // else: the whole game follows, the triggers too, perhaps; there may be something closer to the icons
    }
}

// Where the value comes to each function first: handed over by another one, or just read. In the real games the answer was nearly always such a place, and there are few of them. In the
// order in which they ran: halving takes the end first, closest to the icons. When that one only keeps the icons as they are, sooner() goes to the beginning.
Points Search::births(const Points& points) {
    if (points.size() < 8 || std::ranges::any_of(points, [&](const Point& p) { return pairOf(p) != pairOf(points[0]); })) return {};
    Points out = points; std::ranges::stable_sort(out, {}, [&](const Point& p) { return when(p); }); std::set<Address> seen;
    std::erase_if(out, [&](const Point& p) { return !seen.insert(rules_->functionOf(p.at)).second; }); return out.size() > 1 && static_cast<double>(out.size()) < .7 * static_cast<double>(points.size()) ? out : Points{};
}

// The working places of a group: behind each one found (towards the icons) and beside it (towards the game's own pad type).
void Search::explore(const Points& group) {
    std::vector<Points> todo{group}; std::set<Point> done; bool first = true; int whole = 0;
    const Trial test = [&](const Points& p) { return trial(p).icons; }; const Fits fits = [&](Address a) { return caves_.fits(a, code_->heads()); };
    const auto inFront = [&](std::vector<Points> more) { more.insert(more.end(), todo.begin(), todo.end()); todo = std::move(more); };
    while (!todo.empty() && !late() && (passed() < enough_ ? close() < 2 : !close(false))) {
        Points points = std::move(todo.front()); todo.erase(todo.begin()); std::erase_if(points, [&](const Point& p) { return done.contains(p) || banned_.contains(pairOf(p)); });
        Points key = sorted(points); const Points born = births(points); std::optional<Point> head;
        for (std::size_t i = 0; i < std::min<std::size_t>(3, born.size()) && !head && chain_.empty(); ++i) if (swapped({born[i]}) == true) head = born[i]; // where the value comes from: the ones after it may only keep what the game has made of it
        if (head) { inFront({born, points}); points = {*head}; key = points; first = true; }
        else if (!born.empty() && !tried_.contains(sorted(born)) && test(born) > .8) { inFront({points}); points = born; key = sorted(born); first = true; }
        else if (!born.empty()) tried_.insert(sorted(born));
        if (points.empty() || tried_.contains(key) || (!first && test(points) <= .8)) { tried_.insert(key); continue; }
        first = false; tried_.insert(key);
        const Points few = fewest(points, test, Deadline(std::chrono::duration_cast<Deadline::duration>(std::chrono::duration<double>(end_))), close() > 0, chain_.empty() ? 1000 : 14);
        if (few.empty()) continue; // several places together (inlined copies) are only of interest while there is nothing better
        WorkingPlace q; q.points = few; Outcome now = trial(few, true); q.icons = now.icons; q.hears = now.hears;
        if (q.icons > .8 && few.size() == 1) q.anew = swapped(few);
        if (q.anew == true && !ways_.empty()) q.hears = true;
        if ((!kin_.empty() || !ways_.empty()) && q.icons > .8 && q.hears != false && q.anew != false) q.wrong = wrong(few);
        std::set<std::pair<Address, int>> twin; for (const Point& p : few) twin.emplace(rules_->functionOf(p.at), p.reg);
        for (const Point& p : points) { const Address f = rules_->functionOf(p.at); if (twin.contains({f, p.reg}) || (q.anew == false && pairOf(p) == pairOf(few[0]) && f == rules_->functionOf(few[0].at))) done.insert(p); }
        q.where = names(few); q.kind = menu_.kind; q.share = static_cast<double>(now.behind.size()) / static_cast<double>(std::max<std::size_t>(1, points_.size()));
        log_(std::format("  {}: icons {:.2f}, {} of {} other registers follow{}{}{}, {:.1f} s, {} tests", q.where, q.icons, now.behind.size(), points_.size(), said(q.hears), itself(q.anew), said(q.wrong), passed(), tests_));
        if (q.hears == false && few.size() == 1) { banned_.insert(pairOf(few[0])); inFront({points}); } // a number of the device, a loop over the devices ...
        if (q.icons <= .8) continue;
        std::set<std::pair<Address, int>> after; for (const Point& p : now.behind) after.emplace(p.at, p.reg);
        q.after.assign(after.begin(), after.end()); chain_.push_back(q); Points rest, aside, on;
        for (const Point& p : usable_) if (after.contains({p.at, p.reg}) && std::ranges::any_of(few, [&](const Point& x) { return pairOf(x) == pairOf(p); }) && !contains(points, p)) rest.push_back(p); // down the chain the same value turns up in other groups too
        whole += q.share > .5 && !head;
        if (whole > 1 && !close(false)) return; // the whole game follows, twice: the other groups are closer to the icons
        const auto early = q.anew == false && !close(false) ? sooner(few[0]) : std::vector<Points>{};
        if (q.anew == false) inFront(nearby(few));
        if (q.anew == false && early.empty() && std::ranges::count_if(chain_, [&](const WorkingPlace& p) { return p.anew == false && pairOf(p.points[0]) == pairOf(few[0]); }) == 3) { // in the real games the right one came first, second or third
            banned_.insert(pairOf(few[0])); log_(std::format("  {:#x}->{:#x}: three places that only keep the icons, the rest of these is left out", few[0].from, few[0].to));
        }
        for (const Point& p : points) (after.contains({p.at, p.reg}) ? on : aside).push_back(p);
        std::vector<Points> next = layers(rest, fits); if (next.size() > 1) next.resize(1);
        if (!lasting(q, oneIcon_)) inFront({aside, on}); // a number of a text or an object: what it was made from is a small one, and comes before it
        else if (q.anew != false && (q.share > .5 || q.wrong != Wrong::Nothing)) { next.insert(next.begin(), on); inFront(next); todo.push_back(aside); } // the whole game follows: on towards the icons first
        else { todo.push_back(aside); todo.push_back(on); todo.insert(todo.end(), next.begin(), next.end()); } // the same register elsewhere in the same function is no news (done)
        inFront(early);
    }
}

// An answer is there. Is there also a function that everybody asks which pad it is? Changed at its end it is right for everybody who asks, also on screens that are not open now (Metro 2033
// Redux: 21 pieces of code draw icons, a menu shows three of them). The ends of functions are only tried here: in hunt() they brought groups to the front that work only together, and the time was gone.
void Search::higher() {
    if (late() || std::ranges::none_of(chain_, [&](const WorkingPlace& q) { return good(q, canAnswer()); })) return;
    std::set<std::pair<Address, int>> done; for (const WorkingPlace& q : chain_) for (const Point& p : q.points) done.emplace(p.at, p.reg);
    auto all = answerers(); all.resize(std::min<std::size_t>(all.size(), !wakeKey_.empty() || menu_.answerPress() ? 5 : 12)); // a test takes longer there
    for (const Ask& ask : all) {
        if (late() || std::ranges::any_of(ask.ends, [&](const Point& p) { return done.contains({p.at, p.reg}); }) || trial(ask.ends).icons <= .8) continue;
        WorkingPlace q; q.points = ask.ends; const Outcome now = trial(ask.ends, true); q.icons = now.icons; q.hears = now.hears; q.where = names(ask.ends); q.kind = menu_.kind; q.asked = ask.times;
        if ((!kin_.empty() || !ways_.empty()) && q.icons > .8 && q.hears != false) q.wrong = wrong(ask.ends);
        q.share = static_cast<double>(now.behind.size()) / static_cast<double>(std::max<std::size_t>(1, points_.size())); for (const Point& p : now.behind) q.after.emplace_back(p.at, p.reg);
        log_(std::format("  {}: the end of a function that {} of the places here ask: icons {:.2f}, {} of {} other registers follow{}{}, {:.1f} s, {} tests", q.where, ask.times, q.icons, now.behind.size(), points_.size(), said(q.hears), said(q.wrong), passed(), tests_));
        if (q.icons > .8 && q.hears != false) chain_.push_back(std::move(q));
    }
}

// Functions whose answer tells the pads apart, those that most places ask first. While the DualSense is active each one may only ever give the answer of one of the two pads, and a function
// that just reads something from an object must read it from one object only: otherwise somebody else uses it as well.
std::vector<Search::Ask> Search::answerers() {
    std::map<Point, Address> calls; Addresses a;
    for (const Point& p : usable_) {
        if (p.reg != kResult) continue;
        const auto r = view_->region(p.at) ? view_->region(p.at) : rules_->leaf(p.at);
        if (!r) continue;
        const auto& steps = rules_->body(r->begin, r->end).steps(); const auto it = std::ranges::find(steps, p.at, &Step::next);
        if (it != steps.end() && it->kind == Kind::Call) { calls[p] = it->at; a.push_back(it->at); }
    }
    if (calls.empty()) return {};
    const auto position = [](const Addresses& in, Address x) { return static_cast<std::size_t>(std::ranges::lower_bound(in, x) - in.begin()); }; const auto tidy = [](Addresses& v) { std::ranges::sort(v); v.erase(std::ranges::unique(v).begin(), v.end()); };
    tidy(a); auto shots = shot(a, firstBytes(a), again(), .25); std::map<Address, Points> by;
    for (const auto& [p, x] : calls) { const std::size_t i = position(a, x); if (const auto f = target(x, shots.ran(i) ? &shots.at(i) : nullptr)) by[*f].push_back(p); }
    std::vector<Ask> out, good;
    for (const auto& [f, points] : by) {
        if (std::ranges::all_of(points, [&](const Point& p) { return rules_->number(p, alone_); })) continue;
        auto area = view_->region(f); if (!area || area->begin != f) area = rules_->leaf(f);
        if (!area || f >= area->end) continue;
        const Body& body = rules_->body(f, area->end); Ask ask{f, static_cast<int>(points.size()), {}, false}; std::map<std::tuple<int, std::uint64_t, std::uint64_t>, int> kinds; for (const Point& p : points) ++kinds[{p.width, p.from, p.to}];
        const auto [width, from, to] = std::ranges::max_element(kinds, {}, [](const auto& q) { return q.second; })->first; const bool always = std::ranges::all_of(points, &Point::always); bool fine = true;
        for (const Step& s : body.steps()) if (s.verb == Verb::Ret) { ask.ends.push_back({s.at, kResult, width, from, to, always}); fine = fine && !caves_.fits(s.at, code_->heads()).empty() && !burnt_.contains({game_.where(s.at), kResult}); }
        ask.reads = body.steps().size() <= 4 && std::ranges::any_of(body.steps(), [](const Step& s) { return s.kind == Kind::Plain && s.read >> kFirstArgument & 1; });
        if (fine && !ask.ends.empty() && ask.ends.size() <= 4) out.push_back(std::move(ask));
    }
    if (out.empty()) return {};
    a.clear(); for (const Ask& q : out) for (const Point& p : q.ends) a.push_back(p.at);
    tidy(a); shots = shot(a, firstBytes(a), again(), .25, 1.2, 16);
    for (Ask& q : out) {
        bool ran = false, fine = true; std::set<std::uint64_t> objects;
        for (const Point& p : q.ends) { const std::size_t i = position(a, p.at); for (std::size_t t = 0; t < shots.times && shots.ran(i, t); ++t) { const auto& r = shots.at(i, t); const std::uint64_t v = r[kResult] & maskOf(p.width); ran = true; fine = fine && (v == p.from || v == p.to); objects.insert(r[kFirstArgument]); } }
        if (ran && fine && (!q.reads || objects.size() == 1)) good.push_back(std::move(q));
    }
    const auto place = [&](const Ask& q) { const auto it = order_.find(q.function); return std::pair(-q.times, it == order_.end() ? 1e9 : it->second); }; std::ranges::stable_sort(good, {}, place);
    log_(std::format("{} functions give an answer that tells the pads apart, {} of them can be changed at their end", by.size(), good.size())); return good;
}

// Where the call goes; registers: at that moment, none when it did not run.
std::optional<Address> Search::target(Address call, const Traps::Registers* registers) {
    const Disassembler disassembler; const auto value = [&](Address a) { const Bytes b = game_.read(a, 8); std::uint64_t v = 0; if (b.size() == 8) std::memcpy(&v, b.data(), 8); return v; };
    const auto one = [&](Address at) { std::optional<Instruction> out; disassembler.each(code_->bytes(at, 16), at, [&](const Instruction& q) { out = q; return false; }); return out; };
    const auto held = [&](x86_reg r) -> std::uint64_t { const int f = r == X86_REG_INVALID ? NoRegister : familyOf(r); return f == NoRegister ? 0 : (*registers)[static_cast<std::size_t>(f)]; };
    const auto q = one(call); if (!q || q->operands().empty()) return std::nullopt;
    const cs_x86_op& o = q->operands()[0]; Address f = 0;
    if (o.type == X86_OP_IMM) f = static_cast<Address>(o.imm);
    else if (o.type == X86_OP_MEM && o.mem.base == X86_REG_RIP) f = value(q->end() + static_cast<Address>(o.mem.disp));
    else if (!registers) return std::nullopt;
    else f = o.type == X86_OP_REG ? held(o.reg) : value(held(o.mem.base) + held(o.mem.index) * static_cast<std::uint64_t>(o.mem.scale) + static_cast<Address>(o.mem.disp));
    for (int i = 0; i < 3 && code_->inside(f); ++i) { // a jump to the real one
        const auto j = one(f); if (!j || j->mnemonic != "jmp") break;
        const cs_x86_op& to = j->operands()[0]; f = to.type == X86_OP_IMM ? static_cast<Address>(to.imm) : to.type == X86_OP_MEM && to.mem.base == X86_REG_RIP ? value(j->end() + static_cast<Address>(to.mem.disp)) : 0;
    }
    return f && code_->inside(f) ? std::optional(f) : std::nullopt;
}

// ---- what the pad does on this screen, to compare with

// Which other kinds of input change the icons (in some games the stick and the buttons tell the game by ways of their own which pad speaks, Dying Light: The Beast), and what the left stick
// and the direction buttons move.
void Search::kindly() {
    {
        const Picture& p = menu_.eye().grab(); const int k = std::max(1, p.height / 540), width = p.width; const Bytes& still = menu_.eye().still(); const Bytes& mask = menu_.eye().mask();
        noise_ = cellsOf((p.height + k - 1) / k, (p.width + k - 1) / k, [&](int y, int x) { // what moved while nothing but the pads changed
            const std::size_t at = (static_cast<std::size_t>(y * k) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x * k)) * 4; for (std::size_t c = 0; c < 3; ++c) if (!still[at + c] && !mask[at + c]) return true;
            return false;
        });
    }
    const auto start = both();
    for (const auto& [back, go] : std::array<std::pair<std::string, std::string>, 2>{{{"dpad", "dpad_down"}, {"lstick", "lstick_down"}}}) {
        Stirred q = stir(go, back);
        if (q.what.count() < 4 && back == "lstick") q = stir(q.go, q.back); // the first press may only wake the pointer
        if (q.exact) fade_ = std::min(.7, 2 * slow_ + .2);
        if (q.what.count() >= 4) { const std::size_t much = q.exact ? q.what.count() : std::min(q.what.count(), stir(q.go, q.back).what.count()); if (much >= 4) ways_.push_back({q.go, q.back, q.exact ? std::optional(q.what) : std::nullopt, much}); }
        if (menu_.kind == back || menu_.kind == go) continue;
        const Picture before = menu_.eye().grab(); menu_.to(Pad::Xbox, menu_.settle + .05); const double a = menu_.icons().xbox; pads_.nudge(Pad::DualSense, q.go); sleepExactly(menu_.settle + .05); const double b = menu_.icons().xbox;
        const std::pair pressed{q.go, q.back}; home(before, &pressed);
        if (a > .8 && b < .2) kin_.push_back(pressed);
    }
    fade_ = std::min(.7, 2 * slow_ + .2); both(&start); menu_.level(); std::string inputs = menu_.kind, moves; for (const auto& q : kin_) inputs += ", " + q.first;
    for (const Way& w : ways_) moves += (moves.empty() ? "" : ", ") + w.go;
    log_(std::format("icons follow {}; the menu moves with {}", inputs, moves.empty() ? "neither the stick nor the buttons" : moves));
}

// What changes with a press and again with the way back, and never by itself: the cursor of a menu, or a pointer. At the edge of a menu only the second way moves it, then a third press
// brings it back. exact: does it come back exactly?
Search::Stirred Search::stir(std::string go, std::string back, double wait) {
    const Picture a = menu_.eye().grab(); sleepExactly(wait); Picture b = menu_.eye().grab(); noise_ = either(noise_, tiles(a, b)); Picture c = lean(go), d = lean(back);
    Grid what = without(asb::icons::both(tiles(b, c), tiles(c, d)), noise_);
    if (what.count() < 4 && without(tiles(c, d), noise_).count() >= 4) { b = std::move(c); c = std::move(d); d = lean(go); std::swap(go, back); what = without(asb::icons::both(tiles(b, c), tiles(c, d)), noise_); }
    const bool exact = same(b, what, .2); return {std::move(what), std::move(go), std::move(back), exact};
}

// Do the stick and the direction buttons still move something?
std::vector<bool> Search::moved() {
    std::vector<bool> out; for (const Way& w : ways_) out.push_back(static_cast<double>(stir(w.go, w.back, .05).what.count()) >= std::max(4., .2 * static_cast<double>(w.much)));
    return out;
}

// The picture with each pad; with the pictures from before both cursors go back to where they were. A game may keep one cursor for each pad (Phantom Blade Zero).
std::array<Picture, 2> Search::both(const std::array<Picture, 2>* before) {
    std::array<Picture, 2> out;
    for (const Pad side : {Pad::Xbox, Pad::DualSense}) { const auto i = static_cast<std::size_t>(side); menu_.to(side); if (before) home((*before)[i]); out[i] = menu_.eye().grab(); }
    return out;
}

// The cursor of the active pad goes back to where it was in the picture. pressed: the way that has just been pressed, as the first press after the other pad, which some games only take as a
// change of the pad. Where that did not work once it is not tried again: it took half of a search (Phantom Blade Zero, 2027-01-02).
void Search::home(const Picture& before, const std::pair<std::string, std::string>* pressed) {
    for (const Way& w : ways_) {
        if (!w.on) { if (pressed && pressed->first == w.go && pressed->second == w.back) lean(w.back); continue; } // a pointer: roughly is enough
        if (astray_ || same(before, *w.on)) continue;
        astray_ = true;
        for (const std::string& kind : {w.back, w.go, w.go}) { lean(kind); if (same(before, *w.on)) { astray_ = false; break; } }
    }
}

// Does the screen look like the picture there? The picture of a chosen thing can take a moment to fade in.
bool Search::same(const Picture& before, const Grid& on, double part) {
    const double t = clockSeconds();
    while (static_cast<double>(asb::icons::both(tiles(before, menu_.eye().grab()), on).count()) > part * static_cast<double>(on.count())) { if (clockSeconds() - t > fade_) return false; sleepExactly(.03); }
    slow_ = std::max(slow_, clockSeconds() - t); return true;
}

Picture Search::lean(const std::string& kind) {
    pads_.extra(inputOf(kind)); sleepExactly(kind.find("stick") != std::string::npos ? .2 : .1); pads_.extra({}); sleepExactly(std::max(.06, menu_.settle) + .08); return menu_.eye().grab();
}

// What does the change spoil?
Wrong Search::wrong(const Points& points) {
    const auto code = change(points); ++tests_; Wrong q = Wrong::Nothing; const auto before = both(); std::vector<bool> still; const auto all = [](const std::vector<bool>& v) { return std::ranges::all_of(v, [](bool b) { return b; }); };
    during(code, [&] {
        for (const auto& [go, back] : kin_) {
            menu_.to(Pad::Xbox, 0.); pads_.nudge(Pad::DualSense, go); sleepExactly(menu_.settle + .1); if (menu_.icons().xbox <= .8) q = Wrong::Icons;
            pads_.nudge(Pad::DualSense, back);
        }
        menu_.to(Pad::Xbox, 0.); menu_.to(Pad::DualSense, menu_.settle + .1); still = moved();
        if (!all(still)) { const auto once = moved(); for (std::size_t i = 0; i < still.size(); ++i) still[i] = still[i] || once[i]; }
    });
    if (!game_.alive(menu_.window())) throw Lost();
    both(&before); menu_.sure(Pad::Xbox, .05); menu_.sure(Pad::DualSense);
    if (!all(still)) { const auto now = moved(); for (std::size_t i = 0; i < now.size(); ++i) if (now[i] && !still[i]) q = Wrong::Stick; } // when it does not move with the original code either, this screen has changed
    return q != Wrong::Nothing && menu_.quick != kLongPress ? patient([&] { return wrong(points); }) : q;
}

// ---- the whole

std::string toJson(const std::vector<Found>& found) {
    const auto utf8 = [](const std::wstring& text) { std::string out(static_cast<std::size_t>(WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr)), ' '); WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), static_cast<int>(out.size()), nullptr, nullptr); return out; };
    const auto known = [](std::optional<bool> b) { return !b ? "null" : *b ? "true" : "false"; }; std::string out = "[";
    for (const Found& f : found) {
        const WorkingPlace& q = f.place; std::string points, saved;
        for (const Point& p : q.points) points += std::format("{}[{}, {}, {}, {}, {}, {}]", points.empty() ? "" : ", ", p.at, p.reg, p.width, p.from, p.to, p.always);
        for (const SavedPlace& s : f.saved) {
            std::string bytes, exchanges; for (const auto b : s.before) bytes += std::format("{:02x}", b);
            for (const Exchange& e : s.exchanges) exchanges += std::format("{}[{}, {}, {}, {}]", exchanges.empty() ? "" : ", ", e.reg, e.width, e.from, e.to);
            saved += std::format("{}[{}, \"{:#x}\", \"{}\", [{}]]", saved.empty() ? "" : ", ", quoted(utf8(s.module)), s.offset, bytes, exchanges);
        }
        out += std::format("{}\n {{\"points\": [{}], \"icons\": {}, \"share\": {}, \"hears\": {}, \"anew\": {}, \"wrong\": \"{}\", \"where\": {}, \"kind\": \"{}\", {}{}\"saved\": [{}]}}", out.size() > 1 ? "," : "", points, q.icons, q.share, known(q.hears), known(q.anew),
            q.wrong == Wrong::Icons ? "icons" : q.wrong == Wrong::Stick ? "stick" : "", quoted(q.where), q.kind, q.asked ? std::format("\"asked\": {}, ", q.asked) : "", f.wakeKey.empty() ? "" : std::format("\"key\": {}, \"guest\": true, ", quoted(f.wakeKey)), saved);
    }
    return out + "\n]\n";
}

std::vector<Found> Search::run() {
    try { places(); kindly(); hunt(); higher(); }
    catch (...) { if (traps_ && !game_.running()) { sleepExactly(.3); log_(traps_->ending()); } traps_.reset(); throw; }
    traps_.reset(); std::vector<WorkingPlace> best;
    for (const bool strict : {true, false}) if (best.empty()) std::ranges::copy_if(chain_, std::back_inserter(best), [&](const WorkingPlace& q) { return strict ? good(q, canAnswer()) : heard(q, canAnswer()); });
    const auto leads = [&](std::size_t of) { int n = 0; for (std::size_t i = 0; i < best.size(); ++i) n += i != of && std::ranges::any_of(best[i].points, [&](const Point& p) { return std::ranges::find(best[of].after, std::pair(p.at, p.reg)) != best[of].after.end(); }); return n; }; // how many of the others follow this one: the higher up, the more screens it covers
    std::vector<std::pair<Rank, std::size_t>> turn; for (std::size_t i = 0; i < best.size(); ++i) turn.emplace_back(rank(best[i], thing(best[i], oneIcon_), lasting(best[i], oneIcon_), leads(i)), i);
    std::ranges::stable_sort(turn, {}, [](const auto& q) { return q.first; }); std::vector<Found> out;
    for (const auto& [_, i] : turn) {
        Found f{best[i], {}, wakeKey_}; std::map<Address, std::vector<Exchange>> by; for (const Point& p : best[i].points) by[p.at].push_back({p.reg, p.width, static_cast<std::uint32_t>(p.from), static_cast<std::uint32_t>(p.to)});
        for (const auto& [at, exchanges] : by) { const Module* const m = game_.moduleOf(at); if (m) f.saved.push_back({m->name, static_cast<std::uint32_t>(at - m->base), game_.read(at, 48), {}, exchanges}); }
        out.push_back(std::move(f));
    }
    log_(std::format("{} working places, {} tests, {:.1f} s", out.size(), tests_, passed())); return out;
}

} // namespace asb::icons

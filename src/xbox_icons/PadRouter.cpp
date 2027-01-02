#include "PadRouter.h"

#include "Caves.h"
#include "Json.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <fstream>
#include <iterator>

namespace asb::icons {
namespace {

std::string utf8(const std::wstring& text) {
    std::string out(static_cast<std::size_t>(WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), static_cast<int>(out.size()), nullptr, nullptr); return out;
}

// Nothing but ASCII.
std::string quoted(const std::string& text) {
    std::wstring wide(static_cast<std::size_t>(MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), static_cast<int>(wide.size()));
    std::string out = "\"";
    for (const wchar_t c : wide) {
        if (c == L'"' || c == L'\\') { out += '\\'; out += static_cast<char>(c); }
        else if (c >= 32 && c < 127) out += static_cast<char>(c);
        else out += std::format("\\u{:04x}", static_cast<unsigned>(c));
    }
    return out + '"';
}

} // namespace

void sleepExactly(double seconds) {
    struct Timer {
        HANDLE handle = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        ~Timer() { if (handle) CloseHandle(handle); }
    };
    thread_local const Timer timer; LARGE_INTEGER due; due.QuadPart = -static_cast<LONGLONG>(seconds * 1e7);
    if (due.QuadPart >= 0) return;
    if (timer.handle && SetWaitableTimerEx(timer.handle, &due, 0, nullptr, nullptr, nullptr, 0)) WaitForSingleObject(timer.handle, INFINITE);
    else Sleep(static_cast<DWORD>(std::ceil(seconds * 1000)));
}

// ---- the pads

const PadInput& inputOf(std::string_view kind) {
    // never to the left or right with the left stick or the direction buttons: that changes a setting in some menus
    static const std::map<std::string_view, PadInput> inputs{
        {"rstick", {.rx = 24000}}, {"rstick_up", {.ry = 24000}}, {"lstick", {.ly = 24000}}, {"lstick_down", {.ly = -24000}}, {"r3", {.buttons = button::rightStick}},
        {"l3", {.buttons = button::leftStick}}, {"dpad", {.buttons = button::up}}, {"dpad_down", {.buttons = button::down}}, {"lb", {.buttons = button::leftShoulder}}};
    const auto it = inputs.find(kind);
    if (it == inputs.end()) throw std::runtime_error("no such input of a pad: " + std::string(kind));
    return it->second;
}

void Pads::nudge(Pad to, std::string_view kind, double hold, double rest) { side(to); extra(inputOf(kind)); sleepExactly(hold); extra({}); sleepExactly(rest); }

// A game may give the player to the pad that comes while there is no other one, and be deaf for the rest: so for a moment there is none.
void Pads::onlyDualSense() { plug(false, false); sleepExactly(.7); plug(true, false); }

PadRouter::PadRouter() {
    wchar_t name[256]; const DWORD length = GetEnvironmentVariableW(L"PAD_ROUTER", name, 256);
    mapping_ = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, 4096, length && length < 256 ? name : L"Local\\ApexSenseBridgePadRouter");
    control_ = mapping_ ? static_cast<PadRouterControl*>(MapViewOfFile(mapping_, FILE_MAP_WRITE, 0, 0, 4096)) : nullptr;
    if (control_) return;
    const DWORD error = GetLastError(); if (mapping_) CloseHandle(mapping_);
    throw std::runtime_error("the memory of the pad router cannot be opened, error " + std::to_string(error));
}

PadRouter::~PadRouter() { UnmapViewOfFile(const_cast<PadRouterControl*>(control_)); CloseHandle(mapping_); }

bool PadRouter::ready() const { return control_->magic == 0x52444150; } // "PADR"
void PadRouter::side(Pad side) { control_->side = static_cast<std::uint32_t>(side); }
void PadRouter::passthrough(bool on) { control_->passthrough = on; }
void PadRouter::plug(bool dualSense, bool xbox) { control_->unplug = static_cast<std::uint8_t>(!dualSense | !xbox << 1); }
Plugged PadRouter::plugged() const { return {control_->dualSenseReady != 0, control_->xboxReady != 0}; }
PadRouter::Counters PadRouter::counters() const { return {control_->heartbeat, control_->triggerReports, control_->activeReports}; }
std::uint64_t PadRouter::lastTouch() const { return control_->userTick; }

void PadRouter::extra(const PadInput& input) {
    control_->buttons = input.buttons; control_->lx = input.lx; control_->ly = input.ly; control_->rx = input.rx; control_->ry = input.ry; control_->lt = input.lt; control_->rt = input.rt;
}

PadRouter::Effects PadRouter::effects() const {
    Effects out{Bytes(11), Bytes(11)};
    for (std::size_t i = 0; i < 11; ++i) { out.right[i] = control_->effects[i]; out.left[i] = control_->effects[11 + i]; }
    return out;
}

std::pair<int, int> PadRouter::pulled() const { return {std::max<int>(control_->lt, control_->pulled[0]), std::max<int>(control_->rt, control_->pulled[1])}; }

// ---- keyboard and mouse

std::set<int> KeysAndMouse::down() const {
    std::set<int> out;
    for (int vk = 1; vk < 255; ++vk) if ((vk < 0xC3 || vk > 0xDA) && (GetAsyncKeyState(vk) & 0x8000)) out.insert(vk);
    return out;
}

POINT KeysAndMouse::spot() const { POINT at{}; GetCursorPos(&at); return at; }
void KeysAndMouse::sendKey(int vk, bool up) { keybd_event(static_cast<BYTE>(vk), static_cast<BYTE>(MapVirtualKeyW(static_cast<UINT>(vk), 0)), up ? KEYEVENTF_KEYUP : 0, 0); }
void KeysAndMouse::sendMove(int dx) { mouse_event(MOUSEEVENTF_MOVE, static_cast<DWORD>(dx), 0, 0, 0); }

void pressWakeKey(const std::string& name, KeysAndMouse& keys) {
    if (name == "the mouse") { keys.move(2); sleepExactly(.05); keys.move(-2); return; }
    const int vk = name == "F13" ? VK_F13 : name == "left shift" ? VK_LSHIFT : 0;
    if (!vk) return;
    keys.key(vk, false); sleepExactly(.06); keys.key(vk, true);
}

void pressWakeKey(const std::string& name) { KeysAndMouse keys; pressWakeKey(name, keys); }

// ---- the search without the player

double upSeconds() { return static_cast<double>(GetTickCount64()) / 1000; }

void Hands::look(bool own) {
    const POINT at = keys_.spot();
    if (!own && (at.x != was_.x || at.y != was_.y || !keys_.down().empty())) last = upSeconds();
    was_ = at;
}

double Hands::idle(const PadRouter& pads) const { return upSeconds() - std::max(static_cast<double>(pads.lastTouch()) / 1000, last); }

Quiet::Quiet(KeysAndMouse& keys) : keys_(keys) {
    keys_.listener = [this](int vk) { if (vk) own(vk); else own(VK_LBUTTON, .25); }; // the search has keys of its own and moves the mouse a little
    thread_ = std::thread([this, was = keys_.spot()] { watch(was); });
}

void Quiet::stop() {
    over_ = true;
    if (!thread_.joinable()) return;
    thread_.join(); keys_.listener = nullptr;
}

void Quiet::own(int vk, double hold) {
    static const std::map<int, int> twice{{0xA0, 0x10}, {0xA1, 0x10}, {0xA2, 0x11}, {0xA3, 0x11}, {0xA4, 0x12}, {0xA5, 0x12}, {0x10, 0xA0}, {0x11, 0xA2}, {0x12, 0xA4}}; // Windows reports shift, ctrl and alt under two numbers
    const auto other = twice.find(vk); const std::lock_guard guard(lock_); mine_.insert(vk);
    if (other != twice.end()) mine_.insert(other->second);
    if (hold > 0) free_ = std::max(free_, upSeconds() + hold);
}

void Quiet::watch(POINT was) {
    while (!over_) {
        const POINT at = keys_.spot(); bool own = false; std::string keys;
        {
            const std::lock_guard guard(lock_); own = upSeconds() < free_;
            if (!own) for (const int vk : keys_.down()) if (!mine_.contains(vk)) keys += std::format(" {:#x}", vk);
        }
        if (!touched_) {
            if (lastTouch() > born_) why_ = "the pad";
            else if (!own && (at.x != was.x || at.y != was.y)) why_ = std::format("the mouse ({}, {}) -> ({}, {})", was.x, was.y, at.x, at.y);
            else if (!keys.empty()) why_ = "keys" + keys;
            touched_ = !why_.empty();
        }
        was = at;
        if (touched_) { PadRouter::side(Pad::DualSense); passthrough(true); }
        sleepExactly(.01);
    }
}

Turn::Turn(const std::wstring& name, std::uintmax_t size, std::filesystem::path file, int limit) : file_(std::move(file)), limit_(limit) {
    std::wstring small = name; CharLowerBuffW(small.data(), static_cast<DWORD>(small.size())); // towlower() leaves everything but A to Z as it is
    key_ = utf8(small) + ' ' + std::to_string(size);
}

std::map<std::string, std::int64_t> Turn::count() const {
    std::map<std::string, std::int64_t> out;
    if (!std::filesystem::exists(file_)) return out;
    std::ifstream in(file_, std::ios::binary); const std::string text{std::istreambuf_iterator<char>(in), {}}; const Json all = Json::parse(text);
    for (const auto& [name, value] : all.object()) out.emplace(name, static_cast<std::int64_t>(value.number()));
    return out;
}

bool Turn::due(double now, double still) {
    if (!next_) { born_ = now; next_ = count()[key_] < limit_ ? now + 8 : 1e18; }
    return now >= *next_ && still >= 4;
}

void Turn::done(double now, End how) {
    // the player opens the settings whenever they like; a look only reads the screen, and only while nothing is touched
    next_ = now + (how == End::Touched ? 10 : how == End::NoMenu ? (now - born_ < 300 ? 5 : 10) : 120);
    if (how == End::Closed) next_ = 1e18;
    if (how != End::Nothing && how != End::Closed) return;
    auto all = count(); all[key_] = how == End::Closed ? std::max<std::int64_t>(all[key_], 1000) : all[key_] + 1; std::string text;
    for (const auto& [name, times] : all) text += (text.empty() ? "{" : ", ") + quoted(name) + ": " + std::to_string(times);
    std::ofstream(file_, std::ios::binary) << text << '}';
}

// ---- the virtual Xbox pad as the first player

namespace {

template <class T> T value(const GameProcess& game, Address at) {
    T out{}; const Bytes raw = game.read(at, sizeof out);
    if (!raw.empty()) std::memcpy(&out, raw.data(), sizeof out);
    return out;
}

template <class T> std::vector<T> values(const GameProcess& game, Address at, std::size_t count) {
    std::vector<T> out(count); const Bytes raw = game.read(at, count * sizeof(T));
    if (raw.empty()) out.clear(); else std::memcpy(out.data(), raw.data(), raw.size());
    return out;
}

// XInputGetState, XInputGetCapabilities and number 100, the first one with the guide button, which has no name.
std::vector<Address> xinputFunctions(const GameProcess& game, Address base) {
    const auto list = value<std::uint32_t>(game, base + value<std::uint32_t>(game, base + 0x3C) + 24 + 112); std::vector<Address> out;
    if (!list) return out;
    struct Head { std::uint32_t first, count, named, functions, names, numbers; }; const auto head = value<Head>(game, base + list + 16);
    const auto functions = values<std::uint32_t>(game, base + head.functions, head.count); const auto names = values<std::uint32_t>(game, base + head.names, head.named); const auto numbers = values<std::uint16_t>(game, base + head.numbers, head.named);
    const auto add = [&](std::size_t i) { if (i < functions.size() && functions[i] && std::ranges::find(out, base + functions[i]) == out.end()) out.push_back(base + functions[i]); };
    for (const std::string_view wanted : {"XInputGetState", "XInputGetCapabilities"}) {
        for (std::size_t i = 0; i < std::min(names.size(), numbers.size()); ++i) {
            const Bytes name = game.read(base + names[i], wanted.size() + 1);
            if (!name.empty() && std::memcmp(name.data(), wanted.data(), wanted.size()) == 0 && name.back() == 0) { add(numbers[i]); break; }
        }
    }
    if (head.first <= 100) add(100 - head.first);
    return out;
}

// Slot n and slot 0 change places in ecx, between pushfq and popfq.
Bytes slotCode(int n) {
    const Bytes code = exchangeCode({1, 4, 0, static_cast<std::uint32_t>(n)}, true);
    Bytes out{0x9C}; out.insert(out.end(), code.begin(), code.end()); out.push_back(0x9D); return out;
}

// Is this an older library that only passes the question on to xinput1_4? Exchanged in both is not exchanged at all (007 First Light).
bool passesOn(const GameProcess& game, const Module& module) {
    constexpr std::wstring_view name = L"xinput1_4.dll"; Bytes raw = game.read(module.base, module.size); const auto* const wanted = reinterpret_cast<const std::uint8_t*>(name.data());
    for (std::uint8_t& c : raw) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    return std::search(raw.begin(), raw.end(), wanted, wanted + name.size() * sizeof(wchar_t)) != raw.end();
}

} // namespace

std::optional<int> xboxSlot(Pads& pads) {
    const HMODULE library = LoadLibraryW(L"xinput1_4.dll"); using GetState = DWORD(WINAPI*)(DWORD, void*); // XINPUT_STATE: a number, then the buttons
    const auto state = library ? reinterpret_cast<GetState>(reinterpret_cast<void*>(GetProcAddress(library, "XInputGetState"))) : nullptr;
    if (!state) throw std::runtime_error("xinput1_4.dll is not there");
    const auto seen = [&] { std::map<int, unsigned> out; std::uint16_t raw[8]{}; for (int i = 0; i < 4; ++i) if (state(static_cast<DWORD>(i), raw) == ERROR_SUCCESS) out[i] = raw[2]; return out; };
    const auto before = seen();
    if (before.size() < 2) return before.empty() ? std::nullopt : std::optional(before.begin()->first);
    pads.side(Pad::Xbox); pads.extra(inputOf("r3")); sleepExactly(.12); std::vector<int> pressed;
    for (const auto& [i, buttons] : seen()) { const auto was = before.find(i); if ((buttons & button::rightStick) && !(was != before.end() && (was->second & button::rightStick))) pressed.push_back(i); }
    pads.extra({}); sleepExactly(.06); return pressed.size() == 1 ? std::optional(pressed[0]) : std::nullopt;
}

SlotTrade slotTrade(GameProcess& game, int slot) {
    SlotTrade out; const std::size_t size = slotCode(1).size(); Caves caves(game, 1 << 16); std::vector<Module> libraries; // a list of its own: the game may have loaded one since the last look
    const auto newest = [](const Module& m) { return _wcsicmp(m.name.c_str(), L"xinput1_4.dll") == 0; };
    for (const Module& m : game.modules(true)) if (_wcsnicmp(m.name.c_str(), L"xinput", 6) == 0) libraries.push_back(m);
    const bool last = std::ranges::any_of(libraries, newest);
    for (const Module& m : libraries) {
        const bool on = last && !newest(m) && passesOn(game, m);
        for (const Address at : xinputFunctions(game, m.base)) {
            const Bytes jump = game.read(at, 5); const Bytes wanted = slotCode(on ? 0 : slot); Address there = 0; Bytes old; std::int32_t away = 0;
            if (!jump.empty() && jump[0] == 0xE9) { std::memcpy(&away, jump.data() + 1, 4); there = at + 5 + static_cast<Address>(static_cast<std::int64_t>(away)); old = game.read(there, size); }
            bool ours = false; for (int i = 0; i < 16; ++i) ours |= old == slotCode(i);
            if (ours) { if (old != wanted) out.changes.push_back({there, old, wanted}); } // an earlier search was here
            else if (on || !slot) continue;
            else {
                // Caves knows only the exchange in one direction: three of them make the room for the one in both, which then takes their place
                const Exchange filling{1, 4, 0, static_cast<std::uint32_t>(slot)};
                for (CodeChange& c : caves.build({{at, {filling, filling, filling}}})) {
                    std::memcpy(&away, c.after.data() + 1, 4); Bytes piece = wanted; piece.resize(2 + 3 * exchangeCode(filling).size(), 0x90);
                    if (!game.write(at + 5 + static_cast<Address>(static_cast<std::int64_t>(away)), piece)) throw std::runtime_error("the added code could not be written");
                    out.changes.push_back(std::move(c));
                }
            }
            ++out.functions;
        }
    }
    return out;
}

void arrive(Pads& pads, double notice) {
    if (pads.plugged().xbox) return;
    pads.plug(true, true); const double begin = upSeconds();
    while (!pads.plugged().xbox) { if (upSeconds() - begin > 3) return; sleepExactly(.05); }
    sleepExactly(notice);
}

bool hearXboxPad(GameProcess& game, HWND window, Pads& pads, const Log& log) {
    arrive(pads); const auto slot = xboxSlot(pads);
    if (!slot) return false;
    const SlotTrade trade = slotTrade(game, *slot);
    if (!trade.changes.empty()) game.change(trade.changes);
    if (!trade.functions || !*slot) return false;
    log(std::format("the Xbox pad sits in slot {}: the game takes it for the first one now", *slot + 1)); PostMessageW(window, WM_DEVICECHANGE, 7, 0); sleepExactly(.3); // look for pads again
    return true;
}

void ownSlots(GameProcess& game, Pads& pads, const Log& log) {
    pads.plug(false, false); sleepExactly(.7);
    if (const SlotTrade trade = slotTrade(game, 0); !trade.changes.empty()) game.change(trade.changes);
    log("the game remembers in which slot a pad came: every slot is itself again");
}

} // namespace asb::icons

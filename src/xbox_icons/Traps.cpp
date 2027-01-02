#include "Traps.h"

#include <intrin.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <format>
#include <thread>

// TrapHandler.asm: copied into the game as one block.
extern "C" const std::uint8_t blob_begin[], blob_end[], blob_add[], blob_remove[], blob_data[];

namespace asb::icons {
namespace {

constexpr std::size_t kRoom = 1 << 20;     // return addresses
constexpr std::size_t kErrorBytes = 1 << 16;
constexpr std::size_t kErrors = 256;       // rows of 16 numbers behind the first row, which holds how many there were in all

template <class F> F procedure(const wchar_t* module, const char* name) { return reinterpret_cast<F>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(module), name))); }

// The bare system call: WriteProcessMemory changes the protection and empties the instruction cache each time, and there are 100,000 places.
bool put(HANDLE process, Address to, const void* from, SIZE_T size) {
    using Write = LONG(NTAPI*)(HANDLE, void*, const void*, SIZE_T, SIZE_T*); static const auto write = procedure<Write>(L"ntdll.dll", "NtWriteVirtualMemory");
    SIZE_T done = 0; return write(process, reinterpret_cast<void*>(to), from, size, &done) >= 0;
}

// Sleep() rounds up to the clock of Windows (15.6 ms): five looks instead of a tenth of a second would take 50 % longer.
void pause(int milliseconds) {
    static const HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS); LARGE_INTEGER due; due.QuadPart = -10000LL * milliseconds;
    if (timer && SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(timer, INFINITE);
    else Sleep(static_cast<DWORD>(milliseconds));
}

std::string where(GameProcess& game, Address a) {
    const Module* const m = game.moduleOf(a);
    if (!m) return std::format("{:#x}", a);
    std::string name(static_cast<std::size_t>(WideCharToMultiByte(CP_UTF8, 0, m->name.data(), static_cast<int>(m->name.size()), nullptr, 0, nullptr, nullptr)), ' ');
    WideCharToMultiByte(CP_UTF8, 0, m->name.data(), static_cast<int>(m->name.size()), name.data(), static_cast<int>(name.size()), nullptr, nullptr); return std::format("{}+{:#x}", name, a - m->base);
}

} // namespace

Traps::Traps(GameProcess& game, const Code& code) : game_(game), process_(game.handle()), most_(std::max<std::size_t>(code.functions().size(), 1 << 20)) {
    const auto failed = [&](const char* why) { if (!game_.running()) throw Lost(); throw std::runtime_error(why); };
    if (!open(code)) failed("the handler could not be put into the game");
    // From now on the 16 registers of the first run are kept too, for as many places as there is room for: the handler writes without a check.
    registers_ = reinterpret_cast<Address>(VirtualAllocEx(process_, nullptr, most_ * sizeof(Registers), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!registers_ || !put(process_, field(offsetof(Data, registers)), &registers_, 8)) { close(); failed("no memory for the registers"); }
}

Traps::~Traps() { close(); }

Address Traps::field(std::size_t offset) const { return code_ + static_cast<std::size_t>(blob_data - blob_begin) + offset; }

bool Traps::get(Address from, void* to, std::size_t size) const { SIZE_T got = 0; return ReadProcessMemory(process_, reinterpret_cast<const void*>(from), to, size, &got) && got == size; }

// Runs a piece of the block as a thread of the game.
bool Traps::call(const std::uint8_t* what) const {
    const HANDLE thread = CreateRemoteThread(process_, nullptr, 0, reinterpret_cast<LPTHREAD_START_ROUTINE>(code_ + static_cast<std::size_t>(what - blob_begin)), nullptr, 0, nullptr);
    if (!thread) return false;
    const bool done = WaitForSingleObject(thread, 5000) == WAIT_OBJECT_0; CloseHandle(thread); return done;
}

// The code gets its protection back.
void Traps::lock() {
    DWORD old = 0;
    for (const Writable& w : writable_) VirtualProtectEx(process_, reinterpret_cast<void*>(w.at), w.size, w.old, &old);
    FlushInstructionCache(process_, nullptr, 0); writable_.clear();
}

// Makes the code writable and puts the handler into the game. false = did not work, nothing changed.
bool Traps::open(const Code& code) {
    static_assert(sizeof(Data) == 16 * 8 && offsetof(Data, registers) == 112 && offsetof(Data, errors) == 120); // as TrapHandler.asm reads it
    const auto allocate = [&](std::size_t size, DWORD protection) { return reinterpret_cast<Address>(VirtualAllocEx(process_, nullptr, size, MEM_COMMIT | MEM_RESERVE, protection)); };
    code_ = allocate(8192, PAGE_EXECUTE_READWRITE); tables_ = allocate(most_ * 17 + 64 + kRoom * 8, PAGE_READWRITE);
    using Map = void*(WINAPI*)(HANDLE, HANDLE, ULONG64, void*, SIZE_T, ULONG, ULONG, ULONG); const auto map = procedure<Map>(L"kernelbase.dll", "MapViewOfFileNuma2");
    section_ = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, kErrorBytes, nullptr);
    errors_ = section_ ? static_cast<std::uint64_t*>(MapViewOfFile(section_, FILE_MAP_ALL_ACCESS, 0, 0, 0)) : nullptr;
    const auto shared = errors_ && map ? reinterpret_cast<Address>(map(section_, process_, 0, nullptr, 0, 0, PAGE_READWRITE, static_cast<ULONG>(-1))) : 0;
    data_ = {0, tables_, tables_ + most_ * 16, tables_ + most_ * 8, 0, 0, ~0ull, 0, 0, kRoom, (tables_ + most_ * 17 + 63) & ~63ull, procedure<Address>(L"kernel32.dll", "AddVectoredExceptionHandler"), procedure<Address>(L"kernel32.dll", "RemoveVectoredExceptionHandler"), 0, 0, shared};
    for (const Code::Part& p : code.parts()) { data_.low = std::min(data_.low, p.begin); data_.high = std::max(data_.high, p.end); }
    if (code_ && tables_ && put(process_, code_, blob_begin, static_cast<std::size_t>(blob_end - blob_begin)) && put(process_, field(0), &data_, sizeof data_) && call(blob_add) && get(field(offsetof(Data, handle)), &data_.handle, 8) && data_.handle) {
        bool good = true;
        for (const Code::Part& p : code.parts()) {
            for (Address a = p.begin & ~4095ull; a < p.end;) {
                MEMORY_BASIC_INFORMATION m;
                if (!VirtualQueryEx(process_, reinterpret_cast<const void*>(a), &m, sizeof m)) { good = false; break; }
                const Address end = std::min(reinterpret_cast<Address>(m.BaseAddress) + m.RegionSize, (p.end + 4095) & ~4095ull); Writable w{a, static_cast<std::size_t>(end - a), 0};
                if (m.State == MEM_COMMIT && !VirtualProtectEx(process_, reinterpret_cast<void*>(w.at), w.size, PAGE_EXECUTE_READWRITE, &w.old)) { good = false; break; }
                if (w.old) writable_.push_back(w);
                a = end;
            }
        }
        if (good) return true;
        lock(); call(blob_remove);
    }
    if (code_) VirtualFreeEx(process_, reinterpret_cast<void*>(code_), 0, MEM_RELEASE);
    if (tables_) VirtualFreeEx(process_, reinterpret_cast<void*>(tables_), 0, MEM_RELEASE);
    using Unmap = BOOL(WINAPI*)(HANDLE, void*, ULONG);
    if (const auto unmap = procedure<Unmap>(L"kernelbase.dll", "UnmapViewOfFile2"); shared && unmap) unmap(process_, reinterpret_cast<void*>(shared), 0);
    if (errors_) UnmapViewOfFile(errors_);
    if (section_) CloseHandle(section_);
    errors_ = nullptr; section_ = nullptr; return false;
}

void Traps::close() {
    const std::uint64_t none = 0; Sleep(100); put(process_, field(offsetof(Data, n)), &none, 8); lock(); // a thread may be on its way into the handler
    if (call(blob_remove)) { // otherwise all of it stays in the game: a thread may still need it
        Sleep(100);
        for (const Address a : {registers_, tables_, code_}) if (a) VirtualFreeEx(process_, reinterpret_cast<void*>(a), 0, MEM_RELEASE);
        using Unmap = BOOL(WINAPI*)(HANDLE, void*, ULONG);
        if (const auto unmap = procedure<Unmap>(L"kernelbase.dll", "UnmapViewOfFile2"); data_.errors && unmap) unmap(process_, reinterpret_cast<void*>(data_.errors), 0);
    }
    if (errors_) UnmapViewOfFile(errors_);
    if (section_) CloseHandle(section_);
}

// Sets a breakpoint at each place (sorted). Returns the time stamp the moments count from, 0 = error.
std::uint64_t Traps::set(std::span<const Address> places, std::span<const std::uint8_t> original, bool deep) const {
    const std::size_t n = places.size(); const std::vector<std::int64_t> never(n, -1); const std::uint64_t zero = 0, count = n, collect = deep; const std::uint8_t trap = 0xCC;
    if (n > most_ || !put(process_, field(offsetof(Data, n)), &zero, 8) || !put(process_, data_.places, places.data(), n * 8) || !put(process_, data_.original, original.data(), n) || !put(process_, data_.when, never.data(), n * 8)) return 0;
    put(process_, field(offsetof(Data, hits)), &zero, 8); put(process_, field(offsetof(Data, deep)), &collect, 8); put(process_, field(offsetof(Data, found)), &zero, 8); put(process_, field(offsetof(Data, n)), &count, 8);
    const std::uint64_t now = __rdtsc();
    for (const Address a : places) put(process_, a, &trap, 1);
    return now;
}

std::int64_t Traps::hits() const { std::int64_t v = -1; get(field(offsetof(Data, hits)), &v, 8); return v; }

// Takes the rest away. when = time stamps of the first runs, -1 = never. Returns how many places could not be put back.
std::int64_t Traps::clear(std::span<const Address> places, std::span<const std::uint8_t> original, std::span<std::int64_t> when) const {
    const std::size_t n = places.size(); std::int64_t bad = 0;
    if (!get(data_.when, when.data(), n * 8)) std::ranges::fill(when, -1);
    for (std::size_t i = 0; i < n; ++i) if (when[i] < 0) bad += !put(process_, places[i], &original[i], 1);
    FlushInstructionCache(process_, nullptr, 0); Sleep(10); get(data_.when, when.data(), n * 8); return bad;
}

// Beside run(): collects the registers of up to `times` runs of each place until stop is set, and when the first one was; a place is armed again as soon as its last
// run was read. all: room for the registers of every place, when there are many.
void Traps::sample(std::span<const Address> places, Shots& shots, std::vector<std::uint64_t>& all, const std::atomic<bool>& stop) const {
    const std::size_t n = places.size(); std::vector<std::int64_t> when(n); std::vector<std::size_t> fresh; fresh.reserve(n); const std::int64_t never = -1; const std::uint8_t trap = 0xCC; std::vector<char> open(n, 1);
    for (bool last = false;; last = stop) { // one more round after the stop: what ran a moment ago is read too
        Sleep(1); fresh.clear(); // one tick of the Windows clock, 15.6 ms unless this program asked for a finer one
        if (!get(data_.when, when.data(), n * 8)) return;
        for (std::size_t i = 0; i < n; ++i) if (open[i] && when[i] >= 0) fresh.push_back(i);
        Sleep(0); const bool many = fresh.size() > 3000;
        if (many && !get(registers_, all.data(), n * sizeof(Registers))) return;
        for (const std::size_t i : fresh) {
            Registers& to = shots.registers[i * shots.times + static_cast<std::size_t>(shots.count[i])];
            if (many) std::copy_n(all.begin() + static_cast<std::ptrdiff_t>(i * 16), 16, to.begin());
            else if (!get(registers_ + i * sizeof(Registers), to.data(), sizeof(Registers))) return;
            if (!shots.count[i]) shots.first[i] = when[i];
            if (++shots.count[i] >= static_cast<int>(shots.times) || last) { open[i] = 0; continue; }
            put(process_, data_.when + i * 8, &never, 8); put(process_, places[i], &trap, 1);
        }
        if (last) return;
    }
}

std::vector<std::int64_t> Traps::watch(std::span<const Address> places, std::span<const std::uint8_t> original, const std::function<void()>& action, double least, double most, bool deep, Shots* shots) {
    std::vector<std::int64_t> when(places.size(), -1); std::vector<std::uint64_t> all(shots && places.size() > 3000 ? places.size() * 16 : 0); std::atomic<bool> stop = false; std::thread reader; std::int64_t bad = 0;
    const std::uint64_t start = set(places, original, deep);
    const auto finish = [&] { busy_ = false; stop = true; if (reader.joinable()) reader.join(); bad = clear(places, original, when); };
    try {
        if (!start) { if (!game_.running()) throw Lost(); throw std::runtime_error("the breakpoints could not be set"); }
        if (shots) reader = std::thread([&] { sample(places, *shots, all, stop); }); // reads along and arms the places again
        const auto begin = std::chrono::steady_clock::now(); const auto seconds = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count(); };
        busy_ = true;
        if (action) action();
        std::array<std::int64_t, 6> past; past.fill(hits());
        while (game_.running() && seconds() < most) {
            pause(20); std::ranges::rotate(past, past.begin() + 1); past.back() = hits(); // a tenth of a second with hardly anything new: a big program never goes quite silent
            if (past.back() - past.front() <= std::max<std::int64_t>(3, past.back() / 50) && seconds() > least) break;
        }
    } catch (...) { finish(); throw; }
    finish();
    if (!game_.running()) throw Lost();
    if (bad) throw std::runtime_error(std::to_string(bad) + " breakpoints could not be taken away");
    for (std::int64_t& w : when) if (w >= 0) w -= static_cast<std::int64_t>(start);
    return when;
}

std::vector<std::int64_t> Traps::run(std::span<const Address> places, std::span<const std::uint8_t> original, const std::function<void()>& action, double least, double most, bool deep) { return watch(places, original, action, least, most, deep, nullptr); }

Traps::Shots Traps::shot(std::span<const Address> places, std::span<const std::uint8_t> original, const std::function<void()>& action, double least, double most, std::size_t times) {
    const std::size_t n = places.size(); Shots shots{times, std::vector<Registers>(n * times), std::vector<int>(n), std::vector<std::int64_t>(n)};
    watch(places, original, action, least, most, false, &shots); return shots;
}

std::vector<Address> Traps::stack() const {
    std::uint64_t n = 0;
    if (!get(field(offsetof(Data, found)), &n, 8)) return {};
    std::vector<Address> out(static_cast<std::size_t>(std::min<std::uint64_t>(n, kRoom)));
    if (!get(data_.list, out.data(), out.size() * 8)) return {};
    std::ranges::sort(out); out.erase(std::ranges::unique(out).begin(), out.end()); return out;
}

std::vector<Traps::Error> Traps::errors() const {
    std::vector<Error> out; const std::size_t n = errors_ ? static_cast<std::size_t>(std::min<std::uint64_t>(errors_[0], kErrors)) : 0;
    for (std::size_t i = 1; i <= n; ++i) { const std::uint64_t* const q = errors_ + i * 16; out.push_back({q[0], q[1], q[2], q[3], q[4], q[5], q[6], q[7], q[8], {q[9], q[10]}}); }
    std::ranges::stable_sort(out, {}, &Error::time); return out;
}

std::string Traps::ending() const {
    DWORD code = 0; GetExitCodeProcess(process_, &code); const std::vector<Error> all = errors(); std::string out = std::format("the game ended with code {:#x}; {} errors before", code, all.size());
    for (std::size_t i = all.size() > 8 ? all.size() - 8 : 0; i < all.size(); ++i) {
        const Error& e = all[i]; const std::string access = e.access == 0 ? "reading" : e.access == 1 ? "writing" : e.access == 8 ? "running" : std::to_string(e.access);
        out += std::format("\n    {:#x} at {}, {} {:#x}, thread {:#x}, rax {:#x}, rcx {:#x}, came from {} / {}", e.code, where(game_, e.place), access, e.address, e.thread, e.rax, e.rcx, where(game_, e.stack[0]), where(game_, e.stack[1]));
    }
    return out;
}

} // namespace asb::icons

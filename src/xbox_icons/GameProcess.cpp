#include "GameProcess.h"

#include <psapi.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cstring>
#include <cwctype>
#include <format>
#include <set>

namespace asb::icons {
namespace {

template <class T> T at(const Bytes& raw, std::size_t offset) {
    T value{};
    if (offset + sizeof value <= raw.size()) std::memcpy(&value, raw.data() + offset, sizeof value);
    return value;
}

// Holds every thread of a process for as long as it lives.
class Standstill {
public:
    explicit Standstill(DWORD pid) {
        const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0); THREADENTRY32 entry{sizeof entry};
        if (all == INVALID_HANDLE_VALUE) return;
        if (Thread32First(all, &entry)) {
            do {
                if (entry.th32OwnerProcessID != pid) continue;
                const HANDLE thread = OpenThread(THREAD_GET_CONTEXT | THREAD_SUSPEND_RESUME, FALSE, entry.th32ThreadID);
                if (!thread) continue;
                SuspendThread(thread); threads_.push_back(thread);
                alignas(16) CONTEXT context{}; context.ContextFlags = CONTEXT_CONTROL;
                if (GetThreadContext(thread, &context)) positions_.push_back(context.Rip);
            } while (Thread32Next(all, &entry));
        }
        CloseHandle(all);
    }
    ~Standstill() { for (const HANDLE t : threads_) { ResumeThread(t); CloseHandle(t); } }
    Standstill(const Standstill&) = delete;
    Standstill& operator=(const Standstill&) = delete;
    [[nodiscard]] bool anybodyInside(Address from, std::size_t size) const { return std::ranges::any_of(positions_, [&](Address p) { return p > from && p < from + size; }); }

private:
    std::vector<HANDLE> threads_;
    std::vector<Address> positions_;
};

} // namespace

GameProcess::GameProcess(DWORD pid) : pid_(pid), handle_(OpenProcess(PROCESS_ALL_ACCESS, FALSE, pid)) {
    if (!handle_) throw std::runtime_error("the game cannot be opened, error " + std::to_string(GetLastError()));
}

GameProcess::~GameProcess() { CloseHandle(handle_); }

bool GameProcess::running() const { DWORD code = 0; return GetExitCodeProcess(handle_, &code) && code == STILL_ACTIVE; }

bool GameProcess::inFront() const { DWORD pid = 0; GetWindowThreadProcessId(GetForegroundWindow(), &pid); return pid == pid_; }

bool GameProcess::alive(HWND window) const {
    return running() && (!IsHungAppWindow(window) || SendMessageTimeoutW(window, WM_NULL, 0, 0, SMTO_NORMAL, 2000, nullptr));
}

std::string GameProcess::where(Address a) {
    const Module* const m = moduleOf(a);
    if (!m) return std::format("{:#x}", a);
    const int size = static_cast<int>(m->name.size()); std::string name(static_cast<std::size_t>(WideCharToMultiByte(CP_UTF8, 0, m->name.data(), size, nullptr, 0, nullptr, nullptr)), ' ');
    WideCharToMultiByte(CP_UTF8, 0, m->name.data(), size, name.data(), static_cast<int>(name.size()), nullptr, nullptr); return std::format("{}+{:#x}", name, a - m->base);
}

// The pad matters to such a thread too (the speaker of a DualSense), but the icons do not come from there, and a wrong value can end the game (Assassin's Creed Black Flag).
std::vector<Range> GameProcess::soundStacks(HWND window) {
    using Query = LONG(NTAPI*)(HANDLE, int, void*, ULONG, ULONG*); std::vector<Range> libraries, out;
    static const auto query = reinterpret_cast<Query>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationThread")));
    for (const Module& m : modules(true)) {
        std::wstring name = m.name; std::ranges::transform(name, name.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
        if (name.starts_with(L"audioses") || name.starts_with(L"xaudio2") || name.starts_with(L"dsound")) libraries.push_back({m.base, m.base + m.size});
    }
    const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0); THREADENTRY32 entry{sizeof entry}; const DWORD own = window ? GetWindowThreadProcessId(window, nullptr) : 0;
    if (all == INVALID_HANDLE_VALUE) return out;
    for (BOOL more = !libraries.empty() && query && Thread32First(all, &entry); more; more = Thread32Next(all, &entry)) {
        if (entry.th32OwnerProcessID != pid_ || entry.th32ThreadID == own) continue;
        const HANDLE thread = OpenThread(THREAD_QUERY_INFORMATION, FALSE, entry.th32ThreadID);
        if (!thread) continue;
        std::uint64_t info[6]{}; const LONG status = query(thread, 0, info, sizeof info, nullptr); CloseHandle(thread); // the second word is the TEB, and there the stack's base and limit
        const Bytes ends = status == 0 ? read(info[1] + 8, 16) : Bytes{}; const Address top = at<Address>(ends, 0), bottom = at<Address>(ends, 8);
        if (ends.empty() || bottom >= top) continue;
        const Bytes stack = read(bottom, top - bottom); bool inside = false;
        for (std::size_t i = 0; i + 8 <= stack.size() && !inside; i += 8) { const Address v = at<Address>(stack, i); inside = std::ranges::any_of(libraries, [&](const Range& r) { return v >= r.begin && v < r.end; }); }
        if (inside) out.push_back({bottom, top});
    }
    CloseHandle(all); return out;
}

Bytes GameProcess::read(Address at, std::size_t size) const {
    Bytes out(size); SIZE_T got = 0;
    if (!ReadProcessMemory(handle_, reinterpret_cast<const void*>(at), out.data(), size, &got) || got != size) out.clear();
    return out;
}

bool GameProcess::write(Address at, std::span<const std::uint8_t> bytes) const {
    SIZE_T put = 0; return WriteProcessMemory(handle_, reinterpret_cast<void*>(at), bytes.data(), bytes.size(), &put) && put == bytes.size();
}

const std::vector<Module>& GameProcess::modules(bool again) {
    if (!modules_.empty() && !again) return modules_;
    modules_.clear(); HMODULE handles[2048]; DWORD bytes = 0;
    if (!EnumProcessModulesEx(handle_, handles, sizeof handles, &bytes, LIST_MODULES_ALL)) return modules_;
    wchar_t windows[MAX_PATH]; const UINT length = GetWindowsDirectoryW(windows, MAX_PATH);
    for (DWORD i = 0; i < std::min<DWORD>(bytes / sizeof(HMODULE), 2048); ++i) {
        Module m; m.base = reinterpret_cast<Address>(handles[i]); MODULEINFO info{}; wchar_t name[1024];
        if (!GetModuleInformation(handle_, handles[i], &info, sizeof info)) continue;
        m.size = info.SizeOfImage; GetModuleBaseNameW(handle_, handles[i], name, 1024); m.name = name;
        GetModuleFileNameExW(handle_, handles[i], name, 1024); m.system = _wcsnicmp(name, windows, length) == 0; modules_.push_back(std::move(m));
    }
    return modules_;
}

const Module* GameProcess::moduleOf(Address at) {
    for (const Module& m : modules()) if (m.base <= at && at < m.base + m.size) return &m;
    return nullptr;
}

std::vector<Range> GameProcess::ownCode(const Module& module) {
    struct Section { std::size_t functions; Range range; };
    const Bytes head = read(module.base, 4096); const auto pe = at<std::uint32_t>(head, 0x3c); const auto count = at<std::uint16_t>(head, pe + 6), optional = at<std::uint16_t>(head, pe + 20);
    const Bytes table = read(module.base + at<std::uint32_t>(head, pe + 24 + 112 + 24), at<std::uint32_t>(head, pe + 24 + 112 + 28)); // .pdata: one entry of 12 bytes for each function
    std::vector<Section> sections; bool strange = false;
    for (std::size_t q = pe + 24 + optional, i = 0; i < count; q += 40, ++i) {
        const auto size = at<std::uint32_t>(head, q + 8), start = at<std::uint32_t>(head, q + 12), flags = at<std::uint32_t>(head, q + 36);
        if (!(flags & IMAGE_SCN_MEM_EXECUTE)) continue;
        std::size_t functions = 0;
        for (std::size_t e = 0; e + 12 <= table.size(); e += 12) { const auto f = at<std::uint32_t>(table, e); functions += f >= start && f < start + size; }
        sections.push_back({functions, {module.base + start, module.base + start + size}});
        strange |= (flags & IMAGE_SCN_MEM_WRITE) != 0 || (q + 4 <= head.size() && std::memcmp(head.data() + q, ".vmp", 4) == 0);
    }
    std::vector<Range> out;
    if (strange) out.push_back(std::ranges::max_element(sections, {}, [](const Section& s) { return std::pair(s.functions, s.range.begin); })->range);
    else for (const Section& s : sections) out.push_back(s.range);
    return out;
}

void GameProcess::change(std::span<const CodeChange> changes, bool undo) const {
    for (int again = 0; again < 400; ++again, Sleep(2)) {
        {
            const Standstill still(pid_);
            if (std::ranges::any_of(changes, [&](const CodeChange& c) { return still.anybodyInside(c.address, c.before.size()); })) continue;
            bool good = true;
            for (const CodeChange& c : changes) {
                DWORD old = 0; void* const place = reinterpret_cast<void*>(c.address); const Bytes& bytes = undo ? c.before : c.after;
                if (!VirtualProtectEx(handle_, place, bytes.size(), PAGE_EXECUTE_READWRITE, &old)) { good = false; if (undo) continue; break; }
                good &= write(c.address, bytes); VirtualProtectEx(handle_, place, bytes.size(), old, &old);
            }
            FlushInstructionCache(handle_, nullptr, 0);
            if (good || !running()) return;
        }
        throw std::runtime_error("the code of the game could not be changed");
    }
    throw std::runtime_error("a thread of the game never left the place that has to be changed");
}

std::pair<DWORD, HWND> windowOf(const std::wstring& exe, DWORD pid) {
    struct Ask { std::wstring exe; DWORD pid; LONGLONG most; std::pair<DWORD, HWND> best; } ask{exe, pid, -1, {}};
    EnumWindows([](HWND h, LPARAM p) -> BOOL {
        Ask& a = *reinterpret_cast<Ask*>(p); DWORD owner = 0; GetWindowThreadProcessId(h, &owner);
        if (!IsWindowVisible(h) || (a.pid && owner != a.pid)) return TRUE;
        const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, owner);
        if (!process) return TRUE;
        wchar_t path[1024]; DWORD size = 1024; const bool known = QueryFullProcessImageNameW(process, 0, path, &size); CloseHandle(process); RECT r{}; GetWindowRect(h, &r);
        const LONGLONG area = static_cast<LONGLONG>(r.right - r.left) * (r.bottom - r.top);
        if (known && area > a.most && !_wcsicmp(std::filesystem::path(path).filename().c_str(), a.exe.c_str())) { a.most = area; a.best = {owner, h}; }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ask));
    return ask.best;
}

const std::vector<Running>& ProcessList::update() {
    DWORD ids[8192], bytes = 0;
    if (!EnumProcesses(ids, sizeof ids, &bytes)) return all_;
    const std::set<DWORD> now(ids, ids + bytes / sizeof(DWORD)); std::erase_if(all_, [&](const Running& r) { return !now.contains(r.pid); });
    std::set<DWORD> known; for (const Running& r : all_) known.insert(r.pid);
    for (const DWORD pid : now) {
        if (known.contains(pid)) continue;
        Running r{pid, {}};
        if (const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
            wchar_t name[1024]; DWORD length = 1024;
            if (QueryFullProcessImageNameW(process, 0, name, &length)) r.path = name;
            CloseHandle(process);
        }
        all_.push_back(std::move(r));
    }
    return all_;
}

} // namespace asb::icons

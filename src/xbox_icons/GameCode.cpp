#include "GameCode.h"

#include <psapi.h>

#include <algorithm>
#include <cstring>
#include <filesystem>

namespace asb::icons {
namespace {

// Libraries of others stay untouched.
constexpr const wchar_t* kForeign[] = {L"nv", L"sl.", L"amd", L"ffx", L"libxe", L"xess", L"bink", L"steam", L"d3d", L"dx", L"crs", L"eos", L"galaxy", L"fmod", L"ak", L"xaudio", L"xinput", L"libsce", L"vc", L"msvc", L"ucrt",
    L"mono", L"physx", L"gfsdk", L"openvr", L"discord"};

std::wstring lower(std::wstring text) { CharLowerW(text.data()); return text; }

bool foreign(const std::wstring& module) { const std::wstring name = lower(module); return std::ranges::any_of(kForeign, [&](const wchar_t* start) { return name.starts_with(start); }); }

// rax to r15 in every width, among the registers a mov can load from memory.
bool general(x86_reg r) {
    switch (r) {
    case X86_REG_INVALID: case X86_REG_CS: case X86_REG_DS: case X86_REG_ES: case X86_REG_FS: case X86_REG_GS: case X86_REG_SS: return false;
    default: return r <= X86_REG_SPL || (r >= X86_REG_R8 && r <= X86_REG_R15) || (r >= X86_REG_R8B && r <= X86_REG_R15W);
    }
}

// By the name and not by the number of the instruction: "repz ret" or "notrack jmp" are other names.
Code::Step::Kind kindOf(const std::string& name) {
    using enum Code::Step::Kind;
    if (name == "mov" || name == "movsxd") return Move;
    if (name == "lea") return Lea;
    if (name == "cmp") return Compare;
    if (name == "call") return Call;
    if (name == "jmp") return Jump;
    if (name[0] == 'j') return Branch;
    if (name == "ret" || name == "int3" || name == "ud2") return End;
    return name == "hlt" ? Halt : Other;
}

Code::Step stepOf(const Instruction& q) {
    Code::Step s; s.address = q.address; s.size = static_cast<std::uint8_t>(q.size); s.kind = kindOf(q.mnemonic); const auto ops = q.operands();
    if (ops.empty()) return s;
    if (ops.front().type == X86_OP_REG) s.into = ops.front().reg;
    if (ops.back().type == X86_OP_IMM) { s.numbered = true; s.number = ops.back().imm; }
    for (const cs_x86_op& o : ops) {
        if (o.type != X86_OP_MEM) continue;
        s.memory = true; s.base = o.mem.base; s.index = o.mem.index; s.scale = static_cast<std::uint8_t>(o.mem.scale); s.away = o.mem.disp;
        if (s.kind == Code::Step::Kind::Lea && o.mem.segment != X86_REG_INVALID) s.kind = Code::Step::Kind::Other; // lea rcx, es:[rip + ...]: no compiler writes this, it is data
        break;
    }
    s.loads = s.memory && q.mnemonic.starts_with("mov") && general(s.into); return s;
}

} // namespace

CodeSource CodeSource::of(GameProcess& game) {
    CodeSource source; wchar_t path[1024]{}; DWORD length = 1024;
    source.read = [&game](Address at, std::size_t size) { return game.read(at, size); };
    source.ownCode = [&game](const Module& module) { return game.ownCode(module); };
    if (QueryFullProcessImageNameW(game.handle(), 0, path, &length)) source.program = path;
    for (const Module& m : game.modules()) {
        path[0] = 0; GetModuleFileNameExW(game.handle(), reinterpret_cast<HMODULE>(m.base), path, 1024); source.modules.push_back({m, path});
    }
    return source;
}

Code::Code(CodeSource source) : source_(std::move(source)) {
    if (source_.modules.empty()) throw Lost();
    const Address exe = source_.modules.front().module.base; const bool big = number(exe + number(exe + 0x3c) + 28) > 5u << 20; // size of the exe's own code
    const std::wstring home = lower(std::filesystem::path(source_.program).parent_path().wstring()); std::set<std::wstring> system;
    for (const auto& q : source_.modules) if (q.module.system) system.insert(q.module.name);
    for (const auto& [module, path] : source_.modules) {
        if (system.contains(module.name) || !lower(path).starts_with(home)) continue;
        if (module.base == exe || (!big && !foreign(module.name))) addModule(module); // a small exe (Unity) has its game in dlls
    }
    if (parts_.empty() || functions_.empty()) throw std::runtime_error("no code of the game can be read");
    for (const Part& q : parts_) findData(q);
    std::ranges::stable_sort(functions_, {}, &Range::begin);
    functions_.erase(std::ranges::unique(functions_, {}, &Range::begin).begin(), functions_.end());
    std::erase_if(functions_, [&](const Range& f) { return !inside(f.begin); });
    std::ranges::sort(whole_); whole_.erase(std::ranges::unique(whole_).begin(), whole_.end());
    std::erase_if(whole_, [&](Address a) { return data_.contains(a); });
}

std::uint32_t Code::number(Address at) const {
    const Bytes raw = source_.read(at, 4); std::uint32_t value = 0;
    if (raw.size() != 4) throw Lost();
    std::memcpy(&value, raw.data(), 4); return value;
}

void Code::addModule(const Module& module) {
    struct Entry { std::uint32_t begin, end, unwind; }; // of .pdata
    const Address base = module.base, pe = base + number(base + 0x3c); const std::uint32_t at = number(pe + 24 + 112 + 24), size = number(pe + 24 + 112 + 28);
    const std::vector<Range> here = source_.ownCode(module); const Bytes raw = size ? source_.read(base + at, size) : Bytes{}; std::vector<Entry> entries;
    for (std::size_t i = 0; i + sizeof(Entry) <= raw.size(); i += sizeof(Entry)) {
        Entry f; std::memcpy(&f, raw.data() + i, sizeof f);
        if (f.end > f.begin && std::ranges::any_of(here, [&](const Range& q) { return base + f.begin >= q.begin && base + f.begin < q.end; })) entries.push_back(f);
    }
    for (const Range& q : here) { Bytes code = source_.read(q.begin, q.end - q.begin); if (!code.empty()) parts_.push_back({q.begin, q.end, std::move(code), base}); }
    if (entries.empty()) return;
    std::uint32_t low = ~0u, high = 0;
    for (const Entry& f : entries) { functions_.push_back({base + f.begin, base + f.end}); low = std::min(low, f.unwind & ~1u); high = std::max(high, f.unwind & ~1u); }
    const Bytes flags = loose(base + low, static_cast<std::size_t>(high - low) + 1);
    for (const Entry& f : entries) if (!(f.unwind & 1) && !(flags[f.unwind - low] >> 3 & 4)) whole_.push_back(base + f.begin); // bit 4: a later piece of a function
}

// size bytes from at. What cannot be read counts as a later piece of a function (bit 4 of the flags).
Bytes Code::loose(Address at, std::size_t size) const {
    Bytes out = source_.read(at, size);
    if (!out.empty()) return out;
    out.reserve(size);
    for (Address q = at; q < at + size;) {
        const std::size_t n = static_cast<std::size_t>(std::min<Address>(4096 - q % 4096, at + size - q)); const Bytes page = source_.read(q, n);
        if (page.empty()) out.resize(out.size() + n, 0x20); else out.insert(out.end(), page.begin(), page.end());
        q += n;
    }
    return out;
}

// Places in the code that are read as a list ([register + register * n + number]): jump tables. The exe lists some of them as pieces of functions, and a breakpoint
// there sends the next switch astray: this crashed Miles Morales twice.
void Code::findData(const Part& part) {
    const std::uint8_t* const b = part.bytes.data();
    for (std::size_t i = 2; i + 6 < part.bytes.size(); ++i) {
        if ((b[i] & 0xC7) != 0x84 || (b[i + 1] & 7) == 5) continue;
        const int scale = b[i + 1] >> 6;
        if (!(b[i - 1] == 0x8B && scale == 2) && !(b[i - 2] == 0x0F && ((b[i - 1] == 0xB6 && scale == 0) || (b[i - 1] == 0xB7 && scale == 1)))) continue;
        std::uint32_t away = 0; std::memcpy(&away, b + i + 2, 4); const Address to = part.module + away;
        if (away < 1u << 31 && to >= part.begin && to < part.end) data_.insert(to);
    }
}

const Code::Part* Code::inside(Address a) const {
    for (const Part& q : parts_) if (q.begin <= a && a < q.end) return &q;
    return nullptr;
}

std::span<const std::uint8_t> Code::bytes(Address a, std::size_t size) const {
    const Part* const q = inside(a);
    if (!q) return {};
    return std::span(q->bytes).subspan(static_cast<std::size_t>(a - q->begin), std::min<std::size_t>(size, static_cast<std::size_t>(q->end - a)));
}

std::optional<Range> Code::region(Address a) const {
    const auto next = std::ranges::upper_bound(functions_, a, {}, &Range::begin);
    if (next == functions_.begin() || a >= std::prev(next)->end) return std::nullopt;
    return *std::prev(next);
}

std::set<Address> Code::callers(std::span<const Address> places) {
    std::set<Address> out;
    for (const Address v : places) {
        const auto r = region(v);
        if (!r || !sound(v)) continue;
        const auto b = bytes(v - 7, 7); // the call before it: E8 and a distance, or FF /2 in one of its lengths
        if (b.size() == 7 && (b[2] == 0xE8 || std::ranges::any_of(std::initializer_list<int>{2, 3, 4, 6, 7}, [&](int n) { return b[7 - n] == 0xFF && (b[8 - n] >> 3 & 7) == 2; }))) out.insert(r->begin);
    }
    return out;
}

void Code::decode(Address a, std::size_t size, bool line) {
    disassembler_.each(bytes(a, size), a, [&](const Instruction& q) {
        const auto [known, fresh] = steps_.try_emplace(q.address);
        if (fresh) known->second.step = stepOf(q);
        known->second.line |= line; return true;
    });
}

bool Code::sound(Address a) {
    const auto r = region(a);
    if (data_.contains(a) || (r && data_.contains(r->begin))) return false;
    if (!r) return inside(a) != nullptr;
    if (done_.insert(r->begin).second) decode(r->begin, static_cast<std::size_t>(r->end - r->begin), true);
    const auto q = steps_.find(a); return q != steps_.end() && q->second.line;
}

const Code::Step* Code::at(Address a) {
    auto q = steps_.find(a);
    if (q == steps_.end()) { decode(a, 96, false); q = steps_.find(a); }
    return q == steps_.end() ? nullptr : &q->second.step;
}

std::vector<Code::Step> Code::block(Address a, std::size_t most) {
    std::vector<Step> out;
    while (out.size() < most) {
        const Step* const q = at(a);
        if (!q) break;
        out.push_back(*q); a = q->end();
        if (q->kind == Step::Kind::Jump || q->kind == Step::Kind::Branch || q->kind == Step::Kind::End || heads_.contains(a)) break;
    }
    return out;
}

void Code::walk(std::span<const Address> begin) {
    std::vector<Address> todo; std::vector<const Step*> path; using enum Step::Kind;
    std::ranges::copy_if(begin, std::back_inserter(todo), [&](Address a) { return sound(a); }); heads_.insert(todo.begin(), todo.end());
    const auto go = [&](Address to) { if (!heads_.contains(to) && sound(to)) { heads_.insert(to); todo.push_back(to); } };
    while (!todo.empty()) {
        Address a = todo.back(); todo.pop_back(); path.clear();
        while (const Step* const q = at(a)) {
            const auto target = static_cast<Address>(q->number); path.push_back(q);
            if (q->kind == End || q->kind == Halt) break;
            if (q->kind == Jump) {
                if (q->numbered) go(target);
                else if (!q->memory) { std::vector<Address> to = table(path); for (const Address t : to) go(t); if (!to.empty()) switches_.push_back({a, std::move(to)}); }
                break;
            }
            if (q->kind == Branch && q->numbered) { jumps_.push_back({a, q->size, target, q->end()}); go(target); go(q->end()); break; }
            if (q->kind == Call && q->numbered && inside(target) && !region(target)) go(target); // small functions without unwind data
            a = q->end();
            if (heads_.contains(a)) break;
        }
    }
}

// The places a switch can jump to: MSVC keeps them relative to the image, others relative to the table.
std::vector<Address> Code::table(std::span<const Step* const> path) {
    for (std::size_t n = 1; n <= std::min<std::size_t>(path.size(), 8); ++n) {
        const Step& q = *path[path.size() - n];
        if (q.kind != Step::Kind::Move || !q.base || !q.index || q.scale != 4) continue;
        Address base = 0, list = 0;
        if (q.away) { base = inside(q.address)->module; list = base + static_cast<Address>(q.away); }
        else {
            const auto r = region(q.address); const Address low = std::max(r ? r->begin : q.address - 300, q.address - 4000);
            for (Address x = q.address; x-- > low;) { // the last lea that puts a place into this register
                const auto lea = steps_.find(x);
                if (lea == steps_.end() || lea->second.step.kind != Step::Kind::Lea || lea->second.step.into != q.base || lea->second.step.base != X86_REG_RIP) continue;
                base = list = lea->second.step.end() + static_cast<Address>(lea->second.step.away); break;
            }
            if (!list) return {};
        }
        std::int64_t most = 512;
        for (std::size_t i = path.size(); i-- > 0;) if (path[i]->kind == Step::Kind::Compare && path[i]->numbered && path[i]->number >= 0) { most = std::min(most, path[i]->number + 1); break; }
        const Bytes raw = source_.read(list, 4 * static_cast<std::size_t>(most)); std::vector<Address> out;
        for (std::size_t i = 0; i + 4 <= raw.size(); i += 4) {
            std::int32_t v = 0; std::memcpy(&v, raw.data() + i, 4); const Address t = base + static_cast<Address>(static_cast<std::int64_t>(v));
            if ((t > q.address ? t - q.address : q.address - t) > 1 << 16 || !inside(t)) break;
            out.push_back(t);
        }
        std::ranges::sort(out); out.erase(std::ranges::unique(out).begin(), out.end()); return out;
    }
    return {};
}

} // namespace asb::icons

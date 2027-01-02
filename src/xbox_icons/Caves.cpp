#include "Caves.h"

#include <algorithm>
#include <cstring>

namespace asb::icons {
namespace {

void put(Bytes& out, std::initializer_list<int> bytes) { for (const int b : bytes) out.push_back(static_cast<std::uint8_t>(b)); }
void put32(Bytes& out, std::int64_t value) { const auto v = static_cast<std::uint32_t>(value); for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(v >> 8 * i)); }
// A distance that the instruction has only 32 bits for. Cut off silently it would lead somewhere else.
std::int32_t distance(std::int64_t value) { if (value != static_cast<std::int32_t>(value)) throw std::range_error("the added code lies too far away"); return static_cast<std::int32_t>(value); }
void join(Bytes& out, const Bytes& more) { out.insert(out.end(), more.begin(), more.end()); }

bool relativeJump(const Instruction& q) { return q.mnemonic[0] == 'j' && !q.operands().empty() && q.operands()[0].type == X86_OP_IMM; }

} // namespace

// if (register == from) register = to; bothWays: else if (register == to) register = from. The flags are saved around it.
Bytes exchangeCode(const Exchange& e, bool bothWays) {
    const int r = e.reg & 7, x = e.reg >> 3; Bytes test, set;
    if (e.width == 8 || e.width == 4) {
        if (e.width == 8) put(test, {0x48 | x}); else if (x) put(test, {0x41});
        put(test, {0x81, 0xF8 | r}); put32(test, e.from);
        if (x) put(set, {0x41});
        put(set, {0xB8 | r}); put32(set, e.to);
    } else { // REX also for sil, dil
        put(test, {0x40 | x, 0x80, 0xF8 | r, static_cast<int>(e.from & 0xFF)}); put(set, {0x40 | x, 0xB0 | r, static_cast<int>(e.to & 0xFF)});
    }
    Bytes out = test;
    if (!bothWays) { put(out, {0x75, static_cast<int>(set.size())}); join(out, set); return out; }
    const Bytes back = exchangeCode({e.reg, e.width, e.to, e.from});
    put(out, {0x75, static_cast<int>(set.size()) + 2}); join(out, set); put(out, {0xEB, static_cast<int>(back.size())}); join(out, back); return out;
}

std::optional<std::vector<Instruction>> coveredByJump(const Disassembler& disassembler, Address at, std::span<const std::uint8_t> code, const std::unordered_set<Address>& heads) {
    std::vector<Instruction> out; std::size_t n = 0; bool over = false, bad = false;
    disassembler.each(code, at, [&](const Instruction& q) {
        out.push_back(q); n += q.size; const std::string& name = q.mnemonic;
        if (over) { // behind the end of a function only its filling may lie under the jump
            if (name != "int3") { bad = true; return false; }
            return n < 5;
        }
        for (const char* never : {"loop", "jrcx", "jecx", "xbegin", "int", "ud2", "syscall"}) if (name.starts_with(never)) { bad = true; return false; }
        if (name == "call") {
            const cs_x86_op& to = q.operands()[0];
            if (n < 5) { bad = true; return false; } // its return address would lie in the jump
            if (to.type == X86_OP_REG ? to.reg == X86_REG_RSP : to.type == X86_OP_MEM ? to.mem.base == X86_REG_RSP || to.mem.base == X86_REG_ESP : to.type != X86_OP_IMM) { bad = true; return false; }
        }
        if (n >= 5) return false;
        if (name == "ret") { over = true; return true; }
        if (name == "jmp") { bad = true; return false; } // the next bytes belong to somebody else
        return true;
    });
    if (bad || n < 5) return std::nullopt;
    for (Address h = at + 1; h < at + n; ++h) if (heads.contains(h)) return std::nullopt;
    return out;
}

Bytes movedCode(std::span<const Instruction> instructions, Address to) {
    Bytes out;
    for (const Instruction& q : instructions) {
        const auto ops = q.operands(); const bool call = q.mnemonic == "call"; const Address back = q.end();
        if (call) { put(out, {0x68}); put32(out, static_cast<std::int64_t>(back)); put(out, {0xC7, 0x44, 0x24, 0x04}); put32(out, static_cast<std::int64_t>(back >> 32)); } // the original return address, so that the stack stays readable
        const Address here = to + out.size();
        if (relativeJump(q) || (call && ops[0].type == X86_OP_IMM)) {
            if (call || q.mnemonic == "jmp") put(out, {0xE9});
            else put(out, {0x0F, 0x80 | ((q.size >= 6 && q.bytes[q.size - 6] == 0x0F ? q.bytes[q.size - 5] : q.bytes[q.size - 2]) & 15)});
            put32(out, distance(ops[0].imm - static_cast<std::int64_t>(to + out.size() + 4))); continue;
        }
        Bytes raw(q.bytes, q.bytes + q.size);
        if (call) { std::uint8_t& m = raw[q.x86.encoding.modrm_offset]; m = static_cast<std::uint8_t>((m & ~0x38) | 0x20); } // call x -> jmp x
        if (std::ranges::any_of(ops, [](const cs_x86_op& o) { return o.type == X86_OP_MEM && o.mem.base == X86_REG_RIP; })) {
            std::int32_t away = 0; std::uint8_t* const place = raw.data() + q.x86.encoding.disp_offset; std::memcpy(&away, place, 4);
            away = distance(away + static_cast<std::int64_t>(q.address - here)); std::memcpy(place, &away, 4);
        }
        join(out, raw);
    }
    const Instruction& last = instructions.back();
    if (last.mnemonic != "jmp" && last.mnemonic != "ret" && last.mnemonic != "call") { const auto away = distance(static_cast<std::int64_t>(last.end() - (to + out.size() + 5))); put(out, {0xE9}); put32(out, away); }
    return out;
}

void Caves::reserve(Address around) {
    std::vector<std::pair<Address, Address>> found; Address at = around > 0x60010000 ? around - 0x60000000 : 0x10000; MEMORY_BASIC_INFORMATION q{};
    while (at < around + 0x60000000 && VirtualQueryEx(game_.handle(), reinterpret_cast<void*>(at), &q, sizeof q)) {
        const auto base = reinterpret_cast<Address>(q.BaseAddress), end = base + q.RegionSize, low = (base + 0xFFFF) & ~Address{0xFFFF};
        const auto away = [&](Address a) { return std::pair(a > around ? a - around : around - a, a); };
        if (q.State == MEM_FREE && low + size_ <= end) found.push_back(std::min(away(low), away((end - size_) & ~Address{0xFFFF})));
        at = end;
    }
    std::ranges::sort(found);
    for (std::size_t i = 0; i < std::min<std::size_t>(found.size(), 20); ++i) {
        own_ = reinterpret_cast<Address>(VirtualAllocEx(game_.handle(), reinterpret_cast<void*>(found[i].second), size_, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
        if (own_) return;
    }
    findFillings(around);
}

void Caves::findFillings(Address around) {
    free_.emplace(); const Module* const module = game_.moduleOf(around);
    if (!module) return;
    for (const Range& r : game_.ownCode(*module)) {
        const Bytes raw = game_.read(r.begin, r.end - r.begin);
        for (std::size_t i = 0; i < raw.size();) {
            std::size_t e = i; while (e < raw.size() && raw[e] == 0xCC) ++e;
            if (e - i >= 32) free_->push_back({e - i, r.begin + i});
            i = e + 1;
        }
    }
    const auto more = relocationList(*module); free_->insert(free_->end(), more.begin(), more.end()); std::ranges::sort(*free_);
    static std::size_t turn = 0; // two answers that are ready at the same time must not lie in the same gap
    if (!free_->empty()) std::ranges::rotate(*free_, free_->begin() + static_cast<std::ptrdiff_t>(8 * turn++ % free_->size()));
    all_ = *free_;
}

void Caves::fresh() {
    if (!free_) { if (used_ > size_ / 2) used_ = 0; }
    else if (free_->size() < all_.size() / 2) free_ = all_; // not at once: a thread that was put aside may still stand in one
}

std::size_t Caves::left(Address around) { if (!own_ && !free_) reserve(around); return free_ ? free_->size() : std::size_t{1} << 30; }

bool Caves::end(Address at, const std::unordered_set<Address>& heads) { return !fits(at, heads).empty() && covered_.at(at)->back().mnemonic == "int3"; }

// The list Windows needs to load a module at another address (.reloc): it is read while the module is loaded and never again. 007 First Light keeps every address
// around its code for itself and has no fillings, but 900 KB of this list.
std::vector<Caves::Gap> Caves::relocationList(const Module& module) const {
    const Bytes head = game_.read(module.base, 4096); std::vector<Gap> out;
    const auto value = [&]<class T>(T, std::size_t o) { T v{}; if (o + sizeof v <= head.size()) std::memcpy(&v, head.data() + o, sizeof v); return v; };
    const std::size_t pe = value(std::uint32_t{}, 0x3c), count = value(std::uint16_t{}, pe + 6), optional = value(std::uint16_t{}, pe + 20);
    const Address list = value(std::uint32_t{}, pe + 24 + 112 + 40); std::size_t size = value(std::uint32_t{}, pe + 24 + 112 + 44); bool plain = false;
    for (std::size_t q = pe + 24 + optional, i = 0; i < count; q += 40, ++i) {
        const Address have = value(std::uint32_t{}, q + 8), start = value(std::uint32_t{}, q + 12); const auto flags = value(std::uint32_t{}, q + 36);
        plain |= start <= list && list + size <= start + have && (flags & 0x22000000) == 0x02000000; // a part that Windows may throw away after loading, and no code
    }
    size = std::min<std::size_t>(size, 1 << 18); DWORD old = 0;
    if (!plain || !size || !VirtualProtectEx(game_.handle(), reinterpret_cast<void*>(module.base + list), size, PAGE_EXECUTE_READWRITE, &old)) return out;
    const Address begin = (module.base + list + 15) & ~Address{15}, end = module.base + list + size, big = begin + (end - begin) / 4 / 160 * 160;
    for (Address x = begin; x < big; x += 160) out.push_back({160, x});
    for (Address x = big; x + 63 < end; x += 64) out.push_back({64, x});
    return out;
}

std::optional<Address> Caves::room(Address around, std::size_t size) {
    if (!own_ && !free_) reserve(around);
    const auto reach = [&](Address a) { return (a > around ? a - around : around - a) < 0x70000000; };
    if (!free_) {
        if (!reach(own_) || used_ + size > size_) throw std::runtime_error("no room near the code of the game");
        const Address at = own_ + used_; used_ += (size + 15) & ~std::size_t{15}; return at;
    }
    const auto it = std::ranges::find_if(*free_, [&](const Gap& g) { return g.size >= size && reach(g.at); });
    if (it == free_->end()) return std::nullopt;
    const Address at = it->at; free_->erase(it); return at;
}

Bytes Caves::fits(Address at, const std::unordered_set<Address>& heads) {
    auto it = covered_.find(at);
    if (it == covered_.end()) { const Bytes raw = game_.read(at, 48); it = covered_.emplace(at, raw.empty() ? std::nullopt : coveredByJump(disassembler_, at, raw, heads)).first; }
    Bytes out;
    if (it->second) for (const Instruction& q : *it->second) out.insert(out.end(), q.bytes, q.bytes + q.size);
    return out;
}

std::vector<CodeChange> Caves::build(const std::map<Address, std::vector<Exchange>>& places, const std::unordered_set<Address>& heads, bool bothWays) {
    std::vector<CodeChange> out;
    for (const auto& [at, exchanges] : places) {
        const Bytes before = fits(at, heads);
        if (before.empty()) continue;
        const auto& covered = *covered_.at(at); Bytes piece{0x9C}; // pushfq
        for (const Exchange& e : exchanges) join(piece, exchangeCode(e, bothWays));
        piece.push_back(0x9D); // popfq
        const auto place = room(at, piece.size() + movedCode(covered, at).size());
        if (!place) continue;
        join(piece, movedCode(covered, *place + piece.size()));
        if (!game_.write(*place, piece)) throw std::runtime_error("the added code could not be written");
        CodeChange c{at, before, {0xE9}}; put32(c.after, distance(static_cast<std::int64_t>(*place - at - 5))); c.after.resize(before.size(), 0x90); out.push_back(std::move(c));
    }
    return out;
}

} // namespace asb::icons

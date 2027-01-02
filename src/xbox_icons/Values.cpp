#include "Values.h"

#include <algorithm>
#include <format>
#include <iterator>
#include <set>

namespace asb::icons {
namespace {

constexpr int StackPointer = 4, OnStack = 17;
constexpr std::uint32_t Kept = 0b1111'0000'1110'1000; // registers a called function has to give back unchanged: rbx, rbp, rsi, rdi, r12 .. r15

constexpr bool has(std::uint32_t registers, int reg) { return registers >> reg & 1; }
constexpr bool kept(int reg) { return has(Kept, reg); }
constexpr bool argument(int reg) { return reg == 1 || reg == 2 || reg == 8 || reg == 9; }
constexpr bool movesIt(Verb v) { return v == Verb::Mov || v == Verb::Movzx || v == Verb::MovOther; } // mov, movzx, movsxd, movaps ...

std::uint16_t families(const std::vector<x86_reg>& registers) {
    std::uint32_t out = 0;
    for (const x86_reg r : registers) out |= 1u << familyOf(r);
    return static_cast<std::uint16_t>(out); // NoRegister falls off the end
}

Kind kindOf(const std::string& m) {
    if (m == "call") return Kind::Call;
    if (m == "ret" || m == "int3" || m == "ud2") return Kind::Ret;
    if (m == "jmp") return Kind::Jump;
    if (m.starts_with('j')) return Kind::Branch;
    return m == "pop" ? Kind::Pop : Kind::Plain;
}

Verb verbOf(const std::string& m) {
    if (m.starts_with("mov")) return m == "mov" ? Verb::Mov : m == "movzx" ? Verb::Movzx : Verb::MovOther;
    if (m.starts_with("lock")) return Verb::Lock;
    if (m == "lea") return Verb::Lea;
    if (m == "add") return Verb::Add;
    if (m == "sub") return Verb::Sub;
    if (m == "imul") return Verb::Imul;
    if (m == "shl") return Verb::Shl;
    if (m == "ret") return Verb::Ret;
    for (const char* shift : {"shr", "sal", "sar", "rol", "ror", "shld", "shrd", "rcl", "rcr"}) if (m == shift) return Verb::Shift;
    return Verb::Other;
}

// Where a value is at the moment: in a register, or on the stack.
struct Home {
    int reg = NoRegister; // OnStack: `size` bytes at [rsp + at]
    std::int64_t at = 0;
    int size = 0;
    auto operator<=>(const Home&) const = default;
};

using Pair = std::pair<std::uint64_t, std::uint64_t>;
Pair pairOf(const Point& p) { return {p.from, p.to}; }

Points slice(const Points& points, std::size_t from, std::size_t count) {
    from = std::min(from, points.size()); count = std::min(count, points.size() - from);
    return {points.begin() + static_cast<std::ptrdiff_t>(from), points.begin() + static_cast<std::ptrdiff_t>(from + count)};
}

} // namespace

int familyOf(x86_reg reg) {
    static const auto table = [] {
        std::array<std::uint8_t, X86_REG_ENDING> out; out.fill(NoRegister);
        constexpr x86_reg first[8][5] = {{X86_REG_RAX, X86_REG_EAX, X86_REG_AX, X86_REG_AL, X86_REG_AH}, {X86_REG_RCX, X86_REG_ECX, X86_REG_CX, X86_REG_CL, X86_REG_CH}, {X86_REG_RDX, X86_REG_EDX, X86_REG_DX, X86_REG_DL, X86_REG_DH},
            {X86_REG_RBX, X86_REG_EBX, X86_REG_BX, X86_REG_BL, X86_REG_BH}, {X86_REG_RSP, X86_REG_ESP, X86_REG_SP, X86_REG_SPL, X86_REG_SPL}, {X86_REG_RBP, X86_REG_EBP, X86_REG_BP, X86_REG_BPL, X86_REG_BPL},
            {X86_REG_RSI, X86_REG_ESI, X86_REG_SI, X86_REG_SIL, X86_REG_SIL}, {X86_REG_RDI, X86_REG_EDI, X86_REG_DI, X86_REG_DIL, X86_REG_DIL}};
        for (int i = 0; i < 8; ++i) {
            for (const x86_reg r : first[i]) out[r] = static_cast<std::uint8_t>(i);
            for (const x86_reg r : {X86_REG_R8, X86_REG_R8D, X86_REG_R8W, X86_REG_R8B}) out[static_cast<std::size_t>(r) + i] = static_cast<std::uint8_t>(8 + i);
        }
        return out;
    }();
    return reg < X86_REG_ENDING ? table[reg] : NoRegister;
}

const Step* Body::find(Address at) const {
    const auto it = std::ranges::lower_bound(steps_, at, {}, &Step::at);
    return it != steps_.end() && it->at == at ? &*it : nullptr;
}

const Body& ValueRules::body(Address start, Address end) {
    const auto [it, fresh] = bodies_.try_emplace(start); Body& out = it->second;
    if (!fresh) return out;
    std::vector<x86_reg> read, written;
    disassembler_.each(code_.bytes(start, end - start), start, [&](const Instruction& q) {
        const auto ops = q.operands(); disassembler_.registers(q, read, written);
        Step s{.at = q.address, .next = q.end(), .read = families(read), .written = families(written), .kind = kindOf(q.mnemonic), .verb = verbOf(q.mnemonic), .count = static_cast<std::uint8_t>(ops.size()), .first = static_cast<std::uint32_t>(out.operands_.size())};
        if (!ops.empty() && ops[0].type == X86_OP_IMM && (s.kind == Kind::Call || q.mnemonic.starts_with('j'))) s.to = static_cast<Address>(ops[0].imm);
        if ((q.mnemonic == "xor" || q.mnemonic == "sub") && ops.size() == 2 && ops[0].type == X86_OP_REG && ops[1].type == X86_OP_REG && ops[0].reg == ops[1].reg) s.read = 0; // only a way to write 0
        for (const cs_x86_op& o : ops) {
            Operand p{.type = static_cast<std::uint8_t>(o.type), .size = o.size};
            if (o.type == X86_OP_REG) p.reg = static_cast<std::uint8_t>(familyOf(o.reg));
            if (o.type == X86_OP_MEM) { p.base = static_cast<std::uint8_t>(familyOf(o.mem.base)); p.index = static_cast<std::uint8_t>(familyOf(o.mem.index)); p.indexed = o.mem.index != X86_REG_INVALID; p.scale = o.mem.scale; p.value = o.mem.disp; }
            if (o.type == X86_OP_IMM) p.value = o.imm;
            out.operands_.push_back(p);
        }
        out.steps_.push_back(s); return true;
    });
    return out;
}

Address ValueRules::functionOf(Address at) const { const auto r = code_.region(at); return r ? r->begin : at; }

// Not put to use: what a call left behind (the called function may use rcx, rdx, r8 .. r11 as it likes), what belongs to the caller (the caller has places of its own), what is written over
// before anybody reads it.
bool ValueRules::alive(Address a, int reg) {
    const auto r = code_.region(a);
    if (!r) { // a small function without a record: only its arguments count, and what it reads right away
        if (reg == 10 || reg == 11) {
            bool used = false; std::vector<x86_reg> read, written;
            disassembler_.each(code_.bytes(a, 160), a, [&](const Instruction& q) {
                disassembler_.registers(q, read, written); used = has(families(read), reg);
                return !used && !has(families(written), reg) && q.mnemonic != "ret" && q.mnemonic != "jmp" && q.mnemonic != "int3";
            });
            if (!used) return false;
        }
        return !kept(reg);
    }
    const Body& b = body(r->begin, r->end);
    if (!b.find(a)) return false;
    enum class From { Entry, Elsewhere, Result, LeftOver, Own } last = From::Entry;
    bool cut = false; // the way from the instruction before ends there: this one is reached from elsewhere only
    for (const Step& s : b.steps()) { // what happened to the register on the way here, in the order of the addresses
        if (s.at >= a) break;
        if (cut) last = From::Elsewhere;
        if (s.kind == Kind::Call && !kept(reg)) last = reg == 0 ? From::Result : From::LeftOver;
        else if (has(s.written, reg)) last = s.kind == Kind::Pop ? From::Entry : From::Own;
        cut = s.kind == Kind::Jump || s.kind == Kind::Ret;
    }
    if (cut) last = From::Elsewhere;
    if (last == From::LeftOver || (last == From::Entry && ((kept(reg) && code_.whole(r->begin)) || reg == 0 || reg == 10 || reg == 11))) return false;
    std::vector<Address> todo{a}; std::unordered_set<Address> seen;
    while (!todo.empty()) {
        const Step* s = b.find(todo.back()); todo.pop_back();
        while (s && !seen.contains(s->at)) {
            if (seen.size() > 400) return true;
            seen.insert(s->at);
            if (has(s->read, reg)) return true;
            if (s->kind == Kind::Call && !kept(reg)) { if (argument(reg)) return true; break; }
            if (has(s->written, reg) || s->kind == Kind::Ret) { if (s->kind == Kind::Ret && reg == 0) return true; break; }
            if (s->kind == Kind::Branch && s->to) todo.push_back(*s->to);
            if (s->kind == Kind::Jump) {
                if (!s->to) { const auto more = code_.switches(s->at); todo.insert(todo.end(), more.begin(), more.end()); }
                else if (b.find(*s->to)) todo.push_back(*s->to);
                else if (argument(reg)) return true; // goes on in another function with the same arguments
                break;
            }
            s = b.find(s->next);
        }
    }
    return false;
}

// What lies between the fillings (int3) before and after the place.
std::optional<Range> ValueRules::leaf(Address a) const {
    const auto q = code_.inside(a);
    if (!q) return std::nullopt;
    const auto filled = [&](std::size_t i) { return q->bytes[i] == 0xCC && q->bytes[i + 1] == 0xCC; };
    const std::size_t o = a - q->begin, low = o > 512 ? o - 512 : 0, high = std::min(o + 512, q->bytes.size());
    std::size_t before = std::min(o, q->bytes.size()), after = o;
    while (before >= low + 2 && !filled(before - 2)) --before;
    while (after + 2 <= high && !filled(after)) ++after;
    if (before < low + 2 || after + 2 > high) return std::nullopt;
    return Range{q->begin + before, q->begin + after};
}

// By the instruction that brought it (on every way to this place) or else by the next one that reads it. The kind of a pad often is one byte (always in Unreal Engine), the number of a device
// never was so far.
bool ValueRules::tiny(const Point& p) {
    auto r = code_.region(p.at);
    if (!r) r = leaf(p.at);
    if (!r) return false;
    const Body& b = body(r->begin, r->end); const auto& steps = b.steps();
    enum : signed char { Unknown = -1, No, Yes };
    std::vector<signed char> ways(steps.size(), Unknown); bool own = false;
    for (bool changed = true; changed;) { // until the ways back up are known as well
        changed = own = false; bool cut = false;
        for (std::size_t i = 0; i < steps.size(); ++i) {
            const Step& s = steps[i]; own = cut ? ways[i] == Yes : own && ways[i] != No;
            if (s.at >= p.at) break;
            if (s.kind == Kind::Call && !kept(p.reg)) own = false;
            else if (has(s.written, p.reg)) { const auto ops = b.operands(s); own = movesIt(s.verb) && ops.size() == 2 && ops[1].size == 1; }
            if (const Step* const to = s.to && s.kind != Kind::Call ? b.find(*s.to) : nullptr) {
                signed char& way = ways[static_cast<std::size_t>(to - steps.data())]; const signed char now = way != No && own ? Yes : No;
                changed |= way != now; way = now;
            }
            cut = s.kind == Kind::Jump || s.kind == Kind::Ret;
        }
    }
    if (own) return true;
    std::uint32_t held = 1u << p.reg;
    for (const Step& s : steps) {
        if (s.at < p.at) continue;
        if (held & s.read) {
            auto ops = b.operands(s);
            if (s.verb == Verb::Shift || s.verb == Verb::Shl) ops = ops.first(std::min<std::size_t>(ops.size(), 1)); // how far to shift is always in cl
            if (std::ranges::any_of(ops, [&](const Operand& o) { return o.type == X86_OP_REG && has(held, o.reg) && o.size == 1; })) return true;
            if (s.verb != Verb::Mov || std::ranges::any_of(ops, [](const Operand& o) { return o.type != X86_OP_REG; })) return false;
            held = (held & ~static_cast<std::uint32_t>(s.written)) | 1u << ops[0].reg; // a copy: whoever reads that one decides
        } else held &= ~static_cast<std::uint32_t>(s.written);
        if (s.kind == Kind::Call) held &= Kept;
        if (!held || s.kind == Kind::Jump || s.kind == Kind::Ret) return false;
    }
    return false;
}

// With one pad at a time on the bus another number than the game has just written down closes it: numbers go in the order in which the devices came (Mortal Shell II: 1->2, or 3->1, which is the
// kind of the pad there as well).
bool ValueRules::number(const Point& p, bool alone) { return alone && p.biggest() < 16 && !tiny(p); }

// Copies in other registers are followed, and what is worked out from it: an offset added to a place writes over something else (Assassin's Creed Black Flag ended itself that way). Of a big
// number only the sums: a shifted or cut one is no place. What goes into memory by an instruction of its own for several threads (lock) is bookkeeping, the next free number of a pool or an
// amount: with a wrong one the game goes down a while later. Such numbers often take the way over the stack, so that is followed as well. A letter of a text counts as a place too.
Use ValueRules::use(const Point& p) {
    const auto r = code_.region(p.at); const bool small = p.biggest() < 4096;
    const auto place = [&](std::uint64_t v) { return v == 0 || mapped_(v); };
    if (p.width == 8 && p.biggest() >= 1 << 16 && p.from % 4 == 0 && p.to % 4 == 0 && place(p.from) && place(p.to)) return Use::Place; // handed on only, but it is an address, or none
    const auto letter = [](std::uint64_t v) { return 0x20 <= v && v < 0x7f; };
    if (letter(p.from) && letter(p.to)) { // the first letters of two names? In a function that reads letters the exchange would change every text of the game (Mortal Shell II: D -> X)
        const Range all = r ? *r : leaf(p.at).value_or(Range{p.at, p.at}); const Body& b = body(all.begin, all.end);
        return std::ranges::any_of(b.steps(), [&](const Step& s) { const auto o = b.operands(s); return movesIt(s.verb) && o.size() == 2 && o[0].type == X86_OP_REG && o[0].reg == p.reg && o[1].type == X86_OP_MEM && o[1].size <= 2; }) ? Use::Place : Use::Table;
    }
    if (!r) return Use::PadKind;
    struct Way { Address at; Home home; int deep; };
    const Body& b = body(r->begin, r->end); std::vector<Way> todo{{p.at, {p.reg}, 3}}; std::set<std::pair<Address, Home>> seen; std::uint32_t steps = 0; // registers with a number times the size of one thing in a list
    while (!todo.empty() && seen.size() < 600) {
        const auto [at, home, deep] = todo.back(); todo.pop_back(); const int reg = home.reg;
        for (const Step* s = b.find(at); s && seen.insert({s->at, home}).second;) {
            const auto ops = b.operands(*s); const bool mov = movesIt(s->verb), read = has(s->read, reg); int into = NoRegister;
            const auto toStack = [&](const Operand& o) { return o.type == X86_OP_MEM && o.base == StackPointer && !o.indexed; };
            if (reg == OnStack) {
                const bool touched = s->verb != Verb::Lea && std::ranges::any_of(ops, [&](const Operand& o) { return toStack(o) && o.value < home.at + home.size && home.at < o.value + o.size; });
                if (touched && mov && ops[0].type == X86_OP_MEM) break; // written over
                if (touched && mov && ops[0].type == X86_OP_REG && deep) todo.push_back({s->next, {ops[0].reg}, deep - 1});
            } else if (read) {
                if (s->verb != Verb::Lea && std::ranges::any_of(ops, [&](const Operand& o) { return o.type == X86_OP_MEM && (o.base == reg || o.index == reg); })) return small ? Use::Table : Use::Place;
                if (s->kind == Kind::Call && ops[0].type == X86_OP_REG) return small ? Use::Table : Use::Place;
                if (s->verb == Verb::Lock) return Use::Place;
                if ((s->verb == Verb::Add || s->verb == Verb::Sub) && ops[0].type == X86_OP_MEM) return Use::Table; // an amount
                if (small && !ops.empty() && ops[0].type == X86_OP_REG && ops[0].size == 8) { // the length of a list: its end is worked out from it, and with another one the game reads what is not there (Silent Hill 2)
                    if (s->verb == Verb::Add && has(steps, reg) && ops[1].type == X86_OP_REG && ops[1].reg != ops[0].reg) return Use::Table;
                    if (s->verb == Verb::Lea && ops[1].scale > 2 && ops[1].index == reg && ops[1].base != NoRegister && ops[1].base != reg) return Use::Table;
                    if ((s->verb == Verb::Imul && ops.size() == 3 && ops[2].value >= 4) || (s->verb == Verb::Shl && ops[1].type == X86_OP_IMM && ops[1].value >= 2)) steps |= 1u << ops[0].reg;
                }
                if (deep && mov && toStack(ops[0])) todo.push_back({s->next, {OnStack, ops[0].value, ops[0].size}, deep - 1});
                const bool sum = s->verb == Verb::Add || s->verb == Verb::Lea, whole = mov && (s->verb != Verb::Movzx || p.biggest() < 65536);
                if (!ops.empty() && ops[0].type == X86_OP_REG && ((small && s->kind == Kind::Plain) || sum || whole)) into = ops[0].reg;
                if (deep && has(s->written, into) && into != reg) todo.push_back({s->next, {into}, deep - 1});
            }
            if (s->kind == Kind::Ret || (s->kind == Kind::Call && !kept(reg)) || (has(s->written, reg) && !(read && into == reg && (small || s->verb == Verb::Add)))) break;
            if (s->kind == Kind::Branch && s->to) todo.push_back({*s->to, home, deep});
            if (s->kind == Kind::Jump && !s->to) { for (const Address t : code_.switches(s->at)) todo.push_back({t, home, deep}); break; }
            s = b.find(s->kind == Kind::Jump ? *s->to : s->next);
        }
    }
    return Use::PadKind;
}

// Points with the same pair of values belong together. The type of the pad is passed on by many functions: the pairs that turn up in most of them get a test of their own first, nothing else in
// it. The rest shares tests, in the order in which it ran: the type comes before everything that is worked out from it (texts, sizes, counts).
Groups ValueRules::groups(const Points& points, const Findings& known, const Fits& fits, std::size_t least) {
    Groups out; const std::size_t room = points.empty() ? 1 << 30 : std::min<std::size_t>(known.room / 2, 1500); // how many pieces find room at once
    if (!room) return out;
    // Nothing against a size, a place or a number: two kinds are two small numbers or two big ones (names, checksums).
    const auto odd = [](const Point& p) { const auto none = [](std::uint64_t v) { return v == 0x7fffffff || v == 0xffffffff || v == ~0ull; }; return (std::min(p.from, p.to) < 256 && p.biggest() >= 4096) || none(p.from) || none(p.to); };
    Points hot, last, between, numbers, plain;
    for (const Point& p : points) {
        const auto use = known.uses.find(p);
        if (known.burnt && known.burnt(p)) hot.push_back(p); // a game went down with these
        else if ((use != known.uses.end() && use->second == Use::Table) || odd(p)) last.push_back(p); // a wrong number may read beyond a table; or they are no two kinds of anything: last, and few at a time
        else if (16 <= p.biggest() && p.biggest() < 4096) between.push_back(p); // lengths, amounts, flags: in eleven games the kind of a pad was a number below 16 or the big number of a name, and a wrong length closes a game
        else if (number(p, known.alone)) numbers.push_back(p);
        else plain.push_back(p);
    }
    const auto turn = [&](const Point& p) { const auto it = known.order.find(p.at); return std::tuple(!p.always, it == known.order.end() ? 1e9 : it->second, p); };
    const auto inOrder = [&](Points part) { std::ranges::sort(part, {}, turn); return part; };
    const auto join = [](auto& to, const auto& more) { to.insert(to.end(), more.begin(), more.end()); };
    const auto cut = [&](const Points& part, std::size_t size) { std::vector<Points> tests; for (std::size_t i = 0; i < part.size(); i += size) join(tests, layers(slice(part, i, size), fits)); return tests; };
    const std::size_t size = std::min(least * 3 / 2, room);
    const auto share = [&](const Points& part) {
        struct SamePair { double rank; Pair pair; std::size_t functions; Points points; };
        std::map<Pair, Points> by; for (const Point& p : part) by[pairOf(p)].push_back(p);
        std::vector<SamePair> pairs;
        for (auto& [pair, same] : by) {
            std::unordered_set<Address> functions; for (const Point& p : same) functions.insert(functionOf(p.at));
            const double many = static_cast<double>(functions.size()); pairs.push_back({-many / (same[0].biggest() < 2 ? 3 : 1), pair, functions.size(), std::move(same)}); // 0 and 1 mean many things
        }
        std::ranges::sort(pairs, {}, [](const SamePair& g) { return std::pair(g.rank, g.pair); });
        std::vector<std::vector<Points>> own; Points rest; std::size_t most = 0;
        for (const SamePair& g : pairs) {
            out.pairs.push_back(g.points);
            if (g.functions >= 4 || (g.points.size() >= 6 && g.points[0].biggest() > 1)) { own.push_back(cut(inOrder(g.points), size)); most = std::max(most, own.back().size()); }
            else join(rest, g.points);
        }
        std::vector<Points> alike; Points always, less; std::size_t n = 0;
        for (std::size_t i = 0; i < most; ++i) // a first test for every pair, then a second one ...
            for (const auto& g : own) {
                if (i >= g.size()) continue;
                if (g[i].size() < (n++ < 3 ? 5u : 10u)) join(less, g[i]); else alike.push_back(g[i]); // a handful is not worth a test of its own
            }
        Points changing; for (const Point& p : inOrder(rest)) (p.always ? always : changing).push_back(p);
        join(always, less); std::vector<Points> others = cut(changing, size); join(others, cut(always, size));
        std::vector<Points> tests;
        for (std::size_t a = 0, o = 0; a < alike.size() || o < others.size();) {
            for (int i = 0; i < 3 && a < alike.size(); ++i) tests.push_back(alike[a++]);
            if (o < others.size()) tests.push_back(others[o++]);
        }
        if (known.oneIcon) std::ranges::stable_sort(tests, {}, [](const Points& g) { return std::ranges::all_of(g, [](const Point& p) { return p.biggest() >= 256; }); }); // the numbers of single pictures: thing()
        join(out.tests, tests);
    };
    out.later = numbers.size(); share(plain); share(numbers); // the same groups, but after all others
    join(out.tests, cut(inOrder(between), 12)); join(out.tests, cut(inOrder(last), 6)); join(out.tests, cut(inOrder(hot), 6));
    return out;
}

std::vector<Points> layers(Points part, const Fits& fits) {
    std::vector<Points> out;
    while (!part.empty()) {
        std::ranges::sort(part); Address at = 0, end = 0; Points now, later;
        for (const Point& p : part) {
            if (p.at < end && p.at != at) later.push_back(p);
            else { now.push_back(p); at = p.at; end = at + fits(at).size(); }
        }
        std::ranges::sort(now, {}, [](const Point& p) { return std::pair(pairOf(p), p); }); out.push_back(std::move(now)); part = std::move(later);
    }
    return out;
}

std::vector<Points> halves(const Points& group) {
    std::vector<Pair> pairs; for (const Point& p : group) if (std::ranges::find(pairs, pairOf(p)) == pairs.end()) pairs.push_back(pairOf(p));
    if (pairs.size() < 2) return {};
    const auto half = pairs.begin() + static_cast<std::ptrdiff_t>((pairs.size() + 1) / 2); std::vector<Points> out(2);
    for (const Point& p : group) out[std::find(pairs.begin(), half, pairOf(p)) == half].push_back(p);
    return out;
}

std::string values(const Points& points) {
    std::set<Pair> all; for (const Point& p : points) all.insert(pairOf(p));
    std::string out; int n = 0;
    for (const auto& [from, to] : all) { if (n++ == 3) break; out += std::format("{}{:#x}->{:#x}", n > 1 ? ", " : "", from, to); }
    return all.size() > 3 ? out + std::format(" and {} more", all.size() - 3) : out;
}

// No sign of life although this screen can give one: the game hears neither pad nor keyboard any more, and the icons only stay.
bool heard(const WorkingPlace& q, bool canAnswer) { return q.hears != false && q.wrong != Wrong::Stick && (q.hears == true || !canAnswer); }

bool good(const WorkingPlace& q, bool canAnswer) { return heard(q, canAnswer) && q.anew != false; }

// With one single icon on the screen a big number may be this one picture and no kind of pad (Sons Of The Forest: the cross became an A, the circle stayed): only when nothing else is found.
bool thing(const WorkingPlace& q, bool oneIcon) { return oneIcon && std::ranges::any_of(q.points, [](const Point& p) { return p.biggest() >= 256; }); }

// The number of a text can be another one after the next launch.
bool lasting(const WorkingPlace& q, bool oneIcon) { return std::ranges::all_of(q.points, [](const Point& p) { return p.biggest() >> 16 == 0; }) && !thing(q, oneIcon); }

bool close(const WorkingPlace& q, bool canAnswer, bool oneIcon, double seconds, double enough, bool mustLast) {
    return good(q, canAnswer) && q.share <= (seconds < 1.5 * enough ? .5 : .65) && q.wrong == Wrong::Nothing && (mustLast ? lasting(q, oneIcon) : !thing(q, oneIcon) || seconds > 2 * enough);
}

// The end of a function that four or more places ask comes before the places themselves: they draw the icons of this screen only, and of course much follows it (Metro 2033 Redux, found in a
// dialog: 73 % there, 43 % for two of the eight that ask). If the effects of the triggers went with it, the trial in play goes on to the next one.
// One place that is proved (swapped) comes before several that only work together: these are copies of the same question, and another screen can have one more.
Rank rank(const WorkingPlace& q, bool thing, bool lasting, int leads) {
    const bool much = q.share > .5;
    return {q.wrong != Wrong::Nothing, thing, q.asked < 4, much, !lasting, q.anew != true, much ? q.share : -leads, much ? 0 : -q.share};
}

Points narrow(Points points, bool sure, Points& least, const Trial& trial, Deadline end) {
    while (points.size() > 1 && std::chrono::steady_clock::now() < end) { // when one half does not work the other one is taken for granted and only looked at when a single place is left
        Points half = slice(points, points.size() / 2, points.size()); sure = trial(half) > .8;
        if (sure) least = points = std::move(half); else points.resize(points.size() / 2);
    }
    return points.size() == 1 && (sure || trial(points) > .8) ? points : Points{};
}

// What does each do alone? The strongest go in first until it is enough, then those leave again that were not needed (Metro 2033 Redux: 8 tests instead of 27).
Points handful(const Points& points, const Trial& trial) {
    std::vector<std::pair<double, Point>> alone; Points out;
    for (const Point& p : points) alone.emplace_back(trial({p}), p);
    for (const auto& [icons, p] : alone) if (icons > .8) out = {p};
    if (!out.empty()) return out; // the last one that works alone
    std::ranges::stable_sort(alone, std::greater{}, &std::pair<double, Point>::first);
    for (const auto& [icons, p] : alone) { out.push_back(p); if (out.size() > 1 && trial(out) > .8) break; }
    const Points all = out;
    for (std::size_t i = all.size() - std::min<std::size_t>(all.size(), 1); i-- > 0;) {
        Points rest = out; std::erase(rest, all[i]);
        if (rest.size() > 1 && trial(rest) > .8) out = std::move(rest);
    }
    return out;
}

Points fewest(const Points& points, const Trial& trial, Deadline end, bool single, int most) {
    std::map<Points, double> seen; int tests = 0;
    const Trial once = [&](const Points& part) { // the same places are not tried twice
        Points key = part; std::ranges::sort(key); const auto it = seen.find(key);
        if (it != seen.end()) return it->second;
        ++tests; return seen[std::move(key)] = trial(part);
    };
    Points least = points; const Points one = narrow(points, true, least, once, end);
    if (!one.empty() || single) return one;
    Points left = std::move(least); std::size_t n = 2; most += tests;
    while (left.size() > 1 && std::chrono::steady_clock::now() < end) {
        if (tests > most) return {};
        if (left.size() <= 8) return handful(left, once);
        const std::size_t size = std::max<std::size_t>(1, (left.size() + n - 1) / n); std::vector<Points> parts; Points hit;
        for (std::size_t i = 0; i < left.size(); i += size) parts.push_back(slice(left, i, size));
        for (std::size_t i = parts.size(); i-- > 0 && hit.empty();) if (once(parts[i]) > .8) hit = parts[i];
        if (!hit.empty()) { left = std::move(hit); n = 2; continue; }
        for (std::size_t i = 0; i < parts.size() && parts.size() > 2 && hit.empty(); ++i) {
            Points rest; for (std::size_t j = 0; j < parts.size(); ++j) if (j != i) rest.insert(rest.end(), parts[j].begin(), parts[j].end());
            if (once(rest) > .8) hit = std::move(rest);
        }
        if (!hit.empty()) { left = std::move(hit); n = std::max<std::size_t>(n - 1, 2); continue; }
        if (size == 1) break;
        n = std::min(left.size(), n * 2);
    }
    return left;
}

Point deafener(Points group, const Trial& trial) {
    while (group.size() > 1) { Points half = slice(group, group.size() / 2, group.size()); if (trial(half) < 0) group = std::move(half); else group.resize(group.size() / 2); }
    return group.at(0);
}

} // namespace asb::icons

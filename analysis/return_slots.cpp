// Static return-slot analysis for synthetic x86-64 code.
//
// This file implements stackaudit::analyze (see analysis/contract.md).  It only
// reads the supplied machine-code bytes; it never executes them and never
// turns symbolic stack offsets into host pointers.
//
// The search is a priority-ordered graph exploration over complete abstract
// states.  A node's witness vector is the sequence of instruction-start
// offsets leading to (and including) the instruction about to execute, so the
// priority key is exactly the corruption/endpoint ordering key: fewest
// executed instructions first, then lexicographic offset vector.  States are
// deduplicated by their full canonical identity (PC, active call frames,
// register aliases, byte provenance tags and dirty masks); coherent store
// identities are renumbered canonically so loop states compare equal.

#include "analysis/return_slots.h"

#include "../src/hde/hde64.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <queue>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace stackaudit {
namespace {

constexpr int64_t STK_LO = -256;
constexpr int64_t STK_HI = 8;  // exclusive upper bound

constexpr unsigned REG_RSP = 4;
constexpr unsigned REG_RBP = 5;

// ---------------------------------------------------------------------------
// Abstract state
// ---------------------------------------------------------------------------

// A memory byte tag.  group == 0 means the byte does not belong to a coherent
// 64-bit Stack-pointer store (unknown initial bytes, return-address bytes and
// scalar writes all land here).  Otherwise (group, pos) identifies the exact
// byte position inside one coherent eight-byte pointer store.
struct Tag {
    std::uint16_t group = 0;
    std::uint8_t pos = 0;
};

struct Frame {
    std::int64_t off = 0;          // slot base, relative to initial RSP
    std::size_t call_pc = 0;       // CALL instruction PC (root: code length)
    std::size_t ret_pc = 0;        // saved continuation
    std::uint8_t dirty = 0;        // bit i <=> byte off+i was ordinary-written
};

struct State {
    std::size_t pc = 0;
    std::int64_t reg_off[16]{};    // valid when bit i of reg_stack is set
    std::uint16_t reg_stack = 0;   // bit i: register i holds Stack(reg_off[i])
    std::array<Tag, static_cast<std::size_t>(STK_HI - STK_LO)> mem{};
    // Canonical live store identities: group id g (1-based) -> stored offset.
    std::vector<std::int64_t> group_off;
    std::vector<Frame> frames;  // root frame first; back() is the top call

    bool is_stack(unsigned r) const { return (reg_stack >> r) & 1u; }
    void set_unknown(unsigned r) {
        reg_stack &= static_cast<std::uint16_t>(~(1u << r));
        reg_off[r] = 0;
    }
    void set_stack(unsigned r, std::int64_t off) {
        reg_stack |= static_cast<std::uint16_t>(1u << r);
        reg_off[r] = off;
    }

    std::size_t mem_index(std::int64_t addr) const {
        return static_cast<std::size_t>(addr - STK_LO);
    }
};

bool operator==(const Frame &a, const Frame &b) {
    return a.off == b.off && a.call_pc == b.call_pc &&
           a.ret_pc == b.ret_pc && a.dirty == b.dirty;
}

bool operator==(const State &a, const State &b) {
    if (a.pc != b.pc || a.reg_stack != b.reg_stack ||
        a.group_off != b.group_off || a.frames != b.frames)
        return false;
    for (unsigned i = 0; i < 16; ++i)
        if (a.reg_off[i] != b.reg_off[i]) return false;
    for (std::size_t i = 0; i < a.mem.size(); ++i)
        if (a.mem[i].group != b.mem[i].group || a.mem[i].pos != b.mem[i].pos)
            return false;
    return true;
}

struct StateHash {
    std::size_t operator()(const State &s) const noexcept {
        std::uint64_t h = 1469598103934665603ULL;
        auto feed = [&](const void *p, std::size_t n) {
            const auto *b = static_cast<const std::uint8_t *>(p);
            for (std::size_t i = 0; i < n; ++i) {
                h ^= b[i];
                h *= 1099511628211ULL;
            }
        };
        feed(&s.pc, sizeof(s.pc));
        feed(&s.reg_stack, sizeof(s.reg_stack));
        feed(s.reg_off, sizeof(s.reg_off));
        // Hash only the logical tag fields (never struct padding), matching
        // operator== so canonical-equivalent states always share a bucket.
        for (const Tag &t : s.mem) {
            feed(&t.group, sizeof(t.group));
            feed(&t.pos, sizeof(t.pos));
        }
        std::size_t gs = s.group_off.size();
        feed(&gs, sizeof(gs));
        if (gs) feed(s.group_off.data(), gs * sizeof(std::int64_t));
        std::size_t fs = s.frames.size();
        feed(&fs, sizeof(fs));
        for (const Frame &f : s.frames) {
            feed(&f.off, sizeof(f.off));
            feed(&f.call_pc, sizeof(f.call_pc));
            feed(&f.ret_pc, sizeof(f.ret_pc));
            feed(&f.dirty, sizeof(f.dirty));
        }
        return static_cast<std::size_t>(h);
    }
};

// Renumber live store identities by first appearance scanning stack bytes from
// -256 upward, so states that differ only by absolute group ids compare equal.
void canonicalize(State &s) {
    std::unordered_map<std::uint32_t, std::uint16_t> remap;
    std::vector<std::int64_t> rebuilt;
    std::uint16_t next = 1;
    for (Tag &t : s.mem) {
        if (t.group == 0) continue;
        auto it = remap.find(static_cast<std::uint32_t>(t.group));
        if (it == remap.end()) {
            std::int64_t poff = s.group_off[static_cast<std::size_t>(t.group) - 1];
            remap.emplace(t.group, next);
            rebuilt.push_back(poff);
            t.group = next;
            ++next;
        } else {
            t.group = it->second;
        }
    }
    s.group_off.swap(rebuilt);
}

bool fits_stack(std::int64_t addr, unsigned width) {
    return static_cast<__int128>(addr) >= STK_LO &&
           static_cast<__int128>(addr) + static_cast<__int128>(width) <= STK_HI;
}

void mark_dirty(State &s, std::int64_t addr, unsigned width) {
    for (Frame &f : s.frames) {
        for (unsigned i = 0; i < width; ++i) {
            std::int64_t a = addr + static_cast<std::int64_t>(i);
            if (a >= f.off && a < f.off + 8) {
                unsigned bit = static_cast<unsigned>(a - f.off);
                f.dirty |= static_cast<std::uint8_t>(1u << bit);
            }
        }
    }
}

// Ordinary (scalar / unknown-provenance) write: destroys any pointer
// coherence of the touched bytes and marks protected slots dirty.
void store_scalar(State &s, std::int64_t addr, unsigned width) {
    mark_dirty(s, addr, width);
    for (unsigned i = 0; i < width; ++i)
        s.mem[s.mem_index(addr + i)] = Tag{};
}

// Full eight-byte store of a known Stack(offset): eight coherent tagged bytes.
void store_alias(State &s, std::int64_t addr, std::int64_t poff) {
    mark_dirty(s, addr, 8);
    std::uint16_t g = static_cast<std::uint16_t>(s.group_off.size() + 1);
    s.group_off.push_back(poff);
    for (unsigned i = 0; i < 8; ++i)
        s.mem[s.mem_index(addr + i)] = Tag{g, static_cast<std::uint8_t>(i)};
}

// Exact 64-bit load/POP restores the alias only when all eight bytes still
// carry the same store identity at their original positions.
bool load_alias(const State &s, std::int64_t addr, std::int64_t &poff) {
    std::uint16_t g = s.mem[s.mem_index(addr)].group;
    if (g == 0) return false;
    for (unsigned i = 0; i < 8; ++i) {
        const Tag &t = s.mem[s.mem_index(addr + i)];
        if (t.group != g || t.pos != i) return false;
    }
    poff = s.group_off[static_cast<std::size_t>(g) - 1];
    return true;
}

// ---------------------------------------------------------------------------
// Decoded instruction (HDE result projected to the supported subset)
// ---------------------------------------------------------------------------

struct Instr {
    unsigned len = 0;
    std::uint8_t opcode = 0;
    std::uint8_t opcode2 = 0;
    bool p66 = false, p67 = false, plock = false, pseg = false;
    bool prep = false, rex2 = false;
    bool rex = false;
    std::uint8_t rex_w = 0, rex_r = 0, rex_x = 0, rex_b = 0;
    std::uint8_t mod = 3, reg = 0, rm = 0;
    bool sib = false;
    std::uint8_t sib_index = 4, sib_base = 0;
    std::int64_t disp = 0;
    std::uint8_t imm8 = 0;
    std::uint16_t imm16 = 0;
    std::uint32_t imm32 = 0;
};

class CodeImage {
public:
    CodeImage(const std::uint8_t *code, std::size_t len)
        : code_(code), len_(len), owner_(len, SIZE_MAX) {}

    // Returns the cached instruction at pc, or nullptr with err set when pc is
    // an interior target, HDE reports an error/truncation.  Spans of every
    // reached decode are recorded so later interior targets are conflicts.
    const Instr *at(std::size_t pc, Reason &err) {
        auto it = cache_.find(pc);
        if (it != cache_.end()) return &it->second;
        if (owner_[pc] != SIZE_MAX && owner_[pc] != pc) {
            err = Reason::Decode;
            return nullptr;
        }
        std::uint8_t buf[15] = {};
        std::size_t rem = len_ - pc;
        std::size_t copy = rem < 15 ? rem : 15;
        std::memcpy(buf, code_ + pc, copy);

        hde64s h{};
        unsigned hl = hde64_disasm(buf, &h);
        if (hl == 0 || (h.flags & F_ERROR) || h.len > rem) {
            err = Reason::Decode;
            return nullptr;
        }

        Instr in;
        in.len = h.len;
        in.opcode = h.opcode;
        in.opcode2 = h.opcode2;
        in.p66 = h.p_66 != 0;
        in.p67 = h.p_67 != 0;
        in.plock = h.p_lock != 0;
        in.pseg = h.p_seg != 0;
        in.prep = h.p_rep != 0;
        in.rex2 = (h.flags & F_PREFIX_REX2) != 0;
        in.rex = (h.flags & F_PREFIX_REX) != 0;
        in.rex_w = h.rex_w;
        in.rex_r = h.rex_r;
        in.rex_x = h.rex_x;
        in.rex_b = h.rex_b;
        in.mod = h.modrm_mod;
        in.reg = h.modrm_reg;
        in.rm = h.modrm_rm;
        in.sib = (h.flags & F_SIB) != 0;
        in.sib_index = h.sib_index;
        in.sib_base = h.sib_base;
        if (in.mod == 1) in.disp = static_cast<std::int64_t>(static_cast<std::int8_t>(h.disp.disp8));
        else if (in.mod == 2) in.disp = static_cast<std::int64_t>(static_cast<std::int32_t>(h.disp.disp32));
        in.imm8 = h.imm.imm8;
        in.imm16 = h.imm.imm16;
        in.imm32 = h.imm.imm32;

        auto [pos, inserted] = cache_.emplace(pc, in);
        (void)inserted;
        for (unsigned i = 0; i < h.len; ++i) {
            std::size_t q = pc + i;
            if (owner_[q] == SIZE_MAX) owner_[q] = pc;
        }
        return &pos->second;
    }

private:
    const std::uint8_t *code_;
    std::size_t len_;
    std::unordered_map<std::size_t, Instr> cache_;
    std::vector<std::size_t> owner_;
};

// ---------------------------------------------------------------------------
// One instruction's abstract effect
// ---------------------------------------------------------------------------

struct Action {
    enum Kind : std::uint8_t { Goto, Corrupt, Incomplete, RootSafe } kind = Goto;
    std::size_t pc = 0;            // Goto successor
    Reason reason = Reason::None;  // Incomplete
    std::size_t call_pc = 0;       // Corrupt: affected slot's call_pc
    int slot_off = 0;              // Corrupt: affected slot offset
};

void add_incomplete(std::vector<Action> &out, Reason r) {
    Action a;
    a.kind = Action::Incomplete;
    a.reason = r;
    out.push_back(a);
}

void add_corrupt(std::vector<Action> &out, Reason r, const Frame &f) {
    Action a;
    a.kind = Action::Corrupt;
    a.reason = r;
    a.call_pc = f.call_pc;
    a.slot_off = static_cast<int>(f.off);
    out.push_back(a);
}

// Validate the prefix contract.  REX is the normal register/width extension;
// 66 is accepted only as the 16-bit MOV operand-size prefix.
Reason prefix_problem(const Instr &in) {
    if (in.p67 || in.plock || in.pseg || in.prep || in.rex2)
        return Reason::Unsupported;
    if (in.p66) {
        bool mov16 = (!in.rex_w &&
                      (in.opcode == 0x89 || in.opcode == 0x8B ||
                       in.opcode == 0xC7 ||
                       (in.opcode >= 0xB8 && in.opcode <= 0xBF)));
        if (!mov16) return Reason::Unsupported;
    }
    return Reason::None;
}

// Resolve a memory operand's effective Stack offset.  Only GPR base + signed
// disp (or no displacement), with a no-index SIB and a real base, is supported.
bool resolve_addr(const Instr &in, const State &s, std::int64_t &addr, Reason &why) {
    std::int64_t base;
    if (!in.sib) {
        if (in.mod == 0 && in.rm == 5) {  // RIP-relative
            why = Reason::Unsupported;
            return false;
        }
        unsigned b = static_cast<unsigned>(in.rm) | (in.rex_b ? 8u : 0u);
        if (!s.is_stack(b)) {
            why = Reason::Unsupported;  // unknown base address
            return false;
        }
        base = s.reg_off[b];
    } else {
        if (in.sib_index != 4 || in.rex_x) {  // indexed (REX.X extends it)
            why = Reason::Unsupported;
            return false;
        }
        if (in.sib_base == 5 && in.mod == 0) {  // SIB no-base absolute
            why = Reason::Unsupported;
            return false;
        }
        unsigned b = static_cast<unsigned>(in.sib_base) | (in.rex_b ? 8u : 0u);
        if (!s.is_stack(b)) {
            why = Reason::Unsupported;
            return false;
        }
        base = s.reg_off[b];
    }
    addr = static_cast<std::int64_t>(static_cast<__int128>(base) + in.disp);
    return true;
}

void do_ret(State &s, const Instr &in, unsigned max_depth, std::vector<Action> &out) {
    (void)max_depth;
    if (!s.is_stack(REG_RSP)) {
        add_incomplete(out, Reason::Unsupported);  // RSP became Unknown
        return;
    }
    const Frame &top = s.frames.back();
    if (s.reg_off[REG_RSP] != top.off) {
        add_corrupt(out, Reason::StackPivot, top);  // precedence over dirty
        return;
    }
    if (top.dirty != 0) {
        add_corrupt(out, Reason::ReturnBytes, top);
        return;
    }
    std::uint64_t adj = (in.opcode == 0xC2) ? static_cast<std::uint64_t>(in.imm16) : 0;
    std::int64_t new_rsp = top.off + 8 + static_cast<std::int64_t>(adj);
    if (new_rsp < STK_LO || new_rsp > STK_HI) {
        add_incomplete(out, Reason::OutOfRange);
        return;
    }
    std::size_t ret_pc = top.ret_pc;
    bool root = (s.frames.size() == 1);
    s.frames.pop_back();
    s.set_stack(REG_RSP, new_rsp);
    if (root) {
        Action a;
        a.kind = Action::RootSafe;
        out.push_back(a);
    } else {
        Action a;
        a.kind = Action::Goto;
        a.pc = ret_pc;
        out.push_back(a);
    }
}

void do_call(State &s, const Instr &in, std::size_t pc, unsigned max_depth,
             std::vector<Action> &out) {
    if (!s.is_stack(REG_RSP)) {
        add_incomplete(out, Reason::Unsupported);
        return;
    }
    std::int64_t rsp = s.reg_off[REG_RSP];
    std::int64_t b = rsp - 8;  // checked-sized small offset arithmetic
    if (b < STK_LO || b + 8 > STK_HI) {
        add_incomplete(out, Reason::OutOfRange);  // slot outside synthetic stack
        return;
    }
    // Overlap with any older active protected slot is a StackPivot corruption;
    // report the topmost (most recent) overlapping frame.
    for (auto it = s.frames.rbegin(); it != s.frames.rend(); ++it) {
        const Frame &f = *it;
        if (b < f.off + 8 && b + 8 > f.off) {
            add_corrupt(out, Reason::StackPivot, f);
            return;
        }
    }
    std::size_t sub_calls = s.frames.size() - 1;  // root frame excluded
    if (sub_calls >= max_depth) {
        add_incomplete(out, Reason::Limit);
        return;
    }

    Frame nf;
    nf.off = b;
    nf.call_pc = pc;
    nf.ret_pc = pc + in.len;
    nf.dirty = 0;
    s.frames.push_back(nf);
    s.set_stack(REG_RSP, b);
    // Fresh return-address bytes are not a Stack alias: clear stale tags at the
    // reused slot range so no old coherence can be reconstructed.
    for (unsigned i = 0; i < 8; ++i)
        s.mem[s.mem_index(b + static_cast<std::int64_t>(i))] = Tag{};

    std::int64_t rel = static_cast<std::int64_t>(static_cast<std::int32_t>(in.imm32));
    std::size_t target = static_cast<std::size_t>(static_cast<std::int64_t>(pc + in.len) + rel);
    Action a;
    a.kind = Action::Goto;
    a.pc = target;  // image bounds are checked by the search loop
    out.push_back(a);
}

void do_leave(State &s, std::vector<Action> &out) {
    // RSP = RBP
    if (s.is_stack(REG_RBP)) s.set_stack(REG_RSP, s.reg_off[REG_RBP]);
    else s.set_unknown(REG_RSP);
    // then POP RBP with the normal memory rules
    if (!s.is_stack(REG_RSP)) {
        add_incomplete(out, Reason::Unsupported);
        return;
    }
    std::int64_t a = s.reg_off[REG_RSP];
    if (!fits_stack(a, 8)) {
        add_incomplete(out, Reason::OutOfRange);
        return;
    }
    std::int64_t poff = 0;
    bool coherent = load_alias(s, a, poff);
    s.set_stack(REG_RSP, a + 8);
    if (coherent) s.set_stack(REG_RBP, poff);
    else s.set_unknown(REG_RBP);
    Action g;
    g.kind = Action::Goto;
    g.pc = 0;  // replaced by caller with pc + len
    out.push_back(g);
}

void do_push(State &s, const Instr &in, std::vector<Action> &out) {
    unsigned src = static_cast<unsigned>(in.opcode - 0x50) | (in.rex_b ? 8u : 0u);
    bool src_stack = s.is_stack(src);
    std::int64_t src_off = src_stack ? s.reg_off[src] : 0;  // capture before RSP moves
    if (!s.is_stack(REG_RSP)) {
        add_incomplete(out, Reason::Unsupported);
        return;
    }
    std::int64_t b = s.reg_off[REG_RSP] - 8;
    if (!fits_stack(b, 8)) {
        add_incomplete(out, Reason::OutOfRange);
        return;
    }
    s.set_stack(REG_RSP, b);
    if (src_stack) store_alias(s, b, src_off);
    else store_scalar(s, b, 8);
    Action g;
    g.kind = Action::Goto;
    out.push_back(g);
}

void do_pop(State &s, const Instr &in, std::vector<Action> &out) {
    unsigned dst = static_cast<unsigned>(in.opcode - 0x58) | (in.rex_b ? 8u : 0u);
    if (dst == REG_RSP && !in.rex_b) {
        add_incomplete(out, Reason::Unsupported);  // POP RSP excluded
        return;
    }
    if (!s.is_stack(REG_RSP)) {
        add_incomplete(out, Reason::Unsupported);
        return;
    }
    std::int64_t a = s.reg_off[REG_RSP];
    if (!fits_stack(a, 8)) {
        add_incomplete(out, Reason::OutOfRange);
        return;
    }
    std::int64_t poff = 0;
    bool coherent = load_alias(s, a, poff);
    s.set_stack(REG_RSP, a + 8);
    if (coherent) s.set_stack(dst, poff);
    else s.set_unknown(dst);
    Action g;
    g.kind = Action::Goto;
    out.push_back(g);
}

void step(State &s, const Instr &in, std::size_t pc, unsigned max_depth,
          std::vector<Action> &out) {
    Reason pr = prefix_problem(in);
    if (pr != Reason::None) {
        add_incomplete(out, pr);
        return;
    }

    auto fallthrough = [&]() {
        Action a;
        a.kind = Action::Goto;
        a.pc = pc + in.len;
        out.push_back(a);
    };

    switch (in.opcode) {
        case 0x90:  // NOP (a REX prefix is a harmless operand extension here)
            fallthrough();
            return;

        case 0xC3:
        case 0xC2:
            do_ret(s, in, max_depth, out);
            // do_ret emits the RET successor/terminal itself; its Goto pc is the
            // saved continuation (already filled), nothing else to add.
            return;

        case 0xC9:
            do_leave(s, out);
            if (!out.empty() && out.back().kind == Action::Goto)
                out.back().pc = pc + in.len;
            return;

        case 0xE8:
            do_call(s, in, pc, max_depth, out);
            return;

        case 0xE9: {
            std::int64_t rel = static_cast<std::int64_t>(static_cast<std::int32_t>(in.imm32));
            Action a;
            a.kind = Action::Goto;
            a.pc = static_cast<std::size_t>(static_cast<std::int64_t>(pc + in.len) + rel);
            out.push_back(a);
            return;
        }

        case 0xEB: {
            std::int64_t rel = static_cast<std::int64_t>(static_cast<std::int8_t>(in.imm8));
            Action a;
            a.kind = Action::Goto;
            a.pc = static_cast<std::size_t>(static_cast<std::int64_t>(pc + in.len) + rel);
            out.push_back(a);
            return;
        }

        default:
            break;
    }

    if (in.opcode >= 0x70 && in.opcode <= 0x7F) {  // Jcc rel8
        std::int64_t rel = static_cast<std::int64_t>(static_cast<std::int8_t>(in.imm8));
        Action taken;
        taken.kind = Action::Goto;
        taken.pc = static_cast<std::size_t>(static_cast<std::int64_t>(pc + in.len) + rel);
        out.push_back(taken);
        fallthrough();
        return;
    }

    if (in.opcode == 0x0F && in.opcode2 >= 0x80 && in.opcode2 <= 0x8F) {  // Jcc rel32
        std::int64_t rel = static_cast<std::int64_t>(static_cast<std::int32_t>(in.imm32));
        Action taken;
        taken.kind = Action::Goto;
        taken.pc = static_cast<std::size_t>(static_cast<std::int64_t>(pc + in.len) + rel);
        out.push_back(taken);
        fallthrough();
        return;
    }

    if (in.opcode >= 0x50 && in.opcode <= 0x57) {
        do_push(s, in, out);
        if (!out.empty() && out.back().kind == Action::Goto)
            out.back().pc = pc + in.len;
        return;
    }

    if (in.opcode >= 0x58 && in.opcode <= 0x5F) {
        do_pop(s, in, out);
        if (!out.empty() && out.back().kind == Action::Goto)
            out.back().pc = pc + in.len;
        return;
    }

    if (in.opcode == 0x88) {  // MOV r/m8, r8
        unsigned src = static_cast<unsigned>(in.reg) | (in.rex_r ? 8u : 0u);
        (void)src;  // byte source value has no alias semantics
        if (in.mod == 3) {
            unsigned dst = static_cast<unsigned>(in.rm) | (in.rex_b ? 8u : 0u);
            s.set_unknown(dst);
        } else {
            std::int64_t addr;
            Reason why;
            if (!resolve_addr(in, s, addr, why)) { add_incomplete(out, why); return; }
            if (!fits_stack(addr, 1)) { add_incomplete(out, Reason::OutOfRange); return; }
            store_scalar(s, addr, 1);
        }
        fallthrough();
        return;
    }

    if (in.opcode == 0x8A) {  // MOV r8, r/m8
        unsigned dst = static_cast<unsigned>(in.reg) | (in.rex_r ? 8u : 0u);
        if (in.mod != 3) {
            std::int64_t addr;
            Reason why;
            if (!resolve_addr(in, s, addr, why)) { add_incomplete(out, why); return; }
            if (!fits_stack(addr, 1)) { add_incomplete(out, Reason::OutOfRange); return; }
        }
        s.set_unknown(dst);  // narrow load invalidates the full destination
        fallthrough();
        return;
    }

    if (in.opcode == 0x89 || in.opcode == 0x8B) {  // MOV r/m, r / MOV r, r/m
        unsigned width = in.rex_w ? 8u : (in.p66 ? 2u : 4u);
        unsigned reg_field = static_cast<unsigned>(in.reg) | (in.rex_r ? 8u : 0u);
        unsigned rm_field = static_cast<unsigned>(in.rm) | (in.rex_b ? 8u : 0u);
        bool store_dir = (in.opcode == 0x89);  // 89: destination is r/m
        unsigned dst = store_dir ? rm_field : reg_field;
        unsigned src = store_dir ? reg_field : rm_field;

        if (in.mod == 3) {
            if (width == 8 && s.is_stack(src)) s.set_stack(dst, s.reg_off[src]);
            else s.set_unknown(dst);
            fallthrough();
            return;
        }
        std::int64_t addr;
        Reason why;
        if (!resolve_addr(in, s, addr, why)) { add_incomplete(out, why); return; }
        if (!fits_stack(addr, width)) { add_incomplete(out, Reason::OutOfRange); return; }
        if (store_dir) {
            if (width == 8 && s.is_stack(src)) store_alias(s, addr, s.reg_off[src]);
            else store_scalar(s, addr, width);
        } else {
            std::int64_t poff = 0;
            if (width == 8 && load_alias(s, addr, poff)) s.set_stack(dst, poff);
            else s.set_unknown(dst);
        }
        fallthrough();
        return;
    }

    if (in.opcode == 0x8D) {  // LEA r64, memory
        if (!in.rex_w || in.mod == 3) {
            add_incomplete(out, Reason::Unsupported);
            return;
        }
        std::int64_t addr;
        Reason why;
        if (!resolve_addr(in, s, addr, why)) { add_incomplete(out, why); return; }
        unsigned dst = static_cast<unsigned>(in.reg) | (in.rex_r ? 8u : 0u);
        s.set_stack(dst, addr);  // computed effective address is Stack(addr)
        fallthrough();
        return;
    }

    if (in.opcode == 0xC6) {  // MOV r/m8, imm8  (/0)
        if (in.reg != 0) { add_incomplete(out, Reason::Unsupported); return; }
        if (in.mod == 3) {
            unsigned dst = static_cast<unsigned>(in.rm) | (in.rex_b ? 8u : 0u);
            s.set_unknown(dst);
        } else {
            std::int64_t addr;
            Reason why;
            if (!resolve_addr(in, s, addr, why)) { add_incomplete(out, why); return; }
            if (!fits_stack(addr, 1)) { add_incomplete(out, Reason::OutOfRange); return; }
            store_scalar(s, addr, 1);  // immediate constant is not a Stack alias
        }
        fallthrough();
        return;
    }

    if (in.opcode == 0xC7) {  // MOV r/m, imm  (/0)
        if (in.reg != 0) { add_incomplete(out, Reason::Unsupported); return; }
        unsigned width = in.rex_w ? 8u : (in.p66 ? 2u : 4u);
        if (in.mod == 3) {
            unsigned dst = static_cast<unsigned>(in.rm) | (in.rex_b ? 8u : 0u);
            s.set_unknown(dst);
        } else {
            std::int64_t addr;
            Reason why;
            if (!resolve_addr(in, s, addr, why)) { add_incomplete(out, why); return; }
            if (!fits_stack(addr, width)) { add_incomplete(out, Reason::OutOfRange); return; }
            store_scalar(s, addr, width);
        }
        fallthrough();
        return;
    }

    if (in.opcode >= 0xB8 && in.opcode <= 0xBF) {  // MOV r, imm
        unsigned dst = static_cast<unsigned>(in.opcode - 0xB8) | (in.rex_b ? 8u : 0u);
        s.set_unknown(dst);  // numeric constant is never a Stack alias
        fallthrough();
        return;
    }

    if (in.opcode == 0x81 || in.opcode == 0x83) {  // ADD/SUB r64, imm (/0 /5, mod=3, REX.W)
        if (in.mod != 3 || !in.rex_w || (in.reg != 0 && in.reg != 5)) {
            add_incomplete(out, Reason::Unsupported);
            return;
        }
        unsigned dst = static_cast<unsigned>(in.rm) | (in.rex_b ? 8u : 0u);
        std::int64_t delta = (in.opcode == 0x83)
            ? static_cast<std::int64_t>(static_cast<std::int8_t>(in.imm8))
            : static_cast<std::int64_t>(static_cast<std::int32_t>(in.imm32));
        if (s.is_stack(dst)) {
            std::int64_t r = 0;
            bool overflow = (in.reg == 0)
                ? __builtin_add_overflow(s.reg_off[dst], delta, &r)
                : __builtin_sub_overflow(s.reg_off[dst], delta, &r);
            if (overflow) { add_incomplete(out, Reason::OutOfRange); return; }
            s.set_stack(dst, r);
        }  // Unknown stays Unknown
        fallthrough();
        return;
    }

    add_incomplete(out, Reason::Unsupported);
}

// ---------------------------------------------------------------------------
// Search
// ---------------------------------------------------------------------------

struct Node {
    State st;
    std::vector<std::size_t> wit;  // instruction starts through st.pc
};

struct NodeCmp {
    bool operator()(const Node &a, const Node &b) const {
        if (a.wit.size() != b.wit.size()) return a.wit.size() > b.wit.size();
        return a.wit > b.wit;  // priority_queue is a max-heap: greater key = lower priority
    }
};

Report run_search(const std::uint8_t *code, std::size_t length, std::size_t entry,
                   const Options &opt) {
    CodeImage image(code, length);

    State root;
    root.pc = entry;
    root.set_stack(REG_RSP, 0);
    root.frames.push_back(Frame{0, length, length, 0});
    canonicalize(root);

    std::priority_queue<Node, std::vector<Node>, NodeCmp> pq;
    std::unordered_set<State, StateHash> visited;
    visited.reserve(opt.max_states < 4096 ? opt.max_states * 2 : 8192);
    visited.insert(root);
    pq.push(Node{root, std::vector<std::size_t>{entry}});

    std::size_t processed = 0;
    bool has_incomplete = false;
    Reason inc_reason = Reason::None;
    std::vector<std::size_t> inc_wit;

    auto note_incomplete = [&](Reason r, const std::vector<std::size_t> &w) {
        if (!has_incomplete) {  // pop order is witness order: first is earliest
            has_incomplete = true;
            inc_reason = r;
            inc_wit = w;
        }
    };

    while (!pq.empty()) {
        if (processed >= opt.max_states) {
            if (has_incomplete) {
                Report r;
                r.status = Status::Incomplete;
                r.reason = inc_reason;
                r.witness = inc_wit;
                r.states = processed;
                return r;
            }
            Report r;
            r.status = Status::Incomplete;
            r.reason = Reason::Limit;
            r.witness = pq.top().wit;
            r.states = processed;
            return r;
        }

        Node cur = pq.top();
        pq.pop();
        ++processed;

        Reason derr = Reason::None;
        const Instr *in = image.at(cur.st.pc, derr);
        if (in == nullptr) {
            note_incomplete(derr, cur.wit);
            continue;
        }

        std::vector<Action> actions;
        step(cur.st, *in, cur.st.pc, opt.max_depth, actions);

        for (const Action &a : actions) {
            switch (a.kind) {
                case Action::Corrupt: {
                    Report r;
                    r.status = Status::Corrupt;
                    r.reason = a.reason;
                    r.fault_pc = cur.st.pc;
                    r.call_pc = a.call_pc;
                    r.slot_offset = a.slot_off;
                    r.witness = cur.wit;
                    r.states = processed;
                    return r;  // first corruption in (length, lex) order is optimal
                }
                case Action::Incomplete:
                    note_incomplete(a.reason, cur.wit);
                    break;
                case Action::RootSafe:
                    // This root RET ended its path intact; other paths continue.
                    break;
                case Action::Goto: {
                    if (a.pc >= length) {
                        note_incomplete(Reason::Decode, cur.wit);
                        break;
                    }
                    State child = cur.st;
                    child.pc = a.pc;
                    canonicalize(child);
                    if (visited.insert(child).second) {
                        std::vector<std::size_t> w = cur.wit;
                        w.push_back(a.pc);
                        pq.push(Node{std::move(child), std::move(w)});
                    }
                    break;
                }
            }
        }
    }

    if (has_incomplete) {
        Report r;
        r.status = Status::Incomplete;
        r.reason = inc_reason;
        r.witness = inc_wit;
        r.states = processed;
        return r;
    }

    Report r;
    r.status = Status::Safe;
    r.reason = Reason::None;
    r.states = processed;
    return r;
}

}  // namespace

Report analyze(const std::uint8_t *code, std::size_t length, std::size_t entry,
               Options options) {
    Report invalid;  // Status::Invalid / Reason::None / states 0 / empty witness
    if (code == nullptr) return invalid;
    if (length == 0 || length > 4096) return invalid;
    if (entry >= length) return invalid;
    if (options.max_states < 1 || options.max_states > 1000000) return invalid;
    if (options.max_depth < 1 || options.max_depth > 8) return invalid;
    return run_search(code, length, entry, options);
}

}  // namespace stackaudit

/*
pivot_engine.c

Finite symbolic path exploration.  Every byte offset is an independent entry;
each decoded instruction comes from distorm_decompose (no text matching and no
second decoder).  Direct JMP follows its target only, Jcc forks taken then
fallthrough without solving flags, a near RET ends a path as a return, and
CALL/indirect/system/unsupported instructions end paths as unresolved.
*/

#include <stdlib.h>
#include <string.h>
#include <limits.h>

#include "distorm.h"
#include "mnemonics.h"

#include "pivot_internal.h"

/* RET evidence collected while processing a near RET. */
typedef struct {
    uint16_t imm16;
    uint8_t before_base, after_base, after_valid;
    int64_t before_off, after_off;
    POrigin target[8];
} RetInfo;

typedef struct {
    const uint8_t *code;
    size_t code_len;
    uint64_t vbase;
    pivot_limits limits;
    Arena arena;

    pivot_path *paths;
    size_t path_count;
    size_t path_cap;

    uint32_t entry;
    uint32_t states_used;
    int oom;
} Engine;

/* ---- Prefix gate ------------------------------------------------------- */

static int prefixes_supported(const uint8_t *code, const _DInst *di)
{
    unsigned i = 0;
    int saw66 = 0, saw_rex = 0;
    while (i < di->size) {
        uint8_t b = code[i];
        int is_rex = (b & 0xF0u) == 0x40u;
        int is_legacy = (b == 0x66u || b == 0x67u || b == 0xF0u ||
                         b == 0xF2u || b == 0xF3u || b == 0x2Eu ||
                         b == 0x36u || b == 0x3Eu || b == 0x26u ||
                         b == 0x64u || b == 0x65u);
        if (!is_rex && !is_legacy) break;
        if (b == 0x66u) {
            if (saw66 || saw_rex) return 0;
            saw66 = 1;
        } else if (is_rex) {
            if (saw_rex) return 0;
            saw_rex = 1;
        } else {
            /* 0x67, LOCK/REP, segment overrides are outside the model. */
            return 0;
        }
        i++;
    }
    /* A redundant 66 (e.g. before REX.W) is not an accepted combination. */
    if (di->unusedPrefixesMask != 0) return 0;
    return 1;
}

/* ---- Register index mapping -------------------------------------------- */

static int map_register(uint8_t idx, uint8_t *reg64)
{
    if (idx < 16) { *reg64 = idx; return 1; }
    if (idx < 32) { *reg64 = (uint8_t)(idx - 16); return 1; }
    if (idx < 48) { *reg64 = (uint8_t)(idx - 32); return 1; }
    if (idx >= 52 && idx <= 55) return 0; /* AH/CH/DH/BH unsupported. */
    if (idx < 56) { *reg64 = (uint8_t)(idx - 48); return 1; } /* AL..BL. */
    if (idx < 64) { *reg64 = (uint8_t)(idx - 48); return 1; } /* R8B..R15B. */
    if (idx < 68) { *reg64 = (uint8_t)(idx - 60); return 1; } /* SPL..DIL. */
    return 0;
}

static uint64_t width_mask(unsigned bits)
{
    if (bits >= 64) return UINT64_MAX;
    return ((uint64_t)1 << bits) - 1u;
}

/* diStorm sign-extends every immediate to 64 bits; re-sign from its width. */
static int64_t imm_signed(const _DInst *di, unsigned bits)
{
    uint64_t v = di->imm.qword & width_mask(bits);
    if (bits < 64 && (v & ((uint64_t)1 << (bits - 1u))))
        v |= ~width_mask(bits);
    return (int64_t)v;
}

/* Resolve a memory operand to its effective address value.
 * Returns 0 on success, -1 for an unsupported addressing form,
 * -2 on checked affine overflow. */
static int resolve_address(Engine *e, const _DInst *di, int op_idx,
                           const PathState *st, PValue *eff)
{
    const _Operand *op = &di->ops[op_idx];
    uint8_t base_reg;
    int64_t disp = (int64_t)di->disp;

    if (di->flags & FLAG_RIP_RELATIVE) return -1;

    if (op->type == O_SMEM) {
        if (!map_register(op->index, &base_reg)) return -1;
    } else {
        /* O_MEM always carries a SIB index/scale or no base; O_DISP is an
         * absolute displacement and RIP-relative was rejected above.  A
         * no-index SIB ([RSP]/[R12]) is reported by diStorm as O_SMEM. */
        return -1;
    }

    const PValue *base = &st->regs[base_reg];
    if (base->kind == V_PTR) {
        int64_t off;
        if (checked_add_i64(base->u.p.off, disp, &off)) return -2;
        *eff = value_pointer(base->u.p.base, off);
    } else if (base->kind == V_CONST) {
        int64_t off;
        if (checked_add_i64((int64_t)base->u.c, disp, &off)) return -2;
        *eff = value_constant((uint64_t)off);
    } else {
        *eff = value_opaque();
    }
    (void)e;
    return 0;
}

/* Require an affine A/S pointer for a dereference; output base and offset. */
static int as_deref_address(const PValue *eff, uint8_t *base, int64_t *off)
{
    if (eff->kind != V_PTR) return -1;
    *base = eff->u.p.base;
    *off = eff->u.p.off;
    return 0;
}

/* ---- Evidence conversion ----------------------------------------------- */

static void convert_origin(Engine *e, const POrigin *src, pivot_byte_origin *dst)
{
    memset(dst, 0, sizeof(*dst));
    switch (src->kind) {
    case PO_INPUT:  dst->type = PIVOT_ORIGIN_INPUT_A; dst->region_offset = src->idx; break;
    case PO_STACK:  dst->type = PIVOT_ORIGIN_STACK_S; dst->region_offset = src->idx; break;
    case PO_REG:
        dst->type = PIVOT_ORIGIN_REGISTER;
        dst->register_index = src->reg;
        dst->register_byte = src->lane;
        break;
    case PO_CONST:  dst->type = PIVOT_ORIGIN_CONSTANT; dst->constant_value = src->cval; break;
    case PO_PTR:
        dst->type = PIVOT_ORIGIN_POINTER;
        dst->pointer_base = src->pbase;
        dst->pointer_offset = src->poff;
        break;
    default:       dst->type = PIVOT_ORIGIN_OPAQUE; break;
    }

    unsigned depth = 0;
    for (const PHist *h = src->hist; h != NULL; h = h->parent) depth++;
    if (depth != 0) {
        uint32_t *w = (uint32_t *)arena_alloc(&e->arena, depth * sizeof(uint32_t));
        if (w != NULL) {
            /* Chain is newest-first; report oldest write first. */
            for (unsigned i = depth; i > 0; i--) {
                const PHist *h = src->hist;
                for (unsigned k = 0; k < i - 1; k++) h = h->parent;
                w[depth - i] = h->instruction_offset;
            }
            dst->writers = w;
            dst->writer_count = (uint16_t)depth;
        }
    }
}

static void record_terminal(Engine *e, const PathState *st, uint8_t reason,
                            uint32_t stop_offset, const RetInfo *ret)
{
    if (e->path_count == e->path_cap) {
        size_t cap = e->path_cap == 0 ? 32 : e->path_cap * 2;
        pivot_path *grown = (pivot_path *)realloc(e->paths, cap * sizeof(pivot_path));
        if (grown == NULL) { e->oom = 1; return; }
        e->paths = grown;
        e->path_cap = cap;
    }

    pivot_path *p = &e->paths[e->path_count++];
    memset(p, 0, sizeof(*p));
    p->entry_offset = e->entry;
    p->stop_offset = stop_offset;
    p->stop_reason = reason;
    p->instruction_count = (uint16_t)st->trace_len;
    p->states_used = e->states_used;
    p->states_remaining = e->limits.max_states - e->states_used;
    p->instructions_remaining = e->limits.max_instructions - (uint32_t)st->inst_count;

    if (st->trace_len != 0) {
        uint32_t *tr = (uint32_t *)arena_alloc(&e->arena,
                                               st->trace_len * sizeof(uint32_t));
        if (tr != NULL) {
            memcpy(tr, st->trace, st->trace_len * sizeof(uint32_t));
            p->instruction_offsets = tr;
        }
    }
    if (st->branch_len != 0) {
        pivot_branch *br = (pivot_branch *)arena_alloc(
            &e->arena, st->branch_len * sizeof(pivot_branch));
        if (br != NULL) {
            for (int i = 0; i < st->branch_len; i++) {
                br[i].instruction_offset = st->branches[i].offset;
                br[i].choice = st->branches[i].choice;
            }
            p->branches = br;
            p->branch_count = (uint16_t)st->branch_len;
        }
    }

    if (ret != NULL) {
        p->is_return = 1;
        p->ret_offset = stop_offset;
        p->ret_imm16 = ret->imm16;
        p->pivot_kind = ret->before_base == PIVOT_BASE_A ?
                        PIVOT_PIVOT_A : PIVOT_PIVOT_S;
        p->rsp_before_base = ret->before_base;
        p->rsp_before_offset = ret->before_off;
        p->rsp_after_base = ret->after_base;
        p->rsp_after_offset = ret->after_off;
        p->rsp_after_valid = ret->after_valid;
        for (int i = 0; i < 8; i++)
            convert_origin(e, &ret->target[i], &p->target[i]);
        p->target_classification = classify_target(ret->target);
    }
}

/* ---- Decoding ---------------------------------------------------------- */

static int decode_one(Engine *e, uint32_t pc, _DInst *di)
{
    _CodeInfo ci;
    memset(&ci, 0, sizeof(ci));
    ci.code = e->code + pc;
    ci.codeLen = (int)(e->code_len - pc);
    ci.codeOffset = e->vbase + pc;
    ci.dt = Decode64Bits;
    unsigned used = 0;
    _DecodeResult r = distorm_decompose(&ci, di, 1, &used);
    /* MEMORYERR just means the single result slot filled with bytes left. */
    if ((r != DECRES_SUCCESS && r != DECRES_MEMORYERR) || used != 1)
        return 0;
    if (di->flags == FLAG_NOT_DECODABLE) return 0;
    return 1;
}

/* Ordinary Jcc mnemonics only; LOOP/JRCXZ stay unsupported. */
static int is_ordinary_jcc(uint16_t opcode)
{
    switch (opcode) {
    case I_JO: case I_JNO: case I_JB: case I_JAE: case I_JZ: case I_JNZ:
    case I_JBE: case I_JA: case I_JS: case I_JNS: case I_JP: case I_JNP:
    case I_JL: case I_JGE: case I_JLE: case I_JG:
        return 1;
    default:
        return 0;
    }
}

/* ---- Instruction semantics --------------------------------------------- */

static void dfs(Engine *e, PathState *st, uint32_t pc);

/* Create one successor state, honoring the per-entry state budget. */
static void spawn(Engine *e, const PathState *st, uint32_t pc,
                  uint32_t branch_pc, uint8_t choice)
{
    if (e->states_used >= e->limits.max_states) {
        /* The unexpanded edge still produces an explicit terminal using a
         * copy of the parent's registers and memory versions. */
        PathState snapshot;
        state_copy(&e->arena, &snapshot, st);
        if (choice != 0) {
            snapshot.branches[snapshot.branch_len].offset = branch_pc;
            snapshot.branches[snapshot.branch_len].choice = choice;
            snapshot.branch_len++;
        }
        record_terminal(e, &snapshot, PIVOT_STOP_LIMIT_STATES, pc, NULL);
        state_release(&snapshot);
        return;
    }
    PathState *child = (PathState *)malloc(sizeof(PathState));
    if (child == NULL) { e->oom = 1; return; }
    state_copy(&e->arena, child, st);
    e->states_used++;
    if (choice != 0) {
        child->branches[child->branch_len].offset = branch_pc;
        child->branches[child->branch_len].choice = choice;
        child->branch_len++;
    }
    dfs(e, child, pc);
    state_release(child);
    free(child);
}

static int checked_ptr_add(int64_t a, int64_t b, int64_t *out)
{
    return checked_add_i64(a, b, out);
}

static void do_ret(Engine *e, PathState *st, const _DInst *di, uint32_t pc)
{
    RetInfo ri;
    memset(&ri, 0, sizeof(ri));
    ri.imm16 = di->opsNo != 0 ? di->imm.word : 0;

    const PValue *rsp = &st->regs[PIVOT_RSP];
    if (rsp->kind != V_PTR) {
        record_terminal(e, st, PIVOT_STOP_BAD_ADDRESS, pc, NULL);
        return;
    }
    PValue loaded;
    if (mem_load(&e->arena, st, rsp->u.p.base, rsp->u.p.off, 64, &loaded) != 0) {
        record_terminal(e, st, PIVOT_STOP_BAD_ADDRESS, pc, NULL);
        return;
    }

    ri.before_base = rsp->u.p.base;
    ri.before_off = rsp->u.p.off;
    for (int i = 0; i < 8; i++)
        value_lane(&loaded, (unsigned)i, &ri.target[i]);

    int64_t after = rsp->u.p.off;
    int bad = checked_ptr_add(after, 8, &after);
    bad |= checked_ptr_add(after, (int64_t)ri.imm16, &after);
    ri.after_base = rsp->u.p.base;
    ri.after_off = after;
    ri.after_valid = (uint8_t)(bad == 0);

    record_terminal(e, st, PIVOT_STOP_RET, pc, &ri);
}

static int do_push(Engine *e, PathState *st, const _DInst *di, uint32_t pc)
{
    uint8_t src_reg;
    if (di->ops[0].type != O_REG || di->ops[0].size != 64 ||
        !map_register(di->ops[0].index, &src_reg)) {
        record_terminal(e, st, PIVOT_STOP_UNSUPPORTED, pc, NULL);
        return 1;
    }
    const PValue *rsp = &st->regs[PIVOT_RSP];
    if (rsp->kind != V_PTR) {
        record_terminal(e, st, PIVOT_STOP_BAD_ADDRESS, pc, NULL);
        return 1;
    }
    int64_t new_off;
    if (checked_ptr_add(rsp->u.p.off, -8, &new_off)) {
        record_terminal(e, st, PIVOT_STOP_OFFSET_OVERFLOW, pc, NULL);
        return 1;
    }
    if (!region_in_bounds(new_off, 8)) {
        record_terminal(e, st, PIVOT_STOP_BAD_ADDRESS, pc, NULL);
        return 1;
    }
    /* PUSH reads its source before changing RSP. */
    PValue src = st->regs[src_reg];
    if (mem_store(&e->arena, st, pc, rsp->u.p.base, new_off, 64, &src) != 0) {
        record_terminal(e, st, PIVOT_STOP_BAD_ADDRESS, pc, NULL);
        return 1;
    }
    st->regs[PIVOT_RSP] = value_pointer(rsp->u.p.base, new_off);
    return 0;
}

static int do_pop(Engine *e, PathState *st, uint8_t dst_reg, uint32_t pc)
{
    const PValue *rsp = &st->regs[PIVOT_RSP];
    if (rsp->kind != V_PTR) {
        record_terminal(e, st, PIVOT_STOP_BAD_ADDRESS, pc, NULL);
        return 1;
    }
    PValue loaded;
    if (mem_load(&e->arena, st, rsp->u.p.base, rsp->u.p.off, 64, &loaded) != 0) {
        record_terminal(e, st, PIVOT_STOP_BAD_ADDRESS, pc, NULL);
        return 1;
    }
    int64_t new_off;
    if (checked_ptr_add(rsp->u.p.off, 8, &new_off)) {
        record_terminal(e, st, PIVOT_STOP_OFFSET_OVERFLOW, pc, NULL);
        return 1;
    }
    /* Read at old RSP, advance, then write the destination (POP RSP included). */
    st->regs[PIVOT_RSP] = value_pointer(rsp->u.p.base, new_off);
    reg_write(&e->arena, st, dst_reg, 64, &loaded);
    return 0;
}

static int do_leave(Engine *e, PathState *st, uint32_t pc)
{
    /* LEAVE: RSP = RBP, then POP RBP. */
    st->regs[PIVOT_RSP] = st->regs[PIVOT_RBP];
    return do_pop(e, st, PIVOT_RBP, pc);
}

static int do_mov(Engine *e, PathState *st, const _DInst *di, uint32_t pc)
{
    const _Operand *d = &di->ops[0];
    const _Operand *s = &di->ops[1];

    if (d->type == O_REG) {
        uint8_t dst;
        if (!map_register(d->index, &dst)) {
            record_terminal(e, st, PIVOT_STOP_UNSUPPORTED, pc, NULL);
            return 1;
        }
        if (s->type == O_REG) {
            uint8_t src;
            if (!map_register(s->index, &src)) {
                record_terminal(e, st, PIVOT_STOP_UNSUPPORTED, pc, NULL);
                return 1;
            }
            reg_write(&e->arena, st, dst, d->size, &st->regs[src]);
        } else if (s->type == O_IMM) {
            PValue v = value_constant(di->imm.qword & width_mask(d->size));
            reg_write(&e->arena, st, dst, d->size, &v);
        } else if (s->type == O_SMEM || s->type == O_MEM) {
            PValue eff;
            int rr = resolve_address(e, di, 1, st, &eff);
            if (rr == -1) { record_terminal(e, st, PIVOT_STOP_UNSUPPORTED, pc, NULL); return 1; }
            if (rr == -2) { record_terminal(e, st, PIVOT_STOP_OFFSET_OVERFLOW, pc, NULL); return 1; }
            uint8_t base; int64_t off;
            if (as_deref_address(&eff, &base, &off) != 0) {
                record_terminal(e, st, PIVOT_STOP_BAD_ADDRESS, pc, NULL);
                return 1;
            }
            PValue v;
            if (mem_load(&e->arena, st, base, off, d->size, &v) != 0) {
                record_terminal(e, st, PIVOT_STOP_BAD_ADDRESS, pc, NULL);
                return 1;
            }
            reg_write(&e->arena, st, dst, d->size, &v);
        } else {
            record_terminal(e, st, PIVOT_STOP_UNSUPPORTED, pc, NULL);
            return 1;
        }
    } else if (d->type == O_SMEM || d->type == O_MEM) {
        PValue eff;
        int rr = resolve_address(e, di, 0, st, &eff);
        if (rr == -1) { record_terminal(e, st, PIVOT_STOP_UNSUPPORTED, pc, NULL); return 1; }
        if (rr == -2) { record_terminal(e, st, PIVOT_STOP_OFFSET_OVERFLOW, pc, NULL); return 1; }
        uint8_t base; int64_t off;
        if (as_deref_address(&eff, &base, &off) != 0) {
            record_terminal(e, st, PIVOT_STOP_BAD_ADDRESS, pc, NULL);
            return 1;
        }
        PValue v;
        if (s->type == O_REG) {
            uint8_t src;
            if (!map_register(s->index, &src)) {
                record_terminal(e, st, PIVOT_STOP_UNSUPPORTED, pc, NULL);
                return 1;
            }
            v = st->regs[src];
        } else if (s->type == O_IMM) {
            v = value_constant(di->imm.qword & width_mask(d->size));
        } else {
            record_terminal(e, st, PIVOT_STOP_UNSUPPORTED, pc, NULL);
            return 1;
        }
        if (mem_store(&e->arena, st, pc, base, off, d->size, &v) != 0) {
            record_terminal(e, st, PIVOT_STOP_BAD_ADDRESS, pc, NULL);
            return 1;
        }
    } else {
        record_terminal(e, st, PIVOT_STOP_UNSUPPORTED, pc, NULL);
        return 1;
    }
    return 0;
}

static int do_lea(Engine *e, PathState *st, const _DInst *di, uint32_t pc)
{
    const _Operand *d = &di->ops[0];
    if (d->type != O_REG || d->size != 64) {
        record_terminal(e, st, PIVOT_STOP_UNSUPPORTED, pc, NULL);
        return 1;
    }
    uint8_t dst;
    if (!map_register(d->index, &dst)) {
        record_terminal(e, st, PIVOT_STOP_UNSUPPORTED, pc, NULL);
        return 1;
    }
    PValue eff;
    int rr = resolve_address(e, di, 1, st, &eff);
    if (rr == -1) { record_terminal(e, st, PIVOT_STOP_UNSUPPORTED, pc, NULL); return 1; }
    if (rr == -2) { record_terminal(e, st, PIVOT_STOP_OFFSET_OVERFLOW, pc, NULL); return 1; }
    reg_write(&e->arena, st, dst, 64, &eff);
    return 0;
}

static int do_xchg(Engine *e, PathState *st, const _DInst *di, uint32_t pc)
{
    if (di->ops[0].type != O_REG || di->ops[1].type != O_REG ||
        di->ops[0].size != 64 || di->ops[1].size != 64) {
        record_terminal(e, st, PIVOT_STOP_UNSUPPORTED, pc, NULL);
        return 1;
    }
    uint8_t a, b;
    if (!map_register(di->ops[0].index, &a) ||
        !map_register(di->ops[1].index, &b)) {
        record_terminal(e, st, PIVOT_STOP_UNSUPPORTED, pc, NULL);
        return 1;
    }
    PValue tmp = st->regs[a];
    st->regs[a] = st->regs[b];
    st->regs[b] = tmp;
    return 0;
}

static int do_addsub(Engine *e, PathState *st, const _DInst *di,
                     uint32_t pc, int subtract)
{
    const _Operand *d = &di->ops[0];
    const _Operand *s = &di->ops[1];
    if (d->type != O_REG || d->size != 64 || s->type != O_IMM) {
        record_terminal(e, st, PIVOT_STOP_UNSUPPORTED, pc, NULL);
        return 1;
    }
    uint8_t dst;
    if (!map_register(d->index, &dst)) {
        record_terminal(e, st, PIVOT_STOP_UNSUPPORTED, pc, NULL);
        return 1;
    }
    int64_t imm = imm_signed(di, s->size);
    if (subtract) imm = -imm;

    const PValue *v = &st->regs[dst];
    if (v->kind == V_CONST) {
        PValue r = value_constant((uint64_t)((int64_t)v->u.c + imm));
        reg_write(&e->arena, st, dst, 64, &r);
    } else if (v->kind == V_PTR) {
        int64_t off;
        if (checked_ptr_add(v->u.p.off, imm, &off)) {
            record_terminal(e, st, PIVOT_STOP_OFFSET_OVERFLOW, pc, NULL);
            return 1;
        }
        PValue r = value_pointer(v->u.p.base, off);
        reg_write(&e->arena, st, dst, 64, &r);
    } else {
        /* Opaque/byte-vector inputs stay opaque; no provenance is invented. */
        PValue r = value_opaque();
        reg_write(&e->arena, st, dst, 64, &r);
    }
    return 0;
}

/*
 * Follow one control edge.  When the path already executed its full
 * instruction budget the edge cannot expand another state, so an explicit
 * instruction-limit terminal is emitted instead (two such terminals cover
 * both Jcc edges).  Otherwise a normal successor state is spawned.
 */
static void advance(Engine *e, const PathState *st, uint32_t pc,
                    uint32_t branch_pc, uint8_t choice)
{
    if ((uint32_t)st->inst_count >= e->limits.max_instructions) {
        PathState snap;
        state_copy(&e->arena, &snap, st);
        if (choice != 0) {
            snap.branches[snap.branch_len].offset = branch_pc;
            snap.branches[snap.branch_len].choice = choice;
            snap.branch_len++;
        }
        record_terminal(e, &snap, PIVOT_STOP_LIMIT_INSTRUCTIONS, pc, NULL);
        state_release(&snap);
        return;
    }
    spawn(e, st, pc, branch_pc, choice);
}

static int branch_target_offset(Engine *e, const _DInst *di, uint32_t *off)
{
    uint64_t target = INSTRUCTION_GET_TARGET(di);
    if (target < e->vbase || target >= e->vbase + e->code_len) return -1;
    *off = (uint32_t)(target - e->vbase);
    return 0;
}

static void dfs(Engine *e, PathState *st, uint32_t pc)
{
    if (pc >= e->code_len) {
        record_terminal(e, st, PIVOT_STOP_OUT_OF_BOUNDS, pc, NULL);
        return;
    }

    _DInst di;
    if (!decode_one(e, pc, &di)) {
        record_terminal(e, st, PIVOT_STOP_UNDECODABLE, pc, NULL);
        return;
    }
    if (FLAG_GET_PRIVILEGED(di.flags) || !prefixes_supported(e->code + pc, &di)) {
        record_terminal(e, st,
                        FLAG_GET_PRIVILEGED(di.flags) ?
                            PIVOT_STOP_UNRESOLVED_SYSTEM :
                            PIVOT_STOP_UNSUPPORTED,
                        pc, NULL);
        return;
    }

    /*
     * The per-path budget is enforced when an edge expands a state (see
     * advance): a root state always starts at zero executed instructions,
     * and a RET that itself becomes the cap-th instruction completes below.
     */

    st->trace[st->trace_len++] = pc;
    st->inst_count++;

    unsigned fc = META_GET_FC(di.meta);

    if (di.opcode == I_RET && fc == FC_RET) {
        do_ret(e, st, &di, pc);
        return;
    }
    if (fc == FC_CALL) {
        record_terminal(e, st, PIVOT_STOP_UNRESOLVED_CALL, pc, NULL);
        return;
    }
    if (fc == FC_SYS || fc == FC_INT || fc == FC_HLT ||
        di.opcode == I_RETF || di.opcode == I_JMP_FAR ||
        di.opcode == I_CALL_FAR ||
        /* diStorm leaves INT/INT1/INT3/INTO/UD2 without a flow-control tag. */
        di.opcode == I_INT || di.opcode == I_INT1 ||
        di.opcode == I_INT3 || di.opcode == I_INTO ||
        di.opcode == I_UD2) {
        record_terminal(e, st, PIVOT_STOP_UNRESOLVED_SYSTEM, pc, NULL);
        return;
    }
    if (fc == FC_CMOV) {
        record_terminal(e, st, PIVOT_STOP_UNSUPPORTED, pc, NULL);
        return;
    }
    if (fc == FC_UNC_BRANCH) {
        if (di.opcode != I_JMP || di.ops[0].type != O_PC) {
            record_terminal(e, st, PIVOT_STOP_UNRESOLVED_INDIRECT, pc, NULL);
            return;
        }
        uint32_t target;
        if (branch_target_offset(e, &di, &target) != 0) {
            record_terminal(e, st, PIVOT_STOP_EXTERNAL_TARGET, pc, NULL);
            return;
        }
        advance(e, st, target, 0, 0);
        return;
    }
    if (fc == FC_CND_BRANCH) {
        if (!is_ordinary_jcc(di.opcode) || di.ops[0].type != O_PC) {
            record_terminal(e, st, PIVOT_STOP_UNSUPPORTED, pc, NULL);
            return;
        }
        uint32_t target;
        if (branch_target_offset(e, &di, &target) != 0) {
            /* Taken edge leaves the span: record it as an external terminal
             * (it expands no new state), then explore the in-buffer
             * fallthrough.  Terminals never consume the state budget. */
            PathState snap;
            state_copy(&e->arena, &snap, st);
            snap.branches[snap.branch_len].offset = pc;
            snap.branches[snap.branch_len].choice = PIVOT_CHOICE_TAKEN;
            snap.branch_len++;
            record_terminal(e, &snap, PIVOT_STOP_EXTERNAL_TARGET, pc, NULL);
            state_release(&snap);
            advance(e, st, pc + di.size, pc, PIVOT_CHOICE_FALLTHROUGH);
            return;
        }
        /* Canonical order: taken first, then fallthrough. */
        advance(e, st, target, pc, PIVOT_CHOICE_TAKEN);
        advance(e, st, pc + di.size, pc, PIVOT_CHOICE_FALLTHROUGH);
        return;
    }

    switch (di.opcode) {
    case I_NOP:
        break;
    case I_MOV:
        if (do_mov(e, st, &di, pc)) return;
        break;
    case I_LEA:
        if (do_lea(e, st, &di, pc)) return;
        break;
    case I_XCHG:
        if (do_xchg(e, st, &di, pc)) return;
        break;
    case I_ADD:
        if (do_addsub(e, st, &di, pc, 0)) return;
        break;
    case I_SUB:
        if (do_addsub(e, st, &di, pc, 1)) return;
        break;
    case I_PUSH:
        if (di.ops[0].type != O_REG || di.ops[0].size != 64) {
            record_terminal(e, st, PIVOT_STOP_UNSUPPORTED, pc, NULL);
            return;
        }
        if (do_push(e, st, &di, pc)) return;
        break;
    case I_POP: {
        uint8_t dst;
        if (di.ops[0].type != O_REG || di.ops[0].size != 64 ||
            !map_register(di.ops[0].index, &dst)) {
            record_terminal(e, st, PIVOT_STOP_UNSUPPORTED, pc, NULL);
            return;
        }
        if (do_pop(e, st, dst, pc)) return;
        break;
    }
    case I_LEAVE:
        if (do_leave(e, st, pc)) return;
        break;
    default:
        record_terminal(e, st, PIVOT_STOP_UNSUPPORTED, pc, NULL);
        return;
    }

    /* Sequential successor.  An out-of-span edge is a natural terminal that
     * creates no state; otherwise the instruction budget gates the edge. */
    uint32_t next = pc + di.size;
    if (next >= e->code_len) {
        record_terminal(e, st, PIVOT_STOP_OUT_OF_BOUNDS, next, NULL);
        return;
    }
    advance(e, st, next, 0, 0);
}

/* ---- Sorting ----------------------------------------------------------- */

static int compare_paths(const void *pa, const void *pb)
{
    const pivot_path *a = (const pivot_path *)pa;
    const pivot_path *b = (const pivot_path *)pb;
    if (a->entry_offset != b->entry_offset)
        return a->entry_offset < b->entry_offset ? -1 : 1;

    unsigned na = a->instruction_count, nb = b->instruction_count;
    unsigned n = na < nb ? na : nb;
    for (unsigned i = 0; i < n; i++) {
        if (a->instruction_offsets[i] != b->instruction_offsets[i])
            return a->instruction_offsets[i] < b->instruction_offsets[i] ? -1 : 1;
    }
    if (na != nb) return na < nb ? -1 : 1;

    unsigned ba = a->branch_count, bb = b->branch_count;
    unsigned m = ba < bb ? ba : bb;
    for (unsigned i = 0; i < m; i++) {
        if (a->branches[i].instruction_offset !=
            b->branches[i].instruction_offset)
            return a->branches[i].instruction_offset <
                           b->branches[i].instruction_offset
                       ? -1 : 1;
        if (a->branches[i].choice != b->branches[i].choice)
            return a->branches[i].choice < b->branches[i].choice ? -1 : 1;
    }
    if (ba != bb) return ba < bb ? -1 : 1;
    return (int)a->stop_reason - (int)b->stop_reason;
}

/* ---- Public entry point ------------------------------------------------ */

int pivot_analyze64(const uint8_t *code, size_t code_len,
                    uint64_t virtual_base, const pivot_limits *limits,
                    pivot_result **out)
{
    if (out == NULL) return PIVOT_ERR_NULL_POINTER;
    *out = NULL;
    if (code == NULL || limits == NULL) return PIVOT_ERR_NULL_POINTER;
    if (code_len == 0 || code_len > (size_t)INT_MAX) return PIVOT_ERR_LENGTH;
    if (virtual_base + code_len < virtual_base)
        return PIVOT_ERR_ADDRESS_OVERFLOW;
    if (limits->max_instructions < 1 ||
        limits->max_instructions > PIVOT_MAX_INSTR ||
        limits->max_states < 1 || limits->max_states > PIVOT_MAX_STATES)
        return PIVOT_ERR_LIMITS;

    Engine e;
    memset(&e, 0, sizeof(e));
    e.code = code;
    e.code_len = code_len;
    e.vbase = virtual_base;
    e.limits = *limits;
    arena_init(&e.arena);

    for (size_t entry = 0; entry < code_len; entry++) {
        e.entry = (uint32_t)entry;
        e.states_used = 1;

        PathState root;
        state_init(&e.arena, &root);
        root.regs[PIVOT_RAX] = value_pointer(PIVOT_BASE_A, 0);
        root.regs[PIVOT_RSP] = value_pointer(PIVOT_BASE_S, 0);
        for (unsigned r = 0; r < PIVOT_GPR_COUNT; r++) {
            if (r == PIVOT_RAX || r == PIVOT_RSP) continue;
            root.regs[r] = value_initial_gpr(&e.arena, (uint8_t)r);
        }

        dfs(&e, &root, (uint32_t)entry);
        state_release(&root);
        if (e.oom) {
            free(e.paths);
            arena_free(&e.arena);
            return PIVOT_ERR_MEMORY;
        }
    }

    qsort(e.paths, e.path_count, sizeof(pivot_path), compare_paths);

    pivot_result *res = (pivot_result *)malloc(sizeof(pivot_result));
    if (res == NULL) {
        free(e.paths);
        arena_free(&e.arena);
        return PIVOT_ERR_MEMORY;
    }
    Arena *holder = (Arena *)malloc(sizeof(Arena));
    if (holder == NULL) {
        free(res);
        free(e.paths);
        arena_free(&e.arena);
        return PIVOT_ERR_MEMORY;
    }
    *holder = e.arena;
    res->paths = e.paths;
    res->path_count = e.path_count;
    res->internal = holder;
    *out = res;
    return PIVOT_OK;
}

void pivot_result_free(pivot_result *result)
{
    if (result == NULL) return;
    if (result->internal != NULL) {
        arena_free((Arena *)result->internal);
        free(result->internal);
    }
    free((void *)result->paths);
    free(result);
}

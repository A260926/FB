/*
 * libudis86/rtm.c -- read-only RTM write-path analysis.
 *
 * This module is a static, concrete-state explorer built on top of the
 * udis86 decoder (ud_disassemble + structured operands). It never executes
 * the decoded bytes and never derives semantics from disassembler text.
 *
 * All pc/trace positions are code-buffer offsets (see rtm.h); the virtual
 * base only participates in RIP-relative effective address calculation.
 *
 * The explorer keeps every path's register file, cell memory view and the
 * outermost-transaction checkpoint attached to that path. Two states are
 * merged only when their complete semantic state is identical (loop
 * termination); states that share a pc but carry different checkpoints are
 * always kept separate.
 */
#include "rtm.h"
#include <udis86.h>

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define RTM_NGPR 16
#define RTM_NCELL 16

/* -------------------------------------------------------------------------
 * Internal exploration state. A state is one concrete path position.
 * `trace` is history only and is deliberately excluded from the merge key.
 * ------------------------------------------------------------------------- */
typedef struct {
    size_t pc;                         /* next instruction buffer offset */
    uint64_t gpr[RTM_NGPR];            /* RAX,RCX,RDX,RBX,RSP,RBP,RSI,RDI,R8..R15 */

    uint64_t committed[RTM_NCELL];    /* durable cell values, input order */
    uint64_t tent[RTM_NCELL];          /* speculative overlay values */
    unsigned char dirty[RTM_NCELL];    /* cells staged in the outer tx */

    unsigned depth;                    /* 0 = outside a transaction */
    size_t fb_pc;                      /* outermost XBEGIN fallback offset */
    uint64_t ck_gpr[RTM_NGPR];         /* outermost GPR checkpoint */
    uint64_t ck_mem[RTM_NCELL];        /* outermost committed memory checkpoint */

    size_t *trace;
    size_t trace_len;
    size_t trace_cap;
} RtmState;

/* Semantic identity used to merge identical internal states. */
typedef struct {
    size_t pc;
    unsigned depth;
    size_t fb_pc;
    uint64_t gpr[RTM_NGPR];
    uint64_t committed[RTM_NCELL];
    uint64_t tent[RTM_NCELL];
    uint64_t ck_gpr[RTM_NGPR];
    uint64_t ck_mem[RTM_NCELL];
    unsigned char dirty[RTM_NCELL];
} RtmKey;

typedef struct {
    const struct ud_rtm_input *in;

    struct ud_rtm_terminal *terms;
    size_t term_n, term_cap;

    struct ud_rtm_event *events;
    size_t event_n, event_cap;

    struct ud_rtm_diagnostic *diags;
    size_t diag_n, diag_cap;

    RtmState **queue;
    size_t q_head, q_n, q_cap;

    RtmKey *keys;
    size_t key_n, key_cap;

    int alloc_failed;
} RtmAnalyze;

/* -------------------------------------------------------------------------
 * Small allocation / dynamic-array helpers
 * ------------------------------------------------------------------------- */
static void *rtm_grow(RtmAnalyze *a, void *old, size_t elem, size_t *cap,
                      size_t need)
{
    size_t new_cap;
    void *p;
    if (need <= *cap) {
        return old;
    }
    new_cap = *cap == 0 ? 8 : *cap * 2;
    while (new_cap < need) {
        if (new_cap > (size_t) -1 / 2) {
            a->alloc_failed = 1;
            return NULL;
        }
        new_cap *= 2;
    }
    if (elem != 0 && new_cap > (size_t) -1 / elem) {
        a->alloc_failed = 1;
        return NULL;
    }
    p = realloc(old, new_cap * elem);
    if (p == NULL) {
        a->alloc_failed = 1;
        return NULL;
    }
    *cap = new_cap;
    return p;
}

static int trace_push(RtmState *s, size_t pc)
{
    size_t *p;
    if (s->trace_len == s->trace_cap) {
        size_t cap = s->trace_cap == 0 ? 8 : s->trace_cap * 2;
        p = (size_t *) realloc(s->trace, cap * sizeof(size_t));
        if (p == NULL) {
            return -1;
        }
        s->trace = p;
        s->trace_cap = cap;
    }
    s->trace[s->trace_len++] = pc;
    return 0;
}

static size_t *trace_dup(const size_t *src, size_t n)
{
    size_t *p;
    if (n == 0) {
        return NULL;
    }
    p = (size_t *) malloc(n * sizeof(size_t));
    if (p != NULL && src != NULL) {
        memcpy(p, src, n * sizeof(size_t));
    }
    return p;
}

/* Stack candidate with an independent trace copy; ownership of the trace
 * transfers to enqueue(), which copies the struct into a heap state. */
static RtmState state_clone(const RtmState *s)
{
    RtmState c = *s;
    c.trace = trace_dup(s->trace, s->trace_len);
    c.trace_cap = c.trace_len;
    return c;
}

/* -------------------------------------------------------------------------
 * Report accumulation
 * ------------------------------------------------------------------------- */
static void add_diag(RtmAnalyze *a, size_t pc, enum ud_rtm_reason reason)
{
    struct ud_rtm_diagnostic *d;
    d = (struct ud_rtm_diagnostic *) rtm_grow(a, a->diags, sizeof(*d),
                                              &a->diag_cap, a->diag_n + 1);
    if (d == NULL) {
        return;
    }
    a->diags = d;
    a->diags[a->diag_n].pc = pc;
    a->diags[a->diag_n].reason = reason;
    ++a->diag_n;
}

static int terminal_result_equal(const struct ud_rtm_terminal *t,
                                size_t pc, const uint64_t gpr[RTM_NGPR],
                                const uint64_t mem[RTM_NCELL])
{
    size_t i;
    if (t->pc != pc) {
        return 0;
    }
    for (i = 0; i < RTM_NGPR; ++i) {
        if (t->gpr[i] != gpr[i]) {
            return 0;
        }
    }
    for (i = 0; i < RTM_NCELL; ++i) {
        if (t->memory[i] != mem[i]) {
            return 0;
        }
    }
    return 1;
}

static void add_terminal(RtmAnalyze *a, const RtmState *s)
{
    struct ud_rtm_terminal *t;
    struct ud_rtm_terminal tmp;
    size_t i;

    /* Same observable (pc + full GPR + cell memory) terminal is kept once;
     * the first explored path's trace is retained. */
    for (i = 0; i < a->term_n; ++i) {
        if (terminal_result_equal(&a->terms[i], s->pc, s->gpr,
                                 s->committed)) {
            return;
        }
    }

    memset(&tmp, 0, sizeof(tmp));
    tmp.pc = s->pc;
    memcpy(tmp.gpr, s->gpr, sizeof(tmp.gpr));
    memcpy(tmp.memory, s->committed, sizeof(tmp.memory));
    tmp.trace_count = s->trace_len;
    tmp.trace = trace_dup(s->trace, s->trace_len);
    if (s->trace_len > 0 && tmp.trace == NULL) {
        a->alloc_failed = 1;
        return;
    }

    t = (struct ud_rtm_terminal *) rtm_grow(a, a->terms, sizeof(*t),
                                            &a->term_cap, a->term_n + 1);
    if (t == NULL) {
        free(tmp.trace);
        return;
    }
    a->terms = t;
    a->terms[a->term_n] = tmp;
    ++a->term_n;
}

static void add_event(RtmAnalyze *a, enum ud_rtm_event_kind kind, size_t pc,
                      unsigned depth, const RtmState *s,
                      const uint64_t committed_after[RTM_NCELL])
{
    struct ud_rtm_event *e;
    struct ud_rtm_event tmp;
    size_t i;

    memset(&tmp, 0, sizeof(tmp));
    tmp.pc = pc;
    tmp.kind = kind;
    tmp.depth = depth;
    for (i = 0; i < RTM_NCELL; ++i) {
        tmp.committed_before[i] = s->committed[i];
        tmp.tentative_before[i] =
            s->dirty[i] ? s->tent[i] : s->committed[i];
        tmp.committed_after[i] = s->committed[i];
    }
    if (committed_after != NULL) {
        memcpy(tmp.committed_after, committed_after,
               sizeof(tmp.committed_after));
    }
    tmp.trace_count = s->trace_len;
    tmp.trace = trace_dup(s->trace, s->trace_len);
    if (s->trace_len > 0 && tmp.trace == NULL) {
        a->alloc_failed = 1;
        return;
    }

    e = (struct ud_rtm_event *) rtm_grow(a, a->events, sizeof(*e),
                                         &a->event_cap, a->event_n + 1);
    if (e == NULL) {
        free(tmp.trace);
        return;
    }
    a->events = e;
    a->events[a->event_n] = tmp;
    ++a->event_n;
}

/* -------------------------------------------------------------------------
 * State merge key and worklist insertion with the caller state budget
 * ------------------------------------------------------------------------- */
static void make_key(const RtmState *s, RtmKey *k)
{
    memset(k, 0, sizeof(*k));
    k->pc = s->pc;
    k->depth = s->depth;
    k->fb_pc = s->fb_pc;
    memcpy(k->gpr, s->gpr, sizeof(k->gpr));
    memcpy(k->committed, s->committed, sizeof(k->committed));
    memcpy(k->tent, s->tent, sizeof(k->tent));
    memcpy(k->ck_gpr, s->ck_gpr, sizeof(k->ck_gpr));
    memcpy(k->ck_mem, s->ck_mem, sizeof(k->ck_mem));
    memcpy(k->dirty, s->dirty, sizeof(k->dirty));
}

static int key_equal(const RtmKey *a, const RtmKey *b)
{
    return a->pc == b->pc && a->depth == b->depth && a->fb_pc == b->fb_pc &&
           memcmp(a->gpr, b->gpr, sizeof(a->gpr)) == 0 &&
           memcmp(a->committed, b->committed, sizeof(a->committed)) == 0 &&
           memcmp(a->tent, b->tent, sizeof(a->tent)) == 0 &&
           memcmp(a->ck_gpr, b->ck_gpr, sizeof(a->ck_gpr)) == 0 &&
           memcmp(a->ck_mem, b->ck_mem, sizeof(a->ck_mem)) == 0 &&
           memcmp(a->dirty, b->dirty, sizeof(a->dirty)) == 0;
}

/*
 * Enqueue a successor candidate. Returns 1 when enqueued, 0 when merged with
 * an identical internal state, -1 when the state budget is exhausted (a
 * LIMIT diagnostic at parent_pc is recorded) or on allocation failure.
 * The candidate's trace is transferred on enqueue and released otherwise.
 */
static int enqueue(RtmAnalyze *a, size_t parent_pc, RtmState *cand)
{
    RtmKey k;
    RtmState *qs;
    RtmKey *keys;
    RtmState **q;
    size_t i;

    if (cand->trace_len > 0 && cand->trace == NULL) {
        a->alloc_failed = 1;
        return -1;
    }

    make_key(cand, &k);
    for (i = 0; i < a->key_n; ++i) {
        if (key_equal(&a->keys[i], &k)) {
            free(cand->trace);
            return 0;
        }
    }

    if (a->key_n >= a->in->max_states) {
        add_diag(a, parent_pc, UD_RTM_LIMIT);
        free(cand->trace);
        return -1;
    }

    keys = (RtmKey *) rtm_grow(a, a->keys, sizeof(*keys), &a->key_cap,
                               a->key_n + 1);
    if (keys == NULL) {
        free(cand->trace);
        return -1;
    }
    a->keys = keys;
    a->keys[a->key_n++] = k;

    q = (RtmState **) rtm_grow(a, a->queue, sizeof(*q), &a->q_cap,
                              a->q_n + 1);
    if (q == NULL) {
        --a->key_n;
        free(cand->trace);
        return -1;
    }
    a->queue = q;

    qs = (RtmState *) malloc(sizeof(RtmState));
    if (qs == NULL) {
        --a->key_n;
        a->alloc_failed = 1;
        free(cand->trace);
        return -1;
    }
    *qs = *cand;
    a->queue[a->q_n++] = qs;
    return 1;
}

/* -------------------------------------------------------------------------
 * Decoding and address helpers (all semantics come from udis86 operands)
 * ------------------------------------------------------------------------- */
static int decode_at(const struct ud_rtm_input *in, size_t pc, ud_t *u)
{
    unsigned len;
    ud_init(u);
    ud_set_mode(u, 64);
    ud_set_pc(u, in->base + (uint64_t) pc);
    ud_set_input_buffer(u, in->code + pc, in->size - pc);
    len = ud_disassemble(u);
    if (len == 0 || ud_insn_mnemonic(u) == UD_Iinvalid) {
        return -1;
    }
    return 0;
}

/* Resolve a direct relative branch/JIMM operand to a buffer offset. */
static int jimm_target(const struct ud_operand *op, size_t pc, unsigned len,
                       size_t *target)
{
    uint64_t next = (uint64_t) pc + (uint64_t) len;
    int64_t rel;
    uint64_t t;

    if (op == NULL || op->type != UD_OP_JIMM) {
        return -1;
    }
    if (op->size == 8) {
        rel = (int64_t) (int8_t) op->lval.sbyte;
    } else if (op->size == 32) {
        rel = (int64_t) (int32_t) op->lval.sdword;
    } else {
        return -1;
    }

    if (rel >= 0) {
        uint64_t r = (uint64_t) rel;
        if (next > UINT64_MAX - r) {
            return -1;
        }
        t = next + r;
    } else {
        uint64_t r = (uint64_t) (-rel);
        if (next < r) {
            return -1;
        }
        t = next - r;
    }
    *target = (size_t) t;
    return 0;
}

/* Effective virtual address of an unprefixed RIP-relative memory operand.
 * Any 64-bit wrap is reported as failure (caller maps it to MEMORY). */
static int rip_effective(const struct ud_rtm_input *in, size_t pc,
                         unsigned len, const struct ud_operand *mem,
                         uint64_t *ea)
{
    uint64_t next = (uint64_t) pc + (uint64_t) len;
    int64_t rel = (int64_t) mem->lval.sdword;
    uint64_t rel_off;
    uint64_t offset_addr;

    if (mem->base != UD_R_RIP || mem->offset != 32) {
        return -1;
    }
    if (rel >= 0) {
        rel_off = (uint64_t) rel;
        if (next > UINT64_MAX - rel_off) {
            return -1;
        }
        offset_addr = next + rel_off;
    } else {
        rel_off = (uint64_t) (-rel);
        if (next < rel_off) {
            return -1;
        }
        offset_addr = next - rel_off;
    }
    if (in->base > UINT64_MAX - offset_addr) {
        return -1;
    }
    *ea = in->base + offset_addr;
    return 0;
}

/* Exactly one non-overlapping 8-byte cell may match the effective address. */
static int find_cell(const struct ud_rtm_input *in, uint64_t ea, size_t *idx)
{
    size_t i, hits = 0, found = 0;
    for (i = 0; i < in->cell_count; ++i) {
        if (in->cells[i].address == ea) {
            ++hits;
            found = i;
        }
    }
    if (hits != 1) {
        return -1;
    }
    *idx = found;
    return 0;
}

static uint64_t cell_read(const RtmState *s, size_t idx)
{
    return s->dirty[idx] ? s->tent[idx] : s->committed[idx];
}

static void cell_write(RtmState *s, size_t idx, uint64_t value)
{
    if (s->depth > 0) {
        s->tent[idx] = value;
        s->dirty[idx] = 1;
    } else {
        s->committed[idx] = value;
    }
}

static int is_conditional_jump(enum ud_mnemonic_code m)
{
    switch (m) {
    case UD_Ija:
    case UD_Ijae:
    case UD_Ijb:
    case UD_Ijbe:
    case UD_Ijg:
    case UD_Ijge:
    case UD_Ijl:
    case UD_Ijle:
    case UD_Ijcxz:
    case UD_Ijecxz:
    case UD_Ijno:
    case UD_Ijnp:
    case UD_Ijns:
    case UD_Ijnz:
    case UD_Ijo:
    case UD_Ijp:
    case UD_Ijrcxz:
    case UD_Ijs:
    case UD_Ijz:
        return 1;
    default:
        return 0;
    }
}

static int gpr_index(enum ud_type reg)
{
    if (reg >= UD_R_RAX && reg <= UD_R_R15) {
        return (int) reg - (int) UD_R_RAX;
    }
    return -1;
}

/* -------------------------------------------------------------------------
 * Instruction handlers. Each runs after the instruction pc has been appended
 * to the current path trace. Successor candidates are stack structs whose
 * trace copies are handed to enqueue().
 * ------------------------------------------------------------------------- */
static void do_branch(RtmAnalyze *a, RtmState *s, size_t pc, unsigned len,
                       const ud_t *u, int conditional)
{
    const struct ud_operand *op = ud_insn_opr(u, 0);
    size_t taken;
    RtmState c;

    if (op == NULL || op->type != UD_OP_JIMM) {
        add_diag(a, pc, UD_RTM_UNSUPPORTED);
        return;
    }
    if (jimm_target(op, pc, len, &taken) != 0 || taken >= a->in->size) {
        add_diag(a, pc, UD_RTM_TARGET);
        if (!conditional) {
            return;
        }
        /* Conditional branch: the fall-through side is still explored. */
        c = state_clone(s);
        c.pc = pc + (size_t) len;
        enqueue(a, pc, &c);
        return;
    }

    if (conditional) {
        /* Both sides are explored; flags are intentionally not modeled. */
        c = state_clone(s);
        c.pc = pc + (size_t) len;
        enqueue(a, pc, &c);

        c = state_clone(s);
        c.pc = taken;
        enqueue(a, pc, &c);
    } else {
        c = state_clone(s);
        c.pc = taken;
        enqueue(a, pc, &c);
    }
}

static void do_xbegin(RtmAnalyze *a, RtmState *s, size_t pc, unsigned len,
                      const ud_t *u)
{
    const struct ud_operand *op = ud_insn_opr(u, 0);
    size_t fb;
    RtmState ok, fork;

    if (op == NULL || op->type != UD_OP_JIMM ||
        jimm_target(op, pc, len, &fb) != 0) {
        add_diag(a, pc, UD_RTM_DECODE);
        return;
    }

    /* Nesting budget: entering this XBEGIN would produce depth s->depth+1. */
    if ((unsigned long long) s->depth + 1 > a->in->max_depth) {
        add_diag(a, pc, UD_RTM_DEPTH);
        return;
    }

    if (s->depth > 0) {
        /* Inner XBEGIN: depth only; checkpoint and fallback stay those of
         * the outermost transaction. */
        RtmState c = state_clone(s);
        c.pc = pc + (size_t) len;
        c.depth = s->depth + 1;
        enqueue(a, pc, &c);
        return;
    }

    /* Outermost XBEGIN: checkpoint current GPRs and committed memory. */
    ok = state_clone(s);
    ok.pc = pc + (size_t) len;
    ok.depth = 1;
    ok.fb_pc = fb;
    memcpy(ok.ck_gpr, s->gpr, sizeof(ok.ck_gpr));
    memcpy(ok.ck_mem, s->committed, sizeof(ok.ck_mem));
    memset(ok.dirty, 0, sizeof(ok.dirty));
    enqueue(a, pc, &ok);

    /* The architecture also takes the immediate abort-to-fallback path:
     * EAX (hence RAX) is zero; every other register keeps the checkpoint. */
    if (fb >= a->in->size) {
        add_diag(a, pc, UD_RTM_TARGET);
        return;
    }
    fork = state_clone(s);
    fork.pc = fb;
    fork.depth = 0;
    fork.fb_pc = 0;
    fork.gpr[0] = 0;
    memset(fork.dirty, 0, sizeof(fork.dirty));
    enqueue(a, pc, &fork);
}

static void do_xend(RtmAnalyze *a, RtmState *s, size_t pc, unsigned len)
{
    uint64_t after[RTM_NCELL];
    RtmState c;
    size_t i;

    if (s->depth == 0) {
        add_diag(a, pc, UD_RTM_CONTEXT);
        return;
    }

    if (s->depth > 1) {
        /* Inner XEND only releases one nesting level; nothing commits. */
        c = state_clone(s);
        c.pc = pc + (size_t) len;
        c.depth = s->depth - 1;
        enqueue(a, pc, &c);
        return;
    }

    /* Outermost XEND: publish the tentative set and record the commit with
     * before/after memory snapshots. */
    for (i = 0; i < RTM_NCELL; ++i) {
        after[i] = s->dirty[i] ? s->tent[i] : s->committed[i];
    }
    add_event(a, UD_RTM_COMMIT, pc, s->depth, s, after);
    if (a->alloc_failed) {
        return;
    }

    c = state_clone(s);
    c.pc = pc + (size_t) len;
    c.depth = 0;
    for (i = 0; i < RTM_NCELL; ++i) {
        if (s->dirty[i]) {
            c.committed[i] = s->tent[i];
        }
    }
    memset(c.dirty, 0, sizeof(c.dirty));
    c.fb_pc = 0;
    memset(c.ck_gpr, 0, sizeof(c.ck_gpr));
    memset(c.ck_mem, 0, sizeof(c.ck_mem));
    enqueue(a, pc, &c);
}

static void do_xabort(RtmAnalyze *a, RtmState *s, size_t pc, unsigned len,
                      const ud_t *u)
{
    const struct ud_operand *op = ud_insn_opr(u, 0);
    uint8_t imm;
    uint32_t status;
    RtmState c;

    if (op == NULL || op->type != UD_OP_IMM || op->size != 8) {
        add_diag(a, pc, UD_RTM_DECODE);
        return;
    }
    imm = op->lval.ubyte;

    if (s->depth == 0) {
        /* XABORT outside a transaction is a no-op that continues. */
        c = state_clone(s);
        c.pc = pc + (size_t) len;
        enqueue(a, pc, &c);
        return;
    }

    /* Explicit abort discards the whole tentative set and restores the
     * outermost GPR checkpoint. The abort status is zero-extended into RAX:
     *   ((imm8 << 24) | 1 | (depth > 1 ? 32 : 0))
     */
    add_event(a, UD_RTM_ABORT, pc, s->depth, s, s->ck_mem);
    if (a->alloc_failed) {
        return;
    }
    status = ((uint32_t) imm << 24) | 1u | (s->depth > 1 ? 0x20u : 0u);

    if (s->fb_pc >= a->in->size) {
        add_diag(a, pc, UD_RTM_TARGET);
        return;
    }

    c = state_clone(s);
    memcpy(c.gpr, s->ck_gpr, sizeof(c.gpr));
    c.gpr[0] = (uint64_t) status;
    memcpy(c.committed, s->ck_mem, sizeof(c.committed));
    memset(c.tent, 0, sizeof(c.tent));
    memset(c.dirty, 0, sizeof(c.dirty));
    c.depth = 0;
    c.fb_pc = 0;
    memset(c.ck_gpr, 0, sizeof(c.ck_gpr));
    memset(c.ck_mem, 0, sizeof(c.ck_mem));
    c.pc = s->fb_pc;
    enqueue(a, pc, &c);
}

static void do_mov(RtmAnalyze *a, RtmState *s, size_t pc, unsigned len,
                   const ud_t *u)
{
    const struct ud_operand *d = ud_insn_opr(u, 0);
    const struct ud_operand *src = ud_insn_opr(u, 1);
    RtmState c;
    int di, si;
    uint64_t value, ea;
    size_t cell;

    if (d == NULL) {
        add_diag(a, pc, UD_RTM_UNSUPPORTED);
        return;
    }

    /* 64-bit register <- 64-bit register. */
    if (d->type == UD_OP_REG && src != NULL && src->type == UD_OP_REG) {
        di = gpr_index(d->base);
        si = gpr_index(src->base);
        if (d->size != 64 || src->size != 64 || di < 0 || si < 0) {
            add_diag(a, pc, UD_RTM_UNSUPPORTED);
            return;
        }
        c = state_clone(s);
        c.pc = pc + (size_t) len;
        c.gpr[di] = s->gpr[si];
        enqueue(a, pc, &c);
        return;
    }

    /* 64-bit register <- immediate (imm64, or sign-extended imm32). */
    if (d->type == UD_OP_REG && src != NULL && src->type == UD_OP_IMM) {
        di = gpr_index(d->base);
        if (d->size != 64 || di < 0) {
            add_diag(a, pc, UD_RTM_UNSUPPORTED);
            return;
        }
        if (src->size == 64) {
            value = src->lval.uqword;
        } else if (src->size == 32) {
            value = (uint64_t) (int64_t) (int32_t) src->lval.udword;
        } else {
            add_diag(a, pc, UD_RTM_UNSUPPORTED);
            return;
        }
        c = state_clone(s);
        c.pc = pc + (size_t) len;
        c.gpr[di] = value;
        enqueue(a, pc, &c);
        return;
    }

    /* RIP-relative 8-byte store: [rip+disp] <- imm32(sext) or r64. */
    if (d->type == UD_OP_MEM && src != NULL) {
        if (u->pfx_seg != 0 || d->base != UD_R_RIP || d->size != 64) {
            add_diag(a, pc, UD_RTM_UNSUPPORTED);
            return;
        }
        if (rip_effective(a->in, pc, len, d, &ea) != 0 ||
            find_cell(a->in, ea, &cell) != 0) {
            add_diag(a, pc, UD_RTM_MEMORY);
            return;
        }
        if (src->type == UD_OP_IMM) {
            if (src->size == 32) {
                value = (uint64_t) (int64_t) (int32_t) src->lval.udword;
            } else if (src->size == 64) {
                value = src->lval.uqword;
            } else {
                add_diag(a, pc, UD_RTM_UNSUPPORTED);
                return;
            }
        } else if (src->type == UD_OP_REG) {
            si = gpr_index(src->base);
            if (src->size != 64 || si < 0) {
                add_diag(a, pc, UD_RTM_UNSUPPORTED);
                return;
            }
            value = s->gpr[si];
        } else {
            add_diag(a, pc, UD_RTM_UNSUPPORTED);
            return;
        }
        c = state_clone(s);
        c.pc = pc + (size_t) len;
        cell_write(&c, cell, value);
        enqueue(a, pc, &c);
        return;
    }

    /* RIP-relative 8-byte load: r64 <- [rip+disp], staged value first. */
    if (d->type == UD_OP_REG && src != NULL && src->type == UD_OP_MEM) {
        di = gpr_index(d->base);
        if (u->pfx_seg != 0 || src->base != UD_R_RIP ||
            src->size != 64 || d->size != 64 || di < 0) {
            add_diag(a, pc, UD_RTM_UNSUPPORTED);
            return;
        }
        if (rip_effective(a->in, pc, len, src, &ea) != 0 ||
            find_cell(a->in, ea, &cell) != 0) {
            add_diag(a, pc, UD_RTM_MEMORY);
            return;
        }
        value = cell_read(s, cell);
        c = state_clone(s);
        c.pc = pc + (size_t) len;
        c.gpr[di] = value;
        enqueue(a, pc, &c);
        return;
    }

    /* Any other MOV shape (non-RIP memory, segment overrides, sizes). */
    add_diag(a, pc, UD_RTM_UNSUPPORTED);
}

static void process_state(RtmAnalyze *a, RtmState *s)
{
    const struct ud_rtm_input *in = a->in;
    size_t pc = s->pc;
    ud_t u;
    unsigned len;
    enum ud_mnemonic_code m;

    if (pc >= in->size) {
        add_diag(a, pc, UD_RTM_TARGET);
        return;
    }
    if (decode_at(in, pc, &u) != 0) {
        add_diag(a, pc, UD_RTM_DECODE);
        return;
    }
    len = ud_insn_len(&u);
    m = ud_insn_mnemonic(&u);

    /* The instruction belongs to this path's actual trace. */
    if (trace_push(s, pc) != 0) {
        a->alloc_failed = 1;
        return;
    }

    switch (m) {
    case UD_Inop: {
        RtmState c = state_clone(s);
        c.pc = pc + (size_t) len;
        enqueue(a, pc, &c);
        break;
    }
    case UD_Iret:
        if (s->depth > 0) {
            add_diag(a, pc, UD_RTM_CONTEXT);
        } else {
            add_terminal(a, s);
        }
        break;
    case UD_Ijmp:
        do_branch(a, s, pc, len, &u, 0);
        break;
    case UD_Ixbegin:
        do_xbegin(a, s, pc, len, &u);
        break;
    case UD_Ixend:
        do_xend(a, s, pc, len);
        break;
    case UD_Ixabort:
        do_xabort(a, s, pc, len, &u);
        break;
    case UD_Imov:
        do_mov(a, s, pc, len, &u);
        break;
    default:
        if (is_conditional_jump(m)) {
            do_branch(a, s, pc, len, &u, 1);
        } else {
            /* Decoded but outside the supported instruction subset. */
            add_diag(a, pc, UD_RTM_UNSUPPORTED);
        }
        break;
    }
}

/* -------------------------------------------------------------------------
 * Public API
 * ------------------------------------------------------------------------- */
static int term_sort_cmp(const void *xa, const void *xb)
{
    const struct ud_rtm_terminal *x = (const struct ud_rtm_terminal *) xa;
    const struct ud_rtm_terminal *y = (const struct ud_rtm_terminal *) xb;
    size_t i;
    if (x->pc != y->pc) {
        return x->pc < y->pc ? -1 : 1;
    }
    for (i = 0; i < RTM_NGPR; ++i) {
        if (x->gpr[i] != y->gpr[i]) {
            return x->gpr[i] < y->gpr[i] ? -1 : 1;
        }
    }
    for (i = 0; i < RTM_NCELL; ++i) {
        if (x->memory[i] != y->memory[i]) {
            return x->memory[i] < y->memory[i] ? -1 : 1;
        }
    }
    return 0;
}

void ud_rtm_free(struct ud_rtm_report *r)
{
    size_t i;
    if (r == NULL) {
        return;
    }
    for (i = 0; i < r->terminal_count; ++i) {
        free(r->terminals[i].trace);
    }
    free(r->terminals);
    for (i = 0; i < r->event_count; ++i) {
        free(r->events[i].trace);
    }
    free(r->events);
    free(r->diagnostics);
    free(r);
}

int ud_rtm_analyze(const struct ud_rtm_input *in, struct ud_rtm_report **out)
{
    RtmAnalyze an;
    RtmState root;
    struct ud_rtm_report *rep;
    size_t i;

    if (out == NULL) {
        return -1;
    }
    *out = NULL;
    if (in == NULL || in->code == NULL || in->cell_count > RTM_NCELL ||
        in->max_states == 0 ||
        (in->cell_count > 0 && in->cells == NULL)) {
        return -1;
    }

    memset(&an, 0, sizeof(an));
    an.in = in;

    /* Root state: caller GPRs and the input cell image. */
    memset(&root, 0, sizeof(root));
    root.pc = in->entry;
    memcpy(root.gpr, in->gpr, sizeof(root.gpr));
    for (i = 0; i < in->cell_count; ++i) {
        root.committed[i] = in->cells[i].value;
    }

    if (enqueue(&an, in->entry, &root) != 1) {
        goto fail;
    }

    while (!an.alloc_failed && an.q_head < an.q_n) {
        RtmState *s = an.queue[an.q_head++];
        process_state(&an, s);
    }

    if (an.alloc_failed) {
        goto fail;
    }

    if (an.term_n > 1) {
        qsort(an.terms, an.term_n, sizeof(an.terms[0]), term_sort_cmp);
    }

    rep = (struct ud_rtm_report *) calloc(1, sizeof(*rep));
    if (rep == NULL) {
        goto fail;
    }
    rep->complete = (an.diag_n == 0) ? 1 : 0;
    rep->terminals = an.terms;
    rep->terminal_count = an.term_n;
    rep->events = an.events;
    rep->event_count = an.event_n;
    rep->diagnostics = an.diags;
    rep->diagnostic_count = an.diag_n;

    /* Release worklist states and merge keys; report traces are independent
     * copies owned by the report. */
    for (i = 0; i < an.q_n; ++i) {
        free(an.queue[i]->trace);
        free(an.queue[i]);
    }
    free(an.queue);
    free(an.keys);

    *out = rep;
    return 0;

fail:
    for (i = 0; i < an.term_n; ++i) {
        free(an.terms[i].trace);
    }
    free(an.terms);
    for (i = 0; i < an.event_n; ++i) {
        free(an.events[i].trace);
    }
    free(an.events);
    free(an.diags);
    for (i = 0; i < an.q_n; ++i) {
        free(an.queue[i]->trace);
        free(an.queue[i]);
    }
    free(an.queue);
    free(an.keys);
    return -1;
}

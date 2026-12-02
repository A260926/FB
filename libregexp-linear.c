/*
 * libregexp-linear.c - non-backtracking linear execution path for the
 * supported subset of libregexp bytecode.
 *
 * The plan is a 1:1 graph of the bytecode instructions produced by
 * lre_compile.  Quantifier counter/progress machinery that only exists
 * to guard the depth-first interpreter is lowered to the equivalent
 * ordered choice for the supported non-nullable repetitions (the
 * compiler's INT32_MAX sentinel loops act as unbounded loops).  At
 * execution time the search is evaluated as a backward dynamic program
 * over text positions: layer p only depends on layer p+1 (consuming
 * edges) and on already evaluated same-layer epsilon successors.  The
 * epsilon graph is acyclic precisely because every accepted quantified
 * body is statically proven non-nullable; nullable bodies are rejected
 * at prepare time.
 *
 * Capture values are composed algebraically along the ordered winning
 * path: a result carries the final offsets of every capture slot plus a
 * mask saying which slots were written by the suffix, so an earlier
 * save/reset never overrides a later write.  This reproduces the
 * rollback-sensitive capture results of lre_exec without any backtrack
 * stack or path enumeration.
 */
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "cutils.h"
#include "libregexp.h"
#include "libunicode.h"
#include "libregexp-linear.h"

/* Opcode ids and instruction sizes come straight from the seed's
 * opcode table so the decoder cannot drift from the compiler. */
enum {
#define DEF(id, size) LRE_LIN_OP_##id,
#include "libregexp-opcode.h"
#undef DEF
    LRE_LIN_OP_COUNT
};

static const uint8_t lre_lin_op_size[LRE_LIN_OP_COUNT] = {
#define DEF(id, size) (uint8_t)size,
#include "libregexp-opcode.h"
#undef DEF
};

/* Plan state kinds.  One LState corresponds to one decoded bytecode
 * instruction (M == instruction count). */
enum {
    LS_MATCH = 0,   /* REOP_match */
    LS_CHAR,        /* REOP_char (u16 literal, compared against one byte) */
    LS_DOT,         /* REOP_dot: any byte except LF/CR */
    LS_ANY,         /* REOP_any: any byte */
    LS_SPACE,       /* REOP_space / REOP_not_space */
    LS_NOT_SPACE,
    LS_RANGE,       /* REOP_range with a precomputed 256-byte membership */
    LS_ANCHOR_START,/* REOP_line_start: position 0 of the text buffer */
    LS_ANCHOR_END,  /* REOP_line_end: end of buffer or before LF/CR */
    LS_SAVE_START,
    LS_SAVE_END,
    LS_SAVE_RESET,
    LS_GOTO,
    LS_SPLIT,       /* ordered two-successor choice (splits and lowered loops) */
    LS_IDENTITY     /* set_i32 / set_char_pos / check_advance (no-op after
                       the supported-template validation) */
};

typedef struct {
    int kind;
    int op;          /* raw REOP_* id, for prepare-time site analysis */
    int next;        /* fallthrough / unconditional successor state id */
    int e0, e1;      /* LS_SPLIT ordered successors (priority first) */
    int jt;          /* resolved jump/loop target state id, -1 if none */
    int group;       /* save_start/save_end group index */
    int lo, hi;      /* save_reset inclusive group range */
    int reg;         /* register operand (validation only) */
    uint32_t ch;     /* LS_CHAR literal */
    uint8_t *rmask;  /* LS_RANGE: 256 byte membership table */
} LState;

struct LRELinear {
    void *opaque;
    int G;           /* capture count (bc[RE_HEADER_CAPTURE_COUNT]) */
    int M;           /* number of plan states / decoded instructions */
    size_t bc_len;
    uint8_t *bc;     /* owned copy of the input bytecode */
    LState *st;
    int *eval_order; /* M state ids, epsilon successors before predecessors */
};

#define LRE_LIN_POLL_EVERY 256

static uint16_t lin_u16(const uint8_t *p)
{
    return (uint16_t)((unsigned)p[0] | ((unsigned)p[1] << 8));
}

static int32_t lin_i32(const uint8_t *p)
{
    return (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) |
                     ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
}

static void lin_free(LRELinear *p, void *ptr)
{
    if (ptr)
        lre_realloc(p ? p->opaque : NULL, ptr, 0);
}

/* Total encoded length of one instruction, including variable-length
 * range/backreference operands.  Returns 0 and sets *ok=0 on overflow or
 * a truncated instruction. */
static int lin_insn_len(int op, const uint8_t *pc, size_t remain, int *ok)
{
    int len;
    *ok = 1;
    if (op < 0 || op >= LRE_LIN_OP_COUNT) {
        *ok = 0;
        return 0;
    }
    len = lre_lin_op_size[op];
    if (op == LRE_LIN_OP_range || op == LRE_LIN_OP_range_i) {
        unsigned n = lin_u16(pc + 1);
        len = 3 + 4 * (int)n;
    } else if (op == LRE_LIN_OP_range32 || op == LRE_LIN_OP_range32_i) {
        unsigned n = lin_u16(pc + 1);
        len = 3 + 8 * (int)n;
    } else if (op == LRE_LIN_OP_back_reference ||
               op == LRE_LIN_OP_back_reference_i ||
               op == LRE_LIN_OP_backward_back_reference ||
               op == LRE_LIN_OP_backward_back_reference_i) {
        len = 2 + (int)pc[1];
    }
    if (len <= 0 || (size_t)len > remain)
        *ok = 0;
    return len;
}

/* Opcode whitelist for the v1 subset.  Every instruction of the whole
 * bytecode is checked against this, including branches that a given
 * subject never reaches. */
static int lin_opcode_accepted(int op)
{
    switch (op) {
    case LRE_LIN_OP_char:
    case LRE_LIN_OP_dot:
    case LRE_LIN_OP_any:
    case LRE_LIN_OP_space:
    case LRE_LIN_OP_not_space:
    case LRE_LIN_OP_line_start:
    case LRE_LIN_OP_line_end:
    case LRE_LIN_OP_goto:
    case LRE_LIN_OP_split_goto_first:
    case LRE_LIN_OP_split_next_first:
    case LRE_LIN_OP_match:
    case LRE_LIN_OP_save_start:
    case LRE_LIN_OP_save_end:
    case LRE_LIN_OP_save_reset:
    case LRE_LIN_OP_loop_check_adv_split_goto_first:
    case LRE_LIN_OP_loop_check_adv_split_next_first:
    case LRE_LIN_OP_set_i32:
    case LRE_LIN_OP_range:
    case LRE_LIN_OP_set_char_pos:
    case LRE_LIN_OP_check_advance:
        return 1;
    default:
        return 0;
    }
}

/* Cycle-safe epsilon-only reachability between two plan states.
 * Consumer states have no epsilon outgoing edge; splits may take either
 * ordered branch (nullability is existential over alternatives). */
static int lin_eps_reaches(const LRELinear *p, int from, int to,
                           int *mark, int stamp, int *stack)
{
    int sp = 0;
    if (from == to)
        return 1;
    stack[sp++] = from;
    mark[from] = stamp;
    while (sp > 0) {
        int s = stack[--sp];
        const LState *st = &p->st[s];
        int edges[2], ne = 0, i;
        if (st->kind == LS_SPLIT) {
            edges[ne++] = st->e0;
            edges[ne++] = st->e1;
        } else if (st->kind != LS_MATCH &&
                   st->kind != LS_CHAR && st->kind != LS_DOT &&
                   st->kind != LS_ANY && st->kind != LS_SPACE &&
                   st->kind != LS_NOT_SPACE && st->kind != LS_RANGE) {
            edges[ne++] = st->next;
        }
        for (i = 0; i < ne; ++i) {
            int t = edges[i];
            if (t < 0 || t >= p->M)
                continue;
            if (t == to)
                return 1;
            if (mark[t] != stamp) {
                mark[t] = stamp;
                stack[sp++] = t;
            }
        }
    }
    return 0;
}

void lre_linear_free(LRELinear *plan)
{
    int i;
    if (!plan)
        return;
    if (plan->st) {
        for (i = 0; i < plan->M; ++i)
            lin_free(plan, plan->st[i].rmask);
        lin_free(plan, plan->st);
    }
    lin_free(plan, plan->eval_order);
    lin_free(plan, plan->bc);
    lre_realloc(plan->opaque, plan, 0);
}

LRELinear *lre_linear_prepare(const uint8_t *bc, size_t bc_len,
                             void *opaque, int *status)
{
    LRELinear *p = NULL;
    int *offmap = NULL;
    int *indeg = NULL, *queue = NULL, *mark = NULL, *dfsstack = NULL;
    int pos, M = 0, i;
    int local_status = -3;

    if (status)
        *status = -3;
    if (!status || !bc || bc_len < 8 || bc_len > 0x7fffffffu)
        goto fail;

    /* No flags: the v1 path only serves the ordinary 8-bit no-flags
     * entry.  This also rejects named-group trailers (flag bit 7). */
    if ((bc[0] | ((unsigned)bc[1] << 8)) != 0)
        goto fail;
    {
        int G = bc[2];
        if (G < 1 || G > 255)
            goto fail;
    }

    p = (LRELinear *)lre_realloc(opaque, NULL, sizeof(*p));
    if (!p) {
        local_status = -1;
        goto fail;
    }
    memset(p, 0, sizeof(*p));
    p->opaque = opaque;
    p->G = bc[2];
    p->bc_len = bc_len;

    p->bc = (uint8_t *)lre_realloc(opaque, NULL, bc_len);
    if (!p->bc) {
        local_status = -1;
        goto fail;
    }
    memcpy(p->bc, bc, bc_len);

    offmap = (int *)lre_realloc(opaque, NULL, bc_len * sizeof(int));
    if (!offmap) {
        local_status = -1;
        goto fail;
    }
    for (i = 0; (size_t)i < bc_len; ++i)
        offmap[i] = -1;

    /* Pass 1: walk the instruction stream, map every instruction start
     * offset to its ordinal state id and count M. */
    pos = 8;
    while ((size_t)pos < bc_len) {
        int op = bc[pos];
        int ok;
        int len = lin_insn_len(op, bc + pos, bc_len - (size_t)pos, &ok);
        if (!ok || pos + len > (int)bc_len)
            goto fail;
        offmap[pos] = M++;
        pos += len;
    }
    if (pos != (int)bc_len || M <= 0)
        goto fail;
    p->M = M;

    p->st = (LState *)lre_realloc(opaque, NULL, (size_t)M * sizeof(LState));
    if (!p->st) {
        local_status = -1;
        goto fail;
    }
    memset(p->st, 0, (size_t)M * sizeof(LState));
    for (i = 0; i < M; ++i) {
        p->st[i].kind = LS_IDENTITY;
        p->st[i].next = -1;
        p->st[i].e0 = p->st[i].e1 = -1;
        p->st[i].jt = -1;
        p->st[i].group = -1;
        p->st[i].lo = p->st[i].hi = -1;
        p->st[i].reg = -1;
    }

    /* Pass 2: decode every instruction into a plan state and resolve
     * all jump targets through offmap.  The whitelist check here walks
     * the complete bytecode, so an unsupported construct in an
     * untaken branch still rejects the plan. */
    pos = 8;
    i = 0;
    while ((size_t)pos < bc_len) {
        int op = bc[pos];
        int ok;
        int len = lin_insn_len(op, bc + pos, bc_len - (size_t)pos, &ok);
        LState *s;
        int target_off, tstate;
        if (!ok)
            goto fail;
        if (!lin_opcode_accepted(op))
            goto fail;
        s = &p->st[i];
        s->op = op;
        s->next = i + 1 < M ? i + 1 : -1;

        switch (op) {
        case LRE_LIN_OP_char:
            s->kind = LS_CHAR;
            s->ch = lin_u16(bc + pos + 1);
            break;
        case LRE_LIN_OP_dot:
            s->kind = LS_DOT;
            break;
        case LRE_LIN_OP_any:
            s->kind = LS_ANY;
            break;
        case LRE_LIN_OP_space:
            s->kind = LS_SPACE;
            break;
        case LRE_LIN_OP_not_space:
            s->kind = LS_NOT_SPACE;
            break;
        case LRE_LIN_OP_line_start:
            s->kind = LS_ANCHOR_START;
            break;
        case LRE_LIN_OP_line_end:
            s->kind = LS_ANCHOR_END;
            break;
        case LRE_LIN_OP_goto:
            s->kind = LS_GOTO;
            target_off = pos + len + lin_i32(bc + pos + 1);
            if (target_off < 8 || (size_t)target_off >= bc_len ||
                offmap[target_off] < 0)
                goto fail;
            s->next = offmap[target_off];
            s->jt = s->next;
            break;
        case LRE_LIN_OP_split_goto_first:
        case LRE_LIN_OP_split_next_first: {
            int fall = i + 1 < M ? i + 1 : -1;
            target_off = pos + len + lin_i32(bc + pos + 1);
            if (target_off < 8 || (size_t)target_off >= bc_len ||
                offmap[target_off] < 0)
                goto fail;
            tstate = offmap[target_off];
            s->kind = LS_SPLIT;
            s->jt = tstate;
            if (op == LRE_LIN_OP_split_goto_first) {
                /* main path jumps to the target first; the fallthrough
                 * is the saved backtrack alternative. */
                s->e0 = tstate;
                s->e1 = fall;
            } else {
                /* fallthrough (first/left branch) is preferred. */
                s->e0 = fall;
                s->e1 = tstate;
            }
            break;
        }
        case LRE_LIN_OP_match:
            s->kind = LS_MATCH;
            s->next = -1;
            break;
        case LRE_LIN_OP_save_start:
            s->kind = LS_SAVE_START;
            s->group = bc[pos + 1];
            if (s->group >= p->G)
                goto fail;
            break;
        case LRE_LIN_OP_save_end:
            s->kind = LS_SAVE_END;
            s->group = bc[pos + 1];
            if (s->group >= p->G)
                goto fail;
            break;
        case LRE_LIN_OP_save_reset:
            s->kind = LS_SAVE_RESET;
            s->lo = bc[pos + 1];
            s->hi = bc[pos + 2];
            if (s->lo > s->hi || s->hi >= p->G)
                goto fail;
            break;
        case LRE_LIN_OP_set_i32:
            s->kind = LS_IDENTITY;
            s->reg = bc[pos + 1];
            break;
        case LRE_LIN_OP_set_char_pos:
            s->kind = LS_IDENTITY;
            s->reg = bc[pos + 1];
            break;
        case LRE_LIN_OP_check_advance:
            s->kind = LS_IDENTITY;
            s->reg = bc[pos + 1];
            break;
        case LRE_LIN_OP_range: {
            unsigned n = lin_u16(bc + pos + 1);
            unsigned k;
            s->kind = LS_RANGE;
            s->rmask = (uint8_t *)lre_realloc(opaque, NULL, 256);
            if (!s->rmask) {
                local_status = -1;
                goto fail;
            }
            memset(s->rmask, 0, 256);
            for (k = 0; k < n; ++k) {
                uint16_t low = lin_u16(bc + pos + 3 + 4 * (int)k);
                uint16_t high = lin_u16(bc + pos + 3 + 4 * (int)k + 2);
                int c;
                for (c = 0; c < 256; ++c) {
                    if (c >= low && (high == 0xffffu || c <= high))
                        s->rmask[c] = 1;
                }
            }
            break;
        }
        case LRE_LIN_OP_loop_check_adv_split_goto_first:
        case LRE_LIN_OP_loop_check_adv_split_next_first: {
            uint32_t limit = (uint32_t)lin_i32(bc + pos + 2);
            int fall = i + 1 < M ? i + 1 : -1;
            /* Only the compiler's INT32_MAX sentinel unbounded "+"
             * form (quant_min == 1, limit == INT32_MAX-1) is lowered to
             * a plain ordered choice.  Finite counted loops keep a
             * retained finite count and are unsupported. */
            if (limit != 0x7ffffffeu)
                goto fail;
            s->reg = bc[pos + 1];
            target_off = pos + len + lin_i32(bc + pos + 6);
            if (target_off < 8 || (size_t)target_off >= bc_len ||
                offmap[target_off] < 0)
                goto fail;
            tstate = offmap[target_off];
            s->kind = LS_SPLIT;
            s->jt = tstate;
            if (op == LRE_LIN_OP_loop_check_adv_split_goto_first) {
                /* greedy: repeat body (target prologue) preferred */
                s->e0 = tstate;
                s->e1 = fall;
            } else {
                /* lazy: exit (fallthrough) preferred */
                s->e0 = fall;
                s->e1 = tstate;
            }
            break;
        }
        default:
            goto fail;
        }
        pos += len;
        ++i;
    }
    if (i != M || pos != (int)bc_len)
        goto fail;

    /* Scratch for the prepare-time nullability reachability queries. */
    mark = (int *)lre_realloc(opaque, NULL, (size_t)M * sizeof(int));
    dfsstack = (int *)lre_realloc(opaque, NULL, (size_t)M * sizeof(int));
    if (!mark || !dfsstack) {
        local_status = -1;
        goto fail;
    }
    for (i = 0; i < M; ++i)
        mark[i] = 0;

    /* Nullability of every quantified body.  The supported templates
     * are recognized from the compiler's fixed scaffolding; a zero
     * consuming-byte epsilon path from the body entry to the body end
     * means the quantified body can match empty and is rejected. */
    {
        int stamp = 0;
        for (i = 0; i < M; ++i) {
            LState *s = &p->st[i];
            int from = -1, to = -1;
            ++stamp;
            if (s->op == LRE_LIN_OP_loop_check_adv_split_goto_first ||
                s->op == LRE_LIN_OP_loop_check_adv_split_next_first) {
                /* Kind C: sentinel "+" progress loop.  The repeat target
                 * is the set_char_pos prologue; the body proper starts
                 * after it.  Completion is the loop decision itself. */
                from = s->jt;
                if (from >= 0 && p->st[from].op == LRE_LIN_OP_set_char_pos)
                    from = p->st[from].next;
                to = i;
            } else if ((s->op == LRE_LIN_OP_split_goto_first ||
                       s->op == LRE_LIN_OP_split_next_first) &&
                       s->jt >= 0 && s->jt < i) {
                /* Kind B: suffix "+" split with a backward body target
                 * (the no-progress-check proven-advancing form). */
                from = s->jt;
                to = i;
            } else if ((s->op == LRE_LIN_OP_split_goto_first ||
                       s->op == LRE_LIN_OP_split_next_first) &&
                       i + 1 < M &&
                       p->st[i + 1].op == LRE_LIN_OP_set_char_pos) {
                /* Kind A: prefix "*" / "?" template with the conservative
                 * progress check.  Body starts after set_char_pos; the
                 * matching check_advance shares the register slot. */
                int setcp = i + 1;
                int chk = -1, j;
                from = p->st[setcp].next;
                for (j = setcp + 1; j < M; ++j) {
                    if (p->st[j].op == LRE_LIN_OP_check_advance &&
                        p->st[j].reg == p->st[setcp].reg) {
                        chk = j;
                        break;
                    }
                }
                to = chk;
            }
            if (from >= 0 && to >= 0 &&
                lin_eps_reaches(p, from, to, mark, stamp, dfsstack))
                goto fail;
        }
    }

    /* Topological order of the epsilon graph.  Every accepted plan has
     * an acyclic epsilon graph: all repetition cycles cross a consuming
     * instruction because quantified bodies are non-nullable.  A cycle
     * here is a retained nullable repetition (or an unlowered construct)
     * and is reported unsupported. */
    indeg = (int *)lre_realloc(opaque, NULL, (size_t)M * sizeof(int));
    queue = (int *)lre_realloc(opaque, NULL, (size_t)M * sizeof(int));
    p->eval_order = (int *)lre_realloc(opaque, NULL, (size_t)M * sizeof(int));
    if (!indeg || !queue || !p->eval_order) {
        local_status = -1;
        goto fail;
    }
    memset(indeg, 0, (size_t)M * sizeof(int));
    for (i = 0; i < M; ++i) {
        LState *s = &p->st[i];
        int edges[2], ne = 0, k;
        if (s->kind == LS_SPLIT) {
            edges[ne++] = s->e0;
            edges[ne++] = s->e1;
        } else if (s->kind != LS_MATCH &&
                   s->kind != LS_CHAR && s->kind != LS_DOT &&
                   s->kind != LS_ANY && s->kind != LS_SPACE &&
                   s->kind != LS_NOT_SPACE && s->kind != LS_RANGE) {
            edges[ne++] = s->next;
        }
        for (k = 0; k < ne; ++k) {
            int t = edges[k];
            if (t >= 0 && t < M)
                ++indeg[t];
        }
    }
    {
        int qh = 0, qt = 0, done = 0;
        for (i = 0; i < M; ++i)
            if (indeg[i] == 0)
                queue[qt++] = i;
        while (qh < qt) {
            int s = queue[qh++];
            LState *st = &p->st[s];
            int edges[2], ne = 0, k;
            p->eval_order[done++] = s;
            if (st->kind == LS_SPLIT) {
                edges[ne++] = st->e0;
                edges[ne++] = st->e1;
            } else if (st->kind != LS_MATCH &&
                       st->kind != LS_CHAR && st->kind != LS_DOT &&
                       st->kind != LS_ANY && st->kind != LS_SPACE &&
                       st->kind != LS_NOT_SPACE && st->kind != LS_RANGE) {
                edges[ne++] = st->next;
            }
            for (k = 0; k < ne; ++k) {
                int t = edges[k];
                if (t >= 0 && t < M && --indeg[t] == 0)
                    queue[qt++] = t;
            }
        }
        if (done != M)
            goto fail;
        /* Reverse so evaluation visits epsilon successors first. */
        for (i = 0; i < M / 2; ++i) {
            int tmp = p->eval_order[i];
            p->eval_order[i] = p->eval_order[M - 1 - i];
            p->eval_order[M - 1 - i] = tmp;
        }
    }

    lin_free(p, offmap);
    lin_free(p, indeg);
    lin_free(p, queue);
    lin_free(p, mark);
    lin_free(p, dfsstack);
    if (status)
        *status = 0;
    return p;

fail:
    if (status)
        *status = local_status;
    lin_free(p, offmap);
    lin_free(p, indeg);
    lin_free(p, queue);
    lin_free(p, mark);
    lin_free(p, dfsstack);
    lre_linear_free(p);
    return NULL;
}

/* ---- execution ------------------------------------------------------- */

typedef struct {
    uint8_t *ok;       /* M flags */
    int32_t *cap;      /* M * 2G offsets, -1 = no value */
    uint8_t *mask;     /* M * 2G written-by-suffix masks */
} LinLayer;

static int lin_layer_alloc(void *opaque, int M, int G, LinLayer *l)
{
    l->ok = (uint8_t *)lre_realloc(opaque, NULL, (size_t)M);
    l->cap = (int32_t *)lre_realloc(opaque, NULL,
                                    (size_t)M * 2u * (size_t)G * sizeof(int32_t));
    l->mask = (uint8_t *)lre_realloc(opaque, NULL,
                                     (size_t)M * 2u * (size_t)G);
    if (!l->ok || !l->cap || !l->mask)
        return -1;
    return 0;
}

static void lin_layer_free(void *opaque, LinLayer *l)
{
    lre_realloc(opaque, l->ok, 0);
    lre_realloc(opaque, l->cap, 0);
    lre_realloc(opaque, l->mask, 0);
}

static void lin_copy_result(LinLayer *dst, int ds, const LinLayer *src, int ss, int G)
{
    int n = 2 * G;
    dst->ok[ds] = src->ok[ss];
    memcpy(dst->cap + (size_t)ds * n, src->cap + (size_t)ss * n,
           (size_t)n * sizeof(int32_t));
    memcpy(dst->mask + (size_t)ds * n, src->mask + (size_t)ss * n, (size_t)n);
}

static void lin_clear_result(LinLayer *dst, int ds, int G)
{
    int k, n = 2 * G;
    dst->ok[ds] = 0;
    for (k = 0; k < n; ++k) {
        dst->cap[(size_t)ds * n + k] = -1;
        dst->mask[(size_t)ds * n + k] = 0;
    }
}

/* A save/reset writes BEFORE the already-computed suffix.  The suffix's
 * own later writes win; only slots the suffix never wrote take this
 * state's value. */
static void lin_apply_write(LinLayer *cur, int s, int slot, int32_t value, int G)
{
    size_t idx = (size_t)s * 2u * (size_t)G + (size_t)slot;
    if (!cur->mask[idx]) {
        cur->mask[idx] = 1;
        cur->cap[idx] = value;
    }
}

static int lin_byte_matches(const LState *st, uint8_t c)
{
    switch (st->kind) {
    case LS_CHAR:
        return (uint32_t)c == st->ch;
    case LS_DOT:
        return c != '\n' && c != '\r';
    case LS_ANY:
        return 1;
    case LS_SPACE:
        return lre_is_space((uint32_t)c) != 0;
    case LS_NOT_SPACE:
        return lre_is_space((uint32_t)c) == 0;
    case LS_RANGE:
        return st->rmask[c] != 0;
    default:
        return 0;
    }
}

/* Evaluate every plan state at one text position p.  nxt is the fully
 * evaluated layer for p+1 (NULL only for the terminal p==length layer,
 * where every consumer fails).  Returns 0 on success, -2 on timeout. */
static int lin_compute_layer(const LRELinear *p, int ppos, int text_len,
                             const uint8_t *text, const LinLayer *nxt,
                             LinLayer *cur, LRELinearStats *stats,
                             int *poll_left)
{
    int G = p->G, M = p->M;
    int oi;
    int live = 0;

    for (oi = 0; oi < M; ++oi) {
        int s = p->eval_order[oi];
        const LState *st = &p->st[s];
        int n = 2 * G;
        int ok = 0;

        ++stats->state_visits;
        if (--*poll_left <= 0) {
            *poll_left = LRE_LIN_POLL_EVERY;
            if (lre_check_timeout(p->opaque))
                return -2;
        }

        switch (st->kind) {
        case LS_MATCH:
            cur->ok[s] = 1;
            {
                int k;
                for (k = 0; k < n; ++k) {
                    cur->cap[(size_t)s * n + k] = -1;
                    cur->mask[(size_t)s * n + k] = 0;
                }
            }
            ok = 1;
            break;

        case LS_CHAR:
        case LS_DOT:
        case LS_ANY:
        case LS_SPACE:
        case LS_NOT_SPACE:
        case LS_RANGE:
            if (ppos < text_len && lin_byte_matches(st, text[ppos]) && nxt) {
                int t = st->next;
                if (t >= 0 && t < M) {
                    lin_copy_result(cur, s, nxt, t, G);
                    ok = cur->ok[s];
                } else {
                    lin_clear_result(cur, s, G);
                }
            } else {
                lin_clear_result(cur, s, G);
            }
            break;

        case LS_ANCHOR_START:
            if (ppos == 0 && st->next >= 0) {
                lin_copy_result(cur, s, cur, st->next, G);
                ok = cur->ok[s];
            } else {
                lin_clear_result(cur, s, G);
            }
            break;

        case LS_ANCHOR_END:
            /* REOP_line_end (no MULTILINE flag) succeeds only at the
             * end of the whole buffer; the line-terminator lookahead is
             * exclusive to REOP_line_end_m, which is rejected. */
            if (ppos == text_len && st->next >= 0) {
                lin_copy_result(cur, s, cur, st->next, G);
                ok = cur->ok[s];
            } else {
                lin_clear_result(cur, s, G);
            }
            break;

        case LS_SAVE_START:
        case LS_SAVE_END:
            if (st->next >= 0 && cur->ok[st->next]) {
                lin_copy_result(cur, s, cur, st->next, G);
                lin_apply_write(cur, s, 2 * st->group +
                                 (st->kind == LS_SAVE_END ? 1 : 0),
                                 (int32_t)ppos, G);
                ok = 1;
            } else {
                lin_clear_result(cur, s, G);
            }
            break;

        case LS_SAVE_RESET:
            if (st->next >= 0 && cur->ok[st->next]) {
                int g;
                lin_copy_result(cur, s, cur, st->next, G);
                for (g = st->lo; g <= st->hi; ++g) {
                    lin_apply_write(cur, s, 2 * g, -1, G);
                    lin_apply_write(cur, s, 2 * g + 1, -1, G);
                }
                ok = 1;
            } else {
                lin_clear_result(cur, s, G);
            }
            break;

        case LS_GOTO:
        case LS_IDENTITY:
            if (st->next >= 0 && cur->ok[st->next]) {
                lin_copy_result(cur, s, cur, st->next, G);
                ok = 1;
            } else {
                lin_clear_result(cur, s, G);
            }
            break;

        case LS_SPLIT: {
            int e;
            lin_clear_result(cur, s, G);
            for (e = 0; e < 2; ++e) {
                int t = e == 0 ? st->e0 : st->e1;
                if (t >= 0 && t < M && cur->ok[t]) {
                    lin_copy_result(cur, s, cur, t, G);
                    ok = 1;
                    break;
                }
            }
            break;
        }
        }

        cur->ok[s] = (uint8_t)ok;
        if (ok)
            ++live;
    }

    if ((uint64_t)live > stats->peak_threads)
        stats->peak_threads = (uint64_t)live;
    return 0;
}

int lre_linear_exec(const LRELinear *plan, uint8_t **capture,
                    const uint8_t *text, int cindex, int length,
                    LRELinearStats *stats)
{
    static const uint8_t empty_view[1] = {0};
    LinLayer l0, l1;
    LinLayer *nxt, *cur, *res;
    const uint8_t *base;
    int G, M, p, poll_left = LRE_LIN_POLL_EVERY;
    int rc = 0, ret = 0, g;

    if (!stats)
        return -4;
    memset(stats, 0, sizeof(*stats));
    if (plan)
        stats->program_states = (uint64_t)plan->M;

    if (!plan || !capture)
        return -4;
    if (length < 0 || cindex < 0 || cindex > length) {
        for (g = 0; g < plan->G * 2; ++g)
            capture[g] = NULL;
        return -4;
    }
    if (text == NULL && length != 0)
        return -4;

    G = plan->G;
    M = plan->M;
    base = text ? text : empty_view;

    for (g = 0; g < 2 * G; ++g)
        capture[g] = NULL;

    memset(&l0, 0, sizeof(l0));
    memset(&l1, 0, sizeof(l1));
    if (lin_layer_alloc(plan->opaque, M, G, &l0) ||
        lin_layer_alloc(plan->opaque, M, G, &l1)) {
        lin_layer_free(plan->opaque, &l0);
        lin_layer_free(plan->opaque, &l1);
        for (g = 0; g < 2 * G; ++g)
            capture[g] = NULL;
        return -1;
    }
    /* Two full layers of M * 2G offset cells are simultaneously live. */
    stats->peak_capture_cells = (uint64_t)2u * (uint64_t)M * 2u * (uint64_t)G;

    /* Terminal layer p == length: every consumer is at end of input. */
    rc = lin_compute_layer(plan, length, length, base, NULL, &l0,
                            stats, &poll_left);
    if (rc)
        goto out;

    nxt = &l0;
    cur = &l1;
    for (p = length - 1; p >= cindex; --p) {
        rc = lin_compute_layer(plan, p, length, base, nxt, cur,
                               stats, &poll_left);
        if (rc)
            goto out;
        {
            LinLayer *tmp = nxt;
            nxt = cur;
            cur = tmp;
        }
    }
    res = nxt;

    if (res->ok[0]) {
        int n = 2 * G;
        for (g = 0; g < G; ++g) {
            size_t i0 = (size_t)0 * n + 2 * g;
            size_t i1 = i0 + 1;
            if (res->mask[i0] && res->cap[i0] >= 0)
                capture[2 * g] = (uint8_t *)base + res->cap[i0];
            else
                capture[2 * g] = NULL;
            if (res->mask[i1] && res->cap[i1] >= 0)
                capture[2 * g + 1] = (uint8_t *)base + res->cap[i1];
            else
                capture[2 * g + 1] = NULL;
        }
        ret = 1;
    } else {
        for (g = 0; g < 2 * G; ++g)
            capture[g] = NULL;
        ret = 0;
    }

out:
    lin_layer_free(plan->opaque, &l0);
    lin_layer_free(plan->opaque, &l1);
    if (rc == -2) {
        for (g = 0; g < 2 * G; ++g)
            capture[g] = NULL;
        return -2;
    }
    return ret;
}

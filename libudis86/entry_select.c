/* libudis86/entry_select.c
 *
 * Entry-point selection for overlapping x86-64 decodings.
 *
 * For every candidate offset this file builds the complete direct
 * control-flow closure using ud_disassemble()'s structured results,
 * detects intra-root interval overlaps, builds the pairwise conflict
 * graph between valid roots and then exhaustively (at most 24 roots)
 * chooses the maximum-weight compatible set that contains every required
 * root.  Ties are broken by the offset-ascending selected bit vector with
 * 1 preferred at the first difference.
 *
 * The decoding/control-flow rules implemented here are exactly those of
 * task_support/entry-api.md and the task prompt; no machine code is ever
 * executed and no indirect target is inferred.
 */
#include "entry_select.h"
#include "udis86.h"

#include <stdlib.h>
#include <string.h>

#define UES_MAX_ROOTS  24u
#define UES_MAX_SIZE   65536u

/* Internal classification of a decoded start. */
enum ues_class {
    UES_ORDINARY = 0,
    UES_JMP_DIRECT,
    UES_BRANCH,       /* Jcc / LOOP* / JCXZ family */
    UES_CALL_DIRECT,
    UES_TERMINAL,
    UES_JMP_INDIRECT,
    UES_CALL_INDIRECT,
    UES_UNSUPPORTED,
    UES_INVALID
};

/* One decoded instruction cached per buffer offset (a start decodes
 * deterministically in 64-bit mode, so every root reuses the cache). */
struct ues_dec {
    unsigned char  seen;
    unsigned char  ok;        /* mnemonic != UD_Iinvalid */
    unsigned char  cls;       /* enum ues_class */
    unsigned char  fault;     /* enum ud_entry_fault_kind */
    unsigned       len;
    int            mnemonic;
    int64_t        target;   /* computed relative target (direct transfers) */
};

/* An edge as discovered inside one root closure. */
struct ues_redge {
    size_t  from;
    int64_t to;
    int     kind;
};

/* Per-root closure analysis. */
struct ues_rc {
    size_t          idx;
    size_t          off;

    int             state;      /* 0 = clean, 1 = fault, 2 = self overlap */
    int             fault;      /* enum ud_entry_fault_kind */
    size_t          fault_insn;
    int64_t         fault_target;

    size_t         *nodes;      /* distinct instruction starts, sorted later */
    size_t          nn;
    size_t          ncap;

    struct ues_redge *edges;    /* sorted later by (from,to,kind) */
    size_t          ne;
    size_t          ecap;

    /* Discovery tree used to reconstruct verifiable root->insn paths. */
    int            *par;         /* parent start offset, -1 = unvisited;
                                   root stores -2 */
    unsigned char  *pkind;      /* edge kind from par to this node */

    size_t          ov_a;       /* self-overlap pair starts */
    size_t          ov_b;
};

/* First conflicting instruction pair between two valid roots. */
struct ues_cwpair {
    int     found;
    int     a;
    int     b;
    size_t  ia;
    size_t  ib;
    size_t  lo;
    size_t  hi;
};

struct ues_ctx {
    const uint8_t                  *code;
    size_t                          size;
    const struct ud_entry_candidate *roots;
    size_t                          n;
    ud_t                            ud;
    struct ues_dec                 *dec;
    struct ues_rc                  *rcs;
    struct ues_cwpair             *cw; /* n*n, indexed [a*n+b] */
};

/* ------------------------------------------------------------------ */
/* small helpers                                                       */
/* ------------------------------------------------------------------ */

static int ues_grow_size(size_t **arr, size_t *cap, size_t need)
{
    if (need <= *cap) {
        return 0;
    }
    {
        size_t nc = *cap ? *cap * 2 : 16;
        size_t *np;
        if (nc < need) {
            nc = need;
        }
        np = (size_t *) realloc(*arr, nc * sizeof(size_t));
        if (!np) {
            return -1;
        }
        *arr = np;
        *cap = nc;
    }
    return 0;
}

static int ues_grow_edge(struct ues_redge **arr, size_t *cap, size_t need)
{
    if (need <= *cap) {
        return 0;
    }
    {
        size_t nc = *cap ? *cap * 2 : 16;
        struct ues_redge *np;
        if (nc < need) {
            nc = need;
        }
        np = (struct ues_redge *) realloc(*arr, nc * sizeof(struct ues_redge));
        if (!np) {
            return -1;
        }
        *arr = np;
        *cap = nc;
    }
    return 0;
}

static int ues_cmp_size(const void *a, const void *b)
{
    size_t x = *(const size_t *) a;
    size_t y = *(const size_t *) b;
    return (x > y) - (x < y);
}

static int ues_cmp_redge(const void *a, const void *b)
{
    const struct ues_redge *x = (const struct ues_redge *) a;
    const struct ues_redge *y = (const struct ues_redge *) b;
    if (x->from != y->from) {
        return (x->from > y->from) - (x->from < y->from);
    }
    if (x->to != y->to) {
        return (x->to > y->to) - (x->to < y->to);
    }
    if (x->kind != y->kind) {
        return (x->kind > y->kind) - (x->kind < y->kind);
    }
    return 0;
}

static int ues_cmp_pubedge(const void *a, const void *b)
{
    const struct ud_entry_edge *x = (const struct ud_entry_edge *) a;
    const struct ud_entry_edge *y = (const struct ud_entry_edge *) b;
    if (x->from != y->from) {
        return (x->from > y->from) - (x->from < y->from);
    }
    if (x->to != y->to) {
        return (x->to > y->to) - (x->to < y->to);
    }
    if (x->kind != y->kind) {
        return (x->kind > y->kind) - (x->kind < y->kind);
    }
    return 0;
}

static int ues_grow_edge_pub(struct ud_entry_edge **arr, size_t *cap,
                             size_t need)
{
    if (need <= *cap) {
        return 0;
    }
    {
        size_t nc = *cap ? *cap * 2 : 16;
        struct ud_entry_edge *np;
        if (nc < need) {
            nc = need;
        }
        np = (struct ud_entry_edge *) realloc(
                 *arr, nc * sizeof(struct ud_entry_edge));
        if (!np) {
            return -1;
        }
        *arr = np;
        *cap = nc;
    }
    return 0;
}

/* Count trailing zero bits of a nonzero 32-bit mask (portable C99). */
static int ues_ctz32(uint32_t x)
{
    int n = 0;
    while ((x & 1u) == 0) {
        x >>= 1;
        ++n;
    }
    return n;
}

static int ues_in_range(const struct ues_ctx *c, int64_t t)
{
    return t >= 0 && (uint64_t) t < (uint64_t) c->size;
}

/* Sign-extend the displacement according to the encoded operand width
 * (8/16/32 bits), then add the end of the instruction (pc after decode). */
static int64_t ues_rel_target(size_t insn_off, unsigned insn_len,
                               const struct ud_operand *op)
{
    int64_t disp;
    switch (op->size) {
    case 8:
        disp = (int64_t) op->lval.sbyte;
        break;
    case 16:
        disp = (int64_t) op->lval.sword;
        break;
    case 32:
    default:
        disp = (int64_t) op->lval.sdword;
        break;
    }
    return (int64_t) (insn_off + (size_t) insn_len) + disp;
}

/* ------------------------------------------------------------------ */
/* decoding + classification (one ud_disassemble per distinct start)  */
/* ------------------------------------------------------------------ */

static void ues_decode_at(struct ues_ctx *c, size_t p)
{
    struct ues_dec *d = &c->dec[p];
    ud_t *u = &c->ud;
    const struct ud_operand *op0;
    int m;

    if (d->seen) {
        return;
    }
    d->seen = 1;

    ud_set_mode(u, 64);
    ud_set_pc(u, (uint64_t) p);
    ud_set_input_buffer(u, c->code + p, c->size - p);
    d->len = ud_disassemble(u);
    m = (int) ud_insn_mnemonic(u);
    d->mnemonic = m;

    if (m == UD_Iinvalid) {
        d->ok = 0;
        d->cls = UES_INVALID;
        d->fault = ud_input_end(u) ? UD_FAULT_TRUNCATED
                                   : UD_FAULT_INVALID;
        return;
    }
    d->ok = 1;
    d->fault = UD_FAULT_NONE;
    op0 = ud_insn_opr(u, 0);

    switch (m) {
    case UD_Iret:
    case UD_Iretf:
    case UD_Iint3:
    case UD_Iud2:
    case UD_Ihlt:
        d->cls = UES_TERMINAL;
        return;

    case UD_Ijmp:
        if (op0 != NULL && op0->type == UD_OP_JIMM) {
            d->cls = UES_JMP_DIRECT;
            d->target = ues_rel_target(p, d->len, op0);
            return;
        }
        if (op0 != NULL && op0->type == UD_OP_PTR) {
            d->cls = UES_UNSUPPORTED;
            d->fault = UD_FAULT_UNSUPPORTED;
            return;
        }
        if (u->br_far) {
            /* FF /5 far indirect JMP (m16:32 / m16:64). */
            d->cls = UES_UNSUPPORTED;
            d->fault = UD_FAULT_UNSUPPORTED;
            return;
        }
        d->cls = UES_JMP_INDIRECT;
        return;

    case UD_Icall:
        if (op0 != NULL && op0->type == UD_OP_JIMM) {
            d->cls = UES_CALL_DIRECT;
            d->target = ues_rel_target(p, d->len, op0);
            return;
        }
        if (op0 != NULL && op0->type == UD_OP_PTR) {
            d->cls = UES_UNSUPPORTED;
            d->fault = UD_FAULT_UNSUPPORTED;
            return;
        }
        if (u->br_far) {
            /* FF /3 far indirect CALL. */
            d->cls = UES_UNSUPPORTED;
            d->fault = UD_FAULT_UNSUPPORTED;
            return;
        }
        d->cls = UES_CALL_INDIRECT;
        return;

    case UD_Ija:
    case UD_Ijae:
    case UD_Ijb:
    case UD_Ijbe:
    case UD_Ijg:
    case UD_Ijge:
    case UD_Ijl:
    case UD_Ijle:
    case UD_Ijno:
    case UD_Ijnp:
    case UD_Ijns:
    case UD_Ijnz:
    case UD_Ijo:
    case UD_Ijp:
    case UD_Ijs:
    case UD_Ijz:
    case UD_Iloop:
    case UD_Iloope:
    case UD_Iloopne:
    case UD_Ijcxz:
    case UD_Ijecxz:
    case UD_Ijrcxz:
        d->cls = UES_BRANCH;
        if (op0 != NULL && op0->type == UD_OP_JIMM) {
            d->target = ues_rel_target(p, d->len, op0);
        } else {
            d->cls = UES_UNSUPPORTED;
            d->fault = UD_FAULT_UNSUPPORTED;
        }
        return;

    case UD_Iint:
    case UD_Iint1:
    case UD_Iinto:
    case UD_Iiretw:
    case UD_Iiretd:
    case UD_Iiretq:
    case UD_Isyscall:
    case UD_Isysenter:
    case UD_Isysexit:
    case UD_Isysret:
        d->cls = UES_UNSUPPORTED;
        d->fault = UD_FAULT_UNSUPPORTED;
        return;

    default:
        /* Anything else does not transfer control in this scope. */
        d->cls = UES_ORDINARY;
        return;
    }
}

/* ------------------------------------------------------------------ */
/* per-root closure traversal                                          */
/* ------------------------------------------------------------------ */

static void ues_rc_fail(struct ues_rc *r, int fault, size_t insn,
                        int64_t target)
{
    r->state = 1;
    r->fault = fault;
    r->fault_insn = insn;
    r->fault_target = target;
}

static int ues_rc_add_node(struct ues_rc *r, size_t off)
{
    if (ues_grow_size(&r->nodes, &r->ncap, r->nn + 1) != 0) {
        return -1;
    }
    r->nodes[r->nn++] = off;
    return 0;
}

static int ues_rc_add_edge(struct ues_rc *r, size_t from, int64_t to,
                           int kind)
{
    if (ues_grow_edge(&r->edges, &r->ecap, r->ne + 1) != 0) {
        return -1;
    }
    r->edges[r->ne].from = from;
    r->edges[r->ne].to = to;
    r->edges[r->ne].kind = kind;
    r->ne++;
    return 0;
}

/* Discover a successor start (already range-checked) under the root's
 * discovery tree.  Returns 1 if newly pushed, 0 if already visited,
 * -1 on allocation failure. */
static int ues_rc_discover(struct ues_rc *r, size_t parent, size_t q,
                           int kind, size_t *stack, size_t *sp)
{
    if (r->par[q] != -1) {
        return 0;
    }
    r->par[q] = (int) parent;
    r->pkind[q] = (unsigned char) kind;
    if (ues_rc_add_node(r, q) != 0) {
        return -1;
    }
    stack[(*sp)++] = q;
    return 1;
}

static int ues_build_closure(struct ues_ctx *c, size_t i)
{
    struct ues_rc *r = &c->rcs[i];
    size_t *stack;
    size_t sp = 0;
    size_t root_off = c->roots[i].offset;

    r->idx = i;
    r->off = root_off;
    r->state = 0;
    r->fault = UD_FAULT_NONE;
    r->fault_insn = 0;
    r->fault_target = -1;
    r->nodes = NULL;
    r->nn = r->ncap = 0;
    r->edges = NULL;
    r->ne = r->ecap = 0;
    r->ov_a = r->ov_b = 0;

    r->par = (int *) malloc(c->size * sizeof(int));
    r->pkind = (unsigned char *) calloc(c->size, 1);
    stack = (size_t *) malloc(c->size * sizeof(size_t));
    if (!r->par || !r->pkind || !stack) {
        /* r->par / r->pkind remain owned by *r and are released by
         * ues_ctx_free(); only the local stack needs freeing here. */
        free(stack);
        return -1;
    }
    {
        size_t k;
        for (k = 0; k < c->size; ++k) {
            r->par[k] = -1;
        }
    }

    r->par[root_off] = -2; /* root: no parent */
    if (ues_rc_add_node(r, root_off) != 0) {
        goto nomem;
    }
    stack[sp++] = root_off;

    while (sp > 0 && r->state == 0) {
        size_t p = stack[--sp];
        struct ues_dec *d;
        size_t fall;

        ues_decode_at(c, p);
        d = &c->dec[p];

        if (!d->ok) {
            ues_rc_fail(r, d->fault, p, -1);
            break;
        }
        if (d->cls == UES_UNSUPPORTED) {
            ues_rc_fail(r, UD_FAULT_UNSUPPORTED, p, -1);
            break;
        }

        switch (d->cls) {
        case UES_ORDINARY:
            fall = p + (size_t) d->len;
            if (ues_rc_add_edge(r, p, (int64_t) fall,
                                UD_EDGE_FALLTHROUGH) != 0) {
                goto nomem;
            }
            if (fall >= c->size) {
                ues_rc_fail(r, UD_FAULT_END, p, (int64_t) fall);
                break;
            }
            if (ues_rc_discover(r, p, fall, UD_EDGE_FALLTHROUGH,
                                stack, &sp) < 0) {
                goto nomem;
            }
            break;

        case UES_TERMINAL:
            /* RET/RETF/INT3/UD2/HLT: closure path ends here. */
            break;

        case UES_JMP_DIRECT:
            if (ues_rc_add_edge(r, p, d->target,
                                UD_EDGE_TAKEN) != 0) {
                goto nomem;
            }
            if (!ues_in_range(c, d->target)) {
                ues_rc_fail(r, UD_FAULT_RANGE, p, d->target);
                break;
            }
            if (ues_rc_discover(r, p, (size_t) d->target,
                                UD_EDGE_TAKEN, stack, &sp) < 0) {
                goto nomem;
            }
            break;

        case UES_BRANCH: {
            /* Conditional branch / loop / counter branch keeps both the
             * sequential successor and the taken target. */
            fall = p + (size_t) d->len;
            if (ues_rc_add_edge(r, p, (int64_t) fall,
                                UD_EDGE_FALLTHROUGH) != 0) {
                goto nomem;
            }
            if (fall >= c->size) {
                ues_rc_fail(r, UD_FAULT_END, p, (int64_t) fall);
                break;
            }
            if (ues_rc_discover(r, p, fall, UD_EDGE_FALLTHROUGH,
                                stack, &sp) < 0) {
                goto nomem;
            }
            if (ues_rc_add_edge(r, p, d->target,
                                UD_EDGE_TAKEN) != 0) {
                goto nomem;
            }
            if (!ues_in_range(c, d->target)) {
                ues_rc_fail(r, UD_FAULT_RANGE, p, d->target);
                break;
            }
            if (ues_rc_discover(r, p, (size_t) d->target,
                                UD_EDGE_TAKEN, stack, &sp) < 0) {
                goto nomem;
            }
            break;
        }

        case UES_CALL_DIRECT:
            /* Record the call reference (even outside the buffer) but
             * continue only at the return position. */
            if (ues_rc_add_edge(r, p, d->target,
                                UD_EDGE_CALL_REF) != 0) {
                goto nomem;
            }
            fall = p + (size_t) d->len;
            if (ues_rc_add_edge(r, p, (int64_t) fall,
                                UD_EDGE_FALLTHROUGH) != 0) {
                goto nomem;
            }
            if (fall >= c->size) {
                ues_rc_fail(r, UD_FAULT_END, p, (int64_t) fall);
                break;
            }
            if (ues_rc_discover(r, p, fall, UD_EDGE_FALLTHROUGH,
                                stack, &sp) < 0) {
                goto nomem;
            }
            break;

        case UES_CALL_INDIRECT:
            /* Unresolved call: leave a marker and continue at return. */
            if (ues_rc_add_edge(r, p, -1,
                                UD_EDGE_UNRESOLVED) != 0) {
                goto nomem;
            }
            fall = p + (size_t) d->len;
            if (ues_rc_add_edge(r, p, (int64_t) fall,
                                UD_EDGE_FALLTHROUGH) != 0) {
                goto nomem;
            }
            if (fall >= c->size) {
                ues_rc_fail(r, UD_FAULT_END, p, (int64_t) fall);
                break;
            }
            if (ues_rc_discover(r, p, fall, UD_EDGE_FALLTHROUGH,
                                stack, &sp) < 0) {
                goto nomem;
            }
            break;

        case UES_JMP_INDIRECT:
            /* Indirect jump ends the path with an unresolved marker. */
            if (ues_rc_add_edge(r, p, -1,
                                UD_EDGE_UNRESOLVED) != 0) {
                goto nomem;
            }
            break;

        case UES_UNSUPPORTED:
        case UES_INVALID:
        default:
            ues_rc_fail(r, UD_FAULT_UNSUPPORTED, p, -1);
            break;
        }
    }

    free(stack);
    stack = NULL;

    qsort(r->nodes, r->nn, sizeof(size_t), ues_cmp_size);
    qsort(r->edges, r->ne, sizeof(struct ues_redge), ues_cmp_redge);

    if (r->state == 0) {
        /* Intra-root overlap: intervals of distinct starts must not meet.
         * The node list is start-sorted and every interval is well formed
         * because the closure completed without a decode fault. */
        size_t i2;
        for (i2 = 0; i2 < r->nn && r->state == 0; ++i2) {
            size_t a = r->nodes[i2];
            size_t ae = a + c->dec[a].len;
            size_t j;
            for (j = i2 + 1; j < r->nn; ++j) {
                size_t b = r->nodes[j];
                if (b >= ae) {
                    break; /* later starts are even farther out */
                }
                r->ov_a = a;
                r->ov_b = b;
                r->state = 2;
                r->fault = UD_FAULT_SELF_OVERLAP;
                break;
            }
        }
    }
    return 0;

nomem:
    free(stack);
    return -1;
}

/* Reconstruct a root->target path as public steps. */
static int ues_make_path(const struct ues_rc *r, size_t target,
                         struct ud_entry_path *out)
{
    size_t n = 0;
    size_t x = target;
    size_t guard = 0;

    out->step_count = 0;
    out->steps = NULL;

    while (x != r->off) {
        int p = r->par[x];
        if (p < 0 || ++guard > r->nn + 1) {
            return -1;
        }
        x = (size_t) p;
        ++n;
    }
    if (n == 0) {
        return 0;
    }
    out->steps = (struct ud_entry_path_step *)
                 calloc(n, sizeof(struct ud_entry_path_step));
    if (!out->steps) {
        return -1;
    }
    {
        size_t i = n;
        x = target;
        while (x != r->off) {
            int p = r->par[x];
            --i;
            out->steps[i].from = (size_t) p;
            out->steps[i].to = x;
            out->steps[i].kind = (int) r->pkind[x];
            x = (size_t) p;
        }
    }
    out->step_count = n;
    return 0;
}

/* ------------------------------------------------------------------ */
/* pairwise conflict analysis between clean roots                      */
/* ------------------------------------------------------------------ */

static void ues_analyze_conflicts(struct ues_ctx *c)
{
    size_t a, b;
    memset(c->cw, 0, c->n * c->n * sizeof(struct ues_cwpair));

    for (a = 0; a < c->n; ++a) {
        struct ues_rc *ra = &c->rcs[a];
        if (ra->state != 0) {
            continue;
        }
        for (b = a + 1; b < c->n; ++b) {
            struct ues_rc *rb = &c->rcs[b];
            size_t ia = 0, ib = 0;
            if (rb->state != 0) {
                continue;
            }
            /* Both interval lists are start-sorted and internally
             * disjoint; linear sweep finds the first overlap. */
            while (ia < ra->nn && ib < rb->nn) {
                size_t A = ra->nodes[ia];
                size_t B = rb->nodes[ib];
                size_t Ae = A + c->dec[A].len;
                size_t Be = B + c->dec[B].len;
                size_t lo = A > B ? A : B;
                size_t hi = Ae < Be ? Ae : Be;
                if (lo < hi) {
                    if (A != B) {
                        struct ues_cwpair *wab = &c->cw[a * c->n + b];
                        struct ues_cwpair *wba = &c->cw[b * c->n + a];
                        wab->found = 1;
                        wab->a = (int) a;
                        wab->b = (int) b;
                        wab->ia = A;
                        wab->ib = B;
                        wab->lo = lo;
                        wab->hi = hi;
                        *wba = *wab;
                        wba->a = (int) b;
                        wba->b = (int) a;
                        wba->ia = B;
                        wba->ib = A;
                        break;
                    }
                    /* Identical start => identical instruction interval:
                     * shared instruction, not a conflict. */
                    ++ia;
                    ++ib;
                    continue;
                }
                if (Ae < Be) {
                    ++ia;
                } else if (Be < Ae) {
                    ++ib;
                } else {
                    ++ia;
                    ++ib;
                }
            }
        }
    }
}

/* ------------------------------------------------------------------ */
/* exhaustive optimization over valid roots                            */
/* ------------------------------------------------------------------ */

static int ues_pick(struct ues_ctx *c, uint32_t *sel_mask,
                    uint64_t *total_weight)
{
    size_t pool[UES_MAX_ROOTS];
    size_t m = 0;
    size_t k, j;
    uint32_t req_c = 0;
    uint32_t cc[UES_MAX_ROOTS];
    uint8_t *ok;
    size_t total_masks;
    uint64_t wtab[3][256];
    uint32_t ttab[3][256];
    int rank[UES_MAX_ROOTS];
    int ord[UES_MAX_ROOTS];
    uint32_t best_tie = 0;
    uint32_t best_mask = 0;
    uint64_t best_w = 0;
    int have = 0;

    for (k = 0; k < c->n; ++k) {
        if (c->rcs[k].state == 0) {
            pool[m++] = k;
        }
    }

    /* Required roots that are not clean were rejected by the caller. */
    for (k = 0; k < m; ++k) {
        size_t orig = pool[k];
        cc[k] = 0;
        if (c->roots[orig].required) {
            req_c |= (uint32_t) (1u << k);
        }
        for (j = 0; j < m; ++j) {
            if (k != j && c->cw[orig * c->n + pool[j]].found) {
                cc[k] |= (uint32_t) (1u << j);
            }
        }
    }

    /* Offset-ascending order of the valid pool for the tie-break vector. */
    for (k = 0; k < m; ++k) {
        ord[k] = (int) k;
        rank[k] = 0;
    }
    /* insertion sort (m <= 24) by candidate offset */
    for (k = 1; k < m; ++k) {
        int key = ord[k];
        j = k;
        while (j > 0 && c->roots[pool[ord[j - 1]]].offset
                        > c->roots[pool[key]].offset) {
            ord[j] = ord[j - 1];
            --j;
        }
        ord[j] = key;
    }
    for (k = 0; k < m; ++k) {
        rank[ord[k]] = (int) k; /* 0 = earliest offset */
    }

    /* Per-byte weight / tie-key lookup tables.  The tie key maps the
     * earliest offset root to the most significant bit, so numeric order
     * of the key is exactly the required lex order (1 preferred). */
    for (k = 0; k < 3; ++k) {
        unsigned x;
        for (x = 0; x < 256; ++x) {
            uint64_t w = 0;
            uint32_t t = 0;
            unsigned b;
            for (b = 0; b < 8; ++b) {
                size_t bit = k * 8 + b;
                if ((x & (1u << b)) && bit < m) {
                    size_t orig = pool[bit];
                    w += (uint64_t) c->roots[orig].weight;
                    t |= (uint32_t) (1u << (m - 1 - rank[bit]));
                }
            }
            wtab[k][x] = w;
            ttab[k][x] = t;
        }
    }

    total_masks = (size_t) 1u << m;
    ok = (uint8_t *) calloc(total_masks, 1);
    if (!ok) {
        return -1;
    }
    ok[0] = 1;
    for (uint32_t mask = 1; mask < (uint32_t) total_masks; ++mask) {
        int b = ues_ctz32(mask);
        uint32_t rest = mask & (mask - 1);
        ok[mask] = ok[rest] && ((cc[b] & rest) == 0);
    }

    for (uint32_t mask = 0; mask < (uint32_t) total_masks; ++mask) {
        uint64_t w;
        uint32_t tk;
        if (!ok[mask]) {
            continue;
        }
        if ((mask & req_c) != req_c) {
            continue;
        }
        w = wtab[0][mask & 0xffu]
          + wtab[1][(mask >> 8) & 0xffu]
          + wtab[2][(mask >> 16) & 0xffu];
        tk = ttab[0][mask & 0xffu]
           | ttab[1][(mask >> 8) & 0xffu]
           | ttab[2][(mask >> 16) & 0xffu];
        if (!have || w > best_w || (w == best_w && tk > best_tie)) {
            best_w = w;
            best_tie = tk;
            best_mask = mask;
            have = 1;
        }
    }
    free(ok);

    if (!have) {
        return 1; /* UNSAT: no feasible set contains all required roots */
    }

    *sel_mask = 0;
    for (k = 0; k < m; ++k) {
        if (best_mask & (uint32_t) (1u << k)) {
            *sel_mask |= (uint32_t) (1u << pool[k]);
        }
    }
    *total_weight = best_w;
    return 0;
}

/* ------------------------------------------------------------------ */
/* result construction + teardown                                      */
/* ------------------------------------------------------------------ */

void ud_entry_selection_free(struct ud_entry_selection *r)
{
    size_t i;
    if (!r) {
        return;
    }
    if (r->roots) {
        for (i = 0; i < r->root_count; ++i) {
            struct ud_entry_root_report *rp = &r->roots[i];
            free(rp->closure_offsets);
            free(rp->edges);
            free(rp->fault_path.steps);
            if (rp->witness) {
                free(rp->witness->path_a.steps);
                free(rp->witness->path_b.steps);
                free(rp->witness);
            }
        }
        free(r->roots);
    }
    free(r->instructions);
    free(r->edges);
    free(r);
}

static void ues_ctx_free(struct ues_ctx *c)
{
    size_t i;
    if (c->rcs) {
        for (i = 0; i < c->n; ++i) {
            struct ues_rc *r = &c->rcs[i];
            free(r->nodes);
            free(r->edges);
            free(r->par);
            free(r->pkind);
        }
        free(c->rcs);
    }
    free(c->dec);
    free(c->cw);
}

static int ues_public_kind(int cls)
{
    switch (cls) {
    case UES_JMP_DIRECT:   return UD_INSN_DIRECT_JMP;
    case UES_BRANCH:       return UD_INSN_COND_BRANCH;
    case UES_CALL_DIRECT:  return UD_INSN_DIRECT_CALL;
    case UES_TERMINAL:     return UD_INSN_TERMINAL;
    case UES_JMP_INDIRECT: return UD_INSN_INDIRECT_JMP;
    case UES_CALL_INDIRECT:return UD_INSN_INDIRECT_CALL;
    default:               return UD_INSN_ORDINARY;
    }
}

/* Build the owned result for a completed analysis.  Returns 0 on success
 * or -1 on allocation failure (the caller frees *out via the public
 * free function). */
static int ues_build_result(struct ues_ctx *c, uint32_t sel_mask,
                            uint64_t total_weight,
                            struct ud_entry_selection **out)
{
    struct ud_entry_selection *res;
    uint32_t *rmask;
    size_t *uoff = NULL, un = 0, ucap = 0;
    struct ud_entry_edge *ge = NULL;
    size_t gen = 0, gecap = 0;
    size_t i, k;

    res = (struct ud_entry_selection *) calloc(1, sizeof(*res));
    rmask = (uint32_t *) calloc(c->size, sizeof(uint32_t));
    if (!res || !rmask) {
        free(res);
        free(rmask);
        return -1;
    }
    res->selected_mask = sel_mask;
    res->total_weight = total_weight;

    /* Union instruction starts of selected closures, with root masks. */
    for (i = 0; i < c->n; ++i) {
        struct ues_rc *r = &c->rcs[i];
        uint32_t bit = (uint32_t) (1u << i);
        if (!(sel_mask & bit)) {
            continue;
        }
        for (k = 0; k < r->nn; ++k) {
            size_t p = r->nodes[k];
            if (rmask[p] == 0) {
                if (ues_grow_size(&uoff, &ucap, un + 1) != 0) {
                    free(rmask);
                    free(uoff);
                    free(ge);
                    ud_entry_selection_free(res);
                    return -1;
                }
                uoff[un++] = p;
            }
            rmask[p] |= bit;
        }
        /* Union edges of selected closures. */
        for (k = 0; k < r->ne; ++k) {
            const struct ues_redge *e = &r->edges[k];
            if (ues_grow_edge_pub(&ge, &gecap, gen + 1) != 0) {
                free(rmask);
                free(uoff);
                free(ge);
                ud_entry_selection_free(res);
                return -1;
            }
            ge[gen].from = e->from;
            ge[gen].to = e->to;
            ge[gen].kind = e->kind;
            ++gen;
        }
    }

    qsort(uoff, un, sizeof(size_t), ues_cmp_size);
    qsort(ge, gen, sizeof(struct ud_entry_edge), ues_cmp_pubedge);
    {
        size_t ne = 0;
        for (k = 0; k < gen; ++k) {
            if (ne > 0 && ge[ne - 1].from == ge[k].from
                       && ge[ne - 1].to == ge[k].to
                       && ge[ne - 1].kind == ge[k].kind) {
                continue;
            }
            ge[ne++] = ge[k];
        }
        res->edge_count = ne;
        if (ne != 0) {
            res->edges = (struct ud_entry_edge *)
                         malloc(ne * sizeof(struct ud_entry_edge));
            if (!res->edges) {
                free(rmask);
                free(uoff);
                free(ge);
                ud_entry_selection_free(res);
                return -1;
            }
            memcpy(res->edges, ge, ne * sizeof(struct ud_entry_edge));
        }
    }
    free(ge);

    res->instruction_count = un;
    if (un != 0) {
        res->instructions = (struct ud_entry_insn *)
                            calloc(un, sizeof(struct ud_entry_insn));
        if (!res->instructions) {
            free(rmask);
            free(uoff);
            ud_entry_selection_free(res);
            return -1;
        }
        for (k = 0; k < un; ++k) {
            size_t p = uoff[k];
            struct ues_dec *d = &c->dec[p];
            res->instructions[k].offset = p;
            res->instructions[k].length = d->len;
            res->instructions[k].mnemonic = d->mnemonic;
            res->instructions[k].kind = ues_public_kind(d->cls);
            res->instructions[k].root_mask = rmask[p];
        }
    }
    free(uoff);
    free(rmask);

    /* Per-root reports in original input order. */
    res->root_count = c->n;
    res->roots = (struct ud_entry_root_report *)
                 calloc(c->n, sizeof(struct ud_entry_root_report));
    if (!res->roots) {
        ud_entry_selection_free(res);
        return -1;
    }
    for (i = 0; i < c->n; ++i) {
        struct ud_entry_root_report *rp = &res->roots[i];
        struct ues_rc *r = &c->rcs[i];
        uint32_t bit = (uint32_t) (1u << i);
        int selected = (sel_mask & bit) != 0;

        rp->index = i;
        rp->offset = c->roots[i].offset;
        rp->weight = c->roots[i].weight;
        rp->required = c->roots[i].required ? 1 : 0;
        rp->selected = selected ? 1 : 0;

        rp->closure_count = r->nn;
        if (r->nn != 0) {
            rp->closure_offsets = (size_t *)
                                  malloc(r->nn * sizeof(size_t));
            if (!rp->closure_offsets) {
                ud_entry_selection_free(res);
                return -1;
            }
            memcpy(rp->closure_offsets, r->nodes,
                   r->nn * sizeof(size_t));
        }
        rp->edge_count = r->ne;
        if (r->ne != 0) {
            rp->edges = (struct ud_entry_edge *)
                        malloc(r->ne * sizeof(struct ud_entry_edge));
            if (!rp->edges) {
                ud_entry_selection_free(res);
                return -1;
            }
            for (k = 0; k < r->ne; ++k) {
                rp->edges[k].from = r->edges[k].from;
                rp->edges[k].to = r->edges[k].to;
                rp->edges[k].kind = r->edges[k].kind;
            }
        }

        if (r->state == 0) {
            if (selected) {
                rp->state = UD_ROOT_SELECTED;
                rp->fault = UD_FAULT_NONE;
            } else {
                size_t s;
                rp->state = UD_ROOT_EXCLUDED_CONFLICT;
                rp->fault = UD_FAULT_NONE;
                for (s = 0; s < c->n; ++s) {
                    struct ues_cwpair *w = &c->cw[i * c->n + s];
                    if (s == i || !(sel_mask & (1u << s)) || !w->found) {
                        continue;
                    }
                    rp->witness = (struct ud_entry_overlap_witness *)
                                  calloc(1, sizeof(*rp->witness));
                    if (!rp->witness) {
                        ud_entry_selection_free(res);
                        return -1;
                    }
                    rp->witness->root_a = (int) i;
                    rp->witness->root_b = (int) s;
                    rp->witness->insn_a = w->ia;
                    rp->witness->insn_b = w->ib;
                    rp->witness->overlap_start = w->lo;
                    rp->witness->overlap_end = w->hi;
                    if (ues_make_path(r, w->ia, &rp->witness->path_a) != 0
                        || ues_make_path(&c->rcs[s], w->ib,
                                         &rp->witness->path_b) != 0) {
                        ud_entry_selection_free(res);
                        return -1;
                    }
                    break;
                }
            }
        } else if (r->state == 1) {
            rp->state = UD_ROOT_INVALID_FAULT;
            rp->fault = r->fault;
            rp->fault_insn = r->fault_insn;
            rp->fault_target = r->fault_target;
            if (ues_make_path(r, r->fault_insn, &rp->fault_path) != 0) {
                ud_entry_selection_free(res);
                return -1;
            }
        } else {
            rp->state = UD_ROOT_INVALID_SELF_OVERLAP;
            rp->fault = UD_FAULT_SELF_OVERLAP;
            rp->fault_insn = r->ov_a;
            rp->fault_target = -1;
            if (ues_make_path(r, r->ov_a, &rp->fault_path) != 0) {
                ud_entry_selection_free(res);
                return -1;
            }
            rp->witness = (struct ud_entry_overlap_witness *)
                          calloc(1, sizeof(*rp->witness));
            if (!rp->witness) {
                ud_entry_selection_free(res);
                return -1;
            }
            rp->witness->root_a = (int) i;
            rp->witness->root_b = (int) i;
            rp->witness->insn_a = r->ov_a;
            rp->witness->insn_b = r->ov_b;
            {
                size_t ae = r->ov_a + c->dec[r->ov_a].len;
                size_t be = r->ov_b + c->dec[r->ov_b].len;
                rp->witness->overlap_start =
                    r->ov_a > r->ov_b ? r->ov_a : r->ov_b;
                rp->witness->overlap_end = ae < be ? ae : be;
            }
            if (ues_make_path(r, r->ov_a, &rp->witness->path_a) != 0
                || ues_make_path(r, r->ov_b,
                                 &rp->witness->path_b) != 0) {
                ud_entry_selection_free(res);
                return -1;
            }
        }
    }

    *out = res;
    return 0;
}

/* ------------------------------------------------------------------ */
/* public entry point                                                  */
/* ------------------------------------------------------------------ */

int ud_select_entries64(const uint8_t *code, size_t size,
                       const struct ud_entry_candidate *roots,
                       size_t root_count,
                       struct ud_entry_selection **out)
{
    struct ues_ctx c;
    uint32_t sel_mask = 0;
    uint64_t total_weight = 0;
    int pick_rc;
    size_t i;

    if (out == NULL) {
        return UD_ENTRY_ARGUMENT;
    }
    *out = NULL;

    /* Empty candidate set: always an empty owned selection.  The contract
     * documents the canonical call (NULL, 0, NULL, 0). */
    if (root_count == 0) {
        struct ud_entry_selection *empty =
            (struct ud_entry_selection *) calloc(1, sizeof(*empty));
        if (!empty) {
            return UD_ENTRY_NOMEM;
        }
        *out = empty;
        return UD_ENTRY_OK;
    }

    if (code == NULL || roots == NULL) {
        return UD_ENTRY_ARGUMENT;
    }
    if (size < 1 || size > UES_MAX_SIZE || root_count > UES_MAX_ROOTS) {
        return UD_ENTRY_ARGUMENT;
    }
    for (i = 0; i < root_count; ++i) {
        if (roots[i].offset >= size) {
            return UD_ENTRY_ARGUMENT;
        }
        if (roots[i].weight == 0) {
            return UD_ENTRY_ARGUMENT;
        }
        if (roots[i].required != 0 && roots[i].required != 1) {
            return UD_ENTRY_ARGUMENT;
        }
    }

    memset(&c, 0, sizeof(c));
    c.code = code;
    c.size = size;
    c.roots = roots;
    c.n = root_count;
    ud_init(&c.ud);

    c.dec = (struct ues_dec *) calloc(size, sizeof(struct ues_dec));
    c.rcs = (struct ues_rc *) calloc(root_count, sizeof(struct ues_rc));
    c.cw = (struct ues_cwpair *) calloc(root_count * root_count,
                                        sizeof(struct ues_cwpair));
    if (!c.dec || !c.rcs || !c.cw) {
        ues_ctx_free(&c);
        return UD_ENTRY_NOMEM;
    }

    for (i = 0; i < root_count; ++i) {
        if (ues_build_closure(&c, i) != 0) {
            ues_ctx_free(&c);
            return UD_ENTRY_NOMEM;
        }
    }

    /* A required root that is invalid or self-conflicting makes the
     * mandatory solution impossible. */
    for (i = 0; i < root_count; ++i) {
        if (roots[i].required && c.rcs[i].state != 0) {
            ues_ctx_free(&c);
            return UD_ENTRY_UNSAT;
        }
    }

    ues_analyze_conflicts(&c);

    pick_rc = ues_pick(&c, &sel_mask, &total_weight);
    if (pick_rc != 0) {
        ues_ctx_free(&c);
        return pick_rc == 1 ? UD_ENTRY_UNSAT : UD_ENTRY_NOMEM;
    }

    if (ues_build_result(&c, sel_mask, total_weight, out) != 0) {
        ues_ctx_free(&c);
        return UD_ENTRY_NOMEM;
    }

    ues_ctx_free(&c);
    return UD_ENTRY_OK;
}

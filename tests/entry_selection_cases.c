/* tests/entry_selection_cases.c
 *
 * Content assertions for the libudis86 entry-point selection API.
 *
 * Three groups are wired into task_support/check.h via task_cases[] and
 * task_case_count (the driver task_support/driver.c supplies main):
 *
 *   closure - hand-listed per-root closures (instruction starts and edges)
 *             for the control-flow rules, including back edges, shared
 *             tail chains, calls, indirect transfers and fault categories;
 *   choice  - hand-listed optimal choices (the B8 90 C3 ... example,
 *             weight/tie-break behaviour, input permutations, required
 *             conflicts, bad parameters and failure recovery), plus an
 *             independent exhaustive reference for at most ten roots over
 *             fixed and deterministic pseudo-random byte arrays;
 *   witness - overlap witnesses with edge-by-edge verifiable paths,
 *             including a self-conflicting root and long both-side paths.
 *
 * The independent reference below re-derives every closure with
 * ud_disassemble() and enumerates all subsets; it does not call the
 * production optimizer.
 */
#include "task_support/check.h"
#include "libudis86/entry_select.h"
#include "udis86.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ================================================================== */
/* small assertion helpers                                            */
/* ================================================================== */

static int es_edge_has(const struct ud_entry_edge *e, size_t ne,
                       size_t from, int64_t to, int kind)
{
    size_t i;
    for (i = 0; i < ne; ++i) {
        if (e[i].from == from && e[i].to == to && e[i].kind == kind) {
            return 1;
        }
    }
    return 0;
}

static int es_offset_has(const size_t *a, size_t n, size_t x)
{
    size_t i;
    for (i = 0; i < n; ++i) {
        if (a[i] == x) {
            return 1;
        }
    }
    return 0;
}

static int es_offsets_eq(const size_t *a, size_t na,
                         const size_t *b, size_t nb)
{
    size_t i;
    if (na != nb) {
        return 0;
    }
    for (i = 0; i < na; ++i) {
        if (a[i] != b[i]) {
            return 0;
        }
    }
    return 1;
}

static int es_sorted_unique_size(const size_t *a, size_t n)
{
    size_t i;
    for (i = 1; i < n; ++i) {
        if (a[i - 1] >= a[i]) {
            return 0;
        }
    }
    return 1;
}

static int es_cmp_size_q(const void *a, const void *b)
{
    size_t x = *(const size_t *) a;
    size_t y = *(const size_t *) b;
    return (x > y) - (x < y);
}

static int es_edges_sorted_unique(const struct ud_entry_edge *e, size_t n)
{
    size_t i;
    for (i = 1; i < n; ++i) {
        const struct ud_entry_edge *x = &e[i - 1];
        const struct ud_entry_edge *y = &e[i];
        if (x->from > y->from) {
            return 0;
        }
        if (x->from == y->from) {
            if (x->to > y->to) {
                return 0;
            }
            if (x->to == y->to && x->kind >= y->kind) {
                return 0;
            }
        }
    }
    return 1;
}

/* Decode one instruction at off with a suffix buffer; return its length
 * and optionally its mnemonic. */
static unsigned es_insn_len(const uint8_t *code, size_t n, size_t off,
                            int *mnemonic)
{
    ud_t u;
    unsigned len;
    ud_init(&u);
    ud_set_mode(&u, 64);
    ud_set_input_buffer(&u, code + off, n - off);
    len = ud_disassemble(&u);
    if (mnemonic) {
        *mnemonic = (int) ud_insn_mnemonic(&u);
    }
    return len;
}

static const struct ud_entry_root_report *
es_find_root(const struct ud_entry_selection *r, size_t offset)
{
    size_t i;
    for (i = 0; i < r->root_count; ++i) {
        if (r->roots[i].offset == offset) {
            return &r->roots[i];
        }
    }
    return NULL;
}

/* Verify that a path is a real edge chain from root_off to target using
 * the root's stored edge set. */
static int es_path_valid(const struct ud_entry_path *p, size_t root_off,
                         size_t target, const struct ud_entry_edge *e,
                         size_t ne)
{
    size_t i;
    if (p->step_count == 0) {
        return p->steps == NULL && root_off == target;
    }
    if (p->steps == NULL) {
        return 0;
    }
    if (p->steps[0].from != root_off) {
        return 0;
    }
    for (i = 0; i < p->step_count; ++i) {
        if (!es_edge_has(e, ne, p->steps[i].from,
                         (int64_t) p->steps[i].to, p->steps[i].kind)) {
            return 0;
        }
        if (i + 1 < p->step_count &&
            p->steps[i].to != p->steps[i + 1].from) {
            return 0;
        }
    }
    return p->steps[p->step_count - 1].to == target;
}

/* Verify an overlap witness: paths chain-check against both root edge
 * sets and the overlap interval equals the decoded interval
 * intersection. */
static int es_witness_valid(const struct ud_entry_selection *r,
                            const uint8_t *code, size_t n,
                            const struct ud_entry_root_report *rp)
{
    const struct ud_entry_overlap_witness *w;
    const struct ud_entry_root_report *ra, *rb;
    unsigned la, lb;
    size_t lo, hi, ea, eb;

    if (!rp || !rp->witness) {
        return 0;
    }
    w = rp->witness;
    if (w->root_a < 0 || (size_t) w->root_a >= r->root_count ||
        w->root_b < 0 || (size_t) w->root_b >= r->root_count) {
        return 0;
    }
    if ((size_t) w->root_a != rp->index) {
        return 0;
    }
    ra = &r->roots[w->root_a];
    rb = &r->roots[w->root_b];
    if (!es_path_valid(&w->path_a, ra->offset, w->insn_a,
                       ra->edges, ra->edge_count)) {
        return 0;
    }
    if (!es_path_valid(&w->path_b, rb->offset, w->insn_b,
                       rb->edges, rb->edge_count)) {
        return 0;
    }
    if (w->insn_a == w->insn_b) {
        return 0;
    }
    la = es_insn_len(code, n, w->insn_a, NULL);
    lb = es_insn_len(code, n, w->insn_b, NULL);
    if (la == 0 || lb == 0) {
        return 0;
    }
    ea = w->insn_a + la;
    eb = w->insn_b + lb;
    lo = w->insn_a > w->insn_b ? w->insn_a : w->insn_b;
    hi = ea < eb ? ea : eb;
    if (lo >= hi) {
        return 0;
    }
    if (w->overlap_start != lo || w->overlap_end != hi) {
        return 0;
    }
    if (w->root_a != w->root_b && !rb->selected) {
        return 0;
    }
    if (w->root_a == w->root_b &&
        rp->state != UD_ROOT_INVALID_SELF_OVERLAP) {
        return 0;
    }
    return 1;
}

/* Cross-cutting invariants for every successful result. */
static int es_report_invariants(const struct ud_entry_selection *r,
                                const uint8_t *code, size_t n)
{
    size_t i, k;
    uint64_t weight_sum = 0;

    if (!r) {
        return 0;
    }
    if (r->root_count > 24) {
        return 0;
    }
    if ((r->instruction_count == 0) != (r->instructions == NULL)) {
        return 0;
    }
    if ((r->edge_count == 0) != (r->edges == NULL)) {
        return 0;
    }
    for (i = 0; i < r->instruction_count; ++i) {
        const struct ud_entry_insn *ins = &r->instructions[i];
        if (i > 0 && r->instructions[i - 1].offset >= ins->offset) {
            return 0; /* sorted and unique */
        }
        if (ins->length == 0 || ins->offset + ins->length > n) {
            return 0;
        }
        if ((ins->root_mask & r->selected_mask) != ins->root_mask) {
            return 0;
        }
        for (k = 0; k < r->root_count; ++k) {
            uint32_t bit = (uint32_t) (1u << k);
            if (!(r->selected_mask & bit)) {
                if (ins->root_mask & bit) {
                    return 0;
                }
                continue;
            }
            if (ins->root_mask & bit) {
                const struct ud_entry_root_report *rp = &r->roots[k];
                if (!es_offset_has(rp->closure_offsets,
                                   rp->closure_count, ins->offset)) {
                    return 0;
                }
            }
        }
    }
    if (!es_edges_sorted_unique(r->edges, r->edge_count)) {
        return 0;
    }
    for (i = 0; i < r->root_count; ++i) {
        const struct ud_entry_root_report *rp = &r->roots[i];
        uint32_t bit = (uint32_t) (1u << i);
        int mask_selected = (r->selected_mask & bit) != 0;
        if (rp->index != i || rp->selected != mask_selected) {
            return 0;
        }
        if (rp->selected && rp->state != UD_ROOT_SELECTED) {
            return 0;
        }
        if (!rp->selected && rp->state == UD_ROOT_SELECTED) {
            return 0;
        }
        if (!es_sorted_unique_size(rp->closure_offsets,
                                   rp->closure_count)) {
            return 0;
        }
        if (!es_edges_sorted_unique(rp->edges, rp->edge_count)) {
            return 0;
        }
        for (k = 0; k < rp->closure_count; ++k) {
            if (rp->closure_offsets[k] >= n) {
                return 0;
            }
        }
        switch (rp->state) {
        case UD_ROOT_SELECTED:
            if (rp->witness || rp->fault != UD_FAULT_NONE) {
                return 0;
            }
            weight_sum += rp->weight;
            break;
        case UD_ROOT_EXCLUDED_CONFLICT:
            if (!rp->witness || !es_witness_valid(r, code, n, rp)) {
                return 0;
            }
            break;
        case UD_ROOT_INVALID_FAULT:
            if (rp->witness) {
                return 0;
            }
            if (!es_path_valid(&rp->fault_path, rp->offset,
                               rp->fault_insn, rp->edges,
                               rp->edge_count)) {
                return 0;
            }
            break;
        case UD_ROOT_INVALID_SELF_OVERLAP:
            if (!rp->witness || !es_witness_valid(r, code, n, rp)) {
                return 0;
            }
            if (!es_path_valid(&rp->fault_path, rp->offset,
                               rp->fault_insn, rp->edges,
                               rp->edge_count)) {
                return 0;
            }
            break;
        default:
            return 0;
        }
    }
    if (weight_sum != r->total_weight) {
        return 0;
    }
    return 1;
}

/* ================================================================== */
/* independent exhaustive reference (at most 10 roots)                */
/* ================================================================== */

enum ref_cls {
    R_ORD = 0, R_JMP, R_BR, R_CALL, R_TERM, R_IJMP, R_ICALL,
    R_UNSUP, R_BAD
};

struct ref_dec {
    int            seen;
    int            cls;
    int            fault;
    unsigned       len;
    int64_t        target;
};

struct ref_int {
    size_t s;
    size_t e;
};

struct ref_root {
    size_t            off;
    uint32_t          weight;
    int               required;
    int               valid;
    int               fault;
    struct ref_int   *iv;
    size_t            niv;
};

static int ref_cmp_int(const void *a, const void *b)
{
    const struct ref_int *x = (const struct ref_int *) a;
    const struct ref_int *y = (const struct ref_int *) b;
    return (x->s > y->s) - (x->s < y->s);
}

static int64_t ref_rel_target(size_t p, unsigned len,
                             const struct ud_operand *op)
{
    int64_t disp;
    switch (op->size) {
    case 8:  disp = (int64_t) op->lval.sbyte; break;
    case 16: disp = (int64_t) op->lval.sword; break;
    default: disp = (int64_t) op->lval.sdword; break;
    }
    return (int64_t)(p + len) + disp;
}

/* Independent classification; same documented rule set, own code path. */
static void ref_decode(const uint8_t *code, size_t n, size_t p,
                       ud_t *u, struct ref_dec *d)
{
    const struct ud_operand *op0;
    int m;
    ud_set_mode(u, 64);
    ud_set_pc(u, (uint64_t) p);
    ud_set_input_buffer(u, code + p, n - p);
    d->len = ud_disassemble(u);
    m = (int) ud_insn_mnemonic(u);
    d->target = 0;
    d->fault = UD_FAULT_NONE;
    if (m == UD_Iinvalid) {
        d->cls = R_BAD;
        d->fault = ud_input_end(u) ? UD_FAULT_TRUNCATED
                                   : UD_FAULT_INVALID;
        return;
    }
    op0 = ud_insn_opr(u, 0);
    switch (m) {
    case UD_Iret: case UD_Iretf: case UD_Iint3:
    case UD_Iud2: case UD_Ihlt:
        d->cls = R_TERM;
        return;
    case UD_Ijmp:
        if (op0 && op0->type == UD_OP_JIMM) {
            d->cls = R_JMP;
            d->target = ref_rel_target(p, d->len, op0);
            return;
        }
        if (op0 && op0->type == UD_OP_PTR) { d->cls = R_UNSUP; d->fault = UD_FAULT_UNSUPPORTED; return; }
        if (u->br_far) { d->cls = R_UNSUP; d->fault = UD_FAULT_UNSUPPORTED; return; }
        d->cls = R_IJMP;
        return;
    case UD_Icall:
        if (op0 && op0->type == UD_OP_JIMM) {
            d->cls = R_CALL;
            d->target = ref_rel_target(p, d->len, op0);
            return;
        }
        if (op0 && op0->type == UD_OP_PTR) { d->cls = R_UNSUP; d->fault = UD_FAULT_UNSUPPORTED; return; }
        if (u->br_far) { d->cls = R_UNSUP; d->fault = UD_FAULT_UNSUPPORTED; return; }
        d->cls = R_ICALL;
        return;
    case UD_Ija: case UD_Ijae: case UD_Ijb: case UD_Ijbe:
    case UD_Ijg: case UD_Ijge: case UD_Ijl: case UD_Ijle:
    case UD_Ijno: case UD_Ijnp: case UD_Ijns: case UD_Ijnz:
    case UD_Ijo: case UD_Ijp: case UD_Ijs: case UD_Ijz:
    case UD_Iloop: case UD_Iloope: case UD_Iloopne:
    case UD_Ijcxz: case UD_Ijecxz: case UD_Ijrcxz:
        d->cls = R_BR;
        if (op0 && op0->type == UD_OP_JIMM) {
            d->target = ref_rel_target(p, d->len, op0);
        } else {
            d->cls = R_UNSUP;
            d->fault = UD_FAULT_UNSUPPORTED;
        }
        return;
    case UD_Iint: case UD_Iint1: case UD_Iinto:
    case UD_Iiretw: case UD_Iiretd: case UD_Iiretq:
    case UD_Isyscall: case UD_Isysenter: case UD_Isysexit:
    case UD_Isysret:
        d->cls = R_UNSUP;
        d->fault = UD_FAULT_UNSUPPORTED;
        return;
    default:
        d->cls = R_ORD;
        return;
    }
}

static void ref_analyze_root(const uint8_t *code, size_t n,
                             const struct ud_entry_candidate *cand,
                             struct ref_root *rr, ud_t *u)
{
    struct ref_dec *cache;
    unsigned char *seen;
    size_t *stack;
    size_t sp = 0;
    struct ref_int *iv = NULL;
    size_t niv = 0, icap = 0;

    rr->off = cand->offset;
    rr->weight = cand->weight;
    rr->required = cand->required;
    rr->valid = 1;
    rr->fault = UD_FAULT_NONE;
    rr->iv = NULL;
    rr->niv = 0;

    cache = (struct ref_dec *) calloc(n, sizeof(*cache));
    seen = (unsigned char *) calloc(n, 1);
    stack = (size_t *) malloc(n * sizeof(size_t));
    if (!cache || !seen || !stack) {
        free(cache); free(seen); free(stack);
        rr->valid = 0;
        rr->fault = UD_ENTRY_NOMEM;
        return;
    }

    seen[rr->off] = 1;
    stack[sp++] = rr->off;

    while (sp > 0 && rr->valid) {
        size_t p = stack[--sp];
        struct ref_dec *d = &cache[p];
        size_t fall;
        if (!d->seen) {
            d->seen = 1;
            ref_decode(code, n, p, u, d);
        }
        if (d->cls == R_BAD || d->cls == R_UNSUP) {
            rr->valid = 0;
            rr->fault = d->fault;
            break;
        }
        if (niv + 1 > icap) {
            size_t nc = icap ? icap * 2 : 16;
            struct ref_int *ni = (struct ref_int *)
                                 realloc(iv, nc * sizeof(*ni));
            if (!ni) { rr->valid = 0; rr->fault = UD_ENTRY_NOMEM; break; }
            iv = ni;
            icap = nc;
        }
        iv[niv].s = p;
        iv[niv].e = p + d->len;
        ++niv;

        fall = p + d->len;
        switch (d->cls) {
        case R_ORD:
            if (fall >= n) { rr->valid = 0; rr->fault = UD_FAULT_END; }
            else if (!seen[fall]) { seen[fall] = 1; stack[sp++] = fall; }
            break;
        case R_TERM:
            break;
        case R_JMP:
            if (d->target < 0 || (uint64_t) d->target >= n) {
                rr->valid = 0; rr->fault = UD_FAULT_RANGE;
            } else {
                size_t q = (size_t) d->target;
                if (!seen[q]) { seen[q] = 1; stack[sp++] = q; }
            }
            break;
        case R_BR:
            if (fall >= n) { rr->valid = 0; rr->fault = UD_FAULT_END; break; }
            if (!seen[fall]) { seen[fall] = 1; stack[sp++] = fall; }
            if (d->target < 0 || (uint64_t) d->target >= n) {
                rr->valid = 0; rr->fault = UD_FAULT_RANGE; break;
            }
            {
                size_t q = (size_t) d->target;
                if (!seen[q]) { seen[q] = 1; stack[sp++] = q; }
            }
            break;
        case R_CALL:
        case R_ICALL:
            if (fall >= n) { rr->valid = 0; rr->fault = UD_FAULT_END; }
            else if (!seen[fall]) { seen[fall] = 1; stack[sp++] = fall; }
            break;
        case R_IJMP:
            break;
        default:
            rr->valid = 0; rr->fault = UD_FAULT_UNSUPPORTED;
            break;
        }
    }

    free(cache);
    free(seen);
    free(stack);

    if (rr->valid) {
        qsort(iv, niv, sizeof(struct ref_int), ref_cmp_int);
        /* self overlap with distinct starts */
        {
            size_t i;
            for (i = 0; i < niv && rr->valid; ++i) {
                size_t j;
                for (j = i + 1; j < niv; ++j) {
                    if (iv[j].s >= iv[i].e) {
                        break;
                    }
                    rr->valid = 0;
                    rr->fault = UD_FAULT_SELF_OVERLAP;
                    break;
                }
            }
        }
    }
    if (rr->valid) {
        rr->iv = iv;
        rr->niv = niv;
    } else {
        free(iv);
    }
}

static int ref_conflict(const struct ref_root *a, const struct ref_root *b)
{
    size_t i = 0, j = 0;
    while (i < a->niv && j < b->niv) {
        size_t lo = a->iv[i].s > b->iv[j].s ? a->iv[i].s : b->iv[j].s;
        size_t hi = a->iv[i].e < b->iv[j].e ? a->iv[i].e : b->iv[j].e;
        if (lo < hi) {
            if (a->iv[i].s != b->iv[j].s) {
                return 1;
            }
            ++i; ++j;
            continue;
        }
        if (a->iv[i].e < b->iv[j].e) { ++i; }
        else if (b->iv[j].e < a->iv[i].e) { ++j; }
        else { ++i; ++j; }
    }
    return 0;
}

struct ref_result {
    int            status;
    uint32_t       mask;
    uint64_t       weight;
    size_t        *offs;
    size_t         noff;
};

static void ref_choose(const uint8_t *code, size_t n,
                       const struct ud_entry_candidate *rs, size_t nr,
                       struct ref_result *ex)
{
    struct ref_root rr[10];
    ud_t u;
    uint8_t conf[10][10];
    int ord[10];
    size_t i, j, r;
    uint32_t mask;
    int have = 0;
    uint64_t best_w = 0;
    uint32_t best_tk = 0;
    uint32_t best_mask = 0;

    memset(rr, 0, sizeof(rr));
    memset(conf, 0, sizeof(conf));
    ex->status = UD_ENTRY_OK;
    ex->mask = 0;
    ex->weight = 0;
    ex->offs = NULL;
    ex->noff = 0;

    ud_init(&u);
    for (i = 0; i < nr; ++i) {
        ref_analyze_root(code, n, &rs[i], &rr[i], &u);
    }
    for (i = 0; i < nr; ++i) {
        if (rs[i].required && !rr[i].valid) {
            ex->status = UD_ENTRY_UNSAT;
            goto done;
        }
    }
    for (i = 0; i < nr; ++i) {
        for (j = i + 1; j < nr; ++j) {
            if (rr[i].valid && rr[j].valid && ref_conflict(&rr[i], &rr[j])) {
                conf[i][j] = conf[j][i] = 1;
            }
        }
    }
    for (i = 0; i < nr; ++i) {
        if (!rs[i].required) {
            continue;
        }
        for (j = i + 1; j < nr; ++j) {
            if (rs[j].required && conf[i][j]) {
                ex->status = UD_ENTRY_UNSAT;
                goto done;
            }
        }
    }

    for (i = 0; i < nr; ++i) { ord[i] = (int) i; }
    for (i = 1; i < nr; ++i) {
        int key = ord[i];
        j = i;
        while (j > 0 && rs[ord[j - 1]].offset > rs[key].offset) {
            ord[j] = ord[j - 1];
            --j;
        }
        ord[j] = key;
    }

    for (mask = 0; mask < (1u << nr); ++mask) {
        int ok = 1;
        uint64_t w = 0;
        uint32_t tk = 0;
        for (i = 0; i < nr; ++i) {
            if (!(mask & (1u << i))) {
                continue;
            }
            if (!rr[i].valid) { ok = 0; break; }
            w += rs[i].weight;
            for (j = (size_t) i + 1; j < nr; ++j) {
                if ((mask & (1u << j)) && conf[i][j]) {
                    ok = 0;
                }
            }
        }
        if (!ok) {
            continue;
        }
        for (i = 0; i < nr; ++i) {
            if (rs[i].required && !(mask & (1u << i))) {
                ok = 0;
            }
        }
        if (!ok) {
            continue;
        }
        for (r = 0; r < nr; ++r) {
            i = (size_t) ord[r];
            if (mask & (1u << i)) {
                tk |= (uint32_t) (1u << (nr - 1 - r));
            }
        }
        if (!have || w > best_w || (w == best_w && tk > best_tk)) {
            have = 1;
            best_w = w;
            best_tk = tk;
            best_mask = mask;
        }
    }
    if (!have) {
        ex->status = UD_ENTRY_UNSAT;
        goto done;
    }
    ex->mask = best_mask;
    ex->weight = best_w;
    for (i = 0; i < nr; ++i) {
        if (best_mask & (1u << i)) {
            ++ex->noff;
        }
    }
    ex->offs = (size_t *) malloc(ex->noff * sizeof(size_t));
    if (!ex->offs) {
        ex->status = UD_ENTRY_NOMEM;
        ex->noff = 0;
        goto done;
    }
    {
        size_t k = 0;
        for (r = 0; r < nr; ++r) {
            i = (size_t) ord[r];
            if (best_mask & (1u << i)) {
                ex->offs[k++] = rs[i].offset;
            }
        }
    }
done:
    for (i = 0; i < nr; ++i) {
        free(rr[i].iv);
    }
    return;
}

/* Run the API on one battery item and compare against the exhaustive
 * reference.  Uses TASK_CHECK so failures are counted by the driver. */
static int es_battery_item(const uint8_t *code, size_t n,
                           const struct ud_entry_candidate *rs, size_t nr)
{
    struct ud_entry_selection *r = NULL;
    struct ref_result ex;
    int rc;
    size_t i;

    if (nr > 10) {
        return 1;
    }
    rc = ud_select_entries64(code, n, rs, nr, &r);
    ref_choose(code, n, rs, nr, &ex);

    TASK_CHECK(rc == ex.status);
    if (rc == UD_ENTRY_OK) {
        TASK_CHECK(r != NULL);
        if (r) {
            TASK_CHECK(r->selected_mask == ex.mask);
            TASK_CHECK(r->total_weight == ex.weight);
            TASK_CHECK(r->instruction_count <= n);
            {
                size_t *got = (size_t *) malloc(r->selected_mask == 0 ? 1
                                                 : sizeof(size_t) * nr);
                size_t gn = 0;
                if (got) {
                    for (i = 0; i < r->root_count; ++i) {
                        if (r->selected_mask & (1u << i)) {
                            got[gn++] = r->roots[i].offset;
                        }
                    }
                    qsort(got, gn, sizeof(size_t), es_cmp_size_q);
                    TASK_CHECK(es_offsets_eq(got, gn, ex.offs, ex.noff));
                    free(got);
                } else {
                    TASK_CHECK(0);
                }
            }
            TASK_CHECK(es_report_invariants(r, code, n));
            ud_entry_selection_free(r);
        }
    } else {
        TASK_CHECK(r == NULL);
    }
    free(ex.offs);
    return 0;
}

/* deterministic xorshift for the fuzz battery */
static uint32_t es_xorshift(uint32_t *st)
{
    uint32_t x = *st;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *st = x;
    return x;
}

/* ================================================================== */
/* shared byte arrays                                                  */
/* ================================================================== */

static const uint8_t ES_EXAMPLE[6] = {
    0xB8, 0x90, 0xC3, 0x90, 0xC3, 0xC3
};
static const struct ud_entry_candidate ES_EXAMPLE_ROOTS[3] = {
    { 0, 9, 0 }, { 1, 6, 0 }, { 3, 6, 0 }
};

/* Tie-break array: X@0 weight5 conflicts with Y@1 weight5; Z@6 weight1
 * is compatible with both.  Equal-weight optima {X,Z} and {Y,Z}; the
 * offset-ascending lex rule prefers X (earliest offset). */
static const uint8_t ES_TIE[8] = {
    0xB8, 0x90, 0xC3, 0x90, 0x90, 0xC3, 0x90, 0xC3
};

/* Long both-side witness paths: X@0 chains four nops into the B8 mov at
 * 4; Y@10 nop then EB F8 jumps to offset 5 inside that mov. */
static const uint8_t ES_LONG[13] = {
    0x90, 0x90, 0x90, 0x90, 0xB8, 0x90, 0xC3, 0x90,
    0xC3, 0xC3, 0x90, 0xEB, 0xF8
};
static const struct ud_entry_candidate ES_LONG_ROOTS[2] = {
    { 0, 10, 0 }, { 10, 20, 0 }
};

/* Self-conflicting root: EB FF jumps to offset 1 (the displacement
 * byte); FF C3 decodes as inc ebx [1,3), overlapping the jmp [0,2). */
static const uint8_t ES_SELF[5] = {
    0xEB, 0xFF, 0xC3, 0x90, 0xC3
};
static const struct ud_entry_candidate ES_SELF_ROOTS[1] = {
    { 0, 1, 0 }
};

/* ================================================================== */
/* closure group                                                      */
/* ================================================================== */

/* Hand-listed closures for the headline six-byte example at offsets
 * 0, 1 and 3. */
static int case_closure_example(void)
{
    struct ud_entry_selection *r = NULL;
    const struct ud_entry_root_report *r0, *r1, *r3;
    const size_t exp0[] = { 0, 5 };
    const size_t exp1[] = { 1, 2 };
    const size_t exp3[] = { 3, 4 };

    TASK_CHECK(ud_select_entries64(ES_EXAMPLE, sizeof(ES_EXAMPLE),
                                   ES_EXAMPLE_ROOTS, 3, &r)
               == UD_ENTRY_OK);
    TASK_CHECK(r != NULL);
    if (!r) {
        return 1;
    }
    TASK_CHECK(es_report_invariants(r, ES_EXAMPLE, sizeof(ES_EXAMPLE)));

    r0 = es_find_root(r, 0);
    r1 = es_find_root(r, 1);
    r3 = es_find_root(r, 3);
    TASK_CHECK(r0 && r1 && r3);

    TASK_CHECK(es_offsets_eq(r0->closure_offsets, r0->closure_count,
                             exp0, 2));
    TASK_CHECK(r0->edge_count == 1);
    TASK_CHECK(es_edge_has(r0->edges, r0->edge_count, 0, 5,
                           UD_EDGE_FALLTHROUGH));
    TASK_CHECK(es_insn_len(ES_EXAMPLE, 6, 0, NULL) == 5);
    {
        int mn = 0;
        TASK_CHECK(es_insn_len(ES_EXAMPLE, 6, 0, &mn) == 5);
        TASK_CHECK(mn == UD_Imov);
        TASK_CHECK(es_insn_len(ES_EXAMPLE, 6, 5, &mn) == 1);
        TASK_CHECK(mn == UD_Iret);
    }

    TASK_CHECK(es_offsets_eq(r1->closure_offsets, r1->closure_count,
                             exp1, 2));
    TASK_CHECK(r1->edge_count == 1);
    TASK_CHECK(es_edge_has(r1->edges, r1->edge_count, 1, 2,
                           UD_EDGE_FALLTHROUGH));
    TASK_CHECK(es_insn_len(ES_EXAMPLE, 6, 1, NULL) == 1);

    TASK_CHECK(es_offsets_eq(r3->closure_offsets, r3->closure_count,
                             exp3, 2));
    TASK_CHECK(r3->edge_count == 1);
    TASK_CHECK(es_edge_has(r3->edges, r3->edge_count, 3, 4,
                           UD_EDGE_FALLTHROUGH));

    /* The union of the chosen roots (1 and 3) attributes shared... here
     * disjoint tail instructions by the correct root masks. */
    TASK_CHECK(r->instruction_count == 4);
    {
        const struct ud_entry_insn *ins;
        size_t k;
        for (k = 0; k < r->instruction_count; ++k) {
            ins = &r->instructions[k];
            if (ins->offset == 1 || ins->offset == 2) {
                TASK_CHECK(ins->root_mask == (1u << 1));
            } else if (ins->offset == 3 || ins->offset == 4) {
                TASK_CHECK(ins->root_mask == (1u << 2));
            } else {
                TASK_CHECK(0);
            }
        }
    }
    ud_entry_selection_free(r);
    return 0;
}

/* Exact edge semantics for direct JMP, zero-displacement Jcc, loop back
 * edge, out-of-range call reference and indirect transfers. */
static int case_closure_control_edges(void)
{
    struct ud_entry_selection *r = NULL;
    const struct ud_entry_root_report *rp;
    struct ud_entry_candidate one = { 0, 1, 0 };

    /* EB 01 90 C3: direct JMP to offset 3; offset 2 must not appear. */
    {
        static const uint8_t c[] = { 0xEB, 0x01, 0x90, 0xC3 };
        const size_t exp[] = { 0, 3 };
        TASK_CHECK(ud_select_entries64(c, sizeof c, &one, 1, &r)
                   == UD_ENTRY_OK);
        rp = es_find_root(r, 0);
        TASK_CHECK(rp != NULL);
        TASK_CHECK(es_offsets_eq(rp->closure_offsets, rp->closure_count,
                                 exp, 2));
        TASK_CHECK(rp->edge_count == 1);
        TASK_CHECK(es_edge_has(rp->edges, rp->edge_count, 0, 3,
                               UD_EDGE_TAKEN));
        TASK_CHECK(!es_offset_has(rp->closure_offsets,
                                   rp->closure_count, 2));
        TASK_CHECK(r->instruction_count == 2);
        ud_entry_selection_free(r);
        r = NULL;
    }

    /* 75 00 C3: Jcc rel0 targets the next instruction -> one start, two
     * edge kinds between the same endpoints. */
    {
        static const uint8_t c[] = { 0x75, 0x00, 0xC3 };
        const size_t exp[] = { 0, 2 };
        TASK_CHECK(ud_select_entries64(c, sizeof c, &one, 1, &r)
                   == UD_ENTRY_OK);
        rp = es_find_root(r, 0);
        TASK_CHECK(es_offsets_eq(rp->closure_offsets, rp->closure_count,
                                 exp, 2));
        TASK_CHECK(rp->edge_count == 2);
        TASK_CHECK(es_edge_has(rp->edges, rp->edge_count, 0, 2,
                               UD_EDGE_FALLTHROUGH));
        TASK_CHECK(es_edge_has(rp->edges, rp->edge_count, 0, 2,
                               UD_EDGE_TAKEN));
        TASK_CHECK(r->instruction_count == 2);
        ud_entry_selection_free(r);
        r = NULL;
    }

    /* 90 90 E2 FC C3: LOOP at 2 branches back to 0; the back edge must
     * terminate and the whole closure stays clean.  The entry is the
     * LOOP start at offset 2. */
    {
        static const uint8_t c[] = { 0x90, 0x90, 0xE2, 0xFC, 0xC3 };
        const struct ud_entry_candidate loop_root = { 2, 1, 0 };
        const size_t exp[] = { 0, 1, 2, 4 };
        TASK_CHECK(ud_select_entries64(c, sizeof c, &loop_root, 1, &r)
                   == UD_ENTRY_OK);
        TASK_CHECK(es_report_invariants(r, c, sizeof c));
        rp = es_find_root(r, 2);
        TASK_CHECK(rp != NULL);
        TASK_CHECK(es_offsets_eq(rp->closure_offsets, rp->closure_count,
                                 exp, 4));
        TASK_CHECK(es_edge_has(rp->edges, rp->edge_count, 2, 0,
                               UD_EDGE_TAKEN));
        TASK_CHECK(es_edge_has(rp->edges, rp->edge_count, 1, 2,
                               UD_EDGE_FALLTHROUGH));
        TASK_CHECK(es_edge_has(rp->edges, rp->edge_count, 2, 4,
                               UD_EDGE_FALLTHROUGH));
        TASK_CHECK(rp->state == UD_ROOT_SELECTED);
        ud_entry_selection_free(r);
        r = NULL;
    }

    /* E8 01 00 00 00 C3: near CALL target 6 is one past the buffer but
     * a call reference may be out of range; return at 5 is RET. */
    {
        static const uint8_t c[] = { 0xE8, 0x01, 0x00, 0x00, 0x00, 0xC3 };
        const size_t exp[] = { 0, 5 };
        TASK_CHECK(ud_select_entries64(c, sizeof c, &one, 1, &r)
                   == UD_ENTRY_OK);
        TASK_CHECK(es_report_invariants(r, c, sizeof c));
        rp = es_find_root(r, 0);
        TASK_CHECK(es_offsets_eq(rp->closure_offsets, rp->closure_count,
                                 exp, 2));
        TASK_CHECK(es_edge_has(rp->edges, rp->edge_count, 0, 6,
                               UD_EDGE_CALL_REF));
        TASK_CHECK(es_edge_has(rp->edges, rp->edge_count, 0, 5,
                               UD_EDGE_FALLTHROUGH));
        TASK_CHECK(rp->state == UD_ROOT_SELECTED);
        ud_entry_selection_free(r);
        r = NULL;
    }

    /* FF E0 C3: indirect JMP ends with unresolved, C3 at 2 unreachable. */
    {
        static const uint8_t c[] = { 0xFF, 0xE0, 0xC3 };
        const size_t exp[] = { 0 };
        TASK_CHECK(ud_select_entries64(c, sizeof c, &one, 1, &r)
                   == UD_ENTRY_OK);
        rp = es_find_root(r, 0);
        TASK_CHECK(es_offsets_eq(rp->closure_offsets, rp->closure_count,
                                 exp, 1));
        TASK_CHECK(rp->edge_count == 1);
        TASK_CHECK(es_edge_has(rp->edges, rp->edge_count, 0, -1,
                               UD_EDGE_UNRESOLVED));
        TASK_CHECK(r->instruction_count == 1);
        ud_entry_selection_free(r);
        r = NULL;
    }

    /* FF D0 C3: indirect CALL leaves unresolved and continues to C3. */
    {
        static const uint8_t c[] = { 0xFF, 0xD0, 0xC3 };
        const size_t exp[] = { 0, 2 };
        TASK_CHECK(ud_select_entries64(c, sizeof c, &one, 1, &r)
                   == UD_ENTRY_OK);
        rp = es_find_root(r, 0);
        TASK_CHECK(es_offsets_eq(rp->closure_offsets, rp->closure_count,
                                 exp, 2));
        TASK_CHECK(es_edge_has(rp->edges, rp->edge_count, 0, -1,
                               UD_EDGE_UNRESOLVED));
        TASK_CHECK(es_edge_has(rp->edges, rp->edge_count, 0, 2,
                               UD_EDGE_FALLTHROUGH));
        TASK_CHECK(r->instruction_count == 2);
        ud_entry_selection_free(r);
        r = NULL;
    }

    /* Every listed terminal ends the closure at its own start. */
    {
        struct term_case { const uint8_t *b; size_t n; int mn; int kind; };
        static const uint8_t c_ret[]  = { 0xC3 };
        static const uint8_t c_retf[] = { 0xCB };
        static const uint8_t c_i3[]   = { 0xCC };
        static const uint8_t c_ud2[]  = { 0x0F, 0x0B };
        static const uint8_t c_hlt[]  = { 0xF4 };
        const struct term_case tc[] = {
            { c_ret,  1, UD_Iret,  UD_INSN_TERMINAL },
            { c_retf, 1, UD_Iretf, UD_INSN_TERMINAL },
            { c_i3,   1, UD_Iint3, UD_INSN_TERMINAL },
            { c_ud2,  2, UD_Iud2,  UD_INSN_TERMINAL },
            { c_hlt,  1, UD_Ihlt,  UD_INSN_TERMINAL }
        };
        size_t t;
        for (t = 0; t < sizeof tc / sizeof tc[0]; ++t) {
            TASK_CHECK(ud_select_entries64(tc[t].b, tc[t].n, &one, 1, &r)
                       == UD_ENTRY_OK);
            TASK_CHECK(r->selected_mask == 1);
            TASK_CHECK(r->instruction_count == 1);
            TASK_CHECK(r->instructions[0].mnemonic == tc[t].mn);
            TASK_CHECK(r->instructions[0].kind == tc[t].kind);
            TASK_CHECK(r->instructions[0].offset == 0);
            ud_entry_selection_free(r);
            r = NULL;
        }
    }
    return 0;
}

/* Fault categories and per-root isolation. */
static int case_closure_faults(void)
{
    struct ud_entry_selection *r = NULL;
    const struct ud_entry_root_report *rp;
    struct ud_entry_candidate one = { 0, 1, 0 };

    /* INT 0x80 is an unsupported control transfer in the scope. */
    {
        static const uint8_t c[] = { 0xCD, 0x80, 0xC3 };
        TASK_CHECK(ud_select_entries64(c, sizeof c, &one, 1, &r)
                   == UD_ENTRY_OK);
        TASK_CHECK(r->selected_mask == 0);
        TASK_CHECK(r->total_weight == 0);
        TASK_CHECK(r->instruction_count == 0);
        rp = es_find_root(r, 0);
        TASK_CHECK(rp->state == UD_ROOT_INVALID_FAULT);
        TASK_CHECK(rp->fault == UD_FAULT_UNSUPPORTED);
        TASK_CHECK(rp->fault_insn == 0);
        TASK_CHECK(rp->fault_path.step_count == 0);
        TASK_CHECK(es_report_invariants(r, c, sizeof c));
        ud_entry_selection_free(r);
        r = NULL;
    }

    /* 0F FF is an illegal instruction with nonzero consumed length. */
    {
        static const uint8_t c[] = { 0x0F, 0xFF };
        TASK_CHECK(ud_select_entries64(c, sizeof c, &one, 1, &r)
                   == UD_ENTRY_OK);
        rp = es_find_root(r, 0);
        TASK_CHECK(rp->state == UD_ROOT_INVALID_FAULT);
        TASK_CHECK(rp->fault == UD_FAULT_INVALID);
        TASK_CHECK(rp->closure_count == 1);
        ud_entry_selection_free(r);
        r = NULL;
    }

    /* B8 90 is a truncated MOV (imm32 missing). */
    {
        static const uint8_t c[] = { 0xB8, 0x90 };
        TASK_CHECK(ud_select_entries64(c, sizeof c, &one, 1, &r)
                   == UD_ENTRY_OK);
        rp = es_find_root(r, 0);
        TASK_CHECK(rp->state == UD_ROOT_INVALID_FAULT);
        TASK_CHECK(rp->fault == UD_FAULT_TRUNCATED);
        TASK_CHECK(rp->closure_offsets[0] == 0);
        ud_entry_selection_free(r);
        r = NULL;
    }

    /* EB 05 with a 3-byte buffer: direct target 7 out of [0,3). */
    {
        static const uint8_t c[] = { 0xEB, 0x05, 0x90 };
        TASK_CHECK(ud_select_entries64(c, sizeof c, &one, 1, &r)
                   == UD_ENTRY_OK);
        rp = es_find_root(r, 0);
        TASK_CHECK(rp->state == UD_ROOT_INVALID_FAULT);
        TASK_CHECK(rp->fault == UD_FAULT_RANGE);
        TASK_CHECK(rp->fault_target == 7);
        ud_entry_selection_free(r);
        r = NULL;
    }

    /* A lone NOP runs off the end of the buffer. */
    {
        static const uint8_t c[] = { 0x90 };
        TASK_CHECK(ud_select_entries64(c, sizeof c, &one, 1, &r)
                   == UD_ENTRY_OK);
        rp = es_find_root(r, 0);
        TASK_CHECK(rp->state == UD_ROOT_INVALID_FAULT);
        TASK_CHECK(rp->fault == UD_FAULT_END);
        TASK_CHECK(rp->fault_target == 1);
        ud_entry_selection_free(r);
        r = NULL;
    }

    /* One bad root must not poison a second, independent good root in
     * the same call. */
    {
        static const uint8_t c[] = { 0xCD, 0x80, 0x90, 0xC3 };
        const struct ud_entry_candidate roots[2] = {
            { 0, 5, 0 }, { 2, 7, 0 }
        };
        TASK_CHECK(ud_select_entries64(c, sizeof c, roots, 2, &r)
                   == UD_ENTRY_OK);
        TASK_CHECK(r->selected_mask == (1u << 1));
        TASK_CHECK(r->total_weight == 7);
        TASK_CHECK(r->instruction_count == 2);
        TASK_CHECK(es_find_root(r, 0)->state == UD_ROOT_INVALID_FAULT);
        TASK_CHECK(es_find_root(r, 2)->state == UD_ROOT_SELECTED);
        TASK_CHECK(es_report_invariants(r, c, sizeof c));
        ud_entry_selection_free(r);
        r = NULL;
    }
    return 0;
}

/* Shared tail chain: two roots merge onto identical starts and must be
 * compatible; the shared edge is stored once in the union. */
static int case_closure_shared_tail(void)
{
    /* 75 02 90 C3 90 C3: root 0 reaches 2 (fallthrough -> C3 at 3)
     * and 4 (taken -> NOP at 4 -> C3 at 5); root 4 owns the tail. */
    static const uint8_t c[] = { 0x75, 0x02, 0x90, 0xC3, 0x90, 0xC3 };
    const struct ud_entry_candidate roots[2] = {
        { 0, 4, 0 }, { 4, 3, 0 }
    };
    struct ud_entry_selection *r = NULL;
    const struct ud_entry_root_report *r0, *r4;
    const size_t exp0[] = { 0, 2, 3, 4, 5 };
    const size_t exp4[] = { 4, 5 };

    TASK_CHECK(ud_select_entries64(c, sizeof c, roots, 2, &r)
               == UD_ENTRY_OK);
    TASK_CHECK(es_report_invariants(r, c, sizeof c));
    TASK_CHECK(r->selected_mask == 0x3u);
    TASK_CHECK(r->total_weight == 7);
    TASK_CHECK(r->instruction_count == 5);
    r0 = es_find_root(r, 0);
    r4 = es_find_root(r, 4);
    TASK_CHECK(es_offsets_eq(r0->closure_offsets, r0->closure_count,
                             exp0, 5));
    TASK_CHECK(es_offsets_eq(r4->closure_offsets, r4->closure_count,
                             exp4, 2));
    /* The edge 4->5 exists in both closures but once in the union. */
    TASK_CHECK(es_edge_has(r->edges, r->edge_count, 4, 5,
                           UD_EDGE_FALLTHROUGH));
    {
        size_t count_45 = 0, i;
        for (i = 0; i < r->edge_count; ++i) {
            if (r->edges[i].from == 4 && r->edges[i].to == 5 &&
                r->edges[i].kind == UD_EDGE_FALLTHROUGH) {
                ++count_45;
            }
        }
        TASK_CHECK(count_45 == 1);
        /* Shared instructions carry both root bits. */
        {
            const struct ud_entry_insn *ins4 = NULL, *ins5 = NULL;
            for (i = 0; i < r->instruction_count; ++i) {
                if (r->instructions[i].offset == 4) {
                    ins4 = &r->instructions[i];
                }
                if (r->instructions[i].offset == 5) {
                    ins5 = &r->instructions[i];
                }
            }
            TASK_CHECK(ins4 && ins5);
            TASK_CHECK(ins4->root_mask == 0x3u);
            TASK_CHECK(ins5->root_mask == 0x3u);
        }
    }
    ud_entry_selection_free(r);
    return 0;
}

/* ================================================================== */
/* choice group                                                       */
/* ================================================================== */

/* The mandated example: offsets 1 and 3 (input indices 1,2) win with
 * total weight 12, not the weight-9 offset-0 root. */
static int case_choice_example(void)
{
    struct ud_entry_selection *r = NULL;
    const size_t exp_off[] = { 1, 2, 3, 4 };
    size_t i;

    TASK_CHECK(ud_select_entries64(ES_EXAMPLE, sizeof ES_EXAMPLE,
                                   ES_EXAMPLE_ROOTS, 3, &r)
               == UD_ENTRY_OK);
    TASK_CHECK(r != NULL);
    TASK_CHECK(r->selected_mask == 0x6u);
    TASK_CHECK(r->total_weight == 12);
    TASK_CHECK(r->instruction_count == 4);
    TASK_CHECK(es_report_invariants(r, ES_EXAMPLE, sizeof ES_EXAMPLE));
    for (i = 0; i < r->instruction_count; ++i) {
        TASK_CHECK(r->instructions[i].offset == exp_off[i]);
    }
    TASK_CHECK(es_find_root(r, 0)->state == UD_ROOT_EXCLUDED_CONFLICT);
    TASK_CHECK(es_find_root(r, 1)->state == UD_ROOT_SELECTED);
    TASK_CHECK(es_find_root(r, 3)->state == UD_ROOT_SELECTED);
    ud_entry_selection_free(r);
    return 0;
}

/* Greedy-by-weight would pick offset 0 (9) first; the optimum is the
 * compatible pair at offsets 1 and 3 (12).  The tie array additionally
 * pins the offset-ascending lex tie rule and permutation invariance. */
static int case_choice_tie_and_permutation(void)
{
    struct ud_entry_selection *r = NULL;
    const size_t want_off[] = { 0, 6 };
    size_t i;

    /* Tie array, natural order: indices 0=X@0(w5), 1=Y@1(w5),
     * 2=Z@6(w1); winning {X,Z} -> mask bits 0 and 2. */
    {
        const struct ud_entry_candidate roots[3] = {
            { 0, 5, 0 }, { 1, 5, 0 }, { 6, 1, 0 }
        };
        TASK_CHECK(ud_select_entries64(ES_TIE, sizeof ES_TIE, roots, 3, &r)
                   == UD_ENTRY_OK);
        TASK_CHECK(r->total_weight == 6);
        TASK_CHECK(r->selected_mask == (1u << 0 | 1u << 2));
        TASK_CHECK(es_report_invariants(r, ES_TIE, sizeof ES_TIE));
        for (i = 0; i < r->instruction_count; ++i) {
            /* union of X {0,5} and Z {6,7} */
        }
        {
            size_t got[2], gn = 0;
            for (i = 0; i < r->root_count; ++i) {
                if (r->selected_mask & (1u << i)) {
                    got[gn++] = r->roots[i].offset;
                }
            }
            qsort(got, gn, sizeof(size_t), es_cmp_size_q);
            TASK_CHECK(es_offsets_eq(got, gn, want_off, 2));
        }
        ud_entry_selection_free(r);
        r = NULL;
    }

    /* Permuted order: Z, X, Y -> same offset set {0,6}, mask bits for
     * Z(index0) and X(index1) = 0b011. */
    {
        const struct ud_entry_candidate roots[3] = {
            { 6, 1, 0 }, { 0, 5, 0 }, { 1, 5, 0 }
        };
        TASK_CHECK(ud_select_entries64(ES_TIE, sizeof ES_TIE, roots, 3, &r)
                   == UD_ENTRY_OK);
        TASK_CHECK(r->total_weight == 6);
        TASK_CHECK(r->selected_mask == (1u << 0 | 1u << 1));
        TASK_CHECK(es_report_invariants(r, ES_TIE, sizeof ES_TIE));
        {
            size_t got[2], gn = 0;
            for (i = 0; i < r->root_count; ++i) {
                if (r->selected_mask & (1u << i)) {
                    got[gn++] = r->roots[i].offset;
                }
            }
            qsort(got, gn, sizeof(size_t), es_cmp_size_q);
            TASK_CHECK(es_offsets_eq(got, gn, want_off, 2));
        }
        ud_entry_selection_free(r);
        r = NULL;
    }

    /* Permute the headline example: selected offsets stay {1,3}. */
    {
        const struct ud_entry_candidate roots[3] = {
            { 3, 6, 0 }, { 0, 9, 0 }, { 1, 6, 0 }
        };
        const size_t want_ex[] = { 1, 3 };
        TASK_CHECK(ud_select_entries64(ES_EXAMPLE, sizeof ES_EXAMPLE,
                                       roots, 3, &r) == UD_ENTRY_OK);
        TASK_CHECK(r->total_weight == 12);
        TASK_CHECK(r->selected_mask == (1u << 0 | 1u << 2));
        {
            size_t got[2], gn = 0;
            for (i = 0; i < r->root_count; ++i) {
                if (r->selected_mask & (1u << i)) {
                    got[gn++] = r->roots[i].offset;
                }
            }
            qsort(got, gn, sizeof(size_t), es_cmp_size_q);
            TASK_CHECK(es_offsets_eq(got, gn, want_ex, 2));
        }
        TASK_CHECK(es_report_invariants(r, ES_EXAMPLE,
                                        sizeof ES_EXAMPLE));
        ud_entry_selection_free(r);
        r = NULL;
    }
    return 0;
}

/* UNSAT / argument handling, empty selection and recovery after failure. */
static int case_choice_required_and_recovery(void)
{
    struct ud_entry_selection *r = NULL;
    static const uint8_t dummy[1] = { 0xC3 };
    const struct ud_entry_candidate good[1] = { { 0, 7, 1 } };
    const struct ud_entry_candidate bad_w[1] = { { 0, 0, 0 } };
    const struct ud_entry_candidate bad_req[1] = { { 0, 1, 2 } };
    const struct ud_entry_candidate oob[1] = { { 1, 1, 0 } };
    const struct ud_entry_candidate req_conflict[2] = {
        { 0, 9, 1 }, { 1, 6, 1 }
    };
    const struct ud_entry_candidate req_bad[1] = { { 0, 1, 1 } };
    const uint8_t int_bytes[2] = { 0xCD, 0x80 };

    /* Required root that is invalid -> UNSAT, no report. */
    TASK_CHECK(ud_select_entries64(int_bytes, sizeof int_bytes,
                                   req_bad, 1, &r) == UD_ENTRY_UNSAT);
    TASK_CHECK(r == NULL);

    /* Two required conflicting roots -> UNSAT. */
    TASK_CHECK(ud_select_entries64(ES_EXAMPLE, sizeof ES_EXAMPLE,
                                  req_conflict, 2, &r)
               == UD_ENTRY_UNSAT);
    TASK_CHECK(r == NULL);

    /* Required self-conflicting root -> UNSAT. */
    TASK_CHECK(ud_select_entries64(ES_SELF, sizeof ES_SELF,
                                  ES_SELF_ROOTS, 1, &r)
               == UD_ENTRY_OK); /* optional self conflict: OK, empty set */
    TASK_CHECK(r != NULL);
    TASK_CHECK(r->selected_mask == 0);
    TASK_CHECK(es_find_root(r, 0)->state == UD_ROOT_INVALID_SELF_OVERLAP);
    ud_entry_selection_free(r);
    r = NULL;
    {
        const struct ud_entry_candidate req_self[1] = { { 0, 1, 1 } };
        TASK_CHECK(ud_select_entries64(ES_SELF, sizeof ES_SELF,
                                       req_self, 1, &r)
                   == UD_ENTRY_UNSAT);
        TASK_CHECK(r == NULL);
    }

    /* Bad parameters -> UD_ENTRY_ARGUMENT and *out stays NULL. */
    TASK_CHECK(ud_select_entries64(dummy, 1, good, 1, NULL)
               == UD_ENTRY_ARGUMENT);
    TASK_CHECK(ud_select_entries64(NULL, 1, good, 1, &r)
               == UD_ENTRY_ARGUMENT);
    TASK_CHECK(r == NULL);
    TASK_CHECK(ud_select_entries64(dummy, 0, good, 1, &r)
               == UD_ENTRY_ARGUMENT);
    TASK_CHECK(r == NULL);
    TASK_CHECK(ud_select_entries64(dummy, 65537, good, 1, &r)
               == UD_ENTRY_ARGUMENT);
    TASK_CHECK(r == NULL);
    TASK_CHECK(ud_select_entries64(dummy, 1, NULL, 1, &r)
               == UD_ENTRY_ARGUMENT);
    TASK_CHECK(r == NULL);
    TASK_CHECK(ud_select_entries64(dummy, 1, bad_w, 1, &r)
               == UD_ENTRY_ARGUMENT);
    TASK_CHECK(r == NULL);
    TASK_CHECK(ud_select_entries64(dummy, 1, bad_req, 1, &r)
               == UD_ENTRY_ARGUMENT);
    TASK_CHECK(r == NULL);
    TASK_CHECK(ud_select_entries64(dummy, 1, oob, 1, &r)
               == UD_ENTRY_ARGUMENT);
    TASK_CHECK(r == NULL);
    {
        struct ud_entry_candidate many[25];
        size_t i;
        for (i = 0; i < 25; ++i) {
            many[i].offset = 0;
            many[i].weight = 1;
            many[i].required = 0;
        }
        TASK_CHECK(ud_select_entries64(dummy, 1, many, 25, &r)
                   == UD_ENTRY_ARGUMENT);
        TASK_CHECK(r == NULL);
    }

    /* Empty candidate set -> empty owned selection; free(NULL) ok. */
    TASK_CHECK(ud_select_entries64(NULL, 0, NULL, 0, &r)
               == UD_ENTRY_OK);
    TASK_CHECK(r != NULL);
    TASK_CHECK(r->selected_mask == 0);
    TASK_CHECK(r->total_weight == 0);
    TASK_CHECK(r->instruction_count == 0);
    TASK_CHECK(r->root_count == 0);
    TASK_CHECK(r->roots == NULL);
    TASK_CHECK(r->instructions == NULL);
    TASK_CHECK(r->edges == NULL);
    ud_entry_selection_free(r);
    r = NULL;
    ud_entry_selection_free(NULL);

    /* Recovery: after every failure above a normal call works. */
    TASK_CHECK(ud_select_entries64(ES_EXAMPLE, sizeof ES_EXAMPLE,
                                   ES_EXAMPLE_ROOTS, 3, &r)
               == UD_ENTRY_OK);
    TASK_CHECK(r != NULL);
    TASK_CHECK(r->selected_mask == 0x6u);
    TASK_CHECK(r->total_weight == 12);
    ud_entry_selection_free(r);
    r = NULL;
    TASK_CHECK(ud_select_entries64(dummy, 1, good, 1, &r)
               == UD_ENTRY_OK);
    TASK_CHECK(r->selected_mask == 1);
    TASK_CHECK(r->total_weight == 7);
    TASK_CHECK(r->instruction_count == 1);
    ud_entry_selection_free(r);
    return 0;
}

/* Exhaustive cross-check against the independent reference on fixed
 * tricky arrays plus deterministic pseudo-random arrays with <= 10
 * distinct roots. */
static int case_choice_exhaustive_reference(void)
{
    /* Fixed items: (bytes, n, roots, k). */
    TASK_CHECK(es_battery_item(ES_EXAMPLE, sizeof ES_EXAMPLE,
                               ES_EXAMPLE_ROOTS, 3) == 0);
    {
        const struct ud_entry_candidate tie_nat[3] = {
            { 0, 5, 0 }, { 1, 5, 0 }, { 6, 1, 0 }
        };
        TASK_CHECK(es_battery_item(ES_TIE, sizeof ES_TIE, tie_nat, 3) == 0);
    }
    TASK_CHECK(es_battery_item(ES_LONG, sizeof ES_LONG,
                               ES_LONG_ROOTS, 2) == 0);
    TASK_CHECK(es_battery_item(ES_SELF, sizeof ES_SELF,
                               ES_SELF_ROOTS, 1) == 0);
    {
        static const uint8_t back[5] = { 0x90, 0x90, 0xE2, 0xFC, 0xC3 };
        const struct ud_entry_candidate br[2] = {
            { 2, 3, 0 }, { 0, 4, 0 }
        };
        TASK_CHECK(es_battery_item(back, sizeof back, br, 2) == 0);
    }
    {
        static const uint8_t shared[6] = {
            0x75, 0x02, 0x90, 0xC3, 0x90, 0xC3
        };
        const struct ud_entry_candidate sh[2] = {
            { 0, 4, 0 }, { 4, 3, 0 }
        };
        TASK_CHECK(es_battery_item(shared, sizeof shared, sh, 2) == 0);
    }
    {
        static const uint8_t reqconf[6] = {
            0xB8, 0x90, 0xC3, 0x90, 0xC3, 0xC3
        };
        const struct ud_entry_candidate rc[2] = {
            { 0, 9, 1 }, { 1, 6, 1 }
        };
        TASK_CHECK(es_battery_item(reqconf, sizeof reqconf, rc, 2) == 0);
    }

    /* Deterministic fuzz battery. */
    {
        uint32_t st = 0xC0FFEEu;
        int trial;
        for (trial = 0; trial < 24; ++trial) {
            uint8_t code[40];
            struct ud_entry_candidate rs[10];
            size_t perm[40];
            size_t len = 10 + (size_t) (es_xorshift(&st) % 26);
            size_t k, t, i;
            for (i = 0; i < len; ++i) {
                code[i] = (uint8_t) (es_xorshift(&st) & 0xffu);
                perm[i] = i;
            }
            /* Fisher-Yates shuffle of offsets. */
            for (i = len - 1; i > 0; --i) {
                size_t j = (size_t) (es_xorshift(&st) % (uint32_t)(i + 1));
                size_t tmp = perm[i];
                perm[i] = perm[j];
                perm[j] = tmp;
            }
            k = 1 + (size_t) (es_xorshift(&st) % 10u);
            if (k > len) {
                k = len;
            }
            for (t = 0; t < k; ++t) {
                rs[t].offset = perm[t];
                rs[t].weight = 1 + (uint32_t) (es_xorshift(&st) % 1000u);
                rs[t].required = (es_xorshift(&st) % 5u == 0) ? 1 : 0;
            }
            TASK_CHECK(es_battery_item(code, len, rs, k) == 0);
        }
    }
    return 0;
}

/* ================================================================== */
/* witness group                                                      */
/* ================================================================== */

/* The excluded offset-0 root of the example must carry a concrete
 * overlap witness against a selected root with both paths checkable. */
static int case_witness_excluded_overlap(void)
{
    struct ud_entry_selection *r = NULL;
    const struct ud_entry_root_report *r0;
    const struct ud_entry_overlap_witness *w;

    TASK_CHECK(ud_select_entries64(ES_EXAMPLE, sizeof ES_EXAMPLE,
                                   ES_EXAMPLE_ROOTS, 3, &r)
               == UD_ENTRY_OK);
    r0 = es_find_root(r, 0);
    TASK_CHECK(r0->state == UD_ROOT_EXCLUDED_CONFLICT);
    TASK_CHECK(r0->witness != NULL);
    w = r0->witness;
    TASK_CHECK(es_witness_valid(r, ES_EXAMPLE, sizeof ES_EXAMPLE, r0));
    /* Deterministic first conflict pair: root 0's mov starts at 0 with
     * length 5; the first selected-partner pair found is root index 1
     * (offset 1, NOP [1,2)); intersection [1,2). */
    TASK_CHECK(w->root_a == 0);
    TASK_CHECK(w->root_b == 1);
    TASK_CHECK(w->insn_a == 0);
    TASK_CHECK(w->insn_b == 1);
    TASK_CHECK(w->overlap_start == 1);
    TASK_CHECK(w->overlap_end == 2);
    TASK_CHECK(w->path_a.step_count == 0); /* root is the mov start */
    TASK_CHECK(w->path_b.step_count == 0); /* root 1 is the NOP start */
    TASK_CHECK(r->roots[w->root_b].selected == 1);

    /* Every excluded root in the report has a valid witness. */
    {
        size_t i;
        for (i = 0; i < r->root_count; ++i) {
            if (r->roots[i].state == UD_ROOT_EXCLUDED_CONFLICT) {
                TASK_CHECK(es_witness_valid(r, ES_EXAMPLE,
                                            sizeof ES_EXAMPLE,
                                            &r->roots[i]));
            }
        }
    }
    ud_entry_selection_free(r);
    return 0;
}

/* Self-conflicting root gets a witness of two paths inside that same
 * root; optional call returns OK with the root excluded. */
static int case_witness_self_conflict(void)
{
    struct ud_entry_selection *r = NULL;
    const struct ud_entry_root_report *rp;
    const struct ud_entry_overlap_witness *w;

    TASK_CHECK(ud_select_entries64(ES_SELF, sizeof ES_SELF,
                                   ES_SELF_ROOTS, 1, &r) == UD_ENTRY_OK);
    TASK_CHECK(r->selected_mask == 0);
    TASK_CHECK(r->instruction_count == 0);
    rp = es_find_root(r, 0);
    TASK_CHECK(rp->state == UD_ROOT_INVALID_SELF_OVERLAP);
    TASK_CHECK(rp->fault == UD_FAULT_SELF_OVERLAP);
    TASK_CHECK(rp->witness != NULL);
    w = rp->witness;
    TASK_CHECK(es_witness_valid(r, ES_SELF, sizeof ES_SELF, rp));
    TASK_CHECK(w->root_a == 0 && w->root_b == 0);
    TASK_CHECK(w->insn_a == 0);
    TASK_CHECK(w->insn_b == 1);
    TASK_CHECK(w->overlap_start == 1);
    TASK_CHECK(w->overlap_end == 2);
    /* Path to insn 0 is empty (root itself); path to insn 1 is the
     * taken edge 0 -> 1. */
    TASK_CHECK(w->path_a.step_count == 0);
    TASK_CHECK(w->path_b.step_count == 1);
    TASK_CHECK(w->path_b.steps[0].from == 0);
    TASK_CHECK(w->path_b.steps[0].to == 1);
    TASK_CHECK(w->path_b.steps[0].kind == UD_EDGE_TAKEN);
    /* The fault path points at the first overlap instruction too. */
    TASK_CHECK(rp->fault_insn == 0);
    TASK_CHECK(rp->fault_path.step_count == 0);
    ud_entry_selection_free(r);
    return 0;
}

/* Both witness paths have multiple edges (chain + taken branch) and are
 * re-checked edge by edge against the stored root edge lists. */
static int case_witness_long_paths(void)
{
    struct ud_entry_selection *r = NULL;
    const struct ud_entry_root_report *rx;
    const struct ud_entry_overlap_witness *w;

    TASK_CHECK(ud_select_entries64(ES_LONG, sizeof ES_LONG,
                                   ES_LONG_ROOTS, 2, &r) == UD_ENTRY_OK);
    TASK_CHECK(es_report_invariants(r, ES_LONG, sizeof ES_LONG));
    /* Y at offset 10 has weight 20 and wins over X at 0 (weight 10). */
    TASK_CHECK(r->selected_mask == (1u << 1));
    TASK_CHECK(r->total_weight == 20);
    rx = es_find_root(r, 0);
    TASK_CHECK(rx->state == UD_ROOT_EXCLUDED_CONFLICT);
    TASK_CHECK(rx->witness != NULL);
    w = rx->witness;
    TASK_CHECK(es_witness_valid(r, ES_LONG, sizeof ES_LONG, rx));
    TASK_CHECK(w->root_a == 0 && w->root_b == 1);
    TASK_CHECK(w->insn_a == 4); /* B8 mov start in X chain */
    TASK_CHECK(w->insn_b == 5); /* interior NOP reached by Y's JMP */
    TASK_CHECK(w->overlap_start == 5);
    TASK_CHECK(w->overlap_end == 6);
    TASK_CHECK(w->path_a.step_count == 4);
    TASK_CHECK(w->path_a.steps[0].from == 0 &&
               w->path_a.steps[0].to == 1);
    TASK_CHECK(w->path_a.steps[3].from == 3 &&
               w->path_a.steps[3].to == 4 &&
               w->path_a.steps[3].kind == UD_EDGE_FALLTHROUGH);
    TASK_CHECK(w->path_b.step_count == 2);
    TASK_CHECK(w->path_b.steps[0].from == 10 &&
               w->path_b.steps[0].to == 11 &&
               w->path_b.steps[0].kind == UD_EDGE_FALLTHROUGH);
    TASK_CHECK(w->path_b.steps[1].from == 11 &&
               w->path_b.steps[1].to == 5 &&
               w->path_b.steps[1].kind == UD_EDGE_TAKEN);
    ud_entry_selection_free(r);

    /* Permuted order keeps the same chosen offset (10) and witness
     * semantics. */
    {
        const struct ud_entry_candidate perm[2] = {
            { 10, 20, 0 }, { 0, 10, 0 }
        };
        TASK_CHECK(ud_select_entries64(ES_LONG, sizeof ES_LONG,
                                       perm, 2, &r) == UD_ENTRY_OK);
        TASK_CHECK(r->selected_mask == (1u << 0));
        TASK_CHECK(r->total_weight == 20);
        TASK_CHECK(es_report_invariants(r, ES_LONG, sizeof ES_LONG));
        ud_entry_selection_free(r);
    }
    return 0;
}

/* ================================================================== */
/* task table                                                         */
/* ================================================================== */

const struct task_case task_cases[] = {
    { "closure", "example_three_roots",        case_closure_example },
    { "closure", "control_edge_semantics",     case_closure_control_edges },
    { "closure", "fault_categories_isolation",  case_closure_faults },
    { "closure", "shared_tail_chain",          case_closure_shared_tail },

    { "choice",  "mandated_example_optimum",   case_choice_example },
    { "choice",  "tie_break_and_permutation",  case_choice_tie_and_permutation },
    { "choice",  "required_unsat_recovery",    case_choice_required_and_recovery },
    { "choice",  "exhaustive_reference_fuzz",  case_choice_exhaustive_reference },

    { "witness", "excluded_overlap_paths",     case_witness_excluded_overlap },
    { "witness", "self_conflict_two_paths",    case_witness_self_conflict },
    { "witness", "long_both_side_paths",       case_witness_long_paths }
};

const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);

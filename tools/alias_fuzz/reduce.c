/* reduce.c - delta-debugging style minimizer.
 *
 * Only two transformations are allowed, exactly as specified:
 *   1. delete a single node (identities and references of survivors are never
 *      rewritten or renumbered), tried in ascending original node order;
 *   2. shrink a set literal to 0, same-sign 1, or trunc(x/2).
 * A candidate is accepted only when it is a model-valid trace whose first
 * failure carries the byte-identical fingerprint of the original witness -
 * same node, op, output role, input/output alias relationships and category.
 * Every trial counts against the candidate budget, including candidates the
 * parser/model rejects outright. */

#include "af_internal.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

typedef struct {
    af_status  status;
    uint64_t   node;
    af_opcode  op;
    unsigned   role;
    unsigned   alias_mask;
    int        signal;
} af_fingerprint;

static int same_fingerprint(const af_fingerprint *f, const af_result *r)
{
    return (f->status == r->status) &&
           (f->node == r->node) &&
           (f->op == r->op) &&
           (f->role == r->role) &&
           (f->alias_mask == r->alias_mask) &&
           (f->signal == (r->status == AF_SIGNAL ? r->signal : 0));
}

static void make_fingerprint(af_fingerprint *f, const af_result *r)
{
    f->status = r->status;
    f->node = r->node;
    f->op = r->op;
    f->role = r->role;
    f->alias_mask = r->alias_mask;
    f->signal = (r->status == AF_SIGNAL) ? r->signal : 0;
}

static int trace_copy(const af_trace *src, af_trace *dst)
{
    dst->count = dst->cap = src->count;
    dst->items = NULL;
    if (src->count > 0) {
        dst->items = malloc(src->count * sizeof(*dst->items));
        if (dst->items == NULL) return -1;
        memcpy(dst->items, src->items, src->count * sizeof(*dst->items));
    }
    return 0;
}

static int trace_without(const af_trace *src, size_t drop, af_trace *dst)
{
    size_t k;
    if (trace_copy(src, dst) != 0) return -1;
    for (k = drop; k + 1 < dst->count; ++k)
        dst->items[k] = dst->items[k + 1];
    --dst->count;
    return 0;
}

/* One budgeted trial: model validation first (rejections still cost budget),
 * then an isolated replay.  Returns 0 when the candidate reproduces fp. */
static int trial(af_trace *cand, const af_options *opt,
                 const af_fingerprint *fp, af_result *r, size_t *spent)
{
    char *text;
    size_t len;
    int match;

    ++*spent;
    if (af_model_check(cand) != 0) return 0;
    text = af_serialize(cand, &len);
    if (text == NULL) return 0;
    if (af_replay(text, len, opt, r) != 0) { af_free(text); return 0; }
    af_free(text);
    match = same_fingerprint(fp, r);
    return match;
}

static int options_bad(const af_options *opt)
{
    return (opt == NULL) || (opt->max_nodes == 0) ||
           (opt->max_candidates == 0) || (opt->timeout_ms == 0);
}

int af_minimize(const char *text, size_t len, const af_options *opt,
                char **out, size_t *out_len, af_result *res)
{
    af_trace cur = {0};
    af_fingerprint fp;
    af_result probe;
    size_t spent = 0;
    int budget_done = 0;
    int rc = -1;

    if (out != NULL) *out = NULL;
    if (out_len != NULL) *out_len = 0;
    if (res != NULL) memset(res, 0, sizeof(*res));
    /* Outputs must not alias each other (and res cannot sit on an output). */
    if ((res == NULL) || (out == NULL) || (out_len == NULL) ||
        ((void *)out == (void *)out_len) ||
        ((void *)res == (void *)out) ||
        ((void *)res == (void *)out_len) ||
        options_bad(opt))
        return -1;

    /* Syntax/model rejection is reported on the original text, not treated
     * as a reducible fault. */
    if ((text == NULL) || (af_parse(text, len, &cur) != 0) ||
        (af_model_check(&cur) != 0)) {
        af_trace_free(&cur);
        res->status = AF_INVALID;
        *out = malloc(len + 1u);
        if (*out == NULL) return -1;
        if (len) memcpy(*out, text, len);
        (*out)[len] = '\0';
        *out_len = len;
        res->minimal = 0;
        return 0;
    }

    /* Establish the witness fingerprint with one isolated baseline replay. */
    {
        char *orig = af_serialize(&cur, &len);
        if (orig == NULL) goto fail;
        if (af_replay(orig, len, opt, res) != 0) { af_free(orig); goto fail; }
        af_free(orig);
    }

    if (res->status == AF_CLEAN) {
        /* Nothing to reduce: hand back a copy of the input. */
        char *copy = af_serialize(&cur, out_len);
        af_trace_free(&cur);
        if (copy == NULL) return -1;
        *out = copy;
        res->minimal = 0;
        return 0;
    }
    if ((res->status == AF_TIMEOUT) || (res->status == AF_INTERNAL)) {
        /* Explicitly not reducible targets. */
        af_trace_free(&cur);
        return -1;
    }
    if ((res->status != AF_MISMATCH) && (res->status != AF_SIGNAL)) {
        af_trace_free(&cur);
        return -1;
    }
    make_fingerprint(&fp, res);

    /* Reduction loop.  Each accepted move restarts the scan at the first
     * node, so termination is a complete sweep with no accepted move. */
    for (;;) {
        int accepted_this_sweep = 0;
        size_t idx;

        /* Rule 1: single-node deletion, ascending original node order. */
        for (idx = 0; idx < cur.count; ++idx) {
            af_trace cand;
            if (spent >= opt->max_candidates) { budget_done = 1; break; }
            if (trace_without(&cur, idx, &cand) != 0) goto fail;
            memset(&probe, 0, sizeof(probe));
            if (trial(&cand, opt, &fp, &probe, &spent)) {
                af_trace_free(&cur);
                cur = cand;
                accepted_this_sweep = 1;
                break;                 /* restart from the first node */
            }
            af_trace_free(&cand);
        }
        if (budget_done) break;
        if (accepted_this_sweep) continue;

        /* Rule 2: literal shrinking, again in node order. */
        for (idx = 0; idx < cur.count; ++idx) {
            af_node *n = &cur.items[idx];
            int64_t cands[3];
            int nc = 0, ci;
            if (n->op != AF_SET) continue;
            if (af_lit_candidates(n->lit, cands, &nc) != 0) goto fail;
            for (ci = 0; ci < nc; ++ci) {
                af_trace cand;
                if (spent >= opt->max_candidates) { budget_done = 1; break; }
                if (trace_copy(&cur, &cand) != 0) goto fail;
                cand.items[idx].lit = cands[ci];
                memset(&probe, 0, sizeof(probe));
                if (trial(&cand, opt, &fp, &probe, &spent)) {
                    af_trace_free(&cur);
                    cur = cand;
                    accepted_this_sweep = 1;
                    break;             /* restart from the first node */
                }
                af_trace_free(&cand);
            }
            if (budget_done || accepted_this_sweep) break;
        }
        if (budget_done) break;
        if (!accepted_this_sweep) break; /* full sweep, no move: local fixed point */
    }

    /* Reconfirm the saved witness under the same replay rules before
     * publishing anything. */
    {
        char *final_text = af_serialize(&cur, &len);
        if (final_text == NULL) goto fail;
        memset(res, 0, sizeof(*res));
        if (af_replay(final_text, len, opt, res) != 0) {
            af_free(final_text);
            goto fail;
        }
        if (!same_fingerprint(&fp, res)) {
            af_free(final_text);
            goto fail;
        }
        res->candidates = spent;
        res->minimal = budget_done ? 0 : 1;
        *out = final_text;
        *out_len = len;
    }
    rc = 0;

fail:
    af_trace_free(&cur);
    if (budget_done && (rc != 0)) {
        /* Budget ran out and even the best saved candidate stopped
         * reproducing: nothing may be published. */
        res->minimal = 0;
    }
    return rc;
}

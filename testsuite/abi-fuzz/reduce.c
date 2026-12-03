/*
 * reduce.c - deterministic delta reduction for ABI fuzz witnesses.
 *
 * Given a failing case (and the baseline verdict obtained by a real
 * replay), it walks a fixed-order neighborhood of legal mutations:
 *   1. delete parameters (in stored order),
 *   2. delete struct fields (DFS struct order, member order),
 *   3. delete fixed array elements (shorten the array by one tail slot),
 *   4. lower nesting by flattening a nested struct into its parent,
 *   5. simplify leaf values to canonical zero bits.
 *
 * Every candidate is rebuilt into legal C/ffi_type/rules and really
 * replayed through the supplied runner (the default runner compiles and
 * executes the generated worker in subprocesses).  A candidate is kept
 * only when it preserves the exact failure: same category and direction;
 * the same concrete signal number for signal deaths; the same stable
 * leaf/guard identity (still present in the candidate) for leaf diffs
 * and sentinel corruption.  Compile errors and timeouts never match a
 * numeric/signal seed category.  Greedy acceptance restarts the scan; a
 * full scan with no accepted move terminates the reduction and the
 * actual number of runner invocations (replays) is reported.
 */
#include "abi_fuzz.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

/* ------------------------------------------------------------------ */
/* Tree lookup / editing                                                */
/* ------------------------------------------------------------------ */

static af_node *find_node_tree(af_node *n, const char *id)
{
    size_t i;
    if (!n) return NULL;
    if (!strcmp(n->id, id)) return n;
    if (n->nk == AF_N_STRUCT)
        for (i = 0; i < n->nm; ++i) {
            af_node *r = find_node_tree(n->mem[i], id);
            if (r) return r;
        }
    if (n->nk == AF_N_ARRAY) return find_node_tree(n->elem, id);
    return NULL;
}

static af_node *find_node_case(af_case *c, const char *id)
{
    size_t i;
    for (i = 0; i < c->nparams; ++i) {
        af_node *r = find_node_tree(c->params[i].type, id);
        if (r) return r;
    }
    return find_node_tree(c->ret, id);
}

/* Repair rules after a structural mutation: drop rules whose return
 * leaf disappeared; re-source rules whose input identity vanished to the
 * first surviving input, or turn them into constants when no parameter
 * remains.  Called after af_case_recollect(). */
static void repair_rules(af_case *c)
{
    size_t w = 0, k;
    for (k = 0; k < c->nrules; ++k) {
        af_rule *r = &c->rules[k];
        if (!af_find_out_ident(c, r->ret_ident)) continue;
        if (r->op != AF_R_CONST) {
            const af_occ *s1 = af_find_in_ident(c, r->src_ident1);
            const af_occ *s2 = (r->op == AF_R_ADD2)
                               ? af_find_in_ident(c, r->src_ident2) : NULL;
            if (!s1 || (r->op == AF_R_ADD2 && !s2)) {
                if (c->nin > 0) {
                    r->op = AF_R_COPY;
                    snprintf(r->src_ident1, sizeof r->src_ident1, "%s",
                             c->in[0].ident);
                    r->src_ident2[0] = 0;
                    r->imm = 0;
                } else {
                    r->op = AF_R_CONST;
                    r->src_ident1[0] = 0;
                    r->src_ident2[0] = 0;
                    r->imm = 0;
                    r->const_bits = 0; /* canonical +0 / zero bits */
                }
            }
        }
        c->rules[w++] = *r;
    }
    c->nrules = w;
}

static void finalize_mutation(af_case *c)
{
    af_case_recollect(c);
    repair_rules(c);
}

static int mut_delete_param(af_case *c, size_t idx, char *desc, size_t dcap)
{
    char pid[AF_ID_LEN];
    if (idx >= c->nparams) return -1;
    snprintf(pid, sizeof pid, "%s", c->params[idx].id);
    af_node_free(c->params[idx].type);
    memmove(&c->params[idx], &c->params[idx + 1],
            (c->nparams - idx - 1) * sizeof c->params[0]);
    c->nparams--;
    snprintf(desc, dcap, "delete parameter %s", pid);
    finalize_mutation(c);
    return 0;
}

static int mut_delete_member(af_case *c, const char *sid, size_t j,
                             char *desc, size_t dcap)
{
    af_node *s = find_node_case(c, sid);
    if (!s || s->nk != AF_N_STRUCT || j >= s->nm || s->nm <= 1) return -1;
    af_node *m = s->mem[j];
    snprintf(desc, dcap, "delete struct %s field %s", sid, m->id);
    af_node_free(m);
    memmove(&s->mem[j], &s->mem[j + 1], (s->nm - j - 1) * sizeof *s->mem);
    s->nm--;
    finalize_mutation(c);
    return 0;
}

static int mut_delete_array(af_case *c, const char *aid,
                            char *desc, size_t dcap)
{
    af_node *a = find_node_case(c, aid);
    if (!a || a->nk != AF_N_ARRAY || a->len <= 1) return -1;
    a->len--; /* remove the deterministic tail slot */
    snprintf(desc, dcap, "shorten array %s to %zu element(s)", aid, a->len);
    finalize_mutation(c);
    return 0;
}

static int mut_flatten(af_case *c, const char *sid, size_t j,
                       char *desc, size_t dcap)
{
    af_node *s = find_node_case(c, sid);
    af_node *m;
    af_node **nm;
    size_t t, out = 0, nn;
    if (!s || s->nk != AF_N_STRUCT || j >= s->nm) return -1;
    m = s->mem[j];
    if (m->nk != AF_N_STRUCT) return -1;
    nn = s->nm - 1 + m->nm;
    nm = (af_node **)malloc(nn * sizeof *nm);
    if (!nm) return -1;
    for (t = 0; t < s->nm; ++t) {
        if (t == j) {
            size_t u;
            for (u = 0; u < m->nm; ++u) nm[out++] = m->mem[u];
        } else {
            nm[out++] = s->mem[t];
        }
    }
    free(s->mem);
    free(m->mem); /* pointer array only; member nodes adopted by s */
    snprintf(desc, dcap, "flatten nested struct %s into %s", m->id, sid);
    free(m);      /* the nested struct shell is gone */
    s->mem = nm;
    s->nm = nn;
    finalize_mutation(c);
    return 0;
}

static int mut_simplify_value(af_case *c, const char *ident,
                              char *desc, size_t dcap)
{
    af_occ *o = (af_occ *)af_find_in_ident(c, ident);
    if (!o) return -1;
    o->bits = 0; /* canonical zero bit pattern for every scalar kind */
    snprintf(desc, dcap, "simplify leaf value %s (%s)", ident,
             af_kind_name(o->kind));
    return 0;
}

/* ------------------------------------------------------------------ */
/* Move enumeration                                                    */
/* ------------------------------------------------------------------ */

typedef enum {
    MV_PARAM = 0,
    MV_MEMBER,
    MV_ARRAY,
    MV_FLATTEN,
    MV_VALUE
} mv_kind;

typedef struct {
    mv_kind kind;
    char a[AF_ID_LEN];
    size_t idx;
    char ident[AF_IDENT_LEN];
} move;

typedef struct {
    move *m;
    size_t n, cap;
} movelist;

static void mv_push(movelist *l, mv_kind k, const char *a, size_t idx,
                    const char *ident)
{
    if (l->n == l->cap) {
        l->cap = l->cap ? l->cap * 2 : 64;
        l->m = (move *)realloc(l->m, l->cap * sizeof *l->m);
    }
    memset(&l->m[l->n], 0, sizeof l->m[l->n]);
    l->m[l->n].kind = k;
    if (a) snprintf(l->m[l->n].a, sizeof l->m[0].a, "%s", a);
    l->m[l->n].idx = idx;
    if (ident) snprintf(l->m[l->n].ident, sizeof l->m[0].ident, "%s", ident);
    ++l->n;
}

static void collect_structs(af_node *root, af_node **out, size_t *cnt, size_t cap)
{
    size_t i;
    if (!root) return;
    if (root->nk == AF_N_STRUCT) {
        if (*cnt < cap) out[(*cnt)++] = root;
        for (i = 0; i < root->nm; ++i) collect_structs(root->mem[i], out, cnt, cap);
    } else if (root->nk == AF_N_ARRAY) {
        collect_structs(root->elem, out, cnt, cap);
    }
}

static void collect_arrays(af_node *root, af_node **out, size_t *cnt, size_t cap)
{
    size_t i;
    if (!root) return;
    if (root->nk == AF_N_ARRAY) {
        if (*cnt < cap) out[(*cnt)++] = root;
        collect_arrays(root->elem, out, cnt, cap);
    } else if (root->nk == AF_N_STRUCT) {
        for (i = 0; i < root->nm; ++i) collect_arrays(root->mem[i], out, cnt, cap);
    }
}

static void build_moves(const af_case *c, movelist *ml)
{
    af_node *structs[512];
    af_node *arrays[512];
    size_t ns = 0, na = 0;
    size_t i, j;

    /* Phase 1: parameters, stored order. */
    for (i = 0; i < c->nparams; ++i)
        mv_push(ml, MV_PARAM, c->params[i].id, i, NULL);

    /* Gather struct nodes in root order (params then return), DFS. */
    for (i = 0; i < c->nparams; ++i)
        collect_structs(c->params[i].type, structs, &ns, 512);
    if (c->ret) collect_structs(c->ret, structs, &ns, 512);

    /* Phase 2: deletable struct fields (never empty a struct). */
    for (i = 0; i < ns; ++i) {
        af_node *s = structs[i];
        if (s->nm <= 1) continue;
        for (j = 0; j < s->nm; ++j)
            mv_push(ml, MV_MEMBER, s->id, j, NULL);
    }

    /* Phase 3: array tail-element deletion. */
    for (i = 0; i < c->nparams; ++i)
        collect_arrays(c->params[i].type, arrays, &na, 512);
    if (c->ret) collect_arrays(c->ret, arrays, &na, 512);
    for (i = 0; i < na; ++i)
        if (arrays[i]->len > 1)
            mv_push(ml, MV_ARRAY, arrays[i]->id, 0, NULL);

    /* Phase 4: nesting lowering (flatten a direct struct member). */
    for (i = 0; i < ns; ++i) {
        af_node *s = structs[i];
        for (j = 0; j < s->nm; ++j)
            if (s->mem[j]->nk == AF_N_STRUCT)
                mv_push(ml, MV_FLATTEN, s->id, j, NULL);
    }

    /* Phase 5: leaf value simplification (only non-canonical values). */
    for (i = 0; i < c->nin; ++i) {
        if (c->in[i].bits != 0)
            mv_push(ml, MV_VALUE, NULL, 0, c->in[i].ident);
    }
}

static int apply_move(af_case *c, const move *mv, char *desc, size_t dcap)
{
    switch (mv->kind) {
    case MV_PARAM:   return mut_delete_param(c, mv->idx, desc, dcap);
    case MV_MEMBER:  return mut_delete_member(c, mv->a, mv->idx, desc, dcap);
    case MV_ARRAY:   return mut_delete_array(c, mv->a, desc, dcap);
    case MV_FLATTEN: return mut_flatten(c, mv->a, mv->idx, desc, dcap);
    case MV_VALUE:   return mut_simplify_value(c, mv->ident, desc, dcap);
    }
    snprintf(desc, dcap, "unknown move");
    return -1;
}

/* ------------------------------------------------------------------ */
/* Reduction driver                                                    */
/* ------------------------------------------------------------------ */

typedef struct {
    char *buf;
    size_t len, cap;
} strbuf;

static void sb_append(strbuf *b, const char *s)
{
    size_t n = strlen(s);
    if (b->len + n + 1 > b->cap) {
        b->cap = (b->len + n + 1) * 2;
        b->buf = (char *)realloc(b->buf, b->cap);
    }
    memcpy(b->buf + b->len, s, n + 1);
    b->len += n;
}

static void sb_printf(strbuf *b, const char *fmt, ...)
{
    char tmp[1200];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if ((size_t)n >= sizeof tmp) n = (int)sizeof tmp - 1;
    sb_append(b, tmp);
}

int af_reduce_case(const af_case *seed, const af_reduce_opts *opts,
                   af_reduce_stats *st)
{
    af_reduce_runner runner;
    af_case *cur, *cand;
    char workdir[1300];
    char desc[256];
    strbuf log = {0};
    unsigned max_rounds, max_replays;
    int round;
    int rc = 0;

    memset(st, 0, sizeof *st);
    af_verdict_init(&st->target);
    af_verdict_init(&st->final);
    max_rounds = opts->max_rounds ? opts->max_rounds : 64;
    max_replays = opts->max_replays ? opts->max_replays : 512;
    runner = opts->runner ? opts->runner : af_default_reduce_runner;

    if (opts->outdir && opts->outdir[0]) {
        if (af_mkdir_p(opts->outdir) != 0) return AF_REDUCE_ERROR;
        snprintf(workdir, sizeof workdir, "%s/.reduce-work", opts->outdir);
    } else {
        const char *tmp = getenv("TMPDIR");
        snprintf(workdir, sizeof workdir, "%s/abi-reduce-%ld",
                 tmp && *tmp ? tmp : "/tmp", (long)getpid());
    }
    if (af_mkdir_p(workdir) != 0) return AF_REDUCE_ERROR;

    cur = af_case_clone(seed);
    if (!cur) return AF_REDUCE_ERROR;

    sb_printf(&log, "ABI-FUZZ REDUCTION case=%s seed=%llu\n",
              seed->caseid, (unsigned long long)seed->seed);

    /* Baseline real replay of the seed. */
    {
        char cp[1400];
        snprintf(cp, sizeof cp, "%s/case.abi", workdir);
        af_case_write(cur, cp);
    }
    af_verdict bv;
    af_verdict_init(&bv);
    runner(cur, workdir, opts->user, &bv);
    st->replays = 1;
    st->target = bv;
    st->final = bv;
    sb_printf(&log, "BASELINE category=%s direction=%s signo=%d identity=%s "
                    "path=%s\n",
              af_cat_name(bv.cat), af_dir_name(bv.dir), bv.signo,
              bv.identity[0] ? bv.identity : "-",
              bv.path[0] ? bv.path : "-");

    if (bv.cat == AF_CAT_OK) {
        st->stopped = AF_REDUCE_NO_FAILURE;
        sb_append(&log, "RESULT no failure on baseline replay; nothing to reduce\n");
        goto finish;
    }

    st->stopped = AF_REDUCE_EXHAUSTED;
    for (round = 0; ; ++round) {
        movelist ml = {0};
        size_t mi;
        int accepted = 0;
        if (round >= (int)max_rounds) {
            st->stopped = AF_REDUCE_CAPPED;
            sb_printf(&log, "STOP round cap %u reached\n", max_rounds);
            break;
        }
        st->rounds = (unsigned)(round + 1);
        build_moves(cur, &ml);
        for (mi = 0; mi < ml.n; ++mi) {
            if (st->replays >= max_replays) {
                st->stopped = AF_REDUCE_CAPPED;
                sb_printf(&log, "STOP replay cap %u reached\n", max_replays);
                break;
            }
            cand = af_case_clone(cur);
            if (!cand) continue;
            desc[0] = 0;
            if (apply_move(cand, &ml.m[mi], desc, sizeof desc) != 0) {
                af_case_free(cand);
                continue;
            }
            {
                char cp[1400];
                snprintf(cp, sizeof cp, "%s/case.abi", workdir);
                af_case_write(cand, cp);
            }
            af_verdict cv;
            af_verdict_init(&cv);
            runner(cand, workdir, opts->user, &cv);
            st->replays++;

            if (af_verdict_matches(&bv, &cv, cand)) {
                st->steps++;
                st->final = cv;
                accepted = 1;
                sb_printf(&log, "STEP %u round=%d replays=%u ACCEPT %s "
                                "[cat=%s dir=%s id=%s]\n",
                          st->steps, round + 1, st->replays, desc,
                          af_cat_name(cv.cat), af_dir_name(cv.dir),
                          cv.identity[0] ? cv.identity : "-");
                af_case_free(cur);
                cur = cand;
                break; /* greedy: restart the ordered scan */
            } else {
                sb_printf(&log, "try round=%d replays=%u REJECT %s "
                                "[got cat=%s dir=%s signo=%d id=%s]\n",
                          round + 1, st->replays, desc,
                          af_cat_name(cv.cat), af_dir_name(cv.dir), cv.signo,
                          cv.identity[0] ? cv.identity : "-");
                af_case_free(cand);
            }
        }
        free(ml.m);
        if (st->stopped == AF_REDUCE_CAPPED) break;
        if (!accepted) {
            st->stopped = AF_REDUCE_EXHAUSTED;
            sb_append(&log, "NEIGHBORHOOD_EXHAUSTED no acceptable move remains\n");
            break;
        }
    }

finish:
    if (opts->outdir && opts->outdir[0]) {
        char lp[1400];
        sb_printf(&log, "REDUCE_COMPLETE steps=%u replays=%u rounds=%u "
                        "stopped=%d final_category=%s final_direction=%s "
                        "final_identity=%s\n",
                  st->steps, st->replays, st->rounds, st->stopped,
                  af_cat_name(st->final.cat), af_dir_name(st->final.dir),
                  st->final.identity[0] ? st->final.identity : "-");
        if (st->stopped != AF_REDUCE_NO_FAILURE) {
            char cp[1400];
            snprintf(cp, sizeof cp, "%s/case.abi", opts->outdir);
            af_case_write(cur, cp);
            snprintf(st->final_case_path, sizeof st->final_case_path, "%s", cp);
        }
        snprintf(lp, sizeof lp, "%s/REDUCTION.txt", opts->outdir);
        af_file_write_str(lp, log.buf ? log.buf : "");
        snprintf(st->log_path, sizeof st->log_path, "%s", lp);
    }
    free(log.buf);
    af_case_free(cur);
    return rc;
}

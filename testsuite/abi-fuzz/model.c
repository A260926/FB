/*
 * model.c - ABI fuzz case model: type trees, stable identities,
 * deterministic generation and the line-based case file format.
 *
 * The case file is the single source of truth for replay: it stores the
 * complete type tree (with stable node ids), every input leaf bit
 * pattern keyed by its reduction-stable identity, and every return rule.
 * Replaying parses this file and regenerates the C sources; no random
 * numbers are involved.
 */
#define _POSIX_C_SOURCE 200809L
#include "abi_fuzz.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <sys/utsname.h>

/* ------------------------------------------------------------------ */
/* Scalar kind metadata                                                 */
/* ------------------------------------------------------------------ */

static const struct {
    const char *name;
    const char *ctype;
    const char *ffi;
    unsigned bytes;
    int isfloat;
} kinfo[AF_K_N] = {
    [AF_K_I8]  = { "int8_t",   "int8_t",   "ffi_type_sint8",  1, 0 },
    [AF_K_U16] = { "uint16_t", "uint16_t", "ffi_type_uint16", 2, 0 },
    [AF_K_I32] = { "int32_t",  "int32_t",  "ffi_type_sint32", 4, 0 },
    [AF_K_U64] = { "uint64_t", "uint64_t", "ffi_type_uint64", 8, 0 },
    [AF_K_F32] = { "float",    "float",    "ffi_type_float",  4, 1 },
    [AF_K_F64] = { "double",   "double",   "ffi_type_double", 8, 1 },
};

const char *af_kind_name(af_kind k)  { return (unsigned)k < AF_K_N ? kinfo[k].name : "?"; }
const char *af_kind_ctype(af_kind k) { return (unsigned)k < AF_K_N ? kinfo[k].ctype : "?"; }
const char *af_kind_ffi(af_kind k)   { return (unsigned)k < AF_K_N ? kinfo[k].ffi : "ffi_type_void"; }
unsigned af_kind_bytes(af_kind k)    { return (unsigned)k < AF_K_N ? kinfo[k].bytes : 0; }
int af_kind_is_float(af_kind k)      { return (unsigned)k < AF_K_N ? kinfo[k].isfloat : 0; }

af_kind af_kind_parse(const char *s)
{
    for (unsigned k = 0; k < AF_K_N; ++k)
        if (!strcmp(s, kinfo[k].name)) return (af_kind)k;
    return AF_K_N;
}

uint64_t af_kind_mask(af_kind k)
{
    unsigned b = af_kind_bytes(k);
    if (b >= 8) return ~(uint64_t)0;
    return (UINT64_C(1) << (b * 8)) - 1;
}

uint64_t af_bits_from_double(af_kind k, double v)
{
    uint64_t b = 0;
    if (k == AF_K_F32) {
        float f = (float)v;
        uint32_t u;
        memcpy(&u, &f, sizeof u);
        b = u;
    } else if (k == AF_K_F64) {
        uint64_t u;
        memcpy(&u, &v, sizeof u);
        b = u;
    } else {
        int64_t iv = (int64_t)v;
        memcpy(&b, &iv, sizeof b);
    }
    return b & af_kind_mask(k);
}

/* ------------------------------------------------------------------ */
/* RNG                                                                 */
/* ------------------------------------------------------------------ */

void af_rng_seed(af_rng *r, uint64_t seed)
{
    r->s = seed ? seed : UINT64_C(0x9e3779b97f4a7c15);
}

uint64_t af_rng_u64(af_rng *r)
{
    uint64_t x = r->s;
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    r->s = x;
    return x;
}

unsigned af_rng_range(af_rng *r, unsigned n)
{
    if (n == 0) return 0;
    return (unsigned)(af_rng_u64(r) % n);
}

/* ------------------------------------------------------------------ */
/* Case lifecycle                                                       */
/* ------------------------------------------------------------------ */

void af_case_init(af_case *c)
{
    struct utsname u;
    memset(c, 0, sizeof *c);
    c->seed = 1;
    if (uname(&u) == 0)
        snprintf(c->host, sizeof c->host, "%s-%s", u.machine, u.sysname);
    else
        snprintf(c->host, sizeof c->host, "unknown");
}

static void free_node(af_node *n)
{
    if (!n) return;
    if (n->nk == AF_N_STRUCT) free(n->mem);
    if (n->nk == AF_N_ARRAY) free_node(n->elem);
    free(n);
}

void af_node_free(af_node *n) { free_node(n); }

void af_case_free(af_case *c)
{
    size_t i;
    if (!c) return;
    for (i = 0; i < c->nparams; ++i) free_node(c->params[i].type);
    free_node(c->ret);
    free(c->rules);
    free(c->in);
    free(c->out);
    memset(c, 0, sizeof *c);
}

static af_node *clone_node(const af_node *n)
{
    af_node *d;
    size_t i;
    if (!n) return NULL;
    d = (af_node *)calloc(1, sizeof *d);
    if (!d) return NULL;
    memcpy(d->id, n->id, sizeof d->id);
    d->nk = n->nk;
    d->kind = n->kind;
    d->len = n->len;
    if (n->nk == AF_N_STRUCT) {
        d->nm = n->nm;
        d->mem = (af_node **)calloc(n->nm ? n->nm : 1, sizeof *d->mem);
        for (i = 0; i < n->nm; ++i) d->mem[i] = clone_node(n->mem[i]);
    } else if (n->nk == AF_N_ARRAY) {
        d->elem = clone_node(n->elem);
    }
    return d;
}

af_case *af_case_clone(const af_case *c)
{
    af_case *d;
    size_t i;
    d = (af_case *)calloc(1, sizeof *d);
    if (!d) return NULL;
    *d = *c;
    for (i = 0; i < c->nparams; ++i)
        d->params[i].type = clone_node(c->params[i].type);
    d->ret = clone_node(c->ret);
    if (c->nrules) {
        d->rules = (af_rule *)malloc(c->nrules * sizeof *d->rules);
        memcpy(d->rules, c->rules, c->nrules * sizeof *d->rules);
    }
    if (c->nin) {
        d->in = (af_occ *)malloc(c->nin * sizeof *d->in);
        memcpy(d->in, c->in, c->nin * sizeof *d->in);
    }
    if (c->nout) {
        d->out = (af_occ *)malloc(c->nout * sizeof *d->out);
        memcpy(d->out, c->out, c->nout * sizeof *d->out);
    }
    return d;
}

/* ------------------------------------------------------------------ */
/* Node / case builders                                                 */
/* ------------------------------------------------------------------ */

static char *dup_id(const char *id, char *dst, size_t cap)
{
    snprintf(dst, cap, "%s", id ? id : "n");
    return dst;
}

af_node *af_new_leaf(af_case *c, af_kind k)
{
    af_node *n = (af_node *)calloc(1, sizeof *n);
    if (!n) return NULL;
    n->nk = AF_N_LEAF;
    n->kind = k;
    snprintf(n->id, sizeof n->id, "L%u", c->idc++);
    return n;
}

af_node *af_new_leaf_named(af_case *c, af_kind k, const char *id)
{
    af_node *n = (af_node *)calloc(1, sizeof *n);
    if (!n) return NULL;
    n->nk = AF_N_LEAF;
    n->kind = k;
    dup_id(id, n->id, sizeof n->id);
    (void)c;
    return n;
}

af_node *af_new_struct(af_case *c, af_node **members, size_t n)
{
    af_node *s = (af_node *)calloc(1, sizeof *s);
    if (!s) return NULL;
    s->nk = AF_N_STRUCT;
    s->mem = members;
    s->nm = n;
    snprintf(s->id, sizeof s->id, "S%u", c->idc++);
    return s;
}

af_node *af_new_struct_named(af_case *c, const char *id,
                             af_node **members, size_t n)
{
    af_node *s = (af_node *)calloc(1, sizeof *s);
    if (!s) return NULL;
    s->nk = AF_N_STRUCT;
    s->mem = members;
    s->nm = n;
    dup_id(id, s->id, sizeof s->id);
    (void)c;
    return s;
}

af_node *af_new_array(af_case *c, af_node *elem, size_t len)
{
    af_node *a = (af_node *)calloc(1, sizeof *a);
    if (!a) return NULL;
    a->nk = AF_N_ARRAY;
    a->elem = elem;
    a->len = len ? len : 1;
    snprintf(a->id, sizeof a->id, "A%u", c->idc++);
    return a;
}

af_node *af_new_array_named(af_case *c, const char *id, af_node *elem, size_t len)
{
    af_node *a = (af_node *)calloc(1, sizeof *a);
    if (!a) return NULL;
    a->nk = AF_N_ARRAY;
    a->elem = elem;
    a->len = len ? len : 1;
    dup_id(id, a->id, sizeof a->id);
    (void)c;
    return a;
}

int af_add_param(af_case *c, const char *pid, af_node *type)
{
    if (c->nparams >= AF_MAX_PARAMS) return -1;
    snprintf(c->params[c->nparams].id, sizeof c->params[0].id, "%s", pid);
    c->params[c->nparams].type = type;
    ++c->nparams;
    return 0;
}

void af_set_return(af_case *c, af_node *ret)
{
    free_node(c->ret);
    c->ret = ret;
}

int af_add_rule(af_case *c, const char *ret_ident, af_rop op,
                const char *s1, const char *s2, int64_t imm, uint64_t cbits)
{
    af_rule *r;
    af_rule *nr = (af_rule *)realloc(c->rules, (c->nrules + 1) * sizeof *nr);
    if (!nr) return -1;
    c->rules = nr;
    r = &c->rules[c->nrules++];
    memset(r, 0, sizeof *r);
    snprintf(r->ret_ident, sizeof r->ret_ident, "%s", ret_ident ? ret_ident : "");
    r->op = op;
    if (s1) snprintf(r->src_ident1, sizeof r->src_ident1, "%s", s1);
    if (s2) snprintf(r->src_ident2, sizeof r->src_ident2, "%s", s2);
    r->imm = imm;
    r->const_bits = cbits;
    return 0;
}

/* ------------------------------------------------------------------ */
/* Occurrence collection (stable keys / idents / C field paths)         */
/* ------------------------------------------------------------------ */

typedef struct {
    af_occ *p;
    size_t n, cap;
} occlist;

static void occ_push(occlist *l, const af_occ *o)
{
    if (l->n == l->cap) {
        l->cap = l->cap ? l->cap * 2 : 64;
        l->p = (af_occ *)realloc(l->p, l->cap * sizeof *l->p);
    }
    l->p[l->n++] = *o;
}

static void make_ident(char *dst, size_t cap, const char *leaf_id,
                       const int *idx, int nidx)
{
    int i;
    snprintf(dst, cap, "%s", leaf_id);
    for (i = 0; i < nidx && i < AF_MAX_ARR_IDX; ++i) {
        size_t l = strlen(dst);
        snprintf(dst + l, cap - l, "[%d]", idx[i]);
    }
}

static void emit_leaf(occlist *l, const af_node *leaf, const char *key,
                      const char *fpath, const char *root_id,
                      const int *idx, int nidx)
{
    af_occ o;
    memset(&o, 0, sizeof o);
    snprintf(o.key, sizeof o.key, "%s", key);
    snprintf(o.fpath, sizeof o.fpath, "%s", fpath);
    snprintf(o.leaf_id, sizeof o.leaf_id, "%s", leaf->id);
    snprintf(o.root_id, sizeof o.root_id, "%s", root_id);
    o.kind = leaf->kind;
    o.nidx = nidx < AF_MAX_ARR_IDX ? nidx : AF_MAX_ARR_IDX;
    memcpy(o.idx, idx, (size_t)o.nidx * sizeof(int));
    make_ident(o.ident, sizeof o.ident, leaf->id, idx, o.nidx);
    occ_push(l, &o);
}

static void walk_struct(const af_node *s, const char *key_pfx,
                        const char *fp_pfx, const char *root_id,
                        const int *idx, int nidx, occlist *l);

static void walk_member(const af_node *m, const char *key, const char *fp,
                        const char *root_id, const int *idx, int nidx, occlist *l)
{
    if (m->nk == AF_N_LEAF) {
        emit_leaf(l, m, key, fp, root_id, idx, nidx);
    } else if (m->nk == AF_N_STRUCT) {
        walk_struct(m, key, fp, root_id, idx, nidx, l);
    } else if (m->nk == AF_N_ARRAY) {
        size_t i;
        for (i = 0; i < m->len; ++i) {
            char ki[AF_KEY_LEN], fi[AF_PATH_LEN];
            int idx2[AF_MAX_ARR_IDX];
            int n2 = nidx;
            memcpy(idx2, idx, (size_t)nidx * sizeof(int));
            if (n2 < AF_MAX_ARR_IDX) idx2[n2++] = (int)i;
            snprintf(ki, sizeof ki, "%s[%zu]", key, i);
            snprintf(fi, sizeof fi, "%s[%zu]", fp, i);
            if (m->elem->nk == AF_N_LEAF) {
                char kf[AF_KEY_LEN];
                snprintf(kf, sizeof kf, "%s/%s", ki, m->elem->id);
                emit_leaf(l, m->elem, kf, fi, root_id, idx2, n2);
            } else if (m->elem->nk == AF_N_STRUCT) {
                char ke[AF_KEY_LEN];
                snprintf(ke, sizeof ke, "%s/%s", ki, m->elem->id);
                walk_struct(m->elem, ke, fi, root_id, idx2, n2, l);
            }
        }
    }
}

static void walk_struct(const af_node *s, const char *key_pfx,
                        const char *fp_pfx, const char *root_id,
                        const int *idx, int nidx, occlist *l)
{
    size_t j;
    for (j = 0; j < s->nm; ++j) {
        char key[AF_KEY_LEN], fp[AF_PATH_LEN];
        snprintf(key, sizeof key, "%s/%s", key_pfx, s->mem[j]->id);
        snprintf(fp, sizeof fp, "%s.f_%s", fp_pfx, s->mem[j]->id);
        walk_member(s->mem[j], key, fp, root_id, idx, nidx, l);
    }
}

static void collect_root(const af_node *root, const char *root_label, occlist *l)
{
    char base[AF_KEY_LEN];
    int noidx[1] = { 0 };
    if (!root) return;
    snprintf(base, sizeof base, "%s/%s", root_label, root->id);
    if (root->nk == AF_N_LEAF) {
        emit_leaf(l, root, base, "", root_label, noidx, 0);
    } else if (root->nk == AF_N_STRUCT) {
        walk_struct(root, base, "", root_label, noidx, 0, l);
    }
    /* top-level arrays are not part of the allowed scope */
}

int af_case_recollect(af_case *c)
{
    occlist in = {0}, out = {0};
    af_occ *oldin = c->in;
    size_t oldnin = c->nin;
    size_t i, j;

    for (i = 0; i < c->nparams; ++i)
        collect_root(c->params[i].type, c->params[i].id, &in);
    if (c->ret) collect_root(c->ret, "RET", &out);

    /* Preserve input value bits by stable ident across mutations. */
    for (i = 0; i < in.n; ++i) {
        for (j = 0; j < oldnin; ++j) {
            if (!strcmp(in.p[i].ident, oldin[j].ident)) {
                in.p[i].bits = oldin[j].bits;
                break;
            }
        }
    }
    free(oldin);
    free(c->out);

    c->in = in.p;
    c->nin = in.n;
    c->out = out.p;
    c->nout = out.n;
    return 0;
}

const af_occ *af_find_in_ident(const af_case *c, const char *ident)
{
    size_t i;
    for (i = 0; i < c->nin; ++i)
        if (!strcmp(c->in[i].ident, ident)) return &c->in[i];
    return NULL;
}

const af_occ *af_find_out_ident(const af_case *c, const char *ident)
{
    size_t i;
    for (i = 0; i < c->nout; ++i)
        if (!strcmp(c->out[i].ident, ident)) return &c->out[i];
    return NULL;
}

int af_case_has_ident(const af_case *c, const char *ident)
{
    return af_find_in_ident(c, ident) || af_find_out_ident(c, ident);
}

int af_case_guard_present(const af_case *c, const char *guard_id)
{
    /* Guard ids look like "arg:<pid>:<direction>:<side>" or
     * "ret:<direction>:<side>".  The parameter token must still exist. */
    const char *p = strstr(guard_id, "arg:");
    if (p) {
        char pid[AF_ID_LEN];
        const char *q = p + 4;
        size_t i = 0;
        while (*q && *q != ':' && i + 1 < sizeof pid) pid[i++] = *q++;
        pid[i] = 0;
        for (i = 0; i < c->nparams; ++i)
            if (!strcmp(c->params[i].id, pid)) return 1;
        return 0;
    }
    if (strstr(guard_id, "ret:")) return c->ret != NULL;
    return 1;
}

void af_set_in_bits(af_case *c, const char *ident, uint64_t bits)
{
    af_occ *o = (af_occ *)af_find_in_ident(c, ident);
    if (o) o->bits = bits & af_kind_mask(o->kind);
}

void af_set_in_num(af_case *c, const char *ident, double v)
{
    const af_occ *o = af_find_in_ident(c, ident);
    if (o) af_set_in_bits(c, ident, af_bits_from_double(o->kind, v));
}

/* ------------------------------------------------------------------ */
/* Value pools                                                         */
/* ------------------------------------------------------------------ */

/* Exact, finite float values that are exactly representable in float
 * (and therefore in double).  Small integers and simple binary fractions. */
static const double float_pool_full[] = {
    0.0, -0.0, 1.0, -1.0, 2.0, -2.0, 3.0, -3.0, 4.0, 8.0, 16.0, 32.0,
    64.0, 100.0, 256.0, 1024.0, 0.5, -0.5, 0.25, 0.125, 1.5, 2.5, 7.75,
    12.125, 24.75, 31.625, 32.25, 100.5
};
static const double float_pool_safe[] = {
    0.0, 1.0, -1.0, 2.0, -2.0, 3.0, 4.0, 8.0, 0.5, -0.5, 1.5
};

/* Curated integer bit patterns (already width-correct for the kind). */
static const uint64_t int_full[AF_K_N][8] = {
    /* I8 */  { 0x00, 0x01, 0x7f, 0x80, 0xff, 0xfe, 0x40, 0x02 },
    /* U16 */ { 0x0000, 0x0001, 0x0002, 0x00ff, 0x0100, 0x7fff, 0x8000, 0xffff },
    /* I32 */ { 0x00000000, 0x00000001, 0xffffffff, 0x7fffffff,
                0x80000000, 0x12345678, 0xfffffffe, 0x00000002 },
    /* U64 */ { 0x0000000000000000ULL, 0x0000000000000001ULL,
                0xffffffffffffffffULL, 0x8000000000000000ULL,
                0x123456789abcdef0ULL, 0x00000000deadbeefULL,
                0x00000000000000ffULL, 0x0000000000000100ULL },
    /* F32/F64 unused here */ {0,0,0,0,0,0,0,0},
    {0,0,0,0,0,0,0,0}
};
static const uint64_t int_safe_signed[AF_K_N][6] = {
    [AF_K_I8]  = { 0, 1, -1 & 0xff, 2, -2 & 0xff, 8 },
    [AF_K_I32] = { 0, 1, 0xffffffffu, 2, 0xfffffffeu, 8 },
    [AF_K_F32] = {0,0,0,0,0,0},
    [AF_K_F64] = {0,0,0,0,0,0},
    [AF_K_U16] = { 0, 1, 2, 3, 7, 16 },
    [AF_K_U64] = { 0, 1, 2, 3, 7, 16 },
};

static uint64_t pick_value(af_rng *r, af_kind k, int safe)
{
    if (k == AF_K_F32 || k == AF_K_F64) {
        const double *pool = safe ? float_pool_safe : float_pool_full;
        size_t n = safe ? sizeof float_pool_safe / sizeof *float_pool_safe
                        : sizeof float_pool_full / sizeof *float_pool_full;
        double v = pool[af_rng_range(r, (unsigned)n)];
        return af_bits_from_double(k, v);
    }
    if (safe) {
        uint64_t b = int_safe_signed[k][af_rng_range(r, 6)];
        return b & af_kind_mask(k);
    }
    return int_full[k][af_rng_range(r, 8)] & af_kind_mask(k);
}

/*
 * Domain for leaves that feed a generated RULE.  Every value here is
 * non-negative, small and exactly representable in all six scalar kinds,
 * so any cross-kind COPY/ADD conversion the code generator emits is
 * defined and exact (or a well-defined truncation), and ADD2/ADD_IMM
 * results stay inside int8 range.  This keeps the rule reference
 * deterministic across the native and expected translation units and
 * isolates ABI marshalling as the only thing under test.  Leaves that do
 * not feed rules keep the full boundary/exact pools above.
 */
static uint64_t pick_rule_safe(af_rng *r, af_kind k)
{
    static const uint64_t ints[] = { 0, 1, 2, 3, 4, 7, 8, 16 };
    static const double flts[] = {
        0.0, 1.0, 2.0, 3.0, 4.0, 8.0, 16.0, 0.5, 1.5, 2.5
    };
    if (k == AF_K_F32) {
        float f = (float)flts[af_rng_range(r, (unsigned)(sizeof flts / sizeof *flts))];
        uint32_t u;
        memcpy(&u, &f, sizeof u);
        return u;
    }
    if (k == AF_K_F64) {
        double d = flts[af_rng_range(r, (unsigned)(sizeof flts / sizeof *flts))];
        uint64_t u;
        memcpy(&u, &d, sizeof u);
        return u;
    }
    return ints[af_rng_range(r, (unsigned)(sizeof ints / sizeof *ints))]
           & af_kind_mask(k);
}

/* ------------------------------------------------------------------ */
/* Random case generation                                               */
/* ------------------------------------------------------------------ */

static af_node *gen_leaf(af_case *c, af_rng *r, size_t *budget)
{
    af_kind k = (af_kind)af_rng_range(r, AF_K_N);
    if (*budget == 0) k = AF_K_I8;
    if (*budget) --*budget;
    return af_new_leaf(c, k);
}

static af_node *gen_array(af_case *c, af_rng *r, int depth, size_t *budget);
static af_node *gen_type(af_case *c, af_rng *r, int depth, size_t *budget)
{
    unsigned roll = af_rng_range(r, 100);
    if (depth <= 0 || *budget <= 1 || roll < 42)
        return gen_leaf(c, r, budget);
    /* struct */
    size_t nm = 1 + af_rng_range(r, 5);
    af_node **ms = (af_node **)malloc(nm * sizeof *ms);
    size_t made = 0;
    while (made < nm && *budget > 0) {
        unsigned mr = af_rng_range(r, 100);
        af_node *m;
        if (mr < 50) {
            m = gen_leaf(c, r, budget);
        } else if (mr < 78 && depth > 1) {
            m = gen_type(c, r, depth - 1, budget);
        } else {
            m = gen_array(c, r, depth - 1, budget);
        }
        if (m) ms[made++] = m;
    }
    if (made == 0) { free(ms); return gen_leaf(c, r, budget); }
    return af_new_struct(c, ms, made);
}

static af_node *gen_array(af_case *c, af_rng *r, int depth, size_t *budget)
{
    size_t len = 1 + af_rng_range(r, 4);
    af_node *e;
    if (len > *budget) len = *budget ? *budget : 1;
    if (af_rng_range(r, 100) < 55 || depth <= 1 || *budget < len + 1) {
        e = gen_leaf(c, r, budget); /* consumes 1 */
        /* Account for the remaining identical slots: the leaf node is a
         * single declaration repeated len times; budget counts occurrences. */
        size_t used = 1;
        while (used < len && *budget > 0) { --*budget; ++used; }
    } else {
        e = gen_type(c, r, depth - 1, budget);
        /* gen_type already consumed the subtree occurrences once; the
         * array repeats it len times, so charge (len-1) extra copies by
         * counting the subtree leaf count. */
        size_t sub = af_node_occ_count(e);
        size_t extra = (len - 1) * sub;
        if (extra > *budget) len = 1; /* keep it legal under budget */
        else *budget -= extra;
    }
    return af_new_array(c, e, len);
}

size_t af_node_occ_count(const af_node *n)
{
    size_t i, total = 0;
    if (!n) return 0;
    if (n->nk == AF_N_LEAF) return 1;
    if (n->nk == AF_N_STRUCT)
        for (i = 0; i < n->nm; ++i) total += af_node_occ_count(n->mem[i]);
    if (n->nk == AF_N_ARRAY) total = n->len * af_node_occ_count(n->elem);
    return total;
}

static af_node *gen_small_return(af_case *c, af_rng *r)
{
    /* Only <=4-byte leaves so the aggregate stays small (<= ~32 bytes). */
    static const af_kind smallk[4] = { AF_K_I8, AF_K_U16, AF_K_I32, AF_K_F32 };
    size_t nm = 2 + af_rng_range(r, 5);
    af_node **ms = (af_node **)malloc(nm * sizeof *ms);
    size_t made = 0;
    size_t budget = 8;
    while (made < nm && budget > 0) {
        unsigned mr = af_rng_range(r, 100);
        af_node *m;
        if (mr < 60) {
            af_kind k = smallk[af_rng_range(r, 4)];
            m = af_new_leaf(c, k);
            --budget;
        } else if (mr < 85) {
            size_t len = 1 + af_rng_range(r, 3);
            if (len > budget) len = budget;
            af_kind k = smallk[af_rng_range(r, 4)];
            m = af_new_array(c, af_new_leaf(c, k), len);
            budget -= len;
        } else {
            af_node *a = af_new_leaf(c, smallk[af_rng_range(r, 4)]);
            af_node *b = af_new_leaf(c, smallk[af_rng_range(r, 4)]);
            af_node **inner = (af_node **)malloc(2 * sizeof *inner);
            inner[0] = a; inner[1] = b;
            m = af_new_struct(c, inner, 2);
            budget -= 2;
        }
        if (m) ms[made++] = m;
    }
    return af_new_struct(c, ms, made);
}

static af_node *gen_big_return(af_case *c, af_rng *r)
{
    /* Guarantee well over 32 bytes: several 8-byte scalar occurrences. */
    af_node **ms = (af_node **)malloc(6 * sizeof *ms);
    size_t n = 0;
    size_t ulen = 3 + af_rng_range(r, 2);          /* 3..4 uint64 */
    size_t dlen = 2 + af_rng_range(r, 2);          /* 2..3 double */
    ms[n++] = af_new_array(c, af_new_leaf(c, AF_K_U64), ulen);
    ms[n++] = af_new_array(c, af_new_leaf(c, AF_K_F64), dlen);
    ms[n++] = af_new_leaf(c, AF_K_U64);
    ms[n++] = af_new_leaf(c, AF_K_F64);
    ms[n++] = af_new_array(c, af_new_leaf(c, AF_K_F32), 2 + af_rng_range(r, 3));
    ms[n++] = af_new_array(c, af_new_leaf(c, AF_K_I32), 2 + af_rng_range(r, 3));
    return af_new_struct(c, ms, n);
}

static void assign_random_values(af_case *c, af_rng *r)
{
    size_t i, k;
    /* Mark idents that feed rules; their values stay small and exact so
     * generated arithmetic is bounded and defined. */
    for (i = 0; i < c->nin; ++i) {
        int safe = 0;
        for (k = 0; k < c->nrules; ++k) {
            const af_rule *ru = &c->rules[k];
            if (ru->op == AF_R_CONST) continue;
            if (!strcmp(ru->src_ident1, c->in[i].ident) ||
                (ru->op == AF_R_ADD2 && !strcmp(ru->src_ident2, c->in[i].ident))) {
                safe = 1;
                break;
            }
        }
        if (safe)
            c->in[i].bits = pick_rule_safe(r, c->in[i].kind);
        else
            c->in[i].bits = pick_value(r, c->in[i].kind, 0);
    }
}

int af_build_random(af_rng *rng, uint64_t seed, unsigned seq, af_case *c)
{
    unsigned nparams = af_rng_range(rng, AF_MAX_PARAMS + 1); /* 0..12 */
    unsigned bucket = af_rng_range(rng, 3);
    size_t i;

    af_case_init(c);
    c->seed = seed;
    snprintf(c->caseid, sizeof c->caseid, "r%llu-%03u",
             (unsigned long long)seed, seq);
    snprintf(c->archetype, sizeof c->archetype, "random-bucket%u", bucket);

    for (i = 0; i < nparams; ++i) {
        char pid[AF_ID_LEN];
        size_t budget = AF_MAX_LEAVES;
        af_node *t = gen_type(c, rng, AF_MAX_STRUCT_DEPTH, &budget);
        snprintf(pid, sizeof pid, "P%zu", i);
        if (af_add_param(c, pid, t) != 0) break;
    }

    if (bucket == 0)
        af_set_return(c, af_new_leaf(c, (af_kind)af_rng_range(rng, AF_K_N)));
    else if (bucket == 1)
        af_set_return(c, gen_small_return(c, rng));
    else
        af_set_return(c, gen_big_return(c, rng));

    af_case_recollect(c);

    /* Build one rule per return leaf; every rule depends on input leaves
     * when any exist, otherwise emits a deterministic constant. */
    for (i = 0; i < c->nout; ++i) {
        const af_occ *ro = &c->out[i];
        if (c->nin == 0) {
            uint64_t cb = pick_rule_safe(rng, ro->kind);
            af_add_rule(c, ro->ident, AF_R_CONST, NULL, NULL, 0, cb);
        } else {
            unsigned op = af_rng_range(rng, 100);
            const af_occ *s1 = &c->in[af_rng_range(rng, c->nin)];
            if (op < 38) {
                af_add_rule(c, ro->ident, AF_R_COPY, s1->ident, NULL, 0, 0);
            } else if (op < 70) {
                int64_t imm = 1 + (int64_t)af_rng_range(rng, 3);
                af_add_rule(c, ro->ident, AF_R_ADD_IMM, s1->ident, NULL, imm, 0);
            } else {
                const af_occ *s2 = &c->in[af_rng_range(rng, c->nin)];
                af_add_rule(c, ro->ident, AF_R_ADD2, s1->ident, s2->ident, 0, 0);
            }
        }
    }

    assign_random_values(c, rng);
    return 0;
}

/* ------------------------------------------------------------------ */
/* Handcrafted fixed archetypes                                        */
/* ------------------------------------------------------------------ */

const char *af_fixed_name(unsigned index)
{
    static const char *names[AF_FIXED_COUNT] = {
        "base-b-nested-float",
        "hfa-float4",
        "hfa-double2",
        "class-split-ff-ii",
        "mixed-int-float-nested",
        "nested-tail-padding",
        "register-exhaust-12",
        "big-return-large",
        "zero-param-scalar",
    };
    return index < AF_FIXED_COUNT ? names[index] : "?";
}

static int build_fixed_0(af_case *c)
{
    /* Exact shape of task_support/baseline.c and upstream
     * nested_struct13.c: B { float x; A { float a,b } y; }.
     * c is already initialized by af_build_fixed(). */
    af_node *px = af_new_leaf_named(c, AF_K_F32, "PX");
    af_node *a1 = af_new_leaf_named(c, AF_K_F32, "BA1");
    af_node *a2 = af_new_leaf_named(c, AF_K_F32, "BA2");
    af_node **am = (af_node **)malloc(2 * sizeof *am);
    am[0] = a1; am[1] = a2;
    af_node *ba = af_new_struct_named(c, "BA", am, 2);
    af_node *bx = af_new_leaf_named(c, AF_K_F32, "BX");
    af_node **bm = (af_node **)malloc(2 * sizeof *bm);
    bm[0] = bx; bm[1] = ba;
    af_node *bb = af_new_struct_named(c, "BB", bm, 2);

    /* Return type is a distinct but identical tree with R-prefixed ids. */
    af_node *rx = af_new_leaf_named(c, AF_K_F32, "RBX");
    af_node *ra1 = af_new_leaf_named(c, AF_K_F32, "RBA1");
    af_node *ra2 = af_new_leaf_named(c, AF_K_F32, "RBA2");
    af_node **ram = (af_node **)malloc(2 * sizeof *ram);
    ram[0] = ra1; ram[1] = ra2;
    af_node *rba = af_new_struct_named(c, "RBA", ram, 2);
    af_node **rbm = (af_node **)malloc(2 * sizeof *rbm);
    rbm[0] = rx; rbm[1] = rba;
    af_node *rbb = af_new_struct_named(c, "RBB", rbm, 2);

    c->seed = 3016;
    snprintf(c->caseid, sizeof c->caseid, "fixed-00-base-b");
    snprintf(c->archetype, sizeof c->archetype, "%s", af_fixed_name(0));

    af_add_param(c, "P0", px);
    af_add_param(c, "P1", bb);
    af_set_return(c, rbb);
    af_case_recollect(c);

    af_set_in_num(c, "PX", 12.125);
    af_set_in_num(c, "BX", 24.75);
    af_set_in_num(c, "BA1", 31.625);
    af_set_in_num(c, "BA2", 32.25);

    af_add_rule(c, "RBX", AF_R_ADD2, "PX", "BX", 0, 0);
    af_add_rule(c, "RBA1", AF_R_ADD2, "PX", "BA1", 0, 0);
    af_add_rule(c, "RBA2", AF_R_ADD2, "PX", "BA2", 0, 0);
    return 0;
}

static int build_fixed_1(af_case *c)
{
    /* Homogeneous float aggregate of 4 floats (HFA S4, 16 bytes). */
    af_node **hm = (af_node **)malloc(4 * sizeof *hm);
    const char *ids[4] = { "H0", "H1", "H2", "H3" };
    int i;
    for (i = 0; i < 4; ++i) hm[i] = af_new_leaf_named(c, AF_K_F32, ids[i]);
    af_node *hf = af_new_struct_named(c, "HF4", hm, 4);
    af_node *pf = af_new_leaf_named(c, AF_K_F32, "PF");

    af_node **rm = (af_node **)malloc(4 * sizeof *rm);
    const char *rids[4] = { "RH0", "RH1", "RH2", "RH3" };
    for (i = 0; i < 4; ++i) rm[i] = af_new_leaf_named(c, AF_K_F32, rids[i]);
    af_node *rhf = af_new_struct_named(c, "RHF4", rm, 4);

    af_case_init(c);
    c->seed = 3016;
    snprintf(c->caseid, sizeof c->caseid, "fixed-01-hfa-float4");
    snprintf(c->archetype, sizeof c->archetype, "%s", af_fixed_name(1));
    /* Rebuild because af_case_init wiped the nodes created above on c
     * (nodes are not owned until attached; recreate cleanly). */
    hm = (af_node **)malloc(4 * sizeof *hm);
    for (i = 0; i < 4; ++i) hm[i] = af_new_leaf_named(c, AF_K_F32, ids[i]);
    hf = af_new_struct_named(c, "HF4", hm, 4);
    pf = af_new_leaf_named(c, AF_K_F32, "PF");
    rm = (af_node **)malloc(4 * sizeof *rm);
    for (i = 0; i < 4; ++i) rm[i] = af_new_leaf_named(c, AF_K_F32, rids[i]);
    rhf = af_new_struct_named(c, "RHF4", rm, 4);

    af_add_param(c, "P0", hf);
    af_add_param(c, "P1", pf);
    af_set_return(c, rhf);
    af_case_recollect(c);

    af_set_in_num(c, "H0", 1.5);
    af_set_in_num(c, "H1", 2.25);
    af_set_in_num(c, "H2", 3.125);
    af_set_in_num(c, "H3", 4.5);
    af_set_in_num(c, "PF", 10.0);
    for (i = 0; i < 4; ++i)
        af_add_rule(c, rids[i], AF_R_ADD_IMM, ids[i], NULL, i + 1, 0);
    return 0;
}

static int build_fixed_2(af_case *c)
{
    /* Homogeneous double aggregate (D2, 16 bytes, align 8). */
    af_node *d0 = af_new_leaf_named(c, AF_K_F64, "D0");
    af_node *d1 = af_new_leaf_named(c, AF_K_F64, "D1");
    af_node **dm = (af_node **)malloc(2 * sizeof *dm); dm[0] = d0; dm[1] = d1;
    af_node *hd = af_new_struct_named(c, "HD2", dm, 2);
    af_node *qi = af_new_leaf_named(c, AF_K_U64, "QI");

    af_node *rd0 = af_new_leaf_named(c, AF_K_F64, "RD0");
    af_node *rd1 = af_new_leaf_named(c, AF_K_F64, "RD1");
    af_node **rdm = (af_node **)malloc(2 * sizeof *rdm); rdm[0] = rd0; rdm[1] = rd1;
    af_node *rhd = af_new_struct_named(c, "RHD2", rdm, 2);

    af_case_init(c);
    c->seed = 3016;
    snprintf(c->caseid, sizeof c->caseid, "fixed-02-hfa-double2");
    snprintf(c->archetype, sizeof c->archetype, "%s", af_fixed_name(2));

    d0 = af_new_leaf_named(c, AF_K_F64, "D0");
    d1 = af_new_leaf_named(c, AF_K_F64, "D1");
    dm = (af_node **)malloc(2 * sizeof *dm); dm[0] = d0; dm[1] = d1;
    hd = af_new_struct_named(c, "HD2", dm, 2);
    qi = af_new_leaf_named(c, AF_K_U64, "QI");
    rd0 = af_new_leaf_named(c, AF_K_F64, "RD0");
    rd1 = af_new_leaf_named(c, AF_K_F64, "RD1");
    rdm = (af_node **)malloc(2 * sizeof *rdm); rdm[0] = rd0; rdm[1] = rd1;
    rhd = af_new_struct_named(c, "RHD2", rdm, 2);

    af_add_param(c, "P0", hd);
    af_add_param(c, "P1", qi);
    af_set_return(c, rhd);
    af_case_recollect(c);

    af_set_in_num(c, "D0", 2.5);
    af_set_in_num(c, "D1", 4.25);
    af_set_in_bits(c, "QI", 7);
    af_add_rule(c, "RD0", AF_R_ADD_IMM, "D0", NULL, 1, 0);
    af_add_rule(c, "RD1", AF_R_ADD2, "D1", "QI", 0, 0);
    return 0;
}

static int build_fixed_3(af_case *c)
{
    /* Same sizeof (8) and _Alignof (4) but FF2 is an HFA passed in two
     * vector registers while II2 is a plain integer composite packed in
     * one X register.  Return is a mixed {float,int32} 8-byte struct. */
    af_node *f0 = af_new_leaf_named(c, AF_K_F32, "FF0");
    af_node *f1 = af_new_leaf_named(c, AF_K_F32, "FF1");
    af_node **fm = (af_node **)malloc(2 * sizeof *fm); fm[0] = f0; fm[1] = f1;
    af_node *ff = af_new_struct_named(c, "FF2", fm, 2);

    af_node *i0 = af_new_leaf_named(c, AF_K_I32, "II0");
    af_node *i1 = af_new_leaf_named(c, AF_K_I32, "II1");
    af_node **im = (af_node **)malloc(2 * sizeof *im); im[0] = i0; im[1] = i1;
    af_node *ii = af_new_struct_named(c, "II2", im, 2);

    af_node *mf = af_new_leaf_named(c, AF_K_F32, "RMF");
    af_node *mi = af_new_leaf_named(c, AF_K_I32, "RMI");
    af_node **mm = (af_node **)malloc(2 * sizeof *mm); mm[0] = mf; mm[1] = mi;
    af_node *mx = af_new_struct_named(c, "RMX8", mm, 2);

    af_case_init(c);
    c->seed = 3016;
    snprintf(c->caseid, sizeof c->caseid, "fixed-03-class-split");
    snprintf(c->archetype, sizeof c->archetype, "%s", af_fixed_name(3));

    f0 = af_new_leaf_named(c, AF_K_F32, "FF0");
    f1 = af_new_leaf_named(c, AF_K_F32, "FF1");
    fm = (af_node **)malloc(2 * sizeof *fm); fm[0] = f0; fm[1] = f1;
    ff = af_new_struct_named(c, "FF2", fm, 2);
    i0 = af_new_leaf_named(c, AF_K_I32, "II0");
    i1 = af_new_leaf_named(c, AF_K_I32, "II1");
    im = (af_node **)malloc(2 * sizeof *im); im[0] = i0; im[1] = i1;
    ii = af_new_struct_named(c, "II2", im, 2);
    mf = af_new_leaf_named(c, AF_K_F32, "RMF");
    mi = af_new_leaf_named(c, AF_K_I32, "RMI");
    mm = (af_node **)malloc(2 * sizeof *mm); mm[0] = mf; mm[1] = mi;
    mx = af_new_struct_named(c, "RMX8", mm, 2);

    af_add_param(c, "P0", ff);
    af_add_param(c, "P1", ii);
    af_set_return(c, mx);
    af_case_recollect(c);

    af_set_in_num(c, "FF0", 2.0);
    af_set_in_num(c, "FF1", 3.0);
    af_set_in_bits(c, "II0", 10);
    af_set_in_bits(c, "II1", 20);
    af_add_rule(c, "RMF", AF_R_ADD2, "FF0", "FF1", 0, 0);
    af_add_rule(c, "RMI", AF_R_ADD2, "II0", "II1", 0, 0);
    return 0;
}

static int build_fixed_4(af_case *c)
{
    /* Rich mixed integer/float nesting with alignment holes and arrays. */
    af_node *ni = af_new_leaf_named(c, AF_K_I32, "iNI");
    af_node *nf = af_new_leaf_named(c, AF_K_F32, "iNF");
    af_node **nm = (af_node **)malloc(2 * sizeof *nm); nm[0] = ni; nm[1] = nf;
    af_node *inr = af_new_struct_named(c, "iINNER", nm, 2);

    af_node *m8  = af_new_leaf_named(c, AF_K_I8,  "iM8");
    af_node *m16 = af_new_leaf_named(c, AF_K_U16, "iM16");
    af_node *m32 = af_new_leaf_named(c, AF_K_I32, "iM32");
    af_node *mf  = af_new_leaf_named(c, AF_K_F32, "iMF");
    af_node *m64 = af_new_leaf_named(c, AF_K_U64, "iM64");
    af_node *md  = af_new_leaf_named(c, AF_K_F64, "iMD");
    af_node *ma  = af_new_array_named(c, "iMA", af_new_leaf_named(c, AF_K_U16, "iMAE"), 2);
    af_node *mb  = af_new_leaf_named(c, AF_K_I8,  "iMB");
    af_node **mm = (af_node **)malloc(8 * sizeof *mm);
    mm[0]=m8; mm[1]=m16; mm[2]=m32; mm[3]=mf; mm[4]=inr;
    mm[5]=m64; mm[6]=md; mm[7]=ma;
    /* add MB as 9th member: realloc */
    mm = (af_node **)realloc(mm, 9 * sizeof *mm); mm[8] = mb;
    af_node *mix = af_new_struct_named(c, "iMIX", mm, 9);
    af_node *pu = af_new_leaf_named(c, AF_K_U64, "iPU");

    /* Return tree, same shape, R ids. */
    af_node *rni = af_new_leaf_named(c, AF_K_I32, "rNI");
    af_node *rnf = af_new_leaf_named(c, AF_K_F32, "rNF");
    af_node **rnm = (af_node **)malloc(2 * sizeof *rnm); rnm[0]=rni; rnm[1]=rnf;
    af_node *rinr = af_new_struct_named(c, "rINNER", rnm, 2);
    af_node *rm8  = af_new_leaf_named(c, AF_K_I8,  "rM8");
    af_node *rm16 = af_new_leaf_named(c, AF_K_U16, "rM16");
    af_node *rm32 = af_new_leaf_named(c, AF_K_I32, "rM32");
    af_node *rmf  = af_new_leaf_named(c, AF_K_F32, "rMF");
    af_node *rm64 = af_new_leaf_named(c, AF_K_U64, "rM64");
    af_node *rmd  = af_new_leaf_named(c, AF_K_F64, "rMD");
    af_node *rma  = af_new_array_named(c, "rMA", af_new_leaf_named(c, AF_K_U16, "rMAE"), 2);
    af_node *rmb  = af_new_leaf_named(c, AF_K_I8,  "rMB");
    af_node **rmm = (af_node **)malloc(9 * sizeof *rmm);
    rmm[0]=rm8; rmm[1]=rm16; rmm[2]=rm32; rmm[3]=rmf; rmm[4]=rinr;
    rmm[5]=rm64; rmm[6]=rmd; rmm[7]=rma; rmm[8]=rmb;
    af_node *rmix = af_new_struct_named(c, "rMIX", rmm, 9);

    af_case_init(c);
    c->seed = 3016;
    snprintf(c->caseid, sizeof c->caseid, "fixed-04-mixed-nested");
    snprintf(c->archetype, sizeof c->archetype, "%s", af_fixed_name(4));

    /* Recreate everything after init (nodes above were orphaned by init). */
    ni = af_new_leaf_named(c, AF_K_I32, "iNI");
    nf = af_new_leaf_named(c, AF_K_F32, "iNF");
    nm = (af_node **)malloc(2 * sizeof *nm); nm[0]=ni; nm[1]=nf;
    inr = af_new_struct_named(c, "iINNER", nm, 2);
    m8  = af_new_leaf_named(c, AF_K_I8,  "iM8");
    m16 = af_new_leaf_named(c, AF_K_U16, "iM16");
    m32 = af_new_leaf_named(c, AF_K_I32, "iM32");
    mf  = af_new_leaf_named(c, AF_K_F32, "iMF");
    m64 = af_new_leaf_named(c, AF_K_U64, "iM64");
    md  = af_new_leaf_named(c, AF_K_F64, "iMD");
    ma  = af_new_array_named(c, "iMA", af_new_leaf_named(c, AF_K_U16, "iMAE"), 2);
    mb  = af_new_leaf_named(c, AF_K_I8,  "iMB");
    mm = (af_node **)malloc(9 * sizeof *mm);
    mm[0]=m8; mm[1]=m16; mm[2]=m32; mm[3]=mf; mm[4]=inr;
    mm[5]=m64; mm[6]=md; mm[7]=ma; mm[8]=mb;
    mix = af_new_struct_named(c, "iMIX", mm, 9);
    pu = af_new_leaf_named(c, AF_K_U64, "iPU");

    rni = af_new_leaf_named(c, AF_K_I32, "rNI");
    rnf = af_new_leaf_named(c, AF_K_F32, "rNF");
    rnm = (af_node **)malloc(2 * sizeof *rnm); rnm[0]=rni; rnm[1]=rnf;
    rinr = af_new_struct_named(c, "rINNER", rnm, 2);
    rm8  = af_new_leaf_named(c, AF_K_I8,  "rM8");
    rm16 = af_new_leaf_named(c, AF_K_U16, "rM16");
    rm32 = af_new_leaf_named(c, AF_K_I32, "rM32");
    rmf  = af_new_leaf_named(c, AF_K_F32, "rMF");
    rm64 = af_new_leaf_named(c, AF_K_U64, "rM64");
    rmd  = af_new_leaf_named(c, AF_K_F64, "rMD");
    rma  = af_new_array_named(c, "rMA", af_new_leaf_named(c, AF_K_U16, "rMAE"), 2);
    rmb  = af_new_leaf_named(c, AF_K_I8,  "rMB");
    rmm = (af_node **)malloc(9 * sizeof *rmm);
    rmm[0]=rm8; rmm[1]=rm16; rmm[2]=rm32; rmm[3]=rmf; rmm[4]=rinr;
    rmm[5]=rm64; rmm[6]=rmd; rmm[7]=rma; rmm[8]=rmb;
    rmix = af_new_struct_named(c, "rMIX", rmm, 9);

    af_add_param(c, "P0", mix);
    af_add_param(c, "P1", pu);
    af_set_return(c, rmix);
    af_case_recollect(c);

    /* Rich boundary / exact values; COPY rules preserve bits exactly. */
    af_set_in_bits(c, "iM8", 0x80);
    af_set_in_bits(c, "iM16", 0xffff);
    af_set_in_bits(c, "iM32", 0x7fffffff);
    af_set_in_num(c, "iMF", 31.625);
    af_set_in_bits(c, "iNI", 0x12345678);
    af_set_in_num(c, "iNF", 24.75);
    af_set_in_bits(c, "iM64", 0x123456789abcdef0ULL);
    af_set_in_num(c, "iMD", 32.25);
    af_set_in_bits(c, "iMAE[0]", 0x0102);
    af_set_in_bits(c, "iMAE[1]", 0x0304);
    af_set_in_bits(c, "iMB", 0x7f);
    af_set_in_bits(c, "iPU", 0x0fedcba987654321ULL);

    af_add_rule(c, "rM8", AF_R_COPY, "iM8", NULL, 0, 0);
    af_add_rule(c, "rM16", AF_R_COPY, "iM16", NULL, 0, 0);
    af_add_rule(c, "rM32", AF_R_ADD_IMM, "iM32", NULL, 0, 0); /* imm 0 -> COPY-ish */
    af_add_rule(c, "rMF", AF_R_COPY, "iMF", NULL, 0, 0);
    af_add_rule(c, "rNI", AF_R_COPY, "iNI", NULL, 0, 0);
    af_add_rule(c, "rNF", AF_R_ADD_IMM, "iNF", NULL, 1, 0);
    af_add_rule(c, "rM64", AF_R_COPY, "iPU", NULL, 0, 0);
    af_add_rule(c, "rMD", AF_R_COPY, "iMD", NULL, 0, 0);
    af_add_rule(c, "rMAE[0]", AF_R_COPY, "iMAE[0]", NULL, 0, 0);
    af_add_rule(c, "rMAE[1]", AF_R_COPY, "iMAE[1]", NULL, 0, 0);
    af_add_rule(c, "rMB", AF_R_ADD_IMM, "iMB", NULL, 1, 0);
    /* Fix the imm-0 rule: use COPY semantics instead via rule rewrite. */
    c->rules[2].op = AF_R_COPY;
    return 0;
}

static int build_fixed_5(af_case *c)
{
    /* Nested struct with conspicuous tail padding. */
    af_node *pu = af_new_leaf_named(c, AF_K_U64, "TPU");
    af_node **pm = (af_node **)malloc(1 * sizeof *pm); pm[0] = pu;
    af_node *pin = af_new_struct_named(c, "TIN", pm, 1);
    af_node *tc = af_new_leaf_named(c, AF_K_I8, "TC");
    af_node *td = af_new_leaf_named(c, AF_K_I8, "TD");
    af_node **tm = (af_node **)malloc(3 * sizeof *tm); tm[0]=tc; tm[1]=pin; tm[2]=td;
    af_node *tail = af_new_struct_named(c, "TAIL", tm, 3);
    af_node *pi32 = af_new_leaf_named(c, AF_K_I32, "TI32");

    af_node *rpu = af_new_leaf_named(c, AF_K_U64, "RTPU");
    af_node **rpm = (af_node **)malloc(1 * sizeof *rpm); rpm[0]=rpu;
    af_node *rpin = af_new_struct_named(c, "RTIN", rpm, 1);
    af_node *rtc = af_new_leaf_named(c, AF_K_I8, "RTC");
    af_node *rtd = af_new_leaf_named(c, AF_K_I8, "RTD");
    af_node **rtm = (af_node **)malloc(3 * sizeof *rtm); rtm[0]=rtc; rtm[1]=rpin; rtm[2]=rtd;
    af_node *rtail = af_new_struct_named(c, "RTAIL", rtm, 3);

    af_case_init(c);
    c->seed = 3016;
    snprintf(c->caseid, sizeof c->caseid, "fixed-05-tail-padding");
    snprintf(c->archetype, sizeof c->archetype, "%s", af_fixed_name(5));

    pu = af_new_leaf_named(c, AF_K_U64, "TPU");
    pm = (af_node **)malloc(1 * sizeof *pm); pm[0]=pu;
    pin = af_new_struct_named(c, "TIN", pm, 1);
    tc = af_new_leaf_named(c, AF_K_I8, "TC");
    td = af_new_leaf_named(c, AF_K_I8, "TD");
    tm = (af_node **)malloc(3 * sizeof *tm); tm[0]=tc; tm[1]=pin; tm[2]=td;
    tail = af_new_struct_named(c, "TAIL", tm, 3);
    pi32 = af_new_leaf_named(c, AF_K_I32, "TI32");

    rpu = af_new_leaf_named(c, AF_K_U64, "RTPU");
    rpm = (af_node **)malloc(1 * sizeof *rpm); rpm[0]=rpu;
    rpin = af_new_struct_named(c, "RTIN", rpm, 1);
    rtc = af_new_leaf_named(c, AF_K_I8, "RTC");
    rtd = af_new_leaf_named(c, AF_K_I8, "RTD");
    rtm = (af_node **)malloc(3 * sizeof *rtm); rtm[0]=rtc; rtm[1]=rpin; rtm[2]=rtd;
    rtail = af_new_struct_named(c, "RTAIL", rtm, 3);

    af_add_param(c, "P0", tail);
    af_add_param(c, "P1", pi32);
    af_set_return(c, rtail);
    af_case_recollect(c);

    af_set_in_bits(c, "TC", 0xfe);
    af_set_in_bits(c, "TPU", 0x0102030405060708ULL);
    af_set_in_bits(c, "TD", 0x7d);
    af_set_in_bits(c, "TI32", 0x42424242);
    af_add_rule(c, "RTC", AF_R_COPY, "TC", NULL, 0, 0);
    af_add_rule(c, "RTPU", AF_R_COPY, "TPU", NULL, 0, 0);
    af_add_rule(c, "RTD", AF_R_COPY, "TD", NULL, 0, 0);
    return 0;
}

static int build_fixed_6(af_case *c)
{
    /* 12 parameters: 8 scalar GP args fill x0-x7; an 8-byte integer
     * composite and a >16-byte composite then spill/by-reference; two
     * HFA aggregates consume vector registers independently. */
    af_node *e0 = af_new_leaf_named(c, AF_K_U64, "E0");
    af_node *e1 = af_new_leaf_named(c, AF_K_U64, "E1");
    af_node *e2 = af_new_leaf_named(c, AF_K_I32, "E2");
    af_node *e3 = af_new_leaf_named(c, AF_K_U16, "E3");
    af_node *e4 = af_new_leaf_named(c, AF_K_I8,  "E4");
    af_node *e5 = af_new_leaf_named(c, AF_K_U64, "E5");
    af_node *e6 = af_new_leaf_named(c, AF_K_I32, "E6");
    af_node *e7 = af_new_leaf_named(c, AF_K_U64, "E7");
    af_node *s8a = af_new_leaf_named(c, AF_K_I32, "E8A");
    af_node *s8b = af_new_leaf_named(c, AF_K_I32, "E8B");
    af_node **s8m = (af_node **)malloc(2 * sizeof *s8m); s8m[0]=s8a; s8m[1]=s8b;
    af_node *e8 = af_new_struct_named(c, "E8S", s8m, 2);
    af_node *f9a = af_new_leaf_named(c, AF_K_F32, "E9A");
    af_node *f9b = af_new_leaf_named(c, AF_K_F32, "E9B");
    af_node **f9m = (af_node **)malloc(2 * sizeof *f9m); f9m[0]=f9a; f9m[1]=f9b;
    af_node *e9 = af_new_struct_named(c, "E9F", f9m, 2);
    af_node *d10a = af_new_leaf_named(c, AF_K_F64, "E10A");
    af_node *d10b = af_new_leaf_named(c, AF_K_F64, "E10B");
    af_node **d10m = (af_node **)malloc(2 * sizeof *d10m); d10m[0]=d10a; d10m[1]=d10b;
    af_node *e10 = af_new_struct_named(c, "E10D", d10m, 2);
    af_node *b11a = af_new_array_named(c, "E11A", af_new_leaf_named(c, AF_K_U64, "E11AE"), 2);
    af_node *b11d = af_new_leaf_named(c, AF_K_F64, "E11D");
    af_node *b11i = af_new_array_named(c, "E11I", af_new_leaf_named(c, AF_K_I32, "E11IE"), 2);
    af_node **b11m = (af_node **)malloc(3 * sizeof *b11m);
    b11m[0]=b11a; b11m[1]=b11d; b11m[2]=b11i;
    af_node *e11 = af_new_struct_named(c, "E11B", b11m, 3);

    af_node *rr0 = af_new_leaf_named(c, AF_K_U64, "RR0");
    af_node *rrf = af_new_leaf_named(c, AF_K_F32, "RRF");
    af_node *rri = af_new_leaf_named(c, AF_K_I32, "RRI");
    af_node **rrm = (af_node **)malloc(3 * sizeof *rrm); rrm[0]=rr0; rrm[1]=rrf; rrm[2]=rri;
    af_node *rrs = af_new_struct_named(c, "RERS", rrm, 3);

    af_case_init(c);
    c->seed = 3016;
    snprintf(c->caseid, sizeof c->caseid, "fixed-06-register-exhaust-12");
    snprintf(c->archetype, sizeof c->archetype, "%s", af_fixed_name(6));

    e0 = af_new_leaf_named(c, AF_K_U64, "E0");
    e1 = af_new_leaf_named(c, AF_K_U64, "E1");
    e2 = af_new_leaf_named(c, AF_K_I32, "E2");
    e3 = af_new_leaf_named(c, AF_K_U16, "E3");
    e4 = af_new_leaf_named(c, AF_K_I8,  "E4");
    e5 = af_new_leaf_named(c, AF_K_U64, "E5");
    e6 = af_new_leaf_named(c, AF_K_I32, "E6");
    e7 = af_new_leaf_named(c, AF_K_U64, "E7");
    s8a = af_new_leaf_named(c, AF_K_I32, "E8A");
    s8b = af_new_leaf_named(c, AF_K_I32, "E8B");
    s8m = (af_node **)malloc(2 * sizeof *s8m); s8m[0]=s8a; s8m[1]=s8b;
    e8 = af_new_struct_named(c, "E8S", s8m, 2);
    f9a = af_new_leaf_named(c, AF_K_F32, "E9A");
    f9b = af_new_leaf_named(c, AF_K_F32, "E9B");
    f9m = (af_node **)malloc(2 * sizeof *f9m); f9m[0]=f9a; f9m[1]=f9b;
    e9 = af_new_struct_named(c, "E9F", f9m, 2);
    d10a = af_new_leaf_named(c, AF_K_F64, "E10A");
    d10b = af_new_leaf_named(c, AF_K_F64, "E10B");
    d10m = (af_node **)malloc(2 * sizeof *d10m); d10m[0]=d10a; d10m[1]=d10b;
    e10 = af_new_struct_named(c, "E10D", d10m, 2);
    b11a = af_new_array_named(c, "E11A", af_new_leaf_named(c, AF_K_U64, "E11AE"), 2);
    b11d = af_new_leaf_named(c, AF_K_F64, "E11D");
    b11i = af_new_array_named(c, "E11I", af_new_leaf_named(c, AF_K_I32, "E11IE"), 2);
    b11m = (af_node **)malloc(3 * sizeof *b11m);
    b11m[0]=b11a; b11m[1]=b11d; b11m[2]=b11i;
    e11 = af_new_struct_named(c, "E11B", b11m, 3);
    rr0 = af_new_leaf_named(c, AF_K_U64, "RR0");
    rrf = af_new_leaf_named(c, AF_K_F32, "RRF");
    rri = af_new_leaf_named(c, AF_K_I32, "RRI");
    rrm = (af_node **)malloc(3 * sizeof *rrm); rrm[0]=rr0; rrm[1]=rrf; rrm[2]=rri;
    rrs = af_new_struct_named(c, "RERS", rrm, 3);

    af_add_param(c, "P0", e0);  af_add_param(c, "P1", e1);
    af_add_param(c, "P2", e2);  af_add_param(c, "P3", e3);
    af_add_param(c, "P4", e4);  af_add_param(c, "P5", e5);
    af_add_param(c, "P6", e6);  af_add_param(c, "P7", e7);
    af_add_param(c, "P8", e8);  af_add_param(c, "P9", e9);
    af_add_param(c, "P10", e10); af_add_param(c, "P11", e11);
    af_set_return(c, rrs);
    af_case_recollect(c);

    af_set_in_bits(c, "E0", 3);
    af_set_in_bits(c, "E1", 4);
    af_set_in_bits(c, "E2", 0x11111111);
    af_set_in_bits(c, "E3", 0x2222);
    af_set_in_bits(c, "E4", 0x55);
    af_set_in_bits(c, "E5", 0x0102030405060708ULL);
    af_set_in_bits(c, "E6", 0x7fffffff);
    af_set_in_bits(c, "E7", 0xffffffffffffffffULL);
    af_set_in_bits(c, "E8A", 100);
    af_set_in_bits(c, "E8B", 200);
    af_set_in_num(c, "E9A", 1.5);
    af_set_in_num(c, "E9B", 2.5);
    af_set_in_num(c, "E10A", 12.125);
    af_set_in_num(c, "E10B", 32.25);
    af_set_in_bits(c, "E11AE[0]", 0xaaaaaaaaaaaaaaaaULL);
    af_set_in_bits(c, "E11AE[1]", 0x5555555555555555ULL);
    af_set_in_num(c, "E11D", 100.5);
    af_set_in_bits(c, "E11IE[0]", 0x12345678);
    af_set_in_bits(c, "E11IE[1]", 0x87654321);

    af_add_rule(c, "RR0", AF_R_ADD2, "E0", "E1", 0, 0);
    af_add_rule(c, "RRF", AF_R_ADD_IMM, "E9A", NULL, 1, 0);
    af_add_rule(c, "RRI", AF_R_ADD2, "E8A", "E8B", 0, 0);
    return 0;
}

static int build_fixed_7(af_case *c)
{
    /* 88-byte return aggregate: guaranteed hidden-sret (>32 bytes). */
    af_node *bp = af_new_leaf_named(c, AF_K_U64, "BP");
    af_node *sf0 = af_new_leaf_named(c, AF_K_F32, "SF0");
    af_node *sf1 = af_new_leaf_named(c, AF_K_F32, "SF1");
    af_node **sfm = (af_node **)malloc(2 * sizeof *sfm); sfm[0]=sf0; sfm[1]=sf1;
    af_node *bsm = af_new_struct_named(c, "BSMALL", sfm, 2);

    af_node *b0 = af_new_leaf_named(c, AF_K_U64, "RB0");
    af_node *b1 = af_new_leaf_named(c, AF_K_U64, "RB1");
    af_node *b2 = af_new_leaf_named(c, AF_K_U64, "RB2");
    af_node *b3 = af_new_leaf_named(c, AF_K_U64, "RB3");
    af_node *d0 = af_new_leaf_named(c, AF_K_F64, "RD0");
    af_node *d1 = af_new_leaf_named(c, AF_K_F64, "RD1");
    af_node *d2 = af_new_leaf_named(c, AF_K_F64, "RD2");
    af_node *f0 = af_new_leaf_named(c, AF_K_F32, "RF0");
    af_node *f1 = af_new_leaf_named(c, AF_K_F32, "RF1");
    af_node *f2 = af_new_leaf_named(c, AF_K_F32, "RF2");
    af_node *f3 = af_new_leaf_named(c, AF_K_F32, "RF3");
    af_node *i0 = af_new_leaf_named(c, AF_K_I32, "RI0");
    af_node *i1 = af_new_leaf_named(c, AF_K_I32, "RI1");
    af_node *i2 = af_new_leaf_named(c, AF_K_I32, "RI2");
    af_node *i3 = af_new_leaf_named(c, AF_K_I32, "RI3");
    af_node **bm = (af_node **)malloc(16 * sizeof *bm);
    bm[0]=b0; bm[1]=b1; bm[2]=b2; bm[3]=b3;
    bm[4]=d0; bm[5]=d1; bm[6]=d2;
    bm[7]=f0; bm[8]=f1; bm[9]=f2; bm[10]=f3;
    bm[11]=i0; bm[12]=i1; bm[13]=i2; bm[14]=i3;
    /* 15 members; add one more U64 to reach 16 leaves and 96 bytes */
    af_node *b4 = af_new_leaf_named(c, AF_K_U64, "RB4");
    bm = (af_node **)realloc(bm, 17 * sizeof *bm); bm[15]=b4;
    af_node *big = af_new_struct_named(c, "RBIG", bm, 16);

    af_case_init(c);
    c->seed = 3016;
    snprintf(c->caseid, sizeof c->caseid, "fixed-07-big-return");
    snprintf(c->archetype, sizeof c->archetype, "%s", af_fixed_name(7));

    bp = af_new_leaf_named(c, AF_K_U64, "BP");
    sf0 = af_new_leaf_named(c, AF_K_F32, "SF0");
    sf1 = af_new_leaf_named(c, AF_K_F32, "SF1");
    sfm = (af_node **)malloc(2 * sizeof *sfm); sfm[0]=sf0; sfm[1]=sf1;
    bsm = af_new_struct_named(c, "BSMALL", sfm, 2);

    b0 = af_new_leaf_named(c, AF_K_U64, "RB0");
    b1 = af_new_leaf_named(c, AF_K_U64, "RB1");
    b2 = af_new_leaf_named(c, AF_K_U64, "RB2");
    b3 = af_new_leaf_named(c, AF_K_U64, "RB3");
    b4 = af_new_leaf_named(c, AF_K_U64, "RB4");
    d0 = af_new_leaf_named(c, AF_K_F64, "RD0");
    d1 = af_new_leaf_named(c, AF_K_F64, "RD1");
    d2 = af_new_leaf_named(c, AF_K_F64, "RD2");
    f0 = af_new_leaf_named(c, AF_K_F32, "RF0");
    f1 = af_new_leaf_named(c, AF_K_F32, "RF1");
    f2 = af_new_leaf_named(c, AF_K_F32, "RF2");
    f3 = af_new_leaf_named(c, AF_K_F32, "RF3");
    i0 = af_new_leaf_named(c, AF_K_I32, "RI0");
    i1 = af_new_leaf_named(c, AF_K_I32, "RI1");
    i2 = af_new_leaf_named(c, AF_K_I32, "RI2");
    i3 = af_new_leaf_named(c, AF_K_I32, "RI3");
    bm = (af_node **)malloc(16 * sizeof *bm);
    bm[0]=b0; bm[1]=b1; bm[2]=b2; bm[3]=b3; bm[4]=b4;
    bm[5]=d0; bm[6]=d1; bm[7]=d2;
    bm[8]=f0; bm[9]=f1; bm[10]=f2; bm[11]=f3;
    bm[12]=i0; bm[13]=i1; bm[14]=i2; bm[15]=i3;
    big = af_new_struct_named(c, "RBIG", bm, 16);

    af_add_param(c, "P0", bp);
    af_add_param(c, "P1", bsm);
    af_set_return(c, big);
    af_case_recollect(c);

    af_set_in_bits(c, "BP", 0x123456789abcdef0ULL);
    af_set_in_num(c, "SF0", 12.125);
    af_set_in_num(c, "SF1", 32.25);

    af_add_rule(c, "RB0", AF_R_COPY, "BP", NULL, 0, 0);
    af_add_rule(c, "RB1", AF_R_ADD_IMM, "BP", NULL, 1, 0);
    af_add_rule(c, "RB2", AF_R_COPY, "BP", NULL, 0, 0);
    af_add_rule(c, "RB3", AF_R_ADD2, "BP", "BP", 0, 0);
    af_add_rule(c, "RB4", AF_R_COPY, "BP", NULL, 0, 0);
    af_add_rule(c, "RD0", AF_R_COPY, "SF0", NULL, 0, 0);
    af_add_rule(c, "RD1", AF_R_ADD_IMM, "SF1", NULL, 1, 0);
    af_add_rule(c, "RD2", AF_R_COPY, "SF1", NULL, 0, 0);
    af_add_rule(c, "RF0", AF_R_COPY, "SF0", NULL, 0, 0);
    af_add_rule(c, "RF1", AF_R_ADD_IMM, "SF0", NULL, 2, 0);
    af_add_rule(c, "RF2", AF_R_COPY, "SF1", NULL, 0, 0);
    af_add_rule(c, "RF3", AF_R_ADD2, "SF0", "SF1", 0, 0);
    af_add_rule(c, "RI0", AF_R_COPY, "BP", NULL, 0, 0);
    af_add_rule(c, "RI1", AF_R_COPY, "BP", NULL, 0, 0);
    af_add_rule(c, "RI2", AF_R_COPY, "BP", NULL, 0, 0);
    af_add_rule(c, "RI3", AF_R_COPY, "BP", NULL, 0, 0);
    return 0;
}

static int build_fixed_8(af_case *c)
{
    /* Zero parameters, scalar int32 return with a constant rule: covers
     * the ffi_arg-sized small scalar return buffer convention. */
    af_node *z = af_new_leaf_named(c, AF_K_I32, "ZRET");
    af_case_init(c);
    c->seed = 3016;
    snprintf(c->caseid, sizeof c->caseid, "fixed-08-zero-param-scalar");
    snprintf(c->archetype, sizeof c->archetype, "%s", af_fixed_name(8));
    z = af_new_leaf_named(c, AF_K_I32, "ZRET");
    af_set_return(c, z);
    af_case_recollect(c);
    af_add_rule(c, "ZRET", AF_R_CONST, NULL, NULL, 0, UINT64_C(0x12345678));
    return 0;
}

int af_build_fixed(unsigned index, af_case *c)
{
    af_case_init(c);
    switch (index) {
    case 0: return build_fixed_0(c);
    case 1: return build_fixed_1(c);
    case 2: return build_fixed_2(c);
    case 3: return build_fixed_3(c);
    case 4: return build_fixed_4(c);
    case 5: return build_fixed_5(c);
    case 6: return build_fixed_6(c);
    case 7: return build_fixed_7(c);
    case 8: return build_fixed_8(c);
    default: return -1;
    }
}

int af_build_campaign(uint64_t seed, size_t n, af_case **out_cases, size_t *out_n)
{
    af_case *cs;
    af_rng r;
    size_t i;
    if (n == 0) n = AF_FIXED_COUNT;
    cs = (af_case *)calloc(n, sizeof *cs);
    if (!cs) return -1;
    for (i = 0; i < n && i < AF_FIXED_COUNT; ++i)
        af_build_fixed((unsigned)i, &cs[i]);
    af_rng_seed(&r, seed ^ UINT64_C(0x9e3779b97f4a7c15));
    for (i = AF_FIXED_COUNT; i < n; ++i)
        af_build_random(&r, seed, (unsigned)(i + 1), &cs[i]);
    *out_cases = cs;
    *out_n = n;
    return 0;
}

/* ------------------------------------------------------------------ */
/* Case file serialization                                             */
/* ------------------------------------------------------------------ */

static const char *rop_name(af_rop op)
{
    switch (op) {
    case AF_R_COPY: return "COPY";
    case AF_R_ADD_IMM: return "ADD_IMM";
    case AF_R_ADD2: return "ADD2";
    case AF_R_CONST: return "CONST";
    }
    return "?";
}

static af_rop rop_parse(const char *s)
{
    if (!strcmp(s, "COPY")) return AF_R_COPY;
    if (!strcmp(s, "ADD_IMM")) return AF_R_ADD_IMM;
    if (!strcmp(s, "ADD2")) return AF_R_ADD2;
    return AF_R_CONST;
}

static void write_node(FILE *f, const af_node *n)
{
    size_t i;
    if (!n) return;
    if (n->nk == AF_N_LEAF) {
        fprintf(f, "NODE %s LEAF %s\n", n->id, af_kind_name(n->kind));
    } else if (n->nk == AF_N_STRUCT) {
        for (i = 0; i < n->nm; ++i) write_node(f, n->mem[i]);
        fprintf(f, "NODE %s STRUCT %zu", n->id, n->nm);
        for (i = 0; i < n->nm; ++i) fprintf(f, " %s", n->mem[i]->id);
        fputc('\n', f);
    } else if (n->nk == AF_N_ARRAY) {
        write_node(f, n->elem);
        fprintf(f, "NODE %s ARRAY %s %zu\n", n->id, n->elem->id, n->len);
    }
}

int af_case_write(const af_case *c, const char *path)
{
    FILE *f = fopen(path, "wb");
    size_t i;
    if (!f) return -1;
    fprintf(f, "%s 1\n", AF_CASE_MAGIC);
    fprintf(f, "DIRECTION both\n");
    fprintf(f, "seed %llu\n", (unsigned long long)c->seed);
    fprintf(f, "caseid %s\n", c->caseid[0] ? c->caseid : "unnamed");
    fprintf(f, "archetype %s\n", c->archetype[0] ? c->archetype : "-");
    fprintf(f, "host %s\n", c->host[0] ? c->host : "unknown");
    for (i = 0; i < c->nparams; ++i) {
        write_node(f, c->params[i].type);
        fprintf(f, "PARAM %s %s\n", c->params[i].id, c->params[i].type->id);
    }
    if (c->ret) {
        write_node(f, c->ret);
        fprintf(f, "RET %s\n", c->ret->id);
    }
    for (i = 0; i < c->nrules; ++i) {
        const af_rule *r = &c->rules[i];
        fprintf(f, "RULE %s %s %s %s %lld %016llx\n",
                r->ret_ident, rop_name(r->op),
                r->src_ident1[0] ? r->src_ident1 : "-",
                r->src_ident2[0] ? r->src_ident2 : "-",
                (long long)r->imm, (unsigned long long)r->const_bits);
    }
    for (i = 0; i < c->nin; ++i)
        fprintf(f, "VAL %s %016llx\n", c->in[i].ident,
                (unsigned long long)c->in[i].bits);
    if (fclose(f) != 0) return -1;
    return 0;
}

/* ---- parser ---- */

typedef struct { char ident[AF_IDENT_LEN]; uint64_t bits; } rawval;

static af_node *tab_find(af_node **tab, size_t n, const char *id)
{
    size_t i;
    for (i = 0; i < n; ++i)
        if (tab[i] && !strcmp(tab[i]->id, id)) return tab[i];
    return NULL;
}

int af_case_read(const char *path, af_case *out)
{
    FILE *f;
    char *line = NULL;
    size_t cap = 0;
    ssize_t len;
    af_node **tab = NULL;
    size_t ntab = 0;
    rawval *vals = NULL;
    size_t nval = 0;
    int got_magic = 0;
    int rc = -1;

    f = fopen(path, "rb");
    if (!f) return -1;
    af_case_init(out);

    while ((len = getline(&line, &cap, f)) >= 0) {
        char tag[32];
        char *p = line;
        if (sscanf(line, "%31s", tag) != 1) continue;
        if (!strcmp(tag, AF_CASE_MAGIC)) { got_magic = 1; continue; }
        if (!got_magic) goto done;
        if (!strcmp(tag, "DIRECTION")) continue;
        if (!strcmp(tag, "seed")) {
            unsigned long long v;
            if (sscanf(p, "seed %llu", &v) == 1) out->seed = (uint64_t)v;
        } else if (!strcmp(tag, "caseid")) {
            char id[128];
            if (sscanf(p, "caseid %127s", id) == 1) snprintf(out->caseid, sizeof out->caseid, "%s", id);
        } else if (!strcmp(tag, "archetype")) {
            char a[64];
            if (sscanf(p, "archetype %63s", a) == 1 && strcmp(a, "-"))
                snprintf(out->archetype, sizeof out->archetype, "%s", a);
        } else if (!strcmp(tag, "host")) {
            char h[96];
            if (sscanf(p, "host %95s", h) == 1) snprintf(out->host, sizeof out->host, "%s", h);
        } else if (!strcmp(tag, "NODE")) {
            char id[AF_ID_LEN], kind[32];
            char nk[16];
            af_node *n = NULL;
            if (sscanf(p, "NODE %23s %15s", id, nk) != 2) goto done;
            if (!strcmp(nk, "LEAF")) {
                if (sscanf(p, "NODE %23s LEAF %31s", id, kind) != 2) goto done;
                af_kind k = af_kind_parse(kind);
                if (k == AF_K_N) goto done;
                n = af_new_leaf_named(out, k, id);
            } else if (!strcmp(nk, "STRUCT")) {
                size_t nm, i;
                char *tok;
                af_node **mem;
                if (sscanf(p, "NODE %23s STRUCT %zu", id, &nm) != 2 || nm == 0 || nm > 64) goto done;
                mem = (af_node **)malloc(nm * sizeof *mem);
                tok = strtok(line, " \t\n");  /* NODE */
                tok = strtok(NULL, " \t\n");  /* id */
                tok = strtok(NULL, " \t\n");  /* STRUCT */
                tok = strtok(NULL, " \t\n");  /* member count */
                (void)tok;
                for (i = 0; i < nm; ++i) {
                    tok = strtok(NULL, " \t\n");
                    if (!tok) { free(mem); goto done; }
                    mem[i] = tab_find(tab, ntab, tok);
                    if (!mem[i]) { free(mem); goto done; }
                }
                n = af_new_struct_named(out, id, mem, nm);
            } else if (!strcmp(nk, "ARRAY")) {
                char eid[AF_ID_LEN];
                size_t alen;
                if (sscanf(p, "NODE %23s ARRAY %23s %zu", id, eid, &alen) != 3 || alen == 0) goto done;
                af_node *e = tab_find(tab, ntab, eid);
                if (!e) goto done;
                n = af_new_array_named(out, id, e, alen);
            }
            if (!n) goto done;
            tab = (af_node **)realloc(tab, (ntab + 1) * sizeof *tab);
            tab[ntab++] = n;
        } else if (!strcmp(tag, "PARAM")) {
            char pid[AF_ID_LEN], tid[AF_ID_LEN];
            if (sscanf(p, "PARAM %23s %23s", pid, tid) != 2) goto done;
            af_node *t = tab_find(tab, ntab, tid);
            if (!t || af_add_param(out, pid, t) != 0) goto done;
        } else if (!strcmp(tag, "RET")) {
            char tid[AF_ID_LEN];
            if (sscanf(p, "RET %23s", tid) != 1) goto done;
            af_node *t = tab_find(tab, ntab, tid);
            if (!t) goto done;
            af_set_return(out, t);
        } else if (!strcmp(tag, "RULE")) {
            char rid[AF_IDENT_LEN], op[16], s1[AF_IDENT_LEN], s2[AF_IDENT_LEN];
            long long imm;
            unsigned long long cb;
            if (sscanf(p, "RULE %159s %15s %159s %159s %lld %llx",
                       rid, op, s1, s2, &imm, &cb) != 6) goto done;
            af_add_rule(out, rid, rop_parse(op),
                        strcmp(s1, "-") ? s1 : NULL,
                        strcmp(s2, "-") ? s2 : NULL,
                        (int64_t)imm, (uint64_t)cb);
        } else if (!strcmp(tag, "VAL")) {
            char ident[AF_IDENT_LEN];
            unsigned long long b;
            if (sscanf(p, "VAL %159s %16llx", ident, &b) != 2) goto done;
            vals = (rawval *)realloc(vals, (nval + 1) * sizeof *vals);
            snprintf(vals[nval].ident, sizeof vals[nval].ident, "%s", ident);
            vals[nval].bits = (uint64_t)b;
            ++nval;
        }
    }
    if (ferror(f) || !got_magic || !out->ret) goto done;
    af_case_recollect(out);
    for (size_t i = 0; i < nval; ++i) {
        if (!af_find_in_ident(out, vals[i].ident)) goto done;
        af_set_in_bits(out, vals[i].ident, vals[i].bits);
    }
    rc = 0;
done:
    free(line);
    fclose(f);
    free(tab);
    free(vals);
    if (rc != 0) af_case_free(out);
    return rc;
}

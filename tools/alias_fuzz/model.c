/* model.c - trace parsing/serialization, the independent bounded integer
 * reference model, and the deterministic trace generator.
 *
 * The reference model never calls into LibTomMath: every arithmetic result is
 * derived from int64_t snapshots with explicit range checks, so an invalid
 * candidate can never be excused by a library error. */

#include "af_internal.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>

/* ---------------- lifecycle ---------------- */

void af_free(void *p)
{
    free(p);
}

void af_trace_free(af_trace *t)
{
    if (t == NULL) return;
    free(t->items);
    t->items = NULL;
    t->count = t->cap = 0;
}

static int trace_push(af_trace *t, const af_node *n)
{
    if (t->count == t->cap) {
        size_t ncap = t->cap ? t->cap * 2 : 16;
        af_node *ni = realloc(t->items, ncap * sizeof(*ni));
        if (ni == NULL) return -1;
        t->items = ni;
        t->cap = ncap;
    }
    t->items[t->count++] = *n;
    return 0;
}

/* ---------------- lexical helpers ---------------- */

static const char *skip_ws(const char *p, const char *end)
{
    while ((p < end) && isspace((unsigned char)*p)) ++p;
    return p;
}

/* Extract one whitespace-delimited token. */
static const char *next_tok(const char *p, const char *end,
                            const char **tok, size_t *tlen)
{
    p = skip_ws(p, end);
    *tok = p;
    while ((p < end) && !isspace((unsigned char)*p)) ++p;
    *tlen = (size_t)(p - *tok);
    return p;
}

static int tok_eq(const char *tok, size_t len, const char *s)
{
    return (strlen(s) == len) && (memcmp(tok, s, len) == 0);
}

static int parse_u64(const char *s, size_t len, uint64_t *out)
{
    uint64_t v = 0;
    size_t i;
    if (len == 0) return -1;
    for (i = 0; i < len; ++i) {
        if ((s[i] < '0') || (s[i] > '9')) return -1;
        if (v > (UINT64_MAX - (uint64_t)(s[i] - '0')) / 10u) return -1;
        v = v * 10u + (uint64_t)(s[i] - '0');
    }
    *out = v;
    return 0;
}

static int parse_slot(const char *s, size_t len, int *out)
{
    uint64_t v;
    if (parse_u64(s, len, &v) != 0) return -1;
    if (v >= AF_SLOTS) return -1;
    *out = (int)v;
    return 0;
}

/* Signed decimal restricted to [-(2^62-1), 2^62-1]; digits and an optional
 * leading minus only, so malformed literals cannot slip through. */
static int parse_literal(const char *s, size_t len, int64_t *out)
{
    size_t i = 0;
    int neg = 0;
    uint64_t v = 0;
    if (len == 0) return -1;
    if (s[0] == '-') { neg = 1; i = 1; }
    if (i == len) return -1;
    for (; i < len; ++i) {
        if ((s[i] < '0') || (s[i] > '9')) return -1;
        if (v > (UINT64_C(4611686018427387903) - (uint64_t)(s[i] - '0')) / 10u)
            return -1;
        v = v * 10u + (uint64_t)(s[i] - '0');
    }
    *out = neg ? -(int64_t)v : (int64_t)v;
    return 0;
}

static int parse_ref(const char *s, size_t len, uint64_t *id, char *role)
{
    size_t dot;
    char r;
    for (dot = 0; dot < len; ++dot) if (s[dot] == '.') break;
    if ((dot == 0) || (dot + 2 != len)) return -1;
    r = s[dot + 1];
    if ((r != 'v') && (r != 'q') && (r != 'r')) return -1;
    if (parse_u64(s, dot, id) != 0) return -1;
    *role = (r == 'v') ? (char)AF_ROLE_V :
            (r == 'q') ? (char)AF_ROLE_Q : (char)AF_ROLE_R;
    return 0;
}

/* ---------------- parsing ---------------- */

int af_parse(const char *text, size_t len, af_trace *out)
{
    const char *p = text, *end = text + len;
    uint64_t prev_id = 0;
    int have_prev = 0;
    af_trace t = {0};

    while (p < end) {
        const char *line = p;
        const char *le = memchr(line, '\n', (size_t)(end - line));
        const char *lend = le ? le : end;
        const char *q, *tok;
        size_t tlen;
        af_node n;
        int nfields;

        p = le ? le + 1 : end;
        q = skip_ws(line, lend);
        if ((q == lend) || (*q == '#')) continue; /* blank / comment */

        memset(&n, 0, sizeof(n));
        n.dst2 = n.slot_a = n.slot_b = -1;

        q = next_tok(q, lend, &tok, &tlen);
        if (tok_eq(tok, tlen, "set")) {
            n.op = AF_SET; nfields = 3;
        } else if (tok_eq(tok, tlen, "add")) {
            n.op = AF_ADD; nfields = 4;
        } else if (tok_eq(tok, tlen, "sub")) {
            n.op = AF_SUB; nfields = 4;
        } else if (tok_eq(tok, tlen, "mul")) {
            n.op = AF_MUL; nfields = 4;
        } else if (tok_eq(tok, tlen, "div")) {
            n.op = AF_DIV; nfields = 5;
        } else {
            goto fail;
        }

        {
            const char *f[6];
            size_t fl[6];
            int nf = 0, more;
            do {
                q = next_tok(q, lend, &f[nf], &fl[nf]);
                if (fl[nf] != 0) ++nf;
                more = (skip_ws(q, lend) < lend);
            } while (more && (nf < 6));
            if ((nf != nfields) || (skip_ws(q, lend) != lend)) goto fail;

            if (parse_u64(f[0], fl[0], &n.node) != 0 || n.node == 0) goto fail;
            if (have_prev && (n.node <= prev_id)) goto fail;
            prev_id = n.node;
            have_prev = 1;

            if (n.op == AF_SET) {
                if (parse_slot(f[1], fl[1], &n.dst1) != 0) goto fail;
                if (parse_literal(f[2], fl[2], &n.lit) != 0) goto fail;
            } else if (n.op == AF_DIV) {
                if (parse_slot(f[1], fl[1], &n.dst1) != 0) goto fail;
                if (parse_slot(f[2], fl[2], &n.dst2) != 0) goto fail;
                if (n.dst1 == n.dst2) goto fail;
                if (parse_ref(f[3], fl[3], &n.ref_a, &n.role_a) != 0) goto fail;
                if (parse_ref(f[4], fl[4], &n.ref_b, &n.role_b) != 0) goto fail;
            } else {
                if (parse_slot(f[1], fl[1], &n.dst1) != 0) goto fail;
                if (parse_ref(f[2], fl[2], &n.ref_a, &n.role_a) != 0) goto fail;
                if (parse_ref(f[3], fl[3], &n.ref_b, &n.role_b) != 0) goto fail;
            }
        }

        if (trace_push(&t, &n) != 0) goto fail;
    }

    *out = t;
    return 0;

fail:
    af_trace_free(&t);
    return -1;
}

/* ---------------- serialization ---------------- */

static int append(char **buf, size_t *len, size_t *cap, const char *s)
{
    size_t sl = strlen(s);
    if (*len + sl + 1 > *cap) {
        size_t nc = (*cap == 0) ? 128 : *cap;
        char *nb;
        while (nc < *len + sl + 1) nc *= 2;
        nb = realloc(*buf, nc);
        if (nb == NULL) return -1;
        *buf = nb;
        *cap = nc;
    }
    memcpy(*buf + *len, s, sl);
    *len += sl;
    (*buf)[*len] = '\0';
    return 0;
}

static int append_ref(char **buf, size_t *len, size_t *cap,
                      uint64_t id, char role)
{
    char tmp[64];
    int k = snprintf(tmp, sizeof(tmp), "%llu.%c",
                     (unsigned long long)id,
                     role == AF_ROLE_Q ? 'q' : role == AF_ROLE_R ? 'r' : 'v');
    if ((k <= 0) || (k >= (int)sizeof(tmp))) return -1;
    return append(buf, len, cap, tmp);
}

char *af_serialize(const af_trace *t, size_t *out_len)
{
    char *buf = NULL;
    size_t len = 0, cap = 0;
    size_t i;

    if (append(&buf, &len, &cap, "# alias-fuzz trace\n") != 0) return NULL;
    for (i = 0; i < t->count; ++i) {
        const af_node *n = &t->items[i];
        char num[64];
        const char *opname;
        int k;

        switch (n->op) {
            case AF_SET: opname = "set"; break;
            case AF_ADD: opname = "add"; break;
            case AF_SUB: opname = "sub"; break;
            case AF_MUL: opname = "mul"; break;
            default:     opname = "div"; break;
        }
        if (append(&buf, &len, &cap, opname) != 0) goto fail;
        if (append(&buf, &len, &cap, " ") != 0) goto fail;
        k = snprintf(num, sizeof(num), "%llu", (unsigned long long)n->node);
        if ((k <= 0) || (k >= (int)sizeof(num))) goto fail;
        if (append(&buf, &len, &cap, num) != 0) goto fail;
        if (append(&buf, &len, &cap, " ") != 0) goto fail;
        k = snprintf(num, sizeof(num), "%d", n->dst1);
        if ((k <= 0) || (k >= (int)sizeof(num))) goto fail;
        if (append(&buf, &len, &cap, num) != 0) goto fail;

        if (n->op == AF_SET) {
            k = snprintf(num, sizeof(num), " %lld\n", (long long)n->lit);
            if ((k <= 0) || (k >= (int)sizeof(num))) goto fail;
            if (append(&buf, &len, &cap, num) != 0) goto fail;
        } else if (n->op == AF_DIV) {
            k = snprintf(num, sizeof(num), " %d ", n->dst2);
            if ((k <= 0) || (k >= (int)sizeof(num))) goto fail;
            if (append(&buf, &len, &cap, num) != 0) goto fail;
            if (append_ref(&buf, &len, &cap, n->ref_a, n->role_a) != 0) goto fail;
            if (append(&buf, &len, &cap, " ") != 0) goto fail;
            if (append_ref(&buf, &len, &cap, n->ref_b, n->role_b) != 0) goto fail;
            if (append(&buf, &len, &cap, "\n") != 0) goto fail;
        } else {
            if (append(&buf, &len, &cap, " ") != 0) goto fail;
            if (append_ref(&buf, &len, &cap, n->ref_a, n->role_a) != 0) goto fail;
            if (append(&buf, &len, &cap, " ") != 0) goto fail;
            if (append_ref(&buf, &len, &cap, n->ref_b, n->role_b) != 0) goto fail;
            if (append(&buf, &len, &cap, "\n") != 0) goto fail;
        }
    }
    if (out_len != NULL) *out_len = len;
    return buf;

fail:
    free(buf);
    return NULL;
}

/* ---------------- bounded reference arithmetic ---------------- */

/* Returns 0 and writes the result(s) when the operation stays inside
 * [-(2^62-1), 2^62-1], -1 on out-of-range or division by zero.
 * All checks are structural; signed overflow is never executed. */
int af_model_arith(af_opcode op, int64_t a, int64_t b, int64_t *q, int64_t *r)
{
    const int64_t lim = AF_LIMIT;

    switch (op) {
        case AF_ADD:
            if (b >= 0) {
                if (a > lim - b) return -1;
            } else {
                if (a < -lim - b) return -1;
            }
            *q = a + b;
            return 0;
        case AF_SUB:
            if (b >= 0) {
                if (a < -lim + b) return -1;
            } else {
                if (a > lim + b) return -1;
            }
            *q = a - b;
            return 0;
        case AF_MUL: {
            /* Operands are bounded to +/- (2^62-1), so -a never overflows. */
            uint64_t ma = (a < 0) ? (uint64_t)(-a) : (uint64_t)a;
            uint64_t mb = (b < 0) ? (uint64_t)(-b) : (uint64_t)b;
            if ((ma != 0u) && (mb != 0u) && (ma > (uint64_t)lim / mb))
                return -1;                 /* product would exceed the bound */
            *q = a * b;
            return 0;
        }
        case AF_DIV: {
            int64_t qq, rr;
            if (b == 0) return -1;
            qq = a / b;   /* C99: truncation toward zero */
            rr = a % b;   /* remainder follows the dividend's sign */
            if ((qq < -lim) || (qq > lim) || (rr < -lim) || (rr > lim))
                return -1;
            *q = qq;
            *r = rr;
            return 0;
        }
        default:
            return -1;
    }
}

/* Literal shrink candidates, deduplicated and restricted to strictly
 * smaller absolute values: 0, same-sign 1, trunc(x/2). */
int af_lit_candidates(int64_t x, int64_t cand[3], int *ncand)
{
    int n = 0, i, j;
    int64_t raw[3];
    uint64_t ax = (x < 0) ? (uint64_t)(-x) : (uint64_t)x;
    if (x == 0) { *ncand = 0; return 0; }
    raw[0] = 0;
    raw[1] = (x > 0) ? 1 : -1;
    raw[2] = x / 2;                      /* truncation toward zero */
    for (i = 0; i < 3; ++i) {
        int64_t v = raw[i];
        int dup = 0;
        uint64_t av = (v < 0) ? (uint64_t)(-v) : (uint64_t)v;
        if (av >= ax) continue;          /* absolute value must shrink */
        for (j = 0; j < n; ++j) if (cand[j] == v) { dup = 1; break; }
        if (!dup) cand[n++] = v;
    }
    *ncand = n;
    return 0;
}

/* ---------------- whole-trace model validation ---------------- */

/*
 * Version bookkeeping.  A node publishes one version (set/add/sub/mul: role V
 * at dst1) or two (div: role Q at dst1, role R at dst2).  A published version
 * stays live exactly while its destination slot still points back at the same
 * node with the same role, so liveness needs no extra flag tables and deleting
 * an upstream node can never silently rebind a reference to an older value.
 */
typedef struct {
    int  slot_ver[AF_SLOTS];    /* node index currently occupying the slot */
    char slot_role[AF_SLOTS];   /* role of that binding */
} af_model_state;

static int find_index(const af_trace *t, uint64_t id)
{
    size_t lo = 0, hi = t->count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (t->items[mid].node < id) lo = mid + 1;
        else hi = mid;
    }
    if ((lo < t->count) && (t->items[lo].node == id)) return (int)lo;
    return -1;
}

/* Slot that carries (node idx, role), or -1 when the version is dead or the
 * node never produced that role. */
static int version_slot(const af_trace *t, af_model_state *st, int idx, char role)
{
    const af_node *n = &t->items[idx];
    if (n->op == AF_DIV) {
        if (role == AF_ROLE_Q) {
            return (st->slot_ver[n->dst1] == idx && st->slot_role[n->dst1] == AF_ROLE_Q)
                   ? n->dst1 : -1;
        }
        if (role == AF_ROLE_R) {
            return (st->slot_ver[n->dst2] == idx && st->slot_role[n->dst2] == AF_ROLE_R)
                   ? n->dst2 : -1;
        }
        return -1;
    }
    if (role != AF_ROLE_V) return -1;
    return (st->slot_ver[n->dst1] == idx && st->slot_role[n->dst1] == AF_ROLE_V)
           ? n->dst1 : -1;
}

static int resolve(const af_trace *t, af_model_state *st,
                   uint64_t id, char role, int *slot)
{
    int idx = find_index(t, id);
    int s;
    if (idx < 0) return -1;
    s = version_slot(t, st, idx, role);
    if (s < 0) return -1;
    *slot = s;
    return 0;
}

int af_model_check(const af_trace *t)
{
    af_model_state st;
    int64_t *vval = NULL;   /* role V/Q value per node index */
    int64_t *rval = NULL;   /* role R value per node index (div only) */
    size_t i, s;
    int rc = -1;
    size_t alloc_n = t->count ? t->count : 1;

    vval = malloc(alloc_n * sizeof(int64_t));
    rval = malloc(alloc_n * sizeof(int64_t));
    if ((vval == NULL) || (rval == NULL)) goto cleanup;
    for (s = 0; s < AF_SLOTS; ++s) { st.slot_ver[s] = -1; st.slot_role[s] = 0; }

    for (i = 0; i < t->count; ++i) {
        af_node *n = &t->items[i];
        int sa = -1, sb = -1;

        if (n->op == AF_SET) {
            n->slot_a = n->slot_b = -1;
            n->alias_mask = 0u;
            n->out1 = n->lit;
            n->out2 = 0;
            st.slot_ver[n->dst1] = (int)i;
            st.slot_role[n->dst1] = AF_ROLE_V;
            vval[i] = n->lit;
            continue;
        }

        if (resolve(t, &st, n->ref_a, n->role_a, &sa) != 0) goto cleanup;
        if (resolve(t, &st, n->ref_b, n->role_b, &sb) != 0) goto cleanup;
        n->slot_a = sa;
        n->slot_b = sb;
        {
            int ia = st.slot_ver[sa], ib = st.slot_ver[sb];
            int64_t av = (n->role_a == AF_ROLE_R) ? rval[ia] : vval[ia];
            int64_t bv = (n->role_b == AF_ROLE_R) ? rval[ib] : vval[ib];

            if (n->op == AF_DIV) {
                int64_t qv, rv;
                if (n->dst1 == n->dst2) goto cleanup;
                if (af_model_arith(AF_DIV, av, bv, &qv, &rv) != 0) goto cleanup;
                n->out1 = qv;
                n->out2 = rv;
                n->alias_mask = 0u;
                if (n->dst1 == sa) n->alias_mask |= 1u;
                if (n->dst1 == sb) n->alias_mask |= 2u;
                if (n->dst2 == sa) n->alias_mask |= 4u;
                if (n->dst2 == sb) n->alias_mask |= 8u;
                /* commit only after the pre-write snapshot math succeeded */
                st.slot_ver[n->dst1] = (int)i; st.slot_role[n->dst1] = AF_ROLE_Q;
                st.slot_ver[n->dst2] = (int)i; st.slot_role[n->dst2] = AF_ROLE_R;
                vval[i] = qv;
                rval[i] = rv;
            } else {
                int64_t ov;
                if (af_model_arith(n->op, av, bv, &ov, NULL) != 0) goto cleanup;
                n->out1 = ov;
                n->out2 = 0;
                n->alias_mask = 0u;
                if (n->dst1 == sa) n->alias_mask |= 1u;
                if (n->dst1 == sb) n->alias_mask |= 2u;
                st.slot_ver[n->dst1] = (int)i;
                st.slot_role[n->dst1] = AF_ROLE_V;
                vval[i] = ov;
            }
        }
    }
    rc = 0;

cleanup:
    free(vval);
    free(rval);
    return rc;
}

/* ---------------- deterministic PRNG ---------------- */

uint64_t af_splitmix64(uint64_t *state)
{
    uint64_t z = (*state += UINT64_C(0x9E3779B97F4A7C15));
    z = (z ^ (z >> 30)) * UINT64_C(0xBF58476D1CE4E5B9);
    z = (z ^ (z >> 27)) * UINT64_C(0x94D049BB133111EB);
    return z ^ (z >> 31);
}

/* ---------------- generator ---------------- */

/*
 * Generates exactly `nodes` legal operations with fixed-integer SplitMix64
 * output, so identical (seed, nodes) yield byte-identical traces.  The
 * generator tracks the actual bounded value of every live slot itself and
 * validates each candidate operation with the same reference arithmetic before
 * committing, so invalid nodes are never emitted (and never silently skipped
 * to pad the length).  A rotating plan over the first nodes guarantees every
 * required category in every trace: all four operations, positive and negative
 * values, magnitudes above 2^60 (multi-limb under both 31-bit and 60-bit
 * digits), both division cross-cover patterns, in-place and non-aliased
 * outputs.
 */

typedef struct {
    uint64_t id;
    char     role;
    int64_t  val;
    int      used;
} af_gen_slot;

static int64_t rand_mag(uint64_t *rng, unsigned bits)
{
    if (bits >= 64) return (int64_t)af_splitmix64(rng);
    return (int64_t)(af_splitmix64(rng) & (((uint64_t)1 << bits) - 1u));
}

static int64_t make_literal(uint64_t *rng, unsigned kind)
{
    int64_t mag;
    int neg;
    switch (kind % 6) {
        case 0: mag = rand_mag(rng, 31); break;               /* small */
        case 1: mag = rand_mag(rng, 40); break;               /* multi-limb on 31-bit digits */
        case 2: mag = rand_mag(rng, 61); break;               /* crosses 2^60 */
        case 3: mag = rand_mag(rng, 20) + 1; break;
        case 4: mag = rand_mag(rng, 50); break;
        default: mag = rand_mag(rng, 8); break;
    }
    if (mag > AF_LIMIT) mag = AF_LIMIT;
    neg = (int)(af_splitmix64(rng) & 1u);
    return neg ? -mag : mag;
}

static int random_used_slot(uint64_t *rng, const af_gen_slot *slots)
{
    int occ[AF_SLOTS], n = 0, k;
    for (k = 0; k < AF_SLOTS; ++k) if (slots[k].used) occ[n++] = k;
    if (n == 0) return -1;
    return occ[af_splitmix64(rng) % (unsigned)n];
}

/* Pick a nonzero occupied slot (division needs a nonzero divisor). */
static int random_nonzero_slot(uint64_t *rng, const af_gen_slot *slots)
{
    int occ[AF_SLOTS], n = 0, k;
    for (k = 0; k < AF_SLOTS; ++k)
        if (slots[k].used && (slots[k].val != 0)) occ[n++] = k;
    if (n == 0) return -1;
    return occ[af_splitmix64(rng) % (unsigned)n];
}

/* Occupied slot whose value has the requested sign (negative or positive). */
static int find_signed_slot(const af_gen_slot *slots, int negative)
{
    int k;
    for (k = 0; k < AF_SLOTS; ++k) {
        if (!slots[k].used) continue;
        if (negative ? (slots[k].val < 0) : (slots[k].val > 0)) return k;
    }
    return -1;
}

/* First occupied slot pair, in deterministic index order, for which `op`
 * stays in range (and the divisor is nonzero).  Guarantees a legal choice
 * whenever one exists instead of relying on random retries. */
static int find_valid_pair(const af_gen_slot *slots, af_opcode op, int *sa, int *sb)
{
    int x, y;
    for (x = 0; x < AF_SLOTS; ++x) {
        if (!slots[x].used) continue;
        for (y = 0; y < AF_SLOTS; ++y) {
            int64_t qv, rv;
            if (!slots[y].used) continue;
            if ((op == AF_DIV) && (slots[y].val == 0)) continue;
            if (af_model_arith(op, slots[x].val, slots[y].val, &qv, &rv) != 0)
                continue;
            *sa = x; *sb = y;
            return 0;
        }
    }
    return -1;
}

static void fill_ref(const af_gen_slot *slots, int s, af_node *n, int which)
{
    if (which == 0) { n->ref_a = slots[s].id; n->role_a = slots[s].role; }
    else           { n->ref_b = slots[s].id; n->role_b = slots[s].role; }
}

static void commit_set(af_gen_slot *slots, const af_node *n)
{
    slots[n->dst1].id = n->node;
    slots[n->dst1].role = AF_ROLE_V;
    slots[n->dst1].val = n->lit;
    slots[n->dst1].used = 1;
}

static void commit_arith(af_gen_slot *slots, const af_node *n)
{
    if (n->op == AF_DIV) {
        slots[n->dst1].id = n->node; slots[n->dst1].role = AF_ROLE_Q;
        slots[n->dst1].val = n->out1; slots[n->dst1].used = 1;
        slots[n->dst2].id = n->node; slots[n->dst2].role = AF_ROLE_R;
        slots[n->dst2].val = n->out2; slots[n->dst2].used = 1;
    } else {
        slots[n->dst1].id = n->node; slots[n->dst1].role = AF_ROLE_V;
        slots[n->dst1].val = n->out1; slots[n->dst1].used = 1;
    }
}

int af_generate(uint64_t seed, size_t nodes, char **out, size_t *out_len)
{
    af_trace t = {0};
    af_gen_slot slots[AF_SLOTS];
    uint64_t rng = seed;
    size_t i;
    int rc = -1;

    if ((nodes == 0) || (nodes > 4096) || (out == NULL) || (out_len == NULL))
        return -1;
    for (i = 0; i < AF_SLOTS; ++i) { slots[i].used = 0; slots[i].id = 0; slots[i].role = 0; slots[i].val = 0; }

    for (i = 0; i < nodes; ++i) {
        af_node n;
        uint64_t id = (uint64_t)i + 1u;
        int used_count, sa, sb, k;

        memset(&n, 0, sizeof(n));
        n.node = id;
        n.dst2 = n.slot_a = n.slot_b = -1;

        used_count = 0;
        for (k = 0; k < AF_SLOTS; ++k) if (slots[k].used) ++used_count;

        /* The first nodes seed the slots with controlled multi-limb and
         * signed values; arithmetic also falls back here whenever too few
         * live versions exist. */
        if ((i == 0) || (i == 1) || (i == 2) || (i == 3) || (used_count < 2)) {
            int64_t lit;
            n.op = AF_SET;
            switch (i) {
                case 0: lit = (INT64_C(1) << 61) - 1 - (int64_t)(af_splitmix64(&rng) % 1000u); break;
                case 1: lit = -((INT64_C(1) << 40) + (int64_t)(af_splitmix64(&rng) % 100000u)); break;
                case 2: lit = (int64_t)(af_splitmix64(&rng) % (INT64_C(1) << 20)) + 1; break;
                case 3: lit = -((int64_t)(af_splitmix64(&rng) % (INT64_C(1) << 16)) + 1); break;
                default: lit = make_literal(&rng, (unsigned)af_splitmix64(&rng)); break;
            }
            n.dst1 = (i < 4) ? (int)i : (int)(af_splitmix64(&rng) % AF_SLOTS);
            n.lit = lit;
            if (trace_push(&t, &n) != 0) goto done;
            commit_set(slots, &n);
            continue;
        }

        /*
         * Rotating coverage plan (phase within a 10-node cycle); every trace
         * with enough nodes exercises each category, PRNG only chooses slots
         * and magnitudes.  Phases:
         *  0 add in-place      1 add non-aliased
         *  2 sub in-place      3 sub non-aliased
         *  4 mul in-place      5 mul non-aliased
         *  6 div, q aliases A  7 div, r aliases B
         *  8 div non-aliased, signed operands
         *  9 free choice (any op, any layout)
         */
        {
            unsigned phase = (unsigned)((i - 4) % 10u);
            int ok = 0, tries;
            af_opcode want;

            if (phase < 2) want = AF_ADD;
            else if (phase < 4) want = AF_SUB;
            else if (phase < 6) want = AF_MUL;
            else if (phase < 9) want = AF_DIV;
            else want = (af_opcode)(AF_ADD + (af_splitmix64(&rng) % 4u));

            for (tries = 0; (tries < 24) && !ok; ++tries) {
                int64_t av, bv, ov, qv, rv;
                memset(&n, 0, sizeof(n));
                n.node = id;
                n.dst2 = n.slot_a = n.slot_b = -1;
                n.op = want;

                if ((phase == 8u) && (want == AF_DIV)) {
                    /* signed-division coverage: opposite signs preferred */
                    int na = find_signed_slot(slots, 1);
                    int pb = find_signed_slot(slots, 0);
                    if ((na >= 0) && (pb >= 0) && (slots[pb].val != 0)) {
                        sa = na; sb = pb;
                    } else {
                        sa = random_used_slot(&rng, slots);
                        sb = random_nonzero_slot(&rng, slots);
                    }
                } else if (tries < 12) {
                    sa = random_used_slot(&rng, slots);
                    sb = (want == AF_DIV) ? random_nonzero_slot(&rng, slots)
                                          : random_used_slot(&rng, slots);
                } else if (find_valid_pair(slots, want, &sa, &sb) != 0) {
                    break;
                }
                if ((sa < 0) || (sb < 0)) break;
                fill_ref(slots, sa, &n, 0);
                fill_ref(slots, sb, &n, 1);
                av = slots[sa].val;
                bv = slots[sb].val;

                if (want == AF_DIV) {
                    if (af_model_arith(AF_DIV, av, bv, &qv, &rv) != 0) continue;
                    n.out1 = qv; n.out2 = rv;
                    if (phase == 6u) {
                        /* quotient overwrites operand A's slot; r is separate */
                        n.dst1 = sa;
                        do { n.dst2 = (int)(af_splitmix64(&rng) % AF_SLOTS); }
                        while (n.dst2 == n.dst1);
                    } else if (phase == 7u) {
                        /* remainder overwrites operand B's slot; q is separate */
                        n.dst2 = sb;
                        do { n.dst1 = (int)(af_splitmix64(&rng) % AF_SLOTS); }
                        while (n.dst1 == n.dst2);
                    } else {
                        /* non-aliased outputs, keep retrying until two fresh
                         * slots different from both operands turn up */
                        n.dst1 = (int)(af_splitmix64(&rng) % AF_SLOTS);
                        do { n.dst2 = (int)(af_splitmix64(&rng) % AF_SLOTS); }
                        while (n.dst2 == n.dst1);
                        if ((n.dst1 == sa) || (n.dst1 == sb) ||
                            (n.dst2 == sa) || (n.dst2 == sb))
                            continue;
                    }
                    ok = 1;
                } else {
                    if (af_model_arith(want, av, bv, &ov, NULL) != 0) continue;
                    n.out1 = ov;
                    if ((phase == 0u) || (phase == 2u) || (phase == 4u) ||
                        ((phase == 9u) && (af_splitmix64(&rng) & 1u))) {
                        /* in-place: output overwrites one of the operand slots */
                        n.dst1 = (af_splitmix64(&rng) & 1u) ? sa : sb;
                    } else {
                        n.dst1 = (int)(af_splitmix64(&rng) % AF_SLOTS);
                        if ((n.dst1 == sa) || (n.dst1 == sb)) continue;
                    }
                    ok = 1;
                }
            }

            if (!ok) {
                /* Retries exhausted (only really possible for multiplication
                 * near the magnitude bound): emit a legal set instead. */
                n.op = AF_SET;
                n.dst1 = (int)(af_splitmix64(&rng) % AF_SLOTS);
                n.dst2 = -1;
                n.lit = make_literal(&rng, (unsigned)af_splitmix64(&rng));
                n.out1 = n.out2 = 0;
                if (trace_push(&t, &n) != 0) goto done;
                commit_set(slots, &n);
                continue;
            }

            if (trace_push(&t, &n) != 0) goto done;
            commit_arith(slots, &n);
        }
    }

    /* Independent validation of the complete generated trace. */
    if (af_model_check(&t) != 0) goto done;
    {
        char *s = af_serialize(&t, out_len);
        if (s == NULL) goto done;
        *out = s;
    }
    rc = 0;

done:
    af_trace_free(&t);
    return rc;
}

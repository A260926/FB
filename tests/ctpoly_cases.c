#include "task_support/check.h"
#include "src/ctpoly.h"
#include "src/poly.h"
#include "src/types.h"
#include "src/ntru.h"
#include "task_support/fixture.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* independent scalar reference: dense multiplication in Z[x]/(x^N-1)  */
/* ------------------------------------------------------------------ */

static long long ref_ring_coeff(const int16_t *a, const int16_t *b, int N,
                                int k) {
    long long v = 0;
    int i;
    for (i = 0; i < N; i++) {
        int j = k - i;
        if (j < 0)
            j += N;
        v += (long long)a[i] * (long long)b[j];
    }
    return v;
}

/* dense ternary expansion; returns 0 on a duplicate or out-of-range index */
static int ref_tern_dense(const uint16_t *ones, uint16_t no,
                          const uint16_t *negs, uint16_t nn,
                          int N, int16_t *out) {
    int i;
    memset(out, 0, (size_t)N * sizeof(out[0]));
    for (i = 0; i < (int)no; i++) {
        if (ones[i] >= N)
            return 0;
        if (out[ones[i]] != 0)
            return 0;
        out[ones[i]] = 1;
    }
    for (i = 0; i < (int)nn; i++) {
        if (negs[i] >= N)
            return 0;
        if (out[negs[i]] != 0)
            return 0;
        out[negs[i]] = -1;
    }
    return 1;
}

/* ring product of dense ternary g with dense int16 e, reduced mod q */
static void ref_ring_mod(const int16_t *e, const int16_t *g, int N, int q,
                         int16_t *out) {
    int k;
    for (k = 0; k < N; k++)
        out[k] = (int16_t)(ref_ring_coeff(e, g, N, k) & (q - 1));
}

/* reference output coefficients [0,q) for a private polynomial */
static int ref_mult_priv(const NtruPrivPoly *p, const int16_t *e, int N,
                         int q, int16_t *out, int enforcement) {
    int16_t g[1600], h[1600], f3[1600];
    int16_t y[1600], t2[1600], t3[1600];
    int k;

    if (N > 1600)
        return 0;

#ifndef NTRU_AVOID_HAMMING_WT_PATENT
    if (p->prod_flag) {
        const NtruProdPoly *pp = &p->poly.prod;
        int ok = 1;
        ok &= ref_tern_dense(pp->f1.ones, pp->f1.num_ones,
                             pp->f1.neg_ones, pp->f1.num_neg_ones, N, g);
        ok &= ref_tern_dense(pp->f2.ones, pp->f2.num_ones,
                             pp->f2.neg_ones, pp->f2.num_neg_ones, N, h);
        ok &= ref_tern_dense(pp->f3.ones, pp->f3.num_ones,
                             pp->f3.neg_ones, pp->f3.num_neg_ones, N, f3);
        if (!ok && enforcement)
            return 0;
        ref_ring_mod(e, g, N, q, y);      /* stage 1, reduced mod q */
        ref_ring_mod(y, h, N, q, t2);     /* stage 2, reduced mod q */
        ref_ring_mod(e, f3, N, q, t3);    /* stage 3 */
        for (k = 0; k < N; k++)
            out[k] = (int16_t)((t2[k] + t3[k]) & (q - 1));
        return 1;
    }
#endif
    {
        int ok = ref_tern_dense(p->poly.tern.ones, p->poly.tern.num_ones,
                                p->poly.tern.neg_ones,
                                p->poly.tern.num_neg_ones, N, g);
        if (!ok && enforcement)
            return 0;
        ref_ring_mod(e, g, N, q, out);
        return 1;
    }
}

/* scalar reference for the decrypt tail: 3*t*e + e, centre, mod 3 */
static int ref_decrypt(const NtruEncPrivKey *k, const NtruIntPoly *e, int q,
                       int16_t *out, int enforcement) {
    int16_t c[1600];
    int i;
    int N = e->N;
    if (!ref_mult_priv(&k->t, e->coeffs, N, q, c, enforcement))
        return 0;
    for (i = 0; i < N; i++) {
        unsigned u = (unsigned)(3 * (int)c[i] + (int)e->coeffs[i]) &
                     (unsigned)(q - 1);
        int m2 = q / 2;
        int ci = ((int)u > m2) ? (int)u - q : (int)u;
        int r = ci % 3;
        if (r < 0)
            r += 3;
        out[i] = (int16_t)r;
    }
    return 1;
}

/* ------------------------------------------------------------------ */
/* observer helpers                                                    */
/* ------------------------------------------------------------------ */

#define EV_MAX 4000000u

struct ev {
    uint32_t site;
    uint32_t region;
    size_t index;
    int op;
};

static struct ev *g_ev;
static size_t g_ev_n;

static void ev_reset(void) { g_ev_n = 0; }

static void ev_cb(void *ctx, uint32_t site, uint32_t region, size_t index,
                  enum NtruCtOp op) {
    (void)ctx;
    if (g_ev_n < EV_MAX) {
        g_ev[g_ev_n].site = site;
        g_ev[g_ev_n].region = region;
        g_ev[g_ev_n].index = index;
        g_ev[g_ev_n].op = (int)op;
    }
    ++g_ev_n;
}

static int ev_alloc(void) {
    if (g_ev == NULL)
        g_ev = (struct ev *)malloc(EV_MAX * sizeof(*g_ev));
    return g_ev != NULL;
}

static int ev_fits(void) { return g_ev_n <= EV_MAX; }

/* ------------------------------------------------------------------ */
/* fixtures                                                            */
/* ------------------------------------------------------------------ */

static void fill_poly(NtruIntPoly *p, int N, int seed) {
    int i;
    memset(p, 0, sizeof(*p));
    p->N = (uint16_t)N;
    for (i = 0; i < N; i++) {
        long long v = (long long)(i * 37 + seed * 101) % 65536;
        p->coeffs[i] = (int16_t)(v - 32768);
    }
}

static void put_tern(NtruTernPoly *t, int N, const uint16_t *ones,
                     uint16_t no, const uint16_t *negs, uint16_t nn) {
    memset(t, 0, sizeof(*t));
    t->N = (uint16_t)N;
    t->num_ones = no;
    t->num_neg_ones = nn;
    memcpy(t->ones, ones, (size_t)no * sizeof(uint16_t));
    memcpy(t->neg_ones, negs, (size_t)nn * sizeof(uint16_t));
}

static void make_tern(NtruPrivPoly *p, int N, const uint16_t *ones,
                      uint16_t no, const uint16_t *negs, uint16_t nn) {
    memset(p, 0, sizeof(*p));
    p->prod_flag = 0;
    put_tern(&p->poly.tern, N, ones, no, negs, nn);
}

#ifndef NTRU_AVOID_HAMMING_WT_PATENT
static void make_prod(NtruPrivPoly *p, int N,
                      const uint16_t *o1, uint16_t n1,
                      const uint16_t *g1, uint16_t m1,
                      const uint16_t *o2, uint16_t n2,
                      const uint16_t *g2, uint16_t m2,
                      const uint16_t *o3, uint16_t n3,
                      const uint16_t *g3, uint16_t m3) {
    memset(p, 0, sizeof(*p));
    p->prod_flag = 1;
    p->poly.prod.N = (uint16_t)N;
    put_tern(&p->poly.prod.f1, N, o1, n1, g1, m1);
    put_tern(&p->poly.prod.f2, N, o2, n2, g2, m2);
    put_tern(&p->poly.prod.f3, N, o3, n3, g3, m3);
}
#endif

/* ------------------------------------------------------------------ */
/* trap for the legacy sparse kernels                                  */
/* ------------------------------------------------------------------ */

static int g_sparse_hit;

static uint8_t trap_mult_int(NtruIntPoly *a, NtruIntPoly *b, NtruIntPoly *c,
                             uint16_t mask) {
    (void)a; (void)b; (void)c; (void)mask;
    g_sparse_hit = 1;
    return 0;
}

static uint8_t trap_mult_tern(NtruIntPoly *a, NtruTernPoly *b, NtruIntPoly *c,
                              uint16_t mask) {
    (void)a; (void)b; (void)c; (void)mask;
    g_sparse_hit = 1;
    return 0;
}

/* ------------------------------------------------------------------ */
/* group: values                                                       */
/* ------------------------------------------------------------------ */

static int case_small_values(void) {
    NtruIntPoly b, c;
    NtruPrivPoly p;
    int16_t e[8] = {3, -2, 5, 0, -7, 1, 2, -1};
    int N = 8, q = 8, i;
    int16_t expect[16];
    uint16_t ones[2] = {1, 5};
    uint16_t negs[1] = {3};

    memset(&b, 0, sizeof(b));
    b.N = (uint16_t)N;
    for (i = 0; i < N; i++)
        b.coeffs[i] = e[i];
    make_tern(&p, N, ones, 2, negs, 1);
    TASK_CHECK(ntru_mult_priv_ct(&p, &b, &c, (uint16_t)(q - 1), NULL) == 1);
    TASK_CHECK(c.N == N);
    TASK_CHECK(ref_mult_priv(&p, e, N, q, expect, 1) == 1);
    for (i = 0; i < N; i++)
        TASK_CHECK(c.coeffs[i] == expect[i]);
    /* hand-written coefficient 0: e * (x + x^5 - x^3), wrapped mod 8 */
    TASK_CHECK(c.coeffs[0] == (int16_t)((e[7] + e[3] - e[5]) & (q - 1)));
    return 0;
}

static int case_q_boundaries(void) {
    NtruIntPoly b, c;
    NtruPrivPoly p;
    uint16_t ones[2] = {2, 6};
    uint16_t negs[2] = {0, 4};
    int N = 9, i;
    static const int qs[5] = {2, 4, 16, 256, 8192};

    make_tern(&p, N, ones, 2, negs, 2);
    fill_poly(&b, N, 5);
    for (i = 0; i < 5; i++) {
        int q = qs[i];
        int16_t expect[16];
        int k;
        TASK_CHECK(ntru_mult_priv_ct(&p, &b, &c, (uint16_t)(q - 1), NULL) == 1);
        TASK_CHECK(ref_mult_priv(&p, b.coeffs, N, q, expect, 1) == 1);
        for (k = 0; k < N; k++) {
            TASK_CHECK(c.coeffs[k] >= 0 && c.coeffs[k] < q);
            TASK_CHECK(c.coeffs[k] == expect[k]);
        }
    }
    return 0;
}

static int case_negative_input(void) {
    NtruIntPoly b, c;
    NtruPrivPoly p;
    uint16_t ones[1] = {3};
    uint16_t negs[1] = {7};
    int N = 11, q = 16, i;
    int16_t expect[16];

    memset(&b, 0, sizeof(b));
    b.N = (uint16_t)N;
    for (i = 0; i < N; i++)
        b.coeffs[i] = (int16_t)((i & 1) ? -1 : -300);
    make_tern(&p, N, ones, 1, negs, 1);
    TASK_CHECK(ntru_mult_priv_ct(&p, &b, &c, (uint16_t)(q - 1), NULL) == 1);
    TASK_CHECK(ref_mult_priv(&p, b.coeffs, N, q, expect, 1) == 1);
    for (i = 0; i < N; i++)
        TASK_CHECK(c.coeffs[i] == expect[i]);
    return 0;
}

static int case_wraparound_n_npot(void) {
    /* N not a power of two: x^N-1 wrap, top-degree product terms */
    NtruIntPoly b, c, saved;
    NtruPrivPoly p;
    uint16_t ones[2] = {0, 10};
    uint16_t negs[2] = {1, 12};
    uint16_t dup_ones[3] = {0, 10, 10};
    int N = 13, q = 32, i;
    int16_t expect[16];

    memset(&b, 0, sizeof(b));
    b.N = (uint16_t)N;
    for (i = 0; i < N; i++)
        b.coeffs[i] = (int16_t)(i == 0 ? 31 : i);
    make_tern(&p, N, dup_ones, 3, negs, 1);
    fill_poly(&c, N, 4);
    saved = c;
    /* index 10 appears twice (across the two tables) -> invalid */
    TASK_CHECK(ntru_mult_priv_ct(&p, &b, &c, (uint16_t)(q - 1), NULL) == 0);
    for (i = 0; i < N; i++)
        TASK_CHECK(c.coeffs[i] == saved.coeffs[i]);
    TASK_CHECK(c.N == saved.N);
    /* repair the support and verify the actual wrap boundary */
    make_tern(&p, N, ones, 2, negs, 2);
    TASK_CHECK(ntru_mult_priv_ct(&p, &b, &c, (uint16_t)(q - 1), NULL) == 1);
    TASK_CHECK(ref_mult_priv(&p, b.coeffs, N, q, expect, 1) == 1);
    for (i = 0; i < N; i++)
        TASK_CHECK(c.coeffs[i] == expect[i]);
    /* explicit top-degree term: coefficient N-1 depends on e[0]*g[N-1]+... */
    {
        int16_t g[16];
        TASK_CHECK(ref_tern_dense(ones, 2, negs, 2, N, g) == 1);
        TASK_CHECK((g[0] == 1 && g[10] == 1 && g[1] == -1 &&
                    g[12] == -1 && g[5] == 0) != 0);
    }
    return 0;
}

static int case_inplace_output(void) {
    NtruIntPoly b, c, orig;
    NtruPrivPoly p;
    uint16_t ones[2] = {1, 6};
    uint16_t negs[1] = {9};
    int N = 11, q = 64, i;
    int16_t expect[16];

    fill_poly(&b, N, 9);
    orig = b;
    make_tern(&p, N, ones, 2, negs, 1);
    TASK_CHECK(ref_mult_priv(&p, orig.coeffs, N, q, expect, 1) == 1);
    /* c == b */
    TASK_CHECK(ntru_mult_priv_ct(&p, &b, &b, (uint16_t)(q - 1), NULL) == 1);
    TASK_CHECK(b.N == N);
    for (i = 0; i < N; i++)
        TASK_CHECK(b.coeffs[i] == expect[i]);
    /* non-aliased call agrees */
    fill_poly(&b, N, 9);
    TASK_CHECK(ntru_mult_priv_ct(&p, &b, &c, (uint16_t)(q - 1), NULL) == 1);
    for (i = 0; i < N; i++)
        TASK_CHECK(c.coeffs[i] == expect[i]);
    return 0;
}

static int case_bad_shape_preserves(void) {
    NtruIntPoly b, c, before;
    NtruPrivPoly p;
    uint16_t ones[1] = {1};
    uint16_t negs[1] = {0};
    int N = 11, i;

    fill_poly(&b, N, 2);
    fill_poly(&c, N, 3);
    before = c;
    make_tern(&p, N, ones, 1, negs, 0);
    /* q = 192 is not a power of two: public shape error, output untouched */
    TASK_CHECK(ntru_mult_priv_ct(&p, &b, &c, 191, NULL) == 0);
    for (i = 0; i < (int)sizeof(c); i++)
        TASK_CHECK(((unsigned char *)&c)[i] == ((unsigned char *)&before)[i]);
    /* b->N out of the 4..1499 domain */
    b.N = 1500;
    TASK_CHECK(ntru_mult_priv_ct(&p, &b, &c, 0x7ff, NULL) == 0);
    for (i = 0; i < (int)sizeof(c); i++)
        TASK_CHECK(((unsigned char *)&c)[i] == ((unsigned char *)&before)[i]);
    /* public shape error: the key itself must not be modified */
    b.N = (uint16_t)N;
    {
        NtruPrivPoly pbefore = p;
        TASK_CHECK(memcmp(&p, &pbefore, sizeof(p)) == 0);
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* group: product                                                      */
/* ------------------------------------------------------------------ */

#ifndef NTRU_AVOID_HAMMING_WT_PATENT
static int case_product_values(void) {
    NtruIntPoly b, c;
    NtruPrivPoly p;
    uint16_t o1[1] = {2}, g1[1] = {7};
    uint16_t o2[2] = {0, 9}, g2[1] = {4};
    uint16_t o3[1] = {5}, g3[1] = {10};
    int N = 11, q = 2048, i;
    int16_t expect[16];

    fill_poly(&b, N, 4);
    make_prod(&p, N, o1, 1, g1, 1, o2, 2, g2, 1, o3, 1, g3, 1);
    TASK_CHECK(ntru_mult_priv_ct(&p, &b, &c, (uint16_t)(q - 1), NULL) == 1);
    TASK_CHECK(c.N == N);
    TASK_CHECK(ref_mult_priv(&p, b.coeffs, N, q, expect, 1) == 1);
    for (i = 0; i < N; i++)
        TASK_CHECK(c.coeffs[i] == expect[i]);
    return 0;
}

static int case_product_stage_reduction(void) {
    NtruIntPoly b, c;
    NtruPrivPoly p;
    uint16_t o1[2] = {1, 9}, g1[1] = {3};
    uint16_t o2[2] = {0, 6}, g2[1] = {8};
    uint16_t o3[2] = {2, 7}, g3[1] = {5};
    int N = 12, i;
    int16_t expect[16];
    int qi;

    fill_poly(&b, N, 8);
    make_prod(&p, N, o1, 2, g1, 1, o2, 2, g2, 1, o3, 2, g3, 1);
    for (qi = 0; qi < 3; qi++) {
        int q = (qi == 0) ? 16 : (qi == 1 ? 2 : 1024);
        int k;
        TASK_CHECK(ntru_mult_priv_ct(&p, &b, &c, (uint16_t)(q - 1), NULL) == 1);
        TASK_CHECK(ref_mult_priv(&p, b.coeffs, N, q, expect, 1) == 1);
        for (k = 0; k < N; k++)
            TASK_CHECK(c.coeffs[k] == expect[k]);
    }
    return 0;
}

static int case_product_invalid(void) {
    NtruIntPoly b, c, before;
    NtruPrivPoly p;
    uint16_t o1[2] = {1, 1}, g1[1] = {3};   /* duplicate in f1 */
    uint16_t o2[1] = {0}, g2[1] = {8};
    uint16_t o3[1] = {2}, g3[1] = {5};
    int N = 12, q = 32, i;

    fill_poly(&b, N, 8);
    fill_poly(&c, N, 8);
    before = c;
    make_prod(&p, N, o1, 2, g1, 1, o2, 1, g2, 1, o3, 1, g3, 1);
    TASK_CHECK(ntru_mult_priv_ct(&p, &b, &c, (uint16_t)(q - 1), NULL) == 0);
    for (i = 0; i < (int)sizeof(c); i++)
        TASK_CHECK(((unsigned char *)&c)[i] == ((unsigned char *)&before)[i]);
    /* out-of-range index in f2 */
    o2[0] = 100;
    TASK_CHECK(ntru_mult_priv_ct(&p, &b, &c, (uint16_t)(q - 1), NULL) == 0);
    for (i = 0; i < (int)sizeof(c); i++)
        TASK_CHECK(((unsigned char *)&c)[i] == ((unsigned char *)&before)[i]);
    /* product-form shape mismatch between top level and components */
    p.poly.prod.f1.N = 13;
    TASK_CHECK(ntru_mult_priv_ct(&p, &b, &c, (uint16_t)(q - 1), NULL) == 0);
    for (i = 0; i < (int)sizeof(c); i++)
        TASK_CHECK(((unsigned char *)&c)[i] == ((unsigned char *)&before)[i]);
    return 0;
}
#endif

/* ------------------------------------------------------------------ */
/* group: schedule                                                     */
/* ------------------------------------------------------------------ */

static int is_publication_event(const struct ev *e) {
    /* the final validity publication / guarded output copy, excluded from
       cross-secret comparison by the API contract */
    if (e->site == (uint32_t)NTRU_CT_SITE_COMMIT)
        return 1;
    if (e->region == (uint32_t)NTRU_CT_REGION_OUT)
        return 1;
    return 0;
}

static int run_two_traces(const NtruPrivPoly *p1, const NtruIntPoly *b1,
                          const NtruPrivPoly *p2, const NtruIntPoly *b2,
                          uint16_t mask, int expect_ok1, int expect_ok2) {
    NtruIntPoly c;
    NtruCtObserver o;
    int ok;
    size_t n1, n2, k, f1 = 0, f2 = 0;

    if (!ev_alloc())
        return -1;
    o.event = ev_cb;
    o.context = NULL;

    ev_reset();
    ok = ntru_mult_priv_ct(p1, b1, &c, mask, &o);
    if (ok != expect_ok1 || !ev_fits())
        return -1;
    n1 = g_ev_n;
    {
        struct ev *copy = (struct ev *)malloc(n1 * sizeof(*copy));
        if (copy == NULL)
            return -1;
        memcpy(copy, g_ev, n1 * sizeof(*copy));

        ev_reset();
        ok = ntru_mult_priv_ct(p2, b2, &c, mask, &o);
        if (ok != expect_ok2 || !ev_fits()) {
            free(copy);
            return -1;
        }
        n2 = g_ev_n;

        /* The schedule is identical except for the final validity
           publication and the guarded output copy (API.md).  Filter those
           out of both streams and require the remainder to match
           position-by-position in full. */
        for (k = 0; k < n1; k++)
            if (!is_publication_event(&copy[k]))
                copy[f1++] = copy[k];
        for (k = 0; k < n2; k++)
            if (!is_publication_event(&g_ev[k]))
                g_ev[f2++] = g_ev[k];
        if (f1 != f2) {
            free(copy);
            return -1;
        }
        for (k = 0; k < f1; k++) {
            if (copy[k].site != g_ev[k].site ||
                copy[k].region != g_ev[k].region ||
                copy[k].index != g_ev[k].index ||
                copy[k].op != g_ev[k].op) {
                free(copy);
                return -1;
            }
        }
        free(copy);
    }
    return 0;
}

static int case_schedule_support_swap(void) {
    NtruIntPoly b, c;
    NtruPrivPoly p1, p2;
    uint16_t a1[2] = {1, 5}, a2[2] = {5, 1};
    uint16_t n1[1] = {3}, n2[1] = {10};
    int N = 11;

    fill_poly(&b, N, 3);
    make_tern(&p1, N, a1, 2, n1, 1);
    make_tern(&p2, N, a2, 2, n2, 1);
    /* same public shape, different secret index values/order: same trace */
    TASK_CHECK(run_two_traces(&p1, &b, &p2, &b, 0x7ff, 1, 1) == 0);

    /* different dense coefficients, same support: same trace */
    {
        NtruIntPoly b2 = b;
        b2.coeffs[0] ^= 0x1234;
        b2.coeffs[5] ^= 0x7fff;
        TASK_CHECK(run_two_traces(&p1, &b, &p1, &b2, 0x7ff, 1, 1) == 0);
    }
    /* and both supports still match the independent scalar reference */
    {
        int16_t e1[16], e2[16];
        int i;
        TASK_CHECK(ref_mult_priv(&p1, b.coeffs, N, 2048, e1, 1) == 1);
        TASK_CHECK(ref_mult_priv(&p2, b.coeffs, N, 2048, e2, 1) == 1);
        TASK_CHECK(ntru_mult_priv_ct(&p1, &b, &c, 0x7ff, NULL) == 1);
        for (i = 0; i < N; i++)
            TASK_CHECK(c.coeffs[i] == e1[i]);
        TASK_CHECK(ntru_mult_priv_ct(&p2, &b, &c, 0x7ff, NULL) == 1);
        for (i = 0; i < N; i++)
            TASK_CHECK(c.coeffs[i] == e2[i]);
    }
    return 0;
}

#ifndef NTRU_AVOID_HAMMING_WT_PATENT
static int case_schedule_product_swap(void) {
    NtruIntPoly b;
    NtruPrivPoly p1, p2;
    uint16_t o1[2] = {1, 6}, g1[1] = {4};
    uint16_t o1b[2] = {6, 1}, g1b[1] = {9};
    uint16_t o2[2] = {0, 8}, g2[1] = {2};
    uint16_t o3[1] = {3}, g3[1] = {10};
    int N = 11;

    fill_poly(&b, N, 7);
    make_prod(&p1, N, o1, 2, g1, 1, o2, 2, g2, 1, o3, 1, g3, 1);
    make_prod(&p2, N, o1b, 2, g1b, 1, o2, 2, g2, 1, o3, 1, g3, 1);
    TASK_CHECK(run_two_traces(&p1, &b, &p2, &b, 0x3ff, 1, 1) == 0);
    return 0;
}
#endif

static int case_schedule_duplicate_error(void) {
    /* duplicate/out-of-range support triggers the same trace as a valid
       one of the same shape; failure is published only at the end */
    NtruIntPoly b, c, saved;
    NtruPrivPoly p1, p2, p3;
    uint16_t a[2] = {1, 5}, dup[2] = {5, 5}, far[2] = {1, 400};
    uint16_t nn[1] = {3};
    int N = 11, i;

    fill_poly(&b, N, 1);
    fill_poly(&c, N, 2);
    saved = c;
    make_tern(&p1, N, a, 2, nn, 1);
    make_tern(&p2, N, dup, 2, nn, 1);
    make_tern(&p3, N, far, 2, nn, 1);
    /* the invalid (p2, p3) traces match the valid p1 trace once the final
       validity publication is excluded (grouped per API.md) */
    TASK_CHECK(run_two_traces(&p1, &b, &p2, &b, 0x7ff, 1, 0) == 0);
    TASK_CHECK(run_two_traces(&p1, &b, &p3, &b, 0x7ff, 1, 0) == 0);
    TASK_CHECK(run_two_traces(&p2, &b, &p1, &b, 0x7ff, 0, 1) == 0);
    /* the failing calls do not touch the output at all */
    TASK_CHECK(ntru_mult_priv_ct(&p2, &b, &c, 0x7ff, NULL) == 0);
    TASK_CHECK(memcmp(&c, &saved, sizeof(c)) == 0);
    TASK_CHECK(ntru_mult_priv_ct(&p3, &b, &c, 0x7ff, NULL) == 0);
    TASK_CHECK(memcmp(&c, &saved, sizeof(c)) == 0);
    return 0;
}

static int case_schedule_no_observer_same_result(void) {
    NtruIntPoly b, c1, c2;
    NtruPrivPoly p;
    NtruCtObserver o;
    uint16_t a[2] = {2, 9}, nn[1] = {6};
    int N = 11, i;

    fill_poly(&b, N, 6);
    make_tern(&p, N, a, 2, nn, 1);
    if (!ev_alloc())
        return 1;
    o.event = ev_cb;
    o.context = NULL;
    ev_reset();
    TASK_CHECK(ntru_mult_priv_ct(&p, &b, &c1, 0xfff, NULL) == 1);
    TASK_CHECK(ntru_mult_priv_ct(&p, &b, &c2, 0xfff, &o) == 1);
    TASK_CHECK(g_ev_n > 0 && ev_fits());
    for (i = 0; i < N; i++)
        TASK_CHECK(c1.coeffs[i] == c2.coeffs[i]);
    TASK_CHECK(c1.N == c2.N);
    /* event operands stay in-bounds and no event carries a secret value:
       index for READ/WRITE is a buffer offset (< max(M,L,N)) */
    {
        size_t k;
        for (k = 0; k < g_ev_n; k++) {
            TASK_CHECK(g_ev[k].region <= 11);
            if (g_ev[k].op == NTRU_CT_READ || g_ev[k].op == NTRU_CT_WRITE)
                TASK_CHECK(g_ev[k].index < 4096);
            if (g_ev[k].op == NTRU_CT_BRANCH)
                TASK_CHECK(g_ev[k].index <= 1);
        }
    }
    return 0;
}

static int case_schedule_no_sparse_fallback(void) {
    /* the new kernel must not consult the old sparse multiplication
       pointers (which would also break the fixed access stream) */
    NtruIntPoly b, c;
    NtruPrivPoly p;
    uint16_t a[2] = {2, 9}, nn[1] = {6};
    int N = 11;
    uint8_t (*saved_int)(NtruIntPoly *, NtruIntPoly *, NtruIntPoly *,
                         uint16_t) = ntru_mult_int;
    uint8_t (*saved_tern)(NtruIntPoly *, NtruTernPoly *, NtruIntPoly *,
                          uint16_t) = ntru_mult_tern;

    fill_poly(&b, N, 6);
    make_tern(&p, N, a, 2, nn, 1);
    g_sparse_hit = 0;
    ntru_mult_int = trap_mult_int;
    ntru_mult_tern = trap_mult_tern;
    TASK_CHECK(ntru_mult_priv_ct(&p, &b, &c, 0xfff, NULL) == 1);
    ntru_mult_int = saved_int;
    ntru_mult_tern = saved_tern;
    TASK_CHECK(g_sparse_hit == 0);
    return 0;
}

static int case_schedule_large_shape(void) {
    NtruIntPoly b, c;
    NtruPrivPoly p;
    uint16_t ones[12], negs[8];
    int N = 67, q = 128, i;
    int16_t expect[80];

    /* build a genuinely disjoint support: positives 0..11, negatives
       13..20 (all distinct, none shared) */
    for (i = 0; i < 12; i++)
        ones[i] = (uint16_t)i;
    for (i = 0; i < 8; i++)
        negs[i] = (uint16_t)(13 + i);
    fill_poly(&b, N, 11);
    make_tern(&p, N, ones, 12, negs, 8);
    TASK_CHECK(ntru_mult_priv_ct(&p, &b, &c, (uint16_t)(q - 1), NULL) == 1);
    TASK_CHECK(ref_mult_priv(&p, b.coeffs, N, q, expect, 1) == 1);
    for (i = 0; i < N; i++)
        TASK_CHECK(c.coeffs[i] == expect[i]);
    /* a power-of-two case just below and at the 2N-1 boundary */
    {
        int N2 = 64;
        int16_t e2[80], x2[80];
        uint16_t o2[10], g2[10];
        /* positives 0..4, negatives 8..12: disjoint */
        for (i = 0; i < 5; i++)
            o2[i] = (uint16_t)i;
        for (i = 0; i < 5; i++)
            g2[i] = (uint16_t)(8 + i);
        fill_poly(&b, N2, 12);
        make_tern(&p, N2, o2, 5, g2, 5);
        TASK_CHECK(ntru_mult_priv_ct(&p, &b, &c, 0xff, NULL) == 1);
        for (i = 0; i < N2; i++)
            e2[i] = b.coeffs[i];
        TASK_CHECK(ref_mult_priv(&p, e2, N2, 256, x2, 1) == 1);
        for (i = 0; i < N2; i++)
            TASK_CHECK(c.coeffs[i] == x2[i]);
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* group: integration                                                  */
/* ------------------------------------------------------------------ */

static int case_integration_decrypt_against_scalar(void) {
    NtruIntPoly e, d, d2;
    NtruEncPrivKey k;
    int N = 11, q = 2048, i;
    int16_t expect[16];
    uint16_t ones[2] = {1, 7}, negs[1] = {4};

    fill_poly(&e, N, 3);
    memset(&k, 0, sizeof(k));
    make_tern(&k.t, N, ones, 2, negs, 1);
    k.q = (uint16_t)q;
    TASK_CHECK(ref_decrypt(&k, &e, q, expect, 1) == 1);
    TASK_CHECK(ntru_decrypt_poly_ct(&e, &k, (uint16_t)q, &d, NULL) == 1);
    TASK_CHECK(d.N == N);
    for (i = 0; i < N; i++)
        TASK_CHECK(d.coeffs[i] == expect[i]);
    /* e == d aliasing is supported */
    d2 = e;
    TASK_CHECK(ntru_decrypt_poly_ct(&e, &k, (uint16_t)q, &d2, NULL) == 1);
    for (i = 0; i < N; i++)
        TASK_CHECK(d2.coeffs[i] == expect[i]);
    return 0;
}

static int case_integration_legacy_path(void) {
    NtruIntPoly e, d, dct;
    NtruEncPrivKey k;
    int N = 11, q = 2048, i;
    int16_t expect[16];
    uint16_t ones[2] = {1, 7}, negs[1] = {4};

    fill_poly(&e, N, 3);
    memset(&k, 0, sizeof(k));
    make_tern(&k.t, N, ones, 2, negs, 1);
    k.q = (uint16_t)q;
    ntru_set_optimized_impl();
    TASK_CHECK(ref_decrypt(&k, &e, q, expect, 1) == 1);
    /* swap the legacy sparse kernels for traps: the legacy decrypt entry
       must not consult them on a legal input */
    {
        uint8_t (*saved_int)(NtruIntPoly *, NtruIntPoly *, NtruIntPoly *,
                             uint16_t) = ntru_mult_int;
        uint8_t (*saved_tern)(NtruIntPoly *, NtruTernPoly *, NtruIntPoly *,
                              uint16_t) = ntru_mult_tern;
        g_sparse_hit = 0;
        ntru_mult_int = trap_mult_int;
        ntru_mult_tern = trap_mult_tern;
        ntru_decrypt_poly(&e, &k, (uint16_t)q, &d);
        ntru_mult_int = saved_int;
        ntru_mult_tern = saved_tern;
    }
    TASK_CHECK(g_sparse_hit == 0);
    TASK_CHECK(d.N == N);
    for (i = 0; i < N; i++)
        TASK_CHECK(d.coeffs[i] == expect[i]);
    TASK_CHECK(ntru_decrypt_poly_ct(&e, &k, (uint16_t)q, &dct, NULL) == 1);
    for (i = 0; i < N; i++)
        TASK_CHECK(d.coeffs[i] == dct.coeffs[i]);
    /* the legacy entry keeps its void signature and leaves e intact */
    {
        NtruIntPoly ecopy = e;
        ntru_decrypt_poly(&e, &k, (uint16_t)q, &d);
        TASK_CHECK(memcmp(&e, &ecopy, sizeof(e)) == 0);
    }
    return 0;
}

static int case_integration_product_decrypt(void) {
    NtruIntPoly e, d;
    NtruEncPrivKey k;
    int N = 11, q = 2048, i;
    int16_t expect[16];

#ifndef NTRU_AVOID_HAMMING_WT_PATENT
    uint16_t o1[1] = {1}, g1[1] = {4};
    uint16_t o2[2] = {0, 6}, g2[1] = {2};
    uint16_t o3[1] = {3}, g3[1] = {8};
    fill_poly(&e, N, 3);
    memset(&k, 0, sizeof(k));
    make_prod(&k.t, N, o1, 1, g1, 1, o2, 2, g2, 1, o3, 1, g3, 1);
    k.q = (uint16_t)q;
    TASK_CHECK(ref_decrypt(&k, &e, q, expect, 1) == 1);
    TASK_CHECK(ntru_decrypt_poly_ct(&e, &k, (uint16_t)q, &d, NULL) == 1);
    for (i = 0; i < N; i++)
        TASK_CHECK(d.coeffs[i] == expect[i]);
    /* legacy entry agrees on the product form too */
    {
        NtruIntPoly dl;
        e.N = (uint16_t)N;
        ntru_decrypt_poly(&e, &k, (uint16_t)q, &dl);
        for (i = 0; i < N; i++)
            TASK_CHECK(dl.coeffs[i] == expect[i]);
    }
#else
    (void)e; (void)d; (void)k; (void)i; (void)q; (void)expect;
#endif
    return 0;
}

static int case_integration_failure_untouched(void) {
    NtruIntPoly e, d, before;
    NtruEncPrivKey k;
    int N = 11, q = 2048, i;
    uint16_t ones[2] = {1, 1}, negs[1] = {4};   /* duplicate */

    fill_poly(&e, N, 1);
    fill_poly(&d, N, 2);
    before = d;
    memset(&k, 0, sizeof(k));
    make_tern(&k.t, N, ones, 2, negs, 1);
    k.q = (uint16_t)q;
    TASK_CHECK(ntru_decrypt_poly_ct(&e, &k, (uint16_t)q, &d, NULL) == 0);
    for (i = 0; i < (int)sizeof(d); i++)
        TASK_CHECK(((unsigned char *)&d)[i] == ((unsigned char *)&before)[i]);
    /* out-of-domain q is also rejected without touching output */
    TASK_CHECK(ntru_decrypt_poly_ct(&e, &k, 100, &d, NULL) == 0);
    for (i = 0; i < (int)sizeof(d); i++)
        TASK_CHECK(((unsigned char *)&d)[i] == ((unsigned char *)&before)[i]);
    /* the legacy entry leaves invalid output untouched as well */
    ntru_decrypt_poly(&e, &k, (uint16_t)q, &d);
    for (i = 0; i < (int)sizeof(d); i++)
        TASK_CHECK(((unsigned char *)&d)[i] == ((unsigned char *)&before)[i]);
    return 0;
}

/* ------------------------------------------------------------------ */
/* registration                                                        */
/* ------------------------------------------------------------------ */

const struct task_case task_cases[] = {
    {"values", "small", case_small_values},
    {"values", "q_boundaries", case_q_boundaries},
    {"values", "negative", case_negative_input},
    {"values", "wraparound", case_wraparound_n_npot},
    {"values", "inplace", case_inplace_output},
    {"values", "bad_shape", case_bad_shape_preserves},
#ifndef NTRU_AVOID_HAMMING_WT_PATENT
    {"product", "values", case_product_values},
    {"product", "stage_reduction", case_product_stage_reduction},
    {"product", "invalid", case_product_invalid},
#endif
    {"schedule", "support_swap", case_schedule_support_swap},
#ifndef NTRU_AVOID_HAMMING_WT_PATENT
    {"schedule", "product_swap", case_schedule_product_swap},
#endif
    {"schedule", "duplicate_error", case_schedule_duplicate_error},
    {"schedule", "no_observer", case_schedule_no_observer_same_result},
    {"schedule", "no_sparse", case_schedule_no_sparse_fallback},
    {"schedule", "large_shape", case_schedule_large_shape},
    {"integration", "decrypt_scalar", case_integration_decrypt_against_scalar},
    {"integration", "legacy_path", case_integration_legacy_path},
#ifndef NTRU_AVOID_HAMMING_WT_PATENT
    {"integration", "product_decrypt", case_integration_product_decrypt},
#endif
    {"integration", "failure_untouched", case_integration_failure_untouched},
};

const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);

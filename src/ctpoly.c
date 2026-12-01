/*
 * ctpoly.c - constant-address-path private polynomial multiplication for
 *            NTRUEncrypt (NTRU x^N-1 ring).
 *
 * Scope of the guarantee
 * ----------------------
 * Only the multiplication stage (secret index validation, expansion of the
 * sparse ternary tables, the ring convolution, intermediate reductions and
 * workspace wipe) is written with a secret-independent schedule.  The
 * centring / mod-3 tail used by ntru_decrypt_poly_ct is inherited from
 * pre-existing scalar helpers and is explicitly NOT claimed to be
 * constant-time.  Nothing below claims that the whole library is.
 *
 * Algorithm
 * ---------
 *  1. Dense input e is normalised mod q (q a power of two, 2 <= q <= 8192)
 *     into a length-M workspace, M = smallest power of two >= 2N-1.
 *  2. A sparse ternary component with w = num_ones + num_neg_ones entries is
 *     expanded into dense coefficients without a secret scatter:
 *        - records (key, value) are placed at public slots; key = 2*index
 *          plus one public tag bit (0 for a secret table entry, 1 for the
 *          public ring position / filler).  Slots 0..N-1 are the public
 *          positions, slots N..N+w-1 the secret entries.
 *        - a bitonic sorting network (O(L log^2 L) comparators, L the
 *          smallest power of two >= N+w) sorts the records by key with
 *          branchless compare-exchange.  Equal keys put the secret entry
 *          before the public entry.
 *        - a fixed scan pairs each public record with the immediately
 *          preceding secret record of the same index; index range and
 *          duplicate violations are accumulated into an error word (never
 *          used for early exit).
 *        - a second branchless bitonic pass, keyed by
 *          (public_tag, current_slot), stably compacts public records to
 *          the front; positions 0..N-1 now hold the dense coefficients
 *          (fillers sort after the real ring positions because their
 *          original key was larger).
 *     No address ever derives from a secret index or coefficient value.
 *  3. The main convolution is an exact NTT over the prime field
 *     p = 2013265921 = 15*2^27 + 1 (primitive root 31), length M.
 *     Coefficient bound: the dense operand is reduced mod q (<= 8191) and
 *     the sparse component contributes at most w <= NTRU_MAX_ONES +
 *     NTRU_MAX_ONES <= 998 terms of magnitude 1 (or 2 for the deliberately
 *     computed invalid duplicate case), giving |linear convolution| <=
 *     998*8191*2 = 16,349,236 < p/2 = 1,006,632,960.  Every residue is
 *     therefore recovered as its signed representative by a single
 *     subtraction of p (sign recovery), then reduced mod q with a
 *     power-of-two mask.  The mask is only applied to the recovered
 *     integer, never to a residue of the transform prime.
 *     For product form each stage (e*f1, then *f2, plus e*f3) is reduced
 *     mod q before the next stage, so no product-form intermediate is
 *     bounded by a single component's bound; bounds above already cover
 *     each reduced intermediate.
 *  4. The caller's output is written only after every event of the fixed
 *     schedule and the wipe have run.  The commit decision itself is the
 *     public return classification and is intentionally the only
 *     data-dependent branch.
 *
 * Complexity
 * ----------
 *   expansion: one bitonic sort on L records plus a linear scan and one
 *              bitonic pass on the same array -> O(L log^2 L) time,
 *              O(L) space (implemented as two O(L log^2 L) passes).
 *   convolution: O(M log M) NTT butterflies, a fixed number of transforms
 *              (3 for ternary, 8 for product form), O(M) pointwise work,
 *              O(M) space.
 *   total: O(L log^2 L + M log M) time and O(L + M) space, with L computed
 *          per component for product form.
 *
 * Observer regions (stable per call)
 * ----------------------------------
 *   1  CT_R_E      normalised dense e / its NTT (M entries)
 *   2  CT_R_F      component dense expansion / its NTT (M entries)
 *   3  CT_R_W      pointwise product & inverse-transform workspace (M)
 *   4  CT_R_X      product-form stage-2 padded transform (M)
 *   5  CT_R_Y      product-form stage-1 coefficients (N)
 *   6  CT_R_SORT   expansion record array (L)
 *   7  CT_R_ON     caller's ones[] table (read only)
 *   8  CT_R_NEG    caller's neg_ones[] table (read only)
 *   9  CT_R_IN     caller's e.coeffs (read only)
 *  10  CT_R_OUT    caller's output coefficients / N field
 *  11  CT_R_RES    result coefficients (N)
 *   0  no named buffer (branch/comparison/constant arithmetic events)
 *
 * Every real array access, every secret data comparison (COMPARE, whose
 * index is always the public 0 because the comparison result is secret),
 * every public branch decision (BRANCH, index = the public boolean) and
 * every modular add/multiply primitive below emits an in-place event.
 * With no observer the identical code path runs; only the callback calls
 * are skipped.
 *
 * Not proven here
 * ---------------
 * This is a source-level statement.  The C compiler is free to reorder,
 * spill, vectorise or turn branchless masks into branches, and the
 * processor may speculate / cache in secret-dependent ways; the sorting
 * network is branchless at the C level, not at the machine level.  No
 * timing measurements are used as evidence.
 *
 * Site table (all indices are buffer offsets or public booleans)
 * -------------------------------------------------------------
 *   1  IN read of e.coeffs[i]               (region 9)
 *   2  IN normalised write                  (region 1)
 *   5/6  bit-reversal read/write            (region = transform buffer)
 *   7/8  butterfly read u / read v          (region = transform buffer)
 *   9  butterfly multiply                   (region = transform buffer, i+j)
 *  10  modular add primitive                (region 0)
 *  11/12 butterfly write u/v                (region = transform buffer)
 *  13/14/15 inverse-scale read/mul/write    (region = transform buffer)
 *  16/17/18 pointwise read/read/mul/write   (regions A,B,out)
 *  19/20  record read/write                 (region 6)
 *  21/22  sort record compare / branchless select
 *  23/24  ones[] / neg_ones[] table reads   (regions 7/8; index is the
 *                                            public table slot, never the
 *                                            secret value)
 *  25/26  range-check read/compare
 *  27/28  duplicate-check read/compare
 *  29/30/31 pairing read/compare/write
 *  32/33 tag read/write
 *  34/35/36 dense extraction read/compare/write (region 2)
 *  37  zero fill write
 *  38/39/40 fold read/compare/write
 *  41/42/43/44 product-form combine
 *  45/46  product-form padding read/write
 *  47/48  generic addition read/compare/write
 *  49/50  output coefficient / N write      (region 10)
 *  52  wipe write (regions 1..6, 11)
 *  53  final validity publication          (region 10; public return
 *                                            classification, excluded from
 *                                            cross-secret trace comparison)
 *  Branch sites 55..75 carry index = public boolean; 76..78 are constant
 *  modular add/multiply/compare primitives with index 0.
 *
 * Scheduling / complexity accounting
 * ----------------------------------
 *  A component with w = num_ones + num_neg_ones entries uses L =
 *  pow2 >= N + w.  ct_expand performs: L record writes, 2 bitonic sorts
 *  (each sum_{k<=L} sum_{j} L = O(L log^2 L) comparators), a linear
 *  range/dup/pair/tag scan, and N dense writes.  The NTT uses
 *  (M/2) log2(M) butterflies per transform plus M pointwise products;
 *  ternary form uses 2 transforms + 1 pointwise, product form uses
 *  6 transforms + 3 pointwise plus O(N) combines.  Therefore the
 *  multiplication stage is O(L log^2 L + M log M) time and O(M + L)
 *  space, with no N*weight or N*N fallback and no secret scatter: the
 *  only index-dependent array writes are at public loop positions.
 */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "ctpoly.h"
#include "poly.h"

/* The source-level scheduling statement covers the multiplication stage
 * only.  The decrypt entry's centring / mod-3 tail uses the pre-existing
 * scalar helpers and is not claimed to be constant-time.  ntru_mult_priv
 * remains available with its original signature for the rest of the
 * library; only the decrypt multiplication path was redirected. */

#define CT_MODULUS 2013265921u   /* 15*2^27 + 1, prime */
#define CT_GENERATOR 31u         /* primitive root modulo CT_MODULUS */
#define CT_HALF (CT_MODULUS / 2u)

#ifndef NTRU_AVOID_HAMMING_WT_PATENT
#define CT_HAS_PROD 1
#else
#define CT_HAS_PROD 0
#endif

/* stable region identifiers; see the table in the file comment */
enum {
    CT_R_NONE = 0,
    CT_R_E = 1,
    CT_R_F = 2,
    CT_R_W = 3,
    CT_R_X = 4,
    CT_R_Y = 5,
    CT_R_SORT = 6,
    CT_R_ON = 7,
    CT_R_NEG = 8,
    CT_R_IN = 9,
    CT_R_OUT = 10,
    CT_R_RES = 11
};

/* stable source-site identifiers */
enum {
    CT_S_IN_READ = 1,
    CT_S_IN_WRITE,
    CT_S_IN_CMP,
    CT_S_NTT_REV_READ,
    CT_S_NTT_REV_WRITE,
    CT_S_NTT_READ_U,
    CT_S_NTT_READ_V,
    CT_S_NTT_MUL,
    CT_S_NTT_CMP,
    CT_S_NTT_ADD,
    CT_S_NTT_WRITE_U,
    CT_S_NTT_WRITE_V,
    CT_S_NTT_SCALE_READ,
    CT_S_NTT_SCALE_MUL,
    CT_S_NTT_SCALE_WRITE,
    CT_S_PW_READ_A,
    CT_S_PW_READ_B,
    CT_S_PW_MUL,
    CT_S_PW_WRITE,
    CT_S_REC_READ,
    CT_S_REC_WRITE,
    CT_S_REC_CMP,
    CT_S_REC_SEL,
    CT_S_IDX_ON_READ,
    CT_S_IDX_NEG_READ,
    CT_S_VALID_READ,
    CT_S_VALID_CMP,
    CT_S_DUP_READ,
    CT_S_DUP_CMP,
    CT_S_PAIR_READ,
    CT_S_PAIR_CMP,
    CT_S_PAIR_WRITE,
    CT_S_TAG_READ,
    CT_S_TAG_WRITE,
    CT_S_DENSE_READ,
    CT_S_DENSE_CMP,
    CT_S_DENSE_WRITE,
    CT_S_ZERO_WRITE,
    CT_S_FOLD_READ,
    CT_S_FOLD_CMP,
    CT_S_FOLD_WRITE,
    CT_S_COMB_READ_Y,
    CT_S_COMB_READ_W,
    CT_S_COMB_CMP,
    CT_S_COMB_ADD,
    CT_S_COMB_WRITE,
    CT_S_PAD_READ,
    CT_S_PAD_WRITE,
    CT_S_ADD_READ,
    CT_S_ADD_CMP,
    CT_S_ADD_WRITE,
    CT_S_OUT_WRITE,
    CT_S_OUT_N,
    CT_S_COMMIT_BRANCH,
    CT_S_WIPE_WRITE,
    CT_S_BR_NTT_LEN,
    CT_S_BR_NTT_I,
    CT_S_BR_NTT_J,
    CT_S_BR_NTT_REV,
    CT_S_BR_SORT_K,
    CT_S_BR_SORT_J,
    CT_S_BR_SORT_I,
    CT_S_BR_SORT_SKIP,
    CT_S_BR_BUILD,
    CT_S_BR_VALID,
    CT_S_BR_DUP,
    CT_S_BR_PROD_PATH,
    CT_S_BR_SEL,
    CT_S_BR_PAIR,
    CT_S_BR_TAG,
    CT_S_BR_DENSE,
    CT_S_BR_FOLD,
    CT_S_BR_COMB,
    CT_S_BR_PAD,
    CT_S_BR_ADD,
    CT_S_BR_POINT,
    CT_S_BR_SCALE,
    CT_S_CONST_MUL,
    CT_S_CONST_ADD,
    CT_S_CONST_CMP
};

typedef struct CtRec {
    uint32_t key;
    int32_t val;
} CtRec;

static void ct_ev(const NtruCtObserver *o, uint32_t site, uint32_t region,
                  size_t index, enum NtruCtOp op) {
    if (o != NULL && o->event != NULL)
        o->event(o->context, site, region, index, op);
}

static void ct_branch(const NtruCtObserver *o, uint32_t site, int cond) {
    ct_ev(o, site, CT_R_NONE, (size_t)(cond ? 1 : 0), NTRU_CT_BRANCH);
}

static uint32_t ct_powm(uint32_t base, uint32_t exp, const NtruCtObserver *o) {
    uint32_t r = 1;
    while (exp != 0) {
        ct_branch(o, CT_S_BR_NTT_REV, 1);
        if (exp & 1u) {
            ct_branch(o, CT_S_BR_NTT_REV, 1);
            ct_ev(o, CT_S_CONST_MUL, CT_R_NONE, 0, NTRU_CT_MUL);
            r = (uint32_t)((uint64_t)r * base % CT_MODULUS);
        }
        exp >>= 1;
        if (exp != 0) {
            ct_branch(o, CT_S_BR_NTT_REV, 1);
            ct_ev(o, CT_S_CONST_MUL, CT_R_NONE, 0, NTRU_CT_MUL);
            base = (uint32_t)((uint64_t)base * base % CT_MODULUS);
        }
    }
    return r;
}

/* branchless x % CT_MODULUS for x in [0, 2p) */
static uint32_t ct_reduce_once(uint32_t x, const NtruCtObserver *o) {
    uint32_t ge = (uint32_t)(x >= CT_MODULUS);
    ct_ev(o, CT_S_NTT_CMP, CT_R_NONE, 0, NTRU_CT_COMPARE);
    ge = (uint32_t)0 - ge;
    return x - (CT_MODULUS & ge);
}

static uint32_t ct_addm(uint32_t a, uint32_t b, const NtruCtObserver *o) {
    uint32_t s = a + b;   /* < 2p */
    ct_ev(o, CT_S_NTT_ADD, CT_R_NONE, 0, NTRU_CT_ADD);
    return ct_reduce_once(s, o);
}

static uint32_t ct_subm(uint32_t a, uint32_t b, const NtruCtObserver *o) {
    /* a - b mod p, branchless; a,b < p so a + p - b < 2p */
    uint32_t d = a + CT_MODULUS - b;
    ct_ev(o, CT_S_NTT_ADD, CT_R_NONE, 0, NTRU_CT_ADD);
    return ct_reduce_once(d, o);
}

/* signed recovery of a residue in (-p/2, p/2] */
static int64_t ct_center(uint32_t r, const NtruCtObserver *o) {
    uint32_t gt;
    ct_ev(o, CT_S_FOLD_CMP, CT_R_NONE, 0, NTRU_CT_COMPARE);
    gt = (uint32_t)(r > CT_HALF);          /* secret comparison result */
    gt = (uint32_t)0 - gt;                 /* 0 or 0xffffffff */
    return (int64_t)(r - (CT_MODULUS & gt));
}

static size_t ct_pow2_ge(size_t x) {
    size_t p = 1;
    while (p < x)
        p <<= 1;
    return p;
}

/*
 * Forward / inverse NTT over CT_MODULUS.  n is a power of two <= 2^27.
 * Every loop bound and every address is a function of n and the public
 * loop variables only.
 */
static void ct_ntt(uint32_t *a, size_t n, int inverse, uint32_t region,
                   const NtruCtObserver *o) {
    size_t i, j, bit, len, half;
    uint32_t wlen, w, root, inv_n;

    j = 0;
    for (i = 1; i < n; i++) {
        ct_branch(o, CT_S_BR_NTT_REV, 1);
        bit = n >> 1;
        while (j & bit) {
            ct_branch(o, CT_S_BR_NTT_REV, 1);
            j ^= bit;
            bit >>= 1;
        }
        j ^= bit;
        ct_branch(o, CT_S_BR_NTT_REV, (i < j) ? 1 : 0);
        if (i < j) {
            uint32_t t;
            ct_ev(o, CT_S_NTT_REV_READ, region, i, NTRU_CT_READ);
            ct_ev(o, CT_S_NTT_REV_READ, region, j, NTRU_CT_READ);
            t = a[i];
            a[i] = a[j];
            a[j] = t;
            ct_ev(o, CT_S_NTT_REV_WRITE, region, i, NTRU_CT_WRITE);
            ct_ev(o, CT_S_NTT_REV_WRITE, region, j, NTRU_CT_WRITE);
        }
    }

    root = inverse ? ct_powm(CT_GENERATOR, CT_MODULUS - 2u, o) : CT_GENERATOR;
    for (len = 2; len <= n; len <<= 1) {
        ct_branch(o, CT_S_BR_NTT_LEN, 1);
        wlen = ct_powm(root, (CT_MODULUS - 1u) / (uint32_t)len, o);
        half = len >> 1;
        for (i = 0; i < n; i += len) {
            ct_branch(o, CT_S_BR_NTT_I, 1);
            w = 1;
            for (j = 0; j < half; j++) {
                uint32_t u, v;
                ct_branch(o, CT_S_BR_NTT_J, 1);
                ct_ev(o, CT_S_NTT_READ_U, region, i + j, NTRU_CT_READ);
                ct_ev(o, CT_S_NTT_READ_V, region, i + j + half, NTRU_CT_READ);
                u = a[i + j];
                v = (uint32_t)((uint64_t)a[i + j + half] * w % CT_MODULUS);
                ct_ev(o, CT_S_NTT_MUL, region, i + j, NTRU_CT_MUL);
                a[i + j] = ct_addm(u, v, o);
                a[i + j + half] = ct_subm(u, v, o);
                ct_ev(o, CT_S_NTT_WRITE_U, region, i + j, NTRU_CT_WRITE);
                ct_ev(o, CT_S_NTT_WRITE_V, region, i + j + half, NTRU_CT_WRITE);
                ct_ev(o, CT_S_CONST_MUL, CT_R_NONE, 0, NTRU_CT_MUL);
                w = (uint32_t)((uint64_t)w * wlen % CT_MODULUS);
            }
        }
    }

    if (inverse) {
        inv_n = ct_powm((uint32_t)n, CT_MODULUS - 2u, o);
        for (i = 0; i < n; i++) {
            ct_branch(o, CT_S_BR_SCALE, 1);
            ct_ev(o, CT_S_NTT_SCALE_READ, region, i, NTRU_CT_READ);
            ct_ev(o, CT_S_NTT_SCALE_MUL, region, i, NTRU_CT_MUL);
            a[i] = (uint32_t)((uint64_t)a[i] * inv_n % CT_MODULUS);
            ct_ev(o, CT_S_NTT_SCALE_WRITE, region, i, NTRU_CT_WRITE);
        }
    }
}

static void ct_pointwise(uint32_t *out, const uint32_t *x, const uint32_t *y,
                         size_t n, uint32_t rx, uint32_t ry, uint32_t rout,
                         const NtruCtObserver *o) {
    size_t i;
    for (i = 0; i < n; i++) {
        uint32_t v;
        ct_branch(o, CT_S_BR_POINT, 1);
        ct_ev(o, CT_S_PW_READ_A, rx, i, NTRU_CT_READ);
        ct_ev(o, CT_S_PW_READ_B, ry, i, NTRU_CT_READ);
        v = (uint32_t)((uint64_t)x[i] * y[i] % CT_MODULUS);
        ct_ev(o, CT_S_PW_MUL, rout, i, NTRU_CT_MUL);
        out[i] = v;
        ct_ev(o, CT_S_PW_WRITE, rout, i, NTRU_CT_WRITE);
    }
}

/*
 * Branchless bitonic sort of n = 2^k records by `key`, ascending.
 * Comparators read/write at public positions; the comparison result (which
 * may depend on secret keys) is only used through a mask.
 */
static void ct_sort(CtRec *r, size_t n, const NtruCtObserver *o) {
    size_t k, j, i, l;
    for (k = 2; k <= n; k <<= 1) {
        ct_branch(o, CT_S_BR_SORT_K, 1);
        for (j = k >> 1; j > 0; j >>= 1) {
            ct_branch(o, CT_S_BR_SORT_J, 1);
            for (i = 0; i < n; i++) {
                ct_branch(o, CT_S_BR_SORT_I, 1);
                l = i ^ j;
                ct_branch(o, CT_S_BR_SORT_SKIP, (l > i) ? 1 : 0);
                if (l > i) {
                    uint32_t k0, k1, mask, asc_bit, cond;
                    int32_t v0, v1;
                    uint32_t a0, a1, nk0, nk1, nv0, nv1;
                    /* ascending direction is a public function of i,k;
                       evaluated before any event callback runs */
                    ct_ev(o, CT_S_REC_READ, CT_R_SORT, i, NTRU_CT_READ);
                    ct_ev(o, CT_S_REC_READ, CT_R_SORT, l, NTRU_CT_READ);
                    k0 = r[i].key;
                    k1 = r[l].key;
                    v0 = r[i].val;
                    v1 = r[l].val;
                    /* ascending direction is a public function of i,k */
                    asc_bit = (uint32_t)(((i & k) == 0) ? 1u : 0u);
                    ct_branch(o, CT_S_BR_SEL, (int)asc_bit);
                    ct_ev(o, CT_S_REC_CMP, CT_R_NONE, 0, NTRU_CT_COMPARE);
                    {
                        uint32_t lt = (uint32_t)(k0 < k1);
                        uint32_t gt = (uint32_t)(k0 > k1);
                        /* mask-select, no C-level conditional on a secret */
                        cond = (asc_bit & gt) | ((asc_bit ^ 1u) & lt);
                    }
                    mask = (uint32_t)0 - cond;
                    a0 = (uint32_t)v0;
                    a1 = (uint32_t)v1;
                    nv0 = (a0 & ~mask) | (a1 & mask);
                    nv1 = (a1 & ~mask) | (a0 & mask);
                    nk0 = (k0 & ~mask) | (k1 & mask);
                    nk1 = (k1 & ~mask) | (k0 & mask);
                    r[i].key = nk0;
                    r[i].val = (int32_t)nv0;
                    r[l].key = nk1;
                    r[l].val = (int32_t)nv1;
                    ct_ev(o, CT_S_REC_WRITE, CT_R_SORT, i, NTRU_CT_WRITE);
                    ct_ev(o, CT_S_REC_WRITE, CT_R_SORT, l, NTRU_CT_WRITE);
                }
            }
        }
    }
}

/*
 * Expand one sparse ternary component into dense coefficients mod p.
 * Returns a sticky error word; work and event stream are independent of
 * the secret indices, duplicates or out-of-range entries.
 */
static uint32_t ct_expand(const uint16_t *ones, uint16_t num_ones,
                          const uint16_t *negs, uint16_t num_neg,
                          uint16_t N, CtRec *rec, size_t L,
                          uint32_t *dense, size_t M,
                          const NtruCtObserver *o) {
    size_t t, i;
    uint16_t j;
    uint32_t bad = 0;

    /* public ring positions first */
    for (t = 0; t < (size_t)N; t++) {
        ct_branch(o, CT_S_BR_BUILD, 1);
        rec[t].key = ((uint32_t)t << 1) | 1u;
        rec[t].val = 0;
        ct_ev(o, CT_S_REC_WRITE, CT_R_SORT, t, NTRU_CT_WRITE);
    }
    for (j = 0; j < num_ones; j++) {
        uint16_t s;
        ct_branch(o, CT_S_BR_BUILD, 1);
        ct_ev(o, CT_S_IDX_ON_READ, CT_R_ON, j, NTRU_CT_READ);
        s = ones[j];
        rec[N + j].key = ((uint32_t)s << 1) | 0u;
        rec[N + j].val = 1;
        ct_ev(o, CT_S_REC_WRITE, CT_R_SORT, (size_t)(N + j), NTRU_CT_WRITE);
    }
    for (j = 0; j < num_neg; j++) {
        uint16_t s;
        ct_branch(o, CT_S_BR_BUILD, 1);
        ct_ev(o, CT_S_IDX_NEG_READ, CT_R_NEG, j, NTRU_CT_READ);
        s = negs[j];
        rec[N + num_ones + j].key = ((uint32_t)s << 1) | 0u;
        rec[N + num_ones + j].val = -1;
        ct_ev(o, CT_S_REC_WRITE, CT_R_SORT,
              (size_t)(N + num_ones + j), NTRU_CT_WRITE);
    }
    for (t = (size_t)N + num_ones + num_neg; t < L; t++) {
        ct_branch(o, CT_S_BR_BUILD, 1);
        rec[t].key = 0xFFFFFFFFu;   /* filler, sorts after all ring positions */
        rec[t].val = 0;
        ct_ev(o, CT_S_REC_WRITE, CT_R_SORT, t, NTRU_CT_WRITE);
    }

    ct_sort(rec, L, o);

    /* range check: secret entries (low tag bit 0) must have index < N */
    for (t = 0; t < L; t++) {
        uint32_t key, secret, idx, range_bad;
        ct_branch(o, CT_S_BR_VALID, 1);
        ct_ev(o, CT_S_VALID_READ, CT_R_SORT, t, NTRU_CT_READ);
        key = rec[t].key;
        secret = (uint32_t)((key & 1u) == 0u);
        idx = key >> 1;
        ct_ev(o, CT_S_VALID_CMP, CT_R_NONE, 0, NTRU_CT_COMPARE);
        range_bad = secret & (uint32_t)(idx >= (uint32_t)N);
        bad |= range_bad;
    }

    /* duplicate check: two adjacent secret entries with equal index */
    for (t = 0; t + 1 < L; t++) {
        uint32_t k0, k1, both_secret, same;
        ct_branch(o, CT_S_BR_DUP, 1);
        ct_ev(o, CT_S_DUP_READ, CT_R_SORT, t, NTRU_CT_READ);
        ct_ev(o, CT_S_DUP_READ, CT_R_SORT, t + 1, NTRU_CT_READ);
        k0 = rec[t].key;
        k1 = rec[t + 1].key;
        both_secret = (uint32_t)(((k0 & 1u) == 0u) & ((k1 & 1u) == 0u));
        same = (uint32_t)((k0 >> 1) == (k1 >> 1));
        ct_ev(o, CT_S_DUP_CMP, CT_R_NONE, 0, NTRU_CT_COMPARE);
        bad |= both_secret & same;
    }

    /*
     * Pair each public record with the immediately preceding secret record
     * of the same index.  Previous key/value are carried in locals so the
     * access stream stays positional.
     */
    {
        /* sentinel key 1 has the public tag, so no match can fire at t=0 */
        uint32_t prev_key = 1u;
        int32_t prev_val = 0;
        for (t = 0; t < L; t++) {
            uint32_t cur_key, match, mask;
            int32_t cur_val;
            uint32_t nv;
            ct_branch(o, CT_S_BR_PAIR, 1);
            ct_ev(o, CT_S_PAIR_READ, CT_R_SORT, t, NTRU_CT_READ);
            cur_key = rec[t].key;
            cur_val = rec[t].val;
            ct_ev(o, CT_S_PAIR_CMP, CT_R_NONE, 0, NTRU_CT_COMPARE);
            match = (uint32_t)(((cur_key & 1u) == 1u) &
                               ((prev_key & 1u) == 0u) &
                               ((cur_key >> 1) == (prev_key >> 1)));
            mask = (uint32_t)0 - match;
            nv = ((uint32_t)prev_val & mask) | ((uint32_t)0 & ~mask);
            rec[t].val = (int32_t)nv;
            ct_ev(o, CT_S_PAIR_WRITE, CT_R_SORT, t, NTRU_CT_WRITE);
            prev_key = cur_key;
            prev_val = cur_val;
        }
    }

    /* second pass: stable compaction of public records by (tag, slot) */
    for (t = 0; t < L; t++) {
        uint32_t key, flag;
        ct_branch(o, CT_S_BR_TAG, 1);
        ct_ev(o, CT_S_TAG_READ, CT_R_SORT, t, NTRU_CT_READ);
        key = rec[t].key;
        flag = 1u - (key & 1u);   /* 0 public/filler, 1 secret */
        rec[t].key = (flag << 16) | (uint32_t)t;
        ct_ev(o, CT_S_TAG_WRITE, CT_R_SORT, t, NTRU_CT_WRITE);
    }

    ct_sort(rec, L, o);

    /* positions 0..N-1 are the dense ring coefficients */
    for (i = 0; i < (size_t)N; i++) {
        int32_t v;
        uint32_t neg_mask, uv;
        ct_branch(o, CT_S_BR_DENSE, 1);
        ct_ev(o, CT_S_DENSE_READ, CT_R_SORT, i, NTRU_CT_READ);
        v = rec[i].val;
        ct_ev(o, CT_S_DENSE_CMP, CT_R_NONE, 0, NTRU_CT_COMPARE);
        neg_mask = (uint32_t)0 - (uint32_t)(v < 0);
        uv = (uint32_t)v + (CT_MODULUS & neg_mask);
        dense[i] = uv;
        ct_ev(o, CT_S_DENSE_WRITE, CT_R_F, i, NTRU_CT_WRITE);
    }
    for (i = (size_t)N; i < M; i++) {
        ct_branch(o, CT_S_BR_DENSE, 1);
        dense[i] = 0;
        ct_ev(o, CT_S_ZERO_WRITE, CT_R_F, i, NTRU_CT_WRITE);
    }
    return bad;
}

/* Extract a length-N ring result from inverse-transform residues, folding
   the upper half (degree 2N-2 < M) and reducing mod q. */
static void ct_extract_fold(const uint32_t *src, uint16_t *dst,
                            size_t N, uint16_t mod_mask,
                            uint32_t rsrc, uint32_t rdst,
                            const NtruCtObserver *o) {
    size_t i;
    for (i = 0; i < N; i++) {
        int64_t lo, hi, sum;
        ct_branch(o, CT_S_BR_FOLD, 1);
        ct_ev(o, CT_S_FOLD_READ, rsrc, i, NTRU_CT_READ);
        lo = ct_center(src[i], o);
        ct_ev(o, CT_S_FOLD_READ, rsrc, i + N, NTRU_CT_READ);
        hi = ct_center(src[i + N], o);
        ct_ev(o, CT_S_FOLD_CMP, CT_R_NONE, 0, NTRU_CT_COMPARE);
        sum = lo + hi;
        dst[i] = (uint16_t)((uint64_t)(sum) & (uint64_t)mod_mask);
        ct_ev(o, CT_S_FOLD_WRITE, rdst, i, NTRU_CT_WRITE);
    }
}

/* res[i] = (y[i] + centred(src[i]) + centred(src[i+N])) mod q */
static void ct_combine(const uint32_t *src, const uint16_t *y, uint16_t *res,
                       size_t N, uint16_t mod_mask, uint32_t rsrc,
                       uint32_t ry, uint32_t rres,
                       const NtruCtObserver *o) {
    size_t i;
    for (i = 0; i < N; i++) {
        int64_t lo, hi, sum;
        ct_branch(o, CT_S_BR_COMB, 1);
        ct_ev(o, CT_S_COMB_READ_Y, ry, i, NTRU_CT_READ);
        ct_ev(o, CT_S_COMB_READ_W, rsrc, i, NTRU_CT_READ);
        lo = ct_center(src[i], o);
        ct_ev(o, CT_S_COMB_READ_W, rsrc, i + N, NTRU_CT_READ);
        hi = ct_center(src[i + N], o);
        sum = (int64_t)y[i];
        ct_ev(o, CT_S_COMB_CMP, CT_R_NONE, 0, NTRU_CT_COMPARE);
        ct_ev(o, CT_S_COMB_ADD, CT_R_NONE, 0, NTRU_CT_ADD);
        sum += lo;
        ct_ev(o, CT_S_COMB_ADD, CT_R_NONE, 0, NTRU_CT_ADD);
        sum += hi;
        res[i] = (uint16_t)((uint64_t)(sum) & (uint64_t)mod_mask);
        ct_ev(o, CT_S_COMB_WRITE, rres, i, NTRU_CT_WRITE);
    }
}

static void ct_wipe_ev(uint32_t *p, size_t n, uint32_t region,
                       const NtruCtObserver *o) {
    size_t i;
    for (i = 0; i < n; i++) {
        p[i] = 0;
        ct_ev(o, CT_S_WIPE_WRITE, region, i, NTRU_CT_WRITE);
    }
}

static void ct_wipe_ev16(uint16_t *p, size_t n, uint32_t region,
                         const NtruCtObserver *o) {
    size_t i;
    for (i = 0; i < n; i++) {
        p[i] = 0;
        ct_ev(o, CT_S_WIPE_WRITE, region, i, NTRU_CT_WRITE);
    }
}

static int ct_shape_tern_ok(const NtruTernPoly *t, uint16_t N) {
    if (t->N != N)
        return 0;
    if (t->num_ones > NTRU_MAX_ONES || t->num_neg_ones > NTRU_MAX_ONES)
        return 0;
    if ((uint32_t)t->num_ones + t->num_neg_ones > N)
        return 0;
    return 1;
}

uint8_t ntru_mult_priv_ct(const NtruPrivPoly *a, const NtruIntPoly *b,
                          NtruIntPoly *c, uint16_t mod_mask,
                          const NtruCtObserver *o) {
    uint32_t q = (uint32_t)mod_mask + 1u;
    uint16_t N;
    size_t M, Lmax = 0, i;
    uint32_t bad = 0;
    uint32_t *E = NULL, *F = NULL, *W = NULL, *X = NULL;
    uint16_t *Y = NULL, *res = NULL;
    CtRec *rec = NULL;
    const NtruTernPoly *tern = NULL;

    if (a == NULL || b == NULL || c == NULL)
        return 0;
    /* public shape validation (independent of secret contents) */
    if (q < 2u || q > 8192u || (q & (q - 1u)) != 0u)
        return 0;
    N = b->N;
    if (N < 4u || N > 1499u)
        return 0;
    if ((size_t)2u * (size_t)N - 1u > ((size_t)1 << 27))
        return 0;

#if CT_HAS_PROD
    if (a->prod_flag) {
        const NtruProdPoly *p = &a->poly.prod;
        if (p->N != N)
            return 0;
        if (!ct_shape_tern_ok(&p->f1, N) || !ct_shape_tern_ok(&p->f2, N) ||
            !ct_shape_tern_ok(&p->f3, N))
            return 0;
    } else
#endif
    {
        tern = &a->poly.tern;
        if (!ct_shape_tern_ok(tern, N))
            return 0;
    }

    M = ct_pow2_ge(2u * (size_t)N - 1u);
    if (M > ((size_t)1 << 27))
        return 0;

#if CT_HAS_PROD
    if (a->prod_flag) {
        const NtruProdPoly *p = &a->poly.prod;
        size_t L1 = ct_pow2_ge((size_t)N + p->f1.num_ones + p->f1.num_neg_ones);
        size_t L2 = ct_pow2_ge((size_t)N + p->f2.num_ones + p->f2.num_neg_ones);
        size_t L3 = ct_pow2_ge((size_t)N + p->f3.num_ones + p->f3.num_neg_ones);
        ct_branch(o, CT_S_BR_PROD_PATH, 1);
        Lmax = L1 > L2 ? L1 : L2;
        if (L3 > Lmax)
            Lmax = L3;
    } else
#endif
    {
        ct_branch(o, CT_S_BR_PROD_PATH, 0);
        Lmax = ct_pow2_ge((size_t)N + tern->num_ones + tern->num_neg_ones);
    }

    /* all sizes are public; no value-dependent allocation */
    E = (uint32_t *)malloc(M * sizeof(*E));
    F = (uint32_t *)malloc(M * sizeof(*F));
    W = (uint32_t *)malloc(M * sizeof(*W));
    X = (uint32_t *)malloc(M * sizeof(*X));
    Y = (uint16_t *)malloc((size_t)N * sizeof(*Y));
    res = (uint16_t *)malloc((size_t)N * sizeof(*res));
    rec = (CtRec *)malloc(Lmax * sizeof(*rec));

    if (E == NULL || F == NULL || W == NULL || X == NULL || Y == NULL ||
        res == NULL || rec == NULL) {
        free(E); free(F); free(W); free(X); free(Y); free(res); free(rec);
        return 0;   /* input and output untouched */
    }

    /* dense input normalisation: two's-complement bit pattern mod q */
    for (i = 0; i < N; i++) {
        uint16_t raw;
        ct_ev(o, CT_S_IN_READ, CT_R_IN, i, NTRU_CT_READ);
        raw = (uint16_t)b->coeffs[i];
        E[i] = (uint32_t)(raw & (uint16_t)mod_mask);
        ct_ev(o, CT_S_IN_WRITE, CT_R_E, i, NTRU_CT_WRITE);
    }
    for (i = N; i < M; i++) {
        E[i] = 0;
        ct_ev(o, CT_S_ZERO_WRITE, CT_R_E, i, NTRU_CT_WRITE);
    }
    ct_ntt(E, M, 0, CT_R_E, o);

#if CT_HAS_PROD
    if (a->prod_flag) {
        const NtruProdPoly *p = &a->poly.prod;
        /* stage 1: x = e * f1 mod q */
        bad |= ct_expand(p->f1.ones, p->f1.num_ones,
                         p->f1.neg_ones, p->f1.num_neg_ones,
                         N, rec, ct_pow2_ge((size_t)N + p->f1.num_ones + p->f1.num_neg_ones),
                         F, M, o);
        ct_ntt(F, M, 0, CT_R_F, o);
        ct_pointwise(W, E, F, M, CT_R_E, CT_R_F, CT_R_W, o);
        ct_ntt(W, M, 1, CT_R_W, o);
        ct_extract_fold(W, Y, N, mod_mask, CT_R_W, CT_R_Y, o);

        /* pad x for stage 2 */
        for (i = 0; i < N; i++) {
            ct_ev(o, CT_S_PAD_READ, CT_R_Y, i, NTRU_CT_READ);
            X[i] = (uint32_t)Y[i];
            ct_ev(o, CT_S_PAD_WRITE, CT_R_X, i, NTRU_CT_WRITE);
            ct_branch(o, CT_S_BR_PAD, 1);
        }
        for (i = N; i < M; i++) {
            X[i] = 0;
            ct_ev(o, CT_S_ZERO_WRITE, CT_R_X, i, NTRU_CT_WRITE);
            ct_branch(o, CT_S_BR_PAD, 1);
        }
        ct_ntt(X, M, 0, CT_R_X, o);

        /* stage 2: y = x * f2 mod q */
        bad |= ct_expand(p->f2.ones, p->f2.num_ones,
                         p->f2.neg_ones, p->f2.num_neg_ones,
                         N, rec, ct_pow2_ge((size_t)N + p->f2.num_ones + p->f2.num_neg_ones),
                         F, M, o);
        ct_ntt(F, M, 0, CT_R_F, o);
        ct_pointwise(W, F, X, M, CT_R_F, CT_R_X, CT_R_W, o);
        ct_ntt(W, M, 1, CT_R_W, o);
        ct_extract_fold(W, res, N, mod_mask, CT_R_W, CT_R_RES, o);

        /* stage 3: res += e * f3 mod q */
        bad |= ct_expand(p->f3.ones, p->f3.num_ones,
                         p->f3.neg_ones, p->f3.num_neg_ones,
                         N, rec, ct_pow2_ge((size_t)N + p->f3.num_ones + p->f3.num_neg_ones),
                         F, M, o);
        ct_ntt(F, M, 0, CT_R_F, o);
        ct_pointwise(W, E, F, M, CT_R_E, CT_R_F, CT_R_W, o);
        ct_ntt(W, M, 1, CT_R_W, o);
        ct_combine(W, res, res, N, mod_mask, CT_R_W, CT_R_RES, CT_R_RES, o);
    } else
#endif
    {
        /* ternary: c = e * t mod q */
        bad |= ct_expand(tern->ones, tern->num_ones,
                         tern->neg_ones, tern->num_neg_ones,
                         N, rec, Lmax, F, M, o);
        ct_ntt(F, M, 0, CT_R_F, o);
        ct_pointwise(W, E, F, M, CT_R_E, CT_R_F, CT_R_W, o);
        ct_ntt(W, M, 1, CT_R_W, o);
        ct_extract_fold(W, res, N, mod_mask, CT_R_W, CT_R_RES, o);
    }

    /* fixed cleanup of every secret-dependent workspace (the result is
       still needed for the commit below, so it is wiped after the copy) */
    for (i = 0; i < Lmax; i++) {
        rec[i].key = 0;
        rec[i].val = 0;
        ct_ev(o, CT_S_WIPE_WRITE, CT_R_SORT, i, NTRU_CT_WRITE);
    }
    ct_wipe_ev16(Y, N, CT_R_Y, o);

    /* final commit: the only secret-derived decision, and it is exactly
       the public return classification.  All these events live in
       region CT_R_OUT and are excluded from cross-secret trace
       comparison (API.md); everything above is already done. */
    if (bad == 0u) {
        ct_ev(o, CT_S_COMMIT_BRANCH, CT_R_OUT, 1, NTRU_CT_BRANCH);
        for (i = 0; i < N; i++) {
            c->coeffs[i] = (int16_t)res[i];
            ct_ev(o, CT_S_OUT_WRITE, CT_R_OUT, i, NTRU_CT_WRITE);
        }
        c->N = N;
        ct_ev(o, CT_S_OUT_N, CT_R_OUT, N, NTRU_CT_WRITE);
    } else {
        ct_ev(o, CT_S_COMMIT_BRANCH, CT_R_OUT, 0, NTRU_CT_BRANCH);
    }
    ct_wipe_ev16(res, N, CT_R_RES, o);

    /* wipe dense workspaces regardless of the outcome */
    ct_wipe_ev(E, M, CT_R_E, o);
    ct_wipe_ev(F, M, CT_R_F, o);
    ct_wipe_ev(W, M, CT_R_W, o);
    ct_wipe_ev(X, M, CT_R_X, o);

    free(E); free(F); free(W); free(X); free(Y); free(res); free(rec);
    return bad == 0u ? 1u : 0u;
}

uint8_t ntru_decrypt_poly_ct(const NtruIntPoly *e, const NtruEncPrivKey *priv,
                             uint16_t q, NtruIntPoly *d,
                             const NtruCtObserver *o) {
    NtruIntPoly eorig;
    uint16_t N, i;

    if (e == NULL || priv == NULL || d == NULL)
        return 0;
    if (q < 2u || q > 8192u || (q & (q - 1u)) != 0u)
        return 0;
    N = e->N;
    if (N < 4u || N > 1499u)
        return 0;

    /* copy the caller's input first so e == d is supported and the
       multiplication stage never modifies its input */
    eorig.N = N;
    for (i = 0; i < N; i++)
        eorig.coeffs[i] = e->coeffs[i];

    if (!ntru_mult_priv_ct(&priv->t, &eorig, d, (uint16_t)(q - 1u), o))
        return 0;

    /* pre-existing tail: 3*t*e + e, centre, mod 3 (not claimed CT) */
    ntru_mult_fac(d, 3);
    ntru_add(d, &eorig);
    ntru_mod_center(d, q);
    ntru_mod3(d);

    return 1;
}

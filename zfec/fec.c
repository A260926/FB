/**
 * zfec -- fast forward error correction library with Python interface
 */

#include "fec.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>

#if defined(_WIN32)
#include <windows.h>
#else
#include <pthread.h>
#endif

#if defined(__ARM_NEON)
#include <arm_neon.h>
#define ZFEC_HAVE_NEON 1
#endif

#if defined(__SSSE3__)
#include <tmmintrin.h>
#define ZFEC_HAVE_SSSE3 1
#endif

/*
 * Primitive polynomials - see Lin & Costello, Appendix A,
 * and  Lee & Messerschmitt, p. 453.
 */
static const char*const Pp="101110001";


/*
 * To speed up computations, we have tables for logarithm, exponent and
 * inverse of a number.  We use a table for multiplication as well (it takes
 * 64K, no big deal even on a PDA, especially because it can be
 * pre-initialized an put into a ROM!), otherwhise we use a table of
 * logarithms. In any case the macro gf_mul(x,y) takes care of
 * multiplications.
 */

static gf gf_exp[510];  /* index->poly form conversion table    */
static int gf_log[256]; /* Poly->index form conversion table    */
static gf inverse[256]; /* inverse of field elem.               */
                                /* inv[\alpha**i]=\alpha**(GF_SIZE-i-1) */

/*
 * modnn(x) computes x % GF_SIZE, where GF_SIZE is 2**GF_BITS - 1,
 * without a slow divide.
 */
static gf
modnn(int x) {
    while (x >= 255) {
        x -= 255;
        x = (x >> 8) + (x & 255);
    }
    return x;
}

#define SWAP(a,b,t) {t tmp; tmp=a; a=b; b=tmp;}

/*
 * gf_mul(x,y) multiplies two numbers.  It is much faster to use a
 * multiplication table.
 *
 * USE_GF_MULC, GF_MULC0(c) and GF_ADDMULC(x) can be used when multiplying
 * many numbers by the same constant. In this case the first call sets the
 * constant, and others perform the multiplications.  A value related to the
 * multiplication is held in a local variable declared with USE_GF_MULC . See
 * usage in _addmul1().
 */
static gf gf_mul_table[256][256];

#define gf_mul(x,y) gf_mul_table[x][y]

#define USE_GF_MULC register gf * __gf_mulc_

#define GF_MULC0(c) __gf_mulc_ = gf_mul_table[c]
#define GF_ADDMULC(dst, x) dst ^= __gf_mulc_[x]

/*
 * Nibble lookup tables for SIMD multiplication: for every field element c,
 * nib_lo[c][n] = c*n and nib_hi[c][n] = c*(n<<4) for n in 0..15.
 * Then c*x = nib_lo[c][x&0xf] ^ nib_hi[c][x>>4].  These tables are derived
 * from gf_mul_table, so every value is bit-identical to the scalar path.
 */
static gf nib_lo[256][16];
static gf nib_hi[256][16];

/*
 * Generate GF(2**m) from the irreducible polynomial p(X) in p[0]..p[m]
 * Lookup tables:
 *     index->polynomial form		gf_exp[] contains j= \alpha^i;
 *     polynomial form -> index form	gf_log[ j = \alpha^i ] = i
 * \alpha=x is the primitive element of GF(2^m)
 *
 * For efficiency, gf_exp[] has size 2*GF_SIZE, so that a simple
 * multiplication of two numbers can be resolved without calling modnn
 */
static void
_init_mul_table(void) {
  int i, j;
  for (i = 0; i < 256; i++)
      for (j = 0; j < 256; j++)
          gf_mul_table[i][j] = gf_exp[modnn (gf_log[i] + gf_log[j])];

  for (j = 0; j < 256; j++)
      gf_mul_table[0][j] = gf_mul_table[j][0] = 0;

  for (i = 0; i < 256; i++) {
      for (j = 0; j < 16; j++) {
          nib_lo[i][j] = gf_mul_table[i][j];
          nib_hi[i][j] = gf_mul_table[i][j << 4];
      }
  }
}

#define NEW_GF_MATRIX(rows, cols) \
    (gf*)malloc(rows * cols)

/*
 * initialize the data structures used for computations in GF.
 */
static void
generate_gf (void) {
    int i;
    gf mask;

    mask = 1;                     /* x ** 0 = 1 */
    gf_exp[8] = 0;          /* will be updated at the end of the 1st loop */
    /*
     * first, generate the (polynomial representation of) powers of \alpha,
     * which are stored in gf_exp[i] = \alpha ** i .
     * At the same time build gf_log[gf_exp[i]] = i .
     * The first 8 powers are simply bits shifted to the left.
     */
    for (i = 0; i < 8; i++, mask <<= 1) {
        gf_exp[i] = mask;
        gf_log[gf_exp[i]] = i;
        /*
         * If Pp[i] == 1 then \alpha ** i occurs in poly-repr
         * gf_exp[8] = \alpha ** 8
         */
        if (Pp[i] == '1')
            gf_exp[8] ^= mask;
    }
    /*
     * now gf_exp[8] = \alpha ** 8 is complete, so can also
     * compute its inverse.
     */
    gf_log[gf_exp[8]] = 8;
    /*
     * Poly-repr of \alpha ** (i+1) is given by poly-repr of
     * \alpha ** i shifted left one-bit and accounting for any
     * \alpha ** 8 term that may occur when poly-repr of
     * \alpha ** i is shifted.
     */
    mask = 1 << 7;
    for (i = 9; i < 255; i++) {
        if (gf_exp[i - 1] >= mask)
            gf_exp[i] = gf_exp[8] ^ ((gf_exp[i - 1] ^ mask) << 1);
        else
            gf_exp[i] = gf_exp[i - 1] << 1;
        gf_log[gf_exp[i]] = i;
    }
    /*
     * log(0) is not defined, so use a special value
     */
    gf_log[0] = 255;
    /* set the extended gf_exp values for fast multiply */
    for (i = 0; i < 255; i++)
        gf_exp[i + 255] = gf_exp[i];

    /*
     * again special cases. 0 has no inverse. This used to
     * be initialized to 255, but it should make no difference
     * since noone is supposed to read from here.
     */
    inverse[0] = 0;
    inverse[1] = 1;
    for (i = 2; i <= 255; i++)
        inverse[i] = gf_exp[255 - gf_log[i]];
}

/*
 * Various linear algebra operations that i use often.
 */

/*
 * addmul() computes dst[] = dst[] + c * src[]
 * This is used often, so better optimize it! Currently the loop is
 * unrolled 16 times, a good value for 486 and pentium-class machines.
 * The case c=0 is also optimized, whereas c=1 is not. These
 * calls are unfrequent in my typical apps so I did not bother.
 */
#define addmul(dst, src, c, sz)                 \
    if (c != 0) _addmul1(dst, src, c, sz)

#define UNROLL 16               /* 1, 4, 8, 16 */
static void
_addmul1(register gf*restrict dst, const register gf*restrict src, gf c, size_t sz) {
    USE_GF_MULC;

    GF_MULC0 (c);

    /* The pointer arithmetic below assumes at least UNROLL elements; handle
       short buffers with a plain loop to avoid forming an out-of-bounds
       pointer (which is undefined behavior). */
    if (sz < UNROLL) {
        for (size_t i = 0; i < sz; i++)
            GF_ADDMULC (dst[i], src[i]);
        return;
    }

    const gf* lim = &dst[sz - UNROLL + 1];

#if (UNROLL > 1)                /* unrolling by 8/16 is quite effective on the pentium */
    for (; dst < lim; dst += UNROLL, src += UNROLL) {
        GF_ADDMULC (dst[0], src[0]);
        GF_ADDMULC (dst[1], src[1]);
        GF_ADDMULC (dst[2], src[2]);
        GF_ADDMULC (dst[3], src[3]);
#if (UNROLL > 4)
        GF_ADDMULC (dst[4], src[4]);
        GF_ADDMULC (dst[5], src[5]);
        GF_ADDMULC (dst[6], src[6]);
        GF_ADDMULC (dst[7], src[7]);
#endif
#if (UNROLL > 8)
        GF_ADDMULC (dst[8], src[8]);
        GF_ADDMULC (dst[9], src[9]);
        GF_ADDMULC (dst[10], src[10]);
        GF_ADDMULC (dst[11], src[11]);
        GF_ADDMULC (dst[12], src[12]);
        GF_ADDMULC (dst[13], src[13]);
        GF_ADDMULC (dst[14], src[14]);
        GF_ADDMULC (dst[15], src[15]);
#endif
    }
#endif
    lim += UNROLL - 1;
    for (; dst < lim; dst++, src++)       /* final components */
        GF_ADDMULC (*dst, *src);
}

/*
 * computes C = AB where A is n*k, B is k*m, C is n*m
 */
static void
_matmul(gf * a, gf * b, gf * c, unsigned n, unsigned k, unsigned m) {
    unsigned row, col, i;

    for (row = 0; row < n; row++) {
        for (col = 0; col < m; col++) {
            gf *pa = &a[row * k];
            gf *pb = &b[col];
            gf acc = 0;
            for (i = 0; i < k; i++, pa++, pb += m)
                acc ^= gf_mul (*pa, *pb);
            c[row * m + col] = acc;
        }
    }
}

/*
 * _invert_mat() takes a matrix and produces its inverse
 * k is the size of the matrix.
 * (Gauss-Jordan, adapted from Numerical Recipes in C)
 * Return non-zero if singular.
 */
static void
_invert_mat(gf* src, size_t k) {
    gf c;
    size_t irow = 0;
    size_t icol = 0;
    size_t row, col, i, ix;

    unsigned* indxc = (unsigned*) malloc (k * sizeof(unsigned));
    unsigned* indxr = (unsigned*) malloc (k * sizeof(unsigned));
    unsigned* ipiv = (unsigned*) malloc (k * sizeof(unsigned));
    gf *id_row = NEW_GF_MATRIX (1, k);

    memset (id_row, '\0', k * sizeof (gf));
    /*
     * ipiv marks elements already used as pivots.
     */
    for (i = 0; i < k; i++)
        ipiv[i] = 0;

    for (col = 0; col < k; col++) {
        gf *pivot_row;
        /*
         * Zeroing column 'col', look for a non-zero element.
         * First try on the diagonal, if it fails, look elsewhere.
         */
        if (ipiv[col] != 1 && src[col * k + col] != 0) {
            irow = col;
            icol = col;
            goto found_piv;
        }
        for (row = 0; row < k; row++) {
            if (ipiv[row] != 1) {
                for (ix = 0; ix < k; ix++) {
                    if (ipiv[ix] == 0) {
                        if (src[row * k + ix] != 0) {
                            irow = row;
                            icol = ix;
                            goto found_piv;
                        }
                    } else
                        assert (ipiv[ix] <= 1);
                }
            }
        }
      found_piv:
        ++(ipiv[icol]);
        /*
         * swap rows irow and icol, so afterwards the diagonal
         * element will be correct. Rarely done, not worth
         * optimizing.
         */
        if (irow != icol)
            for (ix = 0; ix < k; ix++)
                SWAP (src[irow * k + ix], src[icol * k + ix], gf);
        indxr[col] = irow;
        indxc[col] = icol;
        pivot_row = &src[icol * k];
        c = pivot_row[icol];
        assert (c != 0);
        if (c != 1) {                       /* otherwhise this is a NOP */
            /*
             * this is done often , but optimizing is not so
             * fruitful, at least in the obvious ways (unrolling)
             */
            c = inverse[c];
            pivot_row[icol] = 1;
            for (ix = 0; ix < k; ix++)
                pivot_row[ix] = gf_mul (c, pivot_row[ix]);
        }
        /*
         * from all rows, remove multiples of the selected row
         * to zero the relevant entry (in fact, the entry is not zero
         * because we know it must be zero).
         * (Here, if we know that the pivot_row is the identity,
         * we can optimize the addmul).
         */
        id_row[icol] = 1;
        if (memcmp (pivot_row, id_row, k * sizeof (gf)) != 0) {
            gf *p = src;
            for (ix = 0; ix < k; ix++, p += k) {
                if (ix != icol) {
                    c = p[icol];
                    p[icol] = 0;
                    addmul (p, pivot_row, c, k);
                }
            }
        }
        id_row[icol] = 0;
    }                           /* done all columns */
    for (col = k; col > 0; col--)
        if (indxr[col-1] != indxc[col-1])
            for (row = 0; row < k; row++)
                SWAP (src[row * k + indxr[col-1]], src[row * k + indxc[col-1]], gf);
    free(indxc);
    free(indxr);
    free(ipiv);
    free(id_row);
}

/*
 * fast code for inverting a vandermonde matrix.
 *
 * NOTE: It assumes that the matrix is not singular and _IS_ a vandermonde
 * matrix. Only uses the second column of the matrix, containing the p_i's.
 *
 * Algorithm borrowed from "Numerical recipes in C" -- sec.2.8, but largely
 * revised for my purposes.
 * p = coefficients of the matrix (p_i)
 * q = values of the polynomial (known)
 */
void
_invert_vdm (gf* src, unsigned k) {
    unsigned i, j, row, col;
    gf *b, *c, *p;
    gf t, xx;

    if (k == 1)                   /* degenerate case, matrix must be p^0 = 1 */
        return;
    /*
     * c holds the coefficient of P(x) = Prod (x - p_i), i=0..k-1
     * b holds the coefficient for the matrix inversion
     */
    c = NEW_GF_MATRIX (1, k);
    b = NEW_GF_MATRIX (1, k);

    p = NEW_GF_MATRIX (1, k);

    for (j = 1, i = 0; i < k; i++, j += k) {
        c[i] = 0;
        p[i] = src[j];            /* p[i] */
    }
    /*
     * construct coeffs. recursively. We know c[k] = 1 (implicit)
     * and start P_0 = x - p_0, then at each stage multiply by
     * x - p_i generating P_i = x P_{i-1} - p_i P_{i-1}
     * After k steps we are done.
     */
    c[k - 1] = p[0];              /* really -p(0), but x = -x in GF(2^m) */
    for (i = 1; i < k; i++) {
        gf p_i = p[i];            /* see above comment */
        for (j = k - 1 - (i - 1); j < k - 1; j++)
            c[j] ^= gf_mul (p_i, c[j + 1]);
        c[k - 1] ^= p_i;
    }

    for (row = 0; row < k; row++) {
        /*
         * synthetic division etc.
         */
        xx = p[row];
        t = 1;
        b[k - 1] = 1;             /* this is in fact c[k] */
        for (i = k - 1; i > 0; i--) {
            b[i-1] = c[i] ^ gf_mul (xx, b[i]);
            t = gf_mul (xx, t) ^ b[i-1];
        }
        for (col = 0; col < k; col++)
            src[col * k + row] = gf_mul (inverse[t], b[col]);
    }
    free (c);
    free (b);
    free (p);
    return;
}

#if defined(_WIN32)
static INIT_ONCE fec_init_once = INIT_ONCE_STATIC_INIT;
static CRITICAL_SECTION fec_cache_lock;
static volatile LONG fec_cache_lock_ready = 0;

static BOOL CALLBACK
_fec_init_cb(PINIT_ONCE once, PVOID param, PVOID *ctx) {
    (void)once; (void)param; (void)ctx;
    generate_gf();
    _init_mul_table();
    InitializeCriticalSection(&fec_cache_lock);
    fec_cache_lock_ready = 1;
    return TRUE;
}
#else
static pthread_once_t fec_init_once = PTHREAD_ONCE_INIT;
static pthread_mutex_t fec_cache_lock = PTHREAD_MUTEX_INITIALIZER;

static void
_fec_init_cb(void) {
    generate_gf();
    _init_mul_table();
}
#endif

void
fec_init (void) {
#if defined(_WIN32)
    InitOnceExecuteOnce(&fec_init_once, _fec_init_cb, NULL, NULL);
#else
    pthread_once(&fec_init_once, _fec_init_cb);
#endif
}

/*
 * This section contains the proper FEC encoding/decoding routines.
 * The encoding matrix is computed starting with a Vandermonde matrix,
 * and then transforming it into a systematic matrix.
 */

#define FEC_MAGIC	0xFECC0DEC

/*
 * Encoding matrices depend only on (k, n), and the per-object workload here
 * creates a fresh encoder for every object.  Building the systematic matrix
 * (Vandermonde inversion plus multiplication) is O(k^3) and dominates the
 * cost for wide codes, so cache one immutable matrix per (k, n) pair and
 * share it between all encoders/decoders with the same parameters.
 */
typedef struct fec_cache_entry {
    unsigned short k, n;
    gf* enc_matrix;
} fec_cache_entry;

/* indexed by [k-1][n-1], 1 <= k <= n <= 256 */
static fec_cache_entry* fec_matrix_cache[256][256];

static gf*
_build_enc_matrix(unsigned short k, unsigned short n) {
    unsigned row, col;
    gf *p, *tmp_m;
    gf *enc_matrix;

    enc_matrix = NEW_GF_MATRIX (n, k);
    tmp_m = NEW_GF_MATRIX (n, k);
    /*
     * fill the matrix with powers of field elements, starting from 0.
     * The first row is special, cannot be computed with exp. table.
     */
    tmp_m[0] = 1;
    for (col = 1; col < k; col++)
        tmp_m[col] = 0;
    for (p = tmp_m + k, row = 0; row + 1 < n; row++, p += k)
        for (col = 0; col < k; col++)
            p[col] = gf_exp[modnn (row * col)];

    /*
     * quick code to build systematic matrix: invert the top
     * k*k vandermonde matrix, multiply right the bottom n-k rows
     * by the inverse, and construct the identity matrix at the top.
     */
    _invert_vdm (tmp_m, k);        /* much faster than _invert_mat */
    _matmul(tmp_m + k * k, tmp_m, enc_matrix + k * k, n - k, k, k);
    /*
     * the upper matrix is I so do not bother with a slow multiply
     */
    memset (enc_matrix, '\0', k * k * sizeof (gf));
    for (p = enc_matrix, col = 0; col < k; col++, p += k + 1)
        *p = 1;
    free (tmp_m);

    return enc_matrix;
}

static void
_cache_lock(void) {
#if defined(_WIN32)
    /* Spin until fec_init() has initialized the critical section. */
    while (!fec_cache_lock_ready)
        Sleep(0);
    EnterCriticalSection(&fec_cache_lock);
#else
    pthread_mutex_lock(&fec_cache_lock);
#endif
}

static void
_cache_unlock(void) {
#if defined(_WIN32)
    LeaveCriticalSection(&fec_cache_lock);
#else
    pthread_mutex_unlock(&fec_cache_lock);
#endif
}

static const fec_cache_entry*
_get_cache_entry(unsigned short k, unsigned short n) {
    fec_cache_entry* entry;

    fec_init();

    _cache_lock();
    entry = fec_matrix_cache[k - 1][n - 1];
    _cache_unlock();
    if (entry != NULL)
        return entry;

    /* Build outside the lock: only the matrix math is expensive. */
    entry = (fec_cache_entry*) malloc(sizeof(fec_cache_entry));
    entry->k = k;
    entry->n = n;
    entry->enc_matrix = _build_enc_matrix(k, n);

    _cache_lock();
    if (fec_matrix_cache[k - 1][n - 1] == NULL) {
        fec_matrix_cache[k - 1][n - 1] = entry;
    } else {
        /* Another thread won the race; discard our duplicate. */
        fec_cache_entry* other = fec_matrix_cache[k - 1][n - 1];
        _cache_unlock();
        free(entry->enc_matrix);
        free(entry);
        entry = other;
        return entry;
    }
    _cache_unlock();
    return entry;
}

void
fec_free (fec_t *p) {
    assert (p != NULL && p->magic == (((FEC_MAGIC ^ p->k) ^ p->n) ^ (unsigned long) (p->enc_matrix)));
    /* enc_matrix is owned by the shared cache entry, not by this encoder. */
    free (p);
}

fec_t *
fec_new(unsigned short k, unsigned short n) {
    fec_t *retval;
    const fec_cache_entry* entry;

    assert(k >= 1);
    assert(n >= 1);
    assert(n <= 256);
    assert(k <= n);

    entry = _get_cache_entry(k, n);

    retval = (fec_t *) malloc (sizeof (fec_t));
    retval->k = k;
    retval->n = n;
    retval->enc_matrix = entry->enc_matrix;
    retval->entry = entry;
    retval->magic = ((FEC_MAGIC ^ k) ^ n) ^ (unsigned long) (retval->enc_matrix);

    return retval;
}

/* To make sure that we stay within cache in the inner loops of fec_encode().  (It would
   probably help to also do this for fec_decode(). */
#ifndef STRIDE
#define STRIDE 8192
#endif

/* dst[] = dst[] ^ c * src[], choosing a SIMD kernel when the tail is long
   enough and the scalar table path otherwise.  Used by fec_decode() and for
   the scalar tails of fec_encode(); results are identical to _addmul1. */
static void
gf_addmul(gf*restrict dst, const gf*restrict src, gf c, size_t sz) {
    if (c == 0)
        return;
    size_t off = 0;
#if defined(ZFEC_HAVE_NEON)
    const uint8x16_t mask16 = vdupq_n_u8(0x0f);
    const uint8x16_t lo = vld1q_u8(nib_lo[c]);
    const uint8x16_t hi = vld1q_u8(nib_hi[c]);
    for (; off + 16 <= sz; off += 16) {
        uint8x16_t v = vld1q_u8(src + off);
        uint8x16_t prod = veorq_u8(vqtbl1q_u8(lo, vandq_u8(v, mask16)),
                                   vqtbl1q_u8(hi, vshrq_n_u8(v, 4)));
        vst1q_u8(dst + off, veorq_u8(vld1q_u8(dst + off), prod));
    }
#elif defined(ZFEC_HAVE_SSSE3)
    const __m128i mask16 = _mm_set1_epi8(0x0f);
    const __m128i lo = _mm_loadu_si128((const __m128i*)nib_lo[c]);
    const __m128i hi = _mm_loadu_si128((const __m128i*)nib_hi[c]);
    for (; off + 16 <= sz; off += 16) {
        __m128i v = _mm_loadu_si128((const __m128i*)(src + off));
        __m128i prod = _mm_xor_si128(_mm_shuffle_epi8(lo, _mm_and_si128(v, mask16)),
                                     _mm_shuffle_epi8(hi, _mm_and_si128(_mm_srli_epi16(v, 4), mask16)));
        _mm_storeu_si128((__m128i*)(dst + off),
                         _mm_xor_si128(_mm_loadu_si128((const __m128i*)(dst + off)), prod));
    }
#endif
    if (off < sz)
        _addmul1(dst + off, src + off, c, sz - off);
}

#if defined(ZFEC_HAVE_NEON)
/* Compute one full check block dst[0..sz) = XOR_j p[j] * src[j][base..base+sz),
   keeping the accumulators in vector registers so each output byte is
   loaded once and stored once instead of once per coefficient. */
static void
_encode_block_neon(gf*restrict dst, const gf*restrict const*restrict src, size_t base,
                   const gf*restrict p, unsigned k, size_t sz) {
    const uint8x16_t mask16 = vdupq_n_u8(0x0f);
    size_t off = 0;
    unsigned j;

    for (; off + 64 <= sz; off += 64) {
        uint8x16_t a0 = vdupq_n_u8(0), a1 = vdupq_n_u8(0);
        uint8x16_t a2 = vdupq_n_u8(0), a3 = vdupq_n_u8(0);
        for (j = 0; j < k; j++) {
            gf c = p[j];
            if (c == 0)
                continue;
            const uint8x16_t lo = vld1q_u8(nib_lo[c]);
            const uint8x16_t hi = vld1q_u8(nib_hi[c]);
            const gf* s = src[j] + base + off;
            uint8x16_t v0 = vld1q_u8(s);
            uint8x16_t v1 = vld1q_u8(s + 16);
            uint8x16_t v2 = vld1q_u8(s + 32);
            uint8x16_t v3 = vld1q_u8(s + 48);
            a0 = veorq_u8(a0, veorq_u8(vqtbl1q_u8(lo, vandq_u8(v0, mask16)),
                                       vqtbl1q_u8(hi, vshrq_n_u8(v0, 4))));
            a1 = veorq_u8(a1, veorq_u8(vqtbl1q_u8(lo, vandq_u8(v1, mask16)),
                                       vqtbl1q_u8(hi, vshrq_n_u8(v1, 4))));
            a2 = veorq_u8(a2, veorq_u8(vqtbl1q_u8(lo, vandq_u8(v2, mask16)),
                                       vqtbl1q_u8(hi, vshrq_n_u8(v2, 4))));
            a3 = veorq_u8(a3, veorq_u8(vqtbl1q_u8(lo, vandq_u8(v3, mask16)),
                                       vqtbl1q_u8(hi, vshrq_n_u8(v3, 4))));
        }
        vst1q_u8(dst + off, a0);
        vst1q_u8(dst + off + 16, a1);
        vst1q_u8(dst + off + 32, a2);
        vst1q_u8(dst + off + 48, a3);
    }
    for (; off + 16 <= sz; off += 16) {
        uint8x16_t acc = vdupq_n_u8(0);
        for (j = 0; j < k; j++) {
            gf c = p[j];
            if (c == 0)
                continue;
            uint8x16_t v = vld1q_u8(src[j] + base + off);
            acc = veorq_u8(acc, veorq_u8(vqtbl1q_u8(vld1q_u8(nib_lo[c]), vandq_u8(v, mask16)),
                                         vqtbl1q_u8(vld1q_u8(nib_hi[c]), vshrq_n_u8(v, 4))));
        }
        vst1q_u8(dst + off, acc);
    }
    if (off < sz) {
        size_t tail = sz - off;
        memset(dst + off, 0, tail);
        for (j = 0; j < k; j++)
            _addmul1(dst + off, src[j] + base + off, p[j], tail);
    }
}

/*
 * Wide fan-out path: produce a group of up to G check blocks together, so
 * each source vector is loaded once and reused across the group's outputs.
 * (The per-block kernel above reloads every source vector once per output.)
 * Wins only when there are enough outputs to amortize the extra accumulators;
 * fec_encode() selects between the two.  Same nibble math, identical bytes.
 */
#define ENC_GROUP 4
static void
_encode_group_neon(gf*restrict const*restrict dsts,
                   const gf*restrict const*restrict src, size_t base,
                   const gf*restrict const*restrict rows, unsigned g,
                   unsigned k, size_t sz) {
    const uint8x16_t mask16 = vdupq_n_u8(0x0f);
    unsigned j, gx;
    size_t off = 0;

    for (; off + 32 <= sz; off += 32) {
        uint8x16_t a0[ENC_GROUP], a1[ENC_GROUP];
        for (gx = 0; gx < g; gx++) {
            a0[gx] = vdupq_n_u8(0);
            a1[gx] = vdupq_n_u8(0);
        }
        for (j = 0; j < k; j++) {
            const gf* s = src[j] + base + off;
            uint8x16_t w0 = vld1q_u8(s);
            uint8x16_t w1 = vld1q_u8(s + 16);
            for (gx = 0; gx < g; gx++) {
                gf c = rows[gx][j];
                if (c == 0)
                    continue;
                uint8x16_t lo = vld1q_u8(nib_lo[c]);
                uint8x16_t hi = vld1q_u8(nib_hi[c]);
                a0[gx] = veorq_u8(a0[gx], veorq_u8(vqtbl1q_u8(lo, vandq_u8(w0, mask16)),
                                                    vqtbl1q_u8(hi, vshrq_n_u8(w0, 4))));
                a1[gx] = veorq_u8(a1[gx], veorq_u8(vqtbl1q_u8(lo, vandq_u8(w1, mask16)),
                                                    vqtbl1q_u8(hi, vshrq_n_u8(w1, 4))));
            }
        }
        for (gx = 0; gx < g; gx++) {
            vst1q_u8(dsts[gx] + off, a0[gx]);
            vst1q_u8(dsts[gx] + off + 16, a1[gx]);
        }
    }
    for (; off + 16 <= sz; off += 16) {
        uint8x16_t acc[ENC_GROUP];
        for (gx = 0; gx < g; gx++)
            acc[gx] = vdupq_n_u8(0);
        for (j = 0; j < k; j++) {
            uint8x16_t w = vld1q_u8(src[j] + base + off);
            for (gx = 0; gx < g; gx++) {
                gf c = rows[gx][j];
                if (c == 0)
                    continue;
                acc[gx] = veorq_u8(acc[gx], veorq_u8(
                    vqtbl1q_u8(vld1q_u8(nib_lo[c]), vandq_u8(w, mask16)),
                    vqtbl1q_u8(vld1q_u8(nib_hi[c]), vshrq_n_u8(w, 4))));
            }
        }
        for (gx = 0; gx < g; gx++)
            vst1q_u8(dsts[gx] + off, acc[gx]);
    }
    if (off < sz) {
        size_t tail = sz - off;
        for (gx = 0; gx < g; gx++) {
            memset(dsts[gx] + off, 0, tail);
            for (j = 0; j < k; j++)
                _addmul1(dsts[gx] + off, src[j] + base + off, rows[gx][j], tail);
        }
    }
}
#elif defined(ZFEC_HAVE_SSSE3)
static void
_encode_block_ssse3(gf*restrict dst, const gf*restrict const*restrict src, size_t base,
                    const gf*restrict p, unsigned k, size_t sz) {
    const __m128i mask16 = _mm_set1_epi8(0x0f);
    size_t off = 0;
    unsigned j;

    for (; off + 64 <= sz; off += 64) {
        __m128i a0 = _mm_setzero_si128(), a1 = _mm_setzero_si128();
        __m128i a2 = _mm_setzero_si128(), a3 = _mm_setzero_si128();
        for (j = 0; j < k; j++) {
            gf c = p[j];
            if (c == 0)
                continue;
            const __m128i lo = _mm_loadu_si128((const __m128i*)nib_lo[c]);
            const __m128i hi = _mm_loadu_si128((const __m128i*)nib_hi[c]);
            const gf* s = src[j] + base + off;
            __m128i v0 = _mm_loadu_si128((const __m128i*)s);
            __m128i v1 = _mm_loadu_si128((const __m128i*)(s + 16));
            __m128i v2 = _mm_loadu_si128((const __m128i*)(s + 32));
            __m128i v3 = _mm_loadu_si128((const __m128i*)(s + 48));
            a0 = _mm_xor_si128(a0, _mm_xor_si128(_mm_shuffle_epi8(lo, _mm_and_si128(v0, mask16)),
                                                  _mm_shuffle_epi8(hi, _mm_and_si128(_mm_srli_epi16(v0, 4), mask16))));
            a1 = _mm_xor_si128(a1, _mm_xor_si128(_mm_shuffle_epi8(lo, _mm_and_si128(v1, mask16)),
                                                  _mm_shuffle_epi8(hi, _mm_and_si128(_mm_srli_epi16(v1, 4), mask16))));
            a2 = _mm_xor_si128(a2, _mm_xor_si128(_mm_shuffle_epi8(lo, _mm_and_si128(v2, mask16)),
                                                  _mm_shuffle_epi8(hi, _mm_and_si128(_mm_srli_epi16(v2, 4), mask16))));
            a3 = _mm_xor_si128(a3, _mm_xor_si128(_mm_shuffle_epi8(lo, _mm_and_si128(v3, mask16)),
                                                  _mm_shuffle_epi8(hi, _mm_and_si128(_mm_srli_epi16(v3, 4), mask16))));
        }
        _mm_storeu_si128((__m128i*)(dst + off), a0);
        _mm_storeu_si128((__m128i*)(dst + off + 16), a1);
        _mm_storeu_si128((__m128i*)(dst + off + 32), a2);
        _mm_storeu_si128((__m128i*)(dst + off + 48), a3);
    }
    for (; off + 16 <= sz; off += 16) {
        __m128i acc = _mm_setzero_si128();
        for (j = 0; j < k; j++) {
            gf c = p[j];
            if (c == 0)
                continue;
            __m128i v = _mm_loadu_si128((const __m128i*)(src[j] + base + off));
            acc = _mm_xor_si128(acc, _mm_xor_si128(
                _mm_shuffle_epi8(_mm_loadu_si128((const __m128i*)nib_lo[c]), _mm_and_si128(v, mask16)),
                _mm_shuffle_epi8(_mm_loadu_si128((const __m128i*)nib_hi[c]), _mm_and_si128(_mm_srli_epi16(v, 4), mask16))));
        }
        _mm_storeu_si128((__m128i*)(dst + off), acc);
    }
    if (off < sz) {
        size_t tail = sz - off;
        memset(dst + off, 0, tail);
        for (j = 0; j < k; j++)
            _addmul1(dst + off, src[j] + base + off, p[j], tail);
    }
}

#define ENC_GROUP 4
static void
_encode_group_ssse3(gf*restrict const*restrict dsts,
                    const gf*restrict const*restrict src, size_t base,
                    const gf*restrict const*restrict rows, unsigned g,
                    unsigned k, size_t sz) {
    const __m128i mask16 = _mm_set1_epi8(0x0f);
    unsigned j, gx;
    size_t off = 0;

    for (; off + 32 <= sz; off += 32) {
        __m128i a0[ENC_GROUP], a1[ENC_GROUP];
        for (gx = 0; gx < g; gx++) { a0[gx] = _mm_setzero_si128(); a1[gx] = _mm_setzero_si128(); }
        for (j = 0; j < k; j++) {
            const gf* s = src[j] + base + off;
            __m128i w0 = _mm_loadu_si128((const __m128i*)s);
            __m128i w1 = _mm_loadu_si128((const __m128i*)(s + 16));
            for (gx = 0; gx < g; gx++) {
                gf c = rows[gx][j];
                if (c == 0)
                    continue;
                const __m128i lo = _mm_loadu_si128((const __m128i*)nib_lo[c]);
                const __m128i hi = _mm_loadu_si128((const __m128i*)nib_hi[c]);
                a0[gx] = _mm_xor_si128(a0[gx], _mm_xor_si128(
                    _mm_shuffle_epi8(lo, _mm_and_si128(w0, mask16)),
                    _mm_shuffle_epi8(hi, _mm_and_si128(_mm_srli_epi16(w0, 4), mask16))));
                a1[gx] = _mm_xor_si128(a1[gx], _mm_xor_si128(
                    _mm_shuffle_epi8(lo, _mm_and_si128(w1, mask16)),
                    _mm_shuffle_epi8(hi, _mm_and_si128(_mm_srli_epi16(w1, 4), mask16))));
            }
        }
        for (gx = 0; gx < g; gx++) {
            _mm_storeu_si128((__m128i*)(dsts[gx] + off), a0[gx]);
            _mm_storeu_si128((__m128i*)(dsts[gx] + off + 16), a1[gx]);
        }
    }
    for (; off + 16 <= sz; off += 16) {
        __m128i acc[ENC_GROUP];
        for (gx = 0; gx < g; gx++) acc[gx] = _mm_setzero_si128();
        for (j = 0; j < k; j++) {
            __m128i w = _mm_loadu_si128((const __m128i*)(src[j] + base + off));
            for (gx = 0; gx < g; gx++) {
                gf c = rows[gx][j];
                if (c == 0)
                    continue;
                acc[gx] = _mm_xor_si128(acc[gx], _mm_xor_si128(
                    _mm_shuffle_epi8(_mm_loadu_si128((const __m128i*)nib_lo[c]), _mm_and_si128(w, mask16)),
                    _mm_shuffle_epi8(_mm_loadu_si128((const __m128i*)nib_hi[c]),
                                    _mm_and_si128(_mm_srli_epi16(w, 4), mask16))));
            }
        }
        for (gx = 0; gx < g; gx++)
            _mm_storeu_si128((__m128i*)(dsts[gx] + off), acc[gx]);
    }
    if (off < sz) {
        size_t tail = sz - off;
        for (gx = 0; gx < g; gx++) {
            memset(dsts[gx] + off, 0, tail);
            for (j = 0; j < k; j++)
                _addmul1(dsts[gx] + off, src[j] + base + off, rows[gx][j], tail);
        }
    }
}
#endif

void
fec_encode(const fec_t* code, const gf*restrict const*restrict const src, gf*restrict const*restrict const fecs, const unsigned*restrict const block_nums, size_t num_block_nums, size_t sz) {
    unsigned char i;
    size_t base;
    unsigned fecnum;
    const gf* p;

#if defined(ZFEC_HAVE_NEON) || defined(ZFEC_HAVE_SSSE3)
    /* The grouped kernel amortizes source loads across several outputs, but
       only pays off once there are enough outputs and source blocks; narrow
       codes stay on the single-output kernel. */
    int use_group = (num_block_nums >= ENC_GROUP && code->k >= 16);
    const gf** group_rows = NULL;
    gf** group_dsts = NULL;
    if (use_group) {
        group_rows = (const gf**)alloca(num_block_nums * sizeof(const gf*));
        group_dsts = (gf**)alloca(num_block_nums * sizeof(gf*));
        for (i = 0; i < num_block_nums; i++) {
            assert (block_nums[i] >= code->k);
            group_rows[i] = &(code->enc_matrix[block_nums[i] * code->k]);
            group_dsts[i] = fecs[i];
        }
    }
#endif

    for (base = 0; base < sz; base += STRIDE) {
        size_t stride = ((sz-base) < STRIDE)?(sz-base):STRIDE;
#if defined(ZFEC_HAVE_NEON) || defined(ZFEC_HAVE_SSSE3)
        if (use_group) {
            size_t gi = 0;
            for (; gi + ENC_GROUP <= num_block_nums; gi += ENC_GROUP) {
#if defined(ZFEC_HAVE_NEON)
                _encode_group_neon(&group_dsts[gi], src, base, &group_rows[gi],
                                   ENC_GROUP, code->k, stride);
#else
                _encode_group_ssse3(&group_dsts[gi], src, base, &group_rows[gi],
                                    ENC_GROUP, code->k, stride);
#endif
            }
            for (; gi < num_block_nums; gi++) {
#if defined(ZFEC_HAVE_NEON)
                _encode_block_neon(group_dsts[gi] + base, src, base, group_rows[gi], code->k, stride);
#else
                _encode_block_ssse3(group_dsts[gi] + base, src, base, group_rows[gi], code->k, stride);
#endif
            }
            continue;
        }
#endif
        for (i=0; i<num_block_nums; i++) {
            fecnum=block_nums[i];
            assert (fecnum >= code->k);
            p = &(code->enc_matrix[fecnum * code->k]);
#if defined(ZFEC_HAVE_NEON)
            _encode_block_neon(fecs[i]+base, src, base, p, code->k, stride);
#elif defined(ZFEC_HAVE_SSSE3)
            _encode_block_ssse3(fecs[i]+base, src, base, p, code->k, stride);
#else
            memset(fecs[i]+base, 0, stride);
            for (unsigned j = 0; j < code->k; j++)
                addmul(fecs[i]+base, src[j]+base, p[j], stride);
#endif
        }
    }
}

/**
 * Build decode matrix into some memory space.
 *
 * @param matrix a space allocated for a k by k matrix
 */
void
build_decode_matrix_into_space(const fec_t*restrict const code, const unsigned*const restrict index, const unsigned k, gf*restrict const matrix) {
    unsigned short i;
    gf* p;
    for (i=0, p=matrix; i < k; i++, p += k) {
        if (index[i] < k) {
            memset(p, 0, k);
            p[i] = 1;
        } else {
            memcpy(p, &(code->enc_matrix[index[i] * k]), k);
        }
    }
    _invert_mat (matrix, k);
}

void
fec_decode(const fec_t* code, const gf*restrict const*restrict const inpkts, gf*restrict const*restrict const outpkts, const unsigned*restrict const index, size_t sz) {
    gf* m_dec = (gf*)alloca(code->k * code->k);

    /* char is large enough for outix - it counts the number of primary blocks
       we are decoding for return.  the most primary blocks we might have to
       decode is for k == 128, m == 256.  in this case we might be given 128
       secondary blocks and have to decode 128 primary blocks.  if k decreases
       then the number of total blocks we might have to return decreases.  if
       k increases then the number of secondary blocks that exist decreases so
       we will be passed some primary blocks and the number of primary blocks
       we have to decode decreases. */
    unsigned char outix=0;

    /* row and col are compared directly to k, which could be 256, so make
       them large enough to represent 256.
     */
    unsigned short row=0;
    unsigned short col=0;
    build_decode_matrix_into_space(code, index, code->k, m_dec);

    for (row=0; row<code->k; row++) {
        assert ((index[row] >= code->k) || (index[row] == row)); /* If the block whose number is i is present, then it is required to be in the i'th element. */
        if (index[row] >= code->k) {
            memset(outpkts[outix], 0, sz);
            for (col=0; col < code->k; col++)
                gf_addmul(outpkts[outix], inpkts[col], m_dec[row * code->k + col], sz);
            outix++;
        }
    }
}


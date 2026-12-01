#include "tommath_private.h"
#ifdef MP_SQRTMOD_CT_C
/* LibTomMath, multiple-precision integer library -- Tom St Denis */
/* SPDX-License-Identifier: Unlicense */

/* Constant-time Tonelli-Shanks modular square root.
 *
 * This file is a *source-level* side-channel hardened implementation. It
 * removes control flow, loop bounds and memory indices that depend on the
 * secret input value. It does NOT promise that every compiler or CPU will
 * turn the generated code into constant-time machine code.
 *
 * ---------------------------------------------------------------------------
 * Public / secret split
 * ---------------------------------------------------------------------------
 * Public (fixed for the lifetime of a context, and allowed to use the
 * ordinary variable-time LibTomMath entry points during mp_sqrtmod_ct_create):
 *   p, z, width, p-1 = Q * 2^S, Q, (Q+1)/2, rho = -p^-1 mod 2^MP_DIGIT_BIT,
 *   R = 2^(MP_DIGIT_BIT*nlimbs) mod p, R^2 mod p, C = z^Q mod p.
 *
 * Secret (mp_sqrtmod_ct_run):
 *   the input byte string, the reduced value n, every derived limb array,
 *   every comparison result, the selected Tonelli-Shanks order i and the
 *   current order M.
 *
 * All loops in mp_sqrtmod_ct_run execute for a number of iterations that is
 * derived exclusively from the public context values above (width, nlimbs,
 * S, bit lengths of the public exponents). Every conditional update is done
 * by masked selection over whole limb arrays; there is no secret-indexed
 * memory access, no secret-controlled shift count and no secret-controlled
 * early exit. The final square verification and the choice of the smaller
 * root are also computed with masks, so successful, zero, and non-residue
 * inputs all walk the same public schedule.
 *
 * mp_sqrtmod_ct_run performs no heap allocation and calls none of the
 * variable-time legacy arithmetic entry points.
 *
 * ---------------------------------------------------------------------------
 * LTM_CT_AUDIT event hook
 * ---------------------------------------------------------------------------
 * When the library is compiled with -DLTM_CT_AUDIT the implementation calls
 * the caller supplied function
 *
 *    void mp_sqrtmod_ct_event(unsigned op, size_t slot, size_t index);
 *
 * at the real positions where fixed-width limb arithmetic happens and where
 * the reserved arrays are read or written. The hook never receives a value
 * and never receives a raw address: only an operation code, a symbolic
 * workspace-array identifier (slot) and a limb/byte index. The sequence is a
 * function of the public context only, so different secret inputs for one
 * context produce identical event sequences. There is no summary counter and
 * no "number of top level modular multiplications" shortcut: events are
 * emitted from the inner limb loops, from the input reduction bit loop, from
 * the Tonelli-Shanks order scan and from the workspace wipe.
 *
 * op values:
 *   1  MP_SQRTMOD_CT_EV_LIMB_MUL    fixed-width limb multiply-add
 *   2  MP_SQRTMOD_CT_EV_LIMB_SQR    the same with a==b (squaring)
 *   3  MP_SQRTMOD_CT_EV_LIMB_MONT   Montgomery reduction limb step
 *   4  MP_SQRTMOD_CT_EV_LIMB_LOAD   read a limb of a workspace array
 *   5  MP_SQRTMOD_CT_EV_LIMB_STORE  write a limb of a workspace array
 *   6  MP_SQRTMOD_CT_EV_LIMB_SELECT constant-time masked limb select
 *   7  MP_SQRTMOD_CT_EV_LIMB_CMP    constant-time limb compare/borrow
 *   8  MP_SQRTMOD_CT_EV_BIT_STEP    one public exponent/search/reduction step
 *   9  MP_SQRTMOD_CT_EV_BYTE_IO     one input/output byte access
 *  10  MP_SQRTMOD_CT_EV_LIMB_WIPE   one limb of the end-of-run/destroy wipe
 *
 * For op 1/2/3 the slot is the logical destination workspace and the index is
 * the ordinal of the limb multiply (i*nlimbs + j). For op 4..7 and 10 the slot
 * is the array being touched and the index is the limb index. For op 8 the
 * slot identifies the state array being driven and the index is the public
 * bit/round number. For op 9 the slot is the input or output byte buffer and
 * the index is the byte offset.
 *
 * slot values:
 *   0  P           public modulus limbs              (nlimbs)
 *   1  R2          public R^2 mod p                  (nlimbs)
 *   2  ONE_MONT    public R mod p (Montgomery one)   (nlimbs)
 *   3  LIT_ONE     public plain one                  (nlimbs)
 *   4  C_PLAIN     public z^Q mod p                  (nlimbs)
 *   5  Q           public exponent limbs             (nlimbs)
 *   6  Q1          public (Q+1)/2 exponent limbs     (nlimbs)
 *   7  N           secret reduced input              (nlimbs)
 *   8  T           secret Tonelli-Shanks state       (nlimbs)
 *   9  C           secret Tonelli-Shanks state       (nlimbs)
 *  10  R           secret Tonelli-Shanks state       (nlimbs)
 *  11  A           secret exponentiation accumulator (nlimbs)
 *  12  N_MONT      secret input in Montgomery form   (nlimbs)
 *  13  CUR         secret powering scratch           (nlimbs)
 *  14  ACC         secret reduction/compare temp     (nlimbs+1)
 *  15  MT          secret Montgomery product temp    (2*nlimbs+2)
 *  16  S1          secret update/selection scratch   (nlimbs)
 *  17  S2          secret update/selection scratch   (nlimbs)
 *  18  S3          secret update/selection scratch   (nlimbs)
 *  19  S4          secret update/selection scratch   (nlimbs)
 *  20  IN          input byte buffer                 (width)
 *  21  OUT         output byte buffer                (width)
 *
 * Audit scope: this file, mp_sqrtmod_ct_create/run/destroy, the fixed-width
 * limb primitives above, and the wipes. The audit does not inspect the
 * compiler output, instruction timing, cache behaviour or the legacy
 * variable-time functions that create() is allowed to use on public data.
 */

#ifdef LTM_CT_AUDIT
extern void mp_sqrtmod_ct_event(unsigned op, size_t slot, size_t index);
#  define CT_EV(op, slot, index) \
      mp_sqrtmod_ct_event((unsigned)(op), (size_t)(slot), (size_t)(index))
#else
#  define CT_EV(op, slot, index) \
      do { (void)(op); (void)(slot); (void)(index); } while (0)
#endif

#define MP_SQRTMOD_CT_EV_LIMB_MUL    1u
#define MP_SQRTMOD_CT_EV_LIMB_SQR    2u
#define MP_SQRTMOD_CT_EV_LIMB_MONT   3u
#define MP_SQRTMOD_CT_EV_LIMB_LOAD   4u
#define MP_SQRTMOD_CT_EV_LIMB_STORE  5u
#define MP_SQRTMOD_CT_EV_LIMB_SELECT 6u
#define MP_SQRTMOD_CT_EV_LIMB_CMP    7u
#define MP_SQRTMOD_CT_EV_BIT_STEP    8u
#define MP_SQRTMOD_CT_EV_BYTE_IO     9u
#define MP_SQRTMOD_CT_EV_LIMB_WIPE  10u

#define MP_SQRTMOD_CT_SLOT_P          0u
#define MP_SQRTMOD_CT_SLOT_R2         1u
#define MP_SQRTMOD_CT_SLOT_ONE_MONT   2u
#define MP_SQRTMOD_CT_SLOT_LIT_ONE    3u
#define MP_SQRTMOD_CT_SLOT_C_PLAIN    4u
#define MP_SQRTMOD_CT_SLOT_Q          5u
#define MP_SQRTMOD_CT_SLOT_Q1         6u
#define MP_SQRTMOD_CT_SLOT_N          7u
#define MP_SQRTMOD_CT_SLOT_T          8u
#define MP_SQRTMOD_CT_SLOT_C          9u
#define MP_SQRTMOD_CT_SLOT_R         10u
#define MP_SQRTMOD_CT_SLOT_A         11u
#define MP_SQRTMOD_CT_SLOT_N_MONT    12u
#define MP_SQRTMOD_CT_SLOT_CUR       13u
#define MP_SQRTMOD_CT_SLOT_ACC       14u
#define MP_SQRTMOD_CT_SLOT_MT        15u
#define MP_SQRTMOD_CT_SLOT_S1        16u
#define MP_SQRTMOD_CT_SLOT_S2        17u
#define MP_SQRTMOD_CT_SLOT_S3        18u
#define MP_SQRTMOD_CT_SLOT_S4        19u
#define MP_SQRTMOD_CT_SLOT_IN        20u
#define MP_SQRTMOD_CT_SLOT_OUT       21u

struct mp_sqrtmod_ct_ctx {
   size_t width;         /* bytes, 1..512 */
   size_t nlimbs;        /* limbs needed for p (and for all residues) */
   size_t s;             /* p-1 = Q * 2^S */
   size_t q_bits;        /* bit length of Q */
   size_t q1_bits;       /* bit length of (Q+1)/2 */
   mp_digit rho;         /* -p^-1 mod 2^MP_DIGIT_BIT */

   /* public, fixed at create time */
   mp_digit *p;
   mp_digit *r2;
   mp_digit *one_mont;
   mp_digit *lit_one;
   mp_digit *c_plain;
   mp_digit *q;
   mp_digit *q1;

   /* secret scratch, allocated once and wiped after every run */
   mp_digit *w_n;
   mp_digit *w_t;
   mp_digit *w_c;
   mp_digit *w_r;
   mp_digit *w_a;
   mp_digit *w_n_mont;
   mp_digit *w_cur;
   mp_digit *w_s1;
   mp_digit *w_s2;
   mp_digit *w_s3;
   mp_digit *w_s4;
   mp_digit *w_acc;      /* nlimbs + 1 */
   mp_digit *w_mt;       /* 2*nlimbs + 2 */
};

static void ct_zero_limbs(mp_digit *d, size_t n)
{
   size_t k;
   if (d == NULL) {
      return;
   }
   for (k = 0u; k < n; ++k) {
      d[k] = (mp_digit)0;
   }
}

static void ct_copy_limbs(mp_digit *dst, const mp_digit *src, size_t n,
                          unsigned slot_src, unsigned slot_dst)
{
   size_t k;
   for (k = 0u; k < n; ++k) {
      CT_EV(MP_SQRTMOD_CT_EV_LIMB_LOAD, slot_src, k);
      dst[k] = src[k];
      CT_EV(MP_SQRTMOD_CT_EV_LIMB_STORE, slot_dst, k);
   }
}

static void ct_select_limbs(mp_digit *dst, const mp_digit *a, const mp_digit *b,
                            mp_digit mask, size_t n, unsigned slot_dst)
{
   size_t k;
   for (k = 0u; k < n; ++k) {
      dst[k] = (mp_digit)((a[k] & mask) | (b[k] & (mp_digit)(~mask)));
      CT_EV(MP_SQRTMOD_CT_EV_LIMB_SELECT, slot_dst, k);
   }
}

/* 1 if the two fixed-width values are equal, 0 otherwise. */
static size_t ct_eq_limbs(const mp_digit *a, const mp_digit *b, size_t n,
                          unsigned slot_a, unsigned slot_b)
{
   mp_digit diff = (mp_digit)0;
   mp_digit nz;
   size_t k;
   for (k = 0u; k < n; ++k) {
      CT_EV(MP_SQRTMOD_CT_EV_LIMB_CMP, slot_a, k);
      CT_EV(MP_SQRTMOD_CT_EV_LIMB_CMP, slot_b, k);
      diff = (mp_digit)(diff | (mp_digit)(a[k] ^ b[k]));
   }
   nz = (mp_digit)(((diff | (mp_digit)((mp_digit)0 - diff)) >>
                    (MP_DIGIT_BIT - 1)) & (mp_digit)1u);
   return (size_t)(nz ^ (mp_digit)1u);
}

static size_t ct_eq_size(size_t a, size_t b)
{
   size_t diff = a ^ b;
   size_t nz = (diff | ((size_t)0 - diff)) >> (sizeof(size_t) * (size_t)CHAR_BIT - 1u);
   return nz ^ (size_t)1u;
}

static mp_digit ct_mask_of(size_t bit)
{
   return (mp_digit)((mp_digit)0 - (mp_digit)(bit & (size_t)1u));
}

static size_t ct_select_size(size_t bit, size_t a, size_t b)
{
   size_t mask = (size_t)0 - (bit & (size_t)1u);
   return (a & mask) | (b & ~mask);
}

/* Branchless a < b for size_t. */
static size_t ct_lt_size(size_t a, size_t b)
{
   size_t d = a - b;
   return ((~a & b) | (~(a ^ b) & d)) >>
          (sizeof(size_t) * (size_t)CHAR_BIT - 1u);
}

/* Montgomery multiplication: dst = a*b*R^-1 mod p, with 0 <= a,b < p.
 * Uses fixed nlimbs-length inner loops; the conditional final subtraction is
 * done with a mask. Inputs and output are all in [0,p). */
static void ct_mont_mul(mp_sqrtmod_ct_ctx *ctx, mp_digit *dst,
                        const mp_digit *a, const mp_digit *b,
                        unsigned slot_dst, unsigned slot_a, unsigned slot_b,
                        int square)
{
   const size_t L = ctx->nlimbs;
   const size_t T = 2u * L + 2u;
   mp_digit *t = ctx->w_mt;
   size_t i, j, k;
   mp_word uv, cy;
   mp_digit m, borrow, bout, take, mask;

   for (k = 0u; k < T; ++k) {
      t[k] = (mp_digit)0;
   }

   /* product t = a * b (2L limbs) */
   for (i = 0u; i < L; ++i) {
      cy = (mp_word)0;
      for (j = 0u; j < L; ++j) {
         if (square != 0) {
            CT_EV(MP_SQRTMOD_CT_EV_LIMB_SQR, slot_dst, i * L + j);
         } else {
            CT_EV(MP_SQRTMOD_CT_EV_LIMB_MUL, slot_dst, i * L + j);
         }
         CT_EV(MP_SQRTMOD_CT_EV_LIMB_LOAD, slot_a, i);
         CT_EV(MP_SQRTMOD_CT_EV_LIMB_LOAD, slot_b, j);
         uv = (mp_word)t[i + j] + (mp_word)a[i] * (mp_word)b[j] + cy;
         t[i + j] = (mp_digit)(uv & (mp_word)MP_MASK);
         CT_EV(MP_SQRTMOD_CT_EV_LIMB_STORE, MP_SQRTMOD_CT_SLOT_MT, i + j);
         cy = uv >> (mp_word)MP_DIGIT_BIT;
      }
      t[i + L] = (mp_digit)cy;
      CT_EV(MP_SQRTMOD_CT_EV_LIMB_STORE, MP_SQRTMOD_CT_SLOT_MT, i + L);
   }

   /* Montgomery reduction, L fixed steps */
   for (i = 0u; i < L; ++i) {
      m = (mp_digit)(((mp_word)t[i] * (mp_word)ctx->rho) & (mp_word)MP_MASK);
      cy = (mp_word)0;
      for (j = 0u; j < L; ++j) {
         CT_EV(MP_SQRTMOD_CT_EV_LIMB_MONT, MP_SQRTMOD_CT_SLOT_MT, i * L + j);
         CT_EV(MP_SQRTMOD_CT_EV_LIMB_LOAD, MP_SQRTMOD_CT_SLOT_MT, i + j);
         CT_EV(MP_SQRTMOD_CT_EV_LIMB_LOAD, MP_SQRTMOD_CT_SLOT_P, j);
         uv = (mp_word)t[i + j] + (mp_word)m * (mp_word)ctx->p[j] + cy;
         t[i + j] = (mp_digit)(uv & (mp_word)MP_MASK);
         CT_EV(MP_SQRTMOD_CT_EV_LIMB_STORE, MP_SQRTMOD_CT_SLOT_MT, i + j);
         cy = uv >> (mp_word)MP_DIGIT_BIT;
      }
      for (k = i + L; k < T; ++k) {
         uv = (mp_word)t[k] + cy;
         t[k] = (mp_digit)(uv & (mp_word)MP_MASK);
         CT_EV(MP_SQRTMOD_CT_EV_LIMB_STORE, MP_SQRTMOD_CT_SLOT_MT, k);
         cy = uv >> (mp_word)MP_DIGIT_BIT;
      }
   }

   /* result is t[L .. 2L]; subtract p once if it is >= p (masked) */
   borrow = (mp_digit)0;
   for (k = 0u; k < L; ++k) {
      uv = (mp_word)t[L + k] - (mp_word)ctx->p[k] - (mp_word)borrow;
      ctx->w_acc[k] = (mp_digit)(uv & (mp_word)MP_MASK);
      borrow = (mp_digit)((uv >> (mp_word)MP_DIGIT_BIT) & (mp_word)1u);
      CT_EV(MP_SQRTMOD_CT_EV_LIMB_CMP, slot_dst, k);
   }
   /* propagate the borrow through the remaining high limbs */
   for (k = 2u * L; k < T; ++k) {
      uv = (mp_word)t[k] - (mp_word)borrow;
      borrow = (mp_digit)((uv >> (mp_word)MP_DIGIT_BIT) & (mp_word)1u);
      CT_EV(MP_SQRTMOD_CT_EV_LIMB_CMP, MP_SQRTMOD_CT_SLOT_MT, k);
   }
   bout = borrow;
   take = (mp_digit)(bout ^ (mp_digit)1u);
   mask = (mp_digit)((mp_digit)0 - take);
   for (k = 0u; k < L; ++k) {
      dst[k] = (mp_digit)((t[L + k] & (mp_digit)(~mask)) |
                          (ctx->w_acc[k] & mask));
      CT_EV(MP_SQRTMOD_CT_EV_LIMB_SELECT, slot_dst, k);
      CT_EV(MP_SQRTMOD_CT_EV_LIMB_STORE, slot_dst, k);
   }
}

/* dst = base^exp mod p, exponent is public. */
static void ct_pow(mp_sqrtmod_ct_ctx *ctx, mp_digit *dst, const mp_digit *base,
                   unsigned slot_base, const mp_digit *exp, size_t exp_bits,
                   unsigned slot_dst)
{
   mp_digit *acc = ctx->w_a;
   size_t bit, limb, shift;
   unsigned ebit;

   ct_copy_limbs(acc, ctx->one_mont, ctx->nlimbs,
                 MP_SQRTMOD_CT_SLOT_ONE_MONT, MP_SQRTMOD_CT_SLOT_A);

   for (bit = exp_bits; bit-- > 0u;) {
      ct_mont_mul(ctx, acc, acc, acc, MP_SQRTMOD_CT_SLOT_A,
                  MP_SQRTMOD_CT_SLOT_A, MP_SQRTMOD_CT_SLOT_A, 1);
      limb = bit / (size_t)MP_DIGIT_BIT;
      shift = bit % (size_t)MP_DIGIT_BIT;
      ebit = (unsigned)((exp[limb] >> shift) & (mp_digit)1u);
      if (ebit != 0u) {
         ct_mont_mul(ctx, acc, acc, base, MP_SQRTMOD_CT_SLOT_A,
                     MP_SQRTMOD_CT_SLOT_A, slot_base, 0);
      }
      CT_EV(MP_SQRTMOD_CT_EV_BIT_STEP, slot_dst, bit);
   }
   ct_copy_limbs(dst, acc, ctx->nlimbs, MP_SQRTMOD_CT_SLOT_A, slot_dst);
}

/* Reduce the big-endian input into [0,p) using a fixed bit-by-bit schedule. */
static void ct_reduce_input(mp_sqrtmod_ct_ctx *ctx, const unsigned char *in,
                            mp_digit *dst)
{
   const size_t L = ctx->nlimbs;
   mp_digit *acc = ctx->w_acc;      /* L+1 limbs */
   size_t bi, ti, k;
   unsigned bit;
   mp_digit carry, borrow, bout, mask;   mp_word uv;

   ct_zero_limbs(acc, L + 1u);

   for (bi = 0u; bi < ctx->width; ++bi) {
      CT_EV(MP_SQRTMOD_CT_EV_BYTE_IO, MP_SQRTMOD_CT_SLOT_IN, bi);
      for (ti = 0u; ti < 8u; ++ti) {
         bit = (unsigned)((in[bi] >> (7u - ti)) & 1u);
         CT_EV(MP_SQRTMOD_CT_EV_BIT_STEP, MP_SQRTMOD_CT_SLOT_ACC,
               bi * 8u + ti);

         carry = (mp_digit)bit;
         for (k = 0u; k < L; ++k) {
            mp_digit nv = (mp_digit)(((acc[k] << 1) | carry) & MP_MASK);
            carry = (mp_digit)((acc[k] >> (MP_DIGIT_BIT - 1)) & (mp_digit)1u);
            acc[k] = nv;
            CT_EV(MP_SQRTMOD_CT_EV_LIMB_STORE, MP_SQRTMOD_CT_SLOT_ACC, k);
         }
         acc[L] = carry;
         CT_EV(MP_SQRTMOD_CT_EV_LIMB_STORE, MP_SQRTMOD_CT_SLOT_ACC, L);

         /* acc < 2p here; compute acc-p and keep whichever is in range */
         borrow = (mp_digit)0;
         for (k = 0u; k < L; ++k) {
            uv = (mp_word)acc[k] - (mp_word)ctx->p[k] - (mp_word)borrow;
            acc[k] = (mp_digit)(uv & (mp_word)MP_MASK); /* temporarily diff */
            borrow = (mp_digit)((uv >> (mp_word)MP_DIGIT_BIT) & (mp_word)1u);
            CT_EV(MP_SQRTMOD_CT_EV_LIMB_CMP, MP_SQRTMOD_CT_SLOT_ACC, k);
         }
         uv = (mp_word)acc[L] - (mp_word)borrow;
         bout = (mp_digit)((uv >> (mp_word)MP_DIGIT_BIT) & (mp_word)1u);

         /* acc now holds the (possibly wrapped) difference D = V - p.
          * If V < p (bout == 1) we want V = D + p; add p back masked by
          * bout, propagating the carry across limbs. If V >= p we keep D.
          * Both directions are fixed-cost. */
         mask = ct_mask_of((size_t)bout);
         carry = (mp_digit)0;
         for (k = 0u; k < L; ++k) {
            uv = (mp_word)acc[k] + ((mp_word)ctx->p[k] & (mp_word)mask) +
                 (mp_word)carry;
            acc[k] = (mp_digit)(uv & (mp_word)MP_MASK);
            carry = (mp_digit)((uv >> (mp_word)MP_DIGIT_BIT) & (mp_word)1u);
            CT_EV(MP_SQRTMOD_CT_EV_LIMB_SELECT, MP_SQRTMOD_CT_SLOT_ACC, k);
         }
         acc[L] = (mp_digit)0;
      }
   }
   ct_copy_limbs(dst, acc, L, MP_SQRTMOD_CT_SLOT_ACC, MP_SQRTMOD_CT_SLOT_N);
}

static void ct_wipe_limbs(mp_digit *d, size_t n, unsigned slot)
{
   size_t k;
   if (d == NULL) {
      return;
   }
   for (k = 0u; k < n; ++k) {
      d[k] = (mp_digit)0;
      CT_EV(MP_SQRTMOD_CT_EV_LIMB_WIPE, slot, k);
   }
}

static void ct_wipe_run(mp_sqrtmod_ct_ctx *ctx)
{
   const size_t L = ctx->nlimbs;
   ct_wipe_limbs(ctx->w_n, L, MP_SQRTMOD_CT_SLOT_N);
   ct_wipe_limbs(ctx->w_t, L, MP_SQRTMOD_CT_SLOT_T);
   ct_wipe_limbs(ctx->w_c, L, MP_SQRTMOD_CT_SLOT_C);
   ct_wipe_limbs(ctx->w_r, L, MP_SQRTMOD_CT_SLOT_R);
   ct_wipe_limbs(ctx->w_a, L, MP_SQRTMOD_CT_SLOT_A);
   ct_wipe_limbs(ctx->w_n_mont, L, MP_SQRTMOD_CT_SLOT_N_MONT);
   ct_wipe_limbs(ctx->w_cur, L, MP_SQRTMOD_CT_SLOT_CUR);
   ct_wipe_limbs(ctx->w_s1, L, MP_SQRTMOD_CT_SLOT_S1);
   ct_wipe_limbs(ctx->w_s2, L, MP_SQRTMOD_CT_SLOT_S2);
   ct_wipe_limbs(ctx->w_s3, L, MP_SQRTMOD_CT_SLOT_S3);
   ct_wipe_limbs(ctx->w_s4, L, MP_SQRTMOD_CT_SLOT_S4);
   ct_wipe_limbs(ctx->w_acc, L + 1u, MP_SQRTMOD_CT_SLOT_ACC);
   ct_wipe_limbs(ctx->w_mt, 2u * L + 2u, MP_SQRTMOD_CT_SLOT_MT);
}

static unsigned char ct_get_byte(const mp_digit *v, size_t nlimbs, size_t bytepos)
{
   size_t bit = bytepos * 8u;
   size_t li = bit / (size_t)MP_DIGIT_BIT;
   size_t sh = bit % (size_t)MP_DIGIT_BIT;
   mp_digit lo = (li < nlimbs) ? v[li] : (mp_digit)0;
   mp_digit hi = ((li + 1u) < nlimbs) ? v[li + 1u] : (mp_digit)0;
   mp_digit x = (mp_digit)(lo >> sh);

   if (sh > ((size_t)MP_DIGIT_BIT - 8u)) {
      x = (mp_digit)(x | (mp_digit)(hi << ((size_t)MP_DIGIT_BIT - sh)));
   }
   return (unsigned char)(x & (mp_digit)0xFFu);
}

static mp_digit *ct_alloc_limbs(size_t n)
{
   if (n == 0u) {
      return NULL;
   }
   return (mp_digit *)MP_CALLOC(n, sizeof(mp_digit));
}

static void ct_free_limbs(mp_digit *d, size_t n)
{
   if (d != NULL) {
      s_mp_zero_digs(d, (int)n);
      MP_FREE(d, n * sizeof(mp_digit));
   }
}

static void ct_free_ctx(mp_sqrtmod_ct_ctx *ctx, int audit_wipe)
{
   size_t L;
   if (ctx == NULL) {
      return;
   }
   L = ctx->nlimbs;
   if (audit_wipe != 0) {
      ct_wipe_limbs(ctx->p, L, MP_SQRTMOD_CT_SLOT_P);
      ct_wipe_limbs(ctx->r2, L, MP_SQRTMOD_CT_SLOT_R2);
      ct_wipe_limbs(ctx->one_mont, L, MP_SQRTMOD_CT_SLOT_ONE_MONT);
      ct_wipe_limbs(ctx->lit_one, L, MP_SQRTMOD_CT_SLOT_LIT_ONE);
      ct_wipe_limbs(ctx->c_plain, L, MP_SQRTMOD_CT_SLOT_C_PLAIN);
      ct_wipe_limbs(ctx->q, L, MP_SQRTMOD_CT_SLOT_Q);
      ct_wipe_limbs(ctx->q1, L, MP_SQRTMOD_CT_SLOT_Q1);
      ct_wipe_limbs(ctx->w_n, L, MP_SQRTMOD_CT_SLOT_N);
      ct_wipe_limbs(ctx->w_t, L, MP_SQRTMOD_CT_SLOT_T);
      ct_wipe_limbs(ctx->w_c, L, MP_SQRTMOD_CT_SLOT_C);
      ct_wipe_limbs(ctx->w_r, L, MP_SQRTMOD_CT_SLOT_R);
      ct_wipe_limbs(ctx->w_a, L, MP_SQRTMOD_CT_SLOT_A);
      ct_wipe_limbs(ctx->w_n_mont, L, MP_SQRTMOD_CT_SLOT_N_MONT);
      ct_wipe_limbs(ctx->w_cur, L, MP_SQRTMOD_CT_SLOT_CUR);
      ct_wipe_limbs(ctx->w_s1, L, MP_SQRTMOD_CT_SLOT_S1);
      ct_wipe_limbs(ctx->w_s2, L, MP_SQRTMOD_CT_SLOT_S2);
      ct_wipe_limbs(ctx->w_s3, L, MP_SQRTMOD_CT_SLOT_S3);
      ct_wipe_limbs(ctx->w_s4, L, MP_SQRTMOD_CT_SLOT_S4);
      ct_wipe_limbs(ctx->w_acc, L + 1u, MP_SQRTMOD_CT_SLOT_ACC);
      ct_wipe_limbs(ctx->w_mt, 2u * L + 2u, MP_SQRTMOD_CT_SLOT_MT);
   } else {
      ct_zero_limbs(ctx->w_n, L);
      ct_zero_limbs(ctx->w_t, L);
      ct_zero_limbs(ctx->w_c, L);
      ct_zero_limbs(ctx->w_r, L);
      ct_zero_limbs(ctx->w_a, L);
      ct_zero_limbs(ctx->w_n_mont, L);
      ct_zero_limbs(ctx->w_cur, L);
      ct_zero_limbs(ctx->w_s1, L);
      ct_zero_limbs(ctx->w_s2, L);
      ct_zero_limbs(ctx->w_s3, L);
      ct_zero_limbs(ctx->w_s4, L);
      ct_zero_limbs(ctx->w_acc, L + 1u);
      ct_zero_limbs(ctx->w_mt, 2u * L + 2u);
   }
   ct_free_limbs(ctx->p, L);
   ct_free_limbs(ctx->r2, L);
   ct_free_limbs(ctx->one_mont, L);
   ct_free_limbs(ctx->lit_one, L);
   ct_free_limbs(ctx->c_plain, L);
   ct_free_limbs(ctx->q, L);
   ct_free_limbs(ctx->q1, L);
   ct_free_limbs(ctx->w_n, L);
   ct_free_limbs(ctx->w_t, L);
   ct_free_limbs(ctx->w_c, L);
   ct_free_limbs(ctx->w_r, L);
   ct_free_limbs(ctx->w_a, L);
   ct_free_limbs(ctx->w_n_mont, L);
   ct_free_limbs(ctx->w_cur, L);
   ct_free_limbs(ctx->w_s1, L);
   ct_free_limbs(ctx->w_s2, L);
   ct_free_limbs(ctx->w_s3, L);
   ct_free_limbs(ctx->w_s4, L);
   ct_free_limbs(ctx->w_acc, L + 1u);
   ct_free_limbs(ctx->w_mt, 2u * L + 2u);
   s_mp_zero_buf(ctx, sizeof(*ctx));
   MP_FREE(ctx, sizeof(*ctx));
}

/* Copy a public mp_int into a fixed-width limb array without emitting audit
 * events (this happens only during create, on public data). */
static void ct_from_mp(mp_digit *dst, size_t n, const mp_int *a)
{
   size_t k;
   ct_zero_limbs(dst, n);
   for (k = 0u; k < (size_t)a->used; ++k) {
      dst[k] = a->dp[k];
   }
}

/* Allocate the secret workspace. Returns 0 on success. */
static int ct_alloc_workspace(mp_sqrtmod_ct_ctx *ctx)
{
   size_t L = ctx->nlimbs;
   ctx->w_n = ct_alloc_limbs(L);
   ctx->w_t = ct_alloc_limbs(L);
   ctx->w_c = ct_alloc_limbs(L);
   ctx->w_r = ct_alloc_limbs(L);
   ctx->w_a = ct_alloc_limbs(L);
   ctx->w_n_mont = ct_alloc_limbs(L);
   ctx->w_cur = ct_alloc_limbs(L);
   ctx->w_s1 = ct_alloc_limbs(L);
   ctx->w_s2 = ct_alloc_limbs(L);
   ctx->w_s3 = ct_alloc_limbs(L);
   ctx->w_s4 = ct_alloc_limbs(L);
   ctx->w_acc = ct_alloc_limbs(L + 1u);
   ctx->w_mt = ct_alloc_limbs(2u * L + 2u);
   return (ctx->w_n != NULL && ctx->w_t != NULL && ctx->w_c != NULL &&
           ctx->w_r != NULL && ctx->w_a != NULL && ctx->w_n_mont != NULL &&
           ctx->w_cur != NULL && ctx->w_s1 != NULL && ctx->w_s2 != NULL &&
           ctx->w_s3 != NULL && ctx->w_s4 != NULL && ctx->w_acc != NULL &&
           ctx->w_mt != NULL) ? 0 : -1;
}

mp_err mp_sqrtmod_ct_create(const mp_int *p, const mp_int *z, size_t width,
                            mp_sqrtmod_ct_ctx **out_ctx)
{
   mp_err err;
   mp_int q, q1, tmp, t2, c;
   int legendre = 0;
   int have_ints = 0;
   size_t L, s = 0u;
   mp_digit rho = (mp_digit)0;
   mp_sqrtmod_ct_ctx *ctx = NULL;

   if (out_ctx == NULL || p == NULL || z == NULL) {
      return MP_VAL;
   }
   if (width < 1u || width > 512u) {
      return MP_VAL;
   }
   if (mp_iseven(p) || (mp_cmp_d(p, 3uL) == MP_LT)) {
      return MP_VAL;
   }
   if (mp_ubin_size(p) > width) {
      return MP_VAL;
   }
   if ((mp_cmp_d(z, 1uL) == MP_LT) || (mp_cmp(z, p) != MP_LT)) {
      return MP_VAL;
   }
   err = mp_kronecker(z, p, &legendre);
   if (err != MP_OKAY) {
      return err;
   }
   if (legendre != -1) {
      return MP_VAL;
   }

   if ((err = mp_init_multi(&q, &q1, &tmp, &t2, &c, NULL)) != MP_OKAY) {
      return err;
   }
   have_ints = 1;

   /* q = Q, q1 = (Q+1)/2, p-1 = Q * 2^S */
   if ((err = mp_copy(p, &q)) != MP_OKAY) {
      goto LBL_FAIL;
   }
   if ((err = mp_sub_d(&q, 1uL, &q)) != MP_OKAY) {
      goto LBL_FAIL;
   }
   while (mp_iseven(&q)) {
      if ((err = mp_div_2(&q, &q)) != MP_OKAY) {
         goto LBL_FAIL;
      }
      ++s;
   }
   if ((err = mp_add_d(&q, 1uL, &q1)) != MP_OKAY) {
      goto LBL_FAIL;
   }
   if ((err = mp_div_2(&q1, &q1)) != MP_OKAY) {
      goto LBL_FAIL;
   }
   if ((err = mp_exptmod(z, &q, p, &c)) != MP_OKAY) {
      goto LBL_FAIL;
   }
   if ((err = mp_montgomery_setup(p, &rho)) != MP_OKAY) {
      goto LBL_FAIL;
   }

   L = (size_t)p->used;
   if (L == 0u) {
      err = MP_VAL;
      goto LBL_FAIL;
   }

   ctx = (mp_sqrtmod_ct_ctx *)MP_CALLOC(1u, sizeof(mp_sqrtmod_ct_ctx));
   if (ctx == NULL) {
      err = MP_MEM;
      goto LBL_FAIL;
   }
   ctx->width = width;
   ctx->nlimbs = L;
   ctx->s = s;
   ctx->rho = rho;

   ctx->p = ct_alloc_limbs(L);
   ctx->r2 = ct_alloc_limbs(L);
   ctx->one_mont = ct_alloc_limbs(L);
   ctx->lit_one = ct_alloc_limbs(L);
   ctx->c_plain = ct_alloc_limbs(L);
   ctx->q = ct_alloc_limbs(L);
   ctx->q1 = ct_alloc_limbs(L);
   if (ctx->p == NULL || ctx->r2 == NULL || ctx->one_mont == NULL ||
       ctx->lit_one == NULL || ctx->c_plain == NULL || ctx->q == NULL ||
       ctx->q1 == NULL || ct_alloc_workspace(ctx) != 0) {
      err = MP_MEM;
      goto LBL_FAIL;
   }

   ct_from_mp(ctx->p, L, p);
   ct_from_mp(ctx->c_plain, L, &c);
   ct_from_mp(ctx->q, L, &q);
   ct_from_mp(ctx->q1, L, &q1);
   ct_zero_limbs(ctx->lit_one, L);
   ctx->lit_one[0] = (mp_digit)1u;

   /* one_mont = R mod p, r2 = R^2 mod p, R = 2^(MP_DIGIT_BIT*L) */
   if ((err = mp_2expt(&tmp, (int)((size_t)MP_DIGIT_BIT * L))) != MP_OKAY) {
      goto LBL_FAIL;
   }
   if ((err = mp_mod(&tmp, p, &t2)) != MP_OKAY) {
      goto LBL_FAIL;
   }
   ct_from_mp(ctx->one_mont, L, &t2);
   if ((err = mp_2expt(&tmp, (int)(2u * (size_t)MP_DIGIT_BIT * L))) != MP_OKAY) {
      goto LBL_FAIL;
   }
   if ((err = mp_mod(&tmp, p, &t2)) != MP_OKAY) {
      goto LBL_FAIL;
   }
   ct_from_mp(ctx->r2, L, &t2);

   ctx->q_bits = (size_t)mp_count_bits(&q);
   ctx->q1_bits = (size_t)mp_count_bits(&q1);

   *out_ctx = ctx;
   ctx = NULL;
   err = MP_OKAY;

LBL_FAIL:
   if (have_ints != 0) {
      mp_clear_multi(&q, &q1, &tmp, &t2, &c, NULL);
   }
   if (ctx != NULL) {
      ct_free_ctx(ctx, 0);
   }
   return err;
}

mp_err mp_sqrtmod_ct_run(mp_sqrtmod_ct_ctx *ctx, const unsigned char *in,
                         size_t len, unsigned char *out, unsigned *is_square)
{
   const size_t L = (ctx != NULL) ? ctx->nlimbs : 0u;
   size_t round, i, j, k, bit, found, chosen, active, j0, any, match, verify;
   size_t borrow;
   mp_digit mask;
   mp_word uv;

   /* Structural validation: on failure out and *is_square are untouched. */
   if (ctx == NULL || in == NULL || out == NULL || is_square == NULL) {
      return MP_VAL;
   }
   if (len != ctx->width) {
      return MP_VAL;
   }

   /* n (plain), n in Montgomery form, and C in Montgomery form. */
   ct_reduce_input(ctx, in, ctx->w_n);
   ct_mont_mul(ctx, ctx->w_n_mont, ctx->w_n, ctx->r2,
               MP_SQRTMOD_CT_SLOT_N_MONT, MP_SQRTMOD_CT_SLOT_N,
               MP_SQRTMOD_CT_SLOT_R2, 0);
   ct_mont_mul(ctx, ctx->w_c, ctx->c_plain, ctx->r2,
               MP_SQRTMOD_CT_SLOT_C, MP_SQRTMOD_CT_SLOT_C_PLAIN,
               MP_SQRTMOD_CT_SLOT_R2, 0);

   /* R = n^((Q+1)/2), T = n^Q */
   ct_pow(ctx, ctx->w_r, ctx->w_n_mont, MP_SQRTMOD_CT_SLOT_N_MONT,
          ctx->q1, ctx->q1_bits, MP_SQRTMOD_CT_SLOT_R);
   ct_pow(ctx, ctx->w_t, ctx->w_n_mont, MP_SQRTMOD_CT_SLOT_N_MONT,
          ctx->q, ctx->q_bits, MP_SQRTMOD_CT_SLOT_T);

   /* Fixed S outer rounds; all state updates are masked by "active". */
   {
   size_t M = ctx->s;
   for (round = 0u; round < ctx->s; ++round) {
      CT_EV(MP_SQRTMOD_CT_EV_BIT_STEP, MP_SQRTMOD_CT_SLOT_R, round);

      /* Find the least i in [0,M) with T^(2^i) == 1, over the full public
       * range of S steps. No break and no secret index. */
      ct_copy_limbs(ctx->w_cur, ctx->w_t, L, MP_SQRTMOD_CT_SLOT_T,
                    MP_SQRTMOD_CT_SLOT_CUR);
      found = 0u;
      chosen = 0u;
      for (i = 0u; i < ctx->s; ++i) {
         size_t eq = ct_eq_limbs(ctx->w_cur, ctx->one_mont, L,
                                 MP_SQRTMOD_CT_SLOT_CUR,
                                 MP_SQRTMOD_CT_SLOT_ONE_MONT);
         size_t in_range = ct_lt_size(i, M);
         size_t use = eq & in_range & (found ^ (size_t)1u);
         chosen = ct_select_size(use, i, chosen);
         found |= eq & in_range;
         ct_mont_mul(ctx, ctx->w_cur, ctx->w_cur, ctx->w_cur,
                     MP_SQRTMOD_CT_SLOT_CUR, MP_SQRTMOD_CT_SLOT_CUR,
                     MP_SQRTMOD_CT_SLOT_CUR, 1);
         CT_EV(MP_SQRTMOD_CT_EV_BIT_STEP, MP_SQRTMOD_CT_SLOT_CUR, i);
      }
      /* active: a proper order was found and it is not zero */
      active = found & (ct_eq_size(chosen, (size_t)0) ^ (size_t)1u);

      /* j0 = M - chosen - 1; chosen < M on the active path. */
      j0 = M - chosen - 1u;

      /* t1 = C^(2^j0) by a fixed public scan of j = 0..S-1. The target
       * index is secret but it is compared arithmetically; the table entry
       * is selected with a mask, never by secret indexing. */
      ct_copy_limbs(ctx->w_cur, ctx->w_c, L, MP_SQRTMOD_CT_SLOT_C,
                    MP_SQRTMOD_CT_SLOT_CUR);
      ct_zero_limbs(ctx->w_s1, L);
      any = 0u;
      for (j = 0u; j < ctx->s; ++j) {
         match = ct_eq_size(j, j0);
         match &= (any ^ (size_t)1u);
         ct_select_limbs(ctx->w_s1, ctx->w_cur, ctx->w_s1, ct_mask_of(match),
                         L, MP_SQRTMOD_CT_SLOT_S1);
         any |= ct_eq_size(j, j0);
         ct_mont_mul(ctx, ctx->w_cur, ctx->w_cur, ctx->w_cur,
                     MP_SQRTMOD_CT_SLOT_CUR, MP_SQRTMOD_CT_SLOT_CUR,
                     MP_SQRTMOD_CT_SLOT_CUR, 1);
         CT_EV(MP_SQRTMOD_CT_EV_BIT_STEP, MP_SQRTMOD_CT_SLOT_S1, j);
      }
      /* If no j matched, use the Montgomery one as a neutral value. */
      ct_select_limbs(ctx->w_s1, ctx->w_s1, ctx->one_mont, ct_mask_of(any),
                      L, MP_SQRTMOD_CT_SLOT_S1);

      /* newC = t1^2, newR = R*t1, newT = T*newC */
      ct_mont_mul(ctx, ctx->w_s2, ctx->w_s1, ctx->w_s1,
                  MP_SQRTMOD_CT_SLOT_S2, MP_SQRTMOD_CT_SLOT_S1,
                  MP_SQRTMOD_CT_SLOT_S1, 1);
      ct_mont_mul(ctx, ctx->w_s3, ctx->w_r, ctx->w_s1,
                  MP_SQRTMOD_CT_SLOT_S3, MP_SQRTMOD_CT_SLOT_R,
                  MP_SQRTMOD_CT_SLOT_S1, 0);
      ct_mont_mul(ctx, ctx->w_s4, ctx->w_t, ctx->w_s2,
                  MP_SQRTMOD_CT_SLOT_S4, MP_SQRTMOD_CT_SLOT_T,
                  MP_SQRTMOD_CT_SLOT_S2, 0);

      mask = ct_mask_of(active);
      ct_select_limbs(ctx->w_c, ctx->w_s2, ctx->w_c, mask, L,
                      MP_SQRTMOD_CT_SLOT_C);
      ct_select_limbs(ctx->w_r, ctx->w_s3, ctx->w_r, mask, L,
                      MP_SQRTMOD_CT_SLOT_R);
      ct_select_limbs(ctx->w_t, ctx->w_s4, ctx->w_t, mask, L,
                      MP_SQRTMOD_CT_SLOT_T);
      M = ct_select_size(active, chosen, M);
   }
   }

   /* Final verification: r^2 (in Montgomery form) == n (in Montgomery form). */
   ct_mont_mul(ctx, ctx->w_s2, ctx->w_r, ctx->w_r,
               MP_SQRTMOD_CT_SLOT_S2, MP_SQRTMOD_CT_SLOT_R,
               MP_SQRTMOD_CT_SLOT_R, 1);
   verify = ct_eq_limbs(ctx->w_s2, ctx->w_n_mont, L,
                        MP_SQRTMOD_CT_SLOT_S2, MP_SQRTMOD_CT_SLOT_N_MONT);

   /* Convert the candidate root out of Montgomery form. */
   ct_mont_mul(ctx, ctx->w_s3, ctx->w_r, ctx->lit_one,
               MP_SQRTMOD_CT_SLOT_S3, MP_SQRTMOD_CT_SLOT_R,
               MP_SQRTMOD_CT_SLOT_LIT_ONE, 0);
   CT_EV(MP_SQRTMOD_CT_EV_LIMB_LOAD, MP_SQRTMOD_CT_SLOT_S3, 0);

   /* other = p - r, and 0 when r == 0 (since p - 0 == p == 0 mod p). */
   borrow = 0u;
   for (k = 0u; k < L; ++k) {
      uv = (mp_word)ctx->p[k] - (mp_word)ctx->w_s3[k] - (mp_word)borrow;
      ctx->w_acc[k] = (mp_digit)(uv & (mp_word)MP_MASK);
      borrow = (size_t)((uv >> (mp_word)MP_DIGIT_BIT) & (mp_word)1u);
      CT_EV(MP_SQRTMOD_CT_EV_LIMB_CMP, MP_SQRTMOD_CT_SLOT_S4, k);
   }
   ct_zero_limbs(ctx->w_cur, L);
   {
      size_t r_is_zero = ct_eq_limbs(ctx->w_s3, ctx->w_cur, L,
                                     MP_SQRTMOD_CT_SLOT_S3,
                                     MP_SQRTMOD_CT_SLOT_CUR);
      ct_select_limbs(ctx->w_s4, ctx->w_acc, ctx->w_cur,
                      ct_mask_of(r_is_zero ^ (size_t)1u), L,
                      MP_SQRTMOD_CT_SLOT_S4);
   }

   /* min(r, p-r): pick p-r (w_s4) when r < p-r, i.e. on borrow. */
   borrow = 0u;
   for (k = 0u; k < L; ++k) {
      uv = (mp_word)ctx->w_s3[k] - (mp_word)ctx->w_s4[k] - (mp_word)borrow;
      borrow = (size_t)((uv >> (mp_word)MP_DIGIT_BIT) & (mp_word)1u);
      CT_EV(MP_SQRTMOD_CT_EV_LIMB_CMP, MP_SQRTMOD_CT_SLOT_S3, k);
   }
   ct_select_limbs(ctx->w_s3, ctx->w_s3, ctx->w_s4, ct_mask_of(borrow), L,
                   MP_SQRTMOD_CT_SLOT_S3);

   /* Only a verified square produces a non-zero root. */
   mask = ct_mask_of(verify);
   for (k = 0u; k < L; ++k) {
      ctx->w_s3[k] = (mp_digit)(ctx->w_s3[k] & mask);
      CT_EV(MP_SQRTMOD_CT_EV_LIMB_SELECT, MP_SQRTMOD_CT_SLOT_S3, k);
   }

   /* Big-endian output, public width and byte ordering. */
   for (bit = 0u; bit < ctx->width; ++bit) {
      unsigned char byte = ct_get_byte(ctx->w_s3, L, ctx->width - 1u - bit);
      CT_EV(MP_SQRTMOD_CT_EV_BYTE_IO, MP_SQRTMOD_CT_SLOT_OUT, bit);
      out[bit] = byte;
   }
   *is_square = (unsigned)(verify & (size_t)1u);

   ct_wipe_run(ctx);
   return MP_OKAY;
}

void mp_sqrtmod_ct_destroy(mp_sqrtmod_ct_ctx *ctx)
{
   if (ctx == NULL) {
      return;
   }
   ct_free_ctx(ctx, 1);
}

#endif

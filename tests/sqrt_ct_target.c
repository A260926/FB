/* Regression tests for the constant-time modular square root.
 *
 * Built twice by task_support/run.sh, once with -DMP_32BIT and once with
 * -DMP_64BIT, both with -DLTM_CT_AUDIT. Every trajectory comparison is made
 * inside a single configuration; 32-bit and 64-bit traces are never mixed.
 *
 * Groups:
 *   values   - exhaustive / cross-checked root values against mp_sqrtmod_prime
 *   schedule - full LTM_CT_AUDIT event sequences, deterministic and free of
 *              secret-dependent control flow / indexing / variable-time calls
 *   reuse    - serial context reuse, error recovery and workspace wiping
 */
#include "tommath.h"
#include "../task_support/check.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* audit hook capture                                                   */
/* ------------------------------------------------------------------ */
typedef struct {
   unsigned op;
   size_t slot;
   size_t index;
} ct_event_t;

static ct_event_t *ev_buf;
static size_t ev_cap;
static size_t ev_len;

void mp_sqrtmod_ct_event(unsigned op, size_t slot, size_t index)
{
   if (ev_len < ev_cap) {
      ev_buf[ev_len].op = op;
      ev_buf[ev_len].slot = slot;
      ev_buf[ev_len].index = index;
   }
   ++ev_len;
}

static void ev_begin(ct_event_t *buf, size_t cap)
{
   ev_buf = buf;
   ev_cap = cap;
   ev_len = 0;
}

static void ev_end(void)
{
   ev_buf = NULL;
   ev_cap = 0;
}

/* ------------------------------------------------------------------ */
/* small helpers                                                        */
/* ------------------------------------------------------------------ */
static void be_put_small(unsigned v, size_t width, unsigned char *buf)
{
   size_t i;
   for (i = 0; i < width; ++i) {
      unsigned byte = (i < sizeof(v)) ? ((v >> (8u * i)) & 0xFFu) : 0u;
      buf[width - 1u - i] = (unsigned char)byte;
   }
}

static unsigned be_get_small(const unsigned char *buf, size_t width, int *ok)
{
   unsigned v = 0u;
   size_t i;
   *ok = 1;
   for (i = 0; i < width; ++i) {
      if (v > 0xFFFFFFu) {
         *ok = 0;
      }
      v = (v << 8) | buf[i];
   }
   return v;
}

static int make_ctx_u32(unsigned p, unsigned z, size_t width,
                        mp_sqrtmod_ct_ctx **ctx)
{
   mp_int mp, mz;
   mp_err err;
   *ctx = NULL;
   if (mp_init_multi(&mp, &mz, NULL) != MP_OKAY) {
      return 0;
   }
   mp_set_u32(&mp, p);
   mp_set_u32(&mz, z);
   err = mp_sqrtmod_ct_create(&mp, &mz, width, ctx);
   mp_clear_multi(&mp, &mz, NULL);
   return err == MP_OKAY;
}

static int init_hex(mp_int *a, const char *hex)
{
   if (hex[0] == '0' && (hex[1] == 'x' || hex[1] == 'X')) {
      hex += 2;
   }
   return mp_read_radix(a, hex, 16) == MP_OKAY;
}

static int make_ctx_hex(const char *phex, unsigned z, size_t width,
                        mp_sqrtmod_ct_ctx **ctx)
{
   mp_int mp, mz;
   mp_err err;
   *ctx = NULL;
   if (mp_init_multi(&mp, &mz, NULL) != MP_OKAY) {
      return 0;
   }
   if (!init_hex(&mp, phex)) {
      mp_clear_multi(&mp, &mz, NULL);
      return 0;
   }
   mp_set_u32(&mz, z);
   err = mp_sqrtmod_ct_create(&mp, &mz, width, ctx);
   mp_clear_multi(&mp, &mz, NULL);
   return err == MP_OKAY;
}

/* Cross-check an input against mp_sqrtmod_prime and the root invariants. */
static int check_against_legacy(mp_sqrtmod_ct_ctx *ctx, const mp_int *p,
                                const unsigned char *in, size_t width)
{
   unsigned char out[512];
   unsigned is_sq = 0x5A5Au;
   mp_int n, r, t, other;
   mp_err err;
   size_t i;

   memset(out, 0xA5, sizeof(out));
   TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, width, out, &is_sq) == MP_OKAY);
   TASK_CHECK(is_sq <= 1u);

   TASK_CHECK(mp_init_multi(&n, &r, &t, &other, NULL) == MP_OKAY);
   TASK_CHECK(mp_from_ubin(&n, in, width) == MP_OKAY);
   TASK_CHECK(mp_mod(&n, p, &n) == MP_OKAY);

   err = mp_sqrtmod_prime(&n, p, &r);
   if (err == MP_OKAY) {
      TASK_CHECK(is_sq == 1u);
      TASK_CHECK(mp_from_ubin(&r, out, width) == MP_OKAY);
      TASK_CHECK(mp_sqrmod(&r, p, &t) == MP_OKAY);
      TASK_CHECK(mp_cmp(&t, &n) == MP_EQ);
      if (mp_iszero(&r)) {
         /* n == 0: the only root is 0 and both encodings are zero. */
         TASK_CHECK(mp_iszero(&n));
      } else {
         TASK_CHECK(mp_sub(p, &r, &other) == MP_OKAY);
         TASK_CHECK(mp_cmp(&r, &other) != MP_GT);
      }
   } else {
      TASK_CHECK(err == MP_VAL);
      TASK_CHECK(is_sq == 0u);
      for (i = 0; i < width; ++i) {
         TASK_CHECK(out[i] == 0u);
      }
   }
   mp_clear_multi(&n, &r, &t, &other, NULL);
   return 0;
}

/* ------------------------------------------------------------------ */
/* value group                                                          */
/* ------------------------------------------------------------------ */
static int case_p17_exhaustive(void)
{
   mp_sqrtmod_ct_ctx *ctx = NULL;
   mp_int p, z;
   unsigned v;
   size_t i;

   TASK_CHECK(mp_init_multi(&p, &z, NULL) == MP_OKAY);
   mp_set_u32(&p, 17);
   mp_set_u32(&z, 3);
   TASK_CHECK(mp_sqrtmod_ct_create(&p, &z, 2, &ctx) == MP_OKAY);
   TASK_CHECK(ctx != NULL);

   for (v = 0; v < 17u; ++v) {
      unsigned char in[2], out[2];
      unsigned sq = 0x77u;
      unsigned expect_root = 0u;
      int found = 0;
      be_put_small(v, 2, in);
      memset(out, 0xA5, sizeof(out));
      TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 2, out, &sq) == MP_OKAY);
      for (i = 0; i < 17u; ++i) {
         if ((unsigned)((i * i) % 17u) == v) {
            if (!found || (unsigned)i < expect_root) {
               expect_root = (unsigned)i;
            }
            found = 1;
         }
      }
      TASK_CHECK(sq == (unsigned)found);
      if (found) {
         TASK_CHECK(out[0] == 0u);
         TASK_CHECK(out[1] == (unsigned char)expect_root);
      } else {
         TASK_CHECK(out[0] == 0u && out[1] == 0u);
      }
      TASK_CHECK(check_against_legacy(ctx, &p, in, 2) == 0);
   }

   mp_sqrtmod_ct_destroy(ctx);
   mp_clear_multi(&p, &z, NULL);
   return 0;
}

static int case_p65537_exhaustive(void)
{
   /* p = 65537 has S = 16. Build the complete independent square table and
    * the table of smaller roots, then compare all 65537 inputs. */
   static unsigned short root_of[65537];
   static unsigned char is_square_of[65537];
   mp_sqrtmod_ct_ctx *ctx = NULL;
   mp_int p, z;
   unsigned v, r;
   unsigned squares = 0, nonsquares = 0;
   unsigned char in[3], out[3];
   unsigned sq;

   memset(is_square_of, 0, sizeof(is_square_of));
   memset(root_of, 0, sizeof(root_of));
   for (r = 0; r < 65537u; ++r) {
      unsigned rr = (unsigned)(((unsigned long long)r * r) % 65537u);
      if (is_square_of[rr] == 0u || r < root_of[rr]) {
         root_of[rr] = (unsigned short)r;
      }
      is_square_of[rr] = 1u;
   }
   TASK_CHECK(mp_init_multi(&p, &z, NULL) == MP_OKAY);
   mp_set_u32(&p, 65537);
   mp_set_u32(&z, 3);
   TASK_CHECK(mp_sqrtmod_ct_create(&p, &z, 3, &ctx) == MP_OKAY);

   for (v = 0; v < 65537u; ++v) {
      int ok;
      unsigned got;
      be_put_small(v, 3, in);
      memset(out, 0xA5, sizeof(out));
      TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 3, out, &sq) == MP_OKAY);
      TASK_CHECK(sq == (unsigned)is_square_of[v]);
      if (is_square_of[v] != 0u) {
         got = be_get_small(out, 3, &ok);
         TASK_CHECK(ok);
         TASK_CHECK(got == (unsigned)root_of[v]);
         ++squares;
      } else {
         TASK_CHECK(out[0] == 0u && out[1] == 0u && out[2] == 0u);
         ++nonsquares;
      }
   }
   TASK_CHECK(squares == 32769u); /* 32768 non-zero squares plus 0 */
   TASK_CHECK(nonsquares == 32768u);

   /* A sample is cross-checked against the legacy entry point. */
   for (v = 0; v < 65537u; v += 4093u) {
      be_put_small(v, 3, in);
      TASK_CHECK(check_against_legacy(ctx, &p, in, 3) == 0);
   }

   mp_sqrtmod_ct_destroy(ctx);
   mp_clear_multi(&p, &z, NULL);
   return 0;
}

static int case_p_mod4_3(void)
{
   /* p = 1000000007, p % 4 == 3, z = 5. */
   static const char *phex = "0x3b9aca07";
   mp_sqrtmod_ct_ctx *ctx = NULL;
   mp_int p;
   unsigned char in[4], out[4];
   unsigned v;

   TASK_CHECK(make_ctx_hex(phex, 5u, 4u, &ctx));
   TASK_CHECK(mp_init(&p) == MP_OKAY);
   TASK_CHECK(init_hex(&p, phex));
   for (v = 0; v < 400u; ++v) {
      unsigned long long x = ((unsigned long long)v * 2654435761u) % 1000000007u;
      unsigned sq = 9u;
      int ok;
      unsigned got;
      be_put_small((unsigned)x, 4, in);
      memset(out, 0xA5, sizeof(out));
      TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 4, out, &sq) == MP_OKAY);
      if (sq != 0u) {
         got = be_get_small(out, 4, &ok);
         TASK_CHECK(ok);
         TASK_CHECK((unsigned long long)got * got % 1000000007u == x);
      } else {
         TASK_CHECK(out[0] == 0u && out[1] == 0u && out[2] == 0u && out[3] == 0u);
      }
      TASK_CHECK(check_against_legacy(ctx, &p, in, 4) == 0);
   }
   mp_clear(&p);
   mp_sqrtmod_ct_destroy(ctx);
   return 0;
}

static int case_multilimb_127bit(void)
{
   /* p = 2^127 - 1 (p % 4 == 3), width 16, z = 3. Multi-limb, S = 1. */
   static const char *phex = "0x7fffffffffffffffffffffffffffffff";
   mp_sqrtmod_ct_ctx *ctx = NULL;
   mp_int p;
   unsigned char in[16], out[16];
   unsigned sq;
   unsigned reps;

   TASK_CHECK(make_ctx_hex(phex, 3u, 16u, &ctx));
   TASK_CHECK(mp_init(&p) == MP_OKAY);
   TASK_CHECK(init_hex(&p, phex));
   for (reps = 0; reps < 64u; ++reps) {
      unsigned v = (reps * 2654435761u) % 1000000u;
      be_put_small(v, 16, in);
      memset(out, 0xA5, sizeof(out));
      TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 16, out, &sq) == MP_OKAY);
      TASK_CHECK(check_against_legacy(ctx, &p, in, 16) == 0);
   }
   mp_clear(&p);
   mp_sqrtmod_ct_destroy(ctx);
   return 0;
}

static int case_multilimb_large_S(void)
{
   /* p256 (S=16), p512 (S=32), p256 (S=64); all p % 4 == 1. */
   static const char *primes[] = {
      "0xb01e822847dc336e93205be43972917f2cfa744c88492b64979d9b89518b0001",
      "0xbdd6e1df93900b2a81fca0f9e4de8d1e66641b2bfbd0ba20c874fe1d9393d8b89e8a8a9ecd3a0c1fd894c913e920be7fa9e7d67a74f3636c1c638f2100000001",
      "0xd0768d82a8eafeaae72079a0f1b63bbe429ff71fb33c29950000000000000001"
   };
   static const unsigned zs[] = {3u, 5u, 3u};
   static const size_t widths[] = {32u, 64u, 32u};
   size_t c;

   for (c = 0; c < 3u; ++c) {
      mp_sqrtmod_ct_ctx *ctx = NULL;
      mp_int p;
      unsigned char in[64], out[64];
      unsigned reps;
      TASK_CHECK(make_ctx_hex(primes[c], zs[c], widths[c], &ctx));
      TASK_CHECK(mp_init(&p) == MP_OKAY);
      TASK_CHECK(init_hex(&p, primes[c]));
      for (reps = 0; reps < 40u; ++reps) {
         unsigned v = (unsigned)((reps * 2246822519u + 7u) % 50000u);
         unsigned sq = 3u;
         size_t i;
         be_put_small(v, widths[c], in);
         memset(out, 0xA5, sizeof(out));
         TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, widths[c], out, &sq) == MP_OKAY);
         TASK_CHECK(check_against_legacy(ctx, &p, in, widths[c]) == 0);
         if (sq == 0u) {
            for (i = 0; i < widths[c]; ++i) {
               TASK_CHECK(out[i] == 0u);
            }
         }
      }
      mp_clear(&p);
      mp_sqrtmod_ct_destroy(ctx);
   }
   return 0;
}

static int case_zero_and_nonsquare(void)
{
   mp_sqrtmod_ct_ctx *ctx = NULL;
   unsigned char in[2], out[2];
   unsigned sq = 0x33u;

   TASK_CHECK(make_ctx_u32(17u, 3u, 2u, &ctx));
   be_put_small(0u, 2, in);
   memset(out, 0xCC, sizeof(out));
   TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 2, out, &sq) == MP_OKAY);
   TASK_CHECK(sq == 1u);
   TASK_CHECK(out[0] == 0u && out[1] == 0u);
   be_put_small(3u, 2, in);
   memset(out, 0xCC, sizeof(out));
   TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 2, out, &sq) == MP_OKAY);
   TASK_CHECK(sq == 0u);
   TASK_CHECK(out[0] == 0u && out[1] == 0u);
   /* 15 is a residue with smaller root 7 (7^2 = 49 = 15 mod 17). */
   be_put_small(15u, 2, in);
   TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 2, out, &sq) == MP_OKAY);
   TASK_CHECK(sq == 1u && out[0] == 0u && out[1] == 7u);
   /* 9 has smaller root 3 (not 14). */
   be_put_small(9u, 2, in);
   TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 2, out, &sq) == MP_OKAY);
   TASK_CHECK(sq == 1u && out[1] == 3u);
   /* 2 has smaller root 6 (not 11). */
   be_put_small(2u, 2, in);
   TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 2, out, &sq) == MP_OKAY);
   TASK_CHECK(sq == 1u && out[1] == 6u);
   mp_sqrtmod_ct_destroy(ctx);
   return 0;
}

static int case_width_leading_zero_and_reduction(void)
{
   /* width much wider than p: leading zero bytes, plus in >= p. */
   mp_sqrtmod_ct_ctx *ctx = NULL;
   unsigned char in[8], out[8];
   unsigned sq;
   size_t i;

   TASK_CHECK(make_ctx_u32(17u, 3u, 8u, &ctx));
   be_put_small(4u, 8, in);
   TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 8, out, &sq) == MP_OKAY);
   TASK_CHECK(sq == 1u);
   TASK_CHECK(out[7] == 2u);
   for (i = 0; i + 1u < 8u; ++i) {
      TASK_CHECK(out[i] == 0u);
   }
   /* in = 17 reduces to 0 and gives root 0 mask 1. */
   be_put_small(17u, 8, in);
   TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 8, out, &sq) == MP_OKAY);
   TASK_CHECK(sq == 1u);
   for (i = 0; i < 8u; ++i) {
      TASK_CHECK(out[i] == 0u);
   }
   /* in = 20 reduces to 3, a non-residue. */
   be_put_small(20u, 8, in);
   TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 8, out, &sq) == MP_OKAY);
   TASK_CHECK(sq == 0u);
   /* in = 21 reduces to 4, root 2. */
   be_put_small(21u, 8, in);
   TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 8, out, &sq) == MP_OKAY);
   TASK_CHECK(sq == 1u && out[7] == 2u);
   /* in = p + 9 reduces to 9, root 3. */
   be_put_small(26u, 8, in);
   TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 8, out, &sq) == MP_OKAY);
   TASK_CHECK(sq == 1u && out[7] == 3u);
   mp_sqrtmod_ct_destroy(ctx);
   return 0;
}

static int case_reduce_multi_limb(void)
{
   /* in >= p with more than one limb in the reduction. p = 2^61-1, width 16. */
   static const char *phex = "0x1fffffffffffffff";
   mp_sqrtmod_ct_ctx *ctx = NULL;
   mp_int n, p;
   unsigned char in[16], out[16], out2[16];
   unsigned sq, sq2;
   unsigned reps;

   TASK_CHECK(make_ctx_hex(phex, 3u, 16u, &ctx));
   TASK_CHECK(mp_init_multi(&n, &p, NULL) == MP_OKAY);
   TASK_CHECK(init_hex(&p, phex));
   for (reps = 0; reps < 60u; ++reps) {
      unsigned v = reps * 37u + 5u;
      size_t nb;
      mp_set_u32(&n, v);
      TASK_CHECK(mp_add(&n, &p, &n) == MP_OKAY);
      nb = mp_ubin_size(&n);
      memset(in, 0, sizeof(in));
      TASK_CHECK(mp_to_ubin(&n, in + (sizeof(in) - nb), nb, NULL) == MP_OKAY);
      TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 16, out, &sq) == MP_OKAY);
      /* Equivalent small input must match bit-for-bit. */
      be_put_small(v, 16, in);
      TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 16, out2, &sq2) == MP_OKAY);
      TASK_CHECK(sq == sq2);
      TASK_CHECK(memcmp(out, out2, 16) == 0);
   }
   mp_clear_multi(&n, &p, NULL);
   mp_sqrtmod_ct_destroy(ctx);
   return 0;
}

/* ------------------------------------------------------------------ */
/* schedule group                                                       */
/* ------------------------------------------------------------------ */
typedef struct {
   unsigned char *trace;
   size_t len;
} trace_t;

/* Capture the exact event sequence for one run. */
static const char *trace_capture(trace_t *tr, unsigned char *storage,
                                 size_t cap, mp_sqrtmod_ct_ctx *ctx,
                                 const unsigned char *in, size_t width,
                                 unsigned char *out, unsigned *sq)
{
   ct_event_t *evs;
   size_t i, n;
   int d1, d2;

   ev_begin(NULL, 0);
   d1 = (mp_sqrtmod_ct_run(ctx, in, width, out, sq) == MP_OKAY);
   ev_end();
   if (!d1) {
      return "run error";
   }
   n = ev_len;
   if (n == 0u || n * 12u > cap) {
      return "bad trace size";
   }
   evs = (ct_event_t *)malloc(n * sizeof(ct_event_t));
   if (evs == NULL) {
      return "alloc";
   }
   ev_begin(evs, n);
   d2 = (mp_sqrtmod_ct_run(ctx, in, width, out, sq) == MP_OKAY);
   ev_end();
   if (!d2 || ev_len != n) {
      free(evs);
      return "non-deterministic size";
   }
   tr->trace = storage;
   tr->len = 0;
   for (i = 0; i < n; ++i) {
      size_t j;
      size_t vals[3];
      vals[0] = evs[i].op;
      vals[1] = evs[i].slot;
      vals[2] = evs[i].index;
      for (j = 0; j < 3u; ++j) {
         storage[tr->len++] = (unsigned char)(vals[j] & 0xFFu);
         storage[tr->len++] = (unsigned char)((vals[j] >> 8) & 0xFFu);
         storage[tr->len++] = (unsigned char)((vals[j] >> 16) & 0xFFu);
         storage[tr->len++] = (unsigned char)((vals[j] >> 24) & 0xFFu);
      }
   }
   free(evs);
   return NULL;
}

/* Two inputs, same context: the complete event stream must be identical. */
static int compare_traces(mp_sqrtmod_ct_ctx *ctx, const unsigned char *a,
                          size_t width, const unsigned char *b)
{
   size_t cap = 32u * 1024u * 1024u;
   unsigned char *ta = (unsigned char *)malloc(cap);
   unsigned char *tb = (unsigned char *)malloc(cap);
   trace_t xa, xb;
   unsigned char oa[512], ob[512];
   unsigned sa = 0, sb = 0;
   const char *err;

   TASK_CHECK(ta != NULL && tb != NULL);
   err = trace_capture(&xa, ta, cap, ctx, a, width, oa, &sa);
   if (err == NULL) {
      err = trace_capture(&xb, tb, cap, ctx, b, width, ob, &sb);
   }
   TASK_CHECK(err == NULL);
   TASK_CHECK(xa.len > 0u);
   TASK_CHECK(xa.len == xb.len);
   TASK_CHECK(memcmp(xa.trace, xb.trace, xa.len) == 0);
   free(ta);
   free(tb);
   return 0;
}

static int case_p17_traces(void)
{
   mp_sqrtmod_ct_ctx *ctx = NULL;
   unsigned char in_a[2], in_b[2];
   TASK_CHECK(make_ctx_u32(17u, 3u, 2u, &ctx));
   /* Distinct minimal Tonelli-Shanks i, all squares. p17 minimal i values:
    * n=1 -> 0, n=16 -> 1, n=4 -> 2, n=13 -> 2, n=2 -> 3, n=8 -> 3. */
   be_put_small(4u, 2, in_a);
   be_put_small(16u, 2, in_b);
   TASK_CHECK(compare_traces(ctx, in_a, 2, in_b) == 0);
   be_put_small(1u, 2, in_a);
   be_put_small(8u, 2, in_b);
   TASK_CHECK(compare_traces(ctx, in_a, 2, in_b) == 0);
   be_put_small(2u, 2, in_a);
   be_put_small(13u, 2, in_b);
   TASK_CHECK(compare_traces(ctx, in_a, 2, in_b) == 0);
   /* success vs non-residue */
   be_put_small(2u, 2, in_a);
   be_put_small(3u, 2, in_b);
   TASK_CHECK(compare_traces(ctx, in_a, 2, in_b) == 0);
   /* zero vs square */
   be_put_small(0u, 2, in_a);
   be_put_small(9u, 2, in_b);
   TASK_CHECK(compare_traces(ctx, in_a, 2, in_b) == 0);
   mp_sqrtmod_ct_destroy(ctx);
   return 0;
}

static int case_p65537_traces(void)
{
   mp_sqrtmod_ct_ctx *ctx = NULL;
   unsigned char in_a[3], in_b[3];
   TASK_CHECK(make_ctx_u32(65537u, 3u, 3u, &ctx));
   be_put_small(2u, 3, in_a);   /* distinct minimal i */
   be_put_small(4u, 3, in_b);
   TASK_CHECK(compare_traces(ctx, in_a, 3, in_b) == 0);
   be_put_small(9u, 3, in_a);
   be_put_small(65536u, 3, in_b); /* -1, non-residue for p = 1 mod 4 */
   TASK_CHECK(compare_traces(ctx, in_a, 3, in_b) == 0);
   be_put_small(0u, 3, in_a);
   be_put_small(65535u, 3, in_b);
   TASK_CHECK(compare_traces(ctx, in_a, 3, in_b) == 0);
   mp_sqrtmod_ct_destroy(ctx);
   return 0;
}

static int case_p256_traces(void)
{
   static const char *phex =
      "0xb01e822847dc336e93205be43972917f2cfa744c88492b64979d9b89518b0001";
   mp_sqrtmod_ct_ctx *ctx = NULL;
   unsigned char in_a[32], in_b[32], out[32];
   unsigned sq;
   TASK_CHECK(make_ctx_hex(phex, 3u, 32u, &ctx));
   be_put_small(4u, 32, in_a);     /* minimal i = 14 */
   be_put_small(16u, 32, in_b);    /* minimal i = 13 */
   TASK_CHECK(compare_traces(ctx, in_a, 32, in_b) == 0);
   TASK_CHECK(mp_sqrtmod_ct_run(ctx, in_a, 32, out, &sq) == MP_OKAY);
   TASK_CHECK(sq == 1u && out[31] == 2u);
   be_put_small(9u, 32, in_a);     /* i = 15 */
   be_put_small(256u, 32, in_b);   /* i = 12 */
   TASK_CHECK(compare_traces(ctx, in_a, 32, in_b) == 0);
   be_put_small(3u, 32, in_a);     /* non-residue */
   be_put_small(676u, 32, in_b);   /* square */
   TASK_CHECK(compare_traces(ctx, in_a, 32, in_b) == 0);
   mp_sqrtmod_ct_destroy(ctx);
   return 0;
}

static int case_event_shape(void)
{
   /* The trace must come from real fixed-width limb work: a broad op mix,
    * events from the limb product, Montgomery reduction, selection, comparison
    * and wipe loops, far more than the top-level modular multiplication count. */
   mp_sqrtmod_ct_ctx *ctx = NULL;
   unsigned char in[3], out[3];
   unsigned sq;
   ct_event_t *evs;
   size_t n, i;
   unsigned seen_op[32];
   unsigned seen_slot[64];
   size_t distinct_ops = 0, slots = 0;
   size_t mul = 0, sqr = 0, mont = 0, wi = 0, ld = 0, st = 0, sel = 0, cmp = 0;
   memset(seen_op, 0, sizeof(seen_op));
   memset(seen_slot, 0, sizeof(seen_slot));
   TASK_CHECK(make_ctx_u32(65537u, 3u, 3u, &ctx));
   be_put_small(4u, 3, in);
   ev_begin(NULL, 0);
   TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 3, out, &sq) == MP_OKAY);
   n = ev_len;
   ev_end();
   TASK_CHECK(n > 1000u);
   evs = (ct_event_t *)malloc(n * sizeof(ct_event_t));
   TASK_CHECK(evs != NULL);
   ev_begin(evs, n);
   TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 3, out, &sq) == MP_OKAY);
   ev_end();
   TASK_CHECK(ev_len == n);
   for (i = 0; i < n; ++i) {
      TASK_CHECK(evs[i].op >= 1u && evs[i].op <= 10u);
      seen_op[evs[i].op] = 1u;
      if (evs[i].slot < 64u) {
         seen_slot[evs[i].slot] = 1u;
      }
      switch (evs[i].op) {
      case 1: ++mul; break;
      case 2: ++sqr; break;
      case 3: ++mont; break;
      case 4: ++ld; break;
      case 5: ++st; break;
      case 6: ++sel; break;
      case 7: ++cmp; break;
      case 10: ++wi; break;
      default: break;
      }
   }
   for (i = 0; i < 32u; ++i) {
      distinct_ops += seen_op[i] ? 1u : 0u;
   }
   for (i = 0; i < 64u; ++i) {
      slots += seen_slot[i] ? 1u : 0u;
   }
   TASK_CHECK(distinct_ops >= 7u);
   TASK_CHECK(slots >= 10u);
   TASK_CHECK(mul > 0u && sqr > 0u && mont > 0u);
   TASK_CHECK(ld > 0u && st > 0u && sel > 0u && cmp > 0u);
   TASK_CHECK(wi > 0u);
   free(evs);
   mp_sqrtmod_ct_destroy(ctx);
   return 0;
}

static int case_event_deterministic(void)
{
   mp_sqrtmod_ct_ctx *ctx = NULL;
   unsigned char in[2], out[2];
   unsigned sq;
   ct_event_t *a, *b;
   size_t n, i;
   TASK_CHECK(make_ctx_u32(17u, 3u, 2u, &ctx));
   be_put_small(15u, 2, in);
   ev_begin(NULL, 0);
   TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 2, out, &sq) == MP_OKAY);
   n = ev_len;
   ev_end();
   TASK_CHECK(n > 0u);
   a = (ct_event_t *)malloc(n * sizeof(ct_event_t));
   b = (ct_event_t *)malloc(n * sizeof(ct_event_t));
   TASK_CHECK(a != NULL && b != NULL);
   ev_begin(a, n);
   TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 2, out, &sq) == MP_OKAY);
   ev_end();
   ev_begin(b, n);
   TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 2, out, &sq) == MP_OKAY);
   ev_end();
   TASK_CHECK(ev_len == n);
   for (i = 0; i < n; ++i) {
      TASK_CHECK(a[i].op == b[i].op && a[i].slot == b[i].slot &&
                 a[i].index == b[i].index);
   }
   free(a);
   free(b);
   mp_sqrtmod_ct_destroy(ctx);
   return 0;
}

static int case_wipe_events(void)
{
   /* Every run must finish with the full workspace wipe: a tail of op 10
    * events covering each secret scratch array, with the same count and order
    * for a successful, a zero and a non-residue input. */
   mp_sqrtmod_ct_ctx *ctx = NULL;
   ct_event_t *evs;
   size_t n, i, nz;
   unsigned sq;
   unsigned char in[3], out[3];
   size_t wipe_count[3];
   unsigned char *traces[3];
   size_t lens[3];
   size_t t;

   memset(traces, 0, sizeof(traces));
   TASK_CHECK(make_ctx_u32(65537u, 3u, 3u, &ctx));
   for (t = 0; t < 3u; ++t) {
      unsigned v = (t == 0u) ? 4u : ((t == 1u) ? 0u : 3u);
      size_t wipes = 0;
      size_t distinct_slots = 0;
      unsigned seen[64];
      memset(seen, 0, sizeof(seen));
      be_put_small(v, 3, in);
      ev_begin(NULL, 0);
      TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 3, out, &sq) == MP_OKAY);
      n = ev_len;
      ev_end();
      TASK_CHECK(n > 0u);
      evs = (ct_event_t *)malloc(n * sizeof(ct_event_t));
      TASK_CHECK(evs != NULL);
      ev_begin(evs, n);
      TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 3, out, &sq) == MP_OKAY);
      ev_end();
      TASK_CHECK(ev_len == n);
      /* All wipe events form a contiguous tail. */
      nz = n;
      for (i = 0; i < n; ++i) {
         if (evs[i].op == 10u) {
            nz = i;
            break;
         }
      }
      TASK_CHECK(nz < n);
      for (i = nz; i < n; ++i) {
         TASK_CHECK(evs[i].op == 10u);
         if (evs[i].slot < 64u) {
            seen[evs[i].slot] = 1u;
         }
         ++wipes;
      }
      for (i = 0; i < 64u; ++i) {
         distinct_slots += seen[i] ? 1u : 0u;
      }
      TASK_CHECK(wipes > 0u);
      TASK_CHECK(distinct_slots >= 13u);
      wipe_count[t] = wipes;
      lens[t] = n * 12u;
      traces[t] = (unsigned char *)malloc(lens[t]);
      TASK_CHECK(traces[t] != NULL);
      for (i = 0; i < n; ++i) {
         size_t j;
         size_t vals[3];
         vals[0] = evs[i].op;
         vals[1] = evs[i].slot;
         vals[2] = evs[i].index;
         for (j = 0; j < 3u; ++j) {
            traces[t][i * 12u + j * 4u + 0u] = (unsigned char)(vals[j] & 0xFFu);
            traces[t][i * 12u + j * 4u + 1u] = (unsigned char)((vals[j] >> 8) & 0xFFu);
            traces[t][i * 12u + j * 4u + 2u] = (unsigned char)((vals[j] >> 16) & 0xFFu);
            traces[t][i * 12u + j * 4u + 3u] = (unsigned char)((vals[j] >> 24) & 0xFFu);
         }
      }
      free(evs);
   }
   TASK_CHECK(wipe_count[0] == wipe_count[1] && wipe_count[1] == wipe_count[2]);
   TASK_CHECK(memcmp(traces[0], traces[1], lens[0]) == 0);
   TASK_CHECK(memcmp(traces[0], traces[2], lens[0]) == 0);
   for (t = 0; t < 3u; ++t) {
      free(traces[t]);
   }
   mp_sqrtmod_ct_destroy(ctx);
   return 0;
}

/* ------------------------------------------------------------------ */
/* reuse group                                                          */
/* ------------------------------------------------------------------ */
static int case_alias_and_reuse(void)
{
   mp_sqrtmod_ct_ctx *ctx = NULL;
   unsigned char in[3], out[3];
   unsigned sq;

   TASK_CHECK(make_ctx_u32(65537u, 3u, 3u, &ctx));
   /* Fully aliased in/out: root of 4 is 2. */
   be_put_small(4u, 3, in);
   TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 3, in, &sq) == MP_OKAY);
   TASK_CHECK(sq == 1u && in[0] == 0u && in[1] == 0u && in[2] == 2u);
   /* Reuse after success with a non-residue. */
   be_put_small(3u, 3, in);
   memset(out, 0xEE, 3);
   TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 3, out, &sq) == MP_OKAY);
   TASK_CHECK(sq == 0u && out[0] == 0u && out[1] == 0u && out[2] == 0u);
   /* Reuse after non-residue with a square; no stale state. */
   be_put_small(9u, 3, in);
   TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 3, out, &sq) == MP_OKAY);
   TASK_CHECK(sq == 1u && out[2] == 3u);
   /* Reuse after a structural error: outputs untouched by the error. */
   be_put_small(16u, 3, in);
   memset(out, 0xEE, 3);
   TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 2, out, &sq) == MP_VAL);
   TASK_CHECK(out[0] == 0xEEu && out[1] == 0xEEu && out[2] == 0xEEu);
   TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 3, out, &sq) == MP_OKAY);
   TASK_CHECK(sq == 1u && out[2] == 4u);
   /* Fully aliased with a non-residue. */
   be_put_small(7u, 3, in);
   TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 3, in, &sq) == MP_OKAY);
   TASK_CHECK(sq == 0u && in[0] == 0u && in[1] == 0u && in[2] == 0u);
   /* Fully aliased with zero. */
   be_put_small(0u, 3, in);
   TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 3, in, &sq) == MP_OKAY);
   TASK_CHECK(sq == 1u && in[0] == 0u && in[1] == 0u && in[2] == 0u);
   mp_sqrtmod_ct_destroy(ctx);
   return 0;
}

static int expect_create_rejected(const mp_int *p, const mp_int *z, size_t w)
{
   mp_sqrtmod_ct_ctx *sentinel = (mp_sqrtmod_ct_ctx *)(void *)&ev_len;
   mp_err err = mp_sqrtmod_ct_create(p, z, w, &sentinel);
   TASK_CHECK(err != MP_OKAY);
   TASK_CHECK(sentinel == (mp_sqrtmod_ct_ctx *)(void *)&ev_len);
   return 0;
}

static int case_bad_arguments(void)
{
   mp_sqrtmod_ct_ctx *ctx = NULL;
   unsigned char in[2] = {0u, 4u}, out[2] = {0xABu, 0xCDu};
   unsigned sq = 0x1234u;
   mp_int p, z, bad;

   TASK_CHECK(mp_init_multi(&p, &z, &bad, NULL) == MP_OKAY);
   mp_set_u32(&p, 17);
   mp_set_u32(&z, 3);

   /* NULL structural arguments. */
   TASK_CHECK(mp_sqrtmod_ct_run(NULL, in, 2, out, &sq) == MP_VAL);
   TASK_CHECK(out[0] == 0xABu && out[1] == 0xCDu && sq == 0x1234u);
   TASK_CHECK(make_ctx_u32(17u, 3u, 2u, &ctx));
   TASK_CHECK(mp_sqrtmod_ct_run(ctx, NULL, 2, out, &sq) == MP_VAL);
   TASK_CHECK(out[0] == 0xABu && sq == 0x1234u);
   TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 2, NULL, &sq) == MP_VAL);
   TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 2, out, NULL) == MP_VAL);
   TASK_CHECK(out[0] == 0xABu && out[1] == 0xCDu && sq == 0x1234u);
   /* Wrong length leaves out and mask untouched. */
   TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 1, out, &sq) == MP_VAL);
   TASK_CHECK(out[0] == 0xABu && out[1] == 0xCDu && sq == 0x1234u);
   TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 3, out, &sq) == MP_VAL);
   TASK_CHECK(out[0] == 0xABu && sq == 0x1234u);
   mp_sqrtmod_ct_destroy(ctx);

   /* Creation failures: *ctx must not be modified. */
   ctx = (mp_sqrtmod_ct_ctx *)(void *)&ev_len;
   TASK_CHECK(mp_sqrtmod_ct_create(NULL, &z, 2, &ctx) == MP_VAL);
   TASK_CHECK(ctx == (mp_sqrtmod_ct_ctx *)(void *)&ev_len);
   TASK_CHECK(mp_sqrtmod_ct_create(&p, NULL, 2, &ctx) == MP_VAL);
   TASK_CHECK(ctx == (mp_sqrtmod_ct_ctx *)(void *)&ev_len);
   TASK_CHECK(mp_sqrtmod_ct_create(&p, &z, 2, NULL) == MP_VAL);
   TASK_CHECK(expect_create_rejected(&p, &z, 0u) == 0);
   TASK_CHECK(expect_create_rejected(&p, &z, 513u) == 0);
   /* p = 65537 needs 3 bytes, so width 1 and 2 must be rejected. */
   mp_set_u32(&bad, 65537u);
   mp_set_u32(&z, 3u); /* 3 is a non-residue mod 65537 */
   TASK_CHECK(expect_create_rejected(&bad, &z, 1u) == 0);
   TASK_CHECK(expect_create_rejected(&bad, &z, 2u) == 0);
   mp_set_u32(&z, 3u);
   mp_set_u32(&p, 17u);
   /* z constraints. */
   mp_set_u32(&bad, 0u);
   TASK_CHECK(expect_create_rejected(&p, &bad, 2u) == 0);
   mp_set_u32(&bad, 17u);
   TASK_CHECK(expect_create_rejected(&p, &bad, 2u) == 0);
   mp_set_u32(&bad, 18u);
   TASK_CHECK(expect_create_rejected(&p, &bad, 2u) == 0);
   mp_set_u32(&bad, 4u); /* quadratic residue */
   TASK_CHECK(expect_create_rejected(&p, &bad, 2u) == 0);
   /* even / small p. */
   mp_set_u32(&bad, 4u);
   TASK_CHECK(expect_create_rejected(&bad, &z, 2u) == 0);
   mp_set_u32(&bad, 1u);
   TASK_CHECK(expect_create_rejected(&bad, &z, 2u) == 0);
   mp_set_u32(&bad, 2u);
   TASK_CHECK(expect_create_rejected(&bad, &z, 2u) == 0);

   /* Successful creation after all failures. */
   TASK_CHECK(make_ctx_u32(17u, 3u, 2u, &ctx));
   TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 2, out, &sq) == MP_OKAY);
   TASK_CHECK(sq == 1u && out[1] == 2u);
   mp_sqrtmod_ct_destroy(ctx);
   mp_clear_multi(&p, &z, &bad, NULL);
   return 0;
}

static int case_reuse_no_stale_results(void)
{
   /* Interleave success, zero, non-residue and structural errors. */
   mp_sqrtmod_ct_ctx *ctx = NULL;
   unsigned char in[2], out[2];
   unsigned sq;
   static const unsigned vals[] = {4u, 3u, 0u, 16u, 8u, 2u, 16u, 5u};
   size_t i;
   TASK_CHECK(make_ctx_u32(17u, 3u, 2u, &ctx));
   for (i = 0; i < sizeof(vals) / sizeof(vals[0]); ++i) {
      unsigned v = vals[i];
      int is_sq = 0;
      unsigned r, expect = 0;
      for (r = 0; r < 17u; ++r) {
         if ((r * r) % 17u == v) {
            if (!is_sq || r < expect) {
               expect = r;
            }
            is_sq = 1;
         }
      }
      be_put_small(v, 2, in);
      memset(out, 0xAA, 2);
      TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 2, out, &sq) == MP_OKAY);
      TASK_CHECK(sq == (unsigned)is_sq);
      if (is_sq) {
         TASK_CHECK(out[0] == 0u && out[1] == (unsigned char)expect);
      } else {
         TASK_CHECK(out[0] == 0u && out[1] == 0u);
      }
      /* A structural error in between must return MP_VAL and leave out set
       * to the sentinel value, without disturbing later runs. */
      if ((i & 1u) != 0u) {
         unsigned char keep[2];
         keep[0] = out[0];
         keep[1] = out[1];
         TASK_CHECK(mp_sqrtmod_ct_run(ctx, in, 0, out, &sq) == MP_VAL);
         TASK_CHECK(out[0] == keep[0] && out[1] == keep[1]);
      }
   }
   mp_sqrtmod_ct_destroy(ctx);
   return 0;
}

static int case_independent_contexts(void)
{
   mp_sqrtmod_ct_ctx *a = NULL, *b = NULL;
   unsigned char in[2], oa[2], ob[2];
   unsigned sa = 0, sb = 0;
   TASK_CHECK(make_ctx_u32(17u, 3u, 2u, &a));
   TASK_CHECK(make_ctx_u32(23u, 5u, 2u, &b));
   be_put_small(4u, 2, in);
   TASK_CHECK(mp_sqrtmod_ct_run(a, in, 2, oa, &sa) == MP_OKAY);
   TASK_CHECK(mp_sqrtmod_ct_run(b, in, 2, ob, &sb) == MP_OKAY);
   TASK_CHECK(sa == 1u && sb == 1u);
   TASK_CHECK(oa[1] == 2u && ob[1] == 2u);
   be_put_small(9u, 2, in);
   TASK_CHECK(mp_sqrtmod_ct_run(a, in, 2, oa, &sa) == MP_OKAY);
   TASK_CHECK(mp_sqrtmod_ct_run(b, in, 2, ob, &sb) == MP_OKAY);
   TASK_CHECK(sa == 1u && sb == 1u && oa[1] == 3u && ob[1] == 3u);
   mp_sqrtmod_ct_destroy(a);
   /* b still works after a is destroyed. */
   TASK_CHECK(mp_sqrtmod_ct_run(b, in, 2, ob, &sb) == MP_OKAY);
   TASK_CHECK(sb == 1u && ob[1] == 3u);
   mp_sqrtmod_ct_destroy(b);
   return 0;
}

static int case_destroy_wipes(void)
{
   /* destroy() must wipe all reserved arrays: a contiguous block of op 10
    * events over at least 19 distinct slots, including the public ones. */
   mp_sqrtmod_ct_ctx *ctx = NULL;
   ct_event_t *evs;
   size_t n, i;
   unsigned seen[64];
   size_t distinct = 0;

   TASK_CHECK(make_ctx_u32(17u, 3u, 2u, &ctx));
   ev_begin(NULL, 0);
   mp_sqrtmod_ct_destroy(ctx);
   n = ev_len;
   ev_end();
   TASK_CHECK(n > 0u);
   evs = (ct_event_t *)malloc(n * sizeof(ct_event_t));
   TASK_CHECK(evs != NULL);
   memset(seen, 0, sizeof(seen));
   /* Build a fresh context and capture its destroy events. */
   TASK_CHECK(make_ctx_u32(17u, 3u, 2u, &ctx));
   ev_begin(evs, n);
   mp_sqrtmod_ct_destroy(ctx);
   ev_end();
   TASK_CHECK(ev_len == n);
   for (i = 0; i < n; ++i) {
      TASK_CHECK(evs[i].op == 10u);
      if (evs[i].slot < 64u) {
         seen[evs[i].slot] = 1u;
      }
   }
   for (i = 0; i < 64u; ++i) {
      distinct += seen[i] ? 1u : 0u;
   }
   TASK_CHECK(distinct >= 19u);
   /* Public slots 0..6 are included in the destroy wipe. */
   for (i = 0; i <= 6u; ++i) {
      TASK_CHECK(seen[i] == 1u);
   }
   /* Secret slots 7..19 are included too. */
   for (i = 7u; i <= 19u; ++i) {
      TASK_CHECK(seen[i] == 1u);
   }
   free(evs);
   return 0;
}

static int case_destroy_null(void)
{
   mp_sqrtmod_ct_destroy(NULL);
   TASK_CHECK(1);
   return 0;
}

/* ------------------------------------------------------------------ */
/* registration                                                         */
/* ------------------------------------------------------------------ */
const struct task_case task_cases[] = {
   {"values", "p17_exhaustive", case_p17_exhaustive},
   {"values", "p65537_exhaustive", case_p65537_exhaustive},
   {"values", "p_mod4_3", case_p_mod4_3},
   {"values", "multilimb_127bit", case_multilimb_127bit},
   {"values", "multilimb_large_S", case_multilimb_large_S},
   {"values", "zero_and_nonsquare", case_zero_and_nonsquare},
   {"values", "width_leading_zero_and_reduction", case_width_leading_zero_and_reduction},
   {"values", "reduce_multi_limb", case_reduce_multi_limb},
   {"schedule", "p17_traces", case_p17_traces},
   {"schedule", "p65537_traces", case_p65537_traces},
   {"schedule", "p256_traces", case_p256_traces},
   {"schedule", "event_shape", case_event_shape},
   {"schedule", "event_deterministic", case_event_deterministic},
   {"schedule", "wipe_events", case_wipe_events},
   {"reuse", "alias_and_reuse", case_alias_and_reuse},
   {"reuse", "bad_arguments", case_bad_arguments},
   {"reuse", "reuse_no_stale_results", case_reuse_no_stale_results},
   {"reuse", "independent_contexts", case_independent_contexts},
   {"reuse", "destroy_wipes", case_destroy_wipes},
   {"reuse", "destroy_null", case_destroy_null}
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

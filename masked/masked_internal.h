#ifndef MASKED_INTERNAL_H
#define MASKED_INTERNAL_H
#include <stddef.h>
#include <stdint.h>
#include "masked/aes_masked.h"

/*
 * Stable observation site identifiers used by AES_masked_observe().
 * share=0/1 denotes the two XOR shares; share=2 denotes other nonlinear
 * temporary byte values (fresh random bytes, masked table-free temporaries).
 * The numeric values are part of the traced ABI and must not be reused.
 *
 *   1 SITE_MULT_IN_A    raw external/caller input shares of operand a
 *   2 SITE_MULT_IN_B    raw external/caller input shares of operand b
 *   3 SITE_MULT_TMP     multiply temporaries, observed in this order per call:
 *                       r_a, r_b, r, a0', a1', b0', b1', v00, v01, v10, v11
 *                       (all reported with share=2)
 *   4 SITE_MULT_OUT     multiply output shares
 *   5 SITE_SUB_IN       subbyte input shares
 *   6 SITE_SUB_TMP      subbyte squaring temporaries (share=2); the four
 *                       embedded multiplications report sites 1..4 themselves
 *   7 SITE_SUB_OUT      subbyte output shares
 *   8 SITE_KEY_SHARE    round-key shares as produced by the share-domain
 *                       schedule (initial key encoding first, then words 4..43)
 *   9 SITE_STATE_SHARE  block-cipher state input and pre-release output shares
 *  10 SITE_PERSIST      persistent-secret refresh outputs and cached CTR
 *                       keystream shares
 */
enum {
    SITE_MULT_IN_A = 1,
    SITE_MULT_IN_B = 2,
    SITE_MULT_TMP = 3,
    SITE_MULT_OUT = 4,
    SITE_SUB_IN = 5,
    SITE_SUB_TMP = 6,
    SITE_SUB_OUT = 7,
    SITE_KEY_SHARE = 8,
    SITE_STATE_SHARE = 9,
    SITE_PERSIST = 10
};

/* Fixed, public randomness consumption sizes (bytes). */
enum {
    MASKED_RV_MULTIPLY = 3,   /* operand refresh x2 + ISW cross mask */
    MASKED_RV_SUBBYTE = 12,   /* four masked multiplications */
    MASKED_KEY_BYTES = 16,
    MASKED_BLOCK_BYTES = 16,
    MASKED_SCHEDULE_BYTES = 176,
    MASKED_SCHEDULE_SUBWORDS = 40 /* 10 words x 4 SubWord bytes */
};

#ifdef AES_MASKED_TRACE
#define OBS(site, share, value) AES_masked_observe((site), (share), (uint8_t)(value))
#else
#define OBS(site, share, value) ((void)(site), (void)(share), (void)(value))
#endif

/* Data-oblivious GF(2^8) arithmetic, polynomial x^8+x^4+x^3+x+1. */
uint8_t masked_gf_mul(uint8_t a, uint8_t b);
uint8_t masked_gf_sq(uint8_t a);          /* Frobenius square, GF(2)-linear */
uint8_t masked_affine(uint8_t a);         /* AES S-box linear layer L, no 0x63 */

/* One fresh byte re-sharing: logical value unchanged, both marginals uniform. */
void masked_refresh_pair(uint8_t s[2], uint8_t r);

/* Cores operating on a caller-owned randomness window; no callbacks, so the
 * production paths can batch deterministic-sized requests atomically. */
void masked_multiply_core(uint8_t out[2], const uint8_t a[2], const uint8_t b[2],
                          const uint8_t rv[MASKED_RV_MULTIPLY]);
void masked_subbyte_core(uint8_t out[2], const uint8_t in[2],
                         const uint8_t rv[MASKED_RV_SUBBYTE]);

/* Fill exactly n bytes or report callback failure; no retry/recycling. */
int masked_random_fill(AES_masked_random cb, void *user, uint8_t *out, size_t n);

/* Writes the optimizer is not allowed to remove. */
void masked_secure_zero(void *p, size_t n);

#endif

/*
 * First-order masked nonlinear gadgets for AES128.
 *
 * Scope and claims: see masked/contract.md and masked/security.md. Every
 * secret byte is held as two XOR shares; neither the full logical secret nor a
 * full-secret S-box index is ever formed here, and no branch or memory address
 * depends on secret data. All nonlinear work goes through the table-free
 * GF(2^8) routines below and the two-share multiply/subbyte cores.
 */
#include <string.h>
#include "masked/masked_internal.h"

/* Table-free, branchless Russian-peasant multiplication in GF(2^8) with the
 * AES polynomial 0x11b. Bit-masked selects keep the routine free of data
 * dependent branches; neither operand is used as a memory index. */
uint8_t masked_gf_mul(uint8_t a, uint8_t b)
{
    uint8_t r = 0;
    unsigned i;
    for (i = 0; i < 8; ++i) {
        uint8_t hi = (uint8_t)(a >> 7);
        r ^= (uint8_t)((uint8_t)(-(int8_t)(b & 1)) & a);
        a = (uint8_t)((a << 1) ^ (uint8_t)((uint8_t)(-(int8_t)hi) & 0x1b));
        b >>= 1;
    }
    return r;
}

/* Squaring is the Frobenius endomorphism and hence GF(2)-linear:
 * (u xor v)^2 = u^2 xor v^2, so it acts share by share with no cross-share
 * term and no randomness. */
uint8_t masked_gf_sq(uint8_t a)
{
    return masked_gf_mul(a, a);
}

/* Linear part L of the AES affine map A(x)=L(x) xor 0x63. A linear map
 * commutes with XOR sharing, so each share is transformed independently. */
uint8_t masked_affine(uint8_t a)
{
    uint8_t r = 0;
    unsigned i;
    for (i = 0; i < 8; ++i) {
        unsigned b = ((unsigned)a >> i) & 1u;
        b ^= ((unsigned)a >> ((i + 4) & 7)) & 1u;
        b ^= ((unsigned)a >> ((i + 5) & 7)) & 1u;
        b ^= ((unsigned)a >> ((i + 6) & 7)) & 1u;
        b ^= ((unsigned)a >> ((i + 7) & 7)) & 1u;
        r |= (uint8_t)(b << i);
    }
    return r;
}

void masked_refresh_pair(uint8_t s[2], uint8_t r)
{
    s[0] ^= r;
    s[1] ^= r;
}

int masked_random_fill(AES_masked_random cb, void *user, uint8_t *out, size_t n)
{
    return cb(user, out, n) == 1 ? AES_MASKED_OK : AES_MASKED_RANDOM;
}

void masked_secure_zero(void *p, size_t n)
{
    volatile unsigned char *q;
    if (p == 0 || n == 0) return;
    /* volatile writes cannot be optimized away as dead stores. */
    q = (volatile unsigned char *)p;
    while (n--) *q++ = 0;
}

/*
 * Two-share ISW multiplication with a mandatory independent re-sharing of
 * both operands before any cross-share product is formed.
 *
 * Inputs encode x = a0 xor a1 and y = b0 xor b1. The security precondition
 * (contract.md) is only that each individual input share is uniform
 * conditional on (x, y) and the public history; the masks of a and b may be
 * arbitrarily correlated (same array, shared mask, algebraically related
 * logical values). Fresh bytes r_a, r_b, r are independent uniform and
 * independent of those masks.
 *
 * After refreshing with r_a/r_b, the refreshed first shares A0 = a0 xor r_a
 * and B0 = b0 xor r_b are independent uniform bytes (and A1 = A0 xor x,
 * B1 = B0 xor y), no matter how the input masks were correlated. Every
 * cross product A_i*B_j is then a function of independent uniform masks plus
 * public logical values, and z/out0 carry the fresh byte r, so each single
 * probed intermediate is simulatable without the secret. See security.md for
 * the full argument, including the shared-mask case (a == b).
 */
void masked_multiply_core(uint8_t out[2], const uint8_t a[2], const uint8_t b[2],
                          const uint8_t rv[MASKED_RV_MULTIPLY])
{
    uint8_t ra = rv[0], rb = rv[1], r = rv[2];
    uint8_t a0 = a[0], a1 = a[1];
    uint8_t b0 = b[0], b1 = b[1];
    uint8_t v00, v01, v10, v11, z;

    OBS(SITE_MULT_IN_A, 0, a0);
    OBS(SITE_MULT_IN_A, 1, a1);
    OBS(SITE_MULT_IN_B, 0, b0);
    OBS(SITE_MULT_IN_B, 1, b1);
    OBS(SITE_MULT_TMP, 2, ra);
    OBS(SITE_MULT_TMP, 2, rb);
    OBS(SITE_MULT_TMP, 2, r);

    /* Independent refreshing of each operand before combining them. */
    a0 ^= ra; a1 ^= ra;
    b0 ^= rb; b1 ^= rb;
    OBS(SITE_MULT_TMP, 2, a0);
    OBS(SITE_MULT_TMP, 2, a1);
    OBS(SITE_MULT_TMP, 2, b0);
    OBS(SITE_MULT_TMP, 2, b1);

    v00 = masked_gf_mul(a0, b0);
    v01 = masked_gf_mul(a0, b1);
    v10 = masked_gf_mul(a1, b0);
    v11 = masked_gf_mul(a1, b1);
    OBS(SITE_MULT_TMP, 2, v00);
    OBS(SITE_MULT_TMP, 2, v01);
    OBS(SITE_MULT_TMP, 2, v10);
    OBS(SITE_MULT_TMP, 2, v11);

    /* out0 xor out1 = v00 xor v01 xor v10 xor v11 = (a0 xor a1)*(b0 xor b1). */
    z = v01 ^ r ^ v10;
    out[0] = v00 ^ r;
    out[1] = v11 ^ z;

    OBS(SITE_MULT_OUT, 0, out[0]);
    OBS(SITE_MULT_OUT, 1, out[1]);
}

/*
 * Masked forward S-box. AES S-box is A(inv(x)) with the field inverse
 * inv(x) = x^254, which also maps 0 to 0 because every power of 0 is 0.
 *
 * Squaring is GF(2)-linear, so x^2, x^4, x^8, x^16 and the repeated doublings
 * below are applied per share without randomness. Four ISW multiplications
 * suffice for x^254 (addition chain; see security.md):
 *   x^6  = x^4 * x^2
 *   x^7  = x^6 * x
 *   x^224 = (x^7)^32           (five linear squarings)
 *   x^30  = x^14 * x^16        (x^14 = (x^7)^2, x^16 linear from x^8)
 *   x^254 = x^224 * x^30
 * No full secret and no secret-dependent table index is ever built.
 */
void masked_subbyte_core(uint8_t out[2], const uint8_t in[2],
                         const uint8_t rv[MASKED_RV_SUBBYTE])
{
    uint8_t x0 = in[0], x1 = in[1];
    uint8_t x2[2], x4[2], x8[2], x16[2];
    uint8_t x6[2], x7[2], x14[2], x30[2], x224[2], inv[2];
    uint8_t t[2];

    OBS(SITE_SUB_IN, 0, x0);
    OBS(SITE_SUB_IN, 1, x1);

    /* Linear powers: x^2, x^4, x^8, x^16. */
    x2[0] = masked_gf_sq(x0);  x2[1] = masked_gf_sq(x1);
    x4[0] = masked_gf_sq(x2[0]); x4[1] = masked_gf_sq(x2[1]);
    x8[0] = masked_gf_sq(x4[0]); x8[1] = masked_gf_sq(x4[1]);
    x16[0] = masked_gf_sq(x8[0]); x16[1] = masked_gf_sq(x8[1]);
    OBS(SITE_SUB_TMP, 2, x2[0]);
    OBS(SITE_SUB_TMP, 2, x2[1]);
    OBS(SITE_SUB_TMP, 2, x4[0]);
    OBS(SITE_SUB_TMP, 2, x4[1]);
    OBS(SITE_SUB_TMP, 2, x8[0]);
    OBS(SITE_SUB_TMP, 2, x8[1]);
    OBS(SITE_SUB_TMP, 2, x16[0]);
    OBS(SITE_SUB_TMP, 2, x16[1]);

    /* m1: x^6 = x^4 * x^2. */
    masked_multiply_core(x6, x4, x2, rv + 0);
    /* m2: x^7 = x^6 * x (operands share ancestry; the multiply refreshes
     * both sides with independent fresh bytes before combining). */
    masked_multiply_core(x7, x6, in, rv + 3);

    /* x^14 = (x^7)^2, then four more doublings to reach x^224. */
    t[0] = masked_gf_sq(x7[0]); t[1] = masked_gf_sq(x7[1]);
    x14[0] = t[0]; x14[1] = t[1];
    OBS(SITE_SUB_TMP, 2, x14[0]);
    OBS(SITE_SUB_TMP, 2, x14[1]);
    t[0] = masked_gf_sq(t[0]); t[1] = masked_gf_sq(t[1]); /* x^28 */
    t[0] = masked_gf_sq(t[0]); t[1] = masked_gf_sq(t[1]); /* x^56 */
    t[0] = masked_gf_sq(t[0]); t[1] = masked_gf_sq(t[1]); /* x^112 */
    t[0] = masked_gf_sq(t[0]); t[1] = masked_gf_sq(t[1]); /* x^224 */
    x224[0] = t[0]; x224[1] = t[1];
    OBS(SITE_SUB_TMP, 2, x224[0]);
    OBS(SITE_SUB_TMP, 2, x224[1]);

    /* m3: x^30 = x^14 * x^16. */
    masked_multiply_core(x30, x14, x16, rv + 6);
    /* m4: x^254 = x^224 * x^30. */
    masked_multiply_core(inv, x224, x30, rv + 9);

    /* Affine layer: linear part per share, public constant in share 0. */
    out[0] = masked_affine(inv[0]) ^ 0x63;
    out[1] = masked_affine(inv[1]);
    OBS(SITE_SUB_OUT, 0, out[0]);
    OBS(SITE_SUB_OUT, 1, out[1]);
}

int AES_masked_multiply(uint8_t out[2], const uint8_t a[2], const uint8_t b[2],
                        AES_masked_random cb, void *user)
{
    uint8_t rv[MASKED_RV_MULTIPLY];
    uint8_t local_out[2];
    int rc;

    if (out == 0 || a == 0 || b == 0 || cb == 0) return AES_MASKED_PARAM;
    rc = masked_random_fill(cb, user, rv, sizeof rv);
    if (rc != AES_MASKED_OK) {
        masked_secure_zero(rv, sizeof rv);
        return rc;
    }
    /* Local result first: in-place callers never observe a partial write. */
    masked_multiply_core(local_out, a, b, rv);
    masked_secure_zero(rv, sizeof rv);
    out[0] = local_out[0];
    out[1] = local_out[1];
    masked_secure_zero(local_out, sizeof local_out);
    return AES_MASKED_OK;
}

int AES_masked_subbyte(uint8_t out[2], const uint8_t in[2],
                       AES_masked_random cb, void *user)
{
    uint8_t rv[MASKED_RV_SUBBYTE];
    uint8_t local_out[2];
    int rc;

    if (out == 0 || in == 0 || cb == 0) return AES_MASKED_PARAM;
    rc = masked_random_fill(cb, user, rv, sizeof rv);
    if (rc != AES_MASKED_OK) {
        masked_secure_zero(rv, sizeof rv);
        return rc;
    }
    masked_subbyte_core(local_out, in, rv);
    masked_secure_zero(rv, sizeof rv);
    out[0] = local_out[0];
    out[1] = local_out[1];
    masked_secure_zero(local_out, sizeof local_out);
    return AES_MASKED_OK;
}

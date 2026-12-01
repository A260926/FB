/*
 * First-order masked AES128: share-domain key schedule, block cipher and
 * CTR mode. See masked/contract.md for the contract and masked/security.md
 * for the single-probe argument. The scalar AES in aes.c is never called by
 * this translation unit, and no full secret or full-secret S-box index is
 * ever assembled: key/plaintext entry and the final public output release are
 * the only boundary points where shares meet.
 */
#include <string.h>
#include "masked/masked_internal.h"

#define KEY_WORDS 4
#define ROUNDS 10
#define BLOCK 16
#define SCHEDULE_BYTES 176
#define SUBWORD_BYTES 40           /* 10 schedule words x 4 S-box bytes */
#define BLOCK_SUBBYTES 160         /* 10 rounds x 16 state bytes */

/* State-entry masks plus one 12-byte window per nonlinear S-box byte. */
#define BLOCK_RV_BYTES (BLOCK + BLOCK_SUBBYTES * MASKED_RV_SUBBYTE) /* 1936 */
#define SCHEDULE_RV_BYTES (BLOCK + SUBWORD_BYTES * MASKED_RV_SUBBYTE) /* 496 */
#define REFRESH_RK_BYTES SCHEDULE_BYTES                 /* 176 */
#define REFRESH_STREAM_BYTES BLOCK                      /* 16 */

/* GF(2)-linear doubling with the AES polynomial; safe on either share. */
static uint8_t xtime_lin(uint8_t x)
{
    uint8_t hi = (uint8_t)(x >> 7);
    return (uint8_t)((x << 1) ^ (uint8_t)((uint8_t)(-(int8_t)hi) & 0x1b));
}

static void fail_wipe(struct AES_masked_ctx *ctx)
{
    /* The whole struct, including padding, is cleared with unremovable
     * volatile writes; ready becomes 0 and every later call returns STATE. */
    masked_secure_zero(ctx, sizeof *ctx);
}

/* 128-bit big-endian increment modulo 2^128. The counter is public, so the
 * loop branch does not depend on any secret. */
static void counter_increment(uint8_t c[BLOCK])
{
    int i;
    for (i = BLOCK - 1; i >= 0; --i) {
        if (++c[i] != 0) break;
    }
}

/* Re-share every byte of a persisted two-share buffer; logical values are
 * unchanged and each output share is a fresh uniform byte. */
static int refresh_persisted(struct AES_masked_ctx *ctx, AES_masked_random cb,
                             void *user, int with_stream)
{
    uint8_t rv[REFRESH_RK_BYTES + REFRESH_STREAM_BYTES];
    size_t need = REFRESH_RK_BYTES + (with_stream ? REFRESH_STREAM_BYTES : 0);
    size_t i;
    int rc = masked_random_fill(cb, user, rv, need);
    if (rc != AES_MASKED_OK) {
        masked_secure_zero(rv, sizeof rv);
        return rc;
    }
    for (i = 0; i < REFRESH_RK_BYTES; ++i) {
        ctx->round_key[0][i] ^= rv[i];
        ctx->round_key[1][i] ^= rv[i];
        OBS(SITE_PERSIST, 0, ctx->round_key[0][i]);
        OBS(SITE_PERSIST, 1, ctx->round_key[1][i]);
    }
    if (with_stream) {
        for (i = 0; i < REFRESH_STREAM_BYTES; ++i) {
            ctx->stream[0][i] ^= rv[REFRESH_RK_BYTES + i];
            ctx->stream[1][i] ^= rv[REFRESH_RK_BYTES + i];
            OBS(SITE_PERSIST, 0, ctx->stream[0][i]);
            OBS(SITE_PERSIST, 1, ctx->stream[1][i]);
        }
    }
    masked_secure_zero(rv, sizeof rv);
    return AES_MASKED_OK;
}

/* Public AES Rcon table; entries are public constants. */
static const uint8_t rcon[11] = {
    0x8d, 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80, 0x1b, 0x36
};

/* Share-domain AES128 key expansion. The 176-byte schedule in
 * ctx->round_key XORs to the ordinary tiny-AES RoundKey layout. */
static int build_schedule(struct AES_masked_ctx *ctx, const uint8_t key[BLOCK],
                          AES_masked_random cb, void *user)
{
    uint8_t rv[SCHEDULE_RV_BYTES];
    uint8_t tmp[2][4];
    unsigned i, j, k;
    int rc;

    rc = masked_random_fill(cb, user, rv, sizeof rv);
    if (rc != AES_MASKED_OK) {
        masked_secure_zero(rv, sizeof rv);
        return rc;
    }

    /* Key entry: boundary exception, immediately split with fresh masks. */
    for (i = 0; i < BLOCK; ++i) {
        uint8_t m = rv[i];
        ctx->round_key[0][i] = m;
        ctx->round_key[1][i] = (uint8_t)(key[i] ^ m);
        OBS(SITE_KEY_SHARE, 0, ctx->round_key[0][i]);
        OBS(SITE_KEY_SHARE, 1, ctx->round_key[1][i]);
    }

    for (i = KEY_WORDS; i < 4 * (ROUNDS + 1); ++i) {
        k = (i - 1) * 4;
        for (j = 0; j < 4; ++j) {
            tmp[0][j] = ctx->round_key[0][k + j];
            tmp[1][j] = ctx->round_key[1][k + j];
        }
        if (i % KEY_WORDS == 0) {
            uint8_t t0, t1;
            /* RotWord: a public permutation applied to each share. */
            t0 = tmp[0][0]; t1 = tmp[1][0];
            tmp[0][0] = tmp[0][1]; tmp[1][0] = tmp[1][1];
            tmp[0][1] = tmp[0][2]; tmp[1][1] = tmp[1][2];
            tmp[0][2] = tmp[0][3]; tmp[1][2] = tmp[1][3];
            tmp[0][3] = t0;        tmp[1][3] = t1;
            /* SubWord in the share domain; no scalar S-box is ever called. */
            for (j = 0; j < 4; ++j) {
                const uint8_t in[2] = { tmp[0][j], tmp[1][j] };
                uint8_t out[2];
                size_t off = BLOCK + (size_t)((i / KEY_WORDS - 1) * 4 + j)
                                          * MASKED_RV_SUBBYTE;
                masked_subbyte_core(out, in, rv + off);
                tmp[0][j] = out[0];
                tmp[1][j] = out[1];
            }
            /* Rcon is public: fold it into share 0 only. */
            tmp[0][0] ^= rcon[i / KEY_WORDS];
        }
        j = i * 4; k = (i - KEY_WORDS) * 4;
        for (unsigned b = 0; b < 4; ++b) {
            ctx->round_key[0][j + b] =
                (uint8_t)(ctx->round_key[0][k + b] ^ tmp[0][b]);
            ctx->round_key[1][j + b] =
                (uint8_t)(ctx->round_key[1][k + b] ^ tmp[1][b]);
            OBS(SITE_KEY_SHARE, 0, ctx->round_key[0][j + b]);
            OBS(SITE_KEY_SHARE, 1, ctx->round_key[1][j + b]);
        }
    }
    masked_secure_zero(rv, sizeof rv);
    masked_secure_zero(tmp, sizeof tmp);
    return AES_MASKED_OK;
}

/* Public-index row rotation on each share (ShiftRows). */
static void shift_rows(const uint8_t in[BLOCK], uint8_t out[BLOCK])
{
    unsigned r, c;
    for (r = 0; r < 4; ++r)
        for (c = 0; c < 4; ++c)
            out[r * 4 + c] = in[((r + c) & 3) * 4 + c];
}

/* GF(2)-linear MixColumns, applied independently to each share. The tiny-AES
 * state layout is state[column][row], so each column is four contiguous
 * bytes; the formula is the reference implementation's xtime form. */
static void mix_columns_share(uint8_t s[BLOCK])
{
    unsigned c;
    for (c = 0; c < 4; ++c) {
        uint8_t *p = s + c * 4;
        uint8_t s0 = p[0], s1 = p[1], s2 = p[2], s3 = p[3];
        uint8_t tmp = (uint8_t)(s0 ^ s1 ^ s2 ^ s3);
        uint8_t tm;
        tm = xtime_lin((uint8_t)(s0 ^ s1)); p[0] = (uint8_t)(s0 ^ tm ^ tmp);
        tm = xtime_lin((uint8_t)(s1 ^ s2)); p[1] = (uint8_t)(s1 ^ tm ^ tmp);
        tm = xtime_lin((uint8_t)(s2 ^ s3)); p[2] = (uint8_t)(s2 ^ tm ^ tmp);
        tm = xtime_lin((uint8_t)(s3 ^ s0)); p[3] = (uint8_t)(s3 ^ tm ^ tmp);
    }
}

/*
 * Share-domain AES128 block cipher. Persisted round-key shares have already
 * been refreshed by the caller. All randomness for state entry masking and the
 * 160 S-box bytes is supplied in one fixed-size window so request shapes stay
 * independent of secrets. Output appears only as two shares; the caller
 * releases the public block at the boundary.
 */
static void cipher_shares(const struct AES_masked_ctx *ctx,
                          const uint8_t snapshot[BLOCK],
                          uint8_t res[2][BLOCK],
                          const uint8_t rv[BLOCK_RV_BYTES])
{
    uint8_t st[2][BLOCK];
    uint8_t moved[2][BLOCK];
    unsigned i, round;

    for (i = 0; i < BLOCK; ++i) {
        uint8_t m = rv[i];
        st[0][i] = m;
        st[1][i] = (uint8_t)(snapshot[i] ^ m);
        OBS(SITE_STATE_SHARE, 0, st[0][i]);
        OBS(SITE_STATE_SHARE, 1, st[1][i]);
    }

    for (i = 0; i < BLOCK; ++i) {
        st[0][i] ^= ctx->round_key[0][i];
        st[1][i] ^= ctx->round_key[1][i];
    }

    for (round = 1; round <= ROUNDS; ++round) {
        /* SubBytes: table-free masked S-box on every state byte. */
        for (i = 0; i < BLOCK; ++i) {
            uint8_t in[2] = { st[0][i], st[1][i] };
            uint8_t out[2];
            size_t off = BLOCK + ((size_t)(round - 1) * BLOCK + i)
                                    * MASKED_RV_SUBBYTE;
            masked_subbyte_core(out, in, rv + off);
            st[0][i] = out[0];
            st[1][i] = out[1];
        }
        shift_rows(st[0], moved[0]);
        shift_rows(st[1], moved[1]);
        if (round != ROUNDS) {
            mix_columns_share(moved[0]);
            mix_columns_share(moved[1]);
        }
        for (i = 0; i < BLOCK; ++i) {
            st[0][i] = (uint8_t)(moved[0][i] ^
                                 ctx->round_key[0][round * BLOCK + i]);
            st[1][i] = (uint8_t)(moved[1][i] ^
                                 ctx->round_key[1][round * BLOCK + i]);
        }
    }

    for (i = 0; i < BLOCK; ++i) {
        res[0][i] = st[0][i];
        res[1][i] = st[1][i];
        OBS(SITE_STATE_SHARE, 0, res[0][i]);
        OBS(SITE_STATE_SHARE, 1, res[1][i]);
    }
    masked_secure_zero(st, sizeof st);
    masked_secure_zero(moved, sizeof moved);
}

int AES_masked_init(struct AES_masked_ctx *ctx, const uint8_t key[BLOCK],
                    const uint8_t iv[BLOCK], AES_masked_random cb, void *user)
{
    struct AES_masked_ctx local;
    int rc;

    if (ctx == 0 || key == 0 || iv == 0 || cb == 0) return AES_MASKED_PARAM;

    masked_secure_zero(&local, sizeof local);
    rc = build_schedule(&local, key, cb, user);
    if (rc != AES_MASKED_OK) {
        masked_secure_zero(&local, sizeof local);
        fail_wipe(ctx);
        return rc;
    }
    memcpy(local.counter, iv, BLOCK);
    /* stream = logical zero in two shares, used=16 marks the cache empty. */
    masked_secure_zero(local.stream, sizeof local.stream);
    local.used = BLOCK;
    local.ready = 1;
    memcpy(ctx, &local, sizeof local);
    masked_secure_zero(&local, sizeof local);
    return AES_MASKED_OK;
}

int AES_masked_encrypt_block(struct AES_masked_ctx *ctx,
                             const uint8_t in[BLOCK], uint8_t out[BLOCK],
                             AES_masked_random cb, void *user)
{
    uint8_t snapshot[BLOCK];
    uint8_t rv[BLOCK_RV_BYTES];
    uint8_t res[2][BLOCK];
    int rc;

    if (ctx == 0 || in == 0 || out == 0 || cb == 0) return AES_MASKED_PARAM;
    if (ctx->ready != 1) return AES_MASKED_STATE;

    /* Persistent secrets are refreshed before any nonempty operation:
     * round keys always, and the cached keystream whenever a partial block
     * is live (used is public, so the request length stays public-shaped).
     * Refreshing changes physical shares only; the logical stream is kept. */
    rc = refresh_persisted(ctx, cb, user, ctx->used < BLOCK);
    if (rc != AES_MASKED_OK) {
        masked_secure_zero(snapshot, sizeof snapshot);
        masked_secure_zero(rv, sizeof rv);
        fail_wipe(ctx);
        return rc;
    }

    memcpy(snapshot, in, BLOCK); /* overlap-safe: input is fully snapshotted */
    rc = masked_random_fill(cb, user, rv, sizeof rv);
    if (rc != AES_MASKED_OK) {
        masked_secure_zero(snapshot, sizeof snapshot);
        masked_secure_zero(rv, sizeof rv);
        fail_wipe(ctx);
        return rc;
    }
    cipher_shares(ctx, snapshot, res, rv);

    /* Boundary release: the only point the public block is assembled. */
    for (int i = 0; i < BLOCK; ++i) out[i] = (uint8_t)(res[0][i] ^ res[1][i]);

    masked_secure_zero(snapshot, sizeof snapshot);
    masked_secure_zero(rv, sizeof rv);
    masked_secure_zero(res, sizeof res);
    return AES_MASKED_OK;
}

/* Generate one keystream block into the persisted two-share stream cache and
 * advance the public counter. No unmasked keystream byte is materialized. */
static int generate_block(struct AES_masked_ctx *ctx, AES_masked_random cb,
                          void *user)
{
    uint8_t rv[BLOCK_RV_BYTES];
    int rc = masked_random_fill(cb, user, rv, sizeof rv);
    if (rc != AES_MASKED_OK) {
        masked_secure_zero(rv, sizeof rv);
        return rc;
    }
    cipher_shares(ctx, ctx->counter, ctx->stream, rv);
    counter_increment(ctx->counter);
    ctx->used = 0;
    masked_secure_zero(rv, sizeof rv);
    return AES_MASKED_OK;
}

int AES_masked_ctr_xcrypt(struct AES_masked_ctx *ctx, uint8_t *buf,
                          size_t length, AES_masked_random cb, void *user)
{
    /* Bounded by the public 4096-byte limit; fixed-size storage keeps the
     * atomic input snapshot/output staging bounded and VLA-free. */
    uint8_t snapshot[4096];
    uint8_t staged[4096];
    size_t i;
    int rc;

    if (ctx == 0 || cb == 0 || length > 4096 || (buf == 0 && length != 0))
        return AES_MASKED_PARAM;
    if (ctx->ready != 1) return AES_MASKED_STATE;
    if (length == 0) return AES_MASKED_OK; /* no randomness, no state change */

    /* Refresh round keys and, when a partial keystream block is live, its
     * persisted shares, before touching any plaintext byte. */
    rc = refresh_persisted(ctx, cb, user, ctx->used < BLOCK);
    if (rc != AES_MASKED_OK) {
        masked_secure_zero(snapshot, sizeof snapshot);
        masked_secure_zero(staged, sizeof staged);
        fail_wipe(ctx);
        return rc;
    }

    memcpy(snapshot, buf, length); /* full snapshot => arbitrary overlap safe */

    /* Generate blocks on demand and stage the public output locally. The
     * caller buffer is untouched until every random request has succeeded, so
     * a mid-call RNG failure publishes no byte. Keystream itself is never
     * stored unmasked: each output byte is formed from the two stream shares
     * at the release point and only the (public) ciphertext is staged. */
    for (i = 0; i < length; ++i) {
        if (ctx->used == BLOCK) {
            rc = generate_block(ctx, cb, user);
            if (rc != AES_MASKED_OK) {
                masked_secure_zero(snapshot, sizeof snapshot);
                masked_secure_zero(staged, sizeof staged);
                fail_wipe(ctx);
                return rc;
            }
        }
        staged[i] = (uint8_t)(snapshot[i] ^ ctx->stream[0][ctx->used]
                                            ^ ctx->stream[1][ctx->used]);
        ++ctx->used;
        if (ctx->used == BLOCK) {
            /* No live keystream remains: remove every share of the block. */
            masked_secure_zero(ctx->stream, sizeof ctx->stream);
        }
    }

    memcpy(buf, staged, length);
    masked_secure_zero(snapshot, sizeof snapshot);
    masked_secure_zero(staged, sizeof staged);
    return AES_MASKED_OK;
}

void AES_masked_clear(struct AES_masked_ctx *ctx)
{
    if (ctx == 0) return;
    masked_secure_zero(ctx, sizeof *ctx);
}

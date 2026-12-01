/*
 * Task test cases for the first-order masked AES128.
 *
 * Two kinds of checks are kept deliberately separate:
 *  - functional fixtures: fixed XOR encodings (including (s,0)) and the local
 *    deterministic random tapes verify correctness and call discipline; they
 *    are not evidence of the single-probe distributional premise;
 *  - distribution checks: a fresh mask byte is explicitly enumerated 0..255
 *    at an internal probe and the observed histogram is checked uniform and
 *    independent of the logical secret.
 * The deterministic tapes below are test fixtures only; production callers
 * supply their own entropy through the callback.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "task_support/check.h"
#include "aes.h"
#include "masked/aes_masked.h"
#include "masked/masked_internal.h"

/* ------------------------------------------------------------------ */
/* Local deterministic entropy fixtures (tests/demos only).           */
/* ------------------------------------------------------------------ */
struct tape {
    uint32_t s;
    size_t calls;
    size_t lengths[64];
    size_t nlen;
    int fail_at;            /* -1 = never fail; else request index that fails */
    size_t total;
};

static void tape_init(struct tape *t, uint32_t seed)
{
    memset(t, 0, sizeof *t);
    t->s = seed ? seed : 0x9e3779b9u;
    t->fail_at = -1;
}

static int tape_cb(void *user, uint8_t *out, size_t n)
{
    struct tape *t = user;
    if (t->nlen < sizeof t->lengths / sizeof t->lengths[0])
        t->lengths[t->nlen] = n;
    ++t->nlen;
    if ((int)t->calls == t->fail_at) {
        ++t->calls;
        return 0;           /* contract: an arbitrary prefix may be written */
    }
    ++t->calls;
    t->total += n;
    while (n--) {
        uint32_t x = t->s;
        x ^= x << 13; x ^= x >> 17; x ^= x << 5;
        t->s = x;
        *out++ = (uint8_t)(x >> 24);
    }
    return 1;
}

/* Enumeration RNG: behaves like a fixed tape but one chosen byte position in
 * each request is forced through every value 0..255 across trials, so the
 * marginal distribution of any intermediate affine in that fresh byte can be
 * checked exactly, without statistical flakiness. */
struct enum_rng {
    uint32_t s;
    size_t pos;
    uint8_t value;
};

static void enum_init(struct enum_rng *e, size_t pos, uint8_t value)
{
    e->s = 0x12345678u;
    e->pos = pos;
    e->value = value;
}

static int enum_cb(void *user, uint8_t *out, size_t n)
{
    struct enum_rng *e = user;
    size_t i;
    for (i = 0; i < n; ++i) {
        uint32_t x = e->s;
        x ^= x << 13; x ^= x >> 17; x ^= x << 5;
        e->s = x;
        out[i] = (uint8_t)(x >> 24);
    }
    if (e->pos < n) out[e->pos] = e->value;
    return 1;
}

/* ------------------------------------------------------------------ */
/* Observation recorder (production trace ABI, see masked_internal.h). */
/* ------------------------------------------------------------------ */
struct obs_rec { unsigned site; unsigned share; uint8_t value; };
#define OBS_CAP 200000
static struct obs_rec obs_log[OBS_CAP];
static size_t obs_count;

void AES_masked_observe(unsigned site, unsigned share, uint8_t value)
{
    if (obs_count < OBS_CAP) {
        obs_log[obs_count].site = site;
        obs_log[obs_count].share = share;
        obs_log[obs_count].value = value;
        ++obs_count;
    }
}

static void obs_clear(void) { obs_count = 0; }

static size_t obs_count_site(unsigned site)
{
    size_t i, n = 0;
    for (i = 0; i < obs_count; ++i) if (obs_log[i].site == site) ++n;
    return n;
}

/* ------------------------------------------------------------------ */
/* Test-only scalar references (never linked into a production path). */
/* ------------------------------------------------------------------ */
static const uint8_t ref_sbox[256] = {
  0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
  0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
  0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
  0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
  0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
  0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
  0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,
  0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
  0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
  0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
  0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
  0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
  0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
  0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
  0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
  0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16 };

static uint8_t ref_mul(uint8_t a, uint8_t b)
{
    uint8_t r = 0;
    int i;
    for (i = 0; i < 8; ++i) {
        if (b & 1) r ^= a;
        uint8_t hi = (uint8_t)(a & 0x80);
        a = (uint8_t)(a << 1);
        if (hi) a ^= 0x1b;
        b = (uint8_t)(b >> 1);
    }
    return r;
}

static const uint8_t fips_key[16] =
    {0x2b,0x7e,0x15,0x16,0x28,0xae,0xd2,0xa6,0xab,0xf7,0x15,0x88,0x09,0xcf,0x4f,0x3c};
static const uint8_t fips_iv[16] =
    {0xf0,0xf1,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,0xf9,0xfa,0xfb,0xfc,0xfd,0xfe,0xff};
static const uint8_t fips_plain[32] =
    {0x6b,0xc1,0xbe,0xe2,0x2e,0x40,0x9f,0x96,0xe9,0x3d,0x7e,0x11,0x73,0x93,0x17,0x2a,
     0xae,0x2d,0x8a,0x57,0x1e,0x03,0xac,0x9c,0x9e,0xb7,0x6f,0xac,0x45,0xaf,0x8e,0x51};
static const uint8_t fips_ct[32] =
    {0x87,0x4d,0x61,0x91,0xb6,0x20,0xe3,0x26,0x1b,0xef,0x68,0x64,0x99,0x0d,0xb6,0xce,
     0x98,0x06,0xf6,0x6b,0x79,0x70,0xfd,0xff,0x86,0x17,0x18,0x7b,0xb9,0xff,0xfd,0xff};

/* ================================================================== */
/* nonlinear group                                                     */
/* ================================================================== */

/* Functional fixture: every S-box input, several encodings per secret.
 * Fixed encodings (m=0) are correctness checks, not privacy evidence. */
static int case_subbyte_all(void)
{
    struct tape t;
    unsigned x, m;
    tape_init(&t, 11);
    static const unsigned masks[] = {0, 1, 0x55, 0xaa, 0xff};
    for (x = 0; x < 256; ++x) {
        for (size_t k = 0; k < sizeof masks / sizeof masks[0]; ++k) {
            m = masks[k] ? masks[k] : (x * 37 + 5) & 0xff;
            uint8_t in[2] = {(uint8_t)m, (uint8_t)(x ^ m)};
            uint8_t out[2];
            TASK_CHECK(AES_masked_subbyte(out, in, tape_cb, &t) == AES_MASKED_OK);
            TASK_CHECK((out[0] ^ out[1]) == ref_sbox[x]);
        }
        /* Explicit deterministic (s,0) encoding: functionally valid. */
        uint8_t zero_enc[2] = {(uint8_t)x, 0}, out[2];
        TASK_CHECK(AES_masked_subbyte(out, zero_enc, tape_cb, &t) == AES_MASKED_OK);
        TASK_CHECK((out[0] ^ out[1]) == ref_sbox[x]);
    }
    TASK_CHECK(t.calls == 256 * 6);
    return 0;
}

/* Functional fixture: multiplication under correlated masks and operands. */
static int case_multiply_correlated(void)
{
    struct tape t;
    unsigned x, y;
    tape_init(&t, 23);
    for (x = 0; x < 256; ++x) {
        for (y = 0; y < 256; ++y) {
            uint8_t m = (uint8_t)(x * 131u + y * 17u + 7u);
            uint8_t a[2] = {m, (uint8_t)(x ^ m)};
            uint8_t b[2] = {m, (uint8_t)(y ^ m)};   /* shared mask */
            uint8_t o[2];
            TASK_CHECK(AES_masked_multiply(o, a, b, tape_cb, &t) == AES_MASKED_OK);
            TASK_CHECK((o[0] ^ o[1]) == ref_mul((uint8_t)x, (uint8_t)y));

            /* Same array passed twice: squaring x*x with related operands. */
            uint8_t c[2] = {(uint8_t)(x ^ 0x3c), 0x3c}, q[2];
            TASK_CHECK(AES_masked_multiply(q, c, c, tape_cb, &t) == AES_MASKED_OK);
            TASK_CHECK((q[0] ^ q[1]) == ref_mul((uint8_t)x, (uint8_t)x));

            /* Deterministic zero masks and algebraically related y = x xor k. */
            uint8_t az[2] = {(uint8_t)x, 0};
            uint8_t bz[2] = {(uint8_t)(x ^ 0x99), 0}, r[2];
            TASK_CHECK(AES_masked_multiply(r, az, bz, tape_cb, &t) == AES_MASKED_OK);
            TASK_CHECK((r[0] ^ r[1]) == ref_mul((uint8_t)x, (uint8_t)(x ^ 0x99)));
        }
    }
    /* Public vector used by the fixed consumer: 0x53 * 0xca = 1. */
    uint8_t a[2] = {0xa7, 0xf4}, b[2] = {0x19, 0xd3}, p[2];
    TASK_CHECK(AES_masked_multiply(p, a, b, tape_cb, &t) == AES_MASKED_OK);
    TASK_CHECK((p[0] ^ p[1]) == 1);
    return 0;
}

/* Distribution check on real internal probes: enumerate one fresh mask byte
 * exhaustively and require a uniform histogram, identical across secrets. */
static int case_probe_distribution(void)
{
    static const uint8_t secrets_x[] = {0x00, 0x53, 0xff};
    static const uint8_t secrets_y[] = {0x00, 0xca, 0x01};
    unsigned hist[3][256];
    unsigned k, v;

    /* Multiply: the fold mask r is rv[2] inside the 3-byte request. */
    for (k = 0; k < 3; ++k) {
        uint8_t x = secrets_x[k], y = secrets_y[k];
        memset(hist[k], 0, sizeof hist[k]);
        for (v = 0; v < 256; ++v) {
            struct enum_rng e;
            uint8_t a[2] = {0x11, (uint8_t)(x ^ 0x11)};
            uint8_t b[2] = {0x11, (uint8_t)(y ^ 0x11)}; /* shared mask */
            uint8_t o[2];
            enum_init(&e, 2, (uint8_t)v);
            obs_clear();
            TASK_CHECK(AES_masked_multiply(o, a, b, enum_cb, &e) == AES_MASKED_OK);
            TASK_CHECK(obs_count_site(SITE_MULT_TMP) >= 7);
            TASK_CHECK(obs_count_site(SITE_MULT_OUT) == 2);
            /* Probe the actual output-share 0 intermediate observed inside. */
            int found = 0;
            for (size_t i = 0; i < obs_count; ++i)
                if (obs_log[i].site == SITE_MULT_OUT && obs_log[i].share == 0) {
                    ++hist[k][obs_log[i].value]; found = 1;
                }
            TASK_CHECK(found);
        }
        for (v = 0; v < 256; ++v) TASK_CHECK(hist[k][v] == 1); /* exact uniform */
    }
    for (v = 0; v < 256; ++v)
        TASK_CHECK(hist[0][v] == hist[1][v] && hist[1][v] == hist[2][v]);

    /* Subbyte: the last multiplication's fold mask is rv[11] of 12 bytes. */
    for (k = 0; k < 3; ++k) {
        uint8_t x = secrets_x[k];
        memset(hist[k], 0, sizeof hist[k]);
        for (v = 0; v < 256; ++v) {
            struct enum_rng e;
            uint8_t in[2] = {0x7a, (uint8_t)(x ^ 0x7a)}, o[2];
            enum_init(&e, 11, (uint8_t)v);
            obs_clear();
            TASK_CHECK(AES_masked_subbyte(o, in, enum_cb, &e) == AES_MASKED_OK);
            TASK_CHECK((o[0] ^ o[1]) == ref_sbox[x]);
            int found = 0;
            for (size_t i = 0; i < obs_count; ++i)
                if (obs_log[i].site == SITE_SUB_OUT && obs_log[i].share == 0) {
                    ++hist[k][obs_log[i].value]; found = 1;
                }
            TASK_CHECK(found);
        }
        for (v = 0; v < 256; ++v) TASK_CHECK(hist[k][v] == 1);
    }
    for (v = 0; v < 256; ++v)
        TASK_CHECK(hist[0][v] == hist[1][v] && hist[1][v] == hist[2][v]);

    /* A long independent-stream run must keep every bin populated; loose
     * bounds intentionally, this complements rather than replaces the exact
     * enumeration above. */
    struct tape t;
    unsigned pool[256];
    uint32_t mask_rng = 0x55aa1234u;
    tape_init(&t, 0xabcdef);
    memset(pool, 0, sizeof pool);
    for (unsigned trial = 0; trial < 4096; ++trial) {
        /* Independent pseudo-random input masks so the marginal-uniformity
         * premise actually holds for these raw-share probes. */
        uint32_t z = mask_rng;
        z ^= z << 13; z ^= z >> 17; z ^= z << 5;
        mask_rng = z;
        uint8_t m = (uint8_t)(z >> 24);
        uint8_t in[2] = {m, (uint8_t)(0x53 ^ m)};
        uint8_t o[2];
        obs_clear();   /* keep only the current call's probes in the log */
        TASK_CHECK(AES_masked_subbyte(o, in, tape_cb, &t) == AES_MASKED_OK);
        for (size_t i = 0; i < obs_count; ++i)
            if (obs_log[i].site == SITE_SUB_TMP) ++pool[obs_log[i].value];
    }
    for (v = 0; v < 256; ++v) TASK_CHECK(pool[v] > 50);
    return 0;
}

/* ================================================================== */
/* schedule group                                                      */
/* ================================================================== */
static int case_schedule_reference(void)
{
    struct tape t;
    struct AES_masked_ctx c;
    struct AES_ctx ref;
    tape_init(&t, 5);
    TASK_CHECK(AES_masked_init(&c, fips_key, fips_iv, tape_cb, &t) == AES_MASKED_OK);
    TASK_CHECK(c.ready == 1 && c.used == 16);
    TASK_CHECK(t.nlen == 1 && t.lengths[0] == 496);
    AES_init_ctx(&ref, fips_key);
    for (int i = 0; i < 176; ++i)
        TASK_CHECK((c.round_key[0][i] ^ c.round_key[1][i]) == ref.RoundKey[i]);
    /* Persisted cache starts as two shares of logical zero. */
    for (int i = 0; i < 16; ++i)
        TASK_CHECK((c.stream[0][i] ^ c.stream[1][i]) == 0);
    AES_masked_clear(&c);
    TASK_CHECK(c.ready == 0);
    return 0;
}

static int case_tape_changes_shares_only(void)
{
    struct tape t1, t2;
    struct AES_masked_ctx c1, c2;
    int differ = 0;
    tape_init(&t1, 101);
    tape_init(&t2, 202);
    TASK_CHECK(AES_masked_init(&c1, fips_key, fips_iv, tape_cb, &t1) == AES_MASKED_OK);
    TASK_CHECK(AES_masked_init(&c2, fips_key, fips_iv, tape_cb, &t2) == AES_MASKED_OK);
    for (int i = 0; i < 176; ++i) {
        TASK_CHECK((c1.round_key[0][i] ^ c1.round_key[1][i]) ==
                   (c2.round_key[0][i] ^ c2.round_key[1][i]));
        if (c1.round_key[0][i] != c2.round_key[0][i] ||
            c1.round_key[1][i] != c2.round_key[1][i]) differ = 1;
    }
    TASK_CHECK(differ); /* physical shares move with the random tape */

    /* Trace: produced round-key shares are observable and reconstruct only
     * when both shares are combined. The task harness always builds this
     * translation unit with AES_MASKED_TRACE; the guard documents that. */
#ifdef AES_MASKED_TRACE
    obs_clear();
    struct tape t3; tape_init(&t3, 303);
    struct AES_masked_ctx c3;
    TASK_CHECK(AES_masked_init(&c3, fips_key, fips_iv, tape_cb, &t3) == AES_MASKED_OK);
    TASK_CHECK(obs_count_site(SITE_KEY_SHARE) >= 176 * 2);
    AES_masked_clear(&c3);
#endif
    AES_masked_clear(&c1);
    AES_masked_clear(&c2);
    return 0;
}

static int case_block_vector_overlap(void)
{
    struct tape t;
    struct AES_masked_ctx c;
    struct AES_ctx ref;
    uint8_t out[16];
    static const uint8_t key[16] = {0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15};
    static const uint8_t plain[16] =
        {0,0x11,0x22,0x33,0x44,0x55,0x66,0x77,0x88,0x99,0xaa,0xbb,0xcc,0xdd,0xee,0xff};
    static const uint8_t expected[16] =
        {0x69,0xc4,0xe0,0xd8,0x6a,0x7b,0x04,0x30,0xd8,0xcd,0xb7,0x80,0x70,0xb4,0xc5,0x5a};
    tape_init(&t, 7);
    TASK_CHECK(AES_masked_init(&c, key, fips_iv, tape_cb, &t) == AES_MASKED_OK);

    /* Block encryption leaves counter / used / cached stream untouched. */
    uint8_t saved_counter[16], saved_stream[32];
    memcpy(saved_counter, c.counter, 16);
    memcpy(saved_stream, c.stream, sizeof c.stream);
    TASK_CHECK(AES_masked_encrypt_block(&c, plain, out, tape_cb, &t) == AES_MASKED_OK);
    TASK_CHECK(memcmp(out, expected, 16) == 0);
    TASK_CHECK(memcmp(c.counter, saved_counter, 16) == 0);
    TASK_CHECK(memcmp(c.stream, saved_stream, sizeof c.stream) == 0);
    TASK_CHECK(c.used == 16);

    /* In-place overlap. */
    uint8_t buf[16];
    memcpy(buf, plain, 16);
    TASK_CHECK(AES_masked_encrypt_block(&c, buf, buf, tape_cb, &t) == AES_MASKED_OK);
    TASK_CHECK(memcmp(buf, expected, 16) == 0);

    /* Cross-check against the scalar reference ECB on the same key. */
    AES_init_ctx(&ref, key);
    uint8_t refbuf[16]; memcpy(refbuf, plain, 16);
    AES_ECB_encrypt(&ref, refbuf);
    TASK_CHECK(memcmp(refbuf, out, 16) == 0);
    AES_masked_clear(&c);
    return 0;
}

/* ================================================================== */
/* stream group                                                        */
/* ================================================================== */
static void ref_ctr(const uint8_t *key, const uint8_t *iv,
                    const uint8_t *in, uint8_t *out, size_t n)
{
    struct AES_ctx r;
    memcpy(out, in, n);
    AES_init_ctx_iv(&r, key, iv);
    AES_CTR_xcrypt_buffer(&r, out, n);
}

static int case_ctr_splits(void)
{
    struct tape ta, tb;
    struct AES_masked_ctx whole, split;
    uint8_t ref[32], a[32], b[32];
    tape_init(&ta, 1); tape_init(&tb, 2);
    TASK_CHECK(AES_masked_init(&whole, fips_key, fips_iv, tape_cb, &ta) == AES_MASKED_OK);
    TASK_CHECK(AES_masked_init(&split, fips_key, fips_iv, tape_cb, &tb) == AES_MASKED_OK);

    ref_ctr(fips_key, fips_iv, fips_plain, ref, 32);
    memcpy(a, fips_plain, 32); memcpy(b, fips_plain, 32);
    TASK_CHECK(AES_masked_ctr_xcrypt(&whole, a, 32, tape_cb, &ta) == AES_MASKED_OK);
    TASK_CHECK(memcmp(a, fips_ct, 32) == 0 && memcmp(a, ref, 32) == 0);

    /* Split 1,15,16 exactly as the fixed consumer exercises. */
    TASK_CHECK(AES_masked_ctr_xcrypt(&split, b, 1, tape_cb, &tb) == AES_MASKED_OK);
    TASK_CHECK(split.used == 1);
    TASK_CHECK(AES_masked_ctr_xcrypt(&split, b + 1, 15, tape_cb, &tb) == AES_MASKED_OK);
    TASK_CHECK(split.used == 16);
    TASK_CHECK(AES_masked_ctr_xcrypt(&split, b + 16, 16, tape_cb, &tb) == AES_MASKED_OK);
    TASK_CHECK(memcmp(b, a, 32) == 0);
    TASK_CHECK(split.used == whole.used);
    TASK_CHECK(memcmp(split.counter, whole.counter, 16) == 0);

    /* More split shapes, including cross-block boundaries. */
    static const size_t shapes[][4] = {
        {20, 12, 0, 0}, {7, 25, 0, 0}, {16, 16, 0, 0}, {3, 5, 11, 13}
    };
    for (size_t s = 0; s < sizeof shapes / sizeof shapes[0]; ++s) {
        struct tape ts; tape_init(&ts, (uint32_t)(100 + s));
        struct AES_masked_ctx c;
        uint8_t out[32]; memcpy(out, fips_plain, 32);
        TASK_CHECK(AES_masked_init(&c, fips_key, fips_iv, tape_cb, &ts) == AES_MASKED_OK);
        size_t off = 0;
        for (int k = 0; k < 4 && shapes[s][k]; ++k) {
            TASK_CHECK(AES_masked_ctr_xcrypt(&c, out + off, shapes[s][k],
                                             tape_cb, &ts) == AES_MASKED_OK);
            off += shapes[s][k];
        }
        TASK_CHECK(off == 32);
        TASK_CHECK(memcmp(out, ref, 32) == 0);
        TASK_CHECK(memcmp(c.counter, whole.counter, 16) == 0);
        TASK_CHECK(c.used == 16);
        AES_masked_clear(&c);
    }
    AES_masked_clear(&whole); AES_masked_clear(&split);
    return 0;
}

static int case_ctr_cache_carry(void)
{
    struct tape t;
    struct AES_masked_ctx c;
    uint8_t buf[32];
    tape_init(&t, 99);
    TASK_CHECK(AES_masked_init(&c, fips_key, fips_iv, tape_cb, &t) == AES_MASKED_OK);
    memcpy(buf, fips_plain, 32);

    /* First call generates one block; the next call only consumes the cache,
     * so no further 1936-byte block request may appear. */
    size_t before = t.nlen;
    TASK_CHECK(AES_masked_ctr_xcrypt(&c, buf, 1, tape_cb, &t) == AES_MASKED_OK);
    size_t block_requests = 0;
    for (size_t i = before; i < t.nlen; ++i)
        if (t.lengths[i] == 1936) ++block_requests;
    TASK_CHECK(block_requests == 1);
    TASK_CHECK(c.used == 1);

    before = t.nlen;
    TASK_CHECK(AES_masked_ctr_xcrypt(&c, buf + 1, 5, tape_cb, &t) == AES_MASKED_OK);
    for (size_t i = before; i < t.nlen; ++i)
        TASK_CHECK(t.lengths[i] != 1936);       /* cache only, plus 192 refresh */
    TASK_CHECK(c.used == 6);
    /* Persistent stream still holds two shares of the live keystream. */
    int nonzero_share = 0;
    for (int i = 0; i < 16; ++i)
        if (c.stream[0][i] || c.stream[1][i]) nonzero_share = 1;
    TASK_CHECK(nonzero_share);

    /* Counter carry: IV ending in ff ff wraps through 00 00. */
    struct tape t2; tape_init(&t2, 77);
    struct AES_masked_ctx d;
    uint8_t iv[16]; memset(iv, 0xff, 16);
    TASK_CHECK(AES_masked_init(&d, fips_key, iv, tape_cb, &t2) == AES_MASKED_OK);
    uint8_t carry_buf[32], carry_ref[32];
    memset(carry_buf, 0x42, 32);
    ref_ctr(fips_key, iv, carry_buf, carry_ref, 32);
    TASK_CHECK(AES_masked_ctr_xcrypt(&d, carry_buf, 32, tape_cb, &t2) == AES_MASKED_OK);
    TASK_CHECK(memcmp(carry_buf, carry_ref, 32) == 0);
    for (int i = 0; i < 14; ++i) TASK_CHECK(d.counter[i] == 0);
    TASK_CHECK(d.counter[14] == 0x00 && d.counter[15] == 0x01);
    AES_masked_clear(&c); AES_masked_clear(&d);
    return 0;
}

static int case_ctr_zero_and_max(void)
{
    struct tape t;
    struct AES_masked_ctx c;
    tape_init(&t, 13);
    TASK_CHECK(AES_masked_init(&c, fips_key, fips_iv, tape_cb, &t) == AES_MASKED_OK);

    /* Zero-length CTR: no randomness, context byte-identical, NULL allowed. */
    size_t calls = t.calls, nlen = t.nlen;
    unsigned char before[sizeof c];
    memcpy(before, &c, sizeof c);
    TASK_CHECK(AES_masked_ctr_xcrypt(&c, 0, 0, tape_cb, &t) == AES_MASKED_OK);
    TASK_CHECK(t.calls == calls && t.nlen == nlen);
    TASK_CHECK(memcmp(before, &c, sizeof c) == 0);

    /* Maximum public length against the scalar reference. */
    uint8_t *big = malloc(4096), *ref = malloc(4096);
    TASK_CHECK(big != 0 && ref != 0);
    for (int i = 0; i < 4096; ++i) big[i] = (uint8_t)(i * 31 + 7);
    ref_ctr(fips_key, fips_iv, big, ref, 4096);
    TASK_CHECK(AES_masked_ctr_xcrypt(&c, big, 4096, tape_cb, &t) == AES_MASKED_OK);
    TASK_CHECK(memcmp(big, ref, 4096) == 0);
    TASK_CHECK(c.used == 16);
    for (int i = 0; i < 14; ++i) TASK_CHECK(c.counter[i] == fips_iv[i]);
    TASK_CHECK(c.counter[14] == (uint8_t)(fips_iv[14] + 1)); /* 256 blocks */
    free(big); free(ref);
    AES_masked_clear(&c);
    return 0;
}

/* ================================================================== */
/* failure group                                                       */
/* ================================================================== */
static int ctx_all_zero(const struct AES_masked_ctx *c)
{
    unsigned char z[sizeof *c];
    memset(z, 0, sizeof z);
    return memcmp(c, z, sizeof z) == 0;
}

static int case_failures_block_init(void)
{
    struct tape t;
    struct AES_masked_ctx c;
    uint8_t garbage[sizeof c];
    memset(garbage, 0xa5, sizeof garbage);
    memcpy(&c, garbage, sizeof c);

    /* RNG failure during init: nothing published, whole context zeroed. */
    tape_init(&t, 1); t.fail_at = 0;
    TASK_CHECK(AES_masked_init(&c, fips_key, fips_iv, tape_cb, &t) == AES_MASKED_RANDOM);
    TASK_CHECK(ctx_all_zero(&c));
    uint8_t out[16]; memset(out, 0x33, 16);
    tape_init(&t, 2);
    TASK_CHECK(AES_masked_encrypt_block(&c, fips_plain, out, tape_cb, &t) == AES_MASKED_STATE);
    TASK_CHECK(AES_masked_ctr_xcrypt(&c, out, 16, tape_cb, &t) == AES_MASKED_STATE);
    for (int i = 0; i < 16; ++i) TASK_CHECK(out[i] == 0x33);

    /* Re-initialization restores service. */
    tape_init(&t, 3);
    TASK_CHECK(AES_masked_init(&c, fips_key, fips_iv, tape_cb, &t) == AES_MASKED_OK);
    TASK_CHECK(c.ready == 1);
    TASK_CHECK(AES_masked_encrypt_block(&c, fips_plain, out, tape_cb, &t) == AES_MASKED_OK);
    {
        struct AES_ctx ecb;
        uint8_t expect[16];
        memcpy(expect, fips_plain, 16);
        AES_init_ctx(&ecb, fips_key);
        AES_ECB_encrypt(&ecb, expect);
        TASK_CHECK(memcmp(out, expect, 16) == 0);
    }
    AES_masked_clear(&c);

    /* Block failures at the key refresh and at the round request. */
    static const int fail_points[] = {0, 1};
    for (size_t k = 0; k < 2; ++k) {
        struct tape u;
        struct AES_masked_ctx d;
        uint8_t blk[16];
        tape_init(&u, 11);
        TASK_CHECK(AES_masked_init(&d, fips_key, fips_iv, tape_cb, &u) == AES_MASKED_OK);
        memset(blk, 0x77, 16);
        tape_init(&u, 12); u.fail_at = fail_points[k];
        TASK_CHECK(AES_masked_encrypt_block(&d, fips_plain, blk, tape_cb, &u)
                   == AES_MASKED_RANDOM);
        for (int i = 0; i < 16; ++i) TASK_CHECK(blk[i] == 0x77);
        TASK_CHECK(ctx_all_zero(&d));
        TASK_CHECK(AES_masked_encrypt_block(&d, fips_plain, blk, tape_cb, &u)
                   == AES_MASKED_STATE);
    }
    return 0;
}

static int case_failures_ctr_atomic(void)
{
    /* Failure during the second generated block, after one block succeeded:
     * the caller buffer must stay byte-identical and the context is wiped. */
    static const size_t lens[] = {17, 32, 64};
    for (size_t k = 0; k < 3; ++k) {
        struct tape t;
        struct AES_masked_ctx c;
        size_t n = lens[k];
        uint8_t *buf = malloc(n), *saved = malloc(n);
        TASK_CHECK(buf && saved);
        for (size_t i = 0; i < n; ++i) buf[i] = saved[i] = (uint8_t)(i + 1);
        tape_init(&t, 41);
        TASK_CHECK(AES_masked_init(&c, fips_key, fips_iv, tape_cb, &t) == AES_MASKED_OK);
        /* request 0 = refresh, 1 = first block, fail at the second block. */
        tape_init(&t, 42); t.fail_at = 2;
        TASK_CHECK(AES_masked_ctr_xcrypt(&c, buf, n, tape_cb, &t) == AES_MASKED_RANDOM);
        TASK_CHECK(memcmp(buf, saved, n) == 0);
        TASK_CHECK(ctx_all_zero(&c));
        TASK_CHECK(AES_masked_ctr_xcrypt(&c, buf, n, tape_cb, &t) == AES_MASKED_STATE);

        /* Recovery: re-init, same logical ciphertext as a fresh reference. */
        tape_init(&t, 43);
        TASK_CHECK(AES_masked_init(&c, fips_key, fips_iv, tape_cb, &t) == AES_MASKED_OK);
        TASK_CHECK(AES_masked_ctr_xcrypt(&c, buf, n, tape_cb, &t) == AES_MASKED_OK);
        uint8_t *ref = malloc(n);
        TASK_CHECK(ref != 0);
        ref_ctr(fips_key, fips_iv, saved, ref, n);
        TASK_CHECK(memcmp(buf, ref, n) == 0);
        free(buf); free(saved); free(ref);
        AES_masked_clear(&c);
    }

    /* Refresh failure on a call consuming only cached bytes. */
    struct tape t;
    struct AES_masked_ctx c;
    uint8_t small[8];
    tape_init(&t, 51);
    TASK_CHECK(AES_masked_init(&c, fips_key, fips_iv, tape_cb, &t) == AES_MASKED_OK);
    TASK_CHECK(AES_masked_ctr_xcrypt(&c, small, 2, tape_cb, &t) == AES_MASKED_OK);
    memset(small, 0x5a, sizeof small);
    tape_init(&t, 52); t.fail_at = 0;   /* next call: persistent refresh first */
    TASK_CHECK(AES_masked_ctr_xcrypt(&c, small, 3, tape_cb, &t) == AES_MASKED_RANDOM);
    for (size_t i = 0; i < sizeof small; ++i) TASK_CHECK(small[i] == 0x5a);
    TASK_CHECK(ctx_all_zero(&c));
    AES_masked_clear(&c);
    return 0;
}

static int case_param_and_traces(void)
{
    struct tape t1, t2;
    struct AES_masked_ctx c1, c2;
    static const uint8_t key2[16] =
        {0x30,0x31,0x32,0x33,0x34,0x35,0x36,0x37,0x38,0x39,0x3a,0x3b,0x3c,0x3d,0x3e,0x3f};
    uint8_t buf[64];
    tape_init(&t1, 61); tape_init(&t2, 62);
    TASK_CHECK(AES_masked_init(&c1, fips_key, fips_iv, tape_cb, &t1) == AES_MASKED_OK);
    TASK_CHECK(AES_masked_init(&c2, key2, fips_iv, tape_cb, &t2) == AES_MASKED_OK);

    /* Public parameter errors: no randomness drawn, nothing changed. */
    size_t base1 = t1.nlen;
    memset(buf, 0x24, sizeof buf);
    TASK_CHECK(AES_masked_ctr_xcrypt(0, buf, 16, tape_cb, &t1) == AES_MASKED_PARAM);
    TASK_CHECK(AES_masked_ctr_xcrypt(&c1, 0, 16, tape_cb, &t1) == AES_MASKED_PARAM);
    TASK_CHECK(AES_masked_ctr_xcrypt(&c1, buf, 4097, tape_cb, &t1) == AES_MASKED_PARAM);
    TASK_CHECK(AES_masked_encrypt_block(0, buf, buf, tape_cb, &t1) == AES_MASKED_PARAM);
    TASK_CHECK(AES_masked_encrypt_block(&c1, 0, buf, tape_cb, &t1) == AES_MASKED_PARAM);
    TASK_CHECK(AES_masked_encrypt_block(&c1, buf, 0, tape_cb, &t1) == AES_MASKED_PARAM);
    TASK_CHECK(AES_masked_init(0, fips_key, fips_iv, tape_cb, &t1) == AES_MASKED_PARAM);
    uint8_t g[2], h[2];
    TASK_CHECK(AES_masked_multiply(0, g, h, tape_cb, &t1) == AES_MASKED_PARAM);
    TASK_CHECK(AES_masked_subbyte(g, 0, tape_cb, &t1) == AES_MASKED_PARAM);
    TASK_CHECK(t1.nlen == base1);
    for (size_t i = 0; i < sizeof buf; ++i) TASK_CHECK(buf[i] == 0x24);

    /* Request shapes depend only on public call shape, never the secret:
     * identical length traces for two different keys. */
    tape_init(&t1, 71); tape_init(&t2, 72);
    TASK_CHECK(AES_masked_init(&c1, fips_key, fips_iv, tape_cb, &t1) == AES_MASKED_OK);
    TASK_CHECK(AES_masked_init(&c2, key2, fips_iv, tape_cb, &t2) == AES_MASKED_OK);
    TASK_CHECK(AES_masked_encrypt_block(&c1, buf, buf, tape_cb, &t1) == AES_MASKED_OK);
    TASK_CHECK(AES_masked_encrypt_block(&c2, buf, buf, tape_cb, &t2) == AES_MASKED_OK);
    TASK_CHECK(AES_masked_ctr_xcrypt(&c1, buf, 20, tape_cb, &t1) == AES_MASKED_OK);
    TASK_CHECK(AES_masked_ctr_xcrypt(&c2, buf, 20, tape_cb, &t2) == AES_MASKED_OK);
    TASK_CHECK(AES_masked_ctr_xcrypt(&c1, buf, 5, tape_cb, &t1) == AES_MASKED_OK);
    TASK_CHECK(AES_masked_ctr_xcrypt(&c2, buf, 5, tape_cb, &t2) == AES_MASKED_OK);
    TASK_CHECK(t1.nlen == t2.nlen);
    TASK_CHECK(memcmp(t1.lengths, t2.lengths, t1.nlen * sizeof(size_t)) == 0);

    /* clear(NULL) is a no-op. */
    AES_masked_clear(0);
    AES_masked_clear(&c1); AES_masked_clear(&c2);
    TASK_CHECK(ctx_all_zero(&c1) && ctx_all_zero(&c2));
    return 0;
}

const struct task_case task_cases[] = {
    {"nonlinear", "subbyte_all_encodings", case_subbyte_all},
    {"nonlinear", "multiply_correlated_inputs", case_multiply_correlated},
    {"nonlinear", "probe_mask_byte_distribution", case_probe_distribution},
    {"schedule", "schedule_matches_reference", case_schedule_reference},
    {"schedule", "tape_changes_shares_not_logic", case_tape_changes_shares_only},
    {"schedule", "block_vector_and_overlap", case_block_vector_overlap},
    {"stream", "ctr_vectors_and_splits", case_ctr_splits},
    {"stream", "cache_only_and_counter_carry", case_ctr_cache_carry},
    {"stream", "zero_length_and_4096", case_ctr_zero_and_max},
    {"failure", "init_and_block_rng_failures", case_failures_block_init},
    {"failure", "ctr_failure_atomic_and_recovery", case_failures_ctr_atomic},
    {"failure", "param_errors_and_request_traces", case_param_and_traces}
};
const size_t task_case_count = sizeof task_cases / sizeof task_cases[0];

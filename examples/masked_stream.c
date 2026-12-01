/*
 * Local demonstration of the first-order masked AES128 CTR path.
 *
 * The entropy source is a deterministic in-process tape used solely as a
 * fixture for this demo; production deployments must supply real entropy via
 * the AES_masked_random callback. The scalar tiny-AES routines are used only
 * as an independent reference for the expected public ciphertext; the masked
 * production path never calls them.
 */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "aes.h"
#include "masked/aes_masked.h"

#define LEN 40

struct demo_rng {
    uint32_t s;
    int fail_at;      /* request index that fails, -1 to never fail */
    int calls;
};

static int demo_random(void *user, uint8_t *out, size_t n)
{
    struct demo_rng *r = user;
    if (r->fail_at == r->calls) {
        ++r->calls;
        return 0;      /* contract: an arbitrary prefix may have been written */
    }
    ++r->calls;
    while (n--) {
        uint32_t x = r->s;
        x ^= x << 13; x ^= x >> 17; x ^= x << 5;
        r->s = x;
        *out++ = (uint8_t)(x >> 24);
    }
    return 1;
}

static void reference_ctr(const uint8_t *key, const uint8_t *iv,
                          const uint8_t *in, uint8_t *out, size_t n)
{
    struct AES_ctx ref;
    memcpy(out, in, n);
    AES_init_ctx_iv(&ref, key, iv);
    AES_CTR_xcrypt_buffer(&ref, out, n);
}

int main(void)
{
    static const uint8_t key[16] =
        {0x2b,0x7e,0x15,0x16,0x28,0xae,0xd2,0xa6,0xab,0xf7,0x15,0x88,0x09,0xcf,0x4f,0x3c};
    static const uint8_t iv[16] =
        {0xf0,0xf1,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,0xf9,0xfa,0xfb,0xfc,0xfd,0xfe,0xff};
    uint8_t plain[LEN], expect[LEN];
    uint8_t whole[LEN], frag[LEN];
    uint8_t saved[LEN], victim[LEN];
    struct demo_rng rng;
    struct AES_masked_ctx ctx;
    int ok_split = 0, ok_atomic = 0, ok_recovered = 0;
    size_t i;

    for (i = 0; i < LEN; ++i) plain[i] = (uint8_t)(0x40 + (i * 7) % 0x40);
    reference_ctr(key, iv, plain, expect, LEN);

    /* One-shot CTR over a length that spans blocks and leaves a partial tail. */
    rng = (struct demo_rng){0x9e3779b9u, -1, 0};
    if (AES_masked_init(&ctx, key, iv, demo_random, &rng) != AES_MASKED_OK) return 1;
    memcpy(whole, plain, LEN);
    if (AES_masked_ctr_xcrypt(&ctx, whole, LEN, demo_random, &rng) != AES_MASKED_OK)
        return 2;
    if (memcmp(whole, expect, LEN) != 0) return 3;
    AES_masked_clear(&ctx);

    /* Same logical operation through arbitrary fragments, fresh entropy. */
    rng = (struct demo_rng){0x12345678u, -1, 0};
    if (AES_masked_init(&ctx, key, iv, demo_random, &rng) != AES_MASKED_OK) return 4;
    memcpy(frag, plain, LEN);
    static const size_t pieces[] = {5, 11, 16, 8};
    size_t off = 0;
    for (size_t k = 0; k < sizeof pieces / sizeof pieces[0]; ++k) {
        if (AES_masked_ctr_xcrypt(&ctx, frag + off, pieces[k],
                                  demo_random, &rng) != AES_MASKED_OK)
            return 5;
        off += pieces[k];
    }
    if (off == LEN && memcmp(frag, whole, LEN) == 0 &&
        memcmp(frag, expect, LEN) == 0)
        ok_split = 1;
    AES_masked_clear(&ctx);

    /* RNG failure inside the second generated block: not one output byte may
     * be published, the context is wiped and further calls are rejected. */
    rng = (struct demo_rng){0xdeadbeefu, -1, 0};
    if (AES_masked_init(&ctx, key, iv, demo_random, &rng) != AES_MASKED_OK) return 6;
    memcpy(victim, plain, LEN);
    memcpy(saved, plain, LEN);
    rng.fail_at = 3; /* 0 init, 1 key refresh, 2 first block, 3 second block */
    int rc = AES_masked_ctr_xcrypt(&ctx, victim, 32, demo_random, &rng);
    unsigned char zeros[sizeof ctx];
    memset(zeros, 0, sizeof zeros);
    if (rc == AES_MASKED_RANDOM &&
        memcmp(victim, saved, LEN) == 0 &&
        memcmp(&ctx, zeros, sizeof ctx) == 0 &&
        AES_masked_ctr_xcrypt(&ctx, victim, 16, demo_random, &rng)
            == AES_MASKED_STATE)
        ok_atomic = 1;

    /* Re-initialization restores service with the same public ciphertext. */
    rng = (struct demo_rng){0x0badf00du, -1, 0};
    if (AES_masked_init(&ctx, key, iv, demo_random, &rng) == AES_MASKED_OK) {
        uint8_t recovered[LEN];
        memcpy(recovered, plain, LEN);
        if (AES_masked_ctr_xcrypt(&ctx, recovered, LEN,
                                  demo_random, &rng) == AES_MASKED_OK &&
            memcmp(recovered, expect, LEN) == 0)
            ok_recovered = 1;
    }
    AES_masked_clear(&ctx);

    printf("MASKED_DEMO ctr_split_equal=%d rng_failure_atomic=%d recovered=%d\n",
           ok_split, ok_atomic, ok_recovered);
    return (ok_split && ok_atomic && ok_recovered) ? 0 : 7;
}

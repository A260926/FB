/* Standalone exhaustive-ish exercise of fec.c under sanitizers. */
#include "fec.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>

static __thread unsigned rng_state = 0x12345678u;
static unsigned xr(void) {
    unsigned x = rng_state;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    rng_state = x;
    return x;
}

static void one_case(unsigned short k, unsigned short m, size_t sz) {
    size_t i, j;
    gf **prim = malloc(k * sizeof(gf*));
    for (i = 0; i < k; i++) {
        prim[i] = malloc(sz ? sz : 1);
        for (j = 0; j < sz; j++) prim[i][j] = (gf)xr();
    }
    fec_t *enc = fec_new(k, m);
    gf **shares = malloc(m * sizeof(gf*));
    unsigned *nums = malloc((m - k) * sizeof(unsigned));
    for (i = 0; i < (size_t)(m - k); i++) nums[i] = (unsigned)(k + i);
    for (i = 0; i < (size_t)k; i++) shares[i] = prim[i];
    for (i = 0; i < (size_t)(m - k); i++) {
        shares[k + i] = malloc(sz ? sz : 1);
    }
    if (m - k > 0)
        fec_encode(enc, (const gf**)prim, &shares[k], nums, m - k, sz);

    /* single-share encode path (rebuild style) */
    if (m - k > 0) {
        gf *one = malloc(sz ? sz : 1);
        gf *outp[1] = {one};
        unsigned picknum = k + (xr() % (m - k));
        fec_encode(enc, (const gf**)prim, outp, &picknum, 1, sz);
        assert(memcmp(one, shares[picknum], sz) == 0);
        free(one);
    }

    /* decode from k arbitrary shares; lay them out the way the Python
       Decoder does before calling fec_decode: a primary block with number i
       goes to slot i, check blocks fill the remaining slots. */
    fec_t *dec = fec_new(k, m);
    unsigned *idx = calloc(k, sizeof(unsigned));
    const gf **inpkts = calloc(k, sizeof(gf*));
    gf **outpkts = malloc(k * sizeof(gf*));
    unsigned char *chosen = calloc(m, 1);
    unsigned picked[256];
    for (i = 0; i < k; ) {
        unsigned cand = xr() % m;
        if (!chosen[cand]) { chosen[cand] = 1; picked[i++] = cand; }
    }
    for (i = 0; i < k; i++) idx[i] = 9999; /* marks a slot to fill with a check block */
    /* first place primary blocks at their own slots */
    for (i = 0; i < k; i++) {
        unsigned bn = picked[i];
        if (bn < k) { idx[bn] = bn; inpkts[bn] = shares[bn]; }
    }
    /* fill remaining slots with check blocks in pick order */
    unsigned slot = 0;
    for (i = 0; i < k; i++) {
        unsigned bn = picked[i];
        if (bn >= k) {
            while (idx[slot] != 9999) slot++;
            idx[slot] = bn;
            inpkts[slot] = shares[bn];
        }
    }
    for (i = 0; i < k; i++) outpkts[i] = malloc(sz ? sz : 1);
    fec_decode(dec, inpkts, outpkts, idx, sz);
    /* rows with idx[row] >= k are recovered primary block number row;
       outpkts are written sequentially in row order. */
    unsigned nextrec = 0;
    for (i = 0; i < k; i++) {
        if (idx[i] >= k) {
            assert(memcmp(outpkts[nextrec], prim[i], sz) == 0);
            nextrec++;
        }
    }
    for (i = 0; i < nextrec; i++) free(outpkts[i]);
    free(outpkts); free(inpkts); free(chosen); free(idx);
    fec_free(dec);
    for (i = 0; i < (size_t)(m - k); i++) free(shares[k + i]);
    free(nums); free(shares); fec_free(enc);
    for (i = 0; i < k; i++) free(prim[i]);
    free(prim);
}

static const size_t SIZES[] = {0,1,7,15,16,17,31,63,64,65,100,300,8192};

static void *thread_main(void *arg) {
    (void)arg;
    for (unsigned round = 0; round < 40; round++) {
        unsigned short m = 1 + xr() % 256;
        unsigned short k = 1 + xr() % m;
        size_t sz = SIZES[xr() % (sizeof(SIZES)/sizeof(SIZES[0]))];
        one_case(k, m, sz);
    }
    return NULL;
}

int main(void) {
    fec_init();
    /* deterministic boundary sweep, single-threaded */
    unsigned short m;
    for (m = 1; m <= 256; m++) {
        unsigned short ks[] = {1, m};
        unsigned extra = m > 2 ? m / 2 : 1;
        unsigned short kset[3];
        kset[0] = 1; kset[1] = extra <= m ? extra : m; kset[2] = m;
        for (int ki = 0; ki < 3; ki++) {
            unsigned short k = kset[ki];
            if (k < 1 || k > m) continue;
            for (size_t si = 0; si < sizeof(SIZES)/sizeof(SIZES[0]); si++)
                one_case(k, m, SIZES[si]);
        }
    }
    one_case(100, 255, 300);
    one_case(64, 160, 282);
    one_case(255, 256, 100);
    one_case(256, 256, 64);

    /* hammer the cache and SIMD paths from many threads at once */
    enum { NT = 12 };
    pthread_t th[NT];
    for (int t = 0; t < NT; t++) pthread_create(&th[t], NULL, thread_main, NULL);
    for (int t = 0; t < NT; t++) pthread_join(th[t], NULL);

    printf("standalone fec.c test OK\n");
    return 0;
}

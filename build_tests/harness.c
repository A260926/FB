/*
 * harness.c
 * Exhaustive adversarial block-decode harness for FSE / Huff0.
 *
 * For every business block type / public decode entry point:
 *   - compress well-formed blocks with the library's own compressors
 *   - mutate them in many ways (bit flips, header rewrites, truncation,
 *     trailing garbage, length-field corruption, small-block variants)
 *   - call the decoder with exactly the declared original size as
 *     destination capacity (and with a smaller capacity sometimes)
 *   - every write must stay inside the caller-provided buffer; on error
 *     return the library must report an error code; successes must not
 *     report a size larger than the capacity
 *   - well-formed blocks must decode byte-identically to the source
 *
 * Usage : harness [-i#] [-s#]
 *   -i# : number of rounds  (default 2000)
 *   -s# : seed              (default 1)
 */
#define FSE_STATIC_LINKING_ONLY
#define HUF_STATIC_LINKING_ONLY
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fse.h"
#include "huf.h"

#define MAXSZ  (128*1024)
#define GUARD  16

static unsigned long long g_seed;
static unsigned long long rnd64(void)
{
    g_seed ^= g_seed << 13;
    g_seed ^= g_seed >> 7;
    g_seed ^= g_seed << 17;
    return g_seed;
}
static unsigned rnd(unsigned n) { return (unsigned)(rnd64() % n); }

static void fill(unsigned char* b, size_t n, unsigned kind)
{
    size_t i;
    unsigned k = 2 + rnd(40);
    for (i = 0; i < n; i++) {
        switch (kind % 4) {
        case 0: b[i] = (unsigned char)('a' + (rnd(k) * rnd(k)) / k); break;
        case 1: b[i] = (rnd(100) < 90) ? (unsigned char)(rnd(4)) : (unsigned char)rnd(256); break;
        case 2: b[i] = (unsigned char)rnd(k); break;
        default: b[i] = (i & 1) ? (unsigned char)rnd(256) : (unsigned char)(rnd(3) * 85); break;
        }
    }
}

static unsigned long g_fail;
static unsigned long g_ok, g_rej;

static void fail(const char* what, unsigned long it)
{
    fprintf(stderr, "FAIL [%lu] %s\n", it, what);
    g_fail++;
}

/* Buffer with poisoned guard bytes after `cap`, to catch overwrite by contents check. */
static unsigned char g_out[MAXSZ + GUARD];

typedef struct {
    const char* name;
    int kind;               /* 0: FSE, 1: HUF4X1, 2: HUF4X2, 3: HUF1X1, 4: HUF1X2, 5: HUF4X_hufOnly */
    size_t (*enc)(void*, size_t, const void*, size_t);
} algo_t;

static const algo_t algos[] = {
    { "FSE_decompress",        0, NULL },
    { "HUF_decompress4X1",     1, NULL },
    { "HUF_decompress4X2",     2, NULL },
    { "HUF_decompress1X1",     3, NULL },
    { "HUF_decompress1X2",     4, NULL },
    { "HUF_decompress4X_hufOnly", 5, NULL },
};

static size_t huf4x_hufonly(void* dst, size_t dstSize, const void* src, size_t srcSize)
{
    HUF_CREATE_STATIC_DTABLEX2(dt, HUF_TABLELOG_MAX);
    return HUF_decompress4X_hufOnly(dt, dst, dstSize, src, srcSize);
}

static size_t dec_dispatch(int kind, void* dst, size_t dstSize, const void* src, size_t srcSize)
{
    switch (kind) {
    case 0: return FSE_decompress(dst, dstSize, src, srcSize);
    case 1: return HUF_decompress4X1(dst, dstSize, src, srcSize);
    case 2: return HUF_decompress4X2(dst, dstSize, src, srcSize);
    case 3: return HUF_decompress1X1(dst, dstSize, src, srcSize);
    case 4: return HUF_decompress1X2(dst, dstSize, src, srcSize);
    default: return huf4x_hufonly(dst, dstSize, src, srcSize);
    }
}

static size_t compress_block(int kind, void* c, size_t ccap, const void* src, size_t n)
{
    switch (kind) {
    case 0: return FSE_compress(c, ccap, src, n);
    case 1: case 2: return HUF_compress(c, ccap, src, n);
    case 3: case 4: return HUF_compress1X(c, ccap, src, n, 255, 11);
    default: return HUF_compress(c, ccap, src, n);
    }
}

/* simple allocator intercept counters, to measure extra heap usage per decoding call */
void* g_alloc_cur;
size_t g_alloc_size;

int main(int argc, char** argv)
{
    static unsigned char src[MAXSZ], cbuf[MAXSZ*2];
    unsigned long it, rounds = 2000, seed = 1;
    int a, k;
    for (a = 1; a < argc; a++) {
        if (!strncmp(argv[a], "-i", 2)) rounds = strtoul(argv[a]+2, NULL, 10);
        else if (!strncmp(argv[a], "-s", 2)) seed = strtoul(argv[a]+2, NULL, 10);
    }
    g_seed = seed * 2862933555777941757ULL + 3037000493ULL;
    if (!g_seed) g_seed = 1;

    for (it = 0; it < rounds; it++) {
        size_t n = 1 + rnd((it % 16 == 0) ? MAXSZ : 6000);
        unsigned kind = (unsigned)(it % 7);
        unsigned char* in;
        size_t cSize;
        int d = (int)((kind < 5) ? kind : kind - 2);   /* spread decoders */
        memset(src, 0, sizeof(src));
        fill(src, n, rnd(4));
        cSize = compress_block(d, cbuf, sizeof(cbuf), src, n);
        if (FSE_isError(cSize) || cSize <= 1 || cSize >= n) continue;   /* RLE / uncompressed blocks are not handled by the direct block decoders */

        /* 1. well-formed block must round-trip exactly */
        memset(g_out, 0xA5, n + GUARD);
        {   size_t const r = dec_dispatch(d, g_out, n, cbuf, cSize);
            if (FSE_isError(r) || r != n || memcmp(g_out, src, n)) {
                fail("round-trip mismatch", it);
                continue;
            }
        }
        g_ok++;

        /* 2. mutated blocks */
        {   int m;
            for (m = 0; m < 24; m++) {
                size_t inSize = cSize, cap = n;
                in = (unsigned char*)malloc(cSize + 64);
                memcpy(in, cbuf, cSize);
                memset(in + cSize, 0, 64);   /* trailing garbage candidate */
                switch (rnd(10)) {
                case 0: in[rnd(cSize)] ^= (unsigned char)(1u << rnd(8)); break;
                case 1: in[rnd(cSize < 8 ? cSize : 8)] = (unsigned char)rnd(256); break;
                case 2: inSize = 1 + rnd(cSize); break;
                case 3: inSize = cSize + 1 + rnd(48); break;   /* trailing garbage */
                case 4: in[rnd(cSize < 16 ? cSize : 16)] ^= 0xFF; break;
                case 5: { size_t p; for (p = 0; p < (rnd(10)?1:4); p++) in[rnd(cSize)] = (unsigned char)rnd(256); } break;
                case 6: in[0] = (unsigned char)rnd(256); break;   /* header byte */
                case 7: in[1] = (unsigned char)rnd(256); break;
                case 8: if (cSize >= 2) { in[0] = (unsigned char)rnd(256); in[1] = (unsigned char)rnd(256); } break;
                default: memset(in, (int)rnd(256), cSize); break;
                }
                if (rnd(4) == 0 && cap > 1) cap = 1 + rnd(cap);
                memset(g_out, 0xA5, cap + GUARD);
                {   size_t const r = dec_dispatch(d, g_out, cap, in, inSize);
                    size_t i;
                    for (i = cap; i < cap + GUARD; i++)
                        if (g_out[i] != 0xA5) {
                            fail("mutated: guard overwritten", it);
                            fprintf(stderr, "  d=%d n=%zu cSize=%zu cap=%zu inSize=%zu over=%zu m=%d r=%s\n",
                                    d, n, cSize, cap, inSize, i-cap, m,
                                    FSE_isError(r) ? FSE_getErrorName(r) : "none");
                            {   size_t q; fprintf(stderr, "  in=");
                                for (q = 0; q < inSize && q < 200; q++) fprintf(stderr, "%02x", in[q]);
                                fprintf(stderr, "\n"); }
                            break;
                        }
                    if (!FSE_isError(r)) { g_ok++; if (r > cap) fail("mutated: size > cap", it); }
                    else g_rej++;
                }
                free(in);
            }
        }
        /* 3. tiny blocks, capacity 1..few */
        {   int m;
            for (m = 0; m < 8; m++) {
                unsigned char tiny[64];
                size_t inSize = 1 + rnd(sizeof(tiny));
                size_t cap = 1 + rnd(8);
                size_t i;
                for (i = 0; i < sizeof(tiny); i++) tiny[i] = (unsigned char)rnd(256);
                memset(g_out, 0xA5, sizeof(g_out));
                {   size_t const r = dec_dispatch(k, g_out, cap, tiny, inSize);
                    for (i = cap; i < cap + GUARD; i++)
                        if (g_out[i] != 0xA5) { fail("tiny: guard overwritten", it); break; }
                    if (!FSE_isError(r)) { g_ok++; if (r > cap) fail("tiny: size > cap", it); }
                    else g_rej++;
                }
            }
        }
        (void)k;
    }
    printf("harness: %lu ok, %lu rejected, %lu violations\n", g_ok, g_rej, g_fail);
    return g_fail != 0;
}

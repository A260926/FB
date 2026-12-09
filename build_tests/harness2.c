/*
 * harness2.c : exhaustive adversarial block-decode harness for FSE / Huff0.
 *
 * Covers every public decoding entry point used by business code:
 *   FSE_decompress, FSE_decompress_usingDTable (via readNCount+buildDTable),
 *   HUF_decompress, HUF_decompress4X1/4X2/1X1/1X2,
 *   HUF_decompress4X_DCtx, HUF_decompress1X_DCtx,
 *   HUF_decompress4X_hufOnly (+ *usingDTable after HUF_readDTableX1/X2),
 * and the public table readers (HUF_readDTableX1/X2, HUF_readCTable,
 * FSE_readNCount, FSE_buildDTable).
 *
 * Inputs are allocated at their exact size so ASan catches out-of-bounds
 * reads as well as writes.  Output buffers carry guard bytes after the
 * caller-provided capacity.
 *
 * Usage : harness2 [-i#] [-s#]
 */
#define FSE_STATIC_LINKING_ONLY
#define HUF_STATIC_LINKING_ONLY
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fse.h"
#include "huf.h"

#define MAXSZ  (128*1024)
#define GUARD  32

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
        switch (kind % 8) {
        case 0: b[i] = (unsigned char)('a' + (rnd(k) * rnd(k)) / k); break;
        case 1: b[i] = (rnd(100) < 90) ? (unsigned char)(rnd(4)) : (unsigned char)rnd(256); break;
        case 2: b[i] = (unsigned char)rnd(k); break;
        case 3: b[i] = (i & 1) ? (unsigned char)rnd(256) : (unsigned char)(rnd(3) * 85); break;
        case 4: b[i] = (unsigned char)((i * i) >> 3); break;
        case 5: b[i] = (unsigned char)(i & 1 ? 0 : 255); break;
        case 6: b[i] = (unsigned char)rnd(256); break;
        default: b[i] = (unsigned char)(rnd(100) < 99 ? 7 : rnd(256)); break;
        }
    }
}

static unsigned long g_fail, g_ok, g_rej;
static void fail(const char* what, unsigned long it)
{
    fprintf(stderr, "FAIL [%lu] %s\n", it, what);
    g_fail++;
}

static unsigned char g_out[MAXSZ + GUARD];

/* ---- single-call dispatchers, one per public entry point ---- */
enum { D_FSE=0, D_HUF4X1, D_HUF4X2, D_HUF1X1, D_HUF1X2, D_HUF4XONLY,
       D_HUF4X_DCTX, D_HUF1X_DCTX, D_HUF4X1_DT, D_HUF4X2_DT, D_HUF4X_DT,
       D_FSE_DT, D_NB };

static size_t run_dec(int d, void* dst, size_t cap, const void* src, size_t srcSize)
{
    switch (d) {
    case D_FSE: return FSE_decompress(dst, cap, src, srcSize);
    case D_HUF4X1: return HUF_decompress4X1(dst, cap, src, srcSize);
    case D_HUF4X2: return HUF_decompress4X2(dst, cap, src, srcSize);
    case D_HUF1X1: return HUF_decompress1X1(dst, cap, src, srcSize);
    case D_HUF1X2: return HUF_decompress1X2(dst, cap, src, srcSize);
    case D_HUF4XONLY: {
        HUF_CREATE_STATIC_DTABLEX2(dt, HUF_TABLELOG_MAX);
        return HUF_decompress4X_hufOnly(dt, dst, cap, src, srcSize);
    }
    case D_HUF4X_DCTX: {
        HUF_CREATE_STATIC_DTABLEX2(dt, HUF_TABLELOG_MAX);
        return HUF_decompress4X_DCtx(dt, dst, cap, src, srcSize);
    }
    case D_HUF1X_DCTX: {
        HUF_CREATE_STATIC_DTABLEX2(dt, HUF_TABLELOG_MAX);
        return HUF_decompress1X_DCtx(dt, dst, cap, src, srcSize);
    }
    case D_HUF4X1_DT: {
        HUF_CREATE_STATIC_DTABLEX1(dt, HUF_TABLELOG_MAX);
        {   size_t const h = HUF_readDTableX1(dt, src, srcSize);
            if (HUF_isError(h)) return h;
            if (h >= srcSize) return (size_t)-FSE_error_corruption_detected;
            return HUF_decompress4X1_usingDTable(dst, cap, (const char*)src+h, srcSize-h, dt);
        }
    }
    case D_HUF4X2_DT: {
        HUF_CREATE_STATIC_DTABLEX2(dt, HUF_TABLELOG_MAX);
        {   size_t const h = HUF_readDTableX2(dt, src, srcSize);
            if (HUF_isError(h)) return h;
            if (h >= srcSize) return (size_t)-FSE_error_corruption_detected;
            return HUF_decompress4X2_usingDTable(dst, cap, (const char*)src+h, srcSize-h, dt);
        }
    }
    case D_HUF4X_DT: {
        HUF_CREATE_STATIC_DTABLEX2(dt, HUF_TABLELOG_MAX);
        {   size_t const h = HUF_readDTableX2(dt, src, srcSize);
            if (HUF_isError(h)) return h;
            if (h >= srcSize) return (size_t)-FSE_error_corruption_detected;
            return HUF_decompress4X_usingDTable(dst, cap, (const char*)src+h, srcSize-h, dt);
        }
    }
    default: {   /* D_FSE_DT */
        short norm[FSE_MAX_SYMBOL_VALUE + 1];
        unsigned maxSV = FSE_MAX_SYMBOL_VALUE, tl = 0;
        size_t ns = FSE_readNCount(norm, &maxSV, &tl, src, srcSize);
        FSE_DTable dt[FSE_DTABLE_SIZE_U32(FSE_MAX_TABLELOG)];
        if (FSE_isError(ns)) return ns;
        if (ns >= srcSize) return (size_t)-FSE_error_corruption_detected;
        {   size_t const b = FSE_buildDTable(dt, norm, maxSV, tl);
            if (FSE_isError(b)) return b;
        }
        return FSE_decompress_usingDTable(dst, cap, (const char*)src+ns, srcSize-ns, dt);
    }
    }
}

/* ---- compressors that produce blocks for each entry point ---- */
static size_t make_block(int d, void* c, size_t ccap, const void* src, size_t n)
{
    switch (d) {
    case D_FSE: case D_FSE_DT: return FSE_compress(c, ccap, src, n);
    case D_HUF1X1: case D_HUF1X2: return HUF_compress1X(c, ccap, src, n, 255, 11);
    default: return HUF_compress(c, ccap, src, n);
    }
}

/* ---- run one decode and check every invariant ---- */
static void probe(int d, unsigned long it, const unsigned char* src, size_t srcSize,
                  size_t cap, const char* tag)
{
    size_t r, i;
    if (cap > MAXSZ) return;
    memset(g_out, 0xA5, cap + GUARD);
    r = run_dec(d, g_out, cap, src, srcSize);
    for (i = cap; i < cap + GUARD; i++)
        if (g_out[i] != 0xA5) {
            fail(tag, it);
            fprintf(stderr, "  decoder=%d srcSize=%zu cap=%zu over=%zu ret=%s\n",
                    d, srcSize, cap, i - cap,
                    FSE_isError(r) ? FSE_getErrorName(r) : "success");
            break;
        }
    if (!FSE_isError(r)) {
        g_ok++;
        if (r > cap) { fail("reported size > capacity", it); }
    } else {
        g_rej++;
    }
}

/* exact-size allocation, so ASan sees any over-read */
static unsigned char* alloc_exact(const void* p, size_t n)
{
    unsigned char* b = (unsigned char*)malloc(n ? n : 1);
    if (!b) { fprintf(stderr, "oom\n"); exit(2); }
    if (n) memcpy(b, p, n);
    return b;
}

/* ---- fuzz the public header/table readers ---- */
static void fuzz_readers(unsigned long it)
{
    unsigned char hdr[300];
    size_t hs = 1 + rnd(sizeof(hdr));
    size_t i;
    for (i = 0; i < hs; i++) {
        switch (rnd(6)) {
        case 0: hdr[i] = 0; break;
        case 1: hdr[i] = 255; break;
        case 2: hdr[i] = (unsigned char)(rnd(16) << 4 | rnd(16)); break;
        default: hdr[i] = (unsigned char)rnd(256); break;
        }
    }
    {   short norm[FSE_MAX_SYMBOL_VALUE + 1];
        unsigned maxSV = FSE_MAX_SYMBOL_VALUE, tl = 0;
        size_t r = FSE_readNCount(norm, &maxSV, &tl, hdr, hs);
        if (!FSE_isError(r)) {
            FSE_DTable dt[FSE_DTABLE_SIZE_U32(FSE_MAX_TABLELOG)];
            size_t b = FSE_buildDTable(dt, norm, maxSV, tl);
            if (b && !FSE_isError(b)) fail("buildDTable bad return", it);
        }
    }
    {   BYTE weights[HUF_SYMBOLVALUE_MAX + 1];
        U32 rank[HUF_TABLELOG_MAX + 8];
        U32 nb = 0, tl = 0;
        size_t r = HUF_readStats(weights, HUF_SYMBOLVALUE_MAX + 1, rank, &nb, &tl, hdr, hs);
        (void)r;
    }
    {   HUF_CREATE_STATIC_DTABLEX1(dt, HUF_TABLELOG_MAX);
        (void)HUF_readDTableX1(dt, hdr, hs);
    }
    {   HUF_CREATE_STATIC_DTABLEX2(dt, HUF_TABLELOG_MAX);
        (void)HUF_readDTableX2(dt, hdr, hs);
    }
    {   HUF_CREATE_STATIC_CTABLE(ct, HUF_SYMBOLVALUE_MAX);
        unsigned maxSV = HUF_SYMBOLVALUE_MAX, zero = 0;
        (void)HUF_readCTable(ct, &maxSV, hdr, hs, &zero);
    }
}

int main(int argc, char** argv)
{
    static unsigned char src[MAXSZ], cbuf[MAXSZ*2], inbuf[MAXSZ*2 + 64];
    unsigned long it, rounds = 3000, seed = 1;
    int a, d;
    for (a = 1; a < argc; a++) {
        if (!strncmp(argv[a], "-i", 2)) rounds = strtoul(argv[a]+2, NULL, 10);
        else if (!strncmp(argv[a], "-s", 2)) seed = strtoul(argv[a]+2, NULL, 10);
    }
    g_seed = seed * 2862933555777941757ULL + 3037000493ULL;
    if (!g_seed) g_seed = 1;

    for (it = 0; it < rounds; it++) {
        size_t n = 1 + rnd((it % 16 == 0) ? MAXSZ : 6000);
        int da = (int)(it % 3) ? (int)(it % D_NB) : (int)(it % 5);
        size_t cSize;
        int m;
        fill(src, n, rnd(8));
        cSize = make_block(da, cbuf, sizeof(cbuf), src, n);
        if (FSE_isError(cSize) || cSize <= 1 || cSize >= n) continue;

        /* 1. well-formed block, capacity == declared original size */
        probe(da, it, cbuf, cSize, n, "round-trip");
        if (g_fail) {
            fprintf(stderr, "  (round-trip failed, decoder %d, n=%zu cSize=%zu)\n", da, n, cSize);
            continue;
        }

        /* 2. mutated / truncated / extended blocks, exact-size inputs */
        for (m = 0; m < 32; m++) {
            size_t inSize = cSize, cap = n, i;
            unsigned char* in;
            memcpy(inbuf, cbuf, cSize);
            memset(inbuf + cSize, 0, 64);
            switch (rnd(12)) {
            case 0: inbuf[rnd((unsigned)cSize)] ^= (unsigned char)(1u << rnd(8)); break;
            case 1: inbuf[rnd((unsigned)(cSize < 8 ? cSize : 8))] = (unsigned char)rnd(256); break;
            case 2: inSize = 1 + rnd((unsigned)cSize); break;
            case 3: inSize = cSize + 1 + rnd(48); break;      /* trailing garbage */
            case 4: inbuf[rnd((unsigned)(cSize < 16 ? cSize : 16))] ^= 0xFF; break;
            case 5: for (i = 0; i < (rnd(10) ? 1 : 4); i++) inbuf[rnd((unsigned)cSize)] = (unsigned char)rnd(256); break;
            case 6: inbuf[0] = (unsigned char)rnd(256); break; /* header byte */
            case 7: inbuf[1] = (unsigned char)rnd(256); break;
            case 8: inbuf[0] = (unsigned char)rnd(256); inbuf[1] = (unsigned char)rnd(256); break;
            case 9: memset(inbuf, (int)rnd(256), cSize); break;
            case 10: inSize = 1 + rnd(8); break;
            default: inbuf[0] = 0x80 | (unsigned char)rnd(0x7F); break;   /* special HUF header */
            }
            if (rnd(4) == 0 && cap > 1) cap = 1 + rnd((unsigned)cap);
            in = alloc_exact(inbuf, inSize);
            probe(da, it, in, inSize, cap, "mutated");
            free(in);
        }

        /* 3. tiny inputs declared as moderately sized output */
        for (m = 0; m < 8; m++) {
            unsigned char tiny[64];
            size_t inSize = 1 + rnd(sizeof(tiny));
            size_t cap = 1 + rnd((unsigned)(n > 8 ? 8 : n));
            size_t i;
            for (i = 0; i < inSize; i++) tiny[i] = (unsigned char)rnd(256);
            {   unsigned char* in = alloc_exact(tiny, inSize);
                probe(da, it, in, inSize, cap, "tiny");
                free(in);
            }
        }

        /* 4. every decoder on the same dirty block (truncated + flipped) */
        if (it % 8 == 0) {
            size_t inSize = 1 + rnd((unsigned)cSize);
            unsigned char* in;
            memcpy(inbuf, cbuf, inSize);
            inbuf[rnd((unsigned)(inSize ? inSize : 1))] ^= 0x40;
            in = alloc_exact(inbuf, inSize);
            for (d = 0; d < D_NB; d++) probe(d, it, in, inSize, n, "all-decoders");
            free(in);
        }

        /* 5. header/table readers */
        if (it % 4 == 0) fuzz_readers(it);
    }
    printf("harness2: %lu ok, %lu rejected, %lu violations\n", g_ok, g_rej, g_fail);
    return g_fail != 0;
}

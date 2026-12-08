/* replay.c : feed LZ4 frames to LZ4F_decompress() the way our gateway receives them.
 *   replay decode FILE [whole|hint|N]   decode FILE, input delivered whole, following the returned
 *                                       size hint (like `lz4 -d`), or in N-byte pieces; 64 KiB output buffer
 *   replay bench                        decode throughput, input read by hint vs in fixed 64 KiB pieces
 *   replay mem                          bytes allocated by one decompression context for a 1 KiB message
 */
#define LZ4F_STATIC_LINKING_ONLY
#include "lz4frame.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define OUTCAP (64 << 10)

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }

static size_t g_live, g_peak;
static void* a_alloc(void* o, size_t s) { (void)o; size_t* p = malloc(s + 16); if (!p) return NULL; p[0] = s; g_live += s; if (g_live > g_peak) g_peak = g_live; return (char*)p + 16; }
static void* a_calloc(void* o, size_t s) { void* p = a_alloc(o, s); if (p) memset(p, 0, s); return p; }
static void a_free(void* o, void* p) { (void)o; if (!p) return; size_t* h = (size_t*)((char*)p - 16); g_live -= h[0]; free(h); }

/* step: 0 = whole input at once, (size_t)-1 = follow the size hint (capped at 64 KiB), else fixed pieces */
static int decode(LZ4F_dctx* d, const unsigned char* src, size_t n, size_t step, size_t* outBytes, const char** status) {
    static unsigned char dst[OUTCAP];
    size_t pos = 0, hint = 7, out = 0, last = 1;
    while (pos < n) {
        size_t take = step == 0 ? n - pos : step == (size_t)-1 ? (hint ? (hint > OUTCAP ? OUTCAP : hint) : 4) : step;
        if (take > n - pos) take = n - pos;
        unsigned char* piece = malloc(take); memcpy(piece, src + pos, take);   /* each read lands in its own buffer */
        size_t used = 0;
        for (;;) {
            size_t sl = take - used, dl = OUTCAP;
            size_t r = LZ4F_decompress(d, dst, &dl, piece + used, &sl, NULL);
            out += dl; used += sl;
            if (LZ4F_isError(r)) { free(piece); *outBytes = out; *status = LZ4F_getErrorName(r); return -1; }
            if (sl || dl) last = hint = r;
            if (used == take && dl < OUTCAP) break;
        }
        free(piece); pos += used;
    }
    *outBytes = out; *status = last == 0 ? "complete" : "truncated";
    return 0;
}

static unsigned char* load(const char* p, size_t* n) {
    FILE* f = fopen(p, "rb"); if (!f) { perror(p); exit(1); }
    fseek(f, 0, SEEK_END); *n = (size_t)ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char* b = malloc(*n ? *n : 1); if (fread(b, 1, *n, f) != *n) exit(1); fclose(f); return b;
}

static size_t make_frame(unsigned char** dstp, const unsigned char* src, size_t n, int withSize) {
    LZ4F_preferences_t p; memset(&p, 0, sizeof p);
    p.frameInfo.blockSizeID = LZ4F_max4MB; p.frameInfo.contentSize = withSize ? n : 0;
    size_t cap = LZ4F_compressBound(n, &p) + 64; unsigned char* o = malloc(cap);
    LZ4F_cctx* c; LZ4F_createCompressionContext(&c, LZ4F_VERSION);
    size_t h = LZ4F_compressBegin(c, o, cap, &p);
    size_t u = LZ4F_compressUpdate(c, o + h, cap - h, src, n, NULL);
    size_t e = LZ4F_compressEnd(c, o + h + u, cap - h - u, NULL);
    LZ4F_freeCompressionContext(c); *dstp = o; return h + u + e;
}

static void sample(unsigned char* b, size_t n) {   /* log text, then an already-compressed attachment */
    static const char* W[] = { "GET /api/v2/items?id=", "200 ", "user=", "session ", "\n", "{\"k\":", "}", "ms " };
    unsigned x = 12345;
    for (size_t i = 0; i < n;) {
        x = x * 1103515245u + 12345u;
        if (i >= n / 2) { b[i++] = (unsigned char)(x >> 13); continue; }
        if ((x >> 9) % 5 == 0) { b[i++] = (unsigned char)('0' + (x >> 17) % 10); continue; }
        for (const char* w = W[(x >> 20) % 8]; *w && i < n; w++) b[i++] = (unsigned char)*w;
    }
}

int main(int argc, char** argv) {
    if (argc >= 3 && !strcmp(argv[1], "decode")) {
        size_t n; unsigned char* b = load(argv[2], &n);
        const char* m = argc > 3 ? argv[3] : "whole";
        size_t step = !strcmp(m, "whole") ? 0 : !strcmp(m, "hint") ? (size_t)-1 : (size_t)strtoul(m, NULL, 10);
        LZ4F_dctx* d; LZ4F_createDecompressionContext(&d, LZ4F_VERSION);
        size_t out; const char* st; decode(d, b, n, step, &out, &st);
        printf("%s [%s] out=%zu %s\n", argv[2], m, out, st);
        LZ4F_freeDecompressionContext(d); free(b); return 0;
    }
    if (argc >= 2 && !strcmp(argv[1], "bench")) {
        size_t n = 8 << 20; unsigned char* s = malloc(n); sample(s, n);
        unsigned char* c; size_t cs = make_frame(&c, s, n, 1);
        LZ4F_dctx* d; LZ4F_createDecompressionContext(&d, LZ4F_VERSION);
        size_t steps[2] = { (size_t)-1, OUTCAP }; const char* names[2] = { "read by size hint", "read 64 KiB pieces" };
        for (int k = 0; k < 2; k++) {
            size_t out; const char* st; int reps = 0; double t0 = now();
            do { decode(d, c, cs, steps[k], &out, &st); reps++; } while (now() - t0 < 0.5);
            printf("%-20s %8.1f MB/s  (%s, %zu bytes)\n", names[k], (double)n * reps / (now() - t0) / 1e6, st, out);
        }
        LZ4F_freeDecompressionContext(d); return 0;
    }
    if (argc >= 2 && !strcmp(argv[1], "mem")) {
        unsigned char msg[1024]; sample(msg, sizeof msg);
        unsigned char* c; size_t cs = make_frame(&c, msg, sizeof msg, 1);
        LZ4F_CustomMem cm = { a_alloc, a_calloc, a_free, NULL };
        g_live = g_peak = 0;
        LZ4F_dctx* d = LZ4F_createDecompressionContext_advanced(cm, LZ4F_VERSION);
        size_t out; const char* st; decode(d, c, cs, 0, &out, &st);
        printf("1 KiB message: %zu bytes allocated by its decompression context (%s)\n", g_peak, st);
        LZ4F_freeDecompressionContext(d); return 0;
    }
    fprintf(stderr, "usage: replay decode FILE [whole|hint|N] | bench | mem\n"); return 2;
}

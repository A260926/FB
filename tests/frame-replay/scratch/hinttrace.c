/* scratch: print the sequence of hints while decoding the bench frame, 64 KiB pieces */
#define LZ4F_STATIC_LINKING_ONLY
#include "lz4frame.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OUTCAP (64 << 10)

static void sample(unsigned char* b, size_t n) {
    static const char* W[] = { "GET /api/v2/items?id=", "200 ", "user=", "session ", "\n", "{\"k\":", "}", "ms " };
    unsigned x = 12345;
    for (size_t i = 0; i < n;) {
        x = x * 1103515245u + 12345u;
        if (i >= n / 2) { b[i++] = (unsigned char)(x >> 13); continue; }
        if ((x >> 9) % 5 == 0) { b[i++] = (unsigned char)('0' + (x >> 17) % 10); continue; }
        for (const char* w = W[(x >> 20) % 8]; *w && i < n; w++) b[i++] = (unsigned char)*w;
    }
}

static size_t make_frame(unsigned char** dstp, const unsigned char* src, size_t n) {
    LZ4F_preferences_t p; memset(&p, 0, sizeof p);
    p.frameInfo.blockSizeID = LZ4F_max4MB; p.frameInfo.contentSize = n;
    size_t cap = LZ4F_compressBound(n, &p) + 64; unsigned char* o = malloc(cap);
    LZ4F_cctx* c; LZ4F_createCompressionContext(&c, LZ4F_VERSION);
    size_t h = LZ4F_compressBegin(c, o, cap, &p);
    size_t u = LZ4F_compressUpdate(c, o + h, cap - h, src, n, NULL);
    size_t e = LZ4F_compressEnd(c, o + h + u, cap - h - u, NULL);
    LZ4F_freeCompressionContext(c); *dstp = o; return h + u + e;
}

int main(void) {
    size_t n = 8 << 20; unsigned char* s = malloc(n); sample(s, n);
    unsigned char* c; size_t cs = make_frame(&c, s, n);
    LZ4F_dctx* d; LZ4F_createDecompressionContext(&d, LZ4F_VERSION);
    static unsigned char dst[OUTCAP];
    size_t pos = 0, hint = 7, calls = 0;
    size_t hist[16] = {0};
    while (pos < cs) {
        size_t take = hint ? (hint > OUTCAP ? OUTCAP : hint) : 4;
        if (take > cs - pos) take = cs - pos;
        size_t used = 0;
        for (;;) {
            size_t sl = take - used, dl = OUTCAP;
            size_t r = LZ4F_decompress(d, dst, &dl, c + pos + used, &sl, NULL);
            if (LZ4F_isError(r)) { printf("err %s\n", LZ4F_getErrorName(r)); return 1; }
            calls++;
            if (r < 16) hist[r]++;
            used += sl;
            if (sl || dl) hint = r;
            if (used == take && dl < OUTCAP) break;
        }
        pos += used;
    }
    printf("calls=%zu hints<16 distribution:\n", calls);
    for (int i = 0; i < 16; i++) if (hist[i]) printf("  hint=%d : %zu calls\n", i, hist[i]);
    return 0;
}

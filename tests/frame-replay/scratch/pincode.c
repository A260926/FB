/* pin the error code when a compressed block header declares more than the remaining content,
 * with enough actual bytes present that a full-size-buffer decoder attempts the block. */
#define LZ4F_STATIC_LINKING_ONLY
#include "lz4frame.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned le32(unsigned char* p, unsigned v){p[0]=v;p[1]=v>>8;p[2]=v>>16;p[3]=v>>24;return 4;}

static size_t build(unsigned char* out, size_t cap, const unsigned char* src, size_t n,
                    LZ4F_blockSizeID_t bsid, int contentSize) {
    LZ4F_preferences_t p; memset(&p,0,sizeof p);
    p.frameInfo.blockSizeID = bsid; p.frameInfo.contentSize = contentSize ? n : 0;
    LZ4F_cctx* c; LZ4F_createCompressionContext(&c, LZ4F_VERSION);
    size_t h = LZ4F_compressBegin(c, out, cap, &p);
    size_t u = LZ4F_compressUpdate(c, out+h, cap-h, src, n, NULL);
    size_t e = LZ4F_compressEnd(c, out+h+u, cap-h-u, NULL);
    LZ4F_freeCompressionContext(c);
    return h+u+e;
}

static const char* dec(LZ4F_dctx* d, const unsigned char* f, size_t n, size_t outcap) {
    unsigned char* dst = malloc(outcap);
    size_t pos=0; const char* res="DONE";
    while (pos < n) {
        size_t sl=n-pos, dl=outcap;
        size_t r = LZ4F_decompress(d, dst, &dl, f+pos, &sl, NULL);
        pos += sl;
        if (LZ4F_isError(r)) { res = LZ4F_getErrorName(r); break; }
        if (r==0) break;
        if (sl==0 && dl==0) { res="STALL"; break; }
    }
    free(dst); return res;
}

int main(void) {
    unsigned char src[300]; for (size_t i=0;i<sizeof src;i++) src[i]=(unsigned char)(i*7+3);
    size_t cap = LZ4F_compressFrameBound(sizeof src,NULL)+64;
    unsigned char* f = malloc(cap+8);
    LZ4F_dctx* d; LZ4F_createDecompressionContext(&d, LZ4F_VERSION);

    /* content=300 frame, header 15 bytes. First real compressed block header at 15. */
    size_t n = build(f, cap, src, sizeof src, LZ4F_max4MB, 1);
    printf("valid small frame: %s\n", dec(d, f, n, 4096));

    LZ4F_resetDecompressionContext(d);
    unsigned char save[4]; memcpy(save, f+15, 4);
    /* declare a compressed block of 2000 bytes (> remaining content 300), pad file with 2000+4 bytes */
    le32(f+15, 2000u);
    size_t big = 15+4+2000+4;
    unsigned char* g = malloc(big); memcpy(g, f, n);
    memset(g+n, 0xAA, big-n);
    le32(g+15+4+2000, 0); /* end mark */
    printf("compressed hdr 2000 > content 300 (padded): %s\n", dec(d, g, big, 4096));

    LZ4F_resetDecompressionContext(d);
    /* same but truncated to exactly the declared block (no end mark) -> how does it end */
    printf("compressed hdr 2000 > content 300 (truncated at block): %s\n", dec(d, g, 15+4+2000, 4096));

    LZ4F_resetDecompressionContext(d);
    /* no content size: block header 2000, padded; blockBudget=maxBlock so buffer fits, decode should fail */
    size_t n2 = build(f, cap, src, sizeof src, LZ4F_max4MB, 0);
    size_t hdr = 7; /* no content size -> 7 byte header */
    memcpy(save, f+hdr, 4);
    le32(f+hdr, 2000u);
    size_t big2 = hdr+4+2000+4;
    unsigned char* g2 = malloc(big2); memcpy(g2, f, n2);
    memset(g2+n2, 0xAA, big2-n2);
    le32(g2+hdr+4+2000, 0);
    printf("no content size, garbage block 2000: %s\n", dec(d, g2, big2, 4096));
    return 0;
}

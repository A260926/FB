/* differential malformed-frame tester :
 * decodes each crafted frame with many delivery segment sizes and output capacities,
 * printing (error code or OK+bytes) so two library builds can be compared. */
#define LZ4F_STATIC_LINKING_ONLY
#include "lz4frame.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static size_t g_failalloc_live, g_failalloc_peak;
static void* t_alloc(void* o, size_t s) { (void)o; void* p = malloc(s); if (p) { g_failalloc_live += s; if (g_failalloc_live > g_failalloc_peak) g_failalloc_peak = g_failalloc_live; } return p; }
static void* t_calloc(void* o, size_t s) { void* p = t_alloc(o, s); if (p) memset(p, 0, s); return p; }
static void t_free(void* o, void* p) { (void)o; if (!p) return; /* peak accounting approximate */ free(p); }

/* build a normal frame with given params */
static size_t build_frame(unsigned char* out, size_t cap, const unsigned char* src, size_t n,
                          LZ4F_blockSizeID_t bsid, int linked, int contentSize, int blockCrc, int contentCrc) {
    LZ4F_preferences_t p; memset(&p, 0, sizeof p);
    p.frameInfo.blockSizeID = bsid;
    p.frameInfo.blockMode = linked ? LZ4F_blockLinked : LZ4F_blockIndependent;
    p.frameInfo.contentSize = contentSize ? n : 0;
    p.frameInfo.blockChecksumFlag = blockCrc;
    p.frameInfo.contentChecksumFlag = contentCrc;
    LZ4F_cctx* c; LZ4F_createCompressionContext(&c, LZ4F_VERSION);
    size_t h = LZ4F_compressBegin(c, out, cap, &p);
    size_t u = LZ4F_compressUpdate(c, out + h, cap - h, src, n, NULL);
    size_t e = LZ4F_compressEnd(c, out + h + u, cap - h - u, NULL);
    LZ4F_freeCompressionContext(c);
    return h + u + e;
}

static const char* decode_once(const unsigned char* frame, size_t n, size_t seg, size_t outcap) {
    static char buf[128];
    LZ4F_dctx* d = LZ4F_createDecompressionContext_advanced(
        (LZ4F_CustomMem){ t_alloc, t_calloc, t_free, NULL }, LZ4F_VERSION);
    unsigned char* dst = malloc(outcap ? outcap : 1);
    size_t pos = 0, out = 0, hint = 7;
    const char* res = NULL;
    while (pos < n) {
        size_t take = seg == (size_t)-1 ? (hint ? hint : 4) : seg;
        if (take == 0) take = n - pos;
        if (take > n - pos) take = n - pos;
        size_t used = 0, produced = 0;
        for (;;) {
            size_t sl = take - used, dl = outcap;
            size_t r = LZ4F_decompress(d, dst, &dl, frame + pos + used, &sl, NULL);
            out += dl; used += sl; produced += dl;
            if (LZ4F_isError(r)) { res = LZ4F_getErrorName(r); goto done; }
            hint = r;
            if (used == take && dl < outcap) break;
        }
        pos += used;
        if (used == 0 && produced == 0) { snprintf(buf, sizeof buf, "STALL hint=%zu out=%zu", hint, out); res = buf; goto done; }
    }
    if (hint == 0) snprintf(buf, sizeof buf, "DONE out=%zu", out);
    else snprintf(buf, sizeof buf, "WAIT hint=%zu out=%zu", hint, out);
    res = buf;
done:
    free(dst); LZ4F_freeDecompressionContext(d);
    return res;
}

static void run(const char* name, unsigned char* f, size_t n) {
    static const size_t segs[] = { 0, (size_t)-1, 1, 3, 7, 16, 64, 4096, 65536 };
    static const size_t caps[] = { 16, 1024, 65536, 1 << 20, 4 << 20 };
    printf("== %s (n=%zu)\n", name, n);
    for (size_t si = 0; si < sizeof(segs)/sizeof(segs[0]); si++)
        for (size_t ci = 0; ci < sizeof(caps)/sizeof(caps[0]); ci++) {
            const char* r = decode_once(f, n, segs[si], caps[ci]);
            printf("  seg=%-6zu cap=%-8zu : %s\n", segs[si] == (size_t)-1 ? (size_t)-1 : segs[si], caps[ci], r);
        }
}

static unsigned le32(unsigned char* p, unsigned v) { p[0]=v; p[1]=v>>8; p[2]=v>>16; p[3]=v>>24; return 4; }

int main(void) {
    unsigned char src[4000];
    for (size_t i = 0; i < sizeof src; i++) src[i] = (unsigned char)(i * 7 + 3);
    size_t cap = LZ4F_compressFrameBound(sizeof src, NULL) + 64;
    unsigned char* f = malloc(cap);

    /* 0. valid frame, all option combos */
    int combos = 0;
    for (int bs = 0; bs < 2; bs++)
    for (int lk = 0; lk < 2; lk++)
    for (int cs = 0; cs < 2; cs++)
    for (int bc = 0; bc < 2; bc++)
    for (int cc = 0; cc < 2; cc++) {
        size_t n = build_frame(f, cap, src, sizeof src,
                       bs ? LZ4F_max4MB : LZ4F_max64KB, lk, cs, bc, cc);
        char name[64]; snprintf(name, sizeof name, "valid bs%d lk%d cs%d bc%d cc%d", bs, lk, cs, bc, cc);
        if (combos++ < 6) run(name, f, n);
    }

    /* 1. bad magic */
    { size_t n = build_frame(f, cap, src, sizeof src, LZ4F_max64KB, 1, 1, 0, 0);
      f[0] ^= 0xFF; run("bad magic", f, n); f[0] ^= 0xFF; }

    /* 2. bad header checksum */
    { size_t n = build_frame(f, cap, src, sizeof src, LZ4F_max64KB, 1, 1, 0, 0);
      f[14] ^= 1; run("bad header checksum", f, n); f[14] ^= 1; }

    /* 3. reserved flag set */
    { size_t n = build_frame(f, cap, src, sizeof src, LZ4F_max64KB, 1, 1, 0, 0);
      f[4] |= 0x02; run("reserved flag", f, n); f[4] &= ~0x02; }

    /* 4. truncated at every position near the end */
    { size_t full = build_frame(f, cap, src, sizeof src, LZ4F_max64KB, 1, 1, 1, 1);
      for (size_t cut = full - 8; cut < full; cut++) {
          char nm[64]; snprintf(nm, sizeof nm, "truncated @%zu/%zu", cut, full);
          run(nm, f, cut);
      } }

    /* 5. block bigger than maxBlockSize (flip block size field of first block) */
    { size_t n = build_frame(f, cap, src, sizeof src, LZ4F_max64KB, 1, 1, 0, 0);
      /* header is 15 bytes with content size */
      unsigned char save[4]; memcpy(save, f + 15, 4);
      le32(f + 15, (unsigned)(64u*1024 + 1)); run("block > maxBlock", f, n);
      memcpy(f + 15, save, 4); }

    /* 6. uncompressed block exceeding declared content size */
    { size_t n = build_frame(f, cap, src, 1000, LZ4F_max4MB, 1, 1, 0, 0);
      /* header 15; replace first block header with uncompressed 2000 bytes */
      unsigned char save[4]; memcpy(save, f + 15, 4);
      le32(f + 15, 2000u | 0x80000000u); run("raw block 2000 > content 1000", f, n);
      memcpy(f + 15, save, 4); }

    /* 7. compressed block with inflated declared size in small-content frame */
    { size_t n = build_frame(f, cap, src, 300, LZ4F_max4MB, 1, 1, 0, 0);
      unsigned char save[4]; memcpy(save, f + 15, 4);
      le32(f + 15, 400u); run("compressed hdr 400, content 300", f, n);
      memcpy(f + 15, save, 4); }

    /* 8. compressed block with maxBlock declared size in small-content frame */
    { size_t n = build_frame(f, cap, src, 300, LZ4F_max4MB, 1, 1, 0, 0);
      unsigned char save[4]; memcpy(save, f + 15, 4);
      le32(f + 15, 4u*1024*1024); run("compressed hdr 4MB, content 300", f, n);
      memcpy(f + 15, save, 4); }

    /* 9. corrupt block payload (no block checksum) -> decode failure */
    { size_t n = build_frame(f, cap, src, sizeof src, LZ4F_max64KB, 1, 1, 0, 0);
      f[19] ^= 0xFF; run("corrupt payload", f, n); f[19] ^= 0xFF; }

    /* 10. bad block checksum */
    { size_t n = build_frame(f, cap, src, sizeof src, LZ4F_max64KB, 1, 1, 1, 0);
      /* find first block checksum: header(15) + 4 + blocksize */
      unsigned bs = f[15] | (f[16]<<8) | (f[17]<<16) | (f[18]<<24);
      size_t crcpos = 15 + 4 + bs; f[crcpos] ^= 1; run("bad block checksum", f, n); f[crcpos] ^= 1; }

    /* 11. bad content checksum */
    { size_t n = build_frame(f, cap, src, sizeof src, LZ4F_max64KB, 1, 1, 0, 1);
      f[n-1] ^= 1; run("bad content checksum", f, n); f[n-1] ^= 1; }

    /* 12. declared content smaller than actual blocks (frame size wrong), cut before endMark */
    { LZ4F_preferences_t p; memset(&p,0,sizeof p);
      p.frameInfo.blockSizeID = LZ4F_max64KB; p.frameInfo.contentSize = 600;
      LZ4F_cctx* c; LZ4F_createCompressionContext(&c, LZ4F_VERSION);
      size_t pos = LZ4F_compressBegin(c, f, cap, &p);
      pos += LZ4F_compressUpdate(c, f+pos, cap-pos, src, 600, NULL);
      pos += LZ4F_flush(c, f+pos, cap-pos, NULL);
      pos += LZ4F_compressUpdate(c, f+pos, cap-pos, src, 600, NULL);
      pos += LZ4F_flush(c, f+pos, cap-pos, NULL);
      LZ4F_freeCompressionContext(c);
      run("two blocks exceed content 600", f, pos); }

    /* 13. skippable frame then valid frame, with skippable size truncated */
    { unsigned char* g = malloc(cap + 32);
      le32(g, LZ4F_MAGIC_SKIPPABLE_START); le32(g+4, 16);
      memset(g+8, 0xAB, 16);
      size_t fn = build_frame(g+24, cap, src, 200, LZ4F_max64KB, 1, 0, 0, 0);
      run("skippable+frame", g, 24 + fn);
      run("skippable truncated", g, 8 + 10);
      free(g); }

    /* 14. multi-frame concatenation */
    { unsigned char* g = malloc(2*cap);
      size_t a = build_frame(g, cap, src, 500, LZ4F_max64KB, 1, 0, 0, 0);
      size_t b = build_frame(g+a, cap, src, 700, LZ4F_max4MB, 0, 1, 1, 1);
      run("two frames concat", g, a + b); free(g); }

    free(f);
    return 0;
}

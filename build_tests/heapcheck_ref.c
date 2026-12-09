/* heapcheck_ref.c : same measurement as heapcheck.c, but against the
 * pristine reference library (symbols prefixed by build_tests/ref/prefix.h).
 * Built with the reference sources so the malloc() site inside the original
 * HUF_DGEN wrapper is compiled with -Dmalloc=HC_malloc. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void* HC_malloc(size_t s);
void HC_free(void* p);
void* HC_calloc(size_t n, size_t s);
void* HC_realloc(void* p, size_t s);

struct hdr { size_t size; };
static size_t g_cur, g_peak;

void* HC_malloc(size_t s)
{
    struct hdr* h = (struct hdr*)malloc(sizeof(struct hdr) + s);
    if (!h) return NULL;
    h->size = s;
    g_cur += s; if (g_cur > g_peak) g_peak = g_cur;
    return h + 1;
}
static void hc_release(void* p) { struct hdr* h = ((struct hdr*)p) - 1; g_cur -= h->size; free(h); }
void HC_free(void* p) { if (p) hc_release(p); }
void* HC_calloc(size_t n, size_t s) { void* p = HC_malloc(n*s); if (p) memset(p, 0, n*s); return p; }
void* HC_realloc(void* p, size_t s)
{
    if (!p) return HC_malloc(s);
    {   struct hdr* h = ((struct hdr*)p) - 1; size_t old = h->size;
        void* q = HC_malloc(s); if (!q) return NULL;
        memcpy(q, p, old < s ? old : s); HC_free(p); return q; }
}
size_t HC_peak(void) { return g_peak; }
void HC_reset(void) { g_cur = 0; g_peak = 0; }

#define FSE_STATIC_LINKING_ONLY
#define HUF_STATIC_LINKING_ONLY
#include "fse.h"
#include "huf.h"

#define MAXSZ (128*1024)
static unsigned char src[MAXSZ], cbuf[MAXSZ*2], out[MAXSZ+16];

int main(void)
{
    size_t n = MAXSZ, cSize, r;
    int it;
    for (it = 0; it < 6; it++) {
        int d = it % 6;
        for (n = 0; n < sizeof(src); n++)
            src[n] = (unsigned char)('a' + ((n * 37 + (n >> 5) + it * 11) % (3 + it)));
        n = MAXSZ;
        HC_reset();
        switch (d) {
        case 0: cSize = FSE_compress(cbuf, sizeof(cbuf), src, n); break;
        case 1: case 2: cSize = HUF_compress(cbuf, sizeof(cbuf), src, n); break;
        case 3: case 4: cSize = HUF_compress1X(cbuf, sizeof(cbuf), src, n, 255, 11); break;
        default: cSize = HUF_compress(cbuf, sizeof(cbuf), src, n); break;
        }
        if (FSE_isError(cSize) || cSize <= 1 || cSize >= n) { printf("compress peak=%zu (no block)\n", HC_peak()); continue; }
        HC_reset();
        switch (d) {
        case 0: r = FSE_decompress(out, n, cbuf, cSize); break;
        case 1: r = HUF_decompress4X1(out, n, cbuf, cSize); break;
        case 2: r = HUF_decompress4X2(out, n, cbuf, cSize); break;
        case 3: r = HUF_decompress1X1(out, n, cbuf, cSize); break;
        case 4: r = HUF_decompress1X2(out, n, cbuf, cSize); break;
        default: r = HUF_decompress(out, n, cbuf, cSize); break;
        }
        printf("kind %d: decode heap peak = %zu bytes (r=%zu)\n", d, HC_peak(), r);
    }
    return 0;
}

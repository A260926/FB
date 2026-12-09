/* header_fuzz.c : high-volume fuzz of the table/header parsers.
 * Exercises HUF_readStats, HUF_readDTableX1/X2, HUF_readCTable,
 * FSE_readNCount, FSE_buildDTable and FSE_decompress_usingDTable with
 * adversarial inputs. Build with ASan/UBSan.
 */
#define FSE_STATIC_LINKING_ONLY
#define HUF_STATIC_LINKING_ONLY
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fse.h"
#include "huf.h"

static unsigned long long g_seed;
static unsigned long long rnd64(void){g_seed^=g_seed<<13;g_seed^=g_seed>>7;g_seed^=g_seed<<17;return g_seed;}
static unsigned rnd(unsigned n){return n ? (unsigned)(rnd64()%n) : 0;}

static void make_header(unsigned char* h, size_t* n)
{
    size_t len = 1 + rnd(300);
    size_t i;
    *n = len;
    switch (rnd(8)) {
    case 0: for (i = 0; i < len; i++) h[i] = 0; break;
    case 1: for (i = 0; i < len; i++) h[i] = 0xFF; break;
    case 2: for (i = 0; i < len; i++) h[i] = (unsigned char)((rnd(16) << 4) | rnd(16)); break;   /* nibbles */
    case 3: h[0] = (unsigned char)(128 + rnd(128)); for (i = 1; i < len; i++) h[i] = (unsigned char)rnd(256); break;
    case 4: h[0] = (unsigned char)rnd(128); for (i = 1; i < len; i++) h[i] = (unsigned char)rnd(256); break;
    default: for (i = 0; i < len; i++) h[i] = (unsigned char)rnd(256); break;
    }
}

int main(int argc, char** argv)
{
    unsigned long it, rounds = 200000;
    unsigned seed = 1;
    int a;
    if (argc > 1) rounds = strtoul(argv[1], NULL, 10);
    if (argc > 2) seed = (unsigned)strtoul(argv[2], NULL, 10);
    g_seed = seed * 2862933555777941757ULL + 3037000493ULL;
    if (!g_seed) g_seed = 1;

    for (it = 0; it < rounds; it++) {
        unsigned char h[300];
        size_t n, i;
        make_header(h, &n);
        /* HUF table readers */
        {   HUF_CREATE_STATIC_DTABLEX1(dt, HUF_TABLELOG_MAX);
            (void)HUF_readDTableX1(dt, h, n);
        }
        {   HUF_CREATE_STATIC_DTABLEX2(dt, HUF_TABLELOG_MAX);
            (void)HUF_readDTableX2(dt, h, n);
        }
        {   BYTE weights[HUF_SYMBOLVALUE_MAX + 1];
            U32 rank[HUF_TABLELOG_MAX + 1];
            U32 nb = 0, tl = 0;
            (void)HUF_readStats(weights, HUF_SYMBOLVALUE_MAX + 1, rank, &nb, &tl, h, n);
        }
        {   HUF_CREATE_STATIC_CTABLE(ct, HUF_SYMBOLVALUE_MAX);
            unsigned maxSV = HUF_SYMBOLVALUE_MAX, zero = 0;
            (void)HUF_readCTable(ct, &maxSV, h, n, &zero);
        }
        /* FSE NCount + DTable + decode on whatever came out */
        {   short norm[FSE_MAX_SYMBOL_VALUE + 1];
            unsigned maxSV = FSE_MAX_SYMBOL_VALUE, tl = 0;
            size_t r = FSE_readNCount(norm, &maxSV, &tl, h, n);
            if (!FSE_isError(r)) {
                FSE_DTable dt[FSE_DTABLE_SIZE_U32(FSE_MAX_TABLELOG)];
                size_t b = FSE_buildDTable(dt, norm, maxSV, tl);
                if (!FSE_isError(b)) {
                    unsigned char out[512];
                    (void)FSE_decompress_usingDTable(out, 1 + rnd(512), h + (r < n ? r : 0),
                                                    n - (r < n ? r : 0), dt);
                }
            }
        }
        /* FSE_buildDTable with arbitrary counters (direct API misuse) */
        if (it % 7 == 0) {
            short norm[FSE_MAX_SYMBOL_VALUE + 1];
            FSE_DTable dt[FSE_DTABLE_SIZE_U32(FSE_MAX_TABLELOG)];
            unsigned maxSV = rnd(FSE_MAX_SYMBOL_VALUE + 1);
            unsigned tl = FSE_MIN_TABLELOG + rnd(FSE_MAX_TABLELOG - FSE_MIN_TABLELOG + 1);
            for (i = 0; i <= maxSV; i++) norm[i] = (short)((int)rnd(400) - 100);
            (void)FSE_buildDTable(dt, norm, maxSV, tl);
        }
    }
    printf("header_fuzz: %lu iterations OK\n", rounds);
    return 0;
}

/* differential.c :
 * Link the pristine (reference) library and the modified library into one
 * binary and compare behaviour on well-formed blocks produced by each
 * library's own compressor.
 *
 * Build: clang -O2 -I lib -I build_tests/ref build_tests/differential.c \
 *        lib/*.c build_tests/refobj/*.o
 */
#define FSE_STATIC_LINKING_ONLY
#define HUF_STATIC_LINKING_ONLY
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fse.h"
#include "huf.h"

/* declarations of the prefixed reference API */
#define FSE_API
size_t ref_FSE_decompress(void*, size_t, const void*, size_t);
size_t ref_FSE_compress(void*, size_t, const void*, size_t);
size_t ref_FSE_compress2(void*, size_t, const void*, size_t, unsigned, unsigned);
size_t ref_HUF_decompress(void*, size_t, const void*, size_t);
size_t ref_HUF_compress(void*, size_t, const void*, size_t);
size_t ref_HUF_compress1X(void*, size_t, const void*, size_t, unsigned, unsigned);
size_t ref_HUF_decompress1X1(void*, size_t, const void*, size_t);
size_t ref_HUF_decompress1X2(void*, size_t, const void*, size_t);
size_t ref_HUF_decompress4X1(void*, size_t, const void*, size_t);
size_t ref_HUF_decompress4X2(void*, size_t, const void*, size_t);
unsigned ref_FSE_isError(size_t);

static unsigned long long g_seed;
static unsigned long long rnd64(void){g_seed^=g_seed<<13;g_seed^=g_seed>>7;g_seed^=g_seed<<17;return g_seed;}
static unsigned rnd(unsigned n){return (unsigned)(rnd64()%n);}
static void fill(unsigned char* b,size_t n,unsigned kind){
    size_t i; unsigned k=2+rnd(40);
    for(i=0;i<n;i++){
        switch(kind%8){
        case 0: b[i]=(unsigned char)('a'+(rnd(k)*rnd(k))/k); break;
        case 1: b[i]=(rnd(100)<90)?(unsigned char)(rnd(4)):(unsigned char)rnd(256); break;
        case 2: b[i]=(unsigned char)rnd(k); break;
        case 3: b[i]=(i&1)?(unsigned char)rnd(256):(unsigned char)(rnd(3)*85); break;
        case 4: b[i]=(unsigned char)((i*i)>>3); break;
        case 5: b[i]=(unsigned char)(i & 1 ? 0 : 255); break;
        case 6: b[i]=(unsigned char)rnd(256); break;
        default: b[i]=(unsigned char)(rnd(100)<99 ? 7 : rnd(256)); break;
        }
    }
}

#define MAXSZ (128*1024)
static unsigned char src[MAXSZ], c1[MAXSZ*2], c2[MAXSZ*2];
static unsigned char out1[MAXSZ+8], out2[MAXSZ+8];

static int compare(unsigned long it, const char* name,
                   size_t r1, size_t r2, size_t n, int refErr)
{
    if (refErr) {
        if (!FSE_isError(r1)) {
            fprintf(stderr, "[%lu] %s: ref produced valid block but current rejected (%s)\n",
                    it, name, FSE_getErrorName(r1));
            return 1;
        }
        return 0;
    }
    if (FSE_isError(r1) || r1 != r2 || r1 != n || memcmp(out1, out2, n)) {
        fprintf(stderr, "[%lu] %s: mismatch (ref=%s/%zu current=%s/%zu n=%zu)\n",
                it, name, ref_FSE_isError(r2) ? "err" : "ok", r2,
                FSE_isError(r1) ? FSE_getErrorName(r1) : "ok", r1, n);
        return 1;
    }
    return 0;
}

int main(int argc, char** argv)
{
    unsigned long it, rounds = 4000;
    unsigned seed = 1;
    unsigned long bad = 0, nb = 0;
    int a;
    for (a = 1; a < argc; a++) {
        if (!strncmp(argv[a], "-i", 2)) rounds = strtoul(argv[a]+2, NULL, 10);
        else if (!strncmp(argv[a], "-s", 2)) seed = (unsigned)strtoul(argv[a]+2, NULL, 10);
    }
    g_seed = seed * 2862933555777941757ULL + 3037000493ULL;
    if (!g_seed) g_seed = 1;

    for (it = 0; it < rounds; it++) {
        size_t n = 12 + rnd((it % 16 == 0) ? MAXSZ - 12 : 6000);
        unsigned kind = (unsigned)(it % 8);
        size_t cs1, cs2, h1, r1, r2;
        int d = (int)(it % 6);
        fill(src, n, kind);
        memset(c1, 0, sizeof(c1)); memset(c2, 0, sizeof(c2));

        switch (d) {
        case 0:
            cs1 = FSE_compress(c1, sizeof(c1), src, n);
            cs2 = ref_FSE_compress(c2, sizeof(c2), src, n);
            if (cs1 != cs2 || memcmp(c1, c2, cs1)) { fprintf(stderr,"[%lu] FSE compress differs\n",it); bad++; continue; }
            if (FSE_isError(cs1) || cs1 <= 1 || cs1 >= n) break;
            memset(out1, 1, sizeof(out1)); memset(out2, 2, sizeof(out2));
            r1 = FSE_decompress(out1, n, c1, cs1);
            r2 = ref_FSE_decompress(out2, n, c1, cs1);
            bad += (unsigned long)compare(it, "FSE_decompress", r1, r2, n, (int)ref_FSE_isError(r2));
            break;
        case 1: case 2: case 5:
            cs1 = HUF_compress(c1, sizeof(c1), src, n);
            cs2 = ref_HUF_compress(c2, sizeof(c2), src, n);
            if (cs1 != cs2 || memcmp(c1, c2, cs1)) { fprintf(stderr,"[%lu] HUF compress differs\n",it); bad++; continue; }
            if (FSE_isError(cs1) || cs1 <= 1 || cs1 >= n) break;
            memset(out1, 1, sizeof(out1)); memset(out2, 2, sizeof(out2));
            if (d == 1) {
                r1 = HUF_decompress4X1(out1, n, c1, cs1);
                r2 = ref_HUF_decompress4X1(out2, n, c1, cs1);
                bad += (unsigned long)compare(it, "HUF_decompress4X1", r1, r2, n, (int)ref_FSE_isError(r2));
            } else if (d == 2) {
                r1 = HUF_decompress4X2(out1, n, c1, cs1);
                r2 = ref_HUF_decompress4X2(out2, n, c1, cs1);
                bad += (unsigned long)compare(it, "HUF_decompress4X2", r1, r2, n, (int)ref_FSE_isError(r2));
            } else {
                r1 = HUF_decompress(out1, n, c1, cs1);
                r2 = ref_HUF_decompress(out2, n, c1, cs1);
                bad += (unsigned long)compare(it, "HUF_decompress", r1, r2, n, (int)ref_FSE_isError(r2));
            }
            break;
        case 3: case 4:
        default:
            cs1 = HUF_compress1X(c1, sizeof(c1), src, n, 255, 11);
            cs2 = ref_HUF_compress1X(c2, sizeof(c2), src, n, 255, 11);
            if (cs1 != cs2 || memcmp(c1, c2, cs1)) { fprintf(stderr,"[%lu] HUF1X compress differs\n",it); bad++; continue; }
            if (FSE_isError(cs1) || cs1 <= 1 || cs1 >= n) break;
            memset(out1, 1, sizeof(out1)); memset(out2, 2, sizeof(out2));
            if (d == 3) {
                r1 = HUF_decompress1X1(out1, n, c1, cs1);
                r2 = ref_HUF_decompress1X1(out2, n, c1, cs1);
                bad += (unsigned long)compare(it, "HUF_decompress1X1", r1, r2, n, (int)ref_FSE_isError(r2));
            } else {
                r1 = HUF_decompress1X2(out1, n, c1, cs1);
                r2 = ref_HUF_decompress1X2(out2, n, c1, cs1);
                bad += (unsigned long)compare(it, "HUF_decompress1X2", r1, r2, n, (int)ref_FSE_isError(r2));
            }
            break;
        }
        (void)h1;
        nb++;
    }
    printf("differential: %lu blocks compared, %lu mismatches\n", nb, bad);
    return bad != 0;
}

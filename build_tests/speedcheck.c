/* speedcheck.c : decode throughput, current vs pristine reference.
 * Both libraries linked in one binary, so identical machine conditions.
 * Build (see build_tests/run_all.sh). */
#define FSE_STATIC_LINKING_ONLY
#define HUF_STATIC_LINKING_ONLY
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "fse.h"
#include "huf.h"

size_t ref_FSE_decompress(void*, size_t, const void*, size_t);
size_t ref_HUF_decompress(void*, size_t, const void*, size_t);
size_t ref_HUF_decompress1X1(void*, size_t, const void*, size_t);
size_t ref_HUF_decompress1X2(void*, size_t, const void*, size_t);
size_t ref_HUF_decompress4X1(void*, size_t, const void*, size_t);
size_t ref_HUF_decompress4X2(void*, size_t, const void*, size_t);

#define BS (128*1024)
static unsigned char src[BS], cbuf[BS*2], out[BS];
static unsigned char cFSE[BS*2], cHUF[BS*2], cHUF1[BS*2];

static double now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + 1e-9 * (double)ts.tv_nsec;
}

typedef size_t (*fn_t)(void*, size_t, const void*, size_t);

static double bench(fn_t f, size_t cap, const void* c, size_t cs, unsigned reps)
{
    unsigned i;
    double t0, t1;
    volatile size_t acc = 0;
    size_t const chunk = 8;
    for (i = 0; i < 8; i++) acc += f(out, cap, c, cs);   /* warm up */
    t0 = now();
    for (i = 0; i < reps * chunk; i++) acc += f(out, cap, c, cs);
    t1 = now();
    if (acc == 0) fprintf(stderr, "?");
    return (double)(reps * chunk) * (double)cap / (t1 - t0) / (1024.0 * 1024.0);
}

int main(int argc, char** argv)
{
    unsigned reps = 400;
    size_t n = BS, csF, csH, csH1;
    int mode = 0;
    int a;
    for (a = 1; a < argc; a++) {
        if (!strncmp(argv[a], "-i", 2)) reps = (unsigned)strtoul(argv[a]+2, NULL, 10);
        else if (!strncmp(argv[a], "-m", 2)) mode = atoi(argv[a]+2);
    }
    /* mode 0: highly compressible; 1: moderately compressible; 2: low entropy */
    {
        size_t i;
        for (i = 0; i < n; i++) {
            switch (mode) {
            case 0: src[i] = (unsigned char)('a' + (i * 37 + (i >> 5)) % 3); break;
            case 1: src[i] = (unsigned char)('a' + (i * 37 + (i >> 5)) % 12); break;
            default: src[i] = (unsigned char)('a' + (i * 37 + (i >> 5)) % 40); break;
            }
        }
    }
    csF  = FSE_compress(cFSE, sizeof(cFSE), src, n);
    csH  = HUF_compress(cHUF, sizeof(cHUF), src, n);
    csH1 = HUF_compress1X(cHUF1, sizeof(cHUF1), src, n, 255, 11);
    printf("mode %d : FSE c=%zu HUF4X c=%zu HUF1X c=%zu  (n=%zu)\n", mode, csF, csH, csH1, n);
#define CFG(label, cur, ref)                                                    \
    do {                                                                        \
        double cM = bench(cur, n, cbuf_, cs_, reps);                            \
        double rM = bench(ref, n, cbuf_, cs_, reps);                            \
        printf("  %-18s cur %6.0f MB/s  ref %6.0f MB/s  ratio %.2f\n",          \
               label, cM, rM, cM / rM);                                         \
    } while (0)
    {   const void* cbuf_ = cFSE; size_t cs_ = csF;
        CFG("FSE_decompress", FSE_decompress, ref_FSE_decompress); }
    {   const void* cbuf_ = cHUF; size_t cs_ = csH;
        CFG("HUF_decompress4X1", HUF_decompress4X1, ref_HUF_decompress4X1);
        CFG("HUF_decompress4X2", HUF_decompress4X2, ref_HUF_decompress4X2);
        CFG("HUF_decompress", HUF_decompress, ref_HUF_decompress); }
    {   const void* cbuf_ = cHUF1; size_t cs_ = csH1;
        CFG("HUF_decompress1X1", HUF_decompress1X1, ref_HUF_decompress1X1);
        CFG("HUF_decompress1X2", HUF_decompress1X2, ref_HUF_decompress1X2); }
#undef CFG
    return 0;
}

/*
 * corruptcheck.c
 * Round-trip + corrupted-block smoke test for the FSE / Huff0 block decoders.
 * Usage : ./corruptcheck [-s#] [-i#]
 *   -s# : random seed (default 1)
 *   -i# : number of source buffers (default 400)
 * Build with sanitizers (see `make corruptcheck`) to catch memory errors.
 */
#define FSE_STATIC_LINKING_ONLY
#define HUF_STATIC_LINKING_ONLY
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fse.h"
#include "huf.h"

static unsigned g_rand = 1;
static unsigned CC_rand(void) { g_rand = g_rand * 2654435761U + 0x9E3779B1U; return g_rand >> 7; }

static void CC_fill(unsigned char* b, size_t n, unsigned kind)
{
    size_t i;
    unsigned const k = 2 + CC_rand() % 40;
    for (i = 0; i < n; i++) {
        switch (kind % 3) {
        case 0:  b[i] = (unsigned char)('a' + (CC_rand() % k) * (CC_rand() % k) / k); break;
        case 1:  b[i] = (CC_rand() % 100 < 90) ? (unsigned char)(CC_rand() & 3) : (unsigned char)CC_rand(); break;
        default: b[i] = (unsigned char)(CC_rand() % k); break;
        }
    }
}

typedef size_t (*decoder_f)(void*, size_t, const void*, size_t);

int main(int argc, const char** argv)
{
    static unsigned char src[HUF_BLOCKSIZE_MAX], cbuf[HUF_BLOCKSIZE_MAX * 2];
    static const char* const names[] = { "FSE_decompress", "HUF_decompress4X1", "HUF_decompress4X2",
                                         "HUF_decompress1X1", "HUF_decompress1X2" };
    decoder_f const dec[] = { FSE_decompress, HUF_decompress4X1, HUF_decompress4X2,
                              HUF_decompress1X1, HUF_decompress1X2 };
    unsigned nbIter = 400, it, seed = 1;
    unsigned long nbOk = 0, nbRejected = 0, nbAccepted = 0;
    int a;
    for (a = 1; a < argc; a++) {
        if (!strncmp(argv[a], "-s", 2)) seed = (unsigned)atoi(argv[a] + 2);
        else if (!strncmp(argv[a], "-i", 2)) nbIter = (unsigned)atoi(argv[a] + 2);
    }
    g_rand = seed;
    for (it = 0; it < nbIter; it++) {
        size_t const n = 64 + CC_rand() % ((it % 16 == 0) ? HUF_BLOCKSIZE_MAX - 64 : 8000);
        unsigned const d = it % 5;
        size_t cSize, m;
        CC_fill(src, n, CC_rand());
        if (d == 0) cSize = FSE_compress(cbuf, sizeof(cbuf), src, n);
        else if (d >= 3) cSize = HUF_compress1X(cbuf, sizeof(cbuf), src, n, 255, 11);
        else cSize = HUF_compress(cbuf, sizeof(cbuf), src, n);
        if (FSE_isError(cSize) || cSize <= 1 || cSize >= n) continue;

        {   unsigned char* const out = (unsigned char*)malloc(n);
            size_t const r = dec[d](out, n, cbuf, cSize);
            if (FSE_isError(r) || r != n || memcmp(out, src, n)) {
                printf("round-trip mismatch : %s, iteration %u (%s)\n", names[d], it,
                       FSE_isError(r) ? FSE_getErrorName(r) : "content");
                return 1;
            }
            free(out);
            nbOk++;
        }

        for (m = 0; m < 8; m++) {
            unsigned char* const in = (unsigned char*)malloc(cSize);
            unsigned char* out;
            size_t inSize = cSize, outSize = n, r;
            memcpy(in, cbuf, cSize);
            switch (CC_rand() % 3) {
            case 0:  in[CC_rand() % cSize] ^= (unsigned char)(1U << (CC_rand() % 8)); break;
            case 1:  in[CC_rand() % (cSize < 16 ? cSize : 16)] = (unsigned char)CC_rand(); break;
            default: inSize = 1 + CC_rand() % cSize; break;
            }
            out = (unsigned char*)malloc(outSize);
            r = dec[d](out, outSize, in, inSize);
            if (FSE_isError(r)) nbRejected++; else nbAccepted++;
            free(out); free(in);
        }
    }
    printf("round-trip OK : %lu blocks ; corrupted blocks : %lu rejected, %lu accepted\n",
           nbOk, nbRejected, nbAccepted);
    return 0;
}

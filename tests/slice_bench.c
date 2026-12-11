/*
 * Small-slice encode benchmark.
 *
 * Emulates a CRAM writer that flushes slices containing only a handful of
 * reads (long-read runs, low-coverage regions, many small references):
 * read names are encoded per slice with the name tokeniser and quality /
 * aux-tag style byte series are encoded per slice with rANS-Nx16 order-1.
 *
 * Usage: slice_bench [-n names_per_slice] [-q bytes_per_slice] [-l level]
 *                    names_file [quality_file]
 *
 * Reports encoded sizes and CPU time per input byte so that runs with
 * different slice sizes can be compared.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <sys/resource.h>
#include <unistd.h>

#include "htscodecs/tokenise_name3.h"
#include "htscodecs/rANS_static4x16.h"

static double cpu_now(void) {
    struct rusage ru;
    getrusage(RUSAGE_SELF, &ru);
    return ru.ru_utime.tv_sec + ru.ru_utime.tv_usec / 1e6
         + ru.ru_stime.tv_sec + ru.ru_stime.tv_usec / 1e6;
}

static char *load(const char *fn, long *len) {
    FILE *fp = fopen(fn, "rb");
    if (!fp) { perror(fn); exit(1); }
    fseek(fp, 0, SEEK_END);
    *len = ftell(fp);
    rewind(fp);
    char *b = malloc(*len + 1);
    if (!b || fread(b, 1, *len, fp) != (size_t)*len) { perror(fn); exit(1); }
    fclose(fp);
    return b;
}

int main(int argc, char **argv) {
    int per = 10000, qper = 1 << 20, level = 9, c;
    extern char *optarg;
    extern int optind;

    while ((c = getopt(argc, argv, "n:q:l:")) != -1) {
        switch (c) {
        case 'n': per = atoi(optarg); break;
        case 'q': qper = atoi(optarg); break;
        case 'l': level = atoi(optarg); break;
        default:
            fprintf(stderr, "Usage: slice_bench [-n names] [-q bytes] [-l level] names [quals]\n");
            return 1;
        }
    }
    if (optind >= argc) {
        fprintf(stderr, "Usage: slice_bench [-n names] [-q bytes] [-l level] names [quals]\n");
        return 1;
    }

    long n;
    char *b = load(argv[optind], &n);
    long s = 0, cnt = 0, nslice = 0, nnames = 0;
    uint64_t osz = 0;
    double t0 = cpu_now();
    for (long i = 0; i < n; i++) {
        if (b[i] != '\n')
            continue;
        nnames++;
        if (++cnt == per || i == n - 1) {
            int ol = 0, ls = 0;
            uint8_t *o = tok3_encode_names(b + s, (int)(i + 1 - s), level, 0,
                                           &ol, &ls);
            if (!o) { fprintf(stderr, "name encode failed\n"); return 1; }
            osz += ol;
            free(o);
            s = i + 1; cnt = 0; nslice++;
        }
    }
    double t1 = cpu_now();
    printf("names   : %ld names in %ld slices, %ld -> %llu bytes, %.3f s cpu, %.1f ns/byte\n",
           nnames, nslice, n, (unsigned long long)osz, t1 - t0,
           (t1 - t0) * 1e9 / (n ? n : 1));
    free(b);

    if (optind + 1 < argc) {
        b = load(argv[optind + 1], &n);
        osz = 0; nslice = 0;
        t0 = cpu_now();
        for (long off = 0; off < n; off += qper) {
            unsigned int len = n - off < qper ? n - off : qper, ol = 0;
            unsigned char *o = rans_compress_4x16((unsigned char *)b + off,
                                                  len, &ol, 1);
            if (!o) { fprintf(stderr, "rans encode failed\n"); return 1; }
            osz += ol;
            free(o);
            nslice++;
        }
        t1 = cpu_now();
        printf("quality : %ld slices, %ld -> %llu bytes, %.3f s cpu, %.1f ns/byte\n",
               nslice, n, (unsigned long long)osz, t1 - t0,
               (t1 - t0) * 1e9 / (n ? n : 1));
        free(b);
    }
    return 0;
}

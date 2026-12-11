/*
 * Linkage disequilibrium (r^2, site mode) between a handful of focal sites
 * and every other site, or within a dense block of consecutive sites.
 *
 * usage: ldscan file.trees focal NFOCAL [NGROUPS]
 *        ldscan file.trees block NSITES [NGROUPS]
 *
 * With NGROUPS > 1 the samples are dealt round-robin into that many groups and
 * r^2 is computed within each group (one sample set per group).
 *
 * Prints the matrix shape, the mean and range of r^2, CPU time of the LD call
 * and the process high-water mark.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <err.h>
#include <sys/resource.h>

#include <tskit.h>

#define check_tsk_error(val)                                                            \
    if ((val) < 0) {                                                                    \
        errx(EXIT_FAILURE, "line %d: %s", __LINE__, tsk_strerror(val));                 \
    }

static double
cpu_seconds(void)
{
    struct rusage u;
    getrusage(RUSAGE_SELF, &u);
    return u.ru_utime.tv_sec + u.ru_utime.tv_usec * 1e-6;
}

static double
max_rss_mib(void)
{
    struct rusage u;
    getrusage(RUSAGE_SELF, &u);
#ifdef __APPLE__
    return u.ru_maxrss / (1024.0 * 1024.0);
#else
    return u.ru_maxrss / 1024.0;
#endif
}

int
main(int argc, char **argv)
{
    tsk_treeseq_t ts;
    tsk_id_t *rows, *cols;
    tsk_size_t num_sites, num_samples, nr = 0, nc = 0, j, k, g, ng = 1, nres;
    tsk_size_t *sizes;
    tsk_id_t *sets;
    const tsk_id_t *samples;
    double *result, t0, t1, mean = 0, before, lo = 0, hi = 0;
    tsk_size_t num_nan = 0;
    int ret;

    if (argc != 4 && argc != 5) {
        errx(EXIT_FAILURE, "usage: ldscan file.trees focal|block N [NGROUPS]");
    }
    ret = tsk_treeseq_load(&ts, argv[1], 0);
    check_tsk_error(ret);
    num_sites = tsk_treeseq_get_num_sites(&ts);
    num_samples = tsk_treeseq_get_num_samples(&ts);
    k = (tsk_size_t) atol(argv[3]);
    if (k == 0 || k > num_sites) {
        errx(EXIT_FAILURE, "N must be between 1 and %lld", (long long) num_sites);
    }
    if (argc == 5) {
        ng = (tsk_size_t) atol(argv[4]);
        if (ng == 0 || ng > num_samples) {
            errx(EXIT_FAILURE, "NGROUPS must be between 1 and %lld", (long long) num_samples);
        }
    }
    rows = malloc(num_sites * sizeof(*rows));
    cols = malloc(num_sites * sizeof(*cols));
    if (strcmp(argv[2], "focal") == 0) {
        for (j = 0; j < k; j++) {
            rows[nr++] = (tsk_id_t)(j * (num_sites / k) + num_sites / (2 * k));
        }
        for (j = 0; j < num_sites; j++) {
            cols[nc++] = (tsk_id_t) j;
        }
    } else {
        for (j = 0; j < k; j++) {
            rows[nr++] = (tsk_id_t) j;
            cols[nc++] = (tsk_id_t) j;
        }
    }
    nres = nr * nc * ng;
    result = calloc(nres, sizeof(*result));
    sizes = calloc(ng, sizeof(*sizes));
    sets = malloc(num_samples * sizeof(*sets));
    if (rows == NULL || cols == NULL || result == NULL || sizes == NULL || sets == NULL) {
        errx(EXIT_FAILURE, "out of memory");
    }
    samples = tsk_treeseq_get_samples(&ts);
    k = 0;
    for (g = 0; g < ng; g++) {
        for (j = g; j < num_samples; j += ng) {
            sets[k++] = samples[j];
            sizes[g]++;
        }
    }
    before = max_rss_mib();
    t0 = cpu_seconds();
    ret = tsk_treeseq_r2(&ts, ng, sizes, sets, nr, rows, NULL, nc, cols, NULL, 0, result);
    t1 = cpu_seconds();
    check_tsk_error(ret);
    for (j = 0; j < nres; j++) {
        if (result[j] != result[j]) {
            num_nan++; /* a monomorphic site in the pair */
            continue;
        }
        if (j == num_nan) {
            lo = hi = result[j]; /* first defined value */
        }
        lo = result[j] < lo ? result[j] : lo;
        hi = result[j] > hi ? result[j] : hi;
        mean += result[j];
    }
    mean /= (double) (nres - num_nan + (num_nan == nres));
    printf("samples=%lld sites=%lld groups=%lld matrix=%lldx%lld (%.1f MiB)\n",
        (long long) num_samples, (long long) num_sites, (long long) ng, (long long) nr,
        (long long) nc, nres * sizeof(double) / (1024.0 * 1024.0));
    printf("r2 mean=%.10f min=%.6g max=%.6g (%lld undefined)\n", mean, lo, hi,
        (long long) num_nan);
    printf("ld cpu=%.2fs  max rss=%.1f MiB (%.1f MiB before the call)\n", t1 - t0,
        max_rss_mib(), before);
    free(rows);
    free(cols);
    free(sizes);
    free(sets);
    free(result);
    tsk_treeseq_free(&ts);
    return 0;
}

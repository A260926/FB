/* Batch of exact Wilcoxon p-values, the way a per-feature screening job
 * calls Rmath: one signed-rank test per paired feature (n = pairs left after
 * dropping zero differences) and a rank-sum test per unpaired feature.
 * Prints CPU time per 1000 tests. */
#define MATHLIB_STANDALONE 1
#include <Rmath.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <math.h>
#include <sys/resource.h>

static uint64_t rng = 0x853c49e6748fea9bULL;
static double unif(void)
{
    rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17;
    return (double)(rng >> 11) * (1.0 / 9007199254740992.0);
}

static double cpu_seconds(void)
{
    struct rusage r;
    getrusage(RUSAGE_SELF, &r);
    return r.ru_utime.tv_sec + r.ru_stime.tv_sec
	+ 1e-6 * (r.ru_utime.tv_usec + r.ru_stime.tv_usec);
}

int main(int argc, char **argv)
{
    int paired = argc > 1 ? atoi(argv[1]) : 3000;
    int unpaired = argc > 2 ? atoi(argv[2]) : 200;
    static const int cohort[] = {30, 64, 120, 200};
    double sum = 0, t0, t1;
    int i;

    t0 = cpu_seconds();
    for (i = 0; i < paired; i++) {
	int N = cohort[i % 4];
	int n = N - (int)(unif() * unif() * 0.4 * N);
	double u = n * (n + 1) / 2.0;
	double v = floor(u * unif());
	double lo = psignrank(v, n, 1, 0), hi = psignrank(v - 1, n, 0, 0);
	sum += fmin(1.0, 2 * fmin(lo, hi));
    }
    t1 = cpu_seconds();
    printf("signed-rank: %d tests, %.3f ms CPU per 1000\n", paired, 1e6 * (t1 - t0) / paired);

    t0 = cpu_seconds();
    for (i = 0; i < unpaired; i++) {
	int m = 52 + (int)(unif() * 20), n = 52 + (int)(unif() * 20);
	double q = floor(m * n * unif());
	double lo = pwilcox(q, m, n, 1, 0), hi = pwilcox(q - 1, m, n, 0, 0);
	sum += fmin(1.0, 2 * fmin(lo, hi));
    }
    t1 = cpu_seconds();
    printf("rank-sum:    %d tests, %.3f ms CPU per 1000\n", unpaired, 1e6 * (t1 - t0) / unpaired);
    printf("checksum %.17g\n", sum);
    signrank_free();
    wilcox_free();
    return 0;
}

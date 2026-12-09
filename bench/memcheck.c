/* Heap high-water and post-cleanup residual measurement.
 * Uses the allocator's own zone counters, so freed blocks do not count even
 * if the OS pages have not been returned yet. Prints:
 *   in-use bytes at startup, at the batch peak, and after the free APIs. */
#define MATHLIB_STANDALONE 1
#include <Rmath.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <math.h>
#include <malloc/malloc.h>

static uint64_t rng = 0xdeadbeefcafef00dULL;
static double unif(void)
{
    rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17;
    return (double)(rng >> 11) * (1.0 / 9007199254740992.0);
}

static size_t heap_in_use(void)
{
    malloc_statistics_t st;
    malloc_zone_statistics(malloc_default_zone(), &st);
    return st.size_in_use;
}

int main(void)
{
    static const int cohort[] = {30, 64, 120, 200, 231};
    size_t start = heap_in_use();
    size_t peak = start;
    double sink = 0;
    int i;

    /* alternating, mixed-size batch, same shape as the screening job */
    for (i = 0; i < 20000; i++) {
	int N = cohort[i % 5];
	int n = N - (int)(unif() * unif() * 0.4 * N);
	double u = n * (n + 1) / 2.0;
	double v = floor(u * unif());
	sink += psignrank(v, n, 1, 0) + psignrank(v - 1, n, 0, 0);
    }
    for (i = 0; i < 4000; i++) {
	int m = 52 + (int)(unif() * 20), n = 52 + (int)(unif() * 20);
	double q = floor(m * n * unif());
	sink += pwilcox(q, m, n, 1, 0) + pwilcox(q - 1, m, n, 0, 0);
    }
    peak = heap_in_use();

    /* exercise density and quantile paths too, so their tables exist */
    for (i = 0; i < 500; i++) {
	int n = 40 + (int)(unif() * 190);
	sink += dsignrank(floor(unif() * n * (n + 1) / 2), n, 0);
	sink += qsignrank(unif(), n, 1, 0);
	int m = 50 + (int)(unif() * 22), nn = 50 + (int)(unif() * 22);
	sink += dwilcox(floor(unif() * m * nn), m, nn, 0);
	sink += qwilcox(unif(), m, nn, 1, 0);
    }
    peak = heap_in_use() > peak ? heap_in_use() : peak;

    signrank_free();
    wilcox_free();
    size_t after = heap_in_use();

    printf("heap start:      %zu bytes\n", start);
    printf("heap peak total: %zu bytes (delta %zu)\n", peak, peak - start);
    printf("heap after free: %zu bytes (delta %zu)\n", after, after - start);
    printf("sink %.17g\n", sink);
    return 0;
}

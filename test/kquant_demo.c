/* Latency-window summary demo for kquant.h.
 *
 * Builds one window of request records per traffic shape, then runs the
 * three summaries the dashboard needs: a full sort (for the histogram
 * export), p50/p90/p99/p99.9 and the 100 fastest requests. Prints how many
 * times the record comparator was called, normalised per element.
 *
 * usage: kquant_demo [window_size]
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include "kquant.h"

typedef struct {
	uint32_t lat_us;   /* request latency */
	uint32_t svc;      /* service id */
	uint64_t ts;       /* arrival time */
} req_t;

static unsigned long long n_cmp;

static inline int req_lt(const req_t *a, const req_t *b)
{
	++n_cmp;
	return a->lat_us < b->lat_us;
}
#define req_lt_m(a, b) req_lt(&(a), &(b))

KQUANT_INIT(req, req_t, req_lt_m)

static uint64_t rng_state = 11;
static uint32_t rng(void)
{
	rng_state ^= rng_state << 13; rng_state ^= rng_state >> 7; rng_state ^= rng_state << 17;
	return (uint32_t)rng_state;
}

static const char *shapes[] = { "random", "counter", "decay", "diurnal", "reset", "flat" };
#define N_SHAPES 6

static void fill(req_t *a, size_t n, int shape)
{
	size_t i;
	for (i = 0; i < n; ++i) {
		uint32_t v;
		switch (shape) {
		case 0: v = rng() % 1000000; break;                 /* random */
		case 1: v = (uint32_t)i * 3; break;                 /* monotone counter */
		case 2: v = (uint32_t)(n - i) * 3; break;           /* decaying */
		case 3: v = (uint32_t)(i < n/2? i : n - i) * 3; break; /* rise, then fall */
		case 4: v = (uint32_t)(i % 4096) * 7; break;        /* periodic reset */
		default: v = rng() % 8; break;                      /* few distinct values */
		}
		a[i].lat_us = v; a[i].svc = rng() % 64; a[i].ts = i;
	}
}

int main(int argc, char *argv[])
{
	size_t n = argc > 1? (size_t)atol(argv[1]) : 200000, i;
	static const double q[4] = { 0.5, 0.9, 0.99, 0.999 };
	req_t *a = (req_t*)malloc(sizeof(req_t) * n), out[4];
	double nlog = (double)n * log2((double)n);
	int s;
	printf("%-8s %12s %14s %12s\n", "shape", "sort/nlogn", "4-quantile/n", "top100/n");
	for (s = 0; s < N_SHAPES; ++s) {
		unsigned long long c_sort, c_q, c_top;
		fill(a, n, s); n_cmp = 0;
		ks_introsort(req, n, a);
		c_sort = n_cmp;
		for (i = 1; i < n; ++i)
			if (a[i].lat_us < a[i-1].lat_us) { fprintf(stderr, "unsorted output\n"); return 1; }
		fill(a, n, s); n_cmp = 0;
		kq_quantiles(req, n, a, 4, q, out);
		c_q = n_cmp;
		fill(a, n, s); n_cmp = 0;
		kq_topk(req, n, a, 100);
		c_top = n_cmp;
		printf("%-8s %12.2f %14.2f %12.2f   p50=%u p99=%u\n", shapes[s], c_sort / nlog,
			   (double)c_q / n, (double)c_top / n, out[0].lat_us, out[2].lat_us);
	}
	free(a);
	return 0;
}

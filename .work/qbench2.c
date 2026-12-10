/* Clean decode throughput benchmark: batch-timed rounds, no alloc hooks. */
#define QOI_IMPLEMENTATION
#include "qoi.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

static uint64_t now_ns(void) {
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000000000ULL + ts.tv_nsec;
}

static unsigned char *load(const char *p, int *n) {
	FILE *f = fopen(p, "rb");
	if (!f) { perror("fopen"); exit(2); }
	fseek(f, 0, SEEK_END);
	long sz = ftell(f);
	fseek(f, 0, SEEK_SET);
	unsigned char *b = malloc((size_t)sz);
	if (fread(b, 1, (size_t)sz, f) != (size_t)sz) { fprintf(stderr, "short read\n"); exit(2); }
	fclose(f);
	*n = (int)sz;
	return b;
}

static int cmp_u64(const void *a, const void *b) {
	uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
	return (x > y) - (x < y);
}

int main(int argc, char **argv) {
	if (argc < 3) { fprintf(stderr, "usage: qbench2 <file> <iters> [rounds] [ch]\n"); return 2; }
	int size;
	unsigned char *buf = load(argv[1], &size);
	int iters = atoi(argv[2]);
	int rounds = argc > 3 ? atoi(argv[3]) : 7;
	int ch = argc > 4 ? atoi(argv[4]) : 4;

	qoi_desc d0;
	void *w = qoi_decode(buf, size, &d0, ch);
	if (!w) { printf("decode failed\n"); return 1; }
	free(w);
	uint64_t pixels = (uint64_t)d0.width * d0.height;

	uint64_t *times = malloc(sizeof(uint64_t) * (size_t)rounds);
	volatile unsigned char sink = 0;
	for (int r = 0; r < rounds; r++) {
		uint64_t t0 = now_ns();
		for (int i = 0; i < iters; i++) {
			qoi_desc d;
			void *px = qoi_decode(buf, size, &d, ch);
			if (!px) { printf("decode failed iter %d\n", i); return 1; }
			sink ^= ((unsigned char *)px)[0];
			free(px);
		}
		uint64_t t1 = now_ns();
		times[r] = t1 - t0;
	}
	qsort(times, (size_t)rounds, sizeof(uint64_t), cmp_u64);
	uint64_t med = times[rounds / 2];
	uint64_t best = times[0];
	double med_per = (double)med / iters / 1e6;
	double best_per = (double)best / iters / 1e6;
	printf("%s ch=%d %ux%u iters=%d rounds=%d | median %.4fms/dec (%.2f mpps) best %.4fms (%.2f mpps) sink=%u\n",
		argv[1], ch, d0.width, d0.height, iters, rounds,
		med_per, pixels / (med_per / 1000.0) / 1e6,
		best_per, pixels / (best_per / 1000.0) / 1e6, (unsigned)sink);
	return 0;
}

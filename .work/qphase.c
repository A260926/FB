/* Phase timing: validate-only vs full qoi_decode, against the new qoi.h. */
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
	fseek(f, 0, SEEK_END);
	long sz = ftell(f);
	fseek(f, 0, SEEK_SET);
	unsigned char *b = malloc((size_t)sz);
	fread(b, 1, (size_t)sz, f);
	fclose(f);
	*n = (int)sz;
	return b;
}

int main(int argc, char **argv) {
	if (argc < 3) { fprintf(stderr, "usage: qphase <file> <iters>\n"); return 2; }
	int size;
	unsigned char *buf = load(argv[1], &size);
	int iters = atoi(argv[2]);
	unsigned int w = (buf[4] << 24) | (buf[5] << 16) | (buf[6] << 8) | buf[7];
	unsigned int h = (buf[8] << 24) | (buf[9] << 16) | (buf[10] << 8) | buf[11];

	/* warmup */
	volatile int sink = 0;
	for (int i = 0; i < 50; i++) sink += qoi_validate_stream(buf, size, w, h);

	uint64_t tv = 0, bv = UINT64_MAX;
	for (int i = 0; i < iters; i++) {
		uint64_t t0 = now_ns();
		int r = qoi_validate_stream(buf, size, w, h);
		uint64_t t1 = now_ns();
		tv += t1 - t0;
		if (t1 - t0 < bv) bv = t1 - t0;
		sink += r;
	}

	qoi_desc d;
	void *warm = qoi_decode(buf, size, &d, 4);
	free(warm);
	uint64_t td = 0, bd = UINT64_MAX;
	for (int i = 0; i < iters; i++) {
		qoi_desc dd;
		uint64_t t0 = now_ns();
		void *px = qoi_decode(buf, size, &dd, 4);
		uint64_t t1 = now_ns();
		td += t1 - t0;
		if (t1 - t0 < bd) bd = t1 - t0;
		free(px);
	}
	fprintf(stderr, "sink=%d %ux%u size=%d\n", (int)sink, w, h, size);
	printf("validate: avg=%.3fms best=%.3fms | decode+validate: avg=%.3fms best=%.3fms\n",
		(double)tv / iters / 1e6, (double)bv / 1e6,
		(double)td / iters / 1e6, (double)bd / 1e6);
	return 0;
}

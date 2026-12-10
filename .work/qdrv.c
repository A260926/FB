/* Test driver for hardened qoi.h - scratch tool, not part of the library. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>
#include <sys/resource.h>

static size_t g_alloc_cur = 0;
static size_t g_alloc_peak = 0;
static long   g_alloc_count = 0;

static void *track_malloc(size_t sz) {
	void *p = malloc(sz ? sz : 1);
	if (p) {
		g_alloc_cur += sz;
		g_alloc_count++;
		if (g_alloc_cur > g_alloc_peak) g_alloc_peak = g_alloc_cur;
	}
	return p;
}
static void track_free(void *p) {
	if (p) free(p);
}

#define QOI_MALLOC(sz) track_malloc(sz)
#define QOI_FREE(p)    track_free(p)

#define QOI_IMPLEMENTATION
#include "qoi.h"

static unsigned char *load_file(const char *path, int *out_size) {
	FILE *f = fopen(path, "rb");
	if (!f) { perror("fopen"); return NULL; }
	fseek(f, 0, SEEK_END);
	long sz = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (sz < 0) { fclose(f); return NULL; }
	unsigned char *buf = malloc((size_t)sz ? (size_t)sz : 1);
	if (!buf) { fclose(f); return NULL; }
	size_t rd = fread(buf, 1, (size_t)sz, f);
	fclose(f);
	if (rd != (size_t)sz) { free(buf); return NULL; }
	*out_size = (int)sz;
	return buf;
}

static uint64_t now_ns(void) {
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (uint64_t)ts.tv_sec * 1000000000ULL + ts.tv_nsec;
}

static int mode_dump(int argc, char **argv) {
	const char *path = argv[2];
	int ch = atoi(argv[3]);
	const char *outpath = argv[4];
	int size;
	unsigned char *buf = load_file(path, &size);
	if (!buf) return 2;
	qoi_desc desc;
	void *px = qoi_decode(buf, size, &desc, ch);
	if (!px) {
		printf("FAIL %s ch=%d (decode returned NULL)\n", path, ch);
		free(buf);
		return 1;
	}
	FILE *o = fopen(outpath, "wb");
	if (!o) { perror("fopen out"); return 2; }
	int outch = ch == 0 ? desc.channels : ch;
	size_t bytes = (size_t)desc.width * desc.height * outch;
	if (fwrite(px, 1, bytes, o) != bytes) { perror("fwrite"); return 2; }
	fclose(o);
	printf("OK %s ch_req=%d ch_out=%d %ux%u cs=%u bytes=%zu qoi_peak=%zu\n",
		path, ch, outch, desc.width, desc.height, desc.colorspace, bytes, g_alloc_peak);
	free(px);
	free(buf);
	return 0;
}

static int mode_mem(int argc, char **argv) {
	const char *path = argv[2];
	int ch = argc > 3 ? atoi(argv[3]) : 0;
	int size;
	unsigned char *buf = load_file(path, &size);
	if (!buf) return 2;
	struct rusage ru_before, ru_after;
	getrusage(RUSAGE_SELF, &ru_before);
	qoi_desc desc;
	void *px = qoi_decode(buf, size, &desc, ch);
	getrusage(RUSAGE_SELF, &ru_after);
	long maxrss_kb = ru_after.ru_maxrss; /* macOS: bytes? Darwin ru_maxrss is bytes; Linux KB */
	printf("MEM %s ch=%d result=%s", path, ch, px ? "OK" : "FAIL");
	if (px) {
		printf(" %ux%u ch=%u", desc.width, desc.height, desc.channels);
		free(px);
	}
	printf(" qoi_alloc_peak=%zu qoi_allocs=%ld maxrss_field=%ld\n",
		g_alloc_peak, g_alloc_count, maxrss_kb);
	free(buf);
	return px ? 0 : 1;
}

static int mode_bench(int argc, char **argv) {
	const char *path = argv[2];
	int ch = atoi(argv[3]);
	int iters = atoi(argv[4]);
	int size;
	unsigned char *buf = load_file(path, &size);
	if (!buf) return 2;
	qoi_desc desc0;
	void *warm = qoi_decode(buf, size, &desc0, ch);
	if (!warm) { printf("BENCH decode failed\n"); return 1; }
	size_t pxbytes = (size_t)desc0.width * desc0.height * (ch == 0 ? desc0.channels : ch);
	uint64_t best = UINT64_MAX, sum = 0;
	for (int i = 0; i < iters; i++) {
		qoi_desc desc;
		uint64_t t0 = now_ns();
		void *px = qoi_decode(buf, size, &desc, ch);
		uint64_t t1 = now_ns();
		if (!px) { printf("BENCH decode failed on iter %d\n", i); return 1; }
		free(px);
		uint64_t dt = t1 - t0;
		if (dt < best) best = dt;
		sum += dt;
	}
	double avg_ms = (double)sum / iters / 1e6;
	double best_ms = (double)best / 1e6;
	double mpps_avg = ((double)desc0.width * desc0.height) / (avg_ms / 1000.0) / 1e6;
	double mpps_best = ((double)desc0.width * desc0.height) / (best_ms / 1000.0) / 1e6;
	printf("BENCH %s ch=%d %ux%u size=%d pxbytes=%zu iters=%d avg=%.3fms best=%.3fms avg_mpps=%.2f best_mpps=%.2f\n",
		path, ch, desc0.width, desc0.height, size, pxbytes, iters, avg_ms, best_ms, mpps_avg, mpps_best);
	free(buf);
	return 0;
}

int main(int argc, char **argv) {
	if (argc < 2) {
		fprintf(stderr, "usage: qdrv dump|mem|bench ...\n");
		return 2;
	}
	if (!strcmp(argv[1], "dump") && argc >= 5) return mode_dump(argc, argv);
	if (!strcmp(argv[1], "mem") && argc >= 3) return mode_mem(argc, argv);
	if (!strcmp(argv[1], "bench") && argc >= 5) return mode_bench(argc, argv);
	fprintf(stderr, "bad invocation\n");
	return 2;
}

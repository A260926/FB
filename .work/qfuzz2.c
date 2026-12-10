/* Standalone/libFuzzer harness for the hardened qoi_decode.
   Built either with -fsanitize=fuzzer or as a plain standalone with a
   deterministic pseudo-random mutator driven by qfuzz_main(). */
#define QOI_IMPLEMENTATION
#include "qoi.h"
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

static void exercise(const uint8_t *data, size_t size) {
	qoi_desc desc;
	void *p;
	p = qoi_decode((const void *)data, (int)size, &desc, 0);
	if (p) free(p);
	p = qoi_decode((const void *)data, (int)size, &desc, 3);
	if (p) free(p);
	p = qoi_decode((const void *)data, (int)size, &desc, 4);
	if (p) free(p);
}

#ifdef QFUZZ_STANDALONE
static uint64_t rng_state = 0x123456789abcdefULL;
static const uint8_t fuzz_tags[] = {0xfe,0xff,0x80,0xc0,0xfd,0xfc,0x00,0x40,0x01,0x3f,0xbf,0xc1};
static uint64_t xr(void) {
	uint64_t x = rng_state;
	x ^= x << 13; x ^= x >> 7; x ^= x << 17;
	rng_state = x;
	return x;
}

int main(int argc, char **argv) {
	long iters = argc > 1 ? atol(argv[1]) : 2000000;
	const char *seedpath = argc > 2 ? argv[2] : NULL;
	uint8_t base[4096];
	size_t base_len = 0;
	if (seedpath) {
		FILE *f = fopen(seedpath, "rb");
		if (f) {
			base_len = fread(base, 1, sizeof(base), f);
			fclose(f);
		}
	}
	if (base_len == 0) {
		static const uint8_t seed[] = {
			'q','o','i','f', 0,0,0,4, 0,0,0,4, 4,0,
			0xfe, 1,2,3, 0xff, 4,5,6, 7, 0xc0, 0,0,0,0,0,0,0,1
		};
		memcpy(base, seed, sizeof(seed));
		base_len = sizeof(seed);
	}
	static uint8_t buf[1 << 20];
	for (long it = 0; it < iters; it++) {
		size_t n = base_len;
		memcpy(buf, base, n);
		int muts = 1 + (int)(xr() % 8);
		for (int m = 0; m < muts; m++) {
			int kind = (int)(xr() % 6);
			if (kind == 0 && n > 0) {
				buf[xr() % n] = (uint8_t)(xr() & 0xff);
			} else if (kind == 1 && n > 1) {
				n = xr() % n;
			} else if (kind == 2 && n < sizeof(buf) - 8) {
				buf[n++] = (uint8_t)(xr() & 0xff);
			} else if (kind == 3 && n < sizeof(buf) - 1) {
				size_t pos = xr() % (n + 1);
				memmove(buf + pos + 1, buf + pos, n - pos);
				buf[pos] = (uint8_t)(xr() & 0xff);
				n++;
			} else if (kind == 4 && n > 2) {
				buf[xr() % n] = fuzz_tags[xr() % (sizeof(fuzz_tags) / sizeof(fuzz_tags[0]))];
			} else if (n > 0) {
				size_t pos = xr() % n;
				if (n < sizeof(buf)) { buf[n] = buf[pos]; n++; }
			}
		}
		exercise(buf, n);
	}
	fprintf(stderr, "standalone fuzz done: %ld iterations\n", iters);
	return 0;
}
#else
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
	exercise(data, size);
	return 0;
}
#endif

/*
 * libFuzzer entry point for the bounded evbuffer failure-atomicity
 * model.  The bounded action set and the checking core are shared with
 * the deterministic driver (test/buffer_atomic_contract.c) through
 * test/buffer_atomic_model.h.
 *
 * The first 8 bytes of the input select the seed; a fixed, bounded
 * number of model operations is then generated from that seed.  On any
 * mismatch the seed, the operation index and the first differing field
 * are printed (never the whole buffer contents) and the process aborts.
 *
 * Build (with a fuzzing engine):
 *   cc -std=c99 -fsanitize=address,undefined,fuzzer -I. -Iinclude \
 *      -I<build>/include test/buffer_atomic_fuzz.c \
 *      <build>/lib/libevent_core.a -o buffer_atomic_fuzz
 *
 * Or standalone replay of a single input file:
 *   cc -std=c99 -DBAT_FUZZ_STANDALONE ... -o buffer_atomic_replay
 *   ./buffer_atomic_replay <input-file>
 */

#include "buffer_atomic_model.h"

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

/* Number of bounded model operations per input. */
#define BAT_FUZZ_OPS 120

static void
fuzz_report(void *ctx, const char *msg)
{
	(void)ctx;
	fprintf(stderr, "buffer_atomic_fuzz: %s\n", msg);
	abort();
}

int
LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	unsigned long long seed = 0;
	struct bat_model m;
	size_t i;

	if (size < 8)
		return 0;
	for (i = 0; i < 8; ++i)
		seed |= (unsigned long long)data[i] << (8 * i);

	bat_model_init(&m, BAT_FUZZ_OPS, fuzz_report, NULL);
	bat_model_run(&m, seed, BAT_FUZZ_OPS);
	bat_model_free(&m);
	return 0;
}

#ifdef BAT_FUZZ_STANDALONE
int
main(int argc, char **argv)
{
	FILE *f;
	unsigned char buf[64];
	size_t n;
	if (argc < 2) {
		fprintf(stderr, "usage: %s <input-file>\n", argv[0]);
		return 2;
	}
	f = fopen(argv[1], "rb");
	if (!f) {
		perror(argv[1]);
		return 2;
	}
	n = fread(buf, 1, sizeof buf, f);
	fclose(f);
	return LLVMFuzzerTestOneInput(buf, n);
}
#endif

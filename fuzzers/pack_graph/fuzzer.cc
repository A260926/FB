/*
 * libFuzzer adapter for the PDG1 pack graph harness.
 *
 * Exports:
 *   int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);
 *   size_t LLVMFuzzerCustomMutator(uint8_t *data, size_t size, size_t max_size,
 *                                  unsigned int seed);
 *
 * Malformed descriptions are ignored (return 0).  A description that parses
 * but is semantically illegal is rejected before production code is called
 * (also return 0).  Only a genuine divergence between the interpreter-built
 * pack and the production indexer makes the fuzz target fail.
 */
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "../../fuzzers/standalone_driver.h"
#include "cli.h"
#include "mutator.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	uint64_t seed = 0;
	if (size)
		seed = (((uint64_t)data[0] << 32) | (uint64_t)size);

	std::string diagnostic;
	int result = test_one_input(data, size, seed, &diagnostic);
	if (result != 0) {
		/* A genuine divergence must fail the campaign, not be swallowed. */
		fprintf(stderr, "pack_graph divergence: %s\n", diagnostic.c_str());
		abort();
	}
	return 0;
}

extern "C" size_t LLVMFuzzerCustomMutator(uint8_t *data, size_t size,
		size_t max_size, unsigned int seed)
{
	std::string diagnostic;
	size_t out_size = 0;
	if (custom_mutate(data, size, data, max_size, seed, &out_size,
			&diagnostic) != 0) {
		/* The input could not be mutated into a legal graph; keep it as-is
		 * (libFuzzer convention) rather than fabricating a replacement. */
		return size;
	}
	if (out_size > max_size)
		return size;
	return out_size;
}

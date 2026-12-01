/*
 * Shared entry points for the pack_graph fuzzers.
 *
 * These helpers are used by replay.cc, fuzzer.cc and the libFuzzer adapters.
 * LLVMFuzzerTestOneInput and LLVMFuzzerCustomMutator are exported from the
 * adapter translation units; their signatures are fixed by libFuzzer.
 */
#ifndef INCLUDE_pack_graph_cli_h__
#define INCLUDE_pack_graph_cli_h__

#include <cstddef>
#include <cstdint>
#include <string>

/* Maximum input size accepted by the fuzz entry points (mutator MaxSize). */
constexpr size_t kPackGraphMaxSize = 1024 * 1024;

/*
 * Core test-one-input body.  Returns 0 when the input is consistent or was
 * ignored as malformed, and non-zero when a genuine divergence was found.
 * `seed` is only used for failure artifacts.
 */
int test_one_input(const uint8_t *data, size_t size, uint64_t seed,
		std::string *diagnostic);

/*
 * Core custom-mutator body.  Mutates `input` into `out` without exceeding
 * `max_size`.  On success returns the new length through `out_size` and
 * returns 0; a nonzero return means the input could not be mutated (the
 * caller keeps the original).  `out` may alias `input`.
 */
int custom_mutate(const uint8_t *input, size_t input_size, uint8_t *out,
		size_t max_size, unsigned int seed, size_t *out_size,
		std::string *diagnostic);

#endif

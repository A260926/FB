/*
 * Deterministic PDG1 generator.
 *
 * The generator builds legal graphs from a seed (no randomness from libc or
 * time), so `--generate SEED COUNT DIR` produces identical files on every run
 * and platform.  It deliberately emits multi-layer mixed REF/OFS chains, a
 * forward REF case, borrows copy/insert boundaries and uses a FEED plan
 * containing a zero pause step.
 */
#ifndef INCLUDE_pack_graph_generator_h__
#define INCLUDE_pack_graph_generator_h__

#include "graph.h"

#include <cstdint>
#include <string>
#include <vector>

namespace pack_graph {

/*
 * Produce `count` legal graph descriptions derived from `seed`.  Returns false
 * only if the generator itself could not derive a legal graph (a programming
 * error, not an input error).  The generated texts are canonical PDG1.
 */
bool generate_graphs(uint64_t seed, int count,
		std::vector<std::string> *out, std::string *error);

/* Generate a single graph; used by tests to construct cases deterministically. */
bool generate_graph(uint64_t seed, Graph *out, std::string *error);

} /* namespace pack_graph */

#endif

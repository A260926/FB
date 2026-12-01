/*
 * Structured mutator for PDG1 graphs.
 *
 * A mutation is applied to a candidate copy of the parsed graph; the caller's
 * original description is never modified.  If the candidate fails validation
 * (duplicate OIDs, out-of-bounds copies, cycles, illegal OFS ordering, size
 * limits, malformed text) that candidate is rejected; other mutation kinds are
 * then tried in the same PRNG stream.  If nothing legal can be produced the
 * mutator reports Rejected and the original description stands.
 *
 * Nodes that the mutation did not select keep their identity and instructions.
 * Descendants are re-derived from the edited instruction list by the normal
 * interpreter/builder pipeline, so OIDs, REF base identities and OFS distances
 * are recomputed as a consequence of rebuilding the pack, never patched in
 * place on stale bytes.
 */
#ifndef INCLUDE_pack_graph_mutator_h__
#define INCLUDE_pack_graph_mutator_h__

#include "graph.h"

#include <cstdint>
#include <string>

namespace pack_graph {

enum class MutationKind {
	BlobContent,
	InsertContent,
	Reorder,
	SwitchEncoding,
	FeedPlan,
};

const char *mutation_kind_name(MutationKind kind);

struct MutateResult {
	enum class Status {
		Ok,        /* a legal graph was produced */
		Rejected,  /* no legal candidate; caller keeps the original */
		Invalid,   /* the input description itself was unusable */
	} status = Status::Invalid;
	std::string text;    /* new PDG1 text when Ok */
	std::string reason;  /* explanation for Rejected/Invalid */
	uint64_t seed = 0;
	MutationKind kind = MutationKind::BlobContent;
};

/* Deterministically apply one named mutation kind. */
MutateResult mutate_graph_kind(const Graph &base, uint64_t seed,
		MutationKind kind, size_t max_output);

/*
 * Deterministically mutate `input` using `seed`.  The same (input, seed)
 * pair always produces the same result text.  `max_output` bounds the new
 * description's byte size; exceeding it is treated as a rejection.
 */
MutateResult mutate_graph(const std::string &input, uint64_t seed,
		size_t max_output);

/* SplitMix64-based deterministic PRNG, so fuzz corpora replay identically
 * across platforms and libc versions. */
class Rng {
public:
	explicit Rng(uint64_t seed) : state_(seed) {}
	uint64_t next();
	uint64_t below(uint64_t bound); /* uniform in [0,bound) */
	bool chance(uint32_t numerator, uint32_t denominator);

private:
	uint64_t state_;
};

} /* namespace pack_graph */

#endif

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
#include "mutator.h"

#include "pdbuild.h"
#include "shim.h"

#include <algorithm>
#include <cstdlib>

namespace pack_graph {

uint64_t Rng::next()
{
	uint64_t z = (state_ += 0x9e3779b97f4a7c15ULL);
	z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
	z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
	return z ^ (z >> 31);
}

uint64_t Rng::below(uint64_t bound)
{
	return bound ? (next() % bound) : 0;
}

bool Rng::chance(uint32_t numerator, uint32_t denominator)
{
	return below(denominator) < numerator;
}

namespace {

/* Change a blob's content in place.  The selected node keeps its id; only its
 * bytes change, so every descendant that copies from it changes too. */
bool mutate_blob_content(Node *node, Rng &rng)
{
	if (node->blob.empty()) {
		node->blob.push_back((unsigned char)(rng.below(256)));
		return true;
	}
	size_t pos = (size_t)rng.below(node->blob.size());
	unsigned char delta = (unsigned char)(1 + rng.below(255));
	node->blob[pos] = (unsigned char)(node->blob[pos] ^ delta);
	return true;
}

/* Append or alter an insert instruction, preserving the selected node's
 * identity (id/kind/base) but changing its instruction stream. */
bool mutate_insert_content(Node *node, Rng &rng)
{
	if (node->instructions.empty())
		return false;
	size_t pick = (size_t)rng.below(node->instructions.size());
	Instruction &ins = node->instructions[pick];
	if (ins.kind == Instruction::Kind::Insert) {
		if (!ins.bytes.empty() && rng.chance(1, 2)) {
			size_t pos = (size_t)rng.below(ins.bytes.size());
			ins.bytes[pos] =
				(unsigned char)(ins.bytes[pos] ^ (unsigned char)(1 + rng.below(255)));
		} else {
			unsigned char b = (unsigned char)(1 + rng.below(255));
			ins.bytes.push_back(b);
		}
	} else {
		/* Turn a copy into an insert of one byte, if representable. */
		ins.kind = Instruction::Kind::Insert;
		ins.bytes.assign(1, (unsigned char)(1 + rng.below(255)));
		ins.offset = ins.length = 0;
	}
	return true;
}

/* True when every OFS delta in `g` still points at a physically earlier node
 * under the current BASE order. */
static bool ofs_order_ok(const Graph *g)
{
	std::vector<uint64_t> position(kMaxNodes + 1, UINT64_MAX);
	for (size_t i = 0; i < g->base_order.size(); i++)
		position[(size_t)g->base_order[i]] = i;
	for (const auto &n : g->nodes) {
		if (n.kind != NodeKind::Delta || n.delta_kind != DeltaKind::Ofs)
			continue;
		if (position[(size_t)n.id] <= position[(size_t)n.base_id])
			return false;
	}
	return true;
}

/* Reorder two nodes in physical order, trying only swaps that keep every
 * OFS delta's base physically earlier.  Node bodies are untouched, so OIDs,
 * REF identities and instructions all stay stable; only the OFS distance
 * bytes, compressed lengths and outward SHA-1 change as a consequence of
 * rebuilding the pack. */
bool mutate_reorder(Graph *g, Rng &rng)
{
	if (g->base_order.size() < 2)
		return false;

	for (int attempt = 0; attempt < 32; attempt++) {
		size_t a = (size_t)rng.below(g->base_order.size());
		size_t b = (size_t)rng.below(g->base_order.size());
		if (a == b)
			continue;
		std::vector<int> saved = g->base_order;
		std::swap(g->base_order[a], g->base_order[b]);
		if (ofs_order_ok(g))
			return true;
		g->base_order = std::move(saved);
	}
	return false;
}

/* Flip a REF delta to OFS or vice versa, but only when the new form is
 * physically representable. */
bool mutate_switch_encoding(Graph *g, Rng &rng)
{
	std::vector<int> deltas;
	for (const auto &n : g->nodes)
		if (n.kind == NodeKind::Delta)
			deltas.push_back(n.id);
	if (deltas.empty())
		return false;
	int id = deltas[(size_t)rng.below(deltas.size())];
	Node *n = g->find(id);
	std::vector<uint64_t> position(kMaxNodes + 1, UINT64_MAX);
	for (size_t i = 0; i < g->base_order.size(); i++)
		position[(size_t)g->base_order[i]] = i;

	if (n->delta_kind == DeltaKind::Ofs) {
		n->delta_kind = DeltaKind::Ref;
		return true;
	}
	/* Ref -> Ofs is only representable if the base is physically earlier. */
	if (position[(size_t)n->base_id] >= position[(size_t)id])
		return false;
	n->delta_kind = DeltaKind::Ofs;
	return true;
}

/* Edit the delivery plan.  Zero entries are pauses; a plan may be extended
 * with another small chunk and a pause.  The plan never grows past the
 * finished pack: build_pack in the caller re-checks the real pack length. */
bool mutate_feed(Graph *g, Rng &rng)
{
	std::vector<uint64_t> &feed = g->feed;
	if (feed.empty()) {
		feed.push_back((uint64_t)rng.below(64));
		feed.push_back(0);
		feed.push_back(1 + rng.below(64));
		return true;
	}
	size_t pos = (size_t)rng.below(feed.size());
	if (feed[pos] == 0)
		feed[pos] = 1 + rng.below(16);
	else if (rng.chance(1, 2))
		feed[pos] = 0;
	else
		feed[pos] += 1 + rng.below(8);
	return true;
}

bool apply_mutation(Graph *g, MutationKind kind, Rng &rng)
{
	switch (kind) {
	case MutationKind::BlobContent: {
		std::vector<int> blobs;
		for (const auto &n : g->nodes)
			if (n.kind == NodeKind::Blob)
				blobs.push_back(n.id);
		if (blobs.empty())
			return false;
		return mutate_blob_content(g->find(blobs[(size_t)rng.below(blobs.size())]), rng);
	}
	case MutationKind::InsertContent: {
		std::vector<int> deltas;
		for (const auto &n : g->nodes)
			if (n.kind == NodeKind::Delta)
				deltas.push_back(n.id);
		if (deltas.empty())
			return false;
		return mutate_insert_content(g->find(deltas[(size_t)rng.below(deltas.size())]), rng);
	}
	case MutationKind::Reorder:
		return mutate_reorder(g, rng);
	case MutationKind::SwitchEncoding:
		return mutate_switch_encoding(g, rng);
	case MutationKind::FeedPlan:
		return mutate_feed(g, rng);
	}
	return false;
}

} /* namespace */

const char *mutation_kind_name(MutationKind kind)
{
	switch (kind) {
	case MutationKind::BlobContent: return "blob-content";
	case MutationKind::InsertContent: return "insert-content";
	case MutationKind::Reorder: return "reorder";
	case MutationKind::SwitchEncoding: return "switch-encoding";
	case MutationKind::FeedPlan: return "feed-plan";
	}
	return "unknown";
}

MutateResult mutate_graph_kind(const Graph &base, uint64_t seed,
		MutationKind kind, size_t max_output)
{
	MutateResult result;
	result.seed = seed;
	result.kind = kind;

	Validation base_valid = validate_graph(base);
	if (!base_valid.ok) {
		result.status = MutateResult::Status::Invalid;
		result.reason = "input description is not a legal graph: " +
			base_valid.error;
		return result;
	}

	Graph candidate = base;
	Rng rng(seed);

	if (!apply_mutation(&candidate, kind, rng)) {
		result.status = MutateResult::Status::Rejected;
		result.reason = std::string("mutation ") + mutation_kind_name(kind) +
			" does not apply to this graph";
		return result;
	}

	Validation candidate_valid = validate_graph(candidate);
	if (!candidate_valid.ok) {
		result.status = MutateResult::Status::Rejected;
		result.reason = "mutation rejected: " + candidate_valid.error;
		return result;
	}

	std::string text = serialize_graph(candidate);
	if (text.size() > max_output) {
		result.status = MutateResult::Status::Rejected;
		result.reason = "mutated description exceeds output size limit";
		return result;
	}

	/* Defense in depth: reproduce the build under the same limits the replay
	 * harness uses, so a mutation that would fail packing never escapes. */
	Expanded expanded;
	std::string expand_error;
	if (!expand_graph(candidate, &expanded, &expand_error)) {
		result.status = MutateResult::Status::Rejected;
		result.reason = "mutation rejected: " + expand_error;
		return result;
	}
	BuiltPack pack;
	std::string pack_error;
	if (!build_pack(candidate, expanded, {}, &pack, &pack_error)) {
		result.status = MutateResult::Status::Rejected;
		result.reason = "mutation rejected: " + pack_error;
		return result;
	}

	/* A FEED chunk must not promise more bytes than the finished pack holds. */
	uint64_t feed_total = 0;
	for (uint64_t f : candidate.feed) {
		if (f > pack.bytes.size() - std::min<uint64_t>(feed_total,
				(uint64_t)pack.bytes.size())) {
			result.status = MutateResult::Status::Rejected;
			result.reason = "mutation rejected: FEED plan overruns pack length";
			return result;
		}
		feed_total += f;
	}

	result.status = MutateResult::Status::Ok;
	result.text = std::move(text);
	return result;
}

MutateResult mutate_graph(const std::string &input, uint64_t seed,
		size_t max_output)
{
	MutateResult result;
	result.seed = seed;

	Graph base;
	std::string parse_error;
	if (!parse_graph(input, &base, &parse_error)) {
		result.status = MutateResult::Status::Invalid;
		result.reason = "input is not a valid PDG1 description: " + parse_error;
		return result;
	}

	Validation base_valid = validate_graph(base);
	if (!base_valid.ok) {
		result.status = MutateResult::Status::Invalid;
		result.reason = "input description is not a legal graph: " +
			base_valid.error;
		return result;
	}

	/* Try each mutation kind, in an order derived from both the seed and the
	 * input description, until one produces a legal candidate.  The base
	 * graph is copied fresh each time, so rejection leaves it intact. */
	std::vector<unsigned char> input_digest(20);
	if (pg_sha1((const unsigned char *)input.data(), input.size(),
			input_digest.data()) < 0)
		input_digest.assign(20, 0);
	uint64_t input_key = 0;
	for (int i = 0; i < 8; i++)
		input_key = (input_key << 8) | input_digest[(size_t)i];
	Rng order_rng(seed ^ input_key ^ 0x5bd1e9955bd1e995ULL);
	/* Content edits come first: they always exercise the delta interpreter
	 * and descendant OID recomputation, which is the point of the campaign.
	 * The other kinds are still reachable via the full shuffle below and via
	 * mutate_graph_kind. */
	MutationKind kinds[] = {
		MutationKind::BlobContent,
		MutationKind::InsertContent,
		MutationKind::Reorder,
		MutationKind::SwitchEncoding,
		MutationKind::FeedPlan,
	};
	const size_t kind_count = sizeof(kinds) / sizeof(kinds[0]);
	for (size_t i = kind_count; i > 1; i--) {
		size_t j = (size_t)order_rng.below(i);
		std::swap(kinds[i - 1], kinds[j]);
	}

	std::string last_reason;
	for (size_t i = 0; i < kind_count; i++) {
		MutateResult attempt = mutate_graph_kind(base, seed, kinds[i], max_output);
		if (attempt.status == MutateResult::Status::Ok) {
			attempt.seed = seed;
			attempt.kind = kinds[i];
			return attempt;
		}
		if (attempt.status == MutateResult::Status::Invalid)
			return attempt;
		last_reason = attempt.reason;
	}

	result.status = MutateResult::Status::Rejected;
	result.reason = last_reason.empty() ?
		"no applicable mutation for this graph" : last_reason;
	return result;
}

} /* namespace pack_graph */

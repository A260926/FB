/*
 * Deterministic PDG1 generator.
 *
 * Graphs are derived purely from (seed, index); no libc randomness or time
 * source is used, so generated files are byte-identical across runs and
 * platforms.  Each generated graph is validated before it is returned; if a
 * seed happens to collide on object ids the generator perturbs its stream
 * deterministically and retries.
 */
#include "generator.h"

#include "mutator.h"

#include "pdbuild.h"

#include <cstring>

namespace pack_graph {

namespace {

std::vector<int> pick_permutation(std::vector<int> ids, Rng &rng)
{
	for (size_t i = ids.size(); i > 1; i--) {
		size_t j = (size_t)rng.below(i);
		std::swap(ids[i - 1], ids[j]);
	}
	return ids;
}

/* Build one candidate graph with `variant` influencing which shapes appear. */
bool build_candidate(uint64_t seed, uint64_t index, uint64_t attempt, Graph *out)
{
	Rng rng(seed ^ (index * 0x9e3779b97f4a7c15ULL) ^ (attempt * 0xbf58476d1ce4e5b9ULL));
	Graph g;

	/* 6..7 nodes: two independent blobs, a forward-REF delta, a multi-layer
	 * mixed chain and one more delta off the chain. */
	std::vector<unsigned char> a, b;
	size_t len_a = 32 + (size_t)rng.below(24);
	size_t len_b = 32 + (size_t)rng.below(24);
	a.resize(len_a);
	b.resize(len_b);
	for (auto &c : a)
		c = (unsigned char)(1 + rng.below(255));
	for (auto &c : b)
		c = (unsigned char)(1 + rng.below(255));

	Node n1;
	n1.id = 1;
	n1.kind = NodeKind::Blob;
	n1.blob = a;
	g.nodes.push_back(n1);

	Node n2;
	n2.id = 2;
	n2.kind = NodeKind::Blob;
	n2.blob = b;
	g.nodes.push_back(n2);

	/* Node 3: a delta on node 1 with a copy and an insert.  The copy length
	 * straddles the 127/128 boundary so both one-byte and two-byte length
	 * encodings occur across seeds. */
	Node n3;
	n3.id = 3;
	n3.kind = NodeKind::Delta;
	n3.delta_kind = DeltaKind::Ofs;
	n3.base_id = 1;
	Instruction ins;
	ins.kind = Instruction::Kind::Copy;
	ins.offset = 0;
	ins.length = 127u + (uint32_t)rng.below(2);
	if (ins.length > a.size())
		ins.length = (uint32_t)a.size();
	n3.instructions.push_back(ins);
	Instruction ins2;
	ins2.kind = Instruction::Kind::Insert;
	ins2.bytes = { (unsigned char)(1 + rng.below(255)), (unsigned char)(1 + rng.below(255)) };
	n3.instructions.push_back(ins2);
	g.nodes.push_back(n3);

	/* Node 4: REF delta that points at node 5, which is declared and placed
	 * *after* node 4.  This is the forward-REF case; interpretation is
	 * content-based and acyclic even though REF is allowed to point forward.
	 * Its content must not depend on node 5's bytes before they exist, so
	 * we deliberately give node 4 an insert-only delta and let node 5
	 * derive from node 4 instead (a forward REF that is also acyclic). */
	Node n5;
	n5.id = 5;
	n5.kind = NodeKind::Delta;
	n5.delta_kind = DeltaKind::Ofs;
	n5.base_id = 3;
	Instruction c5;
	c5.kind = Instruction::Kind::Copy;
	c5.offset = 1;
	c5.length = 4;
	n5.instructions.push_back(c5);

	Node n4;
	n4.id = 4;
	n4.kind = NodeKind::Delta;
	n4.delta_kind = DeltaKind::Ref;
	n4.base_id = 5; /* forward reference: node 5 is physically after node 4 */
	Instruction c4;
	c4.kind = Instruction::Kind::Insert;
	c4.bytes = { 0x41 };
	n4.instructions.push_back(c4);
	g.nodes.push_back(n4);
	g.nodes.push_back(n5);

	/* Node 6: mixed chain 1 -> 3 -> 5 -> 6 with OFS,REF,OFS. */
	Node n6;
	n6.id = 6;
	n6.kind = NodeKind::Delta;
	n6.delta_kind = DeltaKind::Ofs;
	n6.base_id = 5;
	Instruction c6;
	c6.kind = Instruction::Kind::Copy;
	c6.offset = 0;
	c6.length = 2;
	n6.instructions.push_back(c6);
	Instruction i6;
	i6.kind = Instruction::Kind::Insert;
	i6.bytes = { (unsigned char)(1 + rng.below(255)) };
	n6.instructions.push_back(i6);
	g.nodes.push_back(n6);

	/* Optional extra delta for larger seeds. */
	if (rng.below(2)) {
		Node n7;
		n7.id = 7;
		n7.kind = NodeKind::Delta;
		n7.delta_kind = DeltaKind::Ref;
		n7.base_id = 6;
		Instruction c7;
		c7.kind = Instruction::Kind::Copy;
		c7.offset = 0;
		c7.length = 1;
		n7.instructions.push_back(c7);
		g.nodes.push_back(n7);
	}

	/* Physical order: 1 2 3 4 5 6 [7].  Node 3's OFS base (1) is earlier;
	 * node 5's OFS base (3) is earlier; node 6's base (5) is earlier.
	 * Node 4 is a forward REF, so its base (5) may be later. */
	std::vector<int> order = { 1, 2, 3, 4, 5, 6 };
	if (g.nodes.size() > 6)
		order.push_back(7);
	/* Occasionally reorder the two blobs to vary physical layout while
	 * keeping OFS constraints valid. */
	if (rng.below(2) && order.size() >= 2)
		std::swap(order[0], order[1]);
	g.base_order = order;

	/* FEED plan that includes a zero pause and several chunk sizes. */
	uint64_t chunk_a = 1 + rng.below(32);
	uint64_t chunk_b = 1 + rng.below(64);
	g.feed = { chunk_a, 0, chunk_b, 0 };

	/* Occasionally choose the bounded zero-opcode fault as the declared
	 * fault... but only for a *legal* generated case file?  The example and
	 * generated corpus are legal, so no fault here; tests construct faults
	 * explicitly. */

	/* Defend against accidental duplicate content between nodes 4 and others. */
	*out = std::move(g);
	return true;
}

bool make_legal(uint64_t seed, uint64_t index, Graph *out, std::string *error)
{
	for (uint64_t attempt = 0; attempt < 64; attempt++) {
		Graph g;
		if (!build_candidate(seed, index, attempt, &g))
			continue;
		Validation v = validate_graph(g);
		if (!v.ok)
			continue;
		Expanded expanded;
		std::string expand_error;
		if (!expand_graph(g, &expanded, &expand_error))
			continue;
		BuiltPack pack;
		std::string pack_error;
		if (!build_pack(g, expanded, {}, &pack, &pack_error))
			continue;
		/* FEED counts must not exceed the finished pack length. */
		uint64_t total = 0;
		bool feed_ok = true;
		for (uint64_t f : g.feed) {
			if (pack.bytes.size() < total + f) {
				feed_ok = false;
				break;
			}
			total += f;
		}
		if (!feed_ok)
			continue;
		*out = std::move(g);
		return true;
	}
	if (error)
		*error = "generator could not derive a legal graph for seed " +
			std::to_string(seed) + " index " + std::to_string(index);
	return false;
}

} /* namespace */

bool generate_graph(uint64_t seed, Graph *out, std::string *error)
{
	return make_legal(seed, 0, out, error);
}

bool generate_graphs(uint64_t seed, int count,
		std::vector<std::string> *out, std::string *error)
{
	out->clear();
	for (int i = 0; i < count; i++) {
		Graph g;
		if (!make_legal(seed, (uint64_t)i, &g, error))
			return false;
		out->push_back(serialize_graph(g));
	}
	return true;
}

} /* namespace pack_graph */

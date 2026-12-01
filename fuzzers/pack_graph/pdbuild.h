/*
 * PDG1 -> Git packfile construction.
 *
 * The builder emits a Git pack v2 whose entries follow the graph's physical
 * order.  It computes the OFS distance encodings, REF base ids and the outer
 * SHA-1 trailer from the graph itself, never from a previously built pack.
 */
#ifndef INCLUDE_pack_graph_pack_h__
#define INCLUDE_pack_graph_pack_h__

#include "graph.h"

#include <cstdint>
#include <string>
#include <vector>

namespace pack_graph {

enum class DeltaEncoding { Ref, Ofs };

struct PackEntry {
	int node_id = 0;
	DeltaEncoding encoding = DeltaEncoding::Ref;
	uint64_t offset = 0;
	size_t header_len = 0;
	size_t base_locator_len = 0;
	size_t compressed_len = 0;
	size_t uncompressed_len = 0;
	/* The delta body actually encoded (before the two size varints). */
	std::vector<unsigned char> delta_body;
};

struct BuiltPack {
	std::vector<unsigned char> bytes;
	std::vector<PackEntry> entries;
	/* Physical offset of each node id (indexed 0..kMaxNodes). */
	std::vector<uint64_t> offset;
	/* Independent SHA-1 trailer. */
	std::vector<unsigned char> trailer;
};

/*
 * Build the packfile for a *legal* graph.  `fault_nodes` may list delta nodes
 * whose first encoded instruction opcode must be replaced with the reserved
 * zero opcode.  Returns false with `error` on any limit violation.
 */
bool build_pack(const Graph &graph, const Expanded &expanded,
		const std::vector<int> &fault_nodes,
		BuiltPack *out, std::string *error);

} /* namespace pack_graph */

#endif

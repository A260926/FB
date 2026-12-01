/*
 * Core data model for PDG1 pack delta graphs.
 *
 * This file is the single shared source of truth for the parser, the
 * independent interpreter, the packfile builder, the mutator and the
 * replay harness.  It deliberately depends on nothing but the C++ standard
 * library and the bundled SHA-1/zlib shim.
 */
#ifndef INCLUDE_pack_graph_graph_h__
#define INCLUDE_pack_graph_graph_h__

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace pack_graph {

/* Format limits, mirrored in fuzzers/pack_graph_format.md. */
constexpr size_t kMaxNodes = 32;
constexpr size_t kMaxDepth = 8;
constexpr size_t kMaxNodePlain = 65536;      /* 64 KiB */
constexpr size_t kMaxTotalPlain = 524288;    /* 512 KiB */
constexpr size_t kMaxPackBytes = 1048576;    /* 1 MiB */
constexpr size_t kMaxRawToken = 32768;
constexpr size_t kMaxInstructions = 256;
constexpr uint32_t kMaxCopyValue = 1073741823u; /* 2^30 - 1 */

enum class NodeKind { Blob, Delta };
enum class DeltaKind { Ref, Ofs };

/* One delta instruction.  For Copy, `offset`/`length` are used; for Insert,
 * `bytes` is used. */
struct Instruction {
	enum class Kind { Copy, Insert } kind = Kind::Copy;
	uint32_t offset = 0;
	uint32_t length = 0;
	std::vector<unsigned char> bytes;
};

struct Node {
	int id = 0;
	NodeKind kind = NodeKind::Blob;
	/* BLOB payload. */
	std::vector<unsigned char> blob;
	/* DELTA payload. */
	DeltaKind delta_kind = DeltaKind::Ref;
	int base_id = 0;
	std::vector<Instruction> instructions;
};

struct Fault {
	enum class Kind { ZeroOpcode } kind = Kind::ZeroOpcode;
	int node_id = 0;
};

struct Graph {
	/* Nodes in declaration order (NODE line order). */
	std::vector<Node> nodes;
	/* Physical order expressed as node ids.  Empty means "declaration order". */
	std::vector<int> base_order;
	/* FEED supply plan.  Empty means "no plan" (whole-pack delivery only). */
	std::vector<uint64_t> feed;
	/* Planned faults. */
	std::vector<Fault> faults;

	const Node *find(int id) const;
	Node *find(int id);
};

/*
 * Parse a PDG1 text description.  On success returns true and fills `out`.
 * On any grammar/limit violation returns false and sets `error` to a short
 * human-readable reason.  A description that parses may still be semantically
 * illegal; use validate_graph for that.
 */
bool parse_graph(const std::string &text, Graph *out, std::string *error);

/*
 * Re-serialize a graph into canonical PDG1 text.  Used by the mutator and by
 * failure capture.
 */
std::string serialize_graph(const Graph &graph);

struct Validation {
	bool ok = false;
	std::string error;
	/* Diagnostics that the harness reports on disagreement. */
	int failing_node = 0;
};

/*
 * Full semantic validation of a parsed graph, including OID uniqueness,
 * copy bounds, physical ordering and limits.
 */
Validation validate_graph(const Graph &graph);

/* Plain contents of every node, indexed by node id + 1 (id 1 -> slot 1). */
struct Expanded {
	std::vector<std::vector<unsigned char>> content;
	std::vector<std::vector<unsigned char>> oid; /* 20 bytes each, indexed like content */
	/* Resolved physical offsets, indexed like content. */
	std::vector<uint64_t> offset;
	/* Total plain bytes. */
	size_t total_plain = 0;
};

/*
 * Independently interpret the graph: compute each node's plain content from
 * copy/insert semantics (not via git_delta_apply) and hash it.  Returns
 * false if the graph is not legal (validation failure is copied to `error`).
 */
bool expand_graph(const Graph &graph, Expanded *out, std::string *error);

/*
 * Git delta encoding of a delta node's instruction list, *without* the two
 * size header varints.  If `zero_opcode` is true the first real instruction
 * opcode byte is replaced by the reserved 0x00 opcode.
 */
std::vector<unsigned char> encode_delta_body(
		const Node &node, bool zero_opcode);

/*
 * Git object id (SHA-1 over the canonical blob header and content).
 */
std::vector<unsigned char> blob_oid(const std::vector<unsigned char> &content);

/* Hex helpers. */
std::string hex_encode(const unsigned char *data, size_t len);
bool hex_decode(const std::string &hex, std::vector<unsigned char> *out);

/* Varint used by the Git delta header (7-bit groups, low bits first). */
uint64_t encode_size_varint(uint64_t value, std::vector<unsigned char> *out);

/* OFS delta distance encoding. */
std::vector<unsigned char> encode_ofs_distance(uint64_t distance);

/* Decode an OFS distance from `bytes`, advancing `pos`.  Returns false on
 * malformed input. */
bool decode_ofs_distance(const std::vector<unsigned char> &bytes,
		size_t *pos, uint64_t *distance);

} /* namespace pack_graph */

#endif

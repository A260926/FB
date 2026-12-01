/*
 * PDG1 -> Git packfile construction.
 *
 * The builder emits a Git pack v2 whose entries follow the graph's physical
 * order.  It computes OFS distance encodings, REF base ids, compressed payload
 * lengths and the outer SHA-1 trailer from the graph itself.  No pack is ever
 * read back through libgit2 to derive any of these values.
 */
#include "pdbuild.h"

#include "shim.h"

#include <algorithm>
#include <cstring>

namespace pack_graph {

namespace {

/* Git pack object type codes (walker bits 4..6).  These are wire-format
 * constants, not libgit2 API enums. */
constexpr unsigned kTypeBlob = 3;
constexpr unsigned kTypeOfsDelta = 6;
constexpr unsigned kTypeRefDelta = 7;

void append_u32be(std::vector<unsigned char> *out, uint32_t v)
{
	out->push_back((unsigned char)((v >> 24) & 0xff));
	out->push_back((unsigned char)((v >> 16) & 0xff));
	out->push_back((unsigned char)((v >> 8) & 0xff));
	out->push_back((unsigned char)(v & 0xff));
}

/* Object header: 3-bit type in bits 4..6, low 4 bits of size, then 7-bit
 * continuation groups.  Mirrors packfile_unpack_header1's reader. */
void append_object_header(std::vector<unsigned char> *out, uint64_t size,
		unsigned type)
{
	unsigned char c = (unsigned char)((type << 4) | (size & 15));
	size >>= 4;
	while (size) {
		out->push_back((unsigned char)(c | 0x80));
		c = (unsigned char)(size & 0x7f);
		size >>= 7;
	}
	out->push_back(c);
}

bool deflate_payload(const std::vector<unsigned char> &plain,
		std::vector<unsigned char> *out, std::string *error)
{
	unsigned char *data = nullptr;
	size_t len = 0;

	if (pg_deflate(plain.empty() ? (const unsigned char *)"" : plain.data(),
			plain.size(), &data, &len) < 0) {
		if (error)
			*error = "zlib deflate failed";
		return false;
	}
	out->assign(data, data + len);
	free(data);
	return true;
}

} /* namespace */

bool build_pack(const Graph &graph, const Expanded &expanded,
		const std::vector<int> &fault_nodes,
		BuiltPack *out, std::string *error)
{
	BuiltPack p;
	p.offset.assign(kMaxNodes + 1, UINT64_MAX);

	auto fail = [&](const std::string &why) {
		if (error)
			*error = why;
		return false;
	};

	if (graph.base_order.size() != graph.nodes.size())
		return fail("BASE order does not cover all nodes");

	/* Pre-encode every delta body and its size header. */
	struct DeltaBlob {
		std::vector<unsigned char> body;     /* full delta incl. size header */
		std::vector<unsigned char> compressed;
		size_t header_len = 0;
		size_t base_locator_len = 0;
		bool present = false;
	};
	std::vector<DeltaBlob> deltas(kMaxNodes + 1);

	for (const auto &n : graph.nodes) {
		if (n.kind != NodeKind::Delta)
			continue;
		auto &db = deltas[(size_t)n.id];
		db.present = true;

		bool zero = std::find(fault_nodes.begin(), fault_nodes.end(), n.id)
			!= fault_nodes.end();

		std::vector<unsigned char> body = encode_delta_body(n, zero);
		uint64_t base_plain = expanded.content[(size_t)n.base_id].size();
		uint64_t result_plain = expanded.content[(size_t)n.id].size();

		std::vector<unsigned char> raw;
		encode_size_varint(base_plain, &raw);
		encode_size_varint(result_plain, &raw);
		db.body = std::move(raw);
		db.body.insert(db.body.end(), body.begin(), body.end());

		if (!deflate_payload(db.body, &db.compressed, error))
			return false;
	}

	/* Walk the physical order, assigning offsets.  Each entry size is:
	 * header + base locator + compressed payload.  Delta base locators are
	 * 20 bytes for REF and variable for OFS (which depends on the distance,
	 * itself a function of the offsets, so we iterate until fixed). */
	/* Since every OFS base is physically earlier, walking forward in order
	 * is sufficient: the base offset is already known when we reach a
	 * delta. */
	std::vector<unsigned char> bytes;
	bytes.insert(bytes.end(), {'P', 'A', 'C', 'K'});
	append_u32be(&bytes, 2);
	append_u32be(&bytes, (uint32_t)graph.nodes.size());

	for (int id : graph.base_order) {
		const Node *n = graph.find(id);
		if (!n)
			return fail("BASE references missing node " + std::to_string(id));

		PackEntry entry;
		entry.node_id = id;
		entry.offset = bytes.size();
		p.offset[(size_t)id] = entry.offset;

		if (n->kind == NodeKind::Blob) {
			std::vector<unsigned char> compressed;
			if (!deflate_payload(expanded.content[(size_t)id], &compressed, error))
				return false;
			size_t hdr_len = 0;
			size_t before = bytes.size();
			append_object_header(&bytes, expanded.content[(size_t)id].size(),
				kTypeBlob);
			hdr_len = bytes.size() - before;
			bytes.insert(bytes.end(), compressed.begin(), compressed.end());
			entry.encoding = DeltaEncoding::Ref; /* unused for blobs */
			entry.header_len = hdr_len;
			entry.base_locator_len = 0;
			entry.compressed_len = compressed.size();
			entry.uncompressed_len = expanded.content[(size_t)id].size();
		} else {
			auto &db = deltas[(size_t)id];

			if (n->delta_kind == DeltaKind::Ofs) {
				entry.encoding = DeltaEncoding::Ofs;
				if (p.offset[(size_t)n->base_id] == UINT64_MAX)
					return fail("OFS delta " + std::to_string(id) +
						" points to a node not yet emitted");
				uint64_t distance = entry.offset - p.offset[(size_t)n->base_id];
				if (distance == 0)
					return fail("OFS delta " + std::to_string(id) +
						" has zero distance");
				std::vector<unsigned char> locator =
					encode_ofs_distance(distance);
				size_t before = bytes.size();
				append_object_header(&bytes, db.body.size(),
					kTypeOfsDelta);
				entry.header_len = bytes.size() - before;
				entry.base_locator_len = locator.size();
				bytes.insert(bytes.end(), locator.begin(), locator.end());
			} else {
				entry.encoding = DeltaEncoding::Ref;
				size_t before = bytes.size();
				append_object_header(&bytes, db.body.size(),
					kTypeRefDelta);
				entry.header_len = bytes.size() - before;
				/* REF base locator: the base node's Git OID. */
				const std::vector<unsigned char> &base_oid =
					expanded.oid[(size_t)n->base_id];
				if (base_oid.size() != 20)
					return fail("missing base OID for REF delta " +
						std::to_string(id));
				entry.base_locator_len = 20;
				bytes.insert(bytes.end(), base_oid.begin(), base_oid.end());
			}

			bytes.insert(bytes.end(), db.compressed.begin(),
				db.compressed.end());
			entry.compressed_len = db.compressed.size();
			entry.uncompressed_len = db.body.size();
			entry.delta_body = db.body;
		}

		p.entries.push_back(entry);
	}

	/* Pad with a zero-gap?  No: Git packs have no entry separator. The next
	 * entry begins immediately after the compressed payload. */

	if (bytes.size() > kMaxPackBytes)
		return fail("packfile exceeds 1 MiB");

	/* Outer trailer: SHA-1 over everything written so far. */
	std::vector<unsigned char> trailer(20);
	if (pg_sha1(bytes.data(), bytes.size(), trailer.data()) < 0)
		return fail("SHA-1 trailer computation failed");
	bytes.insert(bytes.end(), trailer.begin(), trailer.end());

	if (bytes.size() > kMaxPackBytes)
		return fail("packfile including trailer exceeds 1 MiB");

	p.trailer = trailer;
	p.bytes = std::move(bytes);
	*out = std::move(p);
	return true;
}

} /* namespace pack_graph */

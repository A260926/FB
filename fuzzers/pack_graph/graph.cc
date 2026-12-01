/*
 * PDG1 parser, validator and independent interpreter.
 *
 * Everything here is independent of libgit2's delta application: plain
 * contents are computed by replaying copy/insert in this file, and object ids
 * are hashed with the bundled SHA-1 only.
 */
#include "graph.h"

#include "shim.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <set>

namespace pack_graph {

namespace {

bool is_hex(const std::string &s, size_t *out_len)
{
	if (s.size() % 2 != 0)
		return false;
	for (char c : s) {
		if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
			return false;
	}
	*out_len = s.size() / 2;
	return true;
}

/* Parse a decimal integer in [min,max] with canonical spelling: no '+',
 * no leading zeroes except for the value 0 itself, digits only. */
bool parse_uint(const std::string &s, uint64_t min, uint64_t max, uint64_t *out)
{
	if (s.empty())
		return false;
	if (!(s.size() == 1 && s[0] == '0')) {
		if (s[0] == '0' || s[0] == '+')
			return false;
	}
	uint64_t value = 0;
	for (char c : s) {
		if (c < '0' || c > '9')
			return false;
		if (value > (UINT64_MAX - (uint64_t)(c - '0')) / 10)
			return false;
		value = value * 10 + (uint64_t)(c - '0');
	}
	if (value < min || value > max)
		return false;
	*out = value;
	return true;
}

std::vector<std::string> split_ws(const std::string &line)
{
	std::vector<std::string> out;
	size_t i = 0, n = line.size();
	while (i < n) {
		while (i < n && (line[i] == ' ' || line[i] == '\t'))
			i++;
		if (i == n)
			break;
		size_t j = i;
		while (j < n && line[j] != ' ' && line[j] != '\t')
			j++;
		out.push_back(line.substr(i, j - i));
		i = j;
	}
	return out;
}

bool decode_token(const std::string &token, std::vector<unsigned char> *out)
{
	if (token == "-") {
		out->clear();
		return true;
	}
	size_t len;
	if (!is_hex(token, &len) || len > kMaxRawToken)
		return false;
	return hex_decode(token, out);
}

/* copy(<offset>,<length>) */
bool parse_copy(const std::string &token, Instruction *ins)
{
	const std::string prefix = "copy(";
	if (token.compare(0, prefix.size(), prefix) != 0)
		return false;
	if (token.size() < prefix.size() + 2 || token.back() != ')')
		return false;
	std::string inner = token.substr(prefix.size(), token.size() - prefix.size() - 1);
	size_t comma = inner.find(',');
	if (comma == std::string::npos || inner.find(',', comma + 1) != std::string::npos)
		return false;
	uint64_t off, len;
	if (!parse_uint(inner.substr(0, comma), 0, kMaxCopyValue, &off) ||
	    !parse_uint(inner.substr(comma + 1), 0, kMaxCopyValue, &len))
		return false;
	ins->kind = Instruction::Kind::Copy;
	ins->offset = (uint32_t)off;
	ins->length = (uint32_t)len;
	ins->bytes.clear();
	return true;
}

/* insert(<hex>) */
bool parse_insert_token(const std::string &token, Instruction *ins)
{
	const std::string prefix = "insert(";
	if (token.compare(0, prefix.size(), prefix) != 0)
		return false;
	if (token.size() < prefix.size() + 1 || token.back() != ')')
		return false;
	std::string inner = token.substr(prefix.size(), token.size() - prefix.size() - 1);
	std::vector<unsigned char> bytes;
	if (!decode_token(inner, &bytes))
		return false;
	ins->kind = Instruction::Kind::Insert;
	ins->offset = ins->length = 0;
	ins->bytes = std::move(bytes);
	return true;
}

} /* namespace */

const Node *Graph::find(int id) const
{
	for (const auto &n : nodes)
		if (n.id == id)
			return &n;
	return nullptr;
}

Node *Graph::find(int id)
{
	for (auto &n : nodes)
		if (n.id == id)
			return &n;
	return nullptr;
}

bool hex_decode(const std::string &hex, std::vector<unsigned char> *out)
{
	out->clear();
	if (hex.size() % 2 != 0)
		return false;
	out->reserve(hex.size() / 2);
	for (size_t i = 0; i < hex.size(); i += 2) {
		unsigned int v = 0;
		for (int k = 0; k < 2; k++) {
			char c = hex[i + k];
			unsigned int d;
			if (c >= '0' && c <= '9')
				d = (unsigned int)(c - '0');
			else if (c >= 'a' && c <= 'f')
				d = (unsigned int)(c - 'a' + 10);
			else
				return false;
			v = (v << 4) | d;
		}
		out->push_back((unsigned char)v);
	}
	return true;
}

std::string hex_encode(const unsigned char *data, size_t len)
{
	static const char digits[] = "0123456789abcdef";
	std::string out;
	out.reserve(len * 2);
	for (size_t i = 0; i < len; i++) {
		out.push_back(digits[data[i] >> 4]);
		out.push_back(digits[data[i] & 0x0f]);
	}
	return out;
}

bool parse_graph(const std::string &text, Graph *out, std::string *error)
{
	Graph g;
	bool have_base = false, have_feed = false;
	std::set<int> seen_ids;
	size_t pos = 0, line_no = 0;

	auto fail = [&](const std::string &why) {
		if (error)
			*error = why + (line_no ? " (line " + std::to_string(line_no) + ")" : "");
		return false;
	};

	/* Whole file must be ASCII; reject NUL/CR/non-printables. */
	for (size_t i = 0; i < text.size(); i++) {
		unsigned char c = (unsigned char)text[i];
		if (c != '\n' && c != '\t' && c != ' ' && (c < 0x21 || c > 0x7e))
			return fail("non-ASCII or control byte in description");
	}

	/* Magic. */
	const std::string magic = "PDG1";
	if (text.size() < magic.size() + 1 ||
	    text.compare(0, magic.size(), magic) != 0 ||
	    text[magic.size()] != '\n')
		return fail("missing PDG1 magic line");
	pos = magic.size() + 1;

	while (pos < text.size()) {
		size_t nl = text.find('\n', pos);
		size_t end = (nl == std::string::npos) ? text.size() : nl;
		std::string line = text.substr(pos, end - pos);
		pos = (nl == std::string::npos) ? text.size() : nl + 1;
		line_no++;

		/* Strip leading spaces for comment detection. */
		size_t first = line.find_first_not_of(" \t");
		if (first == std::string::npos)
			continue;
		if (line[first] == '#')
			continue;

		std::vector<std::string> tok = split_ws(line);
		if (tok.empty())
			continue;

		const std::string &kw = tok[0];

		if (kw == "NODE") {
			if (tok.size() < 3)
				return fail("NODE requires an id, a kind and a payload");
			uint64_t id;
			if (!parse_uint(tok[1], 1, kMaxNodes, &id))
				return fail("NODE id must be 1..32 written canonically");
			if (!seen_ids.insert((int)id).second)
				return fail("duplicate NODE id");
			if (g.nodes.size() >= kMaxNodes)
				return fail("too many nodes");

			Node n;
			n.id = (int)id;

			if (tok[2] == "BLOB") {
				if (tok.size() != 4)
					return fail("BLOB takes exactly one hex payload");
				if (!decode_token(tok[3], &n.blob))
					return fail("invalid BLOB hex payload");
				if (n.blob.size() > kMaxNodePlain)
					return fail("BLOB exceeds per-node limit");
				n.kind = NodeKind::Blob;
			} else if (tok[2] == "DELTA") {
				if (tok.size() < 6)
					return fail("DELTA requires kind, base and instructions");
				if (tok[3] == "REF")
					n.delta_kind = DeltaKind::Ref;
				else if (tok[3] == "OFS")
					n.delta_kind = DeltaKind::Ofs;
				else
					return fail("DELTA kind must be REF or OFS");
				uint64_t base;
				if (!parse_uint(tok[4], 1, kMaxNodes, &base))
					return fail("invalid DELTA base id");
				n.base_id = (int)base;
				n.kind = NodeKind::Delta;
				if (tok.size() - 5 > kMaxInstructions)
					return fail("too many delta instructions");
				for (size_t i = 5; i < tok.size(); i++) {
					Instruction ins;
					if (parse_copy(tok[i], &ins) ||
					    parse_insert_token(tok[i], &ins)) {
						n.instructions.push_back(std::move(ins));
					} else {
						return fail("invalid delta instruction: " + tok[i]);
					}
				}
				if (n.instructions.empty())
					return fail("DELTA requires at least one instruction");
			} else {
				return fail("NODE kind must be BLOB or DELTA");
			}
			g.nodes.push_back(std::move(n));
		} else if (kw == "BASE") {
			if (have_base)
				return fail("duplicate BASE directive");
			have_base = true;
			if (tok.size() < 2)
				return fail("BASE requires at least one node id");
			for (size_t i = 1; i < tok.size(); i++) {
				uint64_t id;
				if (!parse_uint(tok[i], 1, kMaxNodes, &id))
					return fail("invalid BASE node id");
				g.base_order.push_back((int)id);
			}
		} else if (kw == "FEED") {
			if (have_feed)
				return fail("duplicate FEED directive");
			have_feed = true;
			if (tok.size() < 2)
				return fail("FEED requires at least one count");
			for (size_t i = 1; i < tok.size(); i++) {
				uint64_t v;
				if (!parse_uint(tok[i], 0, (uint64_t)kMaxPackBytes, &v))
					return fail("invalid FEED byte count");
				g.feed.push_back(v);
			}
		} else if (kw == "FAULT") {
			if (tok.size() < 3 || (tok.size() - 1) % 2 != 0)
				return fail("FAULT requires ZERO_OPCODE <id> pairs");
			for (size_t i = 1; i < tok.size(); i += 2) {
				if (tok[i] != "ZERO_OPCODE")
					return fail("unknown FAULT kind");
				uint64_t id;
				if (!parse_uint(tok[i + 1], 1, kMaxNodes, &id))
					return fail("invalid FAULT node id");
				Fault f;
				f.kind = Fault::Kind::ZeroOpcode;
				f.node_id = (int)id;
				g.faults.push_back(f);
			}
		} else {
			return fail("unknown directive: " + kw);
		}
	}

	/* Default physical order is declaration order. */
	if (!have_base) {
		for (const auto &n : g.nodes)
			g.base_order.push_back(n.id);
	}

	*out = std::move(g);
	return true;
}

std::string serialize_graph(const Graph &graph)
{
	std::string out = "PDG1\n";
	for (const auto &n : graph.nodes) {
		out += "NODE " + std::to_string(n.id) + " ";
		if (n.kind == NodeKind::Blob) {
			out += "BLOB ";
			out += n.blob.empty() ? std::string("-") :
				hex_encode(n.blob.data(), n.blob.size());
		} else {
			out += "DELTA ";
			out += (n.delta_kind == DeltaKind::Ref) ? "REF " : "OFS ";
			out += std::to_string(n.base_id);
			for (const auto &ins : n.instructions) {
				out += " ";
				if (ins.kind == Instruction::Kind::Copy) {
					out += "copy(" + std::to_string(ins.offset) + "," +
						std::to_string(ins.length) + ")";
				} else {
					out += "insert(" +
						(ins.bytes.empty() ? std::string("-") :
						 hex_encode(ins.bytes.data(), ins.bytes.size())) + ")";
				}
			}
		}
		out += "\n";
	}
	if (!graph.base_order.empty()) {
		out += "BASE";
		for (int id : graph.base_order)
			out += " " + std::to_string(id);
		out += "\n";
	}
	if (!graph.feed.empty()) {
		out += "FEED";
		for (uint64_t f : graph.feed)
			out += " " + std::to_string(f);
		out += "\n";
	}
	if (!graph.faults.empty()) {
		out += "FAULT";
		for (const auto &f : graph.faults)
			out += " ZERO_OPCODE " + std::to_string(f.node_id);
		out += "\n";
	}
	return out;
}

std::vector<unsigned char> blob_oid(const std::vector<unsigned char> &content)
{
	std::vector<unsigned char> hashed;
	hashed.reserve(content.size() + 32);
	const std::string header = "blob " + std::to_string(content.size());
	hashed.insert(hashed.end(), header.begin(), header.end());
	hashed.push_back('\0');
	hashed.insert(hashed.end(), content.begin(), content.end());

	std::vector<unsigned char> oid(20);
	if (pg_sha1(hashed.data(), hashed.size(), oid.data()) < 0)
		oid.assign(20, 0);
	return oid;
}

uint64_t encode_size_varint(uint64_t value, std::vector<unsigned char> *out)
{
	uint64_t bytes = 0;
	do {
		unsigned char b = (unsigned char)(value & 0x7f);
		value >>= 7;
		if (value)
			b |= 0x80;
		out->push_back(b);
		bytes++;
	} while (value);
	return bytes;
}

std::vector<unsigned char> encode_ofs_distance(uint64_t distance)
{
	/* The reader (pack.c get_delta_base) decodes as:
	 *   value = c0 & 0x7f;
	 *   while (c0 & 0x80) { c = next; value = (value + 1) << 7; value |= c & 0x7f; }
	 * Inverting that recurrence gives: last = v & 0x7f, and the prefix encodes
	 * (v >> 7) - 1.  The result is written most-significant group first, so
	 * every byte except the last carries 0x80. */
	std::vector<unsigned char> bytes;
	bytes.push_back((unsigned char)(distance & 0x7f));
	uint64_t v = distance >> 7;
	while (v != 0) {
		v -= 1;
		bytes.push_back((unsigned char)(0x80 | (v & 0x7f)));
		v >>= 7;
	}
	std::reverse(bytes.begin(), bytes.end());
	return bytes;
}

bool decode_ofs_distance(const std::vector<unsigned char> &bytes,
		size_t *pos, uint64_t *distance)
{
	/* Mirrors pack.c's get_delta_base reader exactly. */
	uint64_t value = 0;
	if (*pos >= bytes.size())
		return false;
	unsigned char c = bytes[(*pos)++];
	value = c & 0x7f;
	while (c & 0x80) {
		if (*pos >= bytes.size())
			return false;
		c = bytes[(*pos)++];
		value = (value + 1) << 7;
		value |= c & 0x7f;
	}
	*distance = value;
	return true;
}

std::vector<unsigned char> encode_delta_body(const Node &node, bool zero_opcode)
{
	std::vector<unsigned char> out;

	if (node.kind != NodeKind::Delta)
		return out;

	for (const auto &ins : node.instructions) {
		if (ins.kind == Instruction::Kind::Copy) {
			uint32_t off = ins.offset;
			uint32_t len = ins.length;
			if (len == 0)
				continue; /* produces no bytes */
			/* The reader treats an encoded length of zero as 0x10000. */
			bool use_len = (len != 0x10000u);
			unsigned char opcode = 0x80;
			if (off & 0x000000ff) opcode |= 0x01;
			if (off & 0x0000ff00) opcode |= 0x02;
			if (off & 0x00ff0000) opcode |= 0x04;
			if (off & 0xff000000) opcode |= 0x08;
			if (use_len && (len & 0x000000ff)) opcode |= 0x10;
			if (use_len && (len & 0x0000ff00)) opcode |= 0x20;
			if (use_len && (len & 0x00ff0000)) opcode |= 0x40;
			out.push_back(opcode);
			if (opcode & 0x01) out.push_back((unsigned char)(off & 0xff));
			if (opcode & 0x02) out.push_back((unsigned char)((off >> 8) & 0xff));
			if (opcode & 0x04) out.push_back((unsigned char)((off >> 16) & 0xff));
			if (opcode & 0x08) out.push_back((unsigned char)((off >> 24) & 0xff));
			if (opcode & 0x10) out.push_back((unsigned char)(len & 0xff));
			if (opcode & 0x20) out.push_back((unsigned char)((len >> 8) & 0xff));
			if (opcode & 0x40) out.push_back((unsigned char)((len >> 16) & 0xff));
		} else {
			const auto &data = ins.bytes;
			size_t i = 0;
			if (data.empty())
				continue;
			while (i < data.size()) {
				size_t chunk = std::min<size_t>(127, data.size() - i);
				out.push_back((unsigned char)chunk);
				out.insert(out.end(), data.begin() + i,
					data.begin() + i + chunk);
				i += chunk;
			}
		}
	}

	if (zero_opcode) {
		/* Replace only the first emitted opcode byte with the reserved
		 * zero opcode; all other bytes stay identical.  A delta whose
		 * instructions emit nothing gets a single reserved opcode so
		 * that the fault is still observable. */
		if (out.empty())
			out.push_back(0x00);
		else
			out[0] = 0x00;
	}

	return out;
}

Validation validate_graph(const Graph &graph)
{
	Validation v;
	std::vector<int> depth(kMaxNodes + 1, -1);
	auto fail = [&](const std::string &why) {
		v.ok = false;
		v.error = why;
		return v;
	};

	/* Structural limits. */
	if (graph.nodes.size() > kMaxNodes)
		return fail("node count exceeds 32");
	if (graph.nodes.empty())
		return fail("graph has no nodes");

	std::set<int> declared;
	for (const auto &n : graph.nodes)
		declared.insert(n.id);

	/* Every node must be referenced exactly once by BASE, and BASE ids must
	 * be declared. */
	std::vector<int> seen(kMaxNodes + 1, 0);
	if (graph.base_order.size() != graph.nodes.size())
		return fail("BASE must list exactly all declared nodes");
	for (int id : graph.base_order) {
		if (declared.find(id) == declared.end())
			return fail("BASE references unknown node " + std::to_string(id));
		if (seen[(size_t)id]++)
			return fail("BASE repeats node " + std::to_string(id));
	}

	/* Resolve chain depth and cycles. */
	std::function<int(int, int)> visit = [&](int id, int d) -> int {
		if (id <= 0 || id > (int)kMaxNodes)
			return -1;
		if (depth[(size_t)id] >= 0)
			return depth[(size_t)id];
		if (d > (int)kMaxDepth)
			return -1;
		if (depth[(size_t)id] == -2)
			return -1; /* cycle */
		const Node *n = graph.find(id);
		if (!n)
			return -1;
		if (n->kind == NodeKind::Blob) {
			depth[(size_t)id] = 0;
			return 0;
		}
		depth[(size_t)id] = -2;
		int base_depth = visit(n->base_id, d + 1);
		if (base_depth < 0)
			return -1;
		int self = base_depth + 1;
		if (self > (int)kMaxDepth)
			return -1;
		depth[(size_t)id] = self;
		return self;
	};
	for (const auto &n : graph.nodes) {
		if (visit(n.id, 0) < 0)
			return fail("delta chain is cyclic, references an unknown node or "
					"exceeds depth 8");
	}

	/* Physical positions. */
	std::vector<uint64_t> position(kMaxNodes + 1, UINT64_MAX);
	for (size_t i = 0; i < graph.base_order.size(); i++)
		position[(size_t)graph.base_order[i]] = i;

	/* Base references and OFS ordering. */
	for (const auto &n : graph.nodes) {
		if (n.kind != NodeKind::Delta)
			continue;
		v.failing_node = n.id;
		const Node *base = graph.find(n.base_id);
		if (!base)
			return fail("delta node " + std::to_string(n.id) +
				" references missing base " + std::to_string(n.base_id));
		if (n.delta_kind == DeltaKind::Ofs) {
			if (position[(size_t)n.id] <= position[(size_t)n.base_id])
				return fail("OFS delta " + std::to_string(n.id) +
					" must point to a physically earlier node");
		}
	}

	/* Interpreter + limits + OID uniqueness.  This both checks copy bounds
	 * and derives per-node contents. */
	Expanded expanded;
	std::string expand_error;
	if (!expand_graph(graph, &expanded, &expand_error)) {
		/* Attribute the failure to the node named in the message when
		 * possible; `expand_error` is descriptive enough for replay. */
		return fail(expand_error);
	}

	/* Fault references. */
	std::set<int> fault_nodes;
	for (const auto &f : graph.faults) {
		const Node *n = graph.find(f.node_id);
		if (!n)
			return fail("FAULT references unknown node " + std::to_string(f.node_id));
		if (n->kind != NodeKind::Delta)
			return fail("FAULT node " + std::to_string(f.node_id) +
				" is not a delta");
		if (!fault_nodes.insert(f.node_id).second)
			return fail("FAULT repeats node " + std::to_string(f.node_id));
	}

	v.failing_node = 0;
	v.ok = true;
	return v;
}

bool expand_graph(const Graph &graph, Expanded *out, std::string *error)
{
	Expanded e;
	e.content.assign(kMaxNodes + 1, {});
	e.oid.assign(kMaxNodes + 1, {});
	e.offset.assign(kMaxNodes + 1, UINT64_MAX);
	e.total_plain = 0;

	/* Track computed state: 0 = unvisited, 1 = in progress, 2 = done. */
	std::vector<int> state(kMaxNodes + 1, 0);

	std::function<bool(int)> compute = [&](int id) -> bool {
		if (id <= 0 || id > (int)kMaxNodes)
			return false;
		if (state[(size_t)id] == 2)
			return true;
		if (state[(size_t)id] == 1) {
			if (error)
				*error = "cycle detected at node " + std::to_string(id);
			return false;
		}
		const Node *n = graph.find(id);
		if (!n) {
			if (error)
				*error = "missing node " + std::to_string(id);
			return false;
		}
		state[(size_t)id] = 1;
		if (n->kind == NodeKind::Blob) {
			e.content[(size_t)id] = n->blob;
		} else {
			if (!compute(n->base_id))
				return false;
			const auto &base = e.content[(size_t)n->base_id];
			auto &dst = e.content[(size_t)id];
			dst.clear();
			for (const auto &ins : n->instructions) {
				if (ins.kind == Instruction::Kind::Copy) {
					uint64_t end = (uint64_t)ins.offset + ins.length;
					if (end > base.size()) {
						if (error)
							*error = "copy out of bounds at node " +
								std::to_string(id) + " (offset " +
								std::to_string(ins.offset) + ", length " +
								std::to_string(ins.length) + ", base " +
								std::to_string(base.size()) + ")";
						return false;
					}
					dst.insert(dst.end(), base.begin() + ins.offset,
						base.begin() + end);
				} else {
					dst.insert(dst.end(), ins.bytes.begin(), ins.bytes.end());
				}
			}
		}
		if (e.content[(size_t)id].size() > kMaxNodePlain) {
			if (error)
				*error = "node " + std::to_string(id) +
					" exceeds 64 KiB expanded size";
			return false;
		}
		e.oid[(size_t)id] = blob_oid(e.content[(size_t)id]);
		e.total_plain += e.content[(size_t)id].size();
		state[(size_t)id] = 2;
		return true;
	};

	for (const auto &n : graph.nodes) {
		if (!compute(n.id))
			return false;
	}

	if (e.total_plain > kMaxTotalPlain) {
		if (error)
			*error = "total expanded size exceeds 512 KiB";
		return false;
	}

	/* OID uniqueness. */
	std::vector<std::pair<std::vector<unsigned char>, int>> oids;
	for (const auto &n : graph.nodes)
		oids.emplace_back(e.oid[(size_t)n.id], n.id);
	std::sort(oids.begin(), oids.end());
	for (size_t i = 1; i < oids.size(); i++) {
		if (oids[i].first == oids[i - 1].first) {
			if (error)
				*error = "duplicate object id between nodes " +
					std::to_string(oids[i - 1].second) + " and " +
					std::to_string(oids[i].second);
			return false;
		}
	}

	*out = std::move(e);
	return true;
}

} /* namespace pack_graph */

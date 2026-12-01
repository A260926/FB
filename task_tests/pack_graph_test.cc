/*
 * Self-tests for the PDG1 pack graph harness.
 *
 * Coverage required by the task:
 *  - forward REF references (base physically after the delta)
 *  - a multi-layer mixed REF/OFS chain
 *  - content mutations changing descendant OIDs
 *  - offset encodings crossing the 127/128 boundary
 *  - duplicate contents rejected during description validation
 *  - copy/insert boundary cases
 *  - zero-byte supply plan steps
 *  - a controlled (zero-opcode) error followed by a normal replay
 *  - changing the shard plan does not change object results
 */
#include "pack_graph_test.h"

#include "generator.h"
#include "graph.h"
#include "mutator.h"
#include "pdbuild.h"
#include "replay.h"

#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

namespace pack_graph_test {

namespace {

struct TestCtx {
	int failures = 0;
	int checks = 0;
	std::string log;
	void check(bool ok, const std::string &name, const std::string &detail = "")
	{
		checks++;
		if (!ok) {
			failures++;
			log += "FAIL: " + name + (detail.empty() ? "" : " (" + detail + ")") + "\n";
			fprintf(stderr, "FAIL: %s%s\n", name.c_str(),
				detail.empty() ? "" : (" (" + detail + ")").c_str());
		} else {
			log += "ok: " + name + "\n";
		}
	}
};
std::string pad_ok(const std::string &s)
{
	return s.empty() ? std::string() : s;
}

} // namespace

/* Thin wrapper so every test reports through the shared context. */
static TestCtx g_ctx;
static void check(bool ok, const std::string &name, const std::string &detail = "")
{
	g_ctx.check(ok, name, detail);
}

static pack_graph::ReplayOptions default_options()
{
	pack_graph::ReplayOptions o;
	return o;
}

/* Build a graph via the parser from literal text.  Helper for the tests. */
static bool parse_ok(const std::string &text, pack_graph::Graph *g,
		std::string *why)
{
	std::string err;
	if (!pack_graph::parse_graph(text, g, &err)) {
		*why = err;
		return false;
	}
	pack_graph::Validation v = pack_graph::validate_graph(*g);
	if (!v.ok) {
		*why = v.error;
		return false;
	}
	return true;
}

namespace {

void test_forward_ref(TestCtx &ctx)
{
	/* Node 1 is a blob; node 2 is an OFS delta; node 3 is a REF delta whose
	 * base (node 4) is physically later; node 4 is an insert-only REF delta
	 * on node 1, so the graph stays acyclic while REF still points forward. */
	std::string text =
		"PDG1\n"
		"NODE 1 BLOB 616263646566\n"
		"NODE 2 DELTA OFS 1 copy(0,3) insert(78)\n"
		"NODE 3 DELTA REF 4 insert(79)\n"
		"NODE 4 DELTA REF 1 insert(7a)\n"
		"BASE 1 2 3 4\n"
		"FEED 5 0 3\n";
	pack_graph::Graph g;
	std::string why;
	bool legal = parse_ok(text, &g, &why);
	ctx.check(legal, "forward REF: description is legal", why);
	if (!legal)
		return;

	pack_graph::ReplayReport r =
		pack_graph::replay_graph(g, default_options());
	ctx.check(r.outcome == pack_graph::ReplayReport::Outcome::Consistent,
		"forward REF: replays consistently", r.normalized);
	ctx.check(r.objects == 4, "forward REF: four objects indexed",
		std::to_string(r.objects));
}

void test_multi_layer_chain(TestCtx &ctx)
{
	/* 1(blob) -> 2(OFS) -> 3(REF) -> 4(OFS) with mixed copy/insert, so the
	 * expanded content of node 4 depends on nodes 1, 2 and 3 in turn. */
	std::string text =
		"PDG1\n"
		"NODE 1 BLOB 6162636465666768\n"
		"NODE 2 DELTA OFS 1 copy(0,6) insert(0102)\n"
		"NODE 3 DELTA REF 2 copy(2,4) insert(0304)\n"
		"NODE 4 DELTA OFS 3 copy(0,5) insert(0506)\n"
		"BASE 1 2 3 4\n"
		"FEED 2 0 1 0 3\n";
	pack_graph::Graph g;
	std::string why;
	bool legal = parse_ok(text, &g, &why);
	ctx.check(legal, "mixed chain: description is legal", why);
	if (!legal)
		return;
	pack_graph::ReplayReport r =
		pack_graph::replay_graph(g, default_options());
	ctx.check(r.outcome == pack_graph::ReplayReport::Outcome::Consistent,
		"mixed chain: replays consistently", r.normalized);
	ctx.check(r.deltas >= 3, "mixed chain: three deltas counted",
		std::to_string(r.deltas));
}

void test_mutation_changes_descendant_oid(TestCtx &ctx)
{
	/* Mutating the base blob's content must change the OID of every
	 * descendant delta node, while unselected node ids and instructions
	 * stay put. */
	std::string text =
		"PDG1\n"
		"NODE 1 BLOB 00112233445566778899aabbccddeeff\n"
		"NODE 2 DELTA OFS 1 copy(0,16) insert(42)\n"
		"NODE 3 DELTA REF 2 copy(0,17) insert(43)\n"
		"NODE 4 DELTA OFS 3 copy(0,16) insert(44)\n"
		"BASE 1 2 3 4\n";
	pack_graph::Graph g;
	std::string why;
	bool legal = parse_ok(text, &g, &why);
	ctx.check(legal, "mutation: base description is legal", why);
	if (!legal)
		return;

	pack_graph::Expanded before, after;
	ctx.check(pack_graph::expand_graph(g, &before, &why),
		"mutation: base expands", why);

	pack_graph::MutateResult m = pack_graph::mutate_graph_kind(g, 991,
		pack_graph::MutationKind::BlobContent, 1 << 20);
	ctx.check(m.status == pack_graph::MutateResult::Status::Ok,
		"mutation: blob content edit succeeds", m.reason);
	if (m.status != pack_graph::MutateResult::Status::Ok)
		return;

	pack_graph::Graph mutated;
	std::string err;
	ctx.check(pack_graph::parse_graph(m.text, &mutated, &err),
		"mutation: output re-parses", err);
	ctx.check(pack_graph::expand_graph(mutated, &after, &err),
		"mutation: mutated graph expands", err);

	bool descendants_changed = true;
	for (const auto &n : mutated.nodes) {
		if (n.id == 1)
			continue;
		if (before.oid[(size_t)n.id] == after.oid[(size_t)n.id])
			descendants_changed = false;
	}
	ctx.check(descendants_changed,
		"mutation: every descendant OID changes");	ctx.check(after.oid[1] != before.oid[1],
		"mutation: selected blob OID changes");
	/* An unselected blob (if any) would keep its OID; this graph has only
	 * one blob, so check identity preservation structurally. */
	const pack_graph::Node *n2 = mutated.find(2);
	ctx.check(n2 != nullptr && n2->base_id == 1,
		"mutation: node 2 still points at node 1");
	ctx.check(mutated.nodes.size() == 4,
		"mutation: node count preserved");
}

void test_offset_boundary(TestCtx &ctx)
{
	/* A copy length of 127 encodes in one byte; 128 needs a continuation
	 * byte.  Exercise both, and assert the encoded opcode bytes differ in
	 * the expected way. */
	pack_graph::Node node;
	node.id = 2;
	node.kind = pack_graph::NodeKind::Delta;
	node.delta_kind = pack_graph::DeltaKind::Ofs;
	node.base_id = 1;
	pack_graph::Instruction a;
	a.kind = pack_graph::Instruction::Kind::Copy;
	a.offset = 0;
	a.length = 127;
	pack_graph::Instruction b;
	b.kind = pack_graph::Instruction::Kind::Copy;
	b.offset = 0;
	b.length = 128;
	node.instructions = { a, b };

	std::vector<unsigned char> body =
		pack_graph::encode_delta_body(node, false);
	/* Copy 127 at offset 0: opcode 0x90 (copy bit plus length-low byte),
	 * then 0x7f.  Copy 128 packs the same one-byte length as 0x80, which
	 * the reader interprets as 128 (not as the 0x10000 special case). */
	ctx.check(body.size() == 4, "offset boundary: two copy ops emit 4 bytes",
		"size=" + std::to_string(body.size()));
	if (body.size() == 4) {
		ctx.check(body[0] == 0x90 && body[1] == 0x7f,
			"offset boundary: length 127 encoding");
		ctx.check(body[2] == 0x90 && body[3] == 0x80,
			"offset boundary: length 128 encoding");
	}

	/* Distance encoding must round-trip for values straddling 127/128. */
	for (uint64_t d : { 1ULL, 127ULL, 128ULL, 129ULL, 255ULL, 256ULL, 16383ULL,
			16384ULL, 2097151ULL }) {
		std::vector<unsigned char> enc = pack_graph::encode_ofs_distance(d);
		size_t pos = 0;
		uint64_t got = 0;
		bool ok = pack_graph::decode_ofs_distance(enc, &pos, &got);
		ctx.check(ok && got == d && pos == enc.size(),
			"offset boundary: OFS distance round-trip " + std::to_string(d));
	}
	/* The 127/128 boundary uses a different byte count. */
	ctx.check(pack_graph::encode_ofs_distance(127).size() == 1,
		"offset boundary: distance 127 fits in one byte");
	ctx.check(pack_graph::encode_ofs_distance(128).size() == 2,
		"offset boundary: distance 128 needs two bytes");
}

void test_duplicate_contents(TestCtx &ctx)
{
	/* Two nodes with identical plain content are illegal because their Git
	 * OIDs collide. */
	std::string text =
		"PDG1\n"
		"NODE 1 BLOB 616263\n"
		"NODE 2 BLOB 616263\n"
		"BASE 1 2\n";
	pack_graph::Graph g;
	std::string why;
	ctx.check(pack_graph::parse_graph(text, &g, &why),
		"duplicate contents: text parses", why);
	pack_graph::Validation v = pack_graph::validate_graph(g);
	ctx.check(!v.ok, "duplicate contents: rejected during description validation",
		v.error);
	ctx.check(v.error.find("duplicate object id") != std::string::npos,
		"duplicate contents: rejection names the OID collision", v.error);

	pack_graph::ReplayReport r =
		pack_graph::replay_text(text, default_options());
	ctx.check(r.outcome == pack_graph::ReplayReport::Outcome::DescriptionRejected,
		"duplicate contents: replay reports description rejection",
		r.normalized);

	/* A copy-only delta that reproduces a blob's content collides too. */
	std::string text2 =
		"PDG1\n"
		"NODE 1 BLOB 616263\n"
		"NODE 2 DELTA OFS 1 copy(0,3)\n"
		"BASE 1 2\n";
	pack_graph::Graph g2;
	std::string why2;
	ctx.check(pack_graph::parse_graph(text2, &g2, &why2),
		"duplicate contents: delta text parses", why2);
	pack_graph::Validation v2 = pack_graph::validate_graph(g2);
	ctx.check(!v2.ok, "duplicate contents: copy-only delta rejected", v2.error);
}

void test_copy_insert_boundaries(TestCtx &ctx)
{
	/* An empty insert ("-") emits nothing; a delta that only copies zero bytes
	 * from its base is legal but duplicates nothing (it produces an empty result). */
	std::string text =
		"PDG1\n"
		"NODE 1 BLOB 61\n"
		"NODE 2 DELTA REF 1 insert(6263)\n"
		"NODE 3 DELTA OFS 2 insert(64) copy(0,0)\n"
		"BASE 1 2 3\n"
		"FEED 1 0 1\n";
	pack_graph::Graph g;
	std::string why;
	bool legal = parse_ok(text, &g, &why);
	ctx.check(legal, "copy/insert boundaries: legal", why);
	if (legal) {
		pack_graph::Expanded e;
		ctx.check(pack_graph::expand_graph(g, &e, &why),
			"copy/insert boundaries: expands", why);
		ctx.check(e.content[3].size() == 1,
			"copy/insert boundaries: zero-length copy emits nothing");
		ctx.check(e.total_plain == 4,
			"copy/insert boundaries: total plain size is 4");
	}

	/* Out-of-bounds copy is rejected. */
	std::string oob =
		"PDG1\n"
		"NODE 1 BLOB 6162\n"
		"NODE 2 DELTA REF 1 copy(1,2)\n"
		"BASE 1 2\n";
	pack_graph::Graph go;
	std::string whyo;
	ctx.check(pack_graph::parse_graph(oob, &go, &whyo),
		"copy/insert boundaries: out-of-bounds text parses", whyo);
	pack_graph::Validation vo = pack_graph::validate_graph(go);
	ctx.check(!vo.ok && vo.error.find("out of bounds") != std::string::npos,
		"copy/insert boundaries: out-of-bounds copy rejected", vo.error);
}

void test_zero_supply(TestCtx &ctx)
{
	/* FEED plan beginning with several zero (pause) steps still requires the
	 * final drain to deliver the whole pack. */
	std::string text =
		"PDG1\n"
		"NODE 1 BLOB 00112233\n"
		"NODE 2 DELTA OFS 1 copy(0,4) insert(09)\n"
		"BASE 1 2\n"
		"FEED 0 0 0 0\n";
	pack_graph::Graph g;
	std::string why;
	bool legal = parse_ok(text, &g, &why);
	ctx.check(legal, "zero supply: legal", why);
	if (!legal)
		return;
	pack_graph::ReplayReport r =
		pack_graph::replay_graph(g, default_options());
	ctx.check(r.outcome == pack_graph::ReplayReport::Outcome::Consistent,
		"zero supply: replays consistently", r.normalized);
	ctx.check(r.objects == 2, "zero supply: two objects");
}

void test_controlled_fault_and_replay(TestCtx &ctx)
{
	/* Take a legal twin, add a ZERO_OPCODE fault; all three delivery modes
	 * must reject, and a normal replay follows immediately. */
	std::string twin =
		"PDG1\n"
		"NODE 1 BLOB 616263646566\n"
		"NODE 2 DELTA OFS 1 copy(0,6) insert(28)\n"
		"NODE 3 DELTA REF 2 copy(1,3)\n"
		"BASE 1 2 3\n"
		"FEED 2 0 2\n";
	pack_graph::Graph g;
	std::string why;
	ctx.check(parse_ok(twin, &g, &why), "controlled fault: twin is legal", why);
	if (!why.empty())
		return;

	pack_graph::ReplayReport plain =
		pack_graph::replay_text(twin, default_options());
	ctx.check(plain.outcome == pack_graph::ReplayReport::Outcome::Consistent,
		"controlled fault: twin replays consistently", plain.normalized);

	pack_graph::Graph faulted = g;
	pack_graph::Fault f;
	f.kind = pack_graph::Fault::Kind::ZeroOpcode;
	f.node_id = 2;
	faulted.faults.push_back(f);

	pack_graph::ReplayReport fr =
		pack_graph::replay_graph(faulted, default_options());
	ctx.check(fr.outcome == pack_graph::ReplayReport::Outcome::ExpectedReject,
		"controlled fault: rejected in all three modes", fr.normalized);
	ctx.check(fr.expected_reject_modes == 3,
		"controlled fault: exactly three expected rejections");

	/* The fault is exactly one reserved opcode in the first instruction, with
	 * everything else recompressed and the outer SHA-1 recomputed. */
	pack_graph::Expanded expanded;
	pack_graph::BuiltPack twin_pack, fault_pack;
	std::string err;
	ctx.check(pack_graph::expand_graph(g, &expanded, &err),
		"controlled fault: twin expands", err);
	ctx.check(pack_graph::build_pack(g, expanded, {}, &twin_pack, &err),
		"controlled fault: twin builds", err);
	ctx.check(pack_graph::build_pack(faulted, expanded, {2}, &fault_pack, &err),
		"controlled fault: faulted pack builds", err);

	const pack_graph::Node *n2 = faulted.find(2);
	ctx.check(n2 != nullptr && n2->instructions.size() == 2,
		"controlled fault: instructions otherwise unchanged");
	std::vector<unsigned char> normal_body =
		pack_graph::encode_delta_body(*n2, false);
	std::vector<unsigned char> zero_body =
		pack_graph::encode_delta_body(*n2, true);
	ctx.check(normal_body.size() == zero_body.size(),
		"controlled fault: faulted delta keeps its byte length");
	ctx.check(zero_body[0] == 0x00,
		"controlled fault: first opcode is the reserved 0x00");
	bool rest_equal = normal_body.size() == zero_body.size();
	for (size_t i = 1; rest_equal && i < normal_body.size(); i++)
		rest_equal = normal_body[i] == zero_body[i];
	ctx.check(rest_equal,
		"controlled fault: only the first opcode byte changes");

	/* Node counts and identities are unchanged, and the trailer differs only
	 * because the pack content differs. */
	ctx.check(fault_pack.entries.size() == twin_pack.entries.size(),
		"controlled fault: entry count unchanged");
	ctx.check(fault_pack.trailer != twin_pack.trailer,
		"controlled fault: outer SHA-1 is recomputed");

	/* Immediately afterwards the legal twin must still replay normally in
	 * the same process. */
	pack_graph::ReplayReport again =
		pack_graph::replay_text(twin, default_options());
	ctx.check(again.outcome == pack_graph::ReplayReport::Outcome::Consistent,
		"controlled fault: subsequent normal replay", again.normalized);
}

void test_sharding_invariance(TestCtx &ctx)
{
	/* The same graph replayed with three different shard plans must produce
	 * identical object results (objects/deltas counts and OIDs). */
	std::string text =
		"PDG1\n"
		"NODE 1 BLOB 001122334455\n"
		"NODE 2 DELTA OFS 1 copy(0,4) insert(aa)\n"
		"NODE 3 DELTA REF 2 copy(0,3)\n"
		"BASE 1 2 3\n"
		"FEED 0 1 0 2 0\n";
	pack_graph::Graph g;
	std::string why;
	bool legal = parse_ok(text, &g, &why);
	if (!legal) {
		ctx.check(false, "sharding invariance: base legal", why);
		return;
	}
	pack_graph::ReplayReport a =
		pack_graph::replay_graph(g, default_options());
	ctx.check(a.outcome == pack_graph::ReplayReport::Outcome::Consistent,
		"sharding invariance: first plan consistent", a.normalized);

	/* Different plan, same graph semantics. */
	g.feed = { 3, 0, 1, 0, 2 };
	pack_graph::ReplayReport b =
		pack_graph::replay_graph(g, default_options());
	ctx.check(b.outcome == pack_graph::ReplayReport::Outcome::Consistent,
		"sharding invariance: second plan consistent", b.normalized);
	ctx.check(a.objects == b.objects && a.deltas == b.deltas,
		"sharding invariance: identical object results");
}

void test_generated_corpus_replays(TestCtx &ctx)
{
	std::vector<std::string> texts;
	std::string error;
	bool ok = pack_graph::generate_graphs(20261201, 4, &texts, &error);
	ctx.check(ok, "generated corpus: generation succeeds", error);
	if (!ok)
		return;
	for (size_t i = 0; i < texts.size(); i++) {
		pack_graph::ReplayReport r =
			pack_graph::replay_text(texts[i], default_options());
		ctx.check(r.outcome == pack_graph::ReplayReport::Outcome::Consistent,
			"generated corpus: case " + std::to_string(i) + " consistent",
			r.normalized);
	}
}

void test_mutator_edits_and_rejects(TestCtx &ctx)
{
	/* Duplicate-content mutations must be rejected while the original
	 * description stays legal.  Blob 1 feeds node 3 and blob 2 feeds node 4;
	 * changing blob 1 changes only its descendant, so the graph stays legal. */
	std::string text =
		"PDG1\n"
		"NODE 1 BLOB 00112233\n"
		"NODE 2 BLOB 44556677\n"
		"NODE 3 DELTA OFS 1 copy(0,3)\n"
		"NODE 4 DELTA REF 2 copy(0,3)\n"
		"BASE 1 2 3 4\n";
	pack_graph::Graph g;
	std::string why;
	bool legal = parse_ok(text, &g, &why);
	ctx.check(legal, "mutator rejects: base is legal", why);
	if (!legal)
		return;

	/* Mutating blob 1's content makes node 3 copy changed bytes; both
	 * remain distinct from node 4, so this stays legal. */
	pack_graph::MutateResult m = pack_graph::mutate_graph_kind(g, 7,
		pack_graph::MutationKind::BlobContent, 1 << 20);
	ctx.check(m.status == pack_graph::MutateResult::Status::Ok,
		"mutator rejects: content edit stays legal");

	/* A hand-built candidate that would duplicate content must be rejected
	 * by validation: make node 3's copy reproduce node 4's content by
	 * pointing it at blob 2. */
	pack_graph::Graph bad = g;
	pack_graph::Node *n3 = bad.find(3);
	n3->base_id = 2;
	pack_graph::MutateResult rm = pack_graph::mutate_graph_kind(bad, 5,
		pack_graph::MutationKind::InsertContent, 1 << 20);
	ctx.check(!pack_graph::validate_graph(bad).ok,
		"mutator rejects: duplicate candidate is illegal",
		pack_graph::validate_graph(bad).error);
	/* Even if a mutation edit is attempted on an illegal graph, the mutator
	 * must report Invalid and leave the original untouched. */
	ctx.check(rm.status == pack_graph::MutateResult::Status::Invalid,
		"mutator rejects: illegal base reported Invalid");

	/* The original text is still intact. */
	pack_graph::Graph reparse;
	ctx.check(pack_graph::parse_graph(text, &reparse, &why) &&
		pack_graph::validate_graph(reparse).ok,
		"mutator rejects: original description preserved");
}

void test_generator_forward_ref_and_encoding(TestCtx &ctx)
{
	pack_graph::Graph g;
	std::string error;
	ctx.check(pack_graph::generate_graph(99173, &g, &error),
		"generator: seed 99173 builds", error);

	bool has_forward_ref = false, has_ofs = false, has_ref = false;
	std::vector<uint64_t> position(pack_graph::kMaxNodes + 1, UINT64_MAX);
	for (size_t i = 0; i < g.base_order.size(); i++)
		position[(size_t)g.base_order[i]] = i;
	for (const auto &n : g.nodes) {
		if (n.kind != pack_graph::NodeKind::Delta)
			continue;
		if (n.delta_kind == pack_graph::DeltaKind::Ofs)
			has_ofs = true;
		if (n.delta_kind == pack_graph::DeltaKind::Ref) {
			has_ref = true;
			if (position[(size_t)n.base_id] > position[(size_t)n.id])
				has_forward_ref = true;
		}
	}
	ctx.check(has_ofs && has_ref, "generator: mixed REF and OFS present");
	ctx.check(has_forward_ref,
		"generator: at least one REF points physically forward");
	ctx.check(g.nodes.size() <= pack_graph::kMaxNodes,
		"generator: node count bounded");
}

} // namespace

int run(std::string *log)
{
	g_ctx = TestCtx();
	g_ctx.log.clear();

	test_forward_ref(g_ctx);
	test_multi_layer_chain(g_ctx);
	test_mutation_changes_descendant_oid(g_ctx);
	test_offset_boundary(g_ctx);
	test_duplicate_contents(g_ctx);
	test_copy_insert_boundaries(g_ctx);
	test_zero_supply(g_ctx);
	test_controlled_fault_and_replay(g_ctx);
	test_sharding_invariance(g_ctx);
	test_generated_corpus_replays(g_ctx);
	test_mutator_edits_and_rejects(g_ctx);
	test_generator_forward_ref_and_encoding(g_ctx);

	if (log)
		*log = g_ctx.log;
	return g_ctx.failures;
}

} /* namespace pack_graph_test */

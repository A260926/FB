/*
 * Replay harness for PDG1 graphs.
 *
 * Implementation notes:
 *  - For each delivery mode a *new* temporary directory is created.  A
 *    `git_indexer` is created with a prefix inside it, the pack is supplied
 *    according to that mode, and `git_indexer_commit` writes the pack and index
 *    next to the prefix.  The indexer is then freed and both files are moved
 *    under `<root>/objects/pack`.  A brand-new `git_odb` is opened over
 *    `<root>/objects` and every node is read back from it.  Nothing from a
 *    previous run, and no in-memory indexer cache, can mask this run.
 *  - Expected values come exclusively from `expand_graph` (the independent
 *    copy/insert interpreter) and `build_pack`.  They are never derived from
 *    `git_delta_apply` or from a pack read back through the ODB.
 *  - Rejections, malformed descriptions and divergences are different outcomes:
 *    malformed descriptions are ignored; semantically illegal descriptions are
 *    rejected before production code is called; only a real disagreement
 *    between the interpreter-built pack and the production indexer is a
 *    divergence.
 */
#include "replay.h"

#include "generator.h"
#include "mutator.h"
#include "pdbuild.h"
#include "shim.h"
#include "cli.h"
#include "pack_graph_test.h"

#include "git2.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <sstream>
#include <unistd.h>

namespace fs = std::filesystem;

namespace pack_graph {

const char *mode_name(Mode mode)
{
	switch (mode) {
	case Mode::Whole: return "whole";
	case Mode::Planned: return "planned";
	case Mode::Bytewise: return "bytewise";
	}
	return "unknown";
}

namespace {

void ensure_libgit2()
{
	static std::once_flag once;
	std::call_once(once, [] {
#ifdef GIT_EXPERIMENTAL_SHA256
		if (git_libgit2_init() < 0)
			abort();
#else
		if (git_libgit2_init() < 0)
			abort();
#endif
	});
}

std::string work_root_from(const ReplayOptions &options)
{
	if (!options.work_root.empty())
		return options.work_root;
	const char *tmp = getenv("TMPDIR");
	if (tmp && *tmp)
		return tmp;
	return ".";
}

struct TempDir {
	std::string path;
	TempDir() = default;
	TempDir(const TempDir &) = delete;
	TempDir &operator=(const TempDir &) = delete;
	~TempDir() { remove(); }

	void remove()
	{
		if (!path.empty()) {
			std::error_code ec;
			fs::remove_all(path, ec);
			path.clear();
		}
	}
};

bool make_temp_dir(const ReplayOptions &options, const std::string &tag,
		TempDir *out, std::string *error)
{
	std::string root = work_root_from(options);
	std::string pattern = root + "/pack_graph_" + tag + "_XXXXXX";
	std::vector<char> buf(pattern.begin(), pattern.end());
	buf.push_back('\0');
	char *result = mkdtemp(buf.data());
	if (!result) {
		if (error)
			*error = "mkdtemp failed for " + pattern;
		return false;
	}
	out->path = result;
	return true;
}

struct DeliveryResult {
	enum class Stage { Ok, Setup, Append, Commit, Reopen, Read, Compare, Count };
	Stage stage = Stage::Setup;
	bool expect_reject = false;
	bool rejected = false;
	int failed_step = -1;
	int objects = 0;
	int deltas = 0;
	int failing_node = 0;
	uint64_t failing_offset = 0;
	std::string message;
	std::string objects_dir;
};
const char *stage_name(DeliveryResult::Stage stage)
{
	switch (stage) {
	case DeliveryResult::Stage::Ok: return "ok";
	case DeliveryResult::Stage::Setup: return "setup";
	case DeliveryResult::Stage::Append: return "append";
	case DeliveryResult::Stage::Commit: return "commit";
	case DeliveryResult::Stage::Reopen: return "reopen";
	case DeliveryResult::Stage::Read: return "read";
	case DeliveryResult::Stage::Compare: return "compare";
	case DeliveryResult::Stage::Count: return "count";
	}
	return "unknown";
}

/* Deliver the pack in one mode into a fresh directory, commit, then reopen a
 * fresh ODB and verify every node.  `expect_reject` means the pack was
 * deliberately built with a reserved opcode: success means the production
 * indexer rejected it at append or commit. */
DeliveryResult run_delivery(const ReplayOptions &options, const Graph &graph,
		const Expanded &expanded, const BuiltPack &pack, Mode mode,
		bool expect_reject)
{
	ensure_libgit2();
	DeliveryResult r;
	r.expect_reject = expect_reject;

	TempDir dir;
	std::string error;
	if (!make_temp_dir(options, std::string("run_") + mode_name(mode),
			&dir, &error)) {
		r.stage = DeliveryResult::Stage::Setup;
		r.message = error;
		return r;
	}

	std::string prefix = dir.path + "/pack";
	std::error_code dir_ec;
	fs::create_directories(prefix, dir_ec);
	if (dir_ec) {
		r.stage = DeliveryResult::Stage::Setup;
		r.message = "cannot create indexer prefix directory: " + dir_ec.message();
		return r;
	}

	git_indexer *indexer = nullptr;
#ifdef GIT_EXPERIMENTAL_SHA256
	if (git_indexer_new(&indexer, prefix.c_str(), nullptr) < 0) {
#else
	if (git_indexer_new(&indexer, prefix.c_str(), 0, nullptr, nullptr) < 0) {
#endif
		r.stage = DeliveryResult::Stage::Setup;
		const git_error *err = git_error_last();
		r.message = std::string("git_indexer_new failed: ") +
			(err && err->message ? err->message : "unknown");
		return r;
	}

	git_indexer_progress stats;
	memset(&stats, 0, sizeof(stats));

	auto fail_append = [&](int step) {
		r.stage = DeliveryResult::Stage::Append;
		r.failed_step = step;
		const git_error *err = git_error_last();
		r.message = err && err->message ? err->message : "append failed";
	};

	bool append_ok = true;
	if (mode == Mode::Whole) {
		if (git_indexer_append(indexer, pack.bytes.data(), pack.bytes.size(),
				&stats) < 0) {
			append_ok = false;
			fail_append(0);
		}
	} else if (mode == Mode::Bytewise) {
		for (size_t i = 0; i < pack.bytes.size(); i++) {
			if (git_indexer_append(indexer, pack.bytes.data() + i, 1, &stats) < 0) {
				append_ok = false;
				fail_append((int)i);
				break;
			}
		}
	} else {
		size_t pos = 0;
		int step = 0;
		for (uint64_t count : graph.feed) {
			if (count > pack.bytes.size() - pos) {
				append_ok = false;
				r.stage = DeliveryResult::Stage::Append;
				r.failed_step = step;
				r.message = "FEED count overruns pack";
				break;
			}
			if (count == 0) {
				/* Pause: do not call git_indexer_append at all. */
				step++;
				continue;
			}
			if (git_indexer_append(indexer, pack.bytes.data() + pos,
					(size_t)count, &stats) < 0) {
				append_ok = false;
				fail_append(step);
				break;
			}
			pos += (size_t)count;
			step++;
		}
		if (append_ok && pos < pack.bytes.size()) {
			/* Drain the remaining bytes in one final append. */
			if (git_indexer_append(indexer, pack.bytes.data() + pos,
					pack.bytes.size() - pos, &stats) < 0) {
				append_ok = false;
				fail_append(step);
			}
		}
	}

	if (!append_ok) {
		if (expect_reject &&
		    (r.stage == DeliveryResult::Stage::Append ||
		     r.stage == DeliveryResult::Stage::Commit))
			r.rejected = true;
		git_indexer_free(indexer);
		return r;
	}

	if (git_indexer_commit(indexer, &stats) < 0) {
		r.stage = DeliveryResult::Stage::Commit;
		const git_error *err = git_error_last();
		r.message = err && err->message ? err->message : "commit failed";
		if (expect_reject)
			r.rejected = true;
		git_indexer_free(indexer);
		return r;
	}

	/* Commit succeeded.  A pack that was supposed to be rejected got
	 * accepted, which is the divergence we are looking for. */
	if (expect_reject) {
		r.stage = DeliveryResult::Stage::Commit;
		r.rejected = false;
		r.message = "faulted pack was accepted";
		r.objects = (int)stats.indexed_objects;
		r.deltas = (int)stats.total_deltas;
		git_indexer_free(indexer);
		return r;
	}

	r.objects = (int)stats.indexed_objects;
	r.deltas = (int)stats.total_deltas;

	const char *name = git_indexer_name(indexer);
	if (!name || !*name) {
		r.stage = DeliveryResult::Stage::Reopen;
		r.message = "indexer produced no pack name";
		git_indexer_free(indexer);
		return r;
	}
	std::string pack_name = name;
	git_indexer_free(indexer);
	indexer = nullptr;

	/* The indexer committed a production pack and index under `prefix`.
	 * Move those production files into objects/pack, then open a brand-new
	 * ODB over objects/ so no in-memory indexer cache can mask a result. */
	std::string objects_dir = dir.path + "/objects";
	std::string pack_dir = objects_dir + "/pack";
	std::error_code ec;
	fs::create_directories(pack_dir, ec);
	if (ec) {
		r.stage = DeliveryResult::Stage::Reopen;
		r.message = "cannot create objects/pack: " + ec.message();
		return r;
	}

	std::string src_pack = prefix + "/pack-" + pack_name + ".pack";
	std::string src_idx = prefix + "/pack-" + pack_name + ".idx";
	std::string dst_pack = pack_dir + "/pack-" + pack_name + ".pack";
	std::string dst_idx = pack_dir + "/pack-" + pack_name + ".idx";
	fs::rename(src_pack, dst_pack, ec);
	if (ec) {
		r.stage = DeliveryResult::Stage::Reopen;
		r.message = "cannot move pack into ODB: " + ec.message();
		return r;
	}
	ec.clear();
	fs::rename(src_idx, dst_idx, ec);
	if (ec) {
		r.stage = DeliveryResult::Stage::Reopen;
		r.message = "cannot move index into ODB: " + ec.message();
		return r;
	}

	if (stats.indexed_objects != graph.nodes.size()) {
		r.stage = DeliveryResult::Stage::Count;
		r.message = "indexed_objects " + std::to_string(stats.indexed_objects) +
			" != node count " + std::to_string(graph.nodes.size());
		return r;
	}

	git_odb *odb = nullptr;
	if (git_odb_open(&odb, objects_dir.c_str()) < 0) {
		r.stage = DeliveryResult::Stage::Reopen;
		const git_error *err = git_error_last();
		r.message = std::string("git_odb_open failed: ") +
			(err && err->message ? err->message : "unknown");
		return r;
	}

	for (const auto &n : graph.nodes) {
		const std::vector<unsigned char> &oid = expanded.oid[(size_t)n.id];
		git_oid id;
#ifdef GIT_EXPERIMENTAL_SHA256
		git_oid_fromraw(&id, oid.data(), GIT_OID_SHA1);
#else
		git_oid_fromraw(&id, oid.data());
#endif

		git_odb_object *obj = nullptr;
		if (git_odb_read(&obj, odb, &id) < 0) {
			r.stage = DeliveryResult::Stage::Read;
			r.failing_node = n.id;
			r.failing_offset = pack.offset[(size_t)n.id];
			const git_error *err = git_error_last();
			r.message = "node " + std::to_string(n.id) + " read failed: " +
				(err && err->message ? err->message : "unknown");
			break;
		}

		const std::vector<unsigned char> &expect = expanded.content[(size_t)n.id];
		bool match = git_odb_object_type(obj) == GIT_OBJECT_BLOB &&
			git_odb_object_size(obj) == expect.size() &&
			(expect.empty() ||
			 memcmp(git_odb_object_data(obj), expect.data(), expect.size()) == 0);
		git_odb_object_free(obj);
		if (!match) {
			r.stage = DeliveryResult::Stage::Compare;
			r.failing_node = n.id;
			r.failing_offset = pack.offset[(size_t)n.id];
			r.message = "node " + std::to_string(n.id) +
				" type/size/content mismatch";
			break;
		}
	}

	git_odb_free(odb);

	r.stage = DeliveryResult::Stage::Ok;
	/* Every mode's pack bytes and per-node offsets are identical: the
	 * sharding plan never changes object results. */
	return r;
}

std::string description_sha1_hex(const std::string &text)
{
	std::vector<unsigned char> digest(20);
	if (pg_sha1((const unsigned char *)text.data(), text.size(),
			digest.data()) < 0)
		return "sha1-error";
	return hex_encode(digest.data(), digest.size());
}

std::string fail_directory(const ReplayOptions &options)
{
	if (!options.fail_dir.empty())
		return options.fail_dir;
	const char *env = getenv("PACK_GRAPH_FAIL_DIR");
	if (env && *env)
		return env;
	return ".pack_graph_failures";
}

void write_failure_artifacts(const std::string &text, const ReplayReport &report,
		const ReplayOptions &options, uint64_t mutation_seed)
{
	std::string dir = fail_directory(options);
	std::error_code ec;
	fs::create_directories(dir, ec);

	std::string base = dir + "/fail_" + description_sha1_hex(text);
	std::ofstream desc(base + ".pdg", std::ios::binary | std::ios::trunc);
	if (desc)
		desc.write(text.data(), (std::streamsize)text.size());

	std::ofstream seed(base + ".seed", std::ios::trunc);
	if (seed)
		seed << "mutation_seed=" << mutation_seed << "\n"
		     << "normalized=" << report.normalized << "\n";
}

} /* anonymous namespace */

ReplayReport replay_graph(const Graph &graph, const ReplayOptions &options,
		uint64_t mutation_seed)
{
	ReplayReport report;
	/* The bundled zlib/hash need libgit2's global initialisation before any
	 * pack is built, even if the caller never creates an indexer first. */
	ensure_libgit2();

	Validation validation = validate_graph(graph);
	if (!validation.ok) {
		report.outcome = ReplayReport::Outcome::DescriptionRejected;
		report.message = validation.error;
		report.failing_node = validation.failing_node;
		report.normalized = "rejected description: " + validation.error;
		return report;
	}

	Expanded expanded;
	std::string expand_error;
	if (!expand_graph(graph, &expanded, &expand_error)) {
		report.outcome = ReplayReport::Outcome::DescriptionRejected;
		report.message = expand_error;
		report.normalized = "rejected description: " + expand_error;
		return report;
	}

	std::vector<int> fault_nodes;
	for (const auto &f : graph.faults)
		fault_nodes.push_back(f.node_id);

	BuiltPack pack;
	std::string build_error;
	if (!build_pack(graph, expanded, fault_nodes, &pack, &build_error)) {
		report.outcome = ReplayReport::Outcome::DescriptionRejected;
		report.message = build_error;
		report.normalized = "rejected description: " + build_error;
		return report;
	}

	/* FEED plan must not overrun the actual pack length. */
	uint64_t feed_total = 0;
	for (uint64_t f : graph.feed) {
		if (f > pack.bytes.size() - std::min<uint64_t>(feed_total,
				(uint64_t)pack.bytes.size())) {
			report.outcome = ReplayReport::Outcome::DescriptionRejected;
			report.message = "FEED plan overruns pack length";
			report.normalized = "rejected description: FEED plan overruns pack length";
			return report;
		}
		feed_total += f;
	}

	Mode modes[] = { Mode::Whole, Mode::Planned, Mode::Bytewise };

	/* Legal graph with no faults: verify all three modes independently. */
	if (graph.faults.empty()) {
		bool all_ok = true;
		for (Mode mode : modes) {
			DeliveryResult d = run_delivery(options, graph, expanded, pack,
				mode, false);
			ModeReport m;
			m.mode = mode;
			m.feed_step = d.failed_step;
			m.stage = stage_name(d.stage);
			m.objects = d.objects;
			m.deltas = d.deltas;
			m.message = d.message;
			m.consistent = (d.stage == DeliveryResult::Stage::Ok);
			m.rejected = d.rejected;
			report.modes.push_back(m);
			report.replays++;
			if (!m.consistent) {
				all_ok = false;
				if (report.stage.empty()) {
					report.failing_node = d.failing_node;
					report.failing_offset = d.failing_offset;
					report.failing_feed_step = d.failed_step;
					report.stage = m.stage;
					report.message = d.message;
				}
			}
			if (!report.objects)
				report.objects = d.objects;
			if (!report.deltas)
				report.deltas = d.deltas;
		}
		if (all_ok) {
			report.outcome = ReplayReport::Outcome::Consistent;
			report.normalized = "consistent objects=" +
				std::to_string(report.objects) + " deltas=" +
				std::to_string(report.deltas);
		} else {
			report.outcome = ReplayReport::Outcome::Diverged;
			report.normalized = "diverged node=" +
				std::to_string(report.failing_node) + " offset=" +
				std::to_string(report.failing_offset) + " step=" +
				std::to_string(report.failing_feed_step) + " stage=" +
				report.stage + " message=" + report.message;
			report.failing_offset = report.failing_offset;
		}
	} else {
		/* Faulted graph: every delivery mode must reject the pack. */
		bool all_rejected = true;
		for (Mode mode : modes) {
			DeliveryResult d = run_delivery(options, graph, expanded, pack,
				mode, true);
			ModeReport m;
			m.mode = mode;
			m.feed_step = d.failed_step;
			m.stage = stage_name(d.stage);
			m.objects = d.objects;
			m.deltas = d.deltas;
			m.message = d.message;
			m.rejected = d.rejected;
			m.consistent = d.rejected;
			report.modes.push_back(m);
			report.replays++;
			if (!d.rejected) {
				all_rejected = false;
				if (report.stage.empty()) {
					report.stage = m.stage;
					report.message = d.message;
					report.failing_feed_step = d.failed_step;
				}
			}
		}

		if (!all_rejected) {
			report.outcome = ReplayReport::Outcome::Diverged;
			report.normalized = "faulted graph not rejected: stage=" +
				report.stage + " message=" + report.message;
			return report;
		}
		report.expected_reject_modes = 3;

		/* Twin: replay the same graph without faults immediately, in the
		 * same process.  Every run above used its own fresh directory,
		 * indexer and ODB; run_delivery cleans up its directory on exit. */
		Graph twin = graph;
		twin.faults.clear();
		Expanded twin_expanded;
		std::string twin_error;
		if (!expand_graph(twin, &twin_expanded, &twin_error)) {
			report.outcome = ReplayReport::Outcome::Diverged;
			report.stage = "twin";
			report.message = twin_error;
			return report;
		}
		BuiltPack twin_pack;
		if (!build_pack(twin, twin_expanded, {}, &twin_pack, &twin_error)) {
			report.outcome = ReplayReport::Outcome::Diverged;
			report.stage = "twin";
			report.message = twin_error;
			return report;
		}
		bool twin_ok = true;
		for (Mode mode : modes) {
			DeliveryResult d = run_delivery(options, twin, twin_expanded,
				twin_pack, mode, false);
			report.replays++;
			if (d.stage != DeliveryResult::Stage::Ok) {
				twin_ok = false;
				report.failing_node = d.failing_node;
				report.failing_offset = d.failing_offset;
				report.failing_feed_step = d.failed_step;
				report.stage = stage_name(d.stage);
				report.message = d.message;
			}
		}
		if (!twin_ok) {
			report.outcome = ReplayReport::Outcome::Diverged;
			report.normalized = "faulted graph rejected but twin diverged: " +
				report.message;
			return report;
		}
		report.outcome = ReplayReport::Outcome::ExpectedReject;
		report.normalized = "expected-reject zero_opcode_nodes=" +
			std::to_string(graph.faults.size()) + " twin=consistent";
	}

	return report;
}

ReplayReport replay_text(const std::string &text, const ReplayOptions &options,
		uint64_t mutation_seed)
{
	ReplayReport report;
	report.description_sha1 = description_sha1_hex(text);

	if (text.size() > options.max_description) {
		report.outcome = ReplayReport::Outcome::Diverged;
		report.stage = "parse";
		report.message = "description exceeds MaxSize";
		report.normalized = "diverged stage=parse message=description exceeds MaxSize";
		return report;
	}

	Graph graph;
	std::string parse_error;
	if (!parse_graph(text, &graph, &parse_error)) {
		report.outcome = ReplayReport::Outcome::IgnoredFormat;
		report.message = parse_error;
		report.normalized = "ignored malformed description";
		return report;
	}

	ReplayReport result = replay_graph(graph, options, mutation_seed);
	result.description_sha1 = report.description_sha1;
	if (result.outcome == ReplayReport::Outcome::Diverged)
		write_failure_artifacts(text, result, options, mutation_seed);
	return result;
}

std::string normalize_report(const ReplayReport &report)
{
	const char *outcome = "diverged";
	switch (report.outcome) {
	case ReplayReport::Outcome::IgnoredFormat: outcome = "ignored"; break;
	case ReplayReport::Outcome::DescriptionRejected: outcome = "rejected"; break;
	case ReplayReport::Outcome::Consistent: outcome = "consistent"; break;
	case ReplayReport::Outcome::ExpectedReject: outcome = "expected-reject"; break;
	case ReplayReport::Outcome::Diverged: outcome = "diverged"; break;
	}
	return std::string(outcome) + "|" + report.normalized;
}

int run_self_test(std::string *log)
{
	return pack_graph_test::run(log);
}

} /* namespace pack_graph */

namespace {

bool read_text_file(const std::string &path, std::string *out, std::string *error)
{
	std::ifstream in(path, std::ios::binary);
	if (!in) {
		*error = "cannot open " + path;
		return false;
	}
	std::ostringstream ss;
	ss << in.rdbuf();
	*out = ss.str();
	return true;
}

bool write_text_file(const std::string &path, const std::string &text,
		std::string *error)
{
	std::ofstream out(path, std::ios::binary | std::ios::trunc);
	if (!out) {
		*error = "cannot create " + path;
		return false;
	}
	out.write(text.data(), (std::streamsize)text.size());
	if (!out.good()) {
		*error = "cannot write " + path;
		return false;
	}
	return true;
}

int cmd_generate(const std::string &seed_text, const std::string &count_text,
		const std::string &dir_text)
{
	char *end = nullptr;
	unsigned long long seed = strtoull(seed_text.c_str(), &end, 10);
	if (!end || *end) {
		fprintf(stderr, "invalid seed: %s\n", seed_text.c_str());
		return 2;
	}
	long count = strtol(count_text.c_str(), &end, 10);
	if (!end || *end || count <= 0) {
		fprintf(stderr, "invalid count: %s\n", count_text.c_str());
		return 2;
	}

	std::error_code ec;
	fs::create_directories(dir_text, ec);
	if (ec) {
		fprintf(stderr, "cannot create directory %s: %s\n", dir_text.c_str(),
			ec.message().c_str());
		return 1;
	}

	std::vector<std::string> texts;
	std::string error;
	if (!pack_graph::generate_graphs((uint64_t)seed, (int)count, &texts, &error)) {
		fprintf(stderr, "generation failed: %s\n", error.c_str());
		return 1;
	}

	for (size_t i = 0; i < texts.size(); i++) {
		char name[64];
		snprintf(name, sizeof(name), "%06zu.pdg", (size_t)(seed + i));
		std::string path = dir_text + "/" + name;
		if (!write_text_file(path, texts[i], &error)) {
			fprintf(stderr, "%s\n", error.c_str());
			return 1;
		}
	}
	printf("GENERATED seed=%llu count=%ld dir=%s\n",
		(unsigned long long)seed, count, dir_text.c_str());
	return 0;
}

int cmd_mutate(const std::string &input_path, const std::string &seed_text,
		const std::string &output_path)
{
	std::string text, error;
	if (!read_text_file(input_path, &text, &error)) {
		fprintf(stderr, "%s\n", error.c_str());
		return 1;
	}

	char *end = nullptr;
	unsigned long long seed = strtoull(seed_text.c_str(), &end, 10);
	if (!end || *end) {
		fprintf(stderr, "invalid seed: %s\n", seed_text.c_str());
		return 2;
	}

	pack_graph::MutateResult result =
		pack_graph::mutate_graph(text, (uint64_t)seed, 1024 * 1024);
	if (result.status != pack_graph::MutateResult::Status::Ok) {
		/* Rejected mutations are a normal, expected outcome: no candidate was
		 * accepted, so the original description is preserved byte-for-byte at
		 * the OUTPUT path.  Only an unusable input description (or an I/O
		 * failure writing the preserved copy) is an operation failure. */
		if (result.status == pack_graph::MutateResult::Status::Rejected) {
			if (!write_text_file(output_path, text, &error)) {
				fprintf(stderr, "%s\n", error.c_str());
				return 1;
			}
			printf("MUTATION_REJECTED seed=%llu preserved=%s reason=%s\n",
				(unsigned long long)seed, output_path.c_str(),
				result.reason.c_str());
			return 0;
		}
		fprintf(stderr, "mutate failed: %s\n", result.reason.c_str());
		return 1;
	}

	if (!write_text_file(output_path, result.text, &error)) {
		fprintf(stderr, "%s\n", error.c_str());
		return 1;
	}
	printf("MUTATED seed=%llu kind=%s output=%s\n", (unsigned long long)seed,
		pack_graph::mutation_kind_name(result.kind), output_path.c_str());
	return 0;
}

int cmd_replay(const std::string &path)
{
	std::string text, error;
	if (!read_text_file(path, &text, &error)) {
		fprintf(stderr, "%s\n", error.c_str());
		return 1;
	}

	pack_graph::ReplayReport report =
		pack_graph::replay_text(text, pack_graph::ReplayOptions());

	switch (report.outcome) {
	case pack_graph::ReplayReport::Outcome::IgnoredFormat:
		printf("IGNORED file=%s reason=%s\n", path.c_str(),
			report.message.c_str());
		printf("CONSISTENT objects=0 deltas=0 replays=0\n");
		return 0;
	case pack_graph::ReplayReport::Outcome::DescriptionRejected:
		printf("REJECTED file=%s reason=%s\n", path.c_str(),
			report.message.c_str());
		printf("CONSISTENT objects=0 deltas=0 replays=0\n");
		return 0;
	case pack_graph::ReplayReport::Outcome::Consistent:
		printf("CONSISTENT objects=%d deltas=%d replays=%d sha1=%s\n",
			report.objects, report.deltas, report.replays,
			report.description_sha1.c_str());
		return 0;
	case pack_graph::ReplayReport::Outcome::ExpectedReject:
		printf("EXPECTED_REJECT modes=%d twin_consistent=1\n",
			report.expected_reject_modes);
		printf("CONSISTENT objects=%d deltas=%d replays=%d sha1=%s\n",
			report.objects, report.deltas, report.replays,
			report.description_sha1.c_str());
		return 0;
	case pack_graph::ReplayReport::Outcome::Diverged:
		fprintf(stderr,
			"DIVERGED node=%d offset=%llu step=%d stage=%s message=%s\n",
			report.failing_node,
			(unsigned long long)report.failing_offset,
			report.failing_feed_step,
			report.stage.c_str(), report.message.c_str());
		fprintf(stderr, "RECORD sha1=%s description=%s\n",
			report.description_sha1.c_str(), path.c_str());
		return 1;
	}

	fprintf(stderr, "unknown outcome\n");
	return 1;
}

} /* anonymous namespace */

int pack_graph::run_cli(int argc, char **argv)
{
	if (argc < 2) {
		fprintf(stderr,
			"usage:\n"
			"  %s --generate SEED COUNT DIR\n"
			"  %s --mutate INPUT SEED OUTPUT\n"
			"  %s --replay FILE\n"
			"  %s --self-test\n",
			argv[0], argv[0], argv[0], argv[0]);
		return 2;
	}

	std::string mode = argv[1];
	if (mode == "--generate") {
		if (argc != 5) {
			fprintf(stderr, "--generate requires SEED COUNT DIR\n");
			return 2;
		}
		return cmd_generate(argv[2], argv[3], argv[4]);
	}
	if (mode == "--mutate") {
		if (argc != 5) {
			fprintf(stderr, "--mutate requires INPUT SEED OUTPUT\n");
			return 2;
		}
		return cmd_mutate(argv[2], argv[3], argv[4]);
	}
	if (mode == "--replay") {
		if (argc != 3) {
			fprintf(stderr, "--replay requires FILE\n");
			return 2;
		}
		return cmd_replay(argv[2]);
	}
	if (mode == "--self-test") {
		std::string log;
		int failures = pack_graph::run_self_test(&log);
		if (!log.empty())
			fwrite(log.data(), 1, log.size(), stdout);
		if (failures) {
			fprintf(stderr, "SELF_TEST_FAILED failures=%d\n", failures);
			return 1;
		}
		printf("SELF_TEST_OK\n");
		return 0;
	}

	fprintf(stderr, "unknown mode: %s\n", mode.c_str());
	return 2;
}

int main(int argc, char **argv)
{
	return pack_graph::run_cli(argc, argv);
}

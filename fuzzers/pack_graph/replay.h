/*
 * Replay harness for PDG1 graphs.
 *
 * A legal description is interpreted by the independent interpreter in
 * graph.cc, turned into a packfile by pack.cc, and delivered to a fresh
 * libgit2 indexer in three independent ways: as one whole buffer, according
 * to the FEED plan (where 0 means a pause with no git_indexer_append call,
 * followed by a final drain), and byte-by-byte.  Each delivery run uses its
 * own directory and its own freshly created indexer/ODB.  Expected object
 * contents and ids always come from the interpreter, never from
 * git_delta_apply or from reading the pack back.
 *
 * A graph that declares ZERO_OPCODE faults is expected to be rejected by
 * production code in all three delivery modes; immediately afterwards a legal
 * twin (same graph without the faults) is replayed in the same process with
 * recreated production objects and cleaned-up temporary resources.
 */
#ifndef INCLUDE_pack_graph_replay_h__
#define INCLUDE_pack_graph_replay_h__

#include "graph.h"

#include <cstdint>
#include <string>
#include <vector>

namespace pack_graph {

enum class Mode {
	Whole,     /* one git_indexer_append with the whole pack */
	Planned,   /* FEED plan chunks (0 pauses), then final drain */
	Bytewise,  /* one git_indexer_append per byte */
};

const char *mode_name(Mode mode);

struct ModeReport {
	Mode mode = Mode::Whole;
	int feed_step = -1;      /* step during which a failure surfaced, -1 if none */
	std::string stage;       /* append | commit | reopen | read | compare | ... */
	bool rejected = false;   /* indexer rejected the pack */
	bool consistent = false; /* result matched the interpreter */
	int objects = 0;
	int deltas = 0;
	std::string message;
};

struct ReplayReport {
	enum class Outcome {
		IgnoredFormat,        /* malformed description: ignore, not a failure */
		DescriptionRejected,  /* semantically illegal: rejected before production */
		Consistent,           /* legal pack reproduced identically in all modes */
		ExpectedReject,       /* zero-opcode fault rejected in all modes, twin legal */
		Diverged,             /* genuine harness/production disagreement */
	} outcome = Outcome::Diverged;

	/* First divergence diagnostics. */
	int failing_node = 0;
	uint64_t failing_offset = 0;
	int failing_feed_step = -1;
	std::string stage;
	std::string message;

	/* Totals for the success line. */
	int objects = 0;
	int deltas = 0;
	int replays = 0;
	int expected_reject_modes = 0;

	std::vector<ModeReport> modes;
	std::string description_sha1;
	std::string normalized; /* stable one-line result, used for replay equality */

	ReplayReport() = default;
	ReplayReport(const ReplayReport &) = default;
	ReplayReport &operator=(const ReplayReport &) = default;
};

struct ReplayOptions {
	/* Where temporary working directories may be created.  Empty falls back
	 * to $TMPDIR, then the current directory. */
	std::string work_root;
	/* Directory for failure artifacts.  Empty uses $PACK_GRAPH_FAIL_DIR or
	 * "./.pack_graph_failures". */
	std::string fail_dir;
	/* Maximum description size accepted (mutator MaxSize semantics). */
	size_t max_description = 1024 * 1024;
};

/*
 * Replay one PDG1 text.  Never throws.  On Diverged the report carries the
 * first failing node, physical offset, feed step and stage, and a full
 * description artifact is written (best effort) together with the mutation
 * seed when one was supplied.
 */
ReplayReport replay_text(const std::string &text, const ReplayOptions &options,
		uint64_t mutation_seed = 0);

/* Same entry point for an already parsed graph, with faults honoured. */
ReplayReport replay_graph(const Graph &graph, const ReplayOptions &options,
		uint64_t mutation_seed = 0);

/* The stable, process-independent description of a result. */
std::string normalize_report(const ReplayReport &report);

/* Run the built-in self-test suite from task_tests; returns the number of
 * failures.  `log`, if non-null, receives per-test detail. */
int run_self_test(std::string *log);

/*
 * Command-line entry point for `pack_graph_replay`:
 *   --generate SEED COUNT DIR
 *   --mutate INPUT SEED OUTPUT
 *   --replay FILE
 *   --self-test
 * Returns 0 on success, non-zero on operation failure or divergence.
 */
int run_cli(int argc, char **argv);

} /* namespace pack_graph */

#endif

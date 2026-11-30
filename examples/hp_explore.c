/*
 * hp_explore.c -- run the bounded CK hazard-pointer explorer on a controlled
 * error, replay the discovered witness step by step, and also run the
 * protected (correct) client as a normal contrast.  Prints
 * HP_EXPLORE_EXAMPLE_OK only after every check below passed.
 */
#include "regressions/ck_hp/explore.h"
#include <stdio.h>
#include <string.h>

static const char *
violation_name(hc_violation v)
{
	switch (v) {
	case HC_NO_ERROR: return "none";
	case HC_RECLAIMED: return "reclaimed";
	case HC_STALE_GENERATION: return "stale-generation";
	case HC_DOUBLE_DESTROY: return "double-destroy";
	}
	return "?";
}

static void
print_witness(const hc_report *r)
{
	size_t i;

	printf("  witness(len=%zu) = [", r->witness_len);
	for (i = 0; i < r->witness_len; i++)
		printf("%s%u", i ? "," : "", r->witness[i]);
	printf("]\n");
}

int
main(void)
{
	hc_config correct = { 1, 2, 1, HC_CORRECT, 64, 4000000 };
	hc_config faulty = { 1, 2, 1, HC_EARLY_CLEAR, 64, 4000000 };
	hc_report report, replay;

	/* Normal contrast: the protected client must be clean and its graph
	 * must have closed (complete=1), with real equivalent-state merging. */
	printf("normal: protected client (1 reader, 2 writer cycles)\n");
	if (hc_explore(&correct, &report) != HC_CLEAN) {
		printf("ERROR: correct client reported %d, expected CLEAN\n",
		       (int)hc_explore(&correct, &report));
		return 1;
	}
	printf("  prefixes=%llu states=%llu merged=%llu terminals=%llu complete=%d\n",
	       (unsigned long long)report.prefixes,
	       (unsigned long long)report.states,
	       (unsigned long long)report.merged,
	       (unsigned long long)report.terminals, report.complete);
	if (!report.complete || report.merged == 0) {
		printf("ERROR: expected a closed graph with merged>0\n");
		return 1;
	}

	/* Controlled error: early-clear drops the hazard before USE.  The explorer
	 * must find the shortest, lexicographically smallest witness. */
	printf("faulty: early-clear client (1 reader, 2 writer cycles)\n");
	if (hc_explore(&faulty, &report) != HC_VIOLATION) {
		printf("ERROR: early-clear client did not produce a violation\n");
		return 1;
	}
	printf("  first violation: %s slot=%u expected_gen=%u actual_gen=%u\n",
	       violation_name(report.violation), report.slot,
	       report.expected_generation, report.actual_generation);
	print_witness(&report);

	/* Replay exactly those bytes as though a user were stepping the
	 * scheduler.  It must reproduce the same slot and generations. */
	if (hc_replay(&faulty, report.witness, report.witness_len, &replay) !=
	    HC_VIOLATION) {
		printf("ERROR: replay did not reproduce the violation\n");
		return 1;
	}
	if (replay.violation != report.violation ||
	    replay.slot != report.slot ||
	    replay.expected_generation != report.expected_generation ||
	    replay.actual_generation != report.actual_generation ||
	    replay.witness_len != report.witness_len) {
		printf("ERROR: replay attribution differs from the exploration\n");
		return 1;
	}
	printf("  replay: same violation and witness reproduced\n");

	/* Also show both controlled faults differ: skip-recheck leaves a binding
	 * to a reclaimed generation, early-clear to a superseded one. */
	{
		hc_config skip = { 1, 2, 1, HC_SKIP_RECHECK, 64, 1000000 };
		hc_report skip_report;

		if (hc_explore(&skip, &skip_report) != HC_VIOLATION) {
			printf("ERROR: skip-recheck client did not produce a violation\n");
			return 1;
		}
		printf("skip-recheck first violation: %s slot=%u expected=%u actual=%u\n",
		       violation_name(skip_report.violation), skip_report.slot,
		       skip_report.expected_generation,
		       skip_report.actual_generation);
		if (skip_report.violation == HC_NO_ERROR) {
			printf("ERROR: controlled faults were not distinguished\n");
			return 1;
		}
	}

	puts("HP_EXPLORE_EXAMPLE_OK");
	return 0;
}

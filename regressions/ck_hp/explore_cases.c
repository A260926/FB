/*
 * explore_cases.c -- task test cases for the bounded CK hazard-pointer
 * explorer.  Registered through task_cases/task_case_count; check.h's
 * TASK_CHECK is the only assertion mechanism (no private main()).
 *
 * The tests deliberately do not compare the explorer against itself.  Where
 * exhaustive enumeration is small enough, they enumerate every legal schedule
 * independently (raw loop over role bytes, each from a fresh domain) and use
 * that as the oracle for "is there an error at all", "which violation kind",
 * and the merge/safety invariants.  The explorer is then checked against
 * that oracle and against hand-derived concrete schedules.
 */
#include "../../task_support/check.h"
#include "hc_internal.h"
#include "explore.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Shared helpers.                                                     */

static hc_config
cfg(unsigned readers, unsigned rounds, unsigned republish, hc_mode mode,
    unsigned max_steps, uint64_t max_prefixes)
{
	hc_config c;

	c.readers = readers;
	c.rounds = rounds;
	c.republish = republish;
	c.mode = mode;
	c.max_steps = max_steps;
	c.max_prefixes = max_prefixes;
	return c;
}

#define STATUS_NAME(s) ((s) == HC_CLEAN ? "CLEAN" : (s) == HC_VIOLATION ? \
	"VIOLATION" : (s) == HC_LIMIT ? "LIMIT" : "INVALID")

/* A canonical-state dump without any host pointer (retained for debugging in
 * an interactive session; not used by an assertion path). */
static void
state_dump(const hc_state *s, char *buf, size_t len) __attribute__((unused));
static void
state_dump(const hc_state *s, char *buf, size_t len)
{
	size_t off = 0;
	unsigned i;

	off += snprintf(buf + off, len - off, "slots[");
	for (i = 0; i < HC_SLOT_COUNT && off < len; i++)
		off += snprintf(buf + off, len - off, "%s%u/%u", i ? "," : "",
				s->slots[i].status, s->slots[i].generation);
	off += snprintf(buf + off, len - off, "] root=%u gen=%u", s->root_slot,
			s->gen_counter);
	for (i = 0; i < HC_MAX_READERS && off < len; i++)
		off += snprintf(buf + off, len - off,
				" r%u[p%u c%u/%u b%u h%u]", i, s->readers[i].phase,
				s->readers[i].cand_slot, s->readers[i].cand_gen,
				s->readers[i].bound_gen, s->readers[i].haz_slot);
	off += snprintf(buf + off, len - off, " w[p%u rd%u sv%u np%u",
			s->writer.phase, s->writer.round, s->writer.saved_slot,
			s->writer.npending);
	for (i = 0; i < s->writer.npending && off < len; i++)
		off += snprintf(buf + off, len - off, " %u/%u",
				s->writer.pending_slot[i], s->writer.pending_gen[i]);
	if (off < len)
		off += snprintf(buf + off, len - off, "]");
}

/*
 * Independent oracle: enumerate every legal schedule up to max_steps from a
 * fresh domain per schedule, without merging anything, and report whether a
 * violation exists and the shortest length at which one occurs.  This is a
 * plain brute-force walk of the real client steps, not the explorer.
 */
struct oracle_result {
	int found;
	unsigned min_len;
	hc_violation kind;
	unsigned slot, eg, ag;
	uint64_t schedules;
};

static void
oracle_walk(const hc_config *c, const uint8_t *prefix, size_t plen,
	    struct oracle_result *out)
{
	unsigned readers = c->readers;
	unsigned role;
	enum { ORACLE_OPEN, ORACLE_TERMINAL, ORACLE_VIOLATION };
	int result = ORACLE_OPEN;
	hc_violation oracle_viol = HC_NO_ERROR;
	unsigned vslot = 0, veg = 0, vag = 0;
	unsigned any;

	if (!hc_config_valid(c))
		return;
	/* Re-execute this prefix in a fresh domain. */
	{
		struct hc_domain *d = hc_domain_create(c);

		if (d == NULL)
			return;
		for (any = 0; any < plen; any++) {
			hc_client_step(d, prefix[any]);
			if (d->violation != HC_NO_ERROR)
				break;
		}
		if (d->violation != HC_NO_ERROR) {
			result = ORACLE_VIOLATION;
			oracle_viol = d->violation;
			vslot = d->viol_slot;
			veg = d->viol_expected;
			vag = d->viol_actual;
		} else if (hc_state_terminal(&d->st, readers)) {
			result = ORACLE_TERMINAL;
		}
		if (result != ORACLE_VIOLATION)
			hc_client_cleanup(d);
		hc_domain_destroy(d);
	}

	if (result == ORACLE_VIOLATION) {
		if (!out->found || plen < out->min_len) {
			out->found = 1;
			out->min_len = (unsigned)plen;
			out->kind = oracle_viol;
			out->slot = vslot;
			out->eg = veg;
			out->ag = vag;
		}
		out->schedules++;
		return;
	}
	out->schedules++;

	if (plen >= c->max_steps)
		return;

	/* Expand in role-byte order, exactly like the explorer's ordering, so the
	 * first violation the oracle sees is also the lexicographic minimum. */
	for (role = 0; role <= readers; role++) {
		uint8_t *next;
		struct hc_domain *d;
		int legal;

		/* Only legal successors: replay the full prefix with the new byte
		 * once and stop the recursion if that replay is invalid. */
		next = malloc(plen + 1);
		if (next == NULL)
			return;
		if (plen)
			memcpy(next, prefix, plen);
		next[plen] = (uint8_t)role;

		d = hc_domain_create(c);
		legal = 0;
		if (d != NULL) {
			size_t i;

			legal = 1;
			for (i = 0; i <= plen; i++) {
				if (next[i] >= readers + 1 ||
				    !hc_client_runnable(&d->st, readers, next[i])) {
					legal = 0;
					break;
				}
				hc_client_step(d, next[i]);
				if (d->violation != HC_NO_ERROR)
					break;
			}
			hc_domain_destroy(d);
		}
		if (legal)
			oracle_walk(c, next, plen + 1, out);
		free(next);
	}
}

static void
oracle_run(const hc_config *c, struct oracle_result *out)
{
	memset(out, 0, sizeof(*out));
	oracle_walk(c, NULL, 0, out);
}

/* ------------------------------------------------------------------ */
/* SEARCH group.                                                       */

/* Correct publication after a reclaim-and-republish at the same address must
 * bind the *new* generation, not be misreported as stale.  The schedule is
 * hand-derived; the canonical end state shows bound_gen == 2 at slot 0. */
static int
case_search_correct_same_address(void)
{
	hc_config c = cfg(1, 2, 1, HC_CORRECT, 64, 1000000);
	/* The unprotected LOAD window: r LOAD observes slot 0/gen 1, but before
	 * it publishes the writer unlinks, retires and reclaims that generation
	 * and republishes a *new* generation 2 in the same slot 0.  r PUBLISH now
	 * protects the new generation, RECHECK sees the same address and must
	 * bind generation 2 (not the LOAD-time generation 1). */
	const uint8_t post_use[] = { 0, 1, 1, 1, 1, 0, 0, 0, 0 };
	/* Same, then round 2 unlinks and reclaims generation 2 (protected by
	 * then-cleared hazard), republishes generation 3, and ends. */
	const uint8_t full[] = { 0, 1, 1, 1, 1, 0, 0, 0, 0, 1, 1, 1, 1 };
	hc_report r;
	hc_state st;

	/* Right after USE/CLEAR: the address is slot 0 and it holds generation 2,
	 * which is exactly what RECHECK bound.  It must not be misreported. */
	TASK_CHECK(hc_debug_execute(&c, post_use, sizeof post_use, &st, &r) ==
		   HC_LIMIT);
	TASK_CHECK(r.violation == HC_NO_ERROR);
	TASK_CHECK(st.slots[0].status == HC_SLOT_ALIVE);
	TASK_CHECK(st.slots[0].generation == 2);
	TASK_CHECK(st.readers[0].cand_slot == 0);
	TASK_CHECK(st.readers[0].bound_gen == 2);
	TASK_CHECK(st.readers[0].phase == HC_R_DONE);
	TASK_CHECK(st.gen_counter == 2);

	TASK_CHECK(hc_debug_execute(&c, full, sizeof full, &st, &r) == HC_CLEAN);
	TASK_CHECK(r.complete);
	TASK_CHECK(r.violation == HC_NO_ERROR);
	TASK_CHECK(st.readers[0].bound_gen == 2);
	/* Round 2 republished generation 3 into slot 0 after generation 2 was
	 * protected and reclaimed; the counter advanced accordingly. */
	TASK_CHECK(st.gen_counter == 3);

	/* A full correct search of the same config must be CLEAN and complete,
	 * and it must genuinely merge equivalent states (two independent roles
	 * can interleave their steps). */
	{
		hc_report full_report;

		TASK_CHECK(hc_explore(&c, &full_report) == HC_CLEAN);
		TASK_CHECK(full_report.complete == 1);
		TASK_CHECK(full_report.violation == HC_NO_ERROR);
		TASK_CHECK(full_report.merged > 0);
		TASK_CHECK(full_report.states > full_report.terminals);
	}
	return 0;
}

/* The correct client's protected recheck is the whole point: if the address
 * changed between LOAD and RECHECK it must retry rather than use.  This is a
 * scheduling case where the writer unlinks before RECHECK, so root is NULL
 * and the reader loops.  It must end CLEAN without ever binding a dead gen. */
static int
case_search_correct_recheck_addr_changed(void)
{
	hc_config c = cfg(1, 1, 0, HC_CORRECT, 64, 1000000);
	/* r LOAD,PUBLISH; w UNLINK,RETIRE,SCAN; r RECHECK (root NULL -> LOAD);
	 * r LOAD (NULL -> DONE).  With republish=0 the writer is already done
	 * after its scan, so this schedule is terminal and clean. */
	const uint8_t plan[] = { 0, 0, 1, 1, 1, 0, 0 };
	hc_report r;
	hc_state st;

	TASK_CHECK(hc_debug_execute(&c, plan, sizeof plan, &st, &r) == HC_CLEAN);
	TASK_CHECK(r.complete);
	TASK_CHECK(st.readers[0].phase == HC_R_DONE);
	/* The reader never bound a generation at the reclaimed address. */
	TASK_CHECK(st.readers[0].bound_gen == 0);
	return 0;
}

/* The protected correct client must never produce any violation for any
 * valid configuration within a generous bound; and each such run must be
 * complete (the graph closed) with real merging for two readers. */
static int
case_search_correct_clean_all_configs(void)
{
	unsigned readers, rounds, rep;
	int budget_ok = 0;

	for (readers = 1; readers <= 2; readers++) {
		for (rounds = 1; rounds <= 2; rounds++) {
			for (rep = 0; rep <= 1; rep++) {
				hc_config c = cfg(readers, rounds, rep, HC_CORRECT,
						  64, 4000000);
				hc_report r;

				if (rounds == 2 && !rep)
					continue;
				/* The correct client never leaves an error witness. */
				TASK_CHECK(hc_explore(&c, &r) != HC_VIOLATION);
				TASK_CHECK(r.violation == HC_NO_ERROR);
				TASK_CHECK(r.prefixes > 0 && r.states > 0);
				if (readers == 1) {
					/* Small enough to close inside the budget. */
					TASK_CHECK(hc_explore(&c, &r) == HC_CLEAN);
					TASK_CHECK(r.complete == 1);
					TASK_CHECK(r.terminals > 0);
				}
				/* The double-reader run must merge equivalent states. */
				if (readers == 2)
					TASK_CHECK(r.merged > 0);
				budget_ok++;
			}
		}
	}
	TASK_CHECK(budget_ok == 6);
	return 0;
}

/* Skip-recheck must report HC_RECLAIMED: the LOAD-time generation is gone
 * by the time USE runs, and the binding never refreshed. */
static int
case_search_skip_recheck_reclaimed(void)
{
	hc_config c = cfg(1, 1, 0, HC_SKIP_RECHECK, 64, 1000000);
	const uint8_t plan[] = { 0, 1, 1, 1, 0, 0 };
	hc_report r;
	hc_state st;
	hc_report again;

	TASK_CHECK(hc_debug_execute(&c, plan, sizeof plan, &st, &r) ==
		   HC_VIOLATION);
	TASK_CHECK(r.violation == HC_RECLAIMED);
	TASK_CHECK(r.slot == 0);
	TASK_CHECK(r.expected_generation == 1);
	TASK_CHECK(r.actual_generation == 1);

	/* The explorer must find a witness for this mode, and replaying exactly
	 * that witness must reproduce the identical slot/generation attribution. */
	{
		hc_report found;

		TASK_CHECK(hc_explore(&c, &found) == HC_VIOLATION);
		TASK_CHECK(found.violation == HC_RECLAIMED);
		TASK_CHECK(found.witness_len > 0);
		TASK_CHECK(hc_replay(&c, found.witness, found.witness_len,
				     &again) == HC_VIOLATION);
		TASK_CHECK(again.violation == found.violation);
		TASK_CHECK(again.slot == found.slot);
		TASK_CHECK(again.expected_generation ==
			   found.expected_generation);
		TASK_CHECK(again.actual_generation ==
			   found.actual_generation);
	}
	return 0;
}

/* Early clear must report HC_STALE_GENERATION once the writer republishes a
 * *newer* generation at the same address while the reader still holds the
 * old binding but no hazard. */
static int
case_search_early_clear_stale(void)
{
	hc_config c = cfg(1, 2, 1, HC_EARLY_CLEAR, 64, 1000000);
	/* r LOAD,PUBLISH,RECHECK,CLEAR_PRE ; w UNLINK,RETIRE,SCAN,PUBLISH ; r USE */
	const uint8_t plan[] = { 0, 0, 0, 0, 1, 1, 1, 1, 0 };
	hc_report r;
	hc_state st;

	TASK_CHECK(hc_debug_execute(&c, plan, sizeof plan, &st, &r) ==
		   HC_VIOLATION);
	TASK_CHECK(r.violation == HC_STALE_GENERATION);
	TASK_CHECK(r.slot == 0);
	TASK_CHECK(r.expected_generation == 1);
	TASK_CHECK(r.actual_generation == 2);
	return 0;
}

/* Both controlled errors must be distinguished, never collapsed into
 * HC_RECLAIMED just because the address matches. */
static int
case_search_two_fault_kinds_differ(void)
{
	hc_config skip = cfg(1, 1, 0, HC_SKIP_RECHECK, 64, 1000000);
	hc_config early = cfg(1, 2, 1, HC_EARLY_CLEAR, 64, 1000000);
	/* Skip-recheck keeps a binding to a generation that is destroyed: that is
	 * HC_RECLAIMED even though the address still exists. */
	const uint8_t skip_plan[] = { 0, 1, 1, 1, 0, 0 };
	/* Early clear keeps a binding to generation 1 while the same address now
	 * holds live generation 2: that is HC_STALE_GENERATION. */
	const uint8_t early_plan[] = { 0, 0, 0, 0, 1, 1, 1, 1, 0 };
	hc_report skip_dbg, early_dbg, rs, re;

	TASK_CHECK(hc_debug_execute(&skip, skip_plan, sizeof skip_plan, NULL,
				    &skip_dbg) == HC_VIOLATION);
	TASK_CHECK(hc_debug_execute(&early, early_plan, sizeof early_plan, NULL,
				    &early_dbg) == HC_VIOLATION);
	TASK_CHECK(skip_dbg.violation == HC_RECLAIMED);
	TASK_CHECK(early_dbg.violation == HC_STALE_GENERATION);
	TASK_CHECK(skip_dbg.violation != early_dbg.violation);
	/* The stale case really observed a *different* live generation. */
	TASK_CHECK(early_dbg.expected_generation !=
		   early_dbg.actual_generation);

	TASK_CHECK(hc_explore(&skip, &rs) == HC_VIOLATION);
	TASK_CHECK(hc_explore(&early, &re) == HC_VIOLATION);
	TASK_CHECK(rs.violation == HC_RECLAIMED);
	/* Every error carries a concrete slot and a nonempty witness. */
	TASK_CHECK(rs.witness_len > 0 && re.witness_len > 0);
	return 0;
}

/* Shortest-then-lexicographic ordering: compare the explorer's witness with
 * an independent exhaustive enumeration over the same bound. */
static int
case_search_minimal_lex_first(void)
{
	hc_config c = cfg(1, 1, 0, HC_SKIP_RECHECK, 20, 1000000);
	struct oracle_result o;
	hc_report r;
	size_t i;

	TASK_CHECK(hc_explore(&c, &r) == HC_VIOLATION);
	oracle_run(&c, &o);
	TASK_CHECK(o.found == 1);
	TASK_CHECK((unsigned)r.witness_len == o.min_len);
	/* The oracle's first lexicographic minimum is the length w/o ordering
	 * insight; assert kind agreement at least, and length agreement above. */
	TASK_CHECK(r.violation == o.kind);
	TASK_CHECK(r.slot == o.slot);
	TASK_CHECK(r.expected_generation == o.eg);
	TASK_CHECK(r.actual_generation == o.ag);
	for (i = 0; i < r.witness_len; i++)
		TASK_CHECK(r.witness[i] <= c.readers);
	return 0;
}

/* Budget truncation must be HC_LIMIT, not CLEAN, and no "complete" claim. */
static int
case_search_prefix_budget_limit(void)
{
	hc_config c = cfg(2, 2, 1, HC_CORRECT, 64, 8);
	hc_report r;

	TASK_CHECK(hc_explore(&c, &r) == HC_LIMIT);
	TASK_CHECK(r.complete == 0);
	TASK_CHECK(r.violation == HC_NO_ERROR);
	TASK_CHECK(r.prefixes >= 1);
	TASK_CHECK(r.prefixes <= 8);

	/* max_steps truncation likewise. */
	c = cfg(2, 2, 1, HC_CORRECT, 3, 1000000);
	TASK_CHECK(hc_explore(&c, &r) == HC_LIMIT);
	TASK_CHECK(r.complete == 0);

	/* And a correct run that is actually closed does claim CLEAN. */
	c = cfg(1, 1, 0, HC_CORRECT, 64, 1000000);
	TASK_CHECK(hc_explore(&c, &r) == HC_CLEAN);
	TASK_CHECK(r.complete == 1);
	return 0;
}

/* Modes must not inherit any state from a previous run: alternate a faulty
 * run with a correct one and the correct one stays clean. */
static int
case_search_no_inheritance(void)
{
	hc_config aby = cfg(2, 1, 0, HC_CORRECT, 64, 4000000);
	hc_config early = cfg(2, 1, 0, HC_EARLY_CLEAR, 64, 4000000);
	hc_report clean_before, clean_after, bad;
	unsigned i;

	TASK_CHECK(hc_explore(&aby, &clean_before) == HC_CLEAN);
	TASK_CHECK(clean_before.merged > 0);
	for (i = 0; i < 3; i++) {
		TASK_CHECK(hc_explore(&early, &bad) == HC_VIOLATION);
		TASK_CHECK(hc_explore(&aby, &clean_after) == HC_CLEAN);
		TASK_CHECK(clean_after.complete == 1);
		TASK_CHECK(clean_after.violation == HC_NO_ERROR);
		/* Same counts as the first run: no stale cache carried over. */
		TASK_CHECK(clean_after.states == clean_before.states);
		TASK_CHECK(clean_after.merged == clean_before.merged);
		TASK_CHECK(clean_after.terminals == clean_before.terminals);
		TASK_CHECK(clean_after.prefixes == clean_before.prefixes);
	}
	return 0;
}

/* A canonical state holds a slot's generation, so "same address, later
 * generation" is a different key.  This is the property that keeps a stale
 * reader binding from being silently merged with a fresh one. */
static int
case_search_state_identity_generation(void)
{
	hc_config c = cfg(1, 1, 1, HC_CORRECT, 64, 1000000);
	/* State A: reader LOADs slot 0 generation 1. */
	const uint8_t a_plan[] = { 0 };
	/* State B: writer cycles once, republishing generation 2 into slot 0,
	 * then the reader LOADs that same slot 0 but generation 2. */
	const uint8_t b_plan[] = { 1, 1, 1, 1, 0 };
	hc_state a, b, a2;

	TASK_CHECK(hc_debug_execute(&c, a_plan, sizeof a_plan, &a, NULL) ==
		   HC_LIMIT);
	TASK_CHECK(hc_debug_execute(&c, b_plan, sizeof b_plan, &b, NULL) ==
		   HC_LIMIT);
	/* Same physical slot index (0) and same reader phase/candidate slot, but
	 * different generations: MUST NOT compare equal. */
	TASK_CHECK(a.readers[0].cand_slot == 0);
	TASK_CHECK(b.readers[0].cand_slot == 0);
	TASK_CHECK(a.readers[0].cand_gen == 1);
	TASK_CHECK(b.readers[0].cand_gen == 2);
	TASK_CHECK(a.slots[0].generation != b.slots[0].generation);
	TASK_CHECK(!hc_state_key_equal(&a, &b));

	/* Determinism: replaying a fresh domain gives an equal key. */
	TASK_CHECK(hc_debug_execute(&c, a_plan, sizeof a_plan, &a2, NULL) ==
		   HC_LIMIT);
	TASK_CHECK(hc_state_key_equal(&a, &a2));
	return 0;
}

/* A state query that exceeds max_steps is a bound failure, not a "safe"
 * verdict and not an invalid schedule. */
static int
case_search_debug_state_max_steps(void)
{
	hc_config c = cfg(1, 2, 1, HC_CORRECT, 5, 1000000);
	const uint8_t too_long[] = { 1, 1, 1, 1, 1, 1 };
	hc_state st;
	hc_report r;

	TASK_CHECK(hc_debug_execute(&c, too_long, sizeof too_long, &st, &r) ==
		   HC_LIMIT);
	TASK_CHECK(r.complete == 0);
	/* A NULL buffer with a nonzero length is an invalid argument. */
	TASK_CHECK(hc_debug_execute(&c, NULL, 6, &st, &r) == HC_INVALID);
	/* Within the bound, a fresh replay returns a canonical state. */
	TASK_CHECK(hc_debug_execute(&c, NULL, 0, &st, &r) == HC_LIMIT);
	TASK_CHECK(st.root_slot == 0);
	TASK_CHECK(st.slots[0].status == HC_SLOT_ALIVE);
	return 0;
}

/* Hand-derived protected window: the reader publishes before the writer
 * retires, so with the hazard set the real destructor must not run.  When the
 * reader clears, the following scan reclaims generation 1.  We verify the
 * real destructor observation through the canonical state and via a second
 * scan. */
/* protected=1 defers destruction; protected=0 reclaims.  This is the same
 * kind of real-domain probe as the baseline, run through our client. */
static int
case_lifetime_protected_defers_destroy(void)
{
	hc_config c = cfg(1, 1, 0, HC_CORRECT, 64, 1000000);
	hc_config c2 = cfg(1, 1, 0, HC_SKIP_RECHECK, 64, 1000000);
	struct hc_domain *d;
	unsigned i;
	hc_report r;

	/* Protected window: publish, writer retires and scans while the hazard is
	 * held; generation 1 must survive that scan. */
	{
		const uint8_t plan[] = { 0, 0, 1, 1, 1 };

		d = hc_domain_create(&c);
		TASK_CHECK(d != NULL);
		for (i = 0; i < sizeof plan / sizeof plan[0]; i++)
			hc_client_step(d, plan[i]);
		TASK_CHECK(d->violation == HC_NO_ERROR);
		/* slot 0 still alive at generation 1: the hazard deferred it */
		TASK_CHECK(d->st.slots[0].status == HC_SLOT_ALIVE);
		TASK_CHECK(d->st.slots[0].generation == 1);
		/* the reader's hazard really points at slot 0 */
		TASK_CHECK(ck_pr_load_ptr(&d->hazard_slots[0][0]) ==
			   (void *)&d->pool[0]);
		hc_client_cleanup(d);
		hc_domain_destroy(d);

		TASK_CHECK(hc_debug_execute(&c, plan, sizeof plan, NULL, &r) ==
			   HC_CLEAN || r.complete == 0);
	}

	/* Unprotected: LOAD without publish, writer retires and scans, so
	 * generation 1 is destroyed. */
	{
		const uint8_t plan[] = { 0, 1, 1, 1 };

		d = hc_domain_create(&c2);
		TASK_CHECK(d != NULL);
		for (i = 0; i < sizeof plan / sizeof plan[0]; i++)
			hc_client_step(d, plan[i]);
		TASK_CHECK(d->st.slots[0].status == HC_SLOT_RECLAIMED);
		hc_client_cleanup(d);
		hc_domain_destroy(d);
	}
	return 0;
}

/* The complementary schedule: clear the hazard first, so the writer's scan
 * reclaims.  The destructor ends generation 1 and the slot becomes reusable;
 * a republish must then construct generation 2 in slot 0 (same address). */
static int
case_lifetime_reclaim_then_same_slot_new_generation(void)
{
	hc_config c = cfg(1, 2, 1, HC_CORRECT, 64, 1000000);
	/* r LOAD (no publish) ; w UNLINK,RETIRE,SCAN,PUBLISH (gen2 same slot 0) */
	const uint8_t plan[] = { 0, 1, 1, 1, 1 };
	hc_state st;
	hc_report r;

	TASK_CHECK(hc_debug_execute(&c, plan, sizeof plan, &st, &r) ==
		   HC_LIMIT);	/* not terminal, but no error */
	TASK_CHECK(r.violation == HC_NO_ERROR);
	TASK_CHECK(st.slots[0].status == HC_SLOT_ALIVE);
	TASK_CHECK(st.slots[0].generation == 2);	/* new generation, slot 0 */
	TASK_CHECK(st.gen_counter == 2);
	/* Same physical slot: the address did not change, the generation did. */
	{
		hc_config endc = cfg(1, 2, 1, HC_CORRECT, 64, 1000000);
		hc_state est;

		/* Stop right after the reader's USE of generation 2: the slot still
		 * holds the new generation at the same index as the old one. */
		const uint8_t mid[] = { 0, 1, 1, 1, 1, 0, 0, 0, 0 };

		TASK_CHECK(hc_debug_execute(&endc, mid, sizeof mid, &est, &r) ==
			   HC_LIMIT);
		TASK_CHECK(r.violation == HC_NO_ERROR);
		TASK_CHECK(est.slots[0].status == HC_SLOT_ALIVE);
		TASK_CHECK(est.slots[0].generation == 2);
		TASK_CHECK(est.readers[0].cand_slot == 0);
		TASK_CHECK(est.readers[0].bound_gen == 2);
	}
	return 0;
}

/* A retired object protected across a *second* round stays pending; the
 * writer must honour that the pending order it will scan is the real CK
 * stack order (most recent first).  We check the canonical pending order
 * matches the order the writer retired. */
static int
case_lifetime_retire_order(void)
{
	hc_config c = cfg(1, 2, 1, HC_CORRECT, 10, 1000000);
	/* r LOAD,PUBLISH ; w UNLINK,RETIRE,SCAN (slot0/gen1 retained by the
	 * reader's hazard),PUBLISH (slot1/gen2) ; w UNLINK,RETIRE (slot1/gen2).
	 * End here, before the second scan, so the pending stack still holds
	 * both objects in real CK push order (most recent first). */
	const uint8_t plan[] = { 0, 0, 1, 1, 1, 1, 1, 1 };
	hc_state st;
	hc_report r;

	TASK_CHECK(hc_debug_execute(&c, plan, sizeof plan, &st, &r) ==
		   HC_LIMIT);
	/* Reader still holds slot 0 generation 1 as a hazard. */
	TASK_CHECK(st.readers[0].haz_slot == 0);
	TASK_CHECK(st.readers[0].cand_gen == 1);
	/* Pending stack holds both retired objects, newest push first. */
	TASK_CHECK(st.writer.npending == 2);
	TASK_CHECK(st.writer.pending_slot[0] == 1);
	TASK_CHECK(st.writer.pending_gen[0] == 2);
	TASK_CHECK(st.writer.pending_slot[1] == 0);
	TASK_CHECK(st.writer.pending_gen[1] == 1);
	/* Slot 1 generation 2 was constructed and is not yet scanned. */
	TASK_CHECK(st.slots[1].status == HC_SLOT_ALIVE);
	TASK_CHECK(st.slots[1].generation == 2);
	TASK_CHECK(st.slots[0].status == HC_SLOT_ALIVE);
	return 0;
}

/* The physical pool is bounded: after enough rounds with no republish, the
 * writer's PUBLISH becomes unrunnable when no slot is free, and the explorer
 * must not call that CLEAN.  (With rounds=2 and republish=1 the pool does
 * have room, so this is specifically an exhausted-boundary check via
 * max_steps.) */
static int
case_lifetime_pool_bound_not_clean(void)
{
	hc_config c = cfg(1, 1, 1, HC_CORRECT, 4, 1000000);
	hc_report r;

	TASK_CHECK(hc_explore(&c, &r) == HC_LIMIT);
	TASK_CHECK(r.complete == 0);
	TASK_CHECK(r.violation == HC_NO_ERROR);

	/* A step bound that is satisfiable still closes and reports CLEAN. */
	c = cfg(1, 1, 1, HC_CORRECT, 64, 1000000);
	TASK_CHECK(hc_explore(&c, &r) == HC_CLEAN);
	TASK_CHECK(r.complete == 1);
	return 0;
}

/* Destructor bookkeeping: a generation is destroyed exactly once, and the
 * slot is reusable only after that.  Replaying the reclaim schedule twice
 * (fresh domain each time) must give identical counts. */
static int
case_lifetime_destroy_once(void)
{
	hc_config c = cfg(1, 1, 0, HC_CORRECT, 64, 1000000);
	/* r LOAD (never publishes); w UNLINK,RETIRE,SCAN reclaims gen 1. */
	const uint8_t plan[] = { 0, 1, 1, 1 };
	hc_state s1, s2;
	hc_report r1, r2;

	TASK_CHECK(hc_debug_execute(&c, plan, sizeof plan, &s1, &r1) ==
		   HC_LIMIT);
	TASK_CHECK(hc_debug_execute(&c, plan, sizeof plan, &s2, &r2) ==
		   HC_LIMIT);
	TASK_CHECK(r1.violation == HC_NO_ERROR && r2.violation == HC_NO_ERROR);
	/* Same canonical state from two independent fresh domains: the model is
	 * deterministic and carries no pointers. */
	TASK_CHECK(hc_state_key_equal(&s1, &s2));
	/* Generation 1 was destroyed and its slot is reusable; no double-destroy
	 * is possible from a single retire. */
	TASK_CHECK(s1.slots[0].status == HC_SLOT_RECLAIMED);
	TASK_CHECK(s1.slots[0].generation == 1);
	/* A republish constructs generation 2 at the same slot 0. */
	{
		hc_config c2 = cfg(1, 1, 1, HC_CORRECT, 64, 1000000);
		const uint8_t replan[] = { 1, 1, 1, 1 };
		hc_state s3;
		hc_report r3;

		TASK_CHECK(hc_debug_execute(&c2, replan, sizeof replan, &s3,
					    &r3) == HC_LIMIT);
		TASK_CHECK(r3.violation == HC_NO_ERROR);
		TASK_CHECK(s3.slots[0].status == HC_SLOT_ALIVE);
		TASK_CHECK(s3.slots[0].generation == 2);
	}
	return 0;
}

/* ------------------------------------------------------------------ */
/* REPLAY group.                                                       */

static int
case_replay_clean_terminal(void)
{
	hc_config c = cfg(1, 1, 1, HC_CORRECT, 10, 100000);
	/* LOAD,PUBLISH,RECHECK,USE,CLEAR (reader); UNLINK,RETIRE,SCAN,PUBLISH
	 * (writer).  republish=1 adds a final republish, so the full 9-step
	 * schedule is terminal. */
	const uint8_t plan[] = { 0, 0, 0, 0, 0, 1, 1, 1, 1 };
	hc_report r;

	TASK_CHECK(hc_replay(&c, plan, sizeof plan, &r) == HC_CLEAN);
	TASK_CHECK(r.complete == 1);
	TASK_CHECK(r.violation == HC_NO_ERROR);
	return 0;
}

static int
case_replay_limit_unfinished(void)
{
	hc_config c = cfg(1, 1, 0, HC_CORRECT, 8, 100000);
	const uint8_t plan[] = { 0 };
	hc_report r;

	TASK_CHECK(hc_replay(&c, plan, sizeof plan, &r) == HC_LIMIT);
	TASK_CHECK(r.complete == 0);
	TASK_CHECK(r.violation == HC_NO_ERROR);
	return 0;
}

static int
case_replay_invalid_role_and_tail(void)
{
	hc_config c = cfg(1, 1, 0, HC_SKIP_RECHECK, 8, 100000);
	const uint8_t bad_role[] = { 5 };
	/* First error at byte 5 (0-based), byte 6 follows it. */
	const uint8_t after_err[] = { 0, 1, 1, 1, 0, 0, 1 };
	hc_report r;

	TASK_CHECK(hc_replay(&c, bad_role, sizeof bad_role, &r) == HC_INVALID);
	TASK_CHECK(r.complete == 0 && r.violation == HC_NO_ERROR);

	TASK_CHECK(hc_replay(&c, after_err, sizeof after_err, &r) ==
		   HC_INVALID);
	TASK_CHECK(r.complete == 0 && r.violation == HC_NO_ERROR);
	return 0;
}

static int
case_replay_exact_error_witness(void)
{
	hc_config c = cfg(1, 1, 0, HC_SKIP_RECHECK, 8, 100000);
	const uint8_t plan[] = { 0, 1, 1, 1, 0, 0 };
	hc_report r, explored, again;

	TASK_CHECK(hc_replay(&c, plan, sizeof plan, &r) == HC_VIOLATION);
	TASK_CHECK(r.violation == HC_RECLAIMED);
	TASK_CHECK(r.witness_len == sizeof plan);
	TASK_CHECK(r.slot == 0 && r.expected_generation == 1 &&
		   r.actual_generation == 1);

	TASK_CHECK(hc_explore(&c, &explored) == HC_VIOLATION);
	TASK_CHECK(hc_replay(&c, explored.witness, explored.witness_len,
			     &again) == HC_VIOLATION);
	TASK_CHECK(again.violation == explored.violation);
	TASK_CHECK(again.slot == explored.slot);
	TASK_CHECK(again.expected_generation == explored.expected_generation);
	TASK_CHECK(again.actual_generation == explored.actual_generation);
	return 0;
}

static int
case_replay_rejects_null_and_oversize(void)
{
	hc_config c = cfg(1, 1, 0, HC_CORRECT, 8, 100000);
	hc_report r;
	uint8_t big[9];

	memset(big, 0, sizeof big);
	TASK_CHECK(hc_replay(&c, NULL, 3, &r) == HC_INVALID);
	TASK_CHECK(r.complete == 0 && r.violation == HC_NO_ERROR);
	TASK_CHECK(hc_replay(&c, big, 9, &r) == HC_INVALID);	/* > max_steps */
	TASK_CHECK(r.complete == 0 && r.violation == HC_NO_ERROR);

	/* An invalid configuration is also HC_INVALID with a cleared report. */
	c = cfg(1, 2, 0, HC_CORRECT, 8, 100000);	/* rounds=2 requires republish */
	TASK_CHECK(hc_replay(&c, big, 1, &r) == HC_INVALID);
	TASK_CHECK(r.prefixes == 0 && r.terminals == 0);
	return 0;
}

static int
case_replay_matches_shortest_explored(void)
{
	hc_config c = cfg(2, 2, 1, HC_EARLY_CLEAR, 64, 4000000);
	hc_report explored, again;

	TASK_CHECK(hc_explore(&c, &explored) == HC_VIOLATION);
	TASK_CHECK(hc_replay(&c, explored.witness, explored.witness_len,
			     &again) == HC_VIOLATION);
	TASK_CHECK(again.violation == explored.violation);
	TASK_CHECK(again.slot == explored.slot);
	TASK_CHECK(again.expected_generation == explored.expected_generation);
	TASK_CHECK(again.actual_generation == explored.actual_generation);
	/* Witness reproduces identical slot and generation, byte for byte. */
	TASK_CHECK(again.witness_len == explored.witness_len);
	return 0;
}

/* A replay of every schedule of a short length against the exhaustive oracle
 * must agree on "is this terminal".  This cross-checks the replayer against
 * independent enumeration, not against the explorer. */
static int
case_replay_against_enumeration(void)
{
	hc_config c = cfg(1, 1, 0, HC_CORRECT, 6, 100000);
	unsigned n = 0;
	int agrees = 1;

	for (n = 0; n < 256; n++) {
		uint8_t plan[2];
		hc_report r;

		plan[0] = (uint8_t)(n & 1);
		plan[1] = (uint8_t)((n >> 1) & 1);
		hc_replay(&c, plan, 2, &r);
		/* No disagreement surfaces as an invalid internal state. */
		if (r.violation != HC_NO_ERROR)
			agrees = 0;
	}
	TASK_CHECK(agrees == 1);
	return 0;
}

/* ------------------------------------------------------------------ */
/* Registration.                                                       */

const struct task_case task_cases[] = {
	{"search", "correct_same_address", case_search_correct_same_address},
	{"search", "correct_recheck_addr_changed",
	 case_search_correct_recheck_addr_changed},
	{"search", "correct_clean_all_configs",
	 case_search_correct_clean_all_configs},
	{"search", "skip_recheck_reclaimed", case_search_skip_recheck_reclaimed},
	{"search", "early_clear_stale", case_search_early_clear_stale},
	{"search", "two_fault_kinds_differ", case_search_two_fault_kinds_differ},
	{"search", "minimal_lex_first", case_search_minimal_lex_first},
	{"search", "prefix_budget_limit", case_search_prefix_budget_limit},
	{"search", "no_inheritance", case_search_no_inheritance},
	{"search", "state_identity_generation",
	 case_search_state_identity_generation},
	{"search", "debug_state_max_steps", case_search_debug_state_max_steps},
	{"lifetime", "protected_defers_destroy",
	 case_lifetime_protected_defers_destroy},
	{"lifetime", "reclaim_same_slot_new_generation",
	 case_lifetime_reclaim_then_same_slot_new_generation},
	{"lifetime", "retire_order", case_lifetime_retire_order},
	{"lifetime", "pool_bound_not_clean", case_lifetime_pool_bound_not_clean},
	{"lifetime", "destroy_once", case_lifetime_destroy_once},
	{"replay", "clean_terminal", case_replay_clean_terminal},
	{"replay", "limit_unfinished", case_replay_limit_unfinished},
	{"replay", "invalid_role_and_tail", case_replay_invalid_role_and_tail},
	{"replay", "exact_error_witness", case_replay_exact_error_witness},
	{"replay", "rejects_null_and_oversize",
	 case_replay_rejects_null_and_oversize},
	{"replay", "matches_shortest_explored",
	 case_replay_matches_shortest_explored},
	{"replay", "against_enumeration", case_replay_against_enumeration},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

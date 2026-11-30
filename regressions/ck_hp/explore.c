/*
 * explore.c -- bounded reachability exploration of the real CK hazard
 * pointer algorithm under a cooperative, sequentially consistent scheduler.
 *
 * STATE KEY AND EQUIVALENCE
 * ------------------------
 * A canonical state contains exactly the information that can influence any
 * future step or error:
 *   - per physical pool slot: not-used / alive / reclaimed status and the
 *     generation currently stored there;
 *   - the published root as a slot index (HC_NONE when NULL);
 *   - the last generation counter handed out by construction;
 *   - per reader: next phase, the LOAD-time candidate slot/generation, the
 *     bound generation (set by RECHECK or by a faulty binding), and the slot
 *     currently published in its real CK hazard pointer;
 *   - per writer: next phase, completed rounds, the unlinked object awaiting
 *     RETIRE, and the retire order as CK itself will walk it (most recent
 *     push first).
 * It contains no host address, no padding bytes, and no schedule text.
 *
 * Two states with equal keys have identical successors and identical error
 * attribution, because every field above is read by the client steps and by
 * the monitor, and nothing else is.  In particular a slot's generation is
 * always part of the key: the same address holding generation g and then
 * generation g' is NOT the same state, so a stale reader binding to g is
 * reported against the address that now holds g'.  Conversely, schedules
 * that merely perform independent reader steps in a different order reach
 * the same role-indexed key and are merged; the earliest shortest
 * representative prefix is kept.  A hash collision is always resolved by a
 * full field-by-field comparison, never by hash equality alone.
 *
 * Each candidate prefix is replayed from a brand-new ck_hp_t/record set, so
 * no intrusive CK structure is ever copied.  BFS explores by step count and,
 * within one length, generates role bytes in ascending order, making the
 * first violation the shortest and lexicographically smallest witness.
 */
#include <ck_hp.h>
#include <stdlib.h>
#include <string.h>

#include "hc_internal.h"

#define HC_BUCKETS 8192
#define HC_MAX_STEPS 64

enum hc_run_kind {
	HC_RUN_OPEN = 0,
	HC_RUN_TERMINAL,
	HC_RUN_VIOLATION,
	HC_RUN_INVALID
};

struct hc_run_info {
	int kind;
	size_t consumed;
	hc_state state;
	hc_violation viol;
	unsigned v_slot, v_eg, v_ag;
};

struct hc_node {
	hc_state state;
	uint8_t *prefix;
	size_t plen;
	struct hc_node *next;
};

struct hc_graph {
	struct hc_node *bucket[HC_BUCKETS];
	uint64_t states;
	uint64_t merged;
	uint64_t terminals;
};

struct hc_vec {
	struct hc_node **v;
	size_t n, cap;
};

/* ---------------------------------------------------------------- */
/* Configuration validation.                                        */

int
hc_config_valid(const hc_config *c)
{
	if (c == NULL)
		return 0;
	if (c->readers < 1 || c->readers > HC_MAX_READERS)
		return 0;
	if (c->rounds < 1 || c->rounds > 2)
		return 0;
	if (c->republish > 1)
		return 0;
	if (c->rounds == 2 && c->republish != 1)
		return 0;
	if (c->mode != HC_CORRECT && c->mode != HC_SKIP_RECHECK &&
	    c->mode != HC_EARLY_CLEAR)
		return 0;
	if (c->max_steps < 1 || c->max_steps > HC_MAX_STEPS)
		return 0;
	if (c->max_prefixes == 0)
		return 0;
	return 1;
}

static void
hc_report_zero(hc_report *r)
{
	memset(r, 0, sizeof(*r));
}

/* ---------------------------------------------------------------- */
/* Run one schedule in a fresh real CK domain.                      */

static void
hc_execute(const hc_config *c, const uint8_t *w, size_t len,
	   struct hc_run_info *info)
{
	struct hc_domain *d;
	size_t i;
	unsigned readers = c->readers;

	memset(info, 0, sizeof(*info));
	info->kind = HC_RUN_INVALID;

	d = hc_domain_create(c);
	if (d == NULL)
		return;

	info->kind = HC_RUN_OPEN;
	info->consumed = 0;

	for (i = 0; i < len; i++) {
		unsigned role = w[i];

		if (role >= readers + 1 ||
		    !hc_client_runnable(&d->st, readers, role)) {
			info->kind = HC_RUN_INVALID;
			info->consumed = i;
			break;
		}
		hc_client_step(d, role);
		info->consumed = i + 1;
		if (d->violation != HC_NO_ERROR) {
			info->kind = HC_RUN_VIOLATION;
			info->viol = d->violation;
			info->v_slot = d->viol_slot;
			info->v_eg = d->viol_expected;
			info->v_ag = d->viol_actual;
			break;
		}
	}

	if (info->kind != HC_RUN_VIOLATION && info->kind != HC_RUN_INVALID &&
	    hc_state_terminal(&d->st, readers))
		info->kind = HC_RUN_TERMINAL;

	/* Snapshot the canonical state before any cleanup bookkeeping. */
	info->state = d->st;

	if (info->kind != HC_RUN_VIOLATION) {
		hc_client_cleanup(d);
	} else {
		/* Do not reclaim after an error: that could only muddy the real
		 * callback bookkeeping.  Just drop the hazards. */
		unsigned role;
		for (role = 0; role < readers; role++)
			ck_hp_set_fence(&d->records[role], 0, NULL);
	}
	hc_domain_destroy(d);
}

/* ---------------------------------------------------------------- */
/* Graph.                                                           */

static uint64_t
hc_hash_state(const hc_state *st)
{
	uint64_t h = 1469598103934665603ULL;
	unsigned i;

#define HC_MIX(v) do { h ^= (uint64_t)(v); h *= 1099511628211ULL; } while (0)

	for (i = 0; i < HC_SLOT_COUNT; i++) {
		HC_MIX(st->slots[i].status);
		HC_MIX(st->slots[i].generation);
	}
	HC_MIX(st->root_slot);
	HC_MIX(st->gen_counter);
	for (i = 0; i < HC_MAX_READERS; i++) {
		HC_MIX(st->readers[i].phase);
		HC_MIX(st->readers[i].cand_slot);
		HC_MIX(st->readers[i].cand_gen);
		HC_MIX(st->readers[i].bound_gen);
		HC_MIX(st->readers[i].haz_slot);
	}
	HC_MIX(st->writer.phase);
	HC_MIX(st->writer.round);
	HC_MIX(st->writer.saved_slot);
	HC_MIX(st->writer.npending);
	for (i = 0; i < st->writer.npending && i < HC_MAX_PENDING; i++) {
		HC_MIX(st->writer.pending_slot[i]);
		HC_MIX(st->writer.pending_gen[i]);
	}
#undef HC_MIX
	return h;
}

static struct hc_node *
hc_graph_find(struct hc_graph *g, const hc_state *st)
{
	struct hc_node *n = g->bucket[hc_hash_state(st) % HC_BUCKETS];

	while (n != NULL) {
		if (hc_state_key_equal(&n->state, st))
			return n;
		n = n->next;
	}
	return NULL;
}

static struct hc_node *
hc_graph_insert(struct hc_graph *g, const hc_state *st, const uint8_t *prefix,
		size_t plen)
{
	uint64_t h = hc_hash_state(st);
	struct hc_node *n = calloc(1, sizeof(*n));

	if (n == NULL)
		return NULL;
	if (plen != 0) {
		n->prefix = malloc(plen);
		if (n->prefix == NULL) {
			free(n);
			return NULL;
		}
		memcpy(n->prefix, prefix, plen);
	}
	n->plen = plen;
	n->state = *st;
	n->next = g->bucket[h % HC_BUCKETS];
	g->bucket[h % HC_BUCKETS] = n;
	g->states++;
	return n;
}

static void
hc_graph_free(struct hc_graph *g)
{
	unsigned i;
	struct hc_node *n, *next;

	for (i = 0; i < HC_BUCKETS; i++) {
		for (n = g->bucket[i]; n != NULL; n = next) {
			next = n->next;
			free(n->prefix);
			free(n);
		}
		g->bucket[i] = NULL;
	}
}

/* ---------------------------------------------------------------- */
/* Frontier vector.                                                 */

static int
hc_vec_push(struct hc_vec *v, struct hc_node *n)
{
	if (v->n == v->cap) {
		size_t ncap = v->cap ? v->cap * 2 : 256;
		struct hc_node **nv = realloc(v->v, ncap * sizeof(*nv));

		if (nv == NULL)
			return -1;
		v->v = nv;
		v->cap = ncap;
	}
	v->v[v->n++] = n;
	return 0;
}

/* ---------------------------------------------------------------- */
/* Debug/replay hook used by the tests.                             */

hc_status
hc_debug_execute(const hc_config *c, const uint8_t *prefix, size_t plen,
		 hc_state *st_out, hc_report *rep)
{
	struct hc_run_info info;

	if (!hc_config_valid(c) || (prefix == NULL && plen != 0)) {
		if (rep != NULL)
			hc_report_zero(rep);
		return HC_INVALID;
	}
	if (plen > c->max_steps) {
		if (rep != NULL)
			hc_report_zero(rep);
		return HC_LIMIT;
	}
	hc_execute(c, prefix, plen, &info);
	if (st_out != NULL)
		*st_out = info.state;
	if (rep != NULL) {
		hc_report_zero(rep);
		rep->prefixes = 1;
		if (info.kind == HC_RUN_VIOLATION) {
			rep->violation = info.viol;
			rep->slot = info.v_slot;
			rep->expected_generation = info.v_eg;
			rep->actual_generation = info.v_ag;
			rep->witness_len = info.consumed;
			if (info.consumed <= sizeof(rep->witness))
				memcpy(rep->witness, prefix, info.consumed);
		} else {
			rep->complete = (info.kind == HC_RUN_TERMINAL);
		}
	}
	switch (info.kind) {
	case HC_RUN_VIOLATION:
		return HC_VIOLATION;
	case HC_RUN_TERMINAL:
		return HC_CLEAN;
	case HC_RUN_OPEN:
		return HC_LIMIT;
	default:
		return HC_INVALID;
	}
}

/* ---------------------------------------------------------------- */
/* Expand one frontier node into its successors.                    */

/* Returns 0 to continue, 1 to stop the search (violation or budget), -1 on
 * allocation failure or an internal inconsistency. */
static int
hc_expand(const hc_config *c, struct hc_graph *g, struct hc_node *node,
	  struct hc_vec *next, uint64_t *prefixes, int *truncated,
	  hc_report *rep, hc_status *status)
{
	unsigned readers = c->readers;
	unsigned role;

	for (role = 0; role <= readers; role++) {
		uint8_t *cand;
		struct hc_run_info info;
		struct hc_node *existing;

		if (!hc_client_runnable(&node->state, readers, role))
			continue;

		if (node->plen + 1 > c->max_steps) {
			*truncated = 1;	/* a runnable successor exceeds the bound */
			continue;
		}
		if (*prefixes >= c->max_prefixes) {
			*truncated = 1;
			return 1;
		}

		cand = malloc(node->plen + 1);
		if (cand == NULL)
			return -1;
		if (node->plen != 0)
			memcpy(cand, node->prefix, node->plen);
		cand[node->plen] = (uint8_t)role;
		*prefixes += 1;

		hc_execute(c, cand, node->plen + 1, &info);
		if (info.kind == HC_RUN_INVALID) {
			/* A successor the canonical state called runnable must be
			 * runnable in a fresh domain too.  If not, the key lost
			 * information and the explorer must not lie about safety. */
			free(cand);
			hc_report_zero(rep);
			*status = HC_INVALID;
			return -1;
		}
		if (info.kind == HC_RUN_VIOLATION) {
			unsigned i;

			rep->violation = info.viol;
			rep->slot = info.v_slot;
			rep->expected_generation = info.v_eg;
			rep->actual_generation = info.v_ag;
			rep->witness_len = node->plen + 1;
			for (i = 0; i < node->plen + 1 &&
			     i < sizeof(rep->witness); i++)
				rep->witness[i] = cand[i];
			rep->complete = 0;
			free(cand);
			*status = HC_VIOLATION;
			return 1;
		}

		existing = hc_graph_find(g, &info.state);
		if (existing != NULL) {
			g->merged++;
			free(cand);
			continue;
		}

		{
			struct hc_node *nn = hc_graph_insert(g, &info.state,
							     cand, node->plen + 1);

			free(cand);
			if (nn == NULL)
				return -1;
			if (info.kind == HC_RUN_TERMINAL)
				g->terminals++;
			else if (hc_vec_push(next, nn) != 0)
				return -1;
		}
	}

	/* If this node is not terminal but no role is runnable, the bounds do
	 * not prove safety: it is an unexplored boundary. */
	if (!hc_state_terminal(&node->state, readers)) {
		unsigned any = 0;

		for (role = 0; role <= readers; role++)
			if (hc_client_runnable(&node->state, readers, role))
				any = 1;
		if (!any)
			*truncated = 1;
	}
	return 0;
}

/* ---------------------------------------------------------------- */
/* Exploration.                                                     */

hc_status
hc_explore(const hc_config *c, hc_report *rep)
{
	struct hc_graph g;
	struct hc_run_info init;
	struct hc_node *root;
	struct hc_vec frontier = {0}, next = {0};
	uint64_t prefixes;
	int truncated = 0;
	hc_status status = HC_CLEAN;
	int rc;

	if (rep == NULL)
		return HC_INVALID;
	hc_report_zero(rep);
	if (!hc_config_valid(c))
		return HC_INVALID;

	memset(&g, 0, sizeof(g));

	hc_execute(c, NULL, 0, &init);
	prefixes = 1;		/* the empty prefix is replayed once */

	if (init.kind == HC_RUN_INVALID)
		goto oom;

	if (init.kind == HC_RUN_VIOLATION) {
		rep->prefixes = 1;
		rep->violation = init.viol;
		rep->slot = init.v_slot;
		rep->expected_generation = init.v_eg;
		rep->actual_generation = init.v_ag;
		hc_graph_free(&g);
		return HC_VIOLATION;
	}

	root = hc_graph_insert(&g, &init.state, NULL, 0);
	if (root == NULL)
		goto oom;
	if (hc_vec_push(&frontier, root) != 0)
		goto oom;
	if (init.kind == HC_RUN_TERMINAL)
		g.terminals++;

	while (frontier.n > 0) {
		size_t i;

		next.n = 0;
		for (i = 0; i < frontier.n; i++) {
			rc = hc_expand(c, &g, frontier.v[i], &next, &prefixes,
				       &truncated, rep, &status);
			if (rc < 0) {
				if (status == HC_INVALID)
					goto done;
				goto oom;
			}
			if (rc == 1)
				break;
		}
		{
			struct hc_vec tmp = frontier;

			frontier = next;
			next = tmp;
		}
		if (status == HC_VIOLATION || rc == 1)
			break;
	}

	if (status != HC_VIOLATION) {
		rep->violation = HC_NO_ERROR;
		rep->complete = (truncated == 0);
		status = (truncated == 0) ? HC_CLEAN : HC_LIMIT;
	}

done:
	if (status == HC_INVALID) {
		hc_report_zero(rep);
	} else {
		rep->prefixes = prefixes;
		rep->states = g.states;
		rep->terminals = g.terminals;
		rep->merged = g.merged;
	}
	hc_graph_free(&g);
	free(frontier.v);
	free(next.v);
	return status;

oom:
	hc_graph_free(&g);
	free(frontier.v);
	free(next.v);
	hc_report_zero(rep);
	return HC_INVALID;
}

/* ---------------------------------------------------------------- */
/* Replay: no search, strict lengths.                               */

hc_status
hc_replay(const hc_config *c, const uint8_t *input, size_t len, hc_report *rep)
{
	struct hc_run_info info;

	if (rep == NULL)
		return HC_INVALID;
	hc_report_zero(rep);
	if (!hc_config_valid(c))
		return HC_INVALID;
	if (input == NULL || len > c->max_steps || len > HC_MAX_STEPS)
		return HC_INVALID;

	hc_execute(c, input, len, &info);

	if (info.kind == HC_RUN_INVALID) {
		hc_report_zero(rep);
		return HC_INVALID;
	}
	if (info.kind == HC_RUN_VIOLATION) {
		if (info.consumed != len) {
			/* The error happened before the last byte, yet bytes follow:
			 * a violating schedule must end exactly at its first error. */
			hc_report_zero(rep);
			return HC_INVALID;
		}
		rep->prefixes = 1;
		rep->violation = info.viol;
		rep->slot = info.v_slot;
		rep->expected_generation = info.v_eg;
		rep->actual_generation = info.v_ag;
		rep->witness_len = len;
		memcpy(rep->witness, input, len);
		rep->complete = 0;
		return HC_VIOLATION;
	}
	rep->prefixes = 1;
	if (info.kind == HC_RUN_TERMINAL) {
		rep->terminals = 1;
		rep->violation = HC_NO_ERROR;
		rep->complete = 1;
		return HC_CLEAN;
	}
	rep->violation = HC_NO_ERROR;
	rep->complete = 0;
	return HC_LIMIT;
}

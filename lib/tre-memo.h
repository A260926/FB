/*
 * tre-memo.h - Liveness plan and capacity-bounded negative cache used by
 * the memoized backtracking executor.
 *
 * This software is released under a BSD-style license.
 * See the file LICENSE for details and copyright.
 */

#ifndef TRE_MEMO_INTERNAL_H
#define TRE_MEMO_INTERNAL_H

#include <stddef.h>

#include "tre-internal.h"
#include <tre/memo.h>

/*
 * The liveness plan is derived once per call from the compiled TNFA:
 *
 *  - The flat transition array is split into TNFA states (runs of
 *    outgoing transitions terminated by a transition with NULL state).
 *  - For every state the set of capture tags whose current value can
 *    influence a future back reference is computed by a backward
 *    may-liveness fixed point that honors the tags written by each
 *    transition (a tag overwritten on every path before a read does not
 *    participate in the key).
 *  - The read set of a back-reference state includes the endpoint tags
 *    of the referenced submatch and of all its enclosing parent
 *    submatches, because tre_fill_pmatch() invalidates child captures
 *    that fall outside their parents' ranges.  The special end_tag maps
 *    to the current text position, which is already part of the key.
 */
typedef struct tre_memo_plan tre_memo_plan_t;

/* Per-call cache and counters.  Created by tre_regnexec_memo(). */
typedef struct tre_memo_ctx tre_memo_ctx_t;

/* Immutable snapshot of one candidate key, copied so later mutations of
   the matcher's tag/guard arrays cannot change a key after lookup. */
typedef struct tre_memo_key tre_memo_key_t;

tre_memo_plan_t *
tre_memo_plan_create(const tre_tnfa_t *tnfa);

void
tre_memo_plan_destroy(tre_memo_plan_t *plan);

/* Returns the live tag id list (tre_memo_key_t carries live_n) for the
   state whose first transition is at flat slot `state_slot`. */
const int *
tre_memo_plan_live_tags(const tre_memo_plan_t *plan, int state_slot,
			int *live_n);

tre_memo_ctx_t *
tre_memo_ctx_create(const tre_tnfa_t *tnfa, size_t capacity,
		    tre_memo_stats *stats, tre_memo_plan_t *plan);

void
tre_memo_ctx_destroy(tre_memo_ctx_t *ctx);

/* True when the cache is enabled (capacity > 0). */
int
tre_memo_enabled(const tre_memo_ctx_t *ctx);

/* Bumps stats.state_visits for a TNFA state actually entered on a miss. */
void
tre_memo_count_visit(tre_memo_ctx_t *ctx);

/* Builds a complete key snapshot for the current candidate configuration.
   Returns NULL on allocation failure (the matcher then runs uncached). */
tre_memo_key_t *
tre_memo_key_build(tre_memo_ctx_t *ctx, int root_start,
		   const tre_tnfa_transition_t *state, int pos,
		   const int *tags, const int *guard);

void
tre_memo_key_free(tre_memo_key_t *key);

/* Looks up a completed negative entry.  Returns 1 on a full-key hit
   (and bumps cache_hits), 0 on miss.  A hash match alone is never enough:
   the complete key is compared. */
int
tre_memo_lookup(tre_memo_ctx_t *ctx, const tre_memo_key_t *key);

/* Reserves budget for a candidate key that is about to be proved.
   Returns 1 if the candidate counts against the capacity
   (resident entries + in-flight candidates <= capacity), 0 otherwise;
   a non-reserved candidate is explored normally but cannot be inserted. */
int
tre_memo_reserve(tre_memo_ctx_t *ctx);

/* Releases a reservation after a subtree that contained an accepting
   path (no entry is committed). */
void
tre_memo_release(tre_memo_ctx_t *ctx);

/* Commits a proved-negative subtree: releases the candidate reservation,
   inserts the complete key (counting cache_inserts only for a new key),
   and evicts a resident entry FIFO-style if the table is full. */
void
tre_memo_commit_failure(tre_memo_ctx_t *ctx,
		       const tre_memo_key_t *key);

/* Memo-aware backtracking executor.  Implemented in
   tre-match-backtrack.c; mirrors tre_tnfa_run_backtrack() ordering and
   semantics but explores each search subtree as a recursive call so a
   fully explored, acceptance-free subtree can be cached as a failure. */
reg_errcode_t
tre_tnfa_run_backtrack_memo(const tre_tnfa_t *tnfa, const char *bytes,
			    size_t length, int eflags, int *match_tags,
			    tre_memo_ctx_t *memo, int *match_end_ofs);

#endif /* TRE_MEMO_INTERNAL_H */

/* EOF */

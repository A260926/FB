/*
 * tre/memo.h - Capacity-bounded negative-failure memo for the TRE
 * backtracking matcher (byte-only entry point).
 *
 * This software is released under a BSD-style license.
 * See the file LICENSE for details and copyright.
 */

#ifndef TRE_MEMO_H
#define TRE_MEMO_H

#include <stddef.h>
#include <stdint.h>
#include <tre/tre.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Work counters for one tre_regnexec_memo() call.  All counters are real
 * counts produced by the executing matcher; they are never estimated from
 * the input length.
 */
typedef struct {
  /* Number of TNFA states actually entered while exploring candidates.
     A candidate that hits a completed negative entry is not counted. */
  uint64_t state_visits;
  /* Number of candidates resolved by a completed negative cache entry. */
  uint64_t cache_hits;
  /* Number of completed negative entries committed for the first time
     (re-committing the same complete key is not counted). */
  uint64_t cache_inserts;
  /* Number of resident completed entries replaced by eviction. */
  uint64_t evictions;
  /* Maximum number of resident completed entries plus candidates that
     were being proved at the same time. */
  size_t peak_entries;
} tre_memo_stats;

/*
 * Byte-only POSIX-style match with an optional per-call failure memo.
 *
 * The returned match status and all ordinary capture offsets are identical
 * to tre_regnexecb(preg, bytes, length, nmatch, pmatch,
 *                        REG_BACKTRACKING_MATCHER).
 *
 * capacity is the maximum number of memo entries.  capacity == 0 disables
 * the cache but the call still runs through the same countable backtracking
 * executor.  The memo lives only for this call; no state is shared between
 * calls even when the same regex_t or input is reused.
 *
 * Allowed eflags are exactly 0, REG_NOTBOL, REG_NOTEOL and
 * REG_BACKTRACKING_MATCHER (any combination); anything else, together
 * with NULL preg/bytes/stats, nmatch != 0 with NULL pmatch, or a length
 * outside [0, INT_MAX], yields REG_BADPAT and zeroes *stats (when stats
 * is non-NULL) without touching pmatch.  Allocation failures yield
 * REG_ESPACE.
 */
extern int
tre_regnexec_memo(const regex_t *preg, const char *bytes, size_t length,
		  size_t nmatch, regmatch_t pmatch[], int eflags,
		  size_t capacity, tre_memo_stats *stats);

#ifdef __cplusplus
}
#endif

#endif /* TRE_MEMO_H */

/* EOF */

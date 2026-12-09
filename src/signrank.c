/*
 *  Mathlib : A C Library of Special Functions
 *  Copyright (C) 1999-2024  The R Core Team
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, a copy is available at
 *  https://www.R-project.org/Licenses/
 *
 *  SYNOPSIS
 *
 *    #include <Rmath.h>
 *    double dsignrank(double x, double n, int give_log)
 *    double psignrank(double x, double n, int lower_tail, int log_p)
 *    double qsignrank(double x, double n, int lower_tail, int log_p)
 *    double rsignrank(double n)
 *
 *  DESCRIPTION
 *
 *    dsignrank	   The density of the Wilcoxon Signed Rank distribution.
 *    psignrank	   The distribution function of the Wilcoxon Signed Rank
 *		   distribution.
 *    qsignrank	   The quantile function of the Wilcoxon Signed Rank
 *		   distribution.
 *    rsignrank	   Random variates from the Wilcoxon Signed Rank
 *		   distribution.
 */

#include "nmath.h"
#include "dpq.h"
#include "rmath_tls.h"

/* Rmath-julia cache
 * -----------------
 * Upstream keeps one count table per thread and frees/rebuilds it whenever
 * the sample size n changes.  A per-feature screening job sees a different n
 * on virtually every call (zero differences are dropped first), so upstream
 * pays the O(n^2) table build on every call.  The count table for one n
 * cannot be transformed in place into another n's table -- the dynamic
 * program below mutates entries in place and the recurrence order differs --
 * so instead each thread keeps a set of tables, one per distinct n it is
 * using, addressed in O(1) through a direct by_n[] index and bounded by a
 * byte budget with LRU eviction.  A real batch's whole n range fits inside
 * the budget, so the steady state is all hits; the budget only caps a
 * pathologically large n.
 *
 * On top of each count table sits a lazily-built prefix array of the exact
 * terms psignrank()/qsignrank() sum: csignrank(k,n) * exp(-n*ln2), stored in
 * ascending k.  Every entry is the same two floating-point operations the
 * per-call loops perform, in the same order, so CDF lookups return the exact
 * same doubles (including their rounding) while going from O(n^2) summation
 * work per call to O(1).  dsignrank() still reads individual counts, so a
 * workload that only asks for densities never builds a prefix.
 *
 * The slot array is kept dense [0, nslots) by swap-with-last compaction; the
 * by_n[] index is updated whenever a slot moves, so an LRU scan never walks
 * dead headers and the array size stays bounded by the tables the budget
 * permits rather than by the whole history of misses.  Everything hangs off
 * the calling thread's Rmath_tls block: no locks, no process-global state,
 * nothing in the static TLS segment. */

/* Free the table in slot idx and compact by moving the last live slot into
 * the hole.  by_n entries for the freed n and the moved slot are fixed up. */
static void
slot_remove(struct signrank_state *st, int idx)
{
    struct signrank_slot *s = &st->slots[idx];
    int last = st->nslots - 1;
    size_t bytes = s->bytes;
    int n = s->n;

    if (n >= 0 && n < st->by_n_cap)
	st->by_n[n] = -1;
    free((void *) s->w);
    free((void *) s->pf);

    if (idx != last) {
	struct signrank_slot *moved = &st->slots[last];
	st->slots[idx] = *moved;
	if (moved->n >= 0 && moved->n < st->by_n_cap)
	    st->by_n[moved->n] = idx;
    }
    st->nslots--;
    st->live_bytes -= bytes;
}

void Rmath_signrank_state_free(struct signrank_state *st)
{
    while (st->nslots > 0)
	slot_remove(st, st->nslots - 1);
    free((void *) st->slots);
    free((void *) st->by_n);
    st->slots = 0;
    st->by_n = 0;
    st->nslots = st->cap = st->by_n_cap = 0;
    st->live_bytes = 0;
    st->clock = 0;
}

void signrank_free(void)
{
    Rmath_tls *tls = Rmath_tls_ptr;

    if (tls) Rmath_signrank_state_free(&tls->signrank);
}

/* Build the count table for n, byte-for-byte the same dynamic program
 * upstream's csignrank() runs on its first call: calloc'd zeros, w[0]=w[1]=1
 * for n >= 2, then the in-place recurrence.  n == 1 never initialises its
 * one-entry table upstream either -- csignrank() returns 1 before touching
 * it -- so the slot keeps calloc'd zeros and sr_count() special-cases it. */
static void
slot_build(struct signrank_state *st, int idx, int n)
{
    int u = n * (n + 1) / 2;
    int c = u / 2;
    int i, j;
    double *w;
    size_t bytes = ((size_t) c + 1) * sizeof(double);
    struct signrank_slot *s = &st->slots[idx];

    w = (double *) calloc((size_t) c + 1, sizeof(double));
#ifdef MATHLIB_STANDALONE
    if (!w) MATHLIB_ERROR("%s", _("signrank allocation error"));
#endif
    s->w = w;
    s->pf = 0;
    s->n = n;
    s->bytes = bytes;
    s->stamp = st->clock;
    st->live_bytes += bytes;

    if (n == 1)
	return;

    w[0] = w[1] = 1.;
    for (j = 2; j < n + 1; ++j) {
	int end = imin2(j * (j + 1) / 2, c);
	for (i = end; i >= j; --i)
	    w[i] += w[i - j];
    }
}

/* Grow the slot header array. */
static void
cache_grow(struct signrank_state *st)
{
    int ncap = st->cap ? st->cap * 2 : 8;
    struct signrank_slot *grown =
	(struct signrank_slot *) calloc((size_t) ncap,
					sizeof(struct signrank_slot));
#ifdef MATHLIB_STANDALONE
    if (!grown) MATHLIB_ERROR("%s", _("signrank allocation error"));
#endif
    {
	int i;
	for (i = 0; i < st->nslots; i++)
	    grown[i] = st->slots[i];
    }
    free((void *) st->slots);
    st->slots = grown;
    st->cap = ncap;
}

/* Grow the direct n -> slot index so it covers sample size n.  Absent
 * entries are -1.  This is what makes a cache hit O(1) instead of scanning
 * every resident table on each call -- the screening job touches well over a
 * hundred distinct n values, so a linear scan dominated the steady state. */
static void
by_n_ensure(struct signrank_state *st, int n)
{
    int ncap = st->by_n_cap ? st->by_n_cap : 64;
    int *grown, i;

    if (n < st->by_n_cap)
	return;
    while (ncap <= n)
	ncap *= 2;
    grown = (int *) malloc((size_t) ncap * sizeof(int));
#ifdef MATHLIB_STANDALONE
    if (!grown) MATHLIB_ERROR("%s", _("signrank allocation error"));
#endif
    for (i = 0; i < st->by_n_cap; i++)
	grown[i] = st->by_n[i];
    for (i = st->by_n_cap; i < ncap; i++)
	grown[i] = -1;
    free((void *) st->by_n);
    st->by_n = grown;
    st->by_n_cap = ncap;
}

/* Index of the least recently used live slot, or -1 if the cache is empty. */
static int
slot_lru(const struct signrank_state *st)
{
    int lru = -1, i;

    for (i = 0; i < st->nslots; i++) {
	if (lru < 0 ||
	    (st->clock - st->slots[i].stamp) >
	    (st->clock - st->slots[lru].stamp))
	    lru = i;
    }
    return lru;
}

/* Prefix length.  Only the lower half (plus one) of the cumulative array is
 * ever read:
 *   sr_tail() indexes at most floor(u/2) = c (lower branch reads pf[x] with
 *   x <= u/2; the upper branch reads pf[u-x-1] with x > u/2, hence < c);
 *   qsignrank() walks ascending indices against a target no larger than
 *   ~0.5, and only when u is odd -- so pf[c] sits just below 0.5 -- can the
 *   walk advance one more cell, to c+1.  It never goes past that.
 * Storing c+2 entries instead of u+1 keeps every retained value identical
 * (each is still the same ascending sum through k) while using about half
 * the prefix memory. */
static int
pfx_len(int n)
{
    int u = n * (n + 1) / 2;
    int c = u / 2;
    return c + 2;			/* indices 0..c+1; <= u+1 for all n >= 1 */
}

/* Two-tier reclaim.  A count table costs O(n^3) to rebuild; its prefix costs
 * only O(n^2).  So when the byte budget is tight, free the prefix of the
 * coldest slot that has one (keeping the count for an O(1) density hit and a
 * cheap prefix rebuild) before evicting any whole slot.  Never touches the
 * protected slot.  Returns once `need` bytes are free or no prefix remains. */
static void
reclaim_prefixes(struct signrank_state *st, int protect, size_t need)
{
    while (st->live_bytes + need > RMATH_SIGNRANK_MEM_BUDGET) {
	int victim = -1, i;

	for (i = 0; i < st->nslots; i++) {
	    struct signrank_slot *s = &st->slots[i];
	    if (!s->pf || i == protect)
		continue;
	    if (victim < 0 ||
		(st->clock - s->stamp) >
		(st->clock - st->slots[victim].stamp))
		victim = i;
	}
	if (victim < 0)
	    return;
	{
	    struct signrank_slot *s = &st->slots[victim];
	    size_t pbytes = (size_t) pfx_len(s->n) * sizeof(double);
	    free((void *) s->pf);
	    s->pf = 0;
	    s->bytes -= pbytes;
	    st->live_bytes -= pbytes;
	}
    }
}

/* Return the slot index for n in O(1) on a hit; on a miss build it,
 * reclaiming cold prefixes and only then evicting the least recently used
 * whole table when the byte budget is full.  Unsigned clock subtraction
 * gives the right LRU order across stamp wrap. */
static int
slot_lookup(struct signrank_state *st, int n)
{
    int u, need, idx;

    st->clock++;
    if (n < st->by_n_cap && st->by_n[n] >= 0) {
	idx = st->by_n[n];
	st->slots[idx].stamp = st->clock;
	return idx;
    }

    u = n * (n + 1) / 2;
    need = (u / 2 + 1) * (int) sizeof(double);

    if (st->nslots == 0) {
	/* A single table larger than the whole budget (huge n): serve a
	 * valid n from an empty cache rather than refuse it. */
	by_n_ensure(st, n);
	if (st->nslots == st->cap)
	    cache_grow(st);
	idx = st->nslots++;
	slot_build(st, idx, n);
	st->by_n[n] = idx;
	return idx;
    }

    /* Prefer dropping cold prefixes; only evict a whole count table if that
     * cannot make room. */
    reclaim_prefixes(st, -1, (size_t) need);
    if (st->live_bytes + (size_t) need > RMATH_SIGNRANK_MEM_BUDGET)
	slot_remove(st, slot_lru(st));

    by_n_ensure(st, n);
    if (st->nslots == st->cap)
	cache_grow(st);
    idx = st->nslots++;
    slot_build(st, idx, n);
    st->by_n[n] = idx;
    return idx;
}

/* Number of subsets of {1,...,n} summing to k -- upstream's csignrank(),
 * including the symmetry fold into the lower half of the table. */
static double
sr_count(const struct signrank_state *st, int idx, int n, int k)
{
    int u = n * (n + 1) / 2;
    int c = u / 2;
    const double *w = st->slots[idx].w;

    if (k < 0 || k > u)
	return 0;
    if (k > c)
	k = u - k;
    if (n == 1)
	return 1.;
    return w[k];
}

/* Prefix of the exact per-k probability terms over the lower half that any
 * caller reads.  Built once per slot on the first CDF/quantile call and
 * reused after that.  The slot index is re-derived from n afterwards because
 * reclaim can compact the array and move this slot. */
static const double *
sr_prefix(struct signrank_state *st, int n)
{
    int idx = st->by_n[n];
    struct signrank_slot *s = &st->slots[idx];

    if (s->pf)
	return s->pf;

    {
	int k, plen = pfx_len(n);
	double f = exp(-(double) n * M_LN2);
	double p = 0;
	size_t need = (size_t) plen * sizeof(double);
	double *pf;

	/* Prefer reclaiming other slots' cold prefixes (O(n^2) to rebuild)
	 * over evicting any count table (O(n^3)); protect this slot. */
	reclaim_prefixes(st, idx, need);

	pf = (double *) malloc(need);
#ifdef MATHLIB_STANDALONE
	if (!pf) MATHLIB_ERROR("%s", _("signrank allocation error"));
#endif
	idx = st->by_n[n];
	s = &st->slots[idx];
	/* Same terms, same ascending order as the per-call upstream loop;
	 * the array simply stops at the highest index anyone can read. */
	for (k = 0; k < plen; k++) {
	    p += sr_count(st, idx, n, k) * f;
	    pf[k] = p;
	}
	s->pf = pf;
	s->bytes += need;
	st->live_bytes += need;
	return pf;
    }
}

/* CDF tail from the prefix array, branching exactly where upstream's
 * psignrank() branches.  On the upper-tail side upstream sums the small
 * opposite tail and returns that sum itself (flipping lower_tail first), so
 * the answer is R_D_val(S) for an upper-tail request and R_D_Clog(S) for a
 * lower-tail one -- never 1 - the requested quantity.
 *
 * The branch test must stay in double arithmetic: upstream compares against
 * n*(n+1)/4 as doubles, which is not the same test as the integer u/4 when
 * n*(n+1)/2 is odd (n=3 gives 3.0 versus floor 1), and the two sides round
 * differently. */
static double
sr_tail(struct signrank_state *st, int n, int x, int lower_tail, int log_p)
{
    int u = n * (n + 1) / 2;
    const double *pf = sr_prefix(st, n);

    if ((double) x <= (double) n * (n + 1) / 4.0)
	return R_DT_val(pf[x]);

    {
	double small = pf[u - x - 1];
	return lower_tail ? R_D_Clog(small) : R_D_val(small);
    }
}

double dsignrank(double x, double n, int give_log)
{
    double d;

#ifdef IEEE_754
    /* NaNs propagated correctly */
    if (ISNAN(x) || ISNAN(n)) return(x + n);
#endif
    n = R_forceint(n);
    if (n <= 0)
	ML_WARN_return_NAN;

    if (R_nonint(x))
	return(R_D__0);
    x = R_forceint(x);
    if ((x < 0) || (x > (n * (n + 1) / 2)))
	return(R_D__0);

    int nn = (int) n;
    struct signrank_state *st = &Rmath_tls_get()->signrank;
    int idx = slot_lookup(st, nn);
    d = R_D_exp(log(sr_count(st, idx, nn, (int) x)) - n * M_LN2);

    return(d);
}

double psignrank(double x, double n, int lower_tail, int log_p)
{
#ifdef IEEE_754
    if (ISNAN(x) || ISNAN(n))
    return(x + n);
#endif
    if (!R_FINITE(n)) ML_WARN_return_NAN;
    n = R_forceint(n);
    if (n <= 0) ML_WARN_return_NAN;

    x = R_forceint(x + 1e-7);
    if (x < 0.0)
	return(R_DT_0);
    if (x >= n * (n + 1) / 2)
	return(R_DT_1);

    int nn = (int) n;
    struct signrank_state *st = &Rmath_tls_get()->signrank;
    (void) slot_lookup(st, nn);

    return sr_tail(st, nn, (int) x, lower_tail, log_p);
} /* psignrank() */

double qsignrank(double x, double n, int lower_tail, int log_p)
{
#ifdef IEEE_754
    if (ISNAN(x) || ISNAN(n))
	return(x + n);
#endif
    if (!R_FINITE(x) || !R_FINITE(n))
	ML_WARN_return_NAN;
    R_Q_P01_check(x);

    n = R_forceint(n);
    if (n <= 0)
	ML_WARN_return_NAN;

    if (x == R_DT_0)
	return(0);
    if (x == R_DT_1)
	return(n * (n + 1) / 2);

    if(log_p || !lower_tail)
	x = R_DT_qIv(x); /* lower_tail,non-log "p" */

    int nn = (int) n;
    struct signrank_state *st = &Rmath_tls_get()->signrank;
    (void) slot_lookup(st, nn);
    const double *pf = sr_prefix(st, nn);
    int u = nn * (nn + 1) / 2;
    int q = 0;

    if (x <= 0.5) {
	/* upstream breaks at the first q with its running sum >= x; that
	 * running sum is pf[q], term by term in the same order. */
	x = x - 10 * DBL_EPSILON;
	for (;;) {
	    if (pf[q] >= x)
		break;
	    q++;
	}
    }
    else {
	x = 1 - x + 10 * DBL_EPSILON;
	for (;;) {
	    if (pf[q] > x) {
		q = u - q;
		break;
	    }
	    q++;
	}
    }

    return(q);
}

double rsignrank(double n)
{
    int i, k;
    double r;

#ifdef IEEE_754
    /* NaNs propagated correctly */
    if (ISNAN(n)) return(n);
#endif
    n = R_forceint(n);
    if (n < 0) ML_WARN_return_NAN;

    if (n == 0)
	return(0);
    r = 0.0;
    k = (int) n;
    for (i = 0; i < k; ) {
	r += (++i) * floor(unif_rand() + 0.5);
    }
    return(r);
}

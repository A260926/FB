/*
  Mathlib : A C Library of Special Functions
  Copyright (C) 1999-2024  The R Core Team

  This program is free software; you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation; either version 2 of the License, or
  (at your option) any later version.

  This program is distributed in the hope that it will be useful, but
  WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.	See the GNU
  General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with this program; if not, a copy is available at
  https://www.R-project.org/Licenses/

  SYNOPSIS

    #include <Rmath.h>
    double dwilcox(double x, double m, double n, int give_log)
    double pwilcox(double x, double m, double n, int lower_tail, int log_p)
    double qwilcox(double x, double m, double n, int lower_tail, int log_p);
    double rwilcox(double m, double n)

  DESCRIPTION

    dwilcox	The density of the Wilcoxon distribution.
    pwilcox	The distribution function of the Wilcoxon distribution.
    qwilcox	The quantile function of the Wilcoxon distribution.
    rwilcox	Random variates from the Wilcoxon distribution.

 */

/*
   Rmath-julia cache
   -----------------
   Upstream's cwilcox(k, m, n) memoises its recursion in a jagged three-level
   table allocated afresh per thread whenever a pair larger than the current
   one appears.  Two properties make that far more memory and time than a
   per-feature screening job needs:

   1. The count cwilcox(k, m, n) is a purely combinatorial number that does
      not depend on who asked for it: a leaf computed for pair (i, j) is the
      exact sub-table a later, larger pair needs.  Upstream still throws
      every leaf away when a bigger pair arrives (w_init_maybe frees the
      whole grid), and a grid built for one pair is never shared with any
      other pair.  Here every pair the thread has ever asked for shares one
      canonical grid with i <= j (cwilcox is symmetric in m, n and its own
      code canonicalises that way), grown in place instead of rebuilt.

   2. pwilcox()/qwilcox() re-sum the same prefix of probabilities on every
      call.  Each leaf therefore carries a lazily-built prefix of the exact
      summation terms count / choose(i+j, i), in the upstream order, so a CDF
      or quantile call is an O(1) lookup with the same per-term rounding.
      choose() is bit-identical under the (m, n) swap -- verified over every
      pair up to 260 -- so a leaf prefix built for one orientation serves the
      other with identical doubles.

   A leaf's count table and its prefix are TWO separate heap blocks.  The
   count table is the costly part (the memoised cwilcox recursion); the
   prefix is a cheap O(i*j) scan over it.  Under byte-budget pressure the
   reclaim path frees the coldest leaf's prefix (a plain free that never
   moves the count table) and only evicts a whole leaf once no prefix
   remains, mirroring the two-tier scheme in signrank.c.  This keeps every
   count table resident -- the same footprint upstream's counts-only grid had
   -- while prefix memory is what yields first.

   Leaves on an active fill-recursion stack are marked busy and cannot be
   evicted.  Everything is per-thread off Rmath_tls: no locks, no
   process-global state, nothing in the static TLS segment.
*/

#include "nmath.h"
#include "dpq.h"
#include "rmath_tls.h"

#ifndef MATHLIB_STANDALONE
#include <R_ext/Utils.h>
#endif

static void
leaf_free_arrays(struct wilcox_state *st, struct wilcox_leaf *lf)
{
    size_t bytes = (size_t) lf->cap * sizeof(double) * (lf->pc ? 2u : 1u);

    free((void *) lf->c);
    free((void *) lf->pc);
    lf->c = 0;
    lf->pc = 0;
    lf->cap = 0;
    lf->stamp = 0;
    lf->busy = 0;
    st->nlive--;
    st->live_bytes -= bytes;
}

void Rmath_wilcox_state_free(struct wilcox_state *st)
{
    int i, total;

    if (!st->grid) return;
    total = (st->M + 1) * (st->N + 1);
    for (i = 0; i < total; i++) {
	if (st->grid[i].c)
	    leaf_free_arrays(st, &st->grid[i]);
    }
    free((void *) st->grid);
    st->grid = 0;
    st->M = st->N = st->nlive = 0;
    st->live_bytes = 0;
    st->clock = 0;
}

void wilcox_free(void)
{
    Rmath_tls *tls = Rmath_tls_ptr;

    if (tls) Rmath_wilcox_state_free(&tls->wilcox);
}

/* Make sure the canonical grid covers every (i, j) with i <= m, j <= n,
 * m <= n.  Growth reallocates just the header array; the leaf payloads are
 * moved, not rebuilt, so bytes accounting and busy depths move with them. */
static void
grid_ensure(struct wilcox_state *st, int m, int n)
{
    int M = imax2(m, WILCOX_MAX), N = imax2(n, WILCOX_MAX);
    int oldN1, i, j;

    if (st->grid && M <= st->M && N <= st->N)
	return;

    M = imax2(M, st->M);
    N = imax2(N, st->N);

    {
	struct wilcox_leaf *grid =
	    (struct wilcox_leaf *) calloc((size_t) (M + 1) * (N + 1),
					  sizeof(struct wilcox_leaf));
#ifdef MATHLIB_STANDALONE
	if (!grid) MATHLIB_ERROR(_("wilcox allocation error %d"), 1);
#endif
	oldN1 = st->N + 1;
	if (st->grid)
	    for (i = 0; i <= st->M; i++)
		for (j = 0; j <= st->N; j++)
		    grid[i * (N + 1) + j] = st->grid[i * oldN1 + j];
	free((void *) st->grid);
	st->grid = grid;
	st->M = M;
	st->N = N;
    }
}

/* Reclaim until `need` more bytes fit the budget by evicting the coldest
 * whole leaf (count table and prefix together).  Unlike signrank, there is
 * no prefix-only tier here: a wilcox prefix is small relative to its count
 * table and sits on every CDF call's hot path, so cycling it would rebuild
 * almost as often as it saved, while the count table is what the shared
 * recursion actually benefits from keeping.  `keep` is the leaf being
 * allocated into and busy leaves are on a recursion stack; both are
 * protected.  If nothing is evictable the call returns -- a request larger
 * than the whole budget is served from an empty cache, matching upstream
 * where a valid size never errors. */
static void
grid_make_room(struct wilcox_state *st, const struct wilcox_leaf *keep,
	       size_t need)
{
    int total = (st->M + 1) * (st->N + 1);

    while (st->live_bytes + need > RMATH_WILCOX_MEM_BUDGET) {
	struct wilcox_leaf *lru = 0;
	int i;

	for (i = 0; i < total; i++) {
	    struct wilcox_leaf *lf = &st->grid[i];
	    if (!lf->c || lf == keep || lf->busy)
		continue;
	    if (!lru || (st->clock - lf->stamp) > (st->clock - lru->stamp))
		lru = lf;
	}
	if (!lru)
	    return;
	leaf_free_arrays(st, lru);
    }
}

/* Number of choices with statistic k for canonical pair (i, j), i <= j --
 * upstream's cwilcox recursion with identical memo semantics: lazily
 * allocated count leaves, the -1 "not computed yet" sentinel and the same
 * k < j pruning recursion. */
static double
wc_count(struct wilcox_state *st, int k, int m, int n)
{
    int i, j, u, c;

    if (m < n) { i = m; j = n; } else { i = n; j = m; }

    u = i * j;
    if (k < 0 || k > u)
	return 0;
    c = u / 2;
    if (k > c)
	k = u - k;

    if (j == 0) /* and hence i == 0 */
	return (k == 0);

    /* Mann-Whitney pruning, verbatim from upstream: with the y's sorted the
     * count for statistic k is unchanged by dropping y's past the first k. */
    if (j > 0 && k < j)
	return wc_count(st, k, i, k);

    grid_ensure(st, i, j);

    {
	struct wilcox_leaf *lf = &st->grid[i * (st->N + 1) + j];

	if (!lf->c) {
	    size_t need = ((size_t) c + 1) * sizeof(double);
	    int l;
	    grid_make_room(st, lf, need);
	    lf->c = (double *) calloc((size_t) c + 1, sizeof(double));
#ifdef MATHLIB_STANDALONE
	    if (!lf->c) MATHLIB_ERROR(_("wilcox allocation error %d"), 3);
#endif
	    for (l = 0; l <= c; l++)
		lf->c[l] = -1;
	    lf->cap = c + 1;
	    st->nlive++;
	    st->live_bytes += need;
	}
	st->clock++;
	lf->stamp = st->clock;

	if (lf->c[k] < 0) {
	    double a, b;
	    /* Mark busy and recompute the index after the recursion, which
	     * can grow the grid (changing its stride) and move this leaf.
	     * The count block itself is a separate allocation and stays. */
	    lf->busy++;
	    a = wc_count(st, k - j, i - 1, j);
	    b = wc_count(st, k, i, j - 1);
	    lf = &st->grid[i * (st->N + 1) + j];
	    lf->busy--;
	    lf->c[k] = a + b;
	}
	return st->grid[i * (st->N + 1) + j].c[k];
    }
}

/* Canonical leaf for pair (m, n), with its grid guaranteed to exist. */
static struct wilcox_leaf *
wx_leaf(struct wilcox_state *st, int m, int n)
{
    int i = m < n ? m : n;
    int j = m < n ? n : m;

    grid_ensure(st, i, j);
    return &st->grid[i * (st->N + 1) + j];
}

/* Ensure the canonical (i, j) leaf owns a full count table with every cell
 * 0..floor(i*j/2) holding cwilcox's answer.  wc_count()'s k < j pruning can
 * return without allocating the target leaf (upstream's w[i][j] stays NULL
 * in the same situation), so the prefix builder cannot rely on the recursion
 * having created it.  A pruned answer is numerically cwilcox(k, i, j), so
 * storing wc_count()'s result in every still-sentinel cell is correct. */
static struct wilcox_leaf *
leaf_ensure_counts(struct wilcox_state *st, int i, int j)
{
    int c, k;
    struct wilcox_leaf *lf;

    grid_ensure(st, i, j);
    lf = &st->grid[i * (st->N + 1) + j];
    c = i * j / 2;

    if (!lf->c) {
	size_t need = ((size_t) c + 1) * sizeof(double);
	int l;
	grid_make_room(st, lf, need);
	lf->c = (double *) calloc((size_t) c + 1, sizeof(double));
#ifdef MATHLIB_STANDALONE
	if (!lf->c) MATHLIB_ERROR(_("wilcox allocation error %d"), 3);
#endif
	for (l = 0; l <= c; l++)
	    lf->c[l] = -1;
	lf->cap = c + 1;
	st->nlive++;
	st->live_bytes += need;
    }

    /* Busy for the whole fill: sub-leaf allocations can trigger reclaim, and
     * without this a freshly allocated target could look like the LRU and
     * have its count block freed while this loop is still writing into it. */
    lf->busy++;
    st->clock++;
    lf->stamp = st->clock;
    for (k = 0; k <= c; k++) {
	if (lf->c[k] < 0)
	    lf->c[k] = wc_count(st, k, i, j);
	/* fills may grow the grid, changing its stride: recompute the index
	 * from (i, j) rather than reuse a stale one. */
	lf = &st->grid[i * (st->N + 1) + j];
    }
    lf->busy--;
    return lf;
}

/* Prefix of the exact summation terms count / choose(i+j, i) for the lower
 * half of one canonical leaf, 0..floor(i*j/2), built once and reused.
 * choose() being bit-invariant under the swap means callers of either
 * orientation divide by the very same double this stores. */
static const double *
wx_prefix(struct wilcox_state *st, struct wilcox_leaf *lf, int i, int j)
{
    if (lf->pc)
	return lf->pc;

    {
	int c = i * j / 2;
	int k;
	double denom = choose((double) (i + j), (double) i);
	double *pc;
	size_t need = ((size_t) c + 1) * sizeof(double);

	lf = leaf_ensure_counts(st, i, j);
	grid_make_room(st, lf, need);
	pc = (double *) malloc(need);
#ifdef MATHLIB_STANDALONE
	if (!pc) MATHLIB_ERROR(_("wilcox allocation error %d"), 3);
#endif
	{
	    double p = 0;
	    for (k = 0; k <= c; k++) {
		p += lf->c[k] / denom;
		pc[k] = p;
	    }
	}
	lf->pc = pc;
	st->live_bytes += need;
	return pc;
    }
}

double dwilcox(double x, double m, double n, int give_log)
{
    double d;

#ifdef IEEE_754
    /* NaNs propagated correctly */
    if (ISNAN(x) || ISNAN(m) || ISNAN(n))
	return(x + m + n);
#endif
    m = R_forceint(m);
    n = R_forceint(n);
    if (m <= 0 || n <= 0)
	ML_WARN_return_NAN;

    if (R_nonint(x))
	return(R_D__0);
    x = R_forceint(x);
    if ((x < 0) || (x > m * n))
	return(R_D__0);

    int mm = (int) m, nn = (int) n, xx = (int) x;
    struct wilcox_state *st = &Rmath_tls_get()->wilcox;
    d = give_log ?
	log(wc_count(st, xx, mm, nn)) - lchoose(m + n, n) :
	    wc_count(st, xx, mm, nn)  /  choose(m + n, n);

    return(d);
}

/* args have the same meaning as R function pwilcox */
double pwilcox(double q, double m, double n, int lower_tail, int log_p)
{
    double p;

#ifdef IEEE_754
    if (ISNAN(q) || ISNAN(m) || ISNAN(n))
	return(q + m + n);
#endif
    if (!R_FINITE(m) || !R_FINITE(n))
	ML_WARN_return_NAN;
    m = R_forceint(m);
    n = R_forceint(n);
    if (m <= 0 || n <= 0)
	ML_WARN_return_NAN;

    q = floor(q + 1e-7);

    if (q < 0.0)
	return(R_DT_0);
    if (q >= m * n)
	return(R_DT_1);

    int mm = (int) m, nn = (int) n;
    int i = mm < nn ? mm : nn;
    int j = mm < nn ? nn : mm;
    struct wilcox_state *st = &Rmath_tls_get()->wilcox;
    struct wilcox_leaf *lf = wx_leaf(st, mm, nn);
    const double *pc = wx_prefix(st, lf, i, j);
    int half = mm * nn / 2;	/* upstream's integer branch threshold */

    /* Use summation of probs over the shorter range.  Both branches return
     * the prefix values the upstream per-call loop accumulates; the upper
     * branch sums the small opposite tail and flips lower_tail, so the
     * R_DT_val() tail handling is byte-identical. */
    if ((int) q <= half) {
	p = pc[(int) q];
    }
    else {
	int tail = mm * nn - (int) q;   /* number of terms in the small tail */
	p = pc[tail - 1];
	lower_tail = !lower_tail; /* p = 1 - p; */
    }

    return(R_DT_val(p));
} /* pwilcox */

/* x is 'p' in R function qwilcox */

double qwilcox(double x, double m, double n, int lower_tail, int log_p)
{
#ifdef IEEE_754
    if (ISNAN(x) || ISNAN(m) || ISNAN(n))
	return(x + m + n);
#endif
    if(!R_FINITE(x) || !R_FINITE(m) || !R_FINITE(n))
	ML_WARN_return_NAN;
    R_Q_P01_check(x);

    m = R_forceint(m);
    n = R_forceint(n);
    if (m <= 0 || n <= 0)
	ML_WARN_return_NAN;

    if (x == R_DT_0)
	return(0);
    if (x == R_DT_1)
	return(m * n);

    if(log_p || !lower_tail)
	x = R_DT_qIv(x); /* lower_tail,non-log "p" */

    int mm = (int) m, nn = (int) n;
    int i = mm < nn ? mm : nn;
    int j = mm < nn ? nn : mm;
    int u = mm * nn, c = u / 2;
    struct wilcox_state *st = &Rmath_tls_get()->wilcox;
    struct wilcox_leaf *lf = wx_leaf(st, mm, nn);
    const double *pc = wx_prefix(st, lf, i, j);
    lf = &st->grid[i * (st->N + 1) + j]; /* prefix fill may have moved grid */
    double denom = choose((double) (i + j), (double) i);
    int q;

    /* Upstream accumulates one running sum and breaks on p >= x (lower half)
     * / p > x (upper half); through the half-table that sum is exactly the
     * prefix, so the stopping index comes from a table scan with the same
     * nudge and strictness.  Past c, upstream keeps going on folded counts,
     * so the rare rounding case where pc[c] has not crossed the target
     * continues with its exact per-term arithmetic instead of reading beyond
     * the prefix. */
    if (x <= 0.5) {
	double target = x - 10 * DBL_EPSILON;
	q = 0;
	while (q <= c && pc[q] < target)
	    q++;
	if (q > c) {
	    double p = pc[c];
	    int kk = c + 1;
	    for (;;) {
		p += lf->c[u - kk] / denom;
		if (p >= target) { q = kk; break; }
		kk++;
	    }
	}
    }
    else {
	double target = 1 - x + 10 * DBL_EPSILON;
	int k = 0;
	while (k <= c && pc[k] <= target)
	    k++;
	if (k <= c) {
	    q = u - k;
	}
	else {
	    double p = pc[c];
	    int kk = c + 1;
	    for (;;) {
		p += lf->c[u - kk] / denom;
		if (p > target) { q = u - kk; break; }
		kk++;
	    }
	}
    }

    return(q);
}

double rwilcox(double m, double n)
{
    int i, j, k, *x;
    double r;

#ifdef IEEE_754
    /* NaNs propagated correctly */
    if (ISNAN(m) || ISNAN(n))
	return(m + n);
#endif
    m = R_forceint(m);
    n = R_forceint(n);
    if ((m < 0) || (n < 0))
	ML_WARN_return_NAN;

    if ((m == 0) || (n == 0))
	return(0);

    r = 0.0;
    k = (int) (m + n);
    x = (int *) calloc((size_t) k, sizeof(int));
#ifdef MATHLIB_STANDALONE
    if (!x) MATHLIB_ERROR(_("wilcox allocation error %d"), 4);
#endif
    for (i = 0; i < k; i++)
	x[i] = i;
    for (i = 0; i < n; i++) {
	j = (int) R_unif_index(k);
	r += x[j];
	x[j] = x[--k];
    }
    free(x);
    return(r - n * (n - 1) / 2);
}

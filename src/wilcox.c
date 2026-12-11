/*
  Mathlib : A C Library of Special Functions
  Copyright (C) 1999-2024  The R Core Team

  This program is free software; you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation; either version 2 of the License, or (at
  your option) any later version.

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
   Note: the checks here for R_CheckInterrupt also do stack checking.

   calloc/free are remapped for use in R, so allocation checks are done there.
   freeing is completed by an on.exit action in the R wrappers.
*/

#include "nmath.h"
#include "dpq.h"
#include "rmath_tls.h"

#ifndef MATHLIB_STANDALONE
#include <R_ext/Utils.h>
#endif

/* Block size for the cumulative-sum checkpoint arrays.  A CDF/quantile query
 * then adds at most WBLOCK terms on top of a checkpoint instead of all O(mn).
 * 16 keeps the per-query tail tiny while the checkpoint storage stays below
 * 7% of the count table it indexes. */
#define WILCOX_PFX_BLOCK 16

/* w[][][] lives in the calling thread's Rmath_tls block; see rmath_tls.h.
 * Only the pointers, the two frame sizes and the byte counter are per-thread
 * state -- the jagged tables themselves were always on the heap. */

static void
w_free(struct wilcox_state *st, int m, int n)
{
    int i, j;

    if (st->pfx) {
	for (i = m; i >= 0; i--) {
	    if (st->pfx[i]) {
		for (j = n; j >= 0; j--)
		    free((void *) st->pfx[i][j]);
		free((void *) st->pfx[i]);
	    }
	}
	free((void *) st->pfx);
	st->pfx = 0;
    }
    for (i = m; i >= 0; i--) {
	for (j = n; j >= 0; j--) {
	    if (st->w[i][j] != 0)
		free((void *) st->w[i][j]);
	}
	free((void *) st->w[i]);
    }
    free((void *) st->w);
    st->w = 0; st->allocated_m = st->allocated_n = 0;
    st->live_bytes = 0;
}

/* Allocate the (m+1) x (n+1) frames of NULL pointers for both the count table
 * (w) and its block-prefix arrays (pfx).  On success stores them in st and
 * returns 1; on failure frees every partial allocation and leaves st->w /
 * st->pfx untouched (so any existing frame stays reachable), returning 0. */
static int
w_frames_alloc(struct wilcox_state *st, int m, int n)
{
    double ***w, ***pfx;
    int i;

    w = (double ***) calloc((size_t) m + 1, sizeof(double **));
    pfx = (double ***) calloc((size_t) m + 1, sizeof(double **));
    if (!w || !pfx) {
	free(w); free(pfx);
	return 0;
    }
    for (i = 0; i <= m; i++) {
	w[i] = (double **) calloc((size_t) n + 1, sizeof(double *));
	pfx[i] = (double **) calloc((size_t) n + 1, sizeof(double *));
	if (!w[i] || !pfx[i]) {
	    int k;

	    free(w[i]); free(pfx[i]);
	    for (k = 0; k < i; k++) { free(w[k]); free(pfx[k]); }
	    free(w); free(pfx);
	    return 0;
	}
    }
    st->w = w;
    st->pfx = pfx;
    return 1;
}

/* Grow the frames to (at least) m x n, keeping every leaf table already
 * computed for smaller (i, j).  Upstream instead freed the whole frame and
 * rebuilt it from zero whenever a call asked for larger groups, discarding
 * leaves that a later, smaller call would have to recompute; a screening
 * stream whose group sizes drift up and down paid that O((mn)^2) rebuild
 * constantly.  The new frames are calloc'd (so fresh slots are NULL), the old
 * leaf pointers are handed over, and only the old pointer arrays -- never the
 * leaves -- are freed.  Using calloc/free rather than realloc keeps the
 * MATHLIB_STANDALONE remapping in nmath.h (calloc -> R_chk_calloc) exact. */
static void
w_grow(struct wilcox_state *st, int m, int n)
{
    int i, j, old_m = st->allocated_m, old_n = st->allocated_n;
    double ***old_w = st->w;
    double ***old_pfx = st->pfx;

    /* On failure w_frames_alloc frees its partial work and leaves st->w/pfx
     * pointing at the still-valid old frame, so nothing is stranded. */
    if (!w_frames_alloc(st, m, n))
	MATHLIB_ERROR(_("wilcox allocation error %d"), 1);

    for (i = 0; i <= old_m && i <= m; i++) {
	for (j = 0; j <= old_n && j <= n; j++) {
	    st->w[i][j] = old_w[i][j];		/* transfer leaf ownership */
	    st->pfx[i][j] = old_pfx[i][j];
	}
	free((void *) old_w[i]);		/* old pointer arrays only */
	free((void *) old_pfx[i]);
    }
    free((void *) old_w);
    free((void *) old_pfx);

    st->allocated_m = m;
    st->allocated_n = n;
}

static void
w_init_maybe(struct wilcox_state *st, int m, int n)
{
    int i, want_m, want_n;

    if (m > n) {
	i = n; n = m; m = i;
    }
    if (st->w) {
	/* The frame is sized to the largest groups seen so far and only ever
	 * grows: a smaller current pair reuses it as-is.  Sizing to the
	 * current pair would shrink the frame, strand the leaves beyond the
	 * new (smaller) bounds and force them to be recomputed on the next
	 * larger call. */
	want_m = imax2(m, st->allocated_m);
	want_n = imax2(n, st->allocated_n);
	if (want_m > st->allocated_m || want_n > st->allocated_n)
	    w_grow(st, want_m, want_n);
	return;
    }

    /* initialize w[][] (and the parallel block-prefix frame) */
    m = imax2(m, WILCOX_MAX);
    n = imax2(n, WILCOX_MAX);
    if (!w_frames_alloc(st, m, n))
	MATHLIB_ERROR(_("wilcox allocation error %d"), 1);
    st->allocated_m = m; st->allocated_n = n;
}


/* This counts the number of choices with statistic = k */
static double
cwilcox(struct wilcox_state *st, int k, int m, int n)
{
    int c, u, i, j, l;

#ifndef MATHLIB_STANDALONE
    R_CheckUserInterrupt();
#endif

    u = m * n;
    if (k < 0 || k > u)
	return(0);
    c = (int)(u / 2);
    if (k > c)
	k = u - k; /* hence  k <= floor(u / 2) */
    if (m < n) {
	i = m; j = n;
    } else {
	i = n; j = m;
    } /* hence  i <= j */

    if (j == 0) /* and hence i == 0 */
	return (k == 0);


    /* We can simplify things if k is small.  Consider the Mann-Whitney 
       definition, and sort y.  Then if the statistic is k, no more 
       than k of the y's can be <= any x[i], and since they are sorted 
       these can only be in the first k.  So the count is the same as
       if there were just k y's. 
    */
    if (j > 0 && k < j) return cwilcox(st, k, i, k);    
    
    if (st->w[i][j] == 0) {
	st->w[i][j] = (double *) calloc((size_t) c + 1, sizeof(double));
#ifdef MATHLIB_STANDALONE
	if (!st->w[i][j]) MATHLIB_ERROR(_("wilcox allocation error %d"), 3);
#endif
	st->live_bytes += (size_t)(c + 1) * sizeof(double);
	for (l = 0; l <= c; l++)
	    st->w[i][j][l] = -1;
    }
    if (st->w[i][j][k] < 0) {
	if (j == 0) /* and hence i == 0 */
	    st->w[i][j][k] = (k == 0);
	else
	    st->w[i][j][k] = cwilcox(st, k - j, i - 1, j) + cwilcox(st, k, i, j - 1);

    }
    return(st->w[i][j][k]);
}

/* Number of block-prefix checkpoints for a table spanning indices 0..u. */
static size_t
w_pfx_len(int u)
{
    return (size_t)(u / WILCOX_PFX_BLOCK) + 1;
}

/* Sum of cwilcox(t, m, n)/cdiv for t in [0, count), evaluated in exactly the
 * forward order the original per-term loops used, so the running doubles are
 * bit-identical.  Block checkpoints hold the running total at every
 * WILCOX_PFX_BLOCK boundary, so a query adds at most WILCOX_PFX_BLOCK terms on
 * top of a checkpoint instead of the whole O(mn) range.  The checkpoints are
 * built lazily, once per leaf, and only by pwilcox/qwilcox -- density lookups
 * never allocate them.
 *
 * Each term is divided by cdiv (= choose(m+n, n)) before accumulation, exactly
 * as the original loop did; cdiv is constant for a normalized leaf because the
 * leaf is keyed by the sorted (m, n), so a checkpoint built on one call is
 * valid for every later call reaching that leaf.
 *
 * Checkpoints span the full index range 0..m*n, not just the half-table c: a
 * quantile walk for a probability a hair above 0.5 can run past c, and cwilcox
 * itself reflects k > c onto the half-table, so those terms are cheap memoised
 * lookups and accumulate in the same forward order as the original loop.
 *
 * cwilcox() return values, not the stored w[] cells, are summed on purpose:
 * for t < j the call redirects to a smaller leaf and never writes this leaf's
 * slot, so the cell would still read -1.  The returned double is the same
 * value the original loop accumulated, and memoised calls return it unchanged. */
static double
cwilcox_cumsum(struct wilcox_state *st, int count, int m, int n, double cdiv)
{
    int u = m * n, i, j, k, b, idx;
    double *pf, p;

    if (count <= 0)
	return 0.0;
    if (count > u + 1)
	count = u + 1;
    k = count - 1;			/* last index to include */
    if (m < n) { i = m; j = n; } else { i = n; j = m; }

    pf = st->pfx[i][j];
    if (pf == 0) {
	size_t L = w_pfx_len(u);
	pf = (double *) calloc(L, sizeof(double));
#ifdef MATHLIB_STANDALONE
	if (!pf) MATHLIB_ERROR(_("wilcox allocation error %d"), 3);
#endif
	st->pfx[i][j] = pf;
	st->live_bytes += L * sizeof(double);

	double run = 0.0;
	int blk = 0;
	/* pf[0] stays 0: the empty prefix before index 0. */
	for (idx = 0; idx <= u; idx++) {
	    if (idx > 0 && idx % WILCOX_PFX_BLOCK == 0)
		pf[++blk] = run;	/* terms 0 .. idx-1 */
	    run += cwilcox(st, idx, i, j) / cdiv;
	}
    }

    b = k / WILCOX_PFX_BLOCK;
    p = pf[b];			/* terms 0 .. b*BLOCK-1 */
    for (idx = b * WILCOX_PFX_BLOCK; idx <= k; idx++)
	p += cwilcox(st, idx, i, j) / cdiv;
    return p;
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
    w_init_maybe(st, mm, nn);
    d = give_log ?
	log(cwilcox(st, xx, mm, nn)) - lchoose(m + n, n) :
	    cwilcox(st, xx, mm, nn)  /  choose(m + n, n);

    return(d);
}

/* args have the same meaning as R function pwilcox */
double pwilcox(double q, double m, double n, int lower_tail, int log_p)
{
    double c, p;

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
    struct wilcox_state *st = &Rmath_tls_get()->wilcox;
    w_init_maybe(st, mm, nn);
    c = choose(m + n, n);
    /* Use summation of probs over the shorter range.  The term sequence and
     * its division by c are unchanged from the original loop; cwilcox_cumsum
     * only restarts that exact sequence from a block checkpoint. */
    if (q <= (m * n / 2)) {
	p = cwilcox_cumsum(st, (int) q + 1, mm, nn, c); /* indices 0..q */
    }
    else {
	q = m * n - q;
	p = cwilcox_cumsum(st, (int) q, mm, nn, c);     /* indices 0..q-1 */
	lower_tail = !lower_tail; /* p = 1 - p; */
    }

    return(R_DT_val(p));
} /* pwilcox */

/* x is 'p' in R function qwilcox */

double qwilcox(double x, double m, double n, int lower_tail, int log_p)
{
    double c;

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
    struct wilcox_state *st = &Rmath_tls_get()->wilcox;
    w_init_maybe(st, mm, nn);
    c = choose(m + n, n);
    /* Both branches below walk q upward accumulating the same running sum
     * F(q) = sum_{t=0..q} cwilcox(t)/c until it crosses a threshold below 0.5.
     * F(q) is monotone and its value at each q is bit-identical to that walk,
     * so a binary search with the original >= / > comparison returns the exact
     * same q in O(log(mn)) prefix lookups instead of an O(mn) walk.  The
     * search spans the whole statistic range because a threshold only just
     * below 0.5 can place the crossing past the half-table index. */
    int top = mm * nn;
    int lo, hi, mid;
    int q;
    if (x <= 0.5) {
	x = x - 10 * DBL_EPSILON;
	lo = 0; hi = top;
	while (lo < hi) {		/* smallest q with F(q) >= x */
	    mid = lo + (hi - lo) / 2;
	    if (cwilcox_cumsum(st, mid + 1, mm, nn, c) >= x)
		hi = mid;
	    else
		lo = mid + 1;
	}
	q = lo;
    }
    else {
	x = 1 - x + 10 * DBL_EPSILON;
	lo = 0; hi = top;
	while (lo < hi) {		/* smallest q with F(q) > x */
	    mid = lo + (hi - lo) / 2;
	    if (cwilcox_cumsum(st, mid + 1, mm, nn, c) > x)
		hi = mid;
	    else
		lo = mid + 1;
	}
	q = (int) (m * n - lo);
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

void Rmath_wilcox_state_free(struct wilcox_state *st)
{
    if (st->w) w_free(st, st->allocated_m, st->allocated_n);
}

void wilcox_free(void)
{
    /* Upstream routes this through a w_free_maybe() helper that only frees
     * when m or n exceeds WILCOX_MAX -- but w_init_maybe() floors both
     * allocated_* at WILCOX_MAX, so for the usual m,n <= 50 the test never
     * fires and wilcox_free() silently does nothing.  That is reasonable in R,
     * where the table is a process-wide cache worth keeping; here it is
     * per-thread, so a caller asking for it to be freed should get it freed.
     * (The helper had no other caller, so it is gone.) */
    Rmath_tls *tls = Rmath_tls_ptr;

    if (tls) Rmath_wilcox_state_free(&tls->wilcox);
}

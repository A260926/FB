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

#include <string.h>

/* The tables live in the calling thread's Rmath_tls block; see rmath_tls.h.
 * Only the entry array and its bookkeeping are per-thread state -- the tables
 * themselves were always on the heap.
 *
 * Upstream kept one table and freed it whenever n changed.  A screening stream
 * presents a different n on almost every feature, so that rebuilt an O(n^2)
 * table each call.  This is a keyed LRU: one table per distinct n, kept across
 * calls and ordered most-recently-used first, bounded by
 * RMATH_SIGNRANK_CACHE_BYTES / _ENTRIES.  LRU -- rather than evicting the
 * smallest table -- is deliberate: the cohort sizes arrive in a repeating
 * cycle, so a table needed again soon tends to be recent.  A size-based policy
 * measured strictly worse because it kept evicting the small tables that a
 * quarter of the calls revisit.  The coefficient arithmetic in csignrank()
 * below is unchanged -- only the table's lifetime is. */

#define SIGNRANK_TABLE_BYTES(nn) \
    ((size_t)((nn) * ((nn) + 1) / 4 + 1) * sizeof(double))

void Rmath_signrank_state_free(struct signrank_state *st)
{
    int i;

    for (i = 0; i < st->count; i++)
	free((void *) st->entries[i].w);
    free((void *) st->entries);
    st->entries = 0;
    st->count = st->cap = 0;
    st->live_bytes = 0;
}

void signrank_free(void)
{
    Rmath_tls *tls = Rmath_tls_ptr;

    if (tls) Rmath_signrank_state_free(&tls->signrank);
}

/* Drop the least-recently-used table (the last entry). */
static void
cache_evict_lru(struct signrank_state *st)
{
    struct signrank_entry *e = &st->entries[--st->count];

    st->live_bytes -= SIGNRANK_TABLE_BYTES(e->n);
    free((void *) e->w);
    e->w = 0;
    e->n = 0;
}

/* Return the coefficient table for n, building and caching it on a miss.
 * On a hit the entry is moved to the MRU front. */
static double *
signrank_table_get(struct signrank_state *st, int n)
{
    int i;
    size_t need;
    struct signrank_entry e;

    for (i = 0; i < st->count; i++) {
	if (st->entries[i].n != n)
	    continue;
	if (i > 0) {			/* move to MRU front */
	    struct signrank_entry hit = st->entries[i];
	    memmove(&st->entries[1], &st->entries[0],
		    (size_t) i * sizeof(*st->entries));
	    st->entries[0] = hit;
	}
	return st->entries[0].w;
    }

    /* Miss: build the table exactly as upstream's w_init_maybe() did. */
    need = SIGNRANK_TABLE_BYTES(n);
    e.n = n;
    e.w = (double *) calloc(need / sizeof(double), sizeof(double));
#ifdef MATHLIB_STANDALONE
    if (!e.w) MATHLIB_ERROR("%s", _("signrank allocation error"));
#endif

    /* Honour the byte budget first, then the entry-array cap.  A single table
     * larger than the whole budget (an extreme n) is still admitted once: the
     * loop stops before evicting the table being inserted. */
    while (st->count > 0 && st->live_bytes + need > RMATH_SIGNRANK_CACHE_BYTES)
	cache_evict_lru(st);

    if (st->count >= st->cap) {
	int newcap = st->cap ? st->cap * 2 : 16;

	if (newcap > RMATH_SIGNRANK_CACHE_ENTRIES)
	    newcap = RMATH_SIGNRANK_CACHE_ENTRIES;
	if (st->cap >= RMATH_SIGNRANK_CACHE_ENTRIES) {
	    cache_evict_lru(st);	/* array already at maximum size */
	} else {
	    struct signrank_entry *grown = (struct signrank_entry *)
		calloc((size_t) newcap, sizeof(*grown));
#ifdef MATHLIB_STANDALONE
	    if (!grown) MATHLIB_ERROR("%s", _("signrank allocation error"));
#endif
	    memcpy(grown, st->entries,
		   (size_t) st->count * sizeof(*grown));
	    free((void *) st->entries);
	    st->entries = grown;
	    st->cap = newcap;
	}
    }

    memmove(&st->entries[1], &st->entries[0],
	    (size_t) st->count * sizeof(*st->entries));
    st->entries[0] = e;
    st->count++;
    st->live_bytes += need;
    return e.w;
}

static double
csignrank(double *w, int k, int n)
{
    int c, u, j;

#ifndef MATHLIB_STANDALONE
    R_CheckUserInterrupt();
#endif

    u = n * (n + 1) / 2;
    c = (u / 2);

    if (k < 0 || k > u)
	return 0;
    if (k > c)
	k = u - k;

    if (n == 1)
        return 1.;
    if (w[0] == 1.)
        return w[k];

    w[0] = w[1] = 1.;
    for(j = 2; j < n+1; ++j) {
        int i, end = imin2(j*(j+1)/2, c);
	for(i = end; i >= j; --i)
	    w[i] += w[i-j];
    }

    return w[k];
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
    double *w = signrank_table_get(st, nn);
    d = R_D_exp(log(csignrank(w, (int) x, nn)) - n * M_LN2);

    return(d);
}

double psignrank(double x, double n, int lower_tail, int log_p)
{
    int i;
    double f, p;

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
    double *w = signrank_table_get(st, nn);
    f = exp(- n * M_LN2);
    p = 0;
    if (x <= (n * (n + 1) / 4)) {
	for (i = 0; i <= x; i++)
	    p += csignrank(w, i, nn) * f;
    }
    else {
	x = n * (n + 1) / 2 - x;
	for (i = 0; i < x; i++)
	    p += csignrank(w, i, nn) * f;
	lower_tail = !lower_tail; /* p = 1 - p; */
    }

    return(R_DT_val(p));
} /* psignrank() */

double qsignrank(double x, double n, int lower_tail, int log_p)
{
    double f, p;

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
    double *w = signrank_table_get(st, nn);
    f = exp(- n * M_LN2);
    p = 0;
    int q = 0;
    if (x <= 0.5) {
	x = x - 10 * DBL_EPSILON;
	for (;;) {
	    p += csignrank(w, q, nn) * f;
	    if (p >= x)
		break;
	    q++;
	}
    }
    else {
	x = 1 - x + 10 * DBL_EPSILON;
	for (;;) {
	    p += csignrank(w, q, nn) * f;
	    if (p > x) {
		q = (int)(n * (n + 1) / 2 - q);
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

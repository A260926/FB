/*
   libltc - LTC sample-clock

   Maps decoded LTC labels to advancing frame coordinates relative to a
   fixed reference label and tracks every clock line a + b*x still
   consistent with the observations, allowing at most one bad label.

   Copyright (C) 2024 libltc contributors

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU Lesser General Public License as
   published by the Free Software Foundation, either version 3 of the
   License, or (at your option) any later version.
*/

#include "ltc.h"

#ifdef HAVE_CONFIG_H
# include <config.h>
#endif

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* A feasible clock is a point (a, b) in the (intercept, slope) plane.
 * Each observation is a slab between two parallel lines; the feasible
 * set of a hypothesis is the convex intersection polygon of its slabs.
 */
typedef struct {
	double a, b;
} V2;

typedef struct {
	V2 *v;
	size_t n, cap;
	/* n==0 and !dead means the whole b-strip (a unconstrained);
	 * dead marks a hypothesis clipping proved infeasible. */
	int dead;
} Poly;

typedef struct {
	long long x;
	ltc_off_t y;
} ClockObs;

/* polys[k] omits observation k, polys[nobs] keeps every observation. */
struct LTCClock {
	LTCClockConfig cfg;
	ClockObs *obs;
	Poly *polys;
	size_t nobs;
	long long origin_ord;
	ltc_off_t last_y;
	int have_last;
};

/* The observations never constrain the intercept beyond roughly
 * 2^40 + 1e5*1e6 samples; all bounded polygons stay at natural scale.
 * The strip before its first slab is represented by n==0, !dead. */
#define CLOCK_MAX_DELTA 100000
#define CLOCK_POS_LIMIT (1LL << 40)

static long long frames_per_day(int fps, int df) {
	if (df) return 2589408LL;          /* 30 fps drop-frame */
	return (long long)fps * 86400LL;
}

/* Validate raw BCD digits and label ranges before any conversion.
 * On success returns the ordinal (number of actual frames since
 * 00:00:00:00); returns -1 on an illegal label. */
static long long label_ordinal(const LTCFrame *f, const LTCClockConfig *cfg) {
	int fu = f->frame_units, ft = f->frame_tens;
	int su = f->secs_units,  st = f->secs_tens;
	int mu = f->mins_units,  mt = f->mins_tens;
	int hu = f->hours_units, ht = f->hours_tens;

	if (fu > 9 || ft > 3 || su > 9 || st > 6 ||
	    mu > 9 || mt > 6 || hu > 9 || ht > 2)
		return -1;

	int frames = fu + 10 * ft;
	int secs   = su + 10 * st;
	int mins   = mu + 10 * mt;
	int hours  = hu + 10 * ht;

	if (hours > 23 || mins > 59 || secs > 59 || frames >= cfg->fps)
		return -1;
	if (f->dfbit != cfg->drop_frame)
		return -1;

	if (cfg->drop_frame) {
		/* Labels ;00 and ;01 of second zero are skipped in every
		 * minute whose tens digit does not wrap (i.e. mins%10 != 0). */
		if (mins % 10 != 0 && secs == 0 && frames <= 1)
			return -1;
		long long total = (long long)hours * 108000
		                + (long long)mins * 1800
		                + (long long)secs * 30 + frames;
		long long tens = 60LL * hours + mins;
		long long skipped = 2 * tens - 2 * (tens / 10);
		return total - skipped;
	}
	return ((long long)hours * 3600 + (long long)mins * 60 + secs)
	       * cfg->fps + frames;
}

/* Signed modular distance from the origin ordinal to this label,
 * reduced into [-N/2, N/2); -1 means outside the +-100000 window. */
static int label_delta(long long ord, long long origin, long long N,
                       long long *delta) {
	long long d = ord - origin;
	if (d > N / 2) d -= N;
	else if (d < -N / 2) d += N;
	if (d > CLOCK_MAX_DELTA || d < -CLOCK_MAX_DELTA)
		return 0;
	*delta = d;
	return 1;
}

static int valid_config(const LTCClockConfig *c) {
	if (!c) return 0;
	if (c->fps != 24 && c->fps != 25 && c->fps != 30) return 0;
	if (c->drop_frame != 0 && c->drop_frame != 1) return 0;
	if (c->drop_frame && c->fps != 30) return 0;
	if (c->direction != 1 && c->direction != -1) return 0;
	if (!isfinite(c->min_samples_per_frame) ||
	    !isfinite(c->max_samples_per_frame)) return 0;
	if (!(c->min_samples_per_frame >= 1.0) ||
	    !(c->max_samples_per_frame >= c->min_samples_per_frame) ||
	    !(c->max_samples_per_frame <= 1000000.0)) return 0;
	if (c->jitter < 0 || c->jitter > 1048576) return 0;
	if (c->capacity < 4 || c->capacity > 128) return 0;
	if (label_ordinal(&c->origin, c) < 0) return 0;
	return 1;
}

/* Resolve and fully validate a frame into its advancing coordinate. */
static int resolve_label(const LTCClock *ck, const LTCFrame *f,
                         long long *x_out) {
	long long ord = label_ordinal(f, &ck->cfg);
	if (ord < 0) return 0;
	long long delta;
	if (!label_delta(ord, ck->origin_ord, frames_per_day(ck->cfg.fps,
	                     ck->cfg.drop_frame), &delta))
		return 0;
	*x_out = (long long)ck->cfg.direction * delta;
	return 1;
}

/* ---- convex polygons ------------------------------------------------ */

static int poly_grow(Poly *p, size_t need) {
	if (need <= p->cap) return 1;
	size_t cap = p->cap ? p->cap : 8;
	while (cap < need) cap *= 2;
	V2 *v = (V2 *)realloc(p->v, cap * sizeof(V2));
	if (!v) return 0;
	p->v = v;
	p->cap = cap;
	return 1;
}

static void poly_mark_universe(Poly *p) {
	p->n = 0;
	p->dead = 0;
}

static void poly_mark_dead(Poly *p) {
	p->n = 0;
	p->dead = 1;
}

static int poly_copy(Poly *dst, const Poly *src) {
	dst->dead = src->dead;
	dst->n = 0;
	if (src->n == 0) return 1;
	if (!poly_grow(dst, src->n)) return 0;
	memcpy(dst->v, src->v, src->n * sizeof(V2));
	dst->n = src->n;
	return 1;
}

static void poly_free(Poly *p) {
	free(p->v);
	p->v = NULL;
	p->n = p->cap = 0;
	p->dead = 0;
}

/* Half plane pa*a + pb*b >= c. */
typedef struct {
	double pa, pb, c, tol;
} Halfplane;

static double hp_value(const Halfplane *h, V2 p) {
	return h->pa * p.a + h->pb * p.b - h->c;
}

/* Collapse repeated adjacent vertices (a b-range or jitter of zero can
 * make the feasible set a segment or a single point). */
static void poly_dedup(Poly *p) {
	size_t w = 0;
	for (size_t i = 0; i < p->n; ++i) {
		V2 q = p->v[i];
		if (w) {
			V2 r = p->v[w - 1];
			double scale = 1.0 + fabs(q.a) + fabs(q.b);
			if (fabs(q.a - r.a) <= 4.0 * 2.220446049250313e-16 * scale &&
			    fabs(q.b - r.b) <= 4.0 * 2.220446049250313e-16 * scale)
				continue;
		}
		p->v[w++] = q;
	}
	if (w > 1) {
		V2 q = p->v[w - 1], r = p->v[0];
		double scale = 1.0 + fabs(q.a) + fabs(q.b);
		if (fabs(q.a - r.a) <= 4.0 * 2.220446049250313e-16 * scale &&
		    fabs(q.b - r.b) <= 4.0 * 2.220446049250313e-16 * scale)
			--w;
	}
	p->n = w;
}

/* Clip a convex polygon by one half plane (Sutherland-Hodgman). The
 * input polygon is bounded (a point, segment or area) and alive. */
static int poly_clip(const Poly *in, const Halfplane *h, Poly *out) {
	out->n = 0;
	out->dead = 0;
	if (!poly_grow(out, in->n + 2)) return 0;
	for (size_t i = 0; i < in->n; ++i) {
		V2 S = in->v[i];
		V2 E = in->v[(i + 1) % in->n];
		double fs = hp_value(h, S);
		double fe = hp_value(h, E);
		int sin = fs >= -h->tol;
		int ein = fe >= -h->tol;
		if (sin && ein) {
			out->v[out->n++] = E;
		} else if (sin && !ein) {
			double t = fs / (fs - fe);
			out->v[out->n++] = (V2){
				S.a + t * (E.a - S.a),
				S.b + t * (E.b - S.b)
			};
		} else if (!sin && ein) {
			double t = fs / (fs - fe);
			out->v[out->n++] = (V2){
				S.a + t * (E.a - S.a),
				S.b + t * (E.b - S.b)
			};
			out->v[out->n++] = E;
		}
	}
	poly_dedup(out);
	if (out->n == 0)
		poly_mark_dead(out);
	return 1;
}

/* Append the slab implied by one observation to a hypothesis polygon:
 * y-j <= a + x*b <= y+j. The first slab over the bare b-strip builds
 * its parallelogram directly, so no numerically huge coordinates ever
 * enter the clipping pipeline. */
static int add_slab(Poly *dst, const Poly *src,
                    const LTCClockConfig *cfg, long long x, ltc_off_t y) {
	if (src->dead) {
		poly_mark_dead(dst);
		return 1;
	}
	double j = (double)cfg->jitter;
	double xd = (double)x, yd = (double)y;
	/* A handful of ulps of the half-plane expression; well inside the
	 * interface output allowance at every supported magnitude. */
	double tol = 8.0 * 2.220446049250313e-16 *
	    (1.0 + fabs(yd) + j + fabs(xd) * cfg->max_samples_per_frame);
	Halfplane lo = { 1.0, xd, yd - j, tol };
	Halfplane hi = { -1.0, -xd, -yd - j, tol };

	if (src->n == 0) {
		double b0 = cfg->min_samples_per_frame;
		double b1 = cfg->max_samples_per_frame;
		if (!poly_grow(dst, 4)) return 0;
		dst->dead = 0;
		dst->n = 0;
		dst->v[dst->n++] = (V2){ yd - j - xd * b0, b0 };
		dst->v[dst->n++] = (V2){ yd - j - xd * b1, b1 };
		dst->v[dst->n++] = (V2){ yd + j - xd * b1, b1 };
		dst->v[dst->n++] = (V2){ yd + j - xd * b0, b0 };
		poly_dedup(dst);
		if (dst->n == 0) poly_mark_dead(dst);
		return 1;
	}

	Poly tmp = { 0, 0, 0, 0 };
	int ok = 0;
	if (!poly_clip(src, &lo, &tmp)) goto out;
	if (tmp.dead) {
		poly_mark_dead(dst);
		ok = 1;
		goto out;
	}
	if (!poly_clip(&tmp, &hi, dst)) goto out;
	ok = 1;
out:
	poly_free(&tmp);
	return ok;
}

/* ---- public API ----------------------------------------------------- */

LTCClock *ltc_clock_create(const LTCClockConfig *config) {
	if (!valid_config(config)) return NULL;
	LTCClock *ck = (LTCClock *)calloc(1, sizeof(LTCClock));
	if (!ck) return NULL;
	ck->cfg = *config;
	ck->obs = (ClockObs *)calloc(config->capacity, sizeof(ClockObs));
	ck->polys = (Poly *)calloc(config->capacity + 1, sizeof(Poly));
	if (!ck->obs || !ck->polys) {
		free(ck->obs);
		free(ck->polys);
		free(ck);
		return NULL;
	}
	ck->origin_ord = label_ordinal(&config->origin, config);
	poly_mark_universe(&ck->polys[0]);
	ck->nobs = 0;
	ck->have_last = 0;
	return ck;
}

void ltc_clock_free(LTCClock *clock) {
	if (!clock) return;
	for (size_t i = 0; i <= clock->cfg.capacity; ++i)
		poly_free(&clock->polys[i]);
	free(clock->polys);
	free(clock->obs);
	free(clock);
}

int ltc_clock_reset(LTCClock *clock, const LTCClockConfig *config) {
	if (!clock || !valid_config(config)) return LTC_CLOCK_INVALID;

	ClockObs *obs = (ClockObs *)calloc(config->capacity, sizeof(ClockObs));
	Poly *polys = (Poly *)calloc(config->capacity + 1, sizeof(Poly));
	if (!obs || !polys) {
		free(obs);
		free(polys);
		return LTC_CLOCK_INVALID;
	}
	poly_mark_universe(&polys[0]);

	for (size_t i = 0; i <= clock->cfg.capacity; ++i)
		poly_free(&clock->polys[i]);
	free(clock->polys);
	free(clock->obs);
	clock->polys = polys;
	clock->obs = obs;
	clock->cfg = *config;
	clock->origin_ord = label_ordinal(&config->origin, config);
	clock->nobs = 0;
	clock->have_last = 0;
	return LTC_CLOCK_OK;
}

int ltc_clock_add(LTCClock *clock, const LTCFrameExt *frame) {
	if (!clock || !frame) return LTC_CLOCK_INVALID;

	long long x;
	if (!resolve_label(clock, &frame->ltc, &x))
		return LTC_CLOCK_INVALID;
	ltc_off_t y = frame->off_start;
	if (y < -CLOCK_POS_LIMIT || y > CLOCK_POS_LIMIT)
		return LTC_CLOCK_INVALID;
	if (clock->have_last && y <= clock->last_y)
		return LTC_CLOCK_INVALID;
	if ((frame->reverse != 0) != (clock->cfg.direction == -1))
		return LTC_CLOCK_INVALID;
	if (clock->nobs >= clock->cfg.capacity)
		return LTC_CLOCK_FULL;

	size_t n = clock->nobs;
	Poly *cand = (Poly *)calloc(n + 2, sizeof(Poly));
	if (!cand) return LTC_CLOCK_INVALID;

	int any = 0;
	int ok = 1;
	/* Hypothesis omitting the new observation: previous full set. */
	if (!poly_copy(&cand[n], &clock->polys[n])) ok = 0;
	if (ok && !cand[n].dead) any = 1;
	for (size_t k = 0; k <= n && ok; ++k) {
		if (k == n) {
			/* Full set including the new observation. */
			if (!add_slab(&cand[n + 1], &clock->polys[n],
			              &clock->cfg, x, y))
				ok = 0;
			else if (!cand[n + 1].dead)
				any = 1;
		} else {
			/* Existing omission hypothesis gains the new slab. */
			if (!add_slab(&cand[k], &clock->polys[k],
			              &clock->cfg, x, y))
				ok = 0;
			else if (!cand[k].dead)
				any = 1;
		}
	}

	if (!ok || !any) {
		for (size_t k = 0; k < n + 2; ++k) poly_free(&cand[k]);
		free(cand);
		return ok ? LTC_CLOCK_CONFLICT : LTC_CLOCK_INVALID;
	}

	/* Commit: replace the hypothesis set. */
	for (size_t k = 0; k <= n; ++k) {
		poly_free(&clock->polys[k]);
		clock->polys[k] = cand[k];
	}
	clock->polys[n + 1] = cand[n + 1];
	free(cand);

	clock->obs[n].x = x;
	clock->obs[n].y = y;
	clock->nobs = n + 1;
	clock->last_y = y;
	clock->have_last = 1;
	return LTC_CLOCK_OK;
}

int ltc_clock_bounds(const LTCClock *clock, const LTCFrame *label,
                     double *lower, double *upper) {
	if (!clock || !label || !lower || !upper || lower == upper)
		return LTC_CLOCK_INVALID;
	if (clock->nobs < 4)
		return LTC_CLOCK_UNLOCKED;

	long long x;
	if (!resolve_label(clock, label, &x))
		return LTC_CLOCK_INVALID;

	int have = 0;
	double lo = 0.0, hi = 0.0;
	for (size_t k = 0; k <= clock->nobs; ++k) {
		const Poly *p = &clock->polys[k];
		for (size_t i = 0; i < p->n; ++i) {
			double v = p->v[i].a + (double)x * p->v[i].b;
			if (!have || v < lo) lo = v;
			if (!have || v > hi) hi = v;
			have = 1;
		}
	}
	/* add() rejects every append that would empty the union. */
	if (!have) return LTC_CLOCK_INVALID;
	*lower = lo;
	*upper = hi;
	return LTC_CLOCK_OK;
}

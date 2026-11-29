/** @file
 *
 * Implementation of the B-Spline intersection query declared in
 * tinyspline_intersect.h.
 *
 * Overview
 * --------
 * The original parameter domain of each input spline is decomposed into
 * maximal non-zero knot intervals ("spans").  Each span is a single
 * polynomial curve (a Bezier segment); it is cached as a power-basis
 * polynomial in a local parameter t in [0, 1].  Every reported parameter is
 * mapped back to the original knot values; local Bezier parameters never
 * leave this file.
 *
 * For every pair of spans the query first tests whether the two polynomial
 * pieces are algebraically identical under an affine reparametrization
 * u1 = a * u0 + b.  The test compares all power-basis coefficients (not
 * only samples, endpoints, or tangents) and therefore detects exact affine
 * coincidences.  Such a pair is reported as an overlap interval.  Isolated
 * intersections that do not lie on the affine correspondence are the
 * self-intersections of the common polynomial; they are computed
 * algebraically and reported separately.
 *
 * Span pairs that are not affine coincident are solved algebraically.  The
 * two scalar component equations f(u0, u1) = 0 are combined into the
 * resultant with respect to u1, a univariate polynomial whose real roots
 * contain every parameter value of the first curve that participates in an
 * intersection.  Its real roots are isolated by a derivative-based
 * subdivision (which also recovers multiple roots such as tangential
 * contacts).  For each root the common parameter value on the second curve
 * is recovered from the component equations and the candidate is verified in
 * full space against the spatial tolerance.
 *
 * A conservative oriented-box test is performed first on each span pair.
 * If the two curve pieces are provably farther apart than the spatial
 * tolerance, the pair is excluded without solving.  Boxes that cannot be
 * resolved (for instance degenerate or non-affinely coincident pieces) are
 * reported as pending parameter boxes; the result is then incomplete.
 */

#include "tinyspline_intersect.h"

#include <stdlib.h>
#include <string.h>
#include <math.h>

#define TSINT_MAXDEPTH 64
#define TSINT_IDENT_TOL 1e-9
#define TSINT_LINE_TOL 1e-8
#define TSINT_MAXDEG 18
#define TSINT_ZERO_TOL 1e-11
#define TSINT_COMP_TOL 1e-11

/* ------------------------------------------------------------------------- */
/* Small helpers                                                             */
/* ------------------------------------------------------------------------- */

static double tsint_abs(double x) { return x < 0.0 ? -x : x; }

static double tsint_min(double a, double b) { return a < b ? a : b; }

static double tsint_max(double a, double b) { return a > b ? a : b; }

/* Real cube root (C89 has no cbrt). */
static double tsint_cbrt(double x)
{
	if (x < 0.0) return -tsint_cbrt(-x);
	if (x == 0.0) return 0.0;
	return (double) pow(x, 1.0 / 3.0);
}

static int tsint_set_status(tsStatus *status, tsError code,
                            const char *msg)
{
	if (status != NULL) {
		status->code = code;
		if (msg != NULL) {
			strncpy(status->message, msg,
			        sizeof(status->message) - 1);
			status->message[sizeof(status->message) - 1] =
				'\0';
		} else {
			status->message[0] = '\0';
		}
	}
	return (int) code;
}

static int tsint_is_finite(double x)
{
	return (x == x) && (x - x == 0.0);
}

/* ------------------------------------------------------------------------- */
/* Univariate polynomials (degree <= TSINT_MAXDEG)                           */
/* ------------------------------------------------------------------------- */

typedef struct
{
	int n;                  /**< Degree; -1 for the zero polynomial. */
	double c[TSINT_MAXDEG + 1];
} Poly;

static void tsint_poly_zero(Poly *p)
{
	int i;
	p->n = -1;
	for (i = 0; i <= TSINT_MAXDEG; i++) p->c[i] = 0.0;
}

static void tsint_poly_trim(Poly *p)
{
	double scale = 0.0;
	int i;
	for (i = 0; i <= p->n; i++)
		if (tsint_abs(p->c[i]) > scale) scale = tsint_abs(p->c[i]);
	if (scale == 0.0) {
		p->n = -1;
		for (i = 0; i <= TSINT_MAXDEG; i++) p->c[i] = 0.0;
		return;
	}
	while (p->n > 0 && tsint_abs(p->c[p->n]) <= 1e-14 * scale)
		p->n--;
}

static Poly tsint_poly_const(double v)
{
	Poly p;
	tsint_poly_zero(&p);
	p.n = 0;
	p.c[0] = v;
	return p;
}

static Poly tsint_poly_add(const Poly *a, const Poly *b)
{
	Poly r;
	int i;
	tsint_poly_zero(&r);
	r.n = a->n > b->n ? a->n : b->n;
	for (i = 0; i <= r.n; i++) {
		double av = (i <= a->n) ? a->c[i] : 0.0;
		double bv = (i <= b->n) ? b->c[i] : 0.0;
		r.c[i] = av + bv;
	}
	tsint_poly_trim(&r);
	return r;
}

static Poly tsint_poly_mul(const Poly *a, const Poly *b)
{
	Poly r;
	int i, j;
	tsint_poly_zero(&r);
	if (a->n < 0 || b->n < 0) return r;
	r.n = a->n + b->n;
	if (r.n > TSINT_MAXDEG) r.n = TSINT_MAXDEG;
	for (i = 0; i <= a->n && i <= r.n; i++)
		for (j = 0; j <= b->n && i + j <= r.n; j++)
			r.c[i + j] += a->c[i] * b->c[j];
	tsint_poly_trim(&r);
	return r;
}

static double tsint_poly_eval(const Poly *p, double x)
{
	double v = 0.0;
	int i;
	if (p->n < 0) return 0.0;
	for (i = p->n; i >= 0; i--) v = v * x + p->c[i];
	return v;
}

static Poly tsint_poly_deriv(const Poly *p)
{
	Poly d;
	int i;
	tsint_poly_zero(&d);
	if (p->n <= 0) return d;
	d.n = p->n - 1;
	for (i = 1; i <= p->n; i++) d.c[i - 1] = p->c[i] * (double) i;
	tsint_poly_trim(&d);
	return d;
}

/* ------------------------------------------------------------------------- */
/* Real root isolation (derivative based)                                    */
/* ------------------------------------------------------------------------- */

static double tsint_poly_scale(const Poly *p)
{
	double s = 0.0;
	int i;
	for (i = 0; i <= p->n; i++)
		if (tsint_abs(p->c[i]) > s) s = tsint_abs(p->c[i]);
	return s;
}

/* True if x is within the near-zero environment of the polynomial. */
static int tsint_poly_is_zero_at(const Poly *p, double x)
{
	double v = tsint_poly_eval(p, x);
	double scale = tsint_poly_scale(p);
	return tsint_abs(v) <= TSINT_ZERO_TOL * (scale + 1.0);
}

static int tsint_root_push(double *roots, int *num, int max, double r)
{
	int i;
	for (i = 0; i < *num; i++)
		if (tsint_abs(roots[i] - r) <=
		    1e-10 * (1.0 + tsint_abs(r)))
			return 1;
	if (*num >= max) return 1;
	roots[*num] = r;
	(*num)++;
	return 0;
}

/* Bisection for a bracket (f(lo), f(hi) strictly opposite in sign).  Stops
 * when the interval is below the parameter resolution or the polynomial
 * value reaches the near-zero environment. */
static double tsint_bisect(const Poly *p, double lo, double hi, int depth)
{
	double flo = tsint_poly_eval(p, lo);
	double scale = tsint_poly_scale(p);
	double zero = TSINT_ZERO_TOL * (scale + 1.0);
	int i;
	for (i = 0; i < 200 && i < 2 * depth + 200; i++) {
		double mid = 0.5 * (lo + hi);
		double fmid;
		if (hi - lo <= 1e-14 * (1.0 + tsint_abs(lo))) break;
		if (!(mid > lo) || !(mid < hi)) break;
		fmid = tsint_poly_eval(p, mid);
		if (tsint_abs(fmid) <= zero) return mid;
		if ((flo < 0.0 && fmid > 0.0) ||
		    (flo > 0.0 && fmid < 0.0)) {
			hi = mid;
		} else {
			lo = mid; flo = fmid;
		}
	}
	return 0.5 * (lo + hi);
}

/* Isolates the real roots of p within [lo, hi].  Returns the number of roots
 * stored (at most max).  `unresolved` is set to 1 if a multiple root or a
 * near-degenerate case could not be certified. */
static int tsint_poly_roots(const Poly *p, double lo, double hi,
                            double *roots, int max, int *unresolved,
                            int depth)
{
	Poly dp;
	int num = 0, i;
	int ncrit;
	double crit[TSINT_MAXDEG + 1];
	double pts[TSINT_MAXDEG + 3];
	double vals[TSINT_MAXDEG + 3];
	int npts = 0;

	if (p->n < 0 || max <= 0) return 0;
	if (p->n == 0) return 0;
	if (p->n == 1) {
		if (tsint_abs(p->c[1]) <= 1e-300) {
			if (tsint_poly_is_zero_at(p, 0.5 * (lo + hi)))
				*unresolved = 1;
			return 0;
		}
		{
			double r = -p->c[0] / p->c[1];
			if (r >= lo - 1e-12 && r <= hi + 1e-12) {
				if (r < lo) r = lo;
				if (r > hi) r = hi;
				tsint_root_push(roots, &num, max, r);
			}
		}
		return num;
	}

	if (depth >= TSINT_MAXDEPTH) {
		if (tsint_poly_is_zero_at(p, lo) ||
		    tsint_poly_is_zero_at(p, hi))
			*unresolved = 1;
		return num;
	}

	dp = tsint_poly_deriv(p);
	ncrit = tsint_poly_roots(&dp, lo, hi, crit,
	                         TSINT_MAXDEG + 1, unresolved, depth + 1);

	/* Assemble the ordered list of station points. */
	pts[npts++] = lo;
	for (i = 0; i < ncrit; i++) {
		if (crit[i] > lo + 1e-14 * (1.0 + tsint_abs(lo)) &&
		    crit[i] < hi - 1e-14 * (1.0 + tsint_abs(hi)))
			pts[npts++] = crit[i];
	}
	pts[npts++] = hi;

	/* Multiple roots at station points. */
	for (i = 0; i < npts; i++) {
		if (tsint_poly_is_zero_at(p, pts[i])) {
			/* Endpoints are roots only if truly zero; an
			 * endpoint value that merely lies in the
			 * environment is not certified. */
			if (i == 0 || i == npts - 1) {
				double v = tsint_poly_eval(p, pts[i]);
				double scale = tsint_poly_scale(p);
				if (tsint_abs(v) <= 1e-12 * (scale + 1.0))
					tsint_root_push(roots, &num, max,
					                pts[i]);
			} else {
				tsint_root_push(roots, &num, max, pts[i]);
			}
		}
	}

	/* Simple roots bracketed between consecutive station points. */
	for (i = 0; i < npts; i++) vals[i] = tsint_poly_eval(p, pts[i]);
	for (i = 0; i + 1 < npts; i++) {
		double a = pts[i], b = pts[i + 1];
		double va = vals[i], vb = vals[i + 1];
		if (tsint_poly_is_zero_at(p, a) ||
		    tsint_poly_is_zero_at(p, b))
			continue;
		if (va * vb < 0.0) {
			double r = tsint_bisect(p, a, b, depth);
			tsint_root_push(roots, &num, max, r);
		}
	}
	return num;
}

/* ------------------------------------------------------------------------- */
/* Cached span (one polynomial knot interval)                                */
/* ------------------------------------------------------------------------- */

typedef struct
{
	size_t left;      /**< Index of the left knot of the interval. */
	tsReal lo;        /**< Left knot value (original parameter). */
	tsReal hi;        /**< Right knot value (original parameter). */
	tsReal width;     /**< hi - lo. */
	int degree;       /**< Effective degree (0..3). */
	int constant;     /**< 1 if the effective degree is 0. */
	double pw[4][3];  /**< Power coefficients in local t in [0, 1]. */
} Span;

typedef struct
{
	Span *array;
	size_t num;
	size_t cap;
} SpanVec;

static void tsint_spanvec_free(SpanVec *vec)
{
	free(vec->array);
	vec->array = NULL;
	vec->num = vec->cap = 0;
}

static int tsint_spanvec_push(SpanVec *vec, const Span *span)
{
	if (vec->num == vec->cap) {
		size_t ncap = vec->cap ? 2 * vec->cap : 8;
		Span *tmp = (Span *) realloc(vec->array,
		                             ncap * sizeof(Span));
		if (tmp == NULL) return 0;
		vec->array = tmp;
		vec->cap = ncap;
	}
	vec->array[vec->num++] = *span;
	return 1;
}

/* Binomial coefficients for degree <= 3. */
static double tsint_binom(int n, int k)
{
	static const double values[4][4] = {
		{1, 0, 0, 0},
		{1, 1, 0, 0},
		{1, 2, 1, 0},
		{1, 3, 3, 1}
	};
	if (n < 0 || n > 3 || k < 0 || k > n) return 0.0;
	return values[n][k];
}

static void tsint_span_eval(const Span *span, size_t dim, double t,
                            double out[3])
{
	int k;
	size_t d;
	if (span->degree == 0) {
		for (d = 0; d < dim; d++) out[d] = span->pw[0][d];
		return;
	}
	for (d = 0; d < dim; d++)
		out[d] = span->pw[span->degree][d];
	for (k = span->degree - 1; k >= 0; k--) {
		for (d = 0; d < dim; d++)
			out[d] = out[d] * t + span->pw[k][d];
	}
}

/* ------------------------------------------------------------------------- */
/* Building the span cache from a spline                                     */
/* ------------------------------------------------------------------------- */

static int tsint_collect_spans(const tsBSpline *spline, size_t dim,
                               SpanVec *out, tsStatus *status)
{
	const size_t deg = ts_bspline_degree(spline);
	const size_t order = ts_bspline_order(spline);
	const size_t num_knots = ts_bspline_num_knots(spline);
	const tsReal *knots = ts_bspline_knots_ptr(spline);
	size_t k;

	for (k = deg; k + 1 < num_knots; k++) {
		tsBSpline sub = ts_bspline_init();
		tsBSpline bez = ts_bspline_init();
		const tsReal *ctrl;
		size_t num_ctrl;
		size_t i;
		int p;
		size_t d;
		double maxabs = 0.0;
		double deg_eps;
		Span span;

		if (!(knots[k + 1] > knots[k]))
			continue; /* zero-width interval (full multiplicity) */

		if (ts_bspline_sub_spline(spline, knots[k], knots[k + 1],
		                          &sub, status) != TS_SUCCESS) {
			ts_bspline_free(&sub);
			ts_bspline_free(&bez);
			return 0;
		}
		if (ts_bspline_to_beziers(&sub, &bez, status) != TS_SUCCESS) {
			ts_bspline_free(&sub);
			ts_bspline_free(&bez);
			return 0;
		}
		num_ctrl = ts_bspline_num_control_points(&bez);
		if (num_ctrl != order ||
		    ts_bspline_dimension(&bez) != dim) {
			ts_bspline_free(&sub);
			ts_bspline_free(&bez);
			tsint_set_status(status, TS_NO_RESULT,
			                 "unsupported span decomposition");
			return 0;
		}

		ctrl = ts_bspline_control_points_ptr(&bez);
		p = (int) deg;
		memset(span.pw, 0, sizeof(span.pw));
		for (i = 0; i <= (size_t) p; i++) {
			size_t j;
			for (j = 0; j <= i; j++) {
				double coeff;
				/* Coefficient of t^i in B_{j,p}(t). */
				coeff = tsint_binom(p, (int) j) *
				        tsint_binom((int) (p - j),
				                    (int) (i - j));
				if (((i - j) & 1u) != 0) coeff = -coeff;
				for (d = 0; d < dim; d++) {
					double v = ctrl[j * dim + d];
					span.pw[i][d] += coeff * v;
					if (tsint_abs(v) > maxabs)
						maxabs = tsint_abs(v);
				}
			}
		}
		ts_bspline_free(&sub);
		ts_bspline_free(&bez);

		deg_eps = 1e-9 * tsint_max(1.0, maxabs);
		span.degree = 0;
		for (p = (int) deg; p >= 1; p--) {
			double n = (double) sqrt(
				span.pw[p][0] * span.pw[p][0] +
				(dim > 1 ? span.pw[p][1] * span.pw[p][1] : 0.0) +
				(dim > 2 ? span.pw[p][2] * span.pw[p][2] : 0.0));
			if (n > deg_eps) { span.degree = p; break; }
		}
		for (p = span.degree + 1; p <= 3; p++)
			for (d = 0; d < 3; d++) span.pw[p][d] = 0.0;
		span.constant = span.degree == 0;
		span.left = k;
		span.lo = knots[k];
		span.hi = knots[k + 1];
		span.width = span.hi - span.lo;
		if (!tsint_spanvec_push(out, &span)) {
			tsint_set_status(status, TS_MALLOC, "out of memory");
			return 0;
		}
	}
	return 1;
}

/* ------------------------------------------------------------------------- */
/* Affine coincidence detection                                              */
/* ------------------------------------------------------------------------- */

/* Checks whether A = lambda * B for the given vectors. */
static int tsint_parallel(const double *A, const double *B, size_t dim,
                          double *lambda)
{
	size_t d, idx = 0;
	double best = -1.0;
	double lam, res = 0.0;
	for (d = 0; d < dim; d++) {
		double a = tsint_abs(B[d]);
		if (a > best) { best = a; idx = d; }
	}
	if (best <= 0.0) return 0;
	lam = A[idx] / B[idx];
	for (d = 0; d < dim; d++) {
		double v = tsint_abs(A[d] - lam * B[d]);
		if (v > res) res = v;
	}
	if (res > TSINT_IDENT_TOL * tsint_max(1.0, tsint_abs(lam)))
		return 0;
	*lambda = lam;
	return 1;
}

/* Verifies C_b(alpha * t + beta) == C_a(t) for all power coefficients. */
static int tsint_identity_holds(const Span *a, const Span *b, size_t dim,
                                double alpha, double beta)
{
	const int p = a->degree;
	int j, k;
	size_t d;
	if (b->degree != p) return 0;
	for (j = 0; j <= p; j++) {
		double coeff[3] = {0.0, 0.0, 0.0};
		for (k = j; k <= p; k++) {
			double c = tsint_binom(k, j) *
			           (double) pow(alpha, (double) j) *
			           (double) pow(beta, (double) (k - j));
			for (d = 0; d < dim; d++)
				coeff[d] += b->pw[k][d] * c;
		}
		for (d = 0; d < dim; d++) {
			double diff = tsint_abs(coeff[d] - a->pw[j][d]);
			if (diff > TSINT_IDENT_TOL)
				return 0;
		}
	}
	return 1;
}

/* Finds up to two affine maps (alpha, beta) with
 * C_b(alpha * t + beta) = C_a(t).  Returns the number of maps found. */
static int tsint_find_affine_maps(const Span *a, const Span *b, size_t dim,
                                  double alpha_out[2], double beta_out[2])
{
	const int p = a->degree;
	int count = 0;
	double lambda;
	double alphas[2];
	int num_alpha = 0;
	int ai;

	if (p < 1 || b->degree != p) return 0;
	if (!tsint_parallel(a->pw[p], b->pw[p], dim, &lambda))
		return 0;
	if (p & 1) {
		if (lambda == 0.0) return 0;
		alphas[num_alpha++] = (double) tsint_cbrt(lambda);
	} else {
		if (lambda < 0.0) lambda = 0.0;
		alphas[num_alpha++] = (double) sqrt(lambda);
		if (lambda > 0.0)
			alphas[num_alpha++] = -(double) sqrt(lambda);
	}

	for (ai = 0; ai < num_alpha; ai++) {
		double alpha = alphas[ai];
		double beta = 0.0;
		if (alpha == 0.0) continue;
		if (p == 1) {
			double W[3], lam2;
			size_t d;
			for (d = 0; d < dim; d++)
				W[d] = a->pw[0][d] - b->pw[0][d];
			if (!tsint_parallel(W, b->pw[1], dim, &lam2)) continue;
			beta = lam2;
		} else {
			double W[3], lam2;
			size_t d;
			double ap = (double) pow(alpha, (double) (p - 1));
			for (d = 0; d < dim; d++)
				W[d] = a->pw[p - 1][d] -
				       ap * b->pw[p - 1][d];
			if (!tsint_parallel(W, b->pw[p], dim, &lam2)) continue;
			if (p == 2)
				beta = lam2 / (2.0 * alpha);
			else
				beta = lam2 / (3.0 * alpha * alpha);
		}
		if (tsint_identity_holds(a, b, dim, alpha, beta)) {
			alpha_out[count] = alpha;
			beta_out[count] = beta;
			count++;
			if (count == 2) break;
		}
	}
	return count;
}

/* ------------------------------------------------------------------------- */
/* Self-intersections of a cubic span (local parameter t in [0, 1])          */
/* ------------------------------------------------------------------------- */

/* Returns the number of distinct parameter pairs (ta, tb) with
 * ta != tb and C(ta) = C(tb) for an effective cubic span.
 *
 *     C(b) - C(a) = (b - a) * H,
 *     H = c1 + s*c2 + (s^2 - q)*c3 = 0,   s = a + b, q = a * b.
 *
 * H can only vanish if c1 lies in the plane spanned by c2 and c3. */
static int tsint_self_intersections(const Span *s, size_t dim,
                                    double ta_out[2], double tb_out[2])
{
	double c1[3], c2[3], c3[3];
	double n2[3], n3[3];
	double nrm3;
	double c1_n2, c1_n3, c2_n3, c3_n2;
	double c1_norm, c2_norm, c3_norm, plane_resid;
	double S, Q, disc;
	size_t d;

	if (s->degree != 3) return 0;
	for (d = 0; d < dim; d++) {
		c1[d] = s->pw[1][d];
		c2[d] = s->pw[2][d];
		c3[d] = s->pw[3][d];
	}
	c1_norm = (double) sqrt(c1[0]*c1[0] + c1[1]*c1[1] + c1[2]*c1[2]);
	c2_norm = (double) sqrt(c2[0]*c2[0] + c2[1]*c2[1] + c2[2]*c2[2]);
	c3_norm = (double) sqrt(c3[0]*c3[0] + c3[1]*c3[1] + c3[2]*c3[2]);
	if (c2_norm < 1e-300 || c3_norm < 1e-300) return 0;

	/* Normal of the plane spanned by c2 and c3. */
	{
		double nrmv[3];
		nrmv[0] = c2[1]*c3[2] - c2[2]*c3[1];
		nrmv[1] = c2[2]*c3[0] - c2[0]*c3[2];
		nrmv[2] = c2[0]*c3[1] - c2[1]*c3[0];
		nrm3 = (double) sqrt(nrmv[0]*nrmv[0] + nrmv[1]*nrmv[1] +
		                     nrmv[2]*nrmv[2]);
		if (nrm3 <= 1e-9 * c2_norm * c3_norm) {
			/* c2 and c3 are parallel: degenerates to a straight
			 * line, which has no isolated self-intersection. */
			return 0;
		}
		/* c1 must lie in span(c2, c3). */
		plane_resid = tsint_abs(c1[0]*nrmv[0] + c1[1]*nrmv[1] +
		                        c1[2]*nrmv[2]) /
		              (c2_norm * c3_norm);
		if (plane_resid > 1e-9 * (1.0 + c1_norm))
			return 0;
		/* In-plane basis (n2, n3) chosen so that a*b+c*d
		 * (normalized) coordinates are used. */
	}

	/* Decompose in the plane using the (non-orthogonal) basis c2, c3.
	 * H = c1 + s*c2 + (s^2-q)*c3 = 0.  Solving in the c2/c3
	 * coordinates: the c3 coefficient relations use the projection onto
	 * the normal of c2. */
	for (d = 0; d < dim; d++)
		n3[d] = c2[d] - (c2[0]*c3[0] + c2[1]*c3[1] + c2[2]*c3[2]) /
		        (c3_norm * c3_norm) * c3[d];
	nrm3 = (double) sqrt(n3[0]*n3[0] + n3[1]*n3[1] + n3[2]*n3[2]);
	if (nrm3 <= 1e-9 * c2_norm) return 0;
	for (d = 0; d < dim; d++)
		n2[d] = c3[d] - (c3[0]*c2[0] + c3[1]*c2[1] + c3[2]*c2[2]) /
		        (c2_norm * c2_norm) * c2[d];
	c1_n2 = c1[0]*n2[0] + c1[1]*n2[1] + c1[2]*n2[2];
	c1_n3 = c1[0]*n3[0] + c1[1]*n3[1] + c1[2]*n3[2];
	c2_n3 = c2[0]*n3[0] + c2[1]*n3[1] + c2[2]*n3[2];
	c3_n2 = c3[0]*n2[0] + c3[1]*n2[1] + c3[2]*n2[2];
	if (tsint_abs(c2_n3) < 1e-14 * c2_norm * nrm3 ||
	    tsint_abs(c3_n2) < 1e-14 * c3_norm * c2_norm)
		return 0;
	S = -c1_n3 / c2_n3;
	Q = S * S + c1_n2 / c3_n2;

	disc = S * S - 4.0 * Q;
	if (disc < -1e-10 * tsint_max(1.0, S * S)) return 0;
	if (disc < 0.0) disc = 0.0;
	disc = (double) sqrt(disc);
	tb_out[0] = (S + disc) / 2.0;
	ta_out[0] = (S - disc) / 2.0;
	if (tsint_abs(tb_out[0] - ta_out[0]) <= 1e-9) return 0;
	if (ta_out[0] > tb_out[0]) {
		double tmp = ta_out[0]; ta_out[0] = tb_out[0];
		tb_out[0] = tmp;
	}
	return 1;
}

/* ------------------------------------------------------------------------- */
/* Result containers                                                         */
/* ------------------------------------------------------------------------- */

typedef struct
{
	tsIntersectionPoint *array;
	size_t num;
	size_t cap;
} PointVec;

typedef struct
{
	tsIntersectionOverlap *array;
	size_t num;
	size_t cap;
} OverlapVec;

typedef struct
{
	tsIntersectionPending *array;
	size_t num;
	size_t cap;
} PendingVec;

static int tsint_point_push(PointVec *vec, const tsIntersectionPoint *p)
{
	if (vec->num == vec->cap) {
		size_t ncap = vec->cap ? 2 * vec->cap : 8;
		tsIntersectionPoint *tmp = (tsIntersectionPoint *)
			realloc(vec->array, ncap * sizeof(tsIntersectionPoint));
		if (tmp == NULL) return 0;
		vec->array = tmp; vec->cap = ncap;
	}
	vec->array[vec->num++] = *p;
	return 1;
}

static int tsint_overlap_push(OverlapVec *vec,
                              const tsIntersectionOverlap *o)
{
	if (vec->num == vec->cap) {
		size_t ncap = vec->cap ? 2 * vec->cap : 8;
		tsIntersectionOverlap *tmp = (tsIntersectionOverlap *)
			realloc(vec->array,
			        ncap * sizeof(tsIntersectionOverlap));
		if (tmp == NULL) return 0;
		vec->array = tmp; vec->cap = ncap;
	}
	vec->array[vec->num++] = *o;
	return 1;
}

static int tsint_pending_push(PendingVec *vec,
                              const tsIntersectionPending *p)
{
	if (vec->num == vec->cap) {
		size_t ncap = vec->cap ? 2 * vec->cap : 8;
		tsIntersectionPending *tmp = (tsIntersectionPending *)
			realloc(vec->array,
			        ncap * sizeof(tsIntersectionPending));
		if (tmp == NULL) return 0;
		vec->array = tmp; vec->cap = ncap;
	}
	vec->array[vec->num++] = *p;
	return 1;
}

/* ------------------------------------------------------------------------- */
/* Coupling numbers of degree <= 3 (for the power-basis resultant)           */
/* ------------------------------------------------------------------------- */

/* C0 component polynomial in s, restricted to [0,1]. */
static Poly tsint_span_comp_s(const Span *s, size_t comp)
{
	Poly p;
	int i;
	tsint_poly_zero(&p);
	p.n = s->degree;
	for (i = 0; i <= s->degree; i++) p.c[i] = s->pw[i][comp];
	tsint_poly_trim(&p);
	return p;
}

/* Determinant of an n x n matrix of polynomials (Laplace expansion along
 * the first row).  The sign of each cofactor is (-1)^col regardless of
 * whether the entry is zero. */
static Poly tsint_poly_det(Poly *mat, int n)
{
	Poly result;
	int col, r, c;
	if (n <= 0) return tsint_poly_const(1.0);
	if (n == 1) return mat[0];
	tsint_poly_zero(&result);
	for (col = 0; col < n; col++) {
		Poly minor[(TSINT_MAXDEG + 1) * (TSINT_MAXDEG + 1)];
		Poly sub, term;
		int mc = 0;
		if (mat[col].n < 0) continue; /* zero entry */
		for (r = 1; r < n; r++)
			for (c = 0; c < n; c++)
				if (c != col) minor[mc++] = mat[r * n + c];
		sub = tsint_poly_det(minor, n - 1);
		term = tsint_poly_mul(&mat[col], &sub);
		if ((col & 1) != 0) {
			Poly neg = tsint_poly_const(-1.0);
			term = tsint_poly_mul(&neg, &term);
		}
		result = tsint_poly_add(&result, &term);
	}
	return result;
}

/* Resultant with respect to t of  fx = sum a_k(s) t^k  and
 * fy = sum b_k(s) t^k.  m and n are the effective t-degrees. */
static Poly tsint_resultant(const Poly *a, int m, const Poly *b, int n)
{
	int size, i, j, r, c;
	Poly *mat;

	if (m == 0 && n == 0) {
		/* Both constant in t.  A common root in t exists for every s
		 * with a0 == b0 == 0.  Return the zero polynomial so that
		 * the caller falls back to the degenerate handling. */
		return tsint_poly_const(1.0);
	}
	if (m == 0) {
		Poly res = tsint_poly_const(1.0);
		for (i = 0; i < n; i++)
			res = tsint_poly_mul(&res, &a[0]);
		return res;
	}
	if (n == 0) {
		Poly res = tsint_poly_const(1.0);
		for (i = 0; i < m; i++)
			res = tsint_poly_mul(&res, &b[0]);
		return res;
	}

	size = m + n;
	mat = (Poly *) malloc(sizeof(Poly) * (size_t) size * size);
	if (mat == NULL) return tsint_poly_const(1.0);
	for (i = 0; i < size * size; i++) tsint_poly_zero(&mat[i]);

	for (r = 0; r < n; r++) {
		for (j = 0; j <= m; j++)
			mat[r * size + (r + j)] = a[m - j];
	}
	for (r = 0; r < m; r++) {
		for (j = 0; j <= n; j++)
			mat[(n + r) * size + (r + j)] = b[n - j];
	}
	{
		Poly res = tsint_poly_det(mat, size);
		free(mat);
		return res;
	}
	(void) c;
}

/* ------------------------------------------------------------------------- */
/* Oriented-box exclusion                                                    */
/* ------------------------------------------------------------------------- */

static double tsint_taylor(const Span *s, size_t dim, double c, int k,
                           const double *axis)
{
	/* Projection of the k-th Taylor coefficient about c onto axis. */
	double sum = 0.0;
	int i;
	for (i = k; i <= s->degree; i++) {
		double factor = tsint_binom(i, k) *
		                (double) pow(c, (double) (i - k));
		double proj = 0.0;
		size_t d;
		for (d = 0; d < dim; d++)
			proj += s->pw[i][d] * axis[d];
		sum += proj * factor;
	}
	return sum;
}

/* Half-extent of the projected curve over [c-d, c+d]. */
static double tsint_extent(const Span *s, size_t dim, double c, double d,
                           const double *axis)
{
	double sum = 0.0, dd = 1.0;
	int k;
	for (k = 1; k <= s->degree; k++) {
		dd *= d;
		sum += tsint_abs(tsint_taylor(s, dim, c, k, axis)) * dd;
	}
	return sum;
}

/* Conservative test: are the two whole pieces farther apart than tau?
 *
 * A separating axis is a direction u for which the projections of the two
 * whole curve pieces onto u do not overlap by more than tau.  We test the
 * midpoint tangent of each piece plus the world axes.  The projection
 * extents are bounded by the Taylor expansion of the power-basis
 * polynomials, which is a rigorous sup bound for the declared parameter
 * box [0,1]. */
static int tsint_whole_separated(const Span *s0, const Span *s1,
                                 size_t dim, double tau)
{
	double c0[3], c1[3], delta[3];
	double axes[8][3];
	int naxes = 0, a;
	size_t d;
	const double t0c = 0.5, t1c = 0.5;

	tsint_span_eval(s0, dim, t0c, c0);
	tsint_span_eval(s1, dim, t1c, c1);
	for (d = 0; d < dim; d++) delta[d] = c1[d] - c0[d];

	/* Tangent directions at the midpoints (falling back to the first
	 * world axis for zero velocity). */
	{
		const Span *pieces[2];
		int p;
		pieces[0] = s0;
		pieces[1] = s1;
		for (p = 0; p < 2; p++) {
			const Span *s = pieces[p];
			double t = (p == 0) ? t0c : t1c;
			double der[3] = {0.0, 0.0, 0.0};
			double len = 0.0;
			int k;
			for (k = 1; k <= s->degree; k++)
				for (d = 0; d < dim; d++)
					der[d] += (double) k * s->pw[k][d] *
					          (double) pow(t,
					                       (double) (k - 1));
			for (d = 0; d < dim; d++) len += der[d] * der[d];
			len = (double) sqrt(len);
			if (len < 1e-12) {
				der[0] = 0.0; der[1] = 0.0; der[2] = 0.0;
				der[0] = 1.0;
				len = 1.0;
			}
			if (naxes < 8) {
				for (d = 0; d < dim; d++)
					axes[naxes][d] = der[d] / len;
				for (d = dim; d < 3; d++)
					axes[naxes][d] = 0.0;
				naxes++;
			}
		}
	}
	/* World axes for the remaining dimensions. */
	for (d = 0; d < dim && naxes < 8; d++) {
		size_t e;
		for (e = 0; e < 3; e++) axes[naxes][e] = 0.0;
		axes[naxes][d] = 1.0;
		naxes++;
	}

	for (a = 0; a < naxes; a++) {
		const double *ax = axes[a];
		double proj = 0.0;
		for (d = 0; d < dim; d++) proj += delta[d] * ax[d];
		proj = tsint_abs(proj);
		if (proj > tsint_extent(s0, dim, t0c, 0.5, ax) +
		            tsint_extent(s1, dim, t1c, 0.5, ax) + tau)
			return 1;
	}
	return 0;
}

/* ------------------------------------------------------------------------- */
/* Span-pair solver                                                          */
/* ------------------------------------------------------------------------- */

typedef struct
{
	const SpanVec *spans0;
	const SpanVec *spans1;
	size_t dim;
	tsReal tau;
	tsReal ptol0;
	tsReal ptol1;
	size_t budget;
	size_t num_boxes;
	int truncated;
	size_t last_i, last_j;
	int have_last;
	PointVec points;
	OverlapVec overlaps;
	PendingVec pending;
	int oom;
} Context;

static void tsint_add_root_local(Context *ctx, size_t i, size_t j,
                                 double t0, double t1)
{
	const Span *s0 = &ctx->spans0->array[i];
	const Span *s1 = &ctx->spans1->array[j];
	tsIntersectionPoint p;
	double pos0[3], pos1[3];
	size_t d;
	double u0, u1;
	double dist = 0.0;

	if (t0 < 0.0) t0 = 0.0;
	if (t0 > 1.0) t0 = 1.0;
	if (t1 < 0.0) t1 = 0.0;
	if (t1 > 1.0) t1 = 1.0;
	u0 = (double) s0->lo + (double) s0->width * t0;
	u1 = (double) s1->lo + (double) s1->width * t1;

	tsint_span_eval(s0, ctx->dim, t0, pos0);
	tsint_span_eval(s1, ctx->dim, t1, pos1);
	for (d = 0; d < ctx->dim; d++)
		dist += (pos0[d] - pos1[d]) * (pos0[d] - pos1[d]);
	dist = (double) sqrt(dist);
	if (dist > (double) ctx->tau)
		return;

	memset(&p, 0, sizeof(p));
	p.span0 = s0->left;
	p.span1 = s1->left;
	p.u0 = (tsReal) u0;
	p.u1 = (tsReal) u1;
	p.u0_min = (tsReal) u0;
	p.u0_max = (tsReal) u0;
	p.u1_min = (tsReal) u1;
	p.u1_max = (tsReal) u1;
	for (d = 0; d < 3; d++) p.position[d] = 0.0;
	for (d = 0; d < ctx->dim; d++)
		p.position[d] = (tsReal) (0.5 * (pos0[d] + pos1[d]));
	if (!tsint_point_push(&ctx->points, &p)) ctx->oom = 1;
}

static void tsint_add_pending_span(Context *ctx, size_t i, size_t j)
{
	const Span *s0 = &ctx->spans0->array[i];
	const Span *s1 = &ctx->spans1->array[j];
	tsIntersectionPending p;
	memset(&p, 0, sizeof(p));
	p.span0 = s0->left;
	p.span1 = s1->left;
	p.u0_min = s0->lo;
	p.u0_max = s0->hi;
	p.u1_min = s1->lo;
	p.u1_max = s1->hi;
	if (!tsint_pending_push(&ctx->pending, &p)) ctx->oom = 1;
}

static void tsint_add_overlap(Context *ctx, size_t i, size_t j,
                              double alpha, double beta)
{
	const Span *s0 = &ctx->spans0->array[i];
	const Span *s1 = &ctx->spans1->array[j];
	double pre0, pre1, t0lo, t0hi;
	double u0min, u0max, u1a, u1b;
	double a_u, b_u;
	tsIntersectionOverlap o;

	if (alpha > 0.0) {
		pre0 = (0.0 - beta) / alpha;
		pre1 = (1.0 - beta) / alpha;
	} else {
		pre0 = (1.0 - beta) / alpha;
		pre1 = (0.0 - beta) / alpha;
	}
	t0lo = tsint_max(0.0, pre0);
	t0hi = tsint_min(1.0, pre1);
	if (!(t0hi - t0lo > 1e-11))
		return;

	u0min = (double) s0->lo + (double) s0->width * t0lo;
	u0max = (double) s0->lo + (double) s0->width * t0hi;
	u1a = (double) s1->lo + (double) s1->width * (alpha * t0lo + beta);
	u1b = (double) s1->lo + (double) s1->width * (alpha * t0hi + beta);

	a_u = alpha * (double) s1->width / (double) s0->width;
	b_u = (double) s1->lo + beta * (double) s1->width
	      - a_u * (double) s0->lo;

	memset(&o, 0, sizeof(o));
	o.span0 = s0->left;
	o.span1 = s1->left;
	o.u0_min = (tsReal) u0min;
	o.u0_max = (tsReal) u0max;
	o.u1_at_u0_min = (tsReal) u1a;
	o.u1_at_u0_max = (tsReal) u1b;
	o.a = (tsReal) a_u;
	o.b = (tsReal) b_u;
	if (!tsint_overlap_push(&ctx->overlaps, &o)) ctx->oom = 1;
}

static int tsint_pair_has_overlap(Context *ctx, size_t i, size_t j,
                                  double u0, double u1)
{
	const Span *s0 = &ctx->spans0->array[i];
	const Span *s1 = &ctx->spans1->array[j];
	size_t k;
	for (k = 0; k < ctx->overlaps.num; k++) {
		const tsIntersectionOverlap *o = &ctx->overlaps.array[k];
		double a, b, dist, tol;
		if (o->span0 != s0->left || o->span1 != s1->left)
			continue;
		a = (double) o->a;
		b = (double) o->b;
		if (tsint_abs(a) < 1e-14) continue;
		dist = tsint_abs(u1 - (a * u0 + b));
		tol = TSINT_LINE_TOL * tsint_max(1.0, tsint_abs(a));
		if (dist <= tol &&
		    u0 >= (double) o->u0_min - TSINT_LINE_TOL &&
		    u0 <= (double) o->u0_max + TSINT_LINE_TOL)
			return 1;
	}
	return 0;
}

static void tsint_add_cross_points(Context *ctx, size_t i, size_t j,
                                   const double *alphas,
                                   const double *betas, int num_maps)
{
	const Span *s0 = &ctx->spans0->array[i];
	const Span *s1 = &ctx->spans1->array[j];
	double ta[2], tb[2];
	int num_si, k, m;

	num_si = tsint_self_intersections(s1, ctx->dim, ta, tb);
	for (k = 0; k < num_si; k++) {
		for (m = 0; m < num_maps; m++) {
			int ori;
			for (ori = 0; ori < 2; ori++) {
				double self = (ori == 0) ? tb[0] : ta[0];
				double t1 = (ori == 0) ? ta[0] : tb[0];
				double t0, u0, u1;
				if (t1 < -1e-12 || t1 > 1.0 + 1e-12)
					continue;
				t0 = (alphas[m] != 0.0) ?
					(self - betas[m]) / alphas[m] : -1.0;
				if (t0 < -1e-9 || t0 > 1.0 + 1e-9)
					continue;
				u0 = (double) s0->lo + (double) s0->width * t0;
				u1 = (double) s1->lo + (double) s1->width * t1;
				if (tsint_pair_has_overlap(ctx, i, j,
				                            u0, u1))
					continue;
				tsint_add_root_local(ctx, i, j, t0, t1);
			}
		}
	}
}

/* Refines a candidate (s, t) so that both selected component differences
 * vanish, using a Newton iteration on the 2x2 system
 *     fx(s,t) = E0_a(s) - E1_a(t) = 0,
 *     fy(s,t) = E0_b(s) - E1_b(t) = 0.
 * The candidate obtained from the resultant is only accurate to the root
 * isolation tolerance, so this step is required before the final
 * verification.  Returns 1 if a genuine common root (the residual is at
 * machine-precision scale) is found within [0, 1]. */
static int tsint_refine(const Span *s0, const Span *s1, size_t dim,
                        size_t ax, size_t ay, double *ps, double *pt)
{
	double s = *ps, t = *pt;
	int it;
	for (it = 0; it < 12; it++) {
		double C0[3], C1[3], J0[3], J1[3];
		double fx, fy, j0a, j0b, j1a, j1b, det;
		double scale = 1.0, resid;
		double ds, dt;
		int q;
		size_t d;
		tsint_span_eval(s0, dim, s, C0);
		tsint_span_eval(s1, dim, t, C1);
		for (d = 0; d < dim; d++) {
			J0[d] = 0.0;
			J1[d] = 0.0;
			scale += tsint_abs(C0[d]) + tsint_abs(C1[d]);
		}
		for (q = 1; q <= s0->degree; q++)
			for (d = 0; d < dim; d++)
				J0[d] += (double) q * s0->pw[q][d] *
				          (double) pow(s, (double) (q - 1));
		for (q = 1; q <= s1->degree; q++)
			for (d = 0; d < dim; d++)
				J1[d] += (double) q * s1->pw[q][d] *
				          (double) pow(t, (double) (q - 1));
		fx = C0[ax] - C1[ax];
		fy = C0[ay] - C1[ay];
		j0a = J0[ax]; j0b = J0[ay];
		j1a = -J1[ax]; j1b = -J1[ay];
		resid = tsint_abs(fx) + tsint_abs(fy);
		if (resid <= 1e-12 * scale) {
			if (s < -1e-6 || s > 1.0 + 1e-6 ||
			    t < -1e-6 || t > 1.0 + 1e-6)
				return 0;
			if (s < 0.0) s = 0.0;
			if (s > 1.0) s = 1.0;
			if (t < 0.0) t = 0.0;
			if (t > 1.0) t = 1.0;
			*ps = s; *pt = t;
			return 1;
		}
		det = j0a * j1b - j0b * j1a;
		if (tsint_abs(det) <= 1e-14 * (j0a * j0a + j0b * j0b +
		                               j1a * j1a + j1b * j1b))
			break;
		ds = (-fx * j1b + fy * j1a) / det;
		dt = (-j0a * fy + j0b * fx) / det;
		s += ds;
		t += dt;
		if (s < -0.1 || s > 1.1 || t < -0.1 || t > 1.1)
			break;
	}
	return 0;
}

/* Solves a non-coincident span pair using a projection onto the two given
 * coordinate axes (a, b).  The resultant of the two component differences
 * is formed with respect to t (the local parameter of the second piece).
 * Its real roots are the parameter values of the first piece that can
 * participate in an intersection; for each root the common t value is
 * recovered from the component equations, and all coordinate components
 * (including the third, if any) are verified.  Returns 1 if the projection
 * was well-posed, 0 if it is degenerate in a way that cannot be resolved
 * here. */
static int tsint_solve_pair_projection(Context *ctx, size_t i, size_t j,
                                       size_t ax, size_t ay,
                                       int *ambiguous)
{
	const Span *s0 = &ctx->spans0->array[i];
	const Span *s1 = &ctx->spans1->array[j];
	Poly fa[4], fb[4];
	Poly res;
	double roots[TSINT_MAXDEG + 2];
	int nroots, k;

	/* f_a(s,t) = S0_a(s) - S1_a(t) = sum_k fa[k](s) * t^k;
	 * f_b similarly.  For k >= 1 the coefficients are constants
	 * (-pw1[k][axis]); for k == 0 they are S0(s) - pw1[0][axis]. */
	{
		Poly sa = tsint_span_comp_s(s0, ax);
		Poly sb = tsint_span_comp_s(s0, ay);
		Poly t0a = tsint_poly_const(-s1->pw[0][ax]);
		Poly t0b = tsint_poly_const(-s1->pw[0][ay]);
		fa[0] = tsint_poly_add(&sa, &t0a);
		fb[0] = tsint_poly_add(&sb, &t0b);
		for (k = 1; k <= 3; k++) {
			fa[k] = tsint_poly_const(-s1->pw[k][ax]);
			fb[k] = tsint_poly_const(-s1->pw[k][ay]);
		}
	}

	/* Effective t-degree: the largest k for which some coefficient
	 * function is not identically (numerically) zero over [0,1]. */
	{
		int ma = 0, mb = 0;
		int t;
		for (t = 3; t >= 1; t--) {
			if (tsint_abs(fa[t].c[0]) > 1e-13) { ma = t; break; }
		}
		for (t = 3; t >= 1; t--) {
			if (tsint_abs(fb[t].c[0]) > 1e-13) { mb = t; break; }
		}
		if (ma == 0 && mb == 0) {
			/* Neither component depends on t: the pair is either a
			 * point/curve case (handled elsewhere) or fully
			 * degenerate in this projection. */
			*ambiguous = 1;
			return 0;
		}
		res = tsint_resultant(fa, ma, fb, mb);
		if (res.n < 0) {
			*ambiguous = 1;
			return 0;
		}
		if (res.n == 0) {
			/* Constant non-zero resultant: no common root. */
			return 1;
		}
		{
			int unresolved = 0;
			nroots = tsint_poly_roots(&res, 0.0, 1.0, roots,
			                          TSINT_MAXDEG + 2, &unresolved,
			                          0);
			if (unresolved) *ambiguous = 1;
		}
	}

	for (k = 0; k < nroots; k++) {
		double s = roots[k];
		double t_candidates[8];
		int nt = 0, u;
		Poly fa_t, fb_t;
		int nfa, nfb;
		double ta_scale = 0.0, tb_scale = 0.0;
		int q;

		tsint_poly_zero(&fa_t); tsint_poly_zero(&fb_t);
		for (q = 0; q <= 3; q++) {
			double va = tsint_poly_eval(&fa[q], s);
			double vb = tsint_poly_eval(&fb[q], s);
			fa_t.c[q] = va; fb_t.c[q] = vb;
			if (q <= 3 && tsint_abs(va) > ta_scale)
				ta_scale = tsint_abs(va);
			if (q <= 3 && tsint_abs(vb) > tb_scale)
				tb_scale = tsint_abs(vb);
		}
		fa_t.n = 3; fb_t.n = 3;
		tsint_poly_trim(&fa_t); tsint_poly_trim(&fb_t);
		nfa = fa_t.n; nfb = fb_t.n;

		/* Recover candidate t values from each component. */
		if (nfa >= 1) {
			double rr[TSINT_MAXDEG + 2];
			int nr, z, unresolved = 0;
			nr = tsint_poly_roots(&fa_t, 0.0, 1.0, rr,
			                      TSINT_MAXDEG + 2, &unresolved,
			                      0);
			if (unresolved) *ambiguous = 1;
			for (z = 0; z < nr; z++) tsint_root_push(t_candidates,
			                                         &nt, 8, rr[z]);
		}
		if (nfb >= 1) {
			double rr[TSINT_MAXDEG + 2];
			int nr, z, unresolved = 0;
			nr = tsint_poly_roots(&fb_t, 0.0, 1.0, rr,
			                      TSINT_MAXDEG + 2, &unresolved,
			                      0);
			if (unresolved) *ambiguous = 1;
			for (z = 0; z < nr; z++) tsint_root_push(t_candidates,
			                                         &nt, 8, rr[z]);
		}
		if (nfa <= 0 && nfb <= 0) continue;

		/* Choose the t candidates that satisfy both components,
		 * refine the pair with a local Newton iteration, and let the
		 * spatial verification in tsint_add_root_local decide. */
		for (u = 0; u < nt; u++) {
			double t = t_candidates[u];
			double rs = s, rt = t;
			if (tsint_refine(s0, s1, ctx->dim, ax, ay, &rs, &rt)) {
				tsint_add_root_local(ctx, i, j, rs, rt);
			}
		}
	}
	return 1;
}

/* Processes one span pair: overlap handling or algebraic solving.
 *
 * Each span pair is one parameter box.  The budget counts the number of
 * span-pair boxes the query expands.  If the budget is already exhausted
 * before this pair is expanded, the pair is reported as pending and the
 * traversal stops. */
static void tsint_process_pair(Context *ctx, size_t i, size_t j, int *stop)
{
	const Span *s0 = &ctx->spans0->array[i];
	const Span *s1 = &ctx->spans1->array[j];
	double alphas[2], betas[2];
	int num_maps;

	if (ctx->num_boxes >= ctx->budget) {
		ctx->truncated = 1;
		tsint_add_pending_span(ctx, i, j);
		*stop = 1;
		return;
	}
	ctx->num_boxes++;

	if (tsint_whole_separated(s0, s1, ctx->dim, (double) ctx->tau))
		return; /* excluded by a conservative bound */

	num_maps = tsint_find_affine_maps(s0, s1, ctx->dim,
	                                  alphas, betas);
	if (num_maps > 0) {
		int m;
		for (m = 0; m < num_maps; m++)
			tsint_add_overlap(ctx, i, j, alphas[m], betas[m]);
		tsint_add_cross_points(ctx, i, j, alphas, betas, num_maps);
		return;
	}

	if (s0->constant || s1->constant) {
		/* A constant piece (isolated point) versus a curve: solve for
		 * the curve parameters whose evaluation equals the point. */
		if (s0->constant && s1->constant) {
			size_t d;
			int equal = 1;
			for (d = 0; d < ctx->dim; d++)
				if (tsint_abs(s0->pw[0][d] -
				              s1->pw[0][d]) >
				    (double) ctx->tau)
					equal = 0;
			if (equal) {
				/* Two equal points: all parameter values are
				 * intersections; report the pair as pending. */
				tsint_add_pending_span(ctx, i, j);
			}
			return;
		} else {
			const Span *point = s0->constant ? s0 : s1;
			const Span *curve = s0->constant ? s1 : s0;
			int point_is_first = s0->constant;
			double cand[8];
			int nc = 0, c;
			int unresolved = 0;
			for (c = 0; c < (int) ctx->dim && nc == 0; c++) {
				Poly comp = tsint_span_comp_s(curve,
				                              (size_t) c);
				comp.c[0] -= point->pw[0][c];
				if (comp.n <= 0) continue;
				{
					double rr[TSINT_MAXDEG + 2];
					int nr, z;
					nr = tsint_poly_roots(
						&comp, 0.0, 1.0, rr,
						TSINT_MAXDEG + 2,
						&unresolved, 0);
					for (z = 0; z < nr; z++) {
						int ok = 1, q;
						for (q = 0;
						     q < (int) ctx->dim; q++) {
							Poly cq, cand2;
							if (q == c) continue;
							cq = tsint_span_comp_s(
								curve,
								(size_t) q);
							cand2 = tsint_poly_const(
								-point->pw[0][q]);
							cq = tsint_poly_add(
								&cq, &cand2);
							if (tsint_abs(
							    tsint_poly_eval(
							    &cq, rr[z])) >
							    TSINT_COMP_TOL)
								ok = 0;
						}
						if (ok)
							tsint_root_push(
								cand, &nc, 8,
								rr[z]);
					}
				}
				if (c < (int) ctx->dim - 1 && nc == 0)
					continue; /* try the next component */
				break;
			}
			if (unresolved) tsint_add_pending_span(ctx, i, j);
			for (c = 0; c < nc; c++) {
				if (point_is_first)
					tsint_add_root_local(ctx, i, j,
					                     0.5, cand[c]);
				else
					tsint_add_root_local(ctx, i, j,
					                     cand[c], 0.5);
			}
			return;
		}
	}

	{
		int ambiguous = 0;
		int well_posed = 0;
		int any_ambiguous = 0;
		if (ctx->dim == 2) {
			well_posed = tsint_solve_pair_projection(ctx, i, j, 0, 1,
			                                         &ambiguous);
			any_ambiguous = ambiguous;
		} else {
			/* A single well-posed projection suffices: a true
			 * intersection projects to an intersection.  Degenerate
			 * projections (the pieces lie in a common plane) are
			 * only fatal if every projection is degenerate. */
			int amb1 = 0, amb2 = 0, amb3 = 0;
			int ok01 = tsint_solve_pair_projection(ctx, i, j, 0, 1,
			                                       &amb1);
			int ok02 = tsint_solve_pair_projection(ctx, i, j, 0, 2,
			                                       &amb2);
			int ok12 = tsint_solve_pair_projection(ctx, i, j, 1, 2,
			                                       &amb3);
			well_posed = ok01 || ok02 || ok12;
			any_ambiguous = amb1 && amb2 && amb3;
		}
		if ((!well_posed || any_ambiguous) && !ctx->truncated) {
			/* The pair could not be fully resolved.  It captures a
			 * region that may still contain intersections. */
			tsint_add_pending_span(ctx, i, j);
		}
	}
	if (ctx->truncated) *stop = 1;
}

/* ------------------------------------------------------------------------- */
/* Canonicalization and deduplication                                        */
/* ------------------------------------------------------------------------- */

static int tsint_knot_near(const tsReal *knots, size_t num, double value,
                           double eps, size_t *index)
{
	size_t k;
	int found = 0;
	*index = 0;
	for (k = 0; k < num; k++) {
		if (tsint_abs((double) knots[k] - value) <= eps) {
			*index = k;
			found = 1;
			break;
		}
	}
	return found;
}

static size_t tsint_canonical_span(const tsBSpline *spline, double u,
                                   double tol, size_t span_hint,
                                   int *snapped, double *snapped_value)
{
	const tsReal *knots = ts_bspline_knots_ptr(spline);
	const size_t num_knots = ts_bspline_num_knots(spline);
	const size_t deg = ts_bspline_degree(spline);
	const size_t order = ts_bspline_order(spline);
	const double eps = tsint_min(tol, 1e-7);
	size_t k, idx;
	int near;
	size_t span_left = span_hint;

	*snapped = 0;
	near = tsint_knot_near(knots, num_knots, u, eps, &idx);
	if (near) {
		size_t m;
		size_t mult = 0;
		for (m = 0; m < num_knots; m++) {
			if (tsint_abs((double) knots[m] -
			              (double) knots[idx]) <= 1e-9)
				mult++;
		}
		if (mult < order) {
			/* Continuous knot: right-hand interval. */
			size_t r;
			for (r = idx; r + 1 < num_knots; r++)
				if (knots[r + 1] > knots[r]) break;
			if (r + 1 < num_knots) span_left = r;
			*snapped = 1;
			*snapped_value = (double) knots[idx];
			return span_left;
		}
		if (span_hint < num_knots - 1 &&
		    tsint_abs((double) knots[span_hint] -
		              (double) knots[idx]) <= 1e-9 &&
		    knots[span_hint + 1] > knots[span_hint])
			return span_hint;
		if (span_hint > 0 && span_hint < num_knots &&
		    tsint_abs((double) knots[span_hint] -
		              (double) knots[idx]) <= 1e-9)
			return span_hint;
		return span_left;
	}

	if (span_hint < num_knots - 1 &&
	    knots[span_hint + 1] > knots[span_hint] &&
	    u >= (double) knots[span_hint] - eps &&
	    u <= (double) knots[span_hint + 1] + eps)
		return span_hint;
	for (k = deg; k + 1 < num_knots; k++) {
		if (knots[k + 1] <= knots[k]) continue;
		if (u >= (double) knots[k] - eps &&
		    u <= (double) knots[k + 1] + eps)
			return k;
	}
	for (k = deg; k + 1 < num_knots; k++) {
		if (knots[k + 1] <= knots[k]) continue;
		span_left = k;
		if (u < (double) knots[k + 1]) break;
	}
	return span_left;
}

static int tsint_cmp_points(const void *pa, const void *pb)
{
	const tsIntersectionPoint *a = (const tsIntersectionPoint *) pa;
	const tsIntersectionPoint *b = (const tsIntersectionPoint *) pb;
	if (a->span0 != b->span0)
		return a->span0 < b->span0 ? -1 : 1;
	if (a->u0 < b->u0) return -1;
	if (a->u0 > b->u0) return 1;
	if (a->span1 != b->span1)
		return a->span1 < b->span1 ? -1 : 1;
	if (a->u1 < b->u1) return -1;
	if (a->u1 > b->u1) return 1;
	if (a->u0_max < b->u0_max) return -1;
	if (a->u0_max > b->u0_max) return 1;
	if (a->u1_max < b->u1_max) return -1;
	if (a->u1_max > b->u1_max) return 1;
	return 0;
}

static int tsint_cmp_overlaps(const void *pa, const void *pb)
{
	const tsIntersectionOverlap *a =
		(const tsIntersectionOverlap *) pa;
	const tsIntersectionOverlap *b =
		(const tsIntersectionOverlap *) pb;
	if (a->span0 != b->span0)
		return a->span0 < b->span0 ? -1 : 1;
	if (a->u0_min < b->u0_min) return -1;
	if (a->u0_min > b->u0_min) return 1;
	if (a->u0_max < b->u0_max) return -1;
	if (a->u0_max > b->u0_max) return 1;
	if (a->span1 != b->span1)
		return a->span1 < b->span1 ? -1 : 1;
	if (a->u1_at_u0_min < b->u1_at_u0_min) return -1;
	if (a->u1_at_u0_min > b->u1_at_u0_min) return 1;
	return 0;
}

static int tsint_cmp_pending(const void *pa, const void *pb)
{
	const tsIntersectionPending *a =
		(const tsIntersectionPending *) pa;
	const tsIntersectionPending *b =
		(const tsIntersectionPending *) pb;
	if (a->span0 != b->span0)
		return a->span0 < b->span0 ? -1 : 1;
	if (a->u0_min < b->u0_min) return -1;
	if (a->u0_min > b->u0_min) return 1;
	if (a->span1 != b->span1)
		return a->span1 < b->span1 ? -1 : 1;
	if (a->u1_min < b->u1_min) return -1;
	if (a->u1_min > b->u1_min) return 1;
	return 0;
}

static void tsint_finalize_points(Context *ctx,
                                  const tsBSpline *spl0,
                                  const tsBSpline *spl1)
{
	size_t k;
	size_t out = 0;
	tsStatus status;

	for (k = 0; k < ctx->points.num; k++) {
		tsIntersectionPoint *p = &ctx->points.array[k];
		int snap0 = 0, snap1 = 0;
		double sv0 = 0.0, sv1 = 0.0;
		double u0raw = (double) p->u0;
		double u1raw = (double) p->u1;
		double u0 = u0raw;
		double u1 = u1raw;
		size_t span0, span1;
		span0 = tsint_canonical_span(spl0, u0,
		         (double) ctx->ptol0, p->span0, &snap0, &sv0);
		span1 = tsint_canonical_span(spl1, u1,
		         (double) ctx->ptol1, p->span1, &snap1, &sv1);
		if (snap0) u0 = sv0;
		if (snap1) u1 = sv1;
		if (snap0 || snap1) {
			/* The snapped representative parameters must still
			 * evaluate to the same point within the spatial
			 * tolerance; otherwise keep the raw values. */
			tsDeBoorNet n0 = ts_deboornet_init();
			tsDeBoorNet n1 = ts_deboornet_init();
			const tsReal *r0 = NULL, *r1 = NULL;
			int ok = 0;
			if (!ts_bspline_eval(spl0, (tsReal) u0, &n0, &status))
				r0 = ts_deboornet_result_ptr(&n0);
			if (!ts_bspline_eval(spl1, (tsReal) u1, &n1, &status))
				r1 = ts_deboornet_result_ptr(&n1);
			if (r0 != NULL && r1 != NULL) {
				size_t d;
				double dist = 0.0;
				for (d = 0; d < ctx->dim; d++)
					dist += (r0[d] - r1[d]) *
					        (r0[d] - r1[d]);
				dist = (double) sqrt(dist);
				if (dist <= (double) ctx->tau + 1e-12)
					ok = 1;
			}
			ts_deboornet_free(&n0);
			ts_deboornet_free(&n1);
			if (!ok) {
				u0 = u0raw;
				u1 = u1raw;
			}
		}
		p->u0 = (tsReal) u0;
		p->u1 = (tsReal) u1;
		p->u0_min = (tsReal) (u0 - 0.5 * ctx->ptol0);
		p->u0_max = (tsReal) (u0 + 0.5 * ctx->ptol0);
		p->u1_min = (tsReal) (u1 - 0.5 * ctx->ptol1);
		p->u1_max = (tsReal) (u1 + 0.5 * ctx->ptol1);
		p->span0 = span0;
		p->span1 = span1;
	}

	qsort(ctx->points.array, ctx->points.num,
	      sizeof(tsIntersectionPoint), tsint_cmp_points);

	for (k = 0; k < ctx->points.num; k++) {
		tsIntersectionPoint *cur = &ctx->points.array[k];
		int duplicate = 0;
		if (out > 0) {
			tsIntersectionPoint *prev =
				&ctx->points.array[out - 1];
			if (prev->span0 == cur->span0 &&
			    prev->span1 == cur->span1 &&
			    tsint_abs((double) prev->u0 -
			              (double) cur->u0) <=
			            (double) ctx->ptol0 &&
			    tsint_abs((double) prev->u1 -
			              (double) cur->u1) <=
			            (double) ctx->ptol1)
				duplicate = 1;
		}
		if (!duplicate) ctx->points.array[out++] = *cur;
	}
	ctx->points.num = out;
}

static void tsint_finalize_overlaps(Context *ctx)
{
	size_t k, out = 0;
	qsort(ctx->overlaps.array, ctx->overlaps.num,
	      sizeof(tsIntersectionOverlap), tsint_cmp_overlaps);
	for (k = 0; k < ctx->overlaps.num; k++) {
		tsIntersectionOverlap *cur = &ctx->overlaps.array[k];
		int duplicate = 0;
		if (out > 0) {
			tsIntersectionOverlap *prev =
				&ctx->overlaps.array[out - 1];
			if (prev->span0 == cur->span0 &&
			    prev->span1 == cur->span1 &&
			    tsint_abs((double) prev->u0_min -
			              (double) cur->u0_min) <= 1e-12 &&
			    tsint_abs((double) prev->u0_max -
			              (double) cur->u0_max) <= 1e-12 &&
			    tsint_abs((double) prev->a -
			              (double) cur->a) <= 1e-12 &&
			    tsint_abs((double) prev->b -
			              (double) cur->b) <= 1e-12)
				duplicate = 1;
		}
		if (!duplicate) ctx->overlaps.array[out++] = *cur;
	}
	ctx->overlaps.num = out;
}

static void tsint_finalize_pending(Context *ctx)
{
	qsort(ctx->pending.array, ctx->pending.num,
	      sizeof(tsIntersectionPending), tsint_cmp_pending);
}

static void tsint_prune_pending_near_roots(Context *ctx)
{
	size_t k, p, out = 0;
	for (k = 0; k < ctx->pending.num; k++) {
		tsIntersectionPending *box = &ctx->pending.array[k];
		int covered = 0;
		for (p = 0; p < ctx->points.num && !covered; p++) {
			tsIntersectionPoint *pt = &ctx->points.array[p];
			if (pt->span0 != box->span0 ||
			    pt->span1 != box->span1)
				continue;
			if ((double) pt->u0 >= (double) box->u0_min &&
			    (double) pt->u0 <= (double) box->u0_max &&
			    (double) pt->u1 >= (double) box->u1_min &&
			    (double) pt->u1 <= (double) box->u1_max)
				covered = 1;
		}
		if (!covered) ctx->pending.array[out++] = *box;
	}
	ctx->pending.num = out;
}

/* ------------------------------------------------------------------------- */
/* Input validation                                                          */
/* ------------------------------------------------------------------------- */

static const char *tsint_validate(const tsBSpline *spline, size_t *dim_out,
                                  tsError *code_out)
{
	size_t dim, deg, num_ctrl, num_knots, i;
	const tsReal *ctrl, *knots;

	if (spline == NULL || spline->pImpl == NULL) {
		*code_out = TS_NO_RESULT;
		return "spline is NULL or not initialized";
	}
	dim = ts_bspline_dimension(spline);
	deg = ts_bspline_degree(spline);
	num_ctrl = ts_bspline_num_control_points(spline);
	num_knots = ts_bspline_num_knots(spline);
	*code_out = TS_NO_RESULT;
	if (dim != 2 && dim != 3)
		return "unsupported dimension (2 or 3 required)";
	if (deg < 1 || deg > 3)
		return "unsupported degree (1 to 3 required)";
	if (num_ctrl < deg + 1 || num_knots != num_ctrl + deg + 1)
		return "inconsistent spline state";
	ctrl = ts_bspline_control_points_ptr(spline);
	knots = ts_bspline_knots_ptr(spline);
	for (i = 0; i < num_ctrl * dim; i++) {
		if (!tsint_is_finite((double) ctrl[i]) ||
		    tsint_abs((double) ctrl[i]) > 100.0)
			return "control point out of range";
	}
	for (i = 0; i < num_knots; i++) {
		if (!tsint_is_finite((double) knots[i]) ||
		    tsint_abs((double) knots[i]) > 100.0)
			return "knot out of range";
		if (i > 0 && knots[i] < knots[i - 1])
			return "decreasing knot vector";
	}
	for (i = 1; i < deg + 1; i++) {
		if (tsint_abs((double) knots[i] -
		              (double) knots[0]) > 1e-9)
			return "spline is not clamped at the lower end";
		if (tsint_abs((double) knots[num_knots - 1 - i] -
		              (double) knots[num_knots - 1]) > 1e-9)
			return "spline is not clamped at the upper end";
	}
	for (i = 0; i + 1 < num_knots; i++) {
		double w = (double) knots[i + 1] - (double) knots[i];
		if (w > 1e-9 && w < 1e-4 * (1.0 - 1e-9))
			return "non-zero knot interval smaller than 1e-4";
	}
	*dim_out = dim;
	*code_out = TS_SUCCESS;
	return NULL;
}

/* ------------------------------------------------------------------------- */
/* Public API                                                                */
/* ------------------------------------------------------------------------- */

tsIntersectionResult
ts_intersection_result_init(void)
{
	tsIntersectionResult result;
	memset(&result, 0, sizeof(result));
	return result;
}

tsError
ts_intersection_result_copy(const tsIntersectionResult *src,
                            tsIntersectionResult *dest,
                            tsStatus *status)
{
	tsIntersectionResult tmp;
	size_t bytes;

	if (src == NULL || dest == NULL)
		return TS_NO_RESULT;
	tmp = ts_intersection_result_init();
	bytes = src->num_points * sizeof(tsIntersectionPoint);
	if (bytes > 0) {
		tmp.points = (tsIntersectionPoint *) malloc(bytes);
		if (tmp.points == NULL)
			return tsint_set_status(status, TS_MALLOC,
			                        "out of memory");
		memcpy(tmp.points, src->points, bytes);
		tmp.num_points = src->num_points;
	}
	bytes = src->num_overlaps * sizeof(tsIntersectionOverlap);
	if (bytes > 0) {
		tmp.overlaps = (tsIntersectionOverlap *) malloc(bytes);
		if (tmp.overlaps == NULL) {
			free(tmp.points);
			return tsint_set_status(status, TS_MALLOC,
			                        "out of memory");
		}
		memcpy(tmp.overlaps, src->overlaps, bytes);
		tmp.num_overlaps = src->num_overlaps;
	}
	bytes = src->num_pending * sizeof(tsIntersectionPending);
	if (bytes > 0) {
		tmp.pending = (tsIntersectionPending *) malloc(bytes);
		if (tmp.pending == NULL) {
			free(tmp.points); free(tmp.overlaps);
			return tsint_set_status(status, TS_MALLOC,
			                        "out of memory");
		}
		memcpy(tmp.pending, src->pending, bytes);
		tmp.num_pending = src->num_pending;
	}
	tmp.complete = src->complete;
	tmp.num_boxes = src->num_boxes;
	memcpy(tmp.reason, src->reason, sizeof(tmp.reason));
	ts_intersection_result_free(dest);
	*dest = tmp;
	if (status != NULL) {
		status->code = TS_SUCCESS;
		status->message[0] = '\0';
	}
	return TS_SUCCESS;
}

void
ts_intersection_result_move(tsIntersectionResult *src,
                            tsIntersectionResult *dest)
{
	if (src == NULL || dest == NULL || src == dest) return;
	*dest = *src;
	memset(src, 0, sizeof(*src));
}

void
ts_intersection_result_free(tsIntersectionResult *result)
{
	if (result == NULL) return;
	free(result->points);
	free(result->overlaps);
	free(result->pending);
	memset(result, 0, sizeof(*result));
}

tsError
ts_bspline_intersect(const tsBSpline *spline0,
                     const tsBSpline *spline1,
                     tsReal spatial_tolerance,
                     tsReal param_tolerance0,
                     tsReal param_tolerance1,
                     size_t box_budget,
                     tsIntersectionResult *result,
                     tsStatus *status)
{
	SpanVec spans0, spans1;
	Context ctx;
	size_t dim0, dim1, dim;
	const char *errmsg;
	tsError code;
	int rebuild_ok;
	size_t i, j;
	int stop = 0;

	if (result == NULL)
		return tsint_set_status(status, TS_NO_RESULT,
		                        "result is NULL");
	memset(&spans0, 0, sizeof(spans0));
	memset(&spans1, 0, sizeof(spans1));

	if (!tsint_is_finite((double) spatial_tolerance) ||
	    (double) spatial_tolerance < 1e-8 ||
	    (double) spatial_tolerance > 1e-4)
		return tsint_set_status(status, TS_NO_RESULT,
		         "spatial tolerance out of range");
	if (!tsint_is_finite((double) param_tolerance0) ||
	    (double) param_tolerance0 < 1e-8 ||
	    (double) param_tolerance0 > 1e-4)
		return tsint_set_status(status, TS_NO_RESULT,
		         "first parameter tolerance out of range");
	if (!tsint_is_finite((double) param_tolerance1) ||
	    (double) param_tolerance1 < 1e-8 ||
	    (double) param_tolerance1 > 1e-4)
		return tsint_set_status(status, TS_NO_RESULT,
		         "second parameter tolerance out of range");
	if (box_budget == 0)
		return tsint_set_status(status, TS_NO_RESULT,
		                        "box budget must be positive");

	dim0 = 0; dim1 = 0;
	errmsg = tsint_validate(spline0, &dim0, &code);
	if (errmsg != NULL)
		return tsint_set_status(status, code, errmsg);
	errmsg = tsint_validate(spline1, &dim1, &code);
	if (errmsg != NULL)
		return tsint_set_status(status, code, errmsg);
	if (dim0 != dim1)
		return tsint_set_status(status, TS_NO_RESULT,
		                        "dimensions differ");
	dim = dim0;

	memset(&ctx, 0, sizeof(ctx));
	ctx.spans0 = &spans0;
	ctx.spans1 = &spans1;
	ctx.dim = dim;
	ctx.tau = spatial_tolerance;
	ctx.ptol0 = param_tolerance0;
	ctx.ptol1 = param_tolerance1;
	ctx.budget = box_budget;

	rebuild_ok = tsint_collect_spans(spline0, dim, &spans0, status);
	if (rebuild_ok)
		rebuild_ok = tsint_collect_spans(spline1, dim, &spans1,
		                                status);
	if (!rebuild_ok) {
		tsint_spanvec_free(&spans0);
		tsint_spanvec_free(&spans1);
		return status != NULL ? status->code : TS_NO_RESULT;
	}

	{
		size_t last_i = 0, last_j = 0;
		int have_last = 0;
		for (i = 0; i < spans0.num && !stop; i++) {
			for (j = 0; j < spans1.num && !stop; j++) {
				last_i = i; last_j = j; have_last = 1;
				tsint_process_pair(&ctx, i, j, &stop);
			}
		}
		ctx.last_i = last_i;
		ctx.last_j = last_j;
		ctx.have_last = have_last;
	}

	if (ctx.oom) {
		free(ctx.points.array);
		free(ctx.overlaps.array);
		free(ctx.pending.array);
		tsint_spanvec_free(&spans0);
		tsint_spanvec_free(&spans1);
		return tsint_set_status(status, TS_MALLOC,
		                        "out of memory");
	}

	if (ctx.truncated && ctx.have_last) {
		/* Cover all parameter span pairs that were not processed at
		 * all.  The last processed pair is already covered either by a
		 * pending record or by having been fully resolved before the
		 * budget ran out on the next one. */
		size_t a, b;
		for (a = ctx.last_i; a < spans0.num; a++) {
			for (b = (a == ctx.last_i ? ctx.last_j + 1 : 0);
			     b < spans1.num; b++)
				tsint_add_pending_span(&ctx, a, b);
		}
	}

	tsint_finalize_points(&ctx, spline0, spline1);
	tsint_finalize_overlaps(&ctx);
	tsint_prune_pending_near_roots(&ctx);
	tsint_finalize_pending(&ctx);

	{
		tsIntersectionResult out = ts_intersection_result_init();
		int ok = 1;
		if (ctx.points.num > 0) {
			tsIntersectionPoint *p = (tsIntersectionPoint *)
				malloc(ctx.points.num *
				       sizeof(tsIntersectionPoint));
			if (p == NULL) ok = 0;
			else {
				memcpy(p, ctx.points.array,
				       ctx.points.num *
				       sizeof(tsIntersectionPoint));
				out.points = p;
				out.num_points = ctx.points.num;
			}
		}
		if (ok && ctx.overlaps.num > 0) {
			tsIntersectionOverlap *o = (tsIntersectionOverlap *)
				malloc(ctx.overlaps.num *
				       sizeof(tsIntersectionOverlap));
			if (o == NULL) ok = 0;
			else {
				memcpy(o, ctx.overlaps.array,
				       ctx.overlaps.num *
				       sizeof(tsIntersectionOverlap));
				out.overlaps = o;
				out.num_overlaps = ctx.overlaps.num;
			}
		}
		if (ok && ctx.pending.num > 0) {
			tsIntersectionPending *p = (tsIntersectionPending *)
				malloc(ctx.pending.num *
				       sizeof(tsIntersectionPending));
			if (p == NULL) ok = 0;
			else {
				memcpy(p, ctx.pending.array,
				       ctx.pending.num *
				       sizeof(tsIntersectionPending));
				out.pending = p;
				out.num_pending = ctx.pending.num;
			}
		}
		if (!ok) {
			free(out.points); free(out.overlaps);
			free(out.pending);
			free(ctx.points.array);
			free(ctx.overlaps.array);
			free(ctx.pending.array);
			tsint_spanvec_free(&spans0);
			tsint_spanvec_free(&spans1);
			return tsint_set_status(status, TS_MALLOC,
			                        "out of memory");
		}
		out.complete = !ctx.truncated && ctx.pending.num == 0;
		out.num_boxes = ctx.num_boxes;
		memset(out.reason, 0, sizeof(out.reason));
		if (!out.complete) {
			if (ctx.truncated)
				strncpy(out.reason,
				        "box budget exhausted; remaining parameter boxes returned as pending",
				        sizeof(out.reason) - 1);
			else
				strncpy(out.reason,
				        "degenerate or non-affinely coincident parameter region cannot be resolved",
				        sizeof(out.reason) - 1);
		}
		ts_intersection_result_free(result);
		*result = out;
	}

	free(ctx.points.array);
	free(ctx.overlaps.array);
	free(ctx.pending.array);
	tsint_spanvec_free(&spans0);
	tsint_spanvec_free(&spans1);
	if (status != NULL) {
		status->code = TS_SUCCESS;
		status->message[0] = '\0';
	}
	return TS_SUCCESS;
}

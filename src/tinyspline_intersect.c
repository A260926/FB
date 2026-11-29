/** @file
 *
 * Implementation of the double-spline intersection query.
 *
 * The algorithm works on the Bezier decomposition of the input splines.
 * Each original (non-zero) knot interval becomes an independent Bezier
 * segment whose local parameter t in [0, 1] is mapped back to the
 * segment's original knot range, so every reported parameter is an
 * original one.
 *
 * For every pair of original intervals a conservative bounding-box test
 * (the Bezier convex hull property) excludes disjoint segment pairs.
 * Remaining pairs are recursively subdivided. A box is solved locally by
 * eliminating two coordinate equations: their Sylvester resultant,
 * evaluated numerically and interpolated at Chebyshev nodes, is solved for
 * real roots with a Durand-Kerner iteration. Every algebraic seed is
 * refined with Newton iterations and is accepted only if the
 * back-substituted locations are within the spatial tolerance, so a local
 * distance minimum never produces a hit by itself. Coincident arcs are
 * detected by polynomial identity under an affine reparametrization, not
 * by sampling.
 */

#define TINYSPLINE_EXPORT
#include "tinyspline_intersect.h"

#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdio.h>

#ifndef TS_INTERSECT_INTERNAL_EPS
/* Relative tolerance for the exact polynomial-identity test that proves
 * coincident arcs. */
#define TS_INTERSECT_INTERNAL_EPS ((tsReal) 1e-9)
#endif

/* Relative subdivision floor: below this fraction of an original span a
 * box cannot be split further in double precision. */
#define TS_INTERSECT_PRECISION_FLOOR ((tsReal) 1e-12)

#define TSI_CALL(call) \
	do { \
		tsError tsi_err_ = (call); \
		if (tsi_err_ != TS_SUCCESS) return tsi_err_; \
	} while (0)

/*! @name Small scalar and polynomial helpers
 * @{
 */

static int
tsi_is_finite(tsReal x)
{
	return x == x && x < (tsReal) 1e300 && x > (tsReal) -1e300;
}

/* Exact zero test written without an equality operator, so the strict
 * -Wfloat-equal build stays warning-free. These guard against exact
 * structural zeros (an empty polynomial, an exact midpoint stall), not
 * near-zero floating point noise. */
static int
tsi_is_zero(tsReal x)
{
	return !(x > 0 || x < 0);
}

static int
tsi_equal(tsReal x, tsReal y)
{
	tsReal d = x - y;
	return !(d > 0 || d < 0);
}

static tsReal
tsi_abs(tsReal x)
{
	return x < 0 ? -x : x;
}

static tsReal
tsi_max(tsReal x, tsReal y)
{
	return x > y ? x : y;
}

static tsReal
tsi_min(tsReal x, tsReal y)
{
	return x < y ? x : y;
}

/* Evaluates p(t) = sum_{k=0..deg} coef[k] t^k (Horner). */
static tsReal
tsi_poly_eval(const tsReal *coef, size_t deg, tsReal t)
{
	tsReal y = coef[deg];
	size_t k;
	for (k = deg; k > 0; k--)
		y = y * t + coef[k - 1];
	return y;
}

/* Derivative coefficients; caller provides deg slots in out. */
static void
tsi_poly_deriv(const tsReal *coef, size_t deg, tsReal *out)
{
	size_t k;
	for (k = 1; k <= deg; k++)
		out[k - 1] = coef[k] * (tsReal) k;
}

/* out(tau) = p(t0 + h tau). Handles degrees up to 9 (the largest
 * resultant degree is 3x3). */
static void
tsi_poly_restrict(const tsReal *p, size_t deg,
                  tsReal t0, tsReal h, tsReal *out)
{
	tsReal binom[10][10];
	size_t k, j, q;
	memset(binom, 0, sizeof(binom));
	binom[0][0] = 1;
	for (k = 1; k <= deg && k < 10; k++) {
		binom[k][0] = 1;
		for (j = 1; j <= k; j++)
			binom[k][j] = binom[k - 1][j - 1] +
			              (j <= k - 1 ? binom[k - 1][j] : 0);
	}
	for (j = 0; j <= deg; j++)
		out[j] = 0;
	for (k = 0; k <= deg; k++) {
		for (j = 0; j <= k; j++) {
			tsReal factor = p[k] * binom[k][j];
			for (q = 0; q < j; q++)
				factor *= h;
			for (q = 0; q < k - j; q++)
				factor *= t0;
			out[j] += factor;
		}
	}
}

/* Actual polynomial degree after dropping negligible leading terms. */
static size_t
tsi_poly_real_degree(const tsReal *p, size_t deg)
{
	tsReal scale = 0;
	size_t k;
	for (k = 0; k <= deg; k++)
		scale = tsi_max(scale, tsi_abs(p[k]));
	if (tsi_is_zero(scale))
		return 0;
	while (deg > 0 && tsi_abs(p[deg]) <= scale * 1e-12)
		deg--;
	return deg;
}

/* Zeroes coefficients that are only determinant roundoff relative to
 * the polynomial's own scale. Resultants of two degree-3 curves can carry
 * spurious high-degree terms around 1e-13 of the leading scale even when
 * the true resultant has much lower degree; an untrimmed degree-9 Sturm
 * chain on such noise is ill conditioned. The benign inputs guaranteed by
 * the contract have roots separated by 64x the parameter tolerance, so no
 * genuine coefficient can land below this relative floor. */
static void
tsi_poly_normalize(tsReal *p, size_t deg, tsReal rel_floor)
{
	tsReal scale = 0;
	size_t k;
	for (k = 0; k <= deg; k++)
		scale = tsi_max(scale, tsi_abs(p[k]));
	if (tsi_is_zero(scale))
		return;
	for (k = 0; k <= deg; k++)
		if (tsi_abs(p[k]) <= scale * rel_floor)
			p[k] = 0;
}

/* Polynomial remainder: u mod v (u and v monomial coefficient arrays).
 * The remainder is written to rem and its degree is returned. A zero
 * remainder yields degree 0 with all-zero coefficients. */
static size_t
tsi_poly_mod(const tsReal *u, size_t deg_u,
             const tsReal *v, size_t deg_v,
             tsReal *rem)
{
	tsReal r[10];
	tsReal rscale = 0;
	size_t i, k, d;
	for (i = 0; i <= deg_u; i++) {
		r[i] = u[i];
		rscale = tsi_max(rscale, fabs(u[i]));
	}
	d = deg_u;
	while (d >= deg_v && d > 0) {
		tsReal factor = r[d] / v[deg_v];
		size_t shift = d - deg_v;
		for (k = 0; k <= deg_v; k++) {
			r[shift + k] -= factor * v[k];
			rscale = tsi_max(rscale,
			                 fabs(r[shift + k]));
		}
		/* Recompute the current degree relative to the
		 * largest coefficient seen. */
		while (d > 0 &&
		       fabs(r[d]) <= rscale * 1e-14)
			d--;
	}
	for (i = 0; i < 10; i++)
		rem[i] = 0;
	for (i = 0; i <= d; i++)
		rem[i] = r[i];
	if (d == 0 && tsi_is_zero(r[0]))
		rem[0] = 0;
	return d;
}

/* Number of sign changes of the Sturm chain @p chain evaluated at x,
 * ignoring zero values. */
static size_t
tsi_sturm_sign_changes(const tsReal chain[10][10],
                       const size_t chain_deg[10], size_t chain_len,
                       tsReal x)
{
	size_t i, count = 0;
	int prev = 0;
	for (i = 0; i < chain_len; i++) {
		tsReal y = tsi_poly_eval(chain[i], chain_deg[i], x);
		int sgn;
		if (tsi_is_zero(y))
			continue;
		sgn = y > 0 ? 1 : -1;
		if (prev != 0 && sgn != prev)
			count++;
		prev = sgn;
	}
	return count;
}

/* Distinct real roots of p (degree <= 9) inside [lo, hi], isolated with
 * a Sturm sequence and refined by bisection. Multiple roots are returned
 * once; the back-substitution tolerance test decides whether a multiple
 * root is an intersection. */
static tsError
tsi_poly_real_roots(const tsReal *coef, size_t deg,
                    tsReal lo, tsReal hi,
                    tsReal *roots, size_t cap, size_t *num_roots)
{
	tsReal p[10];
	tsReal chain[10][10];
	size_t chain_deg[10];
	size_t chain_len = 0;
	tsReal scale = 0;
	tsReal lo_stack[64], hi_stack[64];
	size_t top = 0;
	size_t i, k;

	deg = tsi_poly_real_degree(coef, deg);
	*num_roots = 0;
	if (deg == 0)
		return TS_SUCCESS;
	if (deg > 9)
		return TS_NO_RESULT;
	for (i = 0; i <= deg; i++)
		scale = tsi_max(scale, tsi_abs(coef[i]));
	for (i = 0; i <= deg; i++)
		p[i] = coef[i] / scale;

	/* A root sitting exactly on the lower bound is recorded first;
	 * the Sturm count below covers the half-open interval (lo, hi]. */
	if (fabs(tsi_poly_eval(p, deg, lo)) <= 1e-10) {
		if (*num_roots >= cap)
			return TS_NO_RESULT;
		roots[(*num_roots)++] = lo;
	}

	/* Build the Sturm chain: p0 = p, p1 = p', p_{i+1} =
	 * -(p_{i-1} mod p_i). */
	memset(chain, 0, sizeof(chain));
	for (i = 0; i <= deg; i++)
		chain[0][i] = p[i];
	chain_deg[0] = deg;
	if (deg >= 1) {
		for (i = 1; i <= deg; i++)
			chain[1][i - 1] = p[i] * (tsReal) i;
		chain_deg[1] = deg - 1;
	}
	chain_len = deg >= 1 ? 2 : 1;
	while (chain_len > 0 && chain_deg[chain_len - 1] > 0) {
		tsReal rem[10];
		size_t rd = tsi_poly_mod(
			chain[chain_len - 2],
			chain_deg[chain_len - 2],
			chain[chain_len - 1],
			chain_deg[chain_len - 1], rem);
		for (k = 0; k <= rd; k++)
			chain[chain_len][k] = -rem[k];
		chain_deg[chain_len] = rd;
		chain_len++;
		if (chain_len >= 10)
			return TS_NO_RESULT;
	}

	{
		size_t total = tsi_sturm_sign_changes(
			               chain, chain_deg, chain_len, lo) -
		               tsi_sturm_sign_changes(
			               chain, chain_deg, chain_len, hi);
		if (total == 0)
			return TS_SUCCESS;
		lo_stack[top] = lo;
		hi_stack[top] = hi;
		top++;
	}

	/* Bisect until every leaf interval contains exactly one distinct
	 * root, then refine that root. */
	while (top > 0) {
		tsReal a = lo_stack[top - 1];
		tsReal b = hi_stack[top - 1];
		size_t na, nb, cnt, iter;
		top--;
		na = tsi_sturm_sign_changes(chain, chain_deg,
		                            chain_len, a);
		nb = tsi_sturm_sign_changes(chain, chain_deg,
		                            chain_len, b);
		cnt = na - nb;
		if (cnt == 0)
			continue;
		if (cnt > 1) {
			tsReal m = (a + b) / 2;
			if (tsi_equal(m, a) || tsi_equal(m, b) || top + 2 > 64) {
				/* Cannot separate further: refine the
				 * midpoint as a best-effort seed rather
				 * than dropping possible roots. */
				if (*num_roots >= cap)
					return TS_NO_RESULT;
				roots[(*num_roots)++] = m;
				continue;
			}
			lo_stack[top] = a;
			hi_stack[top] = m;
			top++;
			lo_stack[top] = m;
			hi_stack[top] = b;
			top++;
			continue;
		}
		/* Exactly one distinct root in (a, b]: bisect to refine. */
		for (iter = 0; iter < 200; iter++) {
			tsReal m = (a + b) / 2;
			tsReal ym;
			if (tsi_equal(m, a) || tsi_equal(m, b))
				break;
			ym = tsi_poly_eval(p, deg, m);
			if (tsi_is_zero(ym)) {
				a = b = m;
				break;
			}
			if (tsi_sturm_sign_changes(chain, chain_deg,
			                           chain_len, a) -
			    tsi_sturm_sign_changes(chain, chain_deg,
			                           chain_len, m) == 1)
				b = m;
			else
				a = m;
		}
		if (*num_roots >= cap)
			return TS_NO_RESULT;
		roots[(*num_roots)++] = (a + b) / 2;
	}
	return TS_SUCCESS;
}
/*! @} */


/*! @name Bezier segment representation
 * @{
 */

/* A polynomial curve on one original knot interval, expressed in the
 * local parameter t in [0, 1]. */
typedef struct
{
	tsReal coef[3][4]; /* monomial coefficients per component */
	tsReal bez[3][4];  /* Bernstein control points (convex hull) */
	size_t deg;
	size_t dim;
} tsi_curve;

/* Monomial -> Bernstein coefficients, degree <= 3. */
static void
tsi_monomial_to_bernstein(const tsReal *mono, size_t deg, tsReal *bern)
{
	static const tsReal binom[4][4] = {
		{1, 0, 0, 0}, {1, 1, 0, 0},
		{1, 2, 1, 0}, {1, 3, 3, 1}
	};
	size_t k, j;
	for (k = 0; k <= deg; k++)
		bern[k] = 0;
	for (j = 0; j <= deg; j++)
		for (k = 0; k <= j; k++)
			bern[j] += mono[k] * binom[deg - k][j - k] /
			           binom[deg][j];
}

/* De Casteljau evaluation. The third component of a 2D curve is zero. */
static void
tsi_bezier_eval(const tsReal bez[3][4], size_t dim, size_t deg,
                tsReal t, tsReal out[3])
{
	tsReal tmp[3][4];
	size_t d, k, r;
	for (d = 0; d < dim; d++)
		for (k = 0; k <= deg; k++)
			tmp[d][k] = bez[d][k];
	for (r = 1; r <= deg; r++)
		for (k = 0; k + r <= deg; k++)
			for (d = 0; d < dim; d++)
				tmp[d][k] = (1 - t) * tmp[d][k] +
				            t * tmp[d][k + 1];
	for (d = 0; d < dim; d++)
		out[d] = tmp[d][0];
	out[2] = dim == 3 ? out[2] : 0;
}

/* Conservative lower distance bound between the two convex hulls,
 * component by component. */
static tsReal
tsi_lower_bound(const tsi_curve *a, const tsi_curve *b)
{
	size_t d, k;
	tsReal sum = 0;
	for (d = 0; d < a->dim; d++) {
		tsReal loa = a->bez[d][0], hia = a->bez[d][0];
		tsReal lob = b->bez[d][0], hib = b->bez[d][0];
		tsReal gap;
		for (k = 1; k <= a->deg; k++) {
			loa = tsi_min(loa, a->bez[d][k]);
			hia = tsi_max(hia, a->bez[d][k]);
		}
		for (k = 1; k <= b->deg; k++) {
			lob = tsi_min(lob, b->bez[d][k]);
			hib = tsi_max(hib, b->bez[d][k]);
		}
		gap = tsi_max(lob - hia, loa - hib);
		if (gap > 0)
			sum += gap * gap;
	}
	return (tsReal) sqrt(sum);
}

static int
tsi_curve_is_constant(const tsi_curve *c)
{
	tsReal scale = 0;
	size_t d, k;
	for (d = 0; d < c->dim; d++)
		for (k = 0; k <= c->deg; k++)
			scale = tsi_max(scale, tsi_abs(c->coef[d][k]));
	if (tsi_is_zero(scale))
		return 1;
	for (d = 0; d < c->dim; d++)
		for (k = 1; k <= c->deg; k++)
			if (tsi_abs(c->coef[d][k]) > scale * 1e-12)
				return 0;
	return 1;
}

/* Restrict a curve to t in [t0, t1], reparameterized onto [0, 1]. */
static void
tsi_curve_restrict(const tsi_curve *c, tsReal t0, tsReal t1,
                   tsi_curve *out)
{
	size_t d, k;
	tsReal h = t1 - t0;
	out->deg = c->deg;
	out->dim = c->dim;
	for (d = 0; d < c->dim; d++) {
		tsi_poly_restrict(c->coef[d], c->deg, t0, h, out->coef[d]);
		tsi_monomial_to_bernstein(out->coef[d], c->deg, out->bez[d]);
		for (k = c->deg + 1; k < 4; k++) {
			out->coef[d][k] = 0;
			out->bez[d][k] = 0;
		}
	}
}
/*! @} */


/*! @name Sylvester resultant
 * @{
 */

/* Determinant of a small matrix (max 7x7), Gaussian elimination. */
static tsReal
tsi_determinant(tsReal *m, size_t n)
{
	tsReal det = 1;
	size_t i, j, k, pivot;
	for (i = 0; i < n; i++) {
		pivot = i;
		for (k = i + 1; k < n; k++)
			if (fabs(m[k * n + i]) > fabs(m[pivot * n + i]))
				pivot = k;
		if (pivot != i) {
			for (j = 0; j < n; j++) {
				tsReal tmp = m[i * n + j];
				m[i * n + j] = m[pivot * n + j];
				m[pivot * n + j] = tmp;
			}
			det = -det;
		}
		if (fabs(m[i * n + i]) < 1e-300)
			return 0;
		det *= m[i * n + i];
		for (k = i + 1; k < n; k++) {
			tsReal f = m[k * n + i] / m[i * n + i];
			for (j = i + 1; j < n; j++)
				m[k * n + j] -= f * m[i * n + j];
			m[k * n + i] = 0;
		}
	}
	return det;
}

/* Resultant of f(t,s) (t-degree m) and g(t,s) (t-degree n), viewed as
 * polynomials in t with coefficients polynomial in s. The resultant's
 * s-polynomial (degree <= m*n <= 9) is returned in monomial form.
 *
 * The Sylvester determinant is evaluated at Chebyshev nodes and the
 * resultant polynomial is recovered by a Vandermonde solve, which keeps
 * the interpolation well conditioned. */
static tsError
tsi_resultant(const tsReal f[4][4], size_t m,
              const tsReal g[4][4], size_t n,
              tsReal *res)
{
	const size_t deg = m * n;
	const size_t sz = m + n;
	const tsReal pi = 3.14159265358979323846;
	tsReal sys[10][11];
	tsReal xpoly[10];
	tsReal sample[10];
	size_t i, j, k, row, col;

	if (m == 0 || n == 0 || deg > 9)
		return TS_NO_RESULT;

	for (i = 0; i <= deg; i++) {
		/* Chebyshev node x_i in (-1, 1) mapped to s in (0, 1). */
		tsReal x = cos(pi * (2 * i + 1) / (2 * (deg + 1)));
		tsReal s = (x + 1) / 2;
		tsReal matrix[49];
		tsReal fv[4], gv[4];
		for (k = 0; k <= m; k++)
			fv[k] = tsi_poly_eval(f[k], n, s);
		for (k = 0; k <= n; k++)
			gv[k] = tsi_poly_eval(g[k], m, s);
		memset(matrix, 0, sizeof(tsReal) * sz * sz);
		/* Rows 0..n-1: shifted f; rows n..n+m-1: shifted g.
		 * Columns order powers (sz-1) down to 0. */
		for (row = 0; row < n; row++) {
			size_t shift = n - 1 - row;
			for (k = 0; k <= m; k++) {
				col = (sz - 1) - (shift + k);
				matrix[row * sz + col] = fv[k];
			}
		}
		for (row = 0; row < m; row++) {
			size_t shift = m - 1 - row;
			for (k = 0; k <= n; k++) {
				col = (sz - 1) - (shift + k);
				matrix[(n + row) * sz + col] = gv[k];
			}
		}
		sample[i] = tsi_determinant(matrix, sz);
		for (k = 0; k <= deg; k++) {
			tsReal xp = 1;
			for (j = 0; j < k; j++)
				xp *= x;
			sys[i][k] = xp;
		}
		sys[i][deg + 1] = sample[i];
	}

	/* Solve the Chebyshev-Vandermonde system for the coefficients of
	 * the resultant as a polynomial in x. */
	{
		const size_t N = deg + 1;
		for (i = 0; i < N; i++) {
			size_t pivot = i;
			for (k = i + 1; k < N; k++)
				if (fabs(sys[k][i]) >
				    fabs(sys[pivot][i]))
					pivot = k;
			if (pivot != i)
				for (j = 0; j <= N; j++) {
					tsReal tmp = sys[i][j];
					sys[i][j] = sys[pivot][j];
					sys[pivot][j] = tmp;
				}
			if (fabs(sys[i][i]) < 1e-300)
				return TS_NO_RESULT;
			for (k = 0; k < N; k++) {
				tsReal factor;
				if (k == i)
					continue;
				factor = sys[k][i] / sys[i][i];
				for (j = i; j <= N; j++)
					sys[k][j] -= factor * sys[i][j];
			}
		}
		for (i = 0; i < N; i++)
			xpoly[i] = sys[i][N] / sys[i][i];
	}

	/* x = 2s - 1, so res(s) = xpoly(-1 + 2s). */
	tsi_poly_restrict(xpoly, deg, -1, 2, res);
	for (k = deg + 1; k < 10; k++)
		res[k] = 0;
	return TS_SUCCESS;
}
/*! @} */


/*! @name Spline decomposition into interval curves
 * @{
 */

typedef struct
{
	tsi_curve *curves;
	size_t num;     /* number of original non-zero intervals */
	tsReal *bounds; /* num+1 distinct knot values */
	tsReal *spans;  /* original parameter length of each interval */
	size_t dim;
} tsi_decomposition;

static void
tsi_decomposition_free(tsi_decomposition *d)
{
	free(d->curves);
	free(d->bounds);
	free(d->spans);
	d->curves = NULL;
	d->bounds = NULL;
	d->spans = NULL;
	d->num = 0;
}

/* Builds one local polynomial curve per original knot interval. */
static tsError
tsi_decompose(const tsBSpline *spline, tsBSpline *beziers,
              tsi_decomposition *out)
{
	static const tsReal binom[4][4] = {
		{1, 0, 0, 0}, {1, 1, 0, 0},
		{1, 2, 1, 0}, {1, 3, 3, 1}
	};
	size_t dim, deg, order, nseg, i, d, k;
	const tsReal *ctrlp;
	const tsReal *knots;
	size_t num_knots;

	TSI_CALL(ts_bspline_to_beziers(spline, beziers, NULL));
	dim = ts_bspline_dimension(beziers);
	deg = ts_bspline_degree(beziers);
	order = deg + 1;
	nseg = ts_bspline_num_control_points(beziers) / order;
	ctrlp = ts_bspline_control_points_ptr(beziers);
	knots = ts_bspline_knots_ptr(spline);
	num_knots = ts_bspline_num_knots(spline);

	out->dim = dim;
	out->num = nseg;
	out->curves = (tsi_curve *) calloc(nseg, sizeof(tsi_curve));
	out->bounds = (tsReal *) calloc(nseg + 1, sizeof(tsReal));
	out->spans = (tsReal *) calloc(nseg, sizeof(tsReal));
	if (!out->curves || !out->bounds || !out->spans) {
		tsi_decomposition_free(out);
		return TS_MALLOC;
	}

	/* Distinct knot values of the original clamped knot vector. */
	{
		size_t nb = 0;
		out->bounds[nb++] = knots[0];
		for (i = 1; i < num_knots; i++) {
			if (knots[i] > out->bounds[nb - 1]) {
				if (nb > nseg) {
					tsi_decomposition_free(out);
					return TS_NUM_KNOTS;
				}
				out->bounds[nb++] = knots[i];
			}
		}
		if (nb != nseg + 1) {
			tsi_decomposition_free(out);
			return TS_NUM_KNOTS;
		}
	}
	for (i = 0; i < nseg; i++)
		out->spans[i] = out->bounds[i + 1] - out->bounds[i];

	for (i = 0; i < nseg; i++) {
		tsi_curve *c = &out->curves[i];
		const tsReal *seg = ctrlp + i * order * dim;
		c->deg = deg;
		c->dim = dim;
		for (d = 0; d < dim; d++) {
			tsReal bern[4];
			for (k = 0; k <= deg; k++)
				bern[k] = seg[k * dim + d];
			/* Bernstein -> monomial:
			 * p(t) = sum_j (sum_{k<=j} P_k C(d,k)
			 *         C(d-k,j-k) (-1)^(j-k)) t^j */
			for (k = 0; k < 4; k++)
				c->coef[d][k] = 0;
			for (k = 0; k <= deg; k++) {
				size_t j2;
				for (j2 = k; j2 <= deg; j2++) {
					tsReal factor = bern[k] *
						binom[deg][k] *
						binom[deg - k][j2 - k];
					if ((j2 - k) % 2)
						factor = -factor;
					c->coef[d][j2] += factor;
				}
			}
			tsi_monomial_to_bernstein(c->coef[d], deg,
			                          c->bez[d]);
		}
	}
	return TS_SUCCESS;
}
/*! @} */


/*! @name Dynamic result lists
 * @{
 */

#define TSI_DEFINE_LIST(name, type) \
typedef struct { type *data; size_t num, cap; } name##_list; \
static tsError \
name##_push(name##_list *l, const type *v) \
{ \
	if (l->num == l->cap) { \
		size_t ncap = l->cap ? l->cap * 2 : 8; \
		type *p = (type *) realloc(l->data, \
			ncap * sizeof(type)); \
		if (!p) return TS_MALLOC; \
		l->data = p; \
		l->cap = ncap; \
	} \
	l->data[l->num++] = *v; \
	return TS_SUCCESS; \
}

TSI_DEFINE_LIST(tsi_isolated, tsIntersection)
TSI_DEFINE_LIST(tsi_overlap, tsCoincidence)
TSI_DEFINE_LIST(tsi_pending, tsPendingBox)
/*! @} */


/*! @name Coincidence detection
 * @{
 */

/* Finds t = p*s + q such that a(t) and b(s) are the same polynomial in
 * every component. The candidate relation is derived from endpoint
 * correspondences of the most active component and accepted only if the
 * composed polynomials are identical component by component. */
static int
tsi_find_affine_relation(const tsi_curve *a, const tsi_curve *b,
                         tsReal *p_out, tsReal *q_out)
{
	tsReal active_scale = 0;
	int active = -1;
	size_t d, k;

	for (d = 0; d < a->dim; d++) {
		tsReal sc = 0;
		for (k = 1; k <= a->deg; k++)
			sc = tsi_max(sc, tsi_abs(a->coef[d][k]));
		if (sc > active_scale) {
			active_scale = sc;
			active = (int) d;
		}
	}
	if (active < 0)
		return 0;
	d = (size_t) active;
	{
		size_t da = tsi_poly_real_degree(a->coef[d], a->deg);
		size_t db = tsi_poly_real_degree(b->coef[d], b->deg);
		tsReal roots0[4], roots1[4];
		size_t nr0 = 0, nr1 = 0, r, r2;
		tsReal poly[4];
		tsReal tol = TS_INTERSECT_INTERNAL_EPS *
		             tsi_max(1.0, active_scale * 10);

		if (da == 0 || db != da)
			return 0;
		/* t0 with a_d(t0) = b_d(0). */
		for (k = 0; k <= a->deg; k++)
			poly[k] = a->coef[d][k];
		poly[0] -= b->coef[d][0];
		if (tsi_poly_real_roots(poly, a->deg, -1e-9, 1 + 1e-9,
		                        roots0, 4, &nr0) != TS_SUCCESS)
			return 0;
		/* t1 with a_d(t1) = b_d(1). */
		for (k = 0; k <= a->deg; k++)
			poly[k] = a->coef[d][k];
		poly[0] -= tsi_poly_eval(b->coef[d], b->deg, 1);
		if (tsi_poly_real_roots(poly, a->deg, -1e-9, 1 + 1e-9,
		                        roots1, 4, &nr1) != TS_SUCCESS)
			return 0;
		for (r = 0; r < nr0; r++) {
			for (r2 = 0; r2 < nr1; r2++) {
				tsReal q = roots0[r];
				tsReal p = roots1[r2] - roots0[r];
				size_t d2, k2;
				int ok = 1;
				if (fabs(p) < 1e-11)
					continue;
				for (d2 = 0; d2 < a->dim && ok; d2++) {
					tsReal composed[4];
					tsi_poly_restrict(a->coef[d2],
					                  a->deg, q, p,
					                  composed);
					for (k2 = 0; k2 <= a->deg; k2++) {
						tsReal ref = k2 <= b->deg ?
							b->coef[d2][k2] : 0;
						if (fabs(composed[k2] - ref) >
						    tol)
							ok = 0;
					}
				}
				if (ok) {
					*p_out = p;
					*q_out = q;
					return 1;
				}
			}
		}
	}
	return 0;
}

/* Records the maximal coincident segment of one interval pair, if the
 * polynomial restrictions are identical under an affine relation. */
static tsError
tsi_detect_coincidence(const tsi_decomposition *da,
                       const tsi_decomposition *db,
                       size_t ia, size_t ib,
                       tsi_overlap_list *overlaps)
{
	const tsi_curve *ca = &da->curves[ia];
	const tsi_curve *cb = &db->curves[ib];
	tsReal p, q;
	tsReal s_lo, s_hi, t_lo, t_hi;
	tsCoincidence rec;
	tsReal pa[3], pb[3];
	tsReal span_a = da->spans[ia];
	tsReal span_b = db->spans[ib];
	size_t d2;

	if (tsi_curve_is_constant(ca) || tsi_curve_is_constant(cb))
		return TS_SUCCESS;
	if (!tsi_find_affine_relation(ca, cb, &p, &q))
		return TS_SUCCESS;

	/* Intersect t = q + p*s with [0, 1]^2. */
	if (p > 0) {
		s_lo = tsi_max(0, -q / p);
		s_hi = tsi_min(1, (1 - q) / p);
	} else {
		s_lo = tsi_max(0, (1 - q) / p);
		s_hi = tsi_min(1, -q / p);
	}
	if (!(s_hi > s_lo) || s_hi - s_lo < 1e-11)
		return TS_SUCCESS;
	t_lo = q + p * s_lo;
	t_hi = q + p * s_hi;
	if (t_lo > t_hi) {
		tsReal tmp = t_lo;
		t_lo = t_hi;
		t_hi = tmp;
	}

	/* s(t) = (t - q) / p gives the b-parameter for every a-parameter,
	 * so the endpoint pairing stays correct for negative p as well. */
	memset(&rec, 0, sizeof(rec));
	rec.interval_a = ia;
	rec.interval_b = ib;
	rec.u_first = da->bounds[ia] + t_lo * span_a;
	rec.u_last = da->bounds[ia] + t_hi * span_a;
	rec.v_at_u_first = db->bounds[ib] +
	                   ((t_lo - q) / p) * span_b;
	rec.v_at_u_last = db->bounds[ib] +
	                  ((t_hi - q) / p) * span_b;
	/* v = alpha u + beta, with t = (u - U0)/span_a and
	 * s = (t - q)/p. */
	rec.alpha = span_b / (p * span_a);
	rec.beta = db->bounds[ib] - span_b * q / p -
	           rec.alpha * da->bounds[ia];

	tsi_bezier_eval(ca->bez, ca->dim, ca->deg, t_lo, pa);
	tsi_bezier_eval(cb->bez, cb->dim, cb->deg,
	                (t_lo - q) / p, pb);
	for (d2 = 0; d2 < 3; d2++)
		rec.point_first[d2] = (pa[d2] + pb[d2]) / 2;
	tsi_bezier_eval(ca->bez, ca->dim, ca->deg, t_hi, pa);
	tsi_bezier_eval(cb->bez, cb->dim, cb->deg,
	                (t_hi - q) / p, pb);
	for (d2 = 0; d2 < 3; d2++)
		rec.point_last[d2] = (pa[d2] + pb[d2]) / 2;
	return tsi_overlap_push(overlaps, &rec);
}

/* 1 if (u, v) lies on a recorded affine coincidence. */
static int
tsi_on_coincidence(const tsi_overlap_list *l,
                   tsReal u, tsReal v, tsReal tol_v)
{
	size_t i;
	for (i = 0; i < l->num; i++) {
		const tsCoincidence *c = &l->data[i];
		if (u >= c->u_first - 4 * tol_v &&
		    u <= c->u_last + 4 * tol_v &&
		    fabs(v - (c->alpha * u + c->beta)) <= 4 * tol_v)
			return 1;
	}
	return 0;
}
/*! @} */


/*! @name Seed generation and Newton refinement
 * @{
 */

typedef struct
{
	tsReal t, s;
} tsi_seed;

#define TSI_MAX_SEEDS 256

/* Univariate roots on the four edges of the local parameter box. */
static tsError
tsi_edge_seeds(const tsi_curve *a, const tsi_curve *b,
               tsi_seed *seeds, size_t *num_seeds)
{
	size_t d, k, edge, i;
	for (d = 0; d < a->dim; d++) {
		for (edge = 0; edge < 2; edge++) {
			tsReal poly[4];
			tsReal roots[10];
			size_t nr = 0;
			tsReal av = tsi_poly_eval(a->coef[d], a->deg,
			                          edge ? 1.0 : 0.0);
			for (k = 0; k <= b->deg; k++)
				poly[k] = -b->coef[d][k];
			poly[0] += av;
			TSI_CALL(tsi_poly_real_roots(
				poly, b->deg, 0, 1, roots, 10, &nr));
			for (i = 0; i < nr; i++) {
				tsi_seed seed;
				if (*num_seeds >= TSI_MAX_SEEDS)
					return TS_NO_RESULT;
				seed.t = edge ? 1.0 : 0.0;
				seed.s = roots[i];
				seeds[(*num_seeds)++] = seed;
			}
		}
		for (edge = 0; edge < 2; edge++) {
			tsReal poly[4];
			tsReal roots[10];
			size_t nr = 0;
			tsReal bv = tsi_poly_eval(b->coef[d], b->deg,
			                          edge ? 1.0 : 0.0);
			for (k = 0; k <= a->deg; k++)
				poly[k] = a->coef[d][k];
			poly[0] -= bv;
			TSI_CALL(tsi_poly_real_roots(
				poly, a->deg, 0, 1, roots, 10, &nr));
			for (i = 0; i < nr; i++) {
				tsi_seed seed;
				if (*num_seeds >= TSI_MAX_SEEDS)
					return TS_NO_RESULT;
				seed.t = roots[i];
				seed.s = edge ? 1.0 : 0.0;
				seeds[(*num_seeds)++] = seed;
			}
		}
	}
	return TS_SUCCESS;
}

/* 1 if the two interval curves are the same polynomial under the same
 * local parametrization (the diagonal coincidence case). */
static int
tsi_curves_same_param(const tsi_curve *a, const tsi_curve *b)
{
	size_t d, k;
	tsReal scale = 0;
	if (a->deg != b->deg || a->dim != b->dim)
		return 0;
	for (d = 0; d < a->dim; d++)
		for (k = 0; k <= a->deg; k++)
			scale = tsi_max(scale,
			                tsi_abs(a->coef[d][k]));
	if (tsi_is_zero(scale))
		return 0;
	for (d = 0; d < a->dim; d++)
		for (k = 0; k <= a->deg; k++)
			if (fabs(a->coef[d][k] - b->coef[d][k]) >
			    TS_INTERSECT_INTERNAL_EPS *
			    tsi_max(1.0, scale * 10))
				return 0;
	return 1;
}

/* Interior seeds from the resultant eliminating t of two component
 * equations. When @p identical is non-zero, the two curves are the same
 * polynomial, so both equations contain the trivial factor (t - s); the
 * factor is divided out algebraically so the resultant exposes the
 * off-diagonal self-intersections instead of vanishing identically. */
static tsError
tsi_resultant_seeds(const tsi_curve *a, const tsi_curve *b,
                    size_t d1, size_t d2, int identical,
                    tsi_seed *seeds, size_t *num_seeds)
{
	tsReal f[4][4], g[4][4];
	tsReal res[10];
	tsReal s_roots[10];
	size_t mt = 0, gt = 0, k, i, nr;

	memset(f, 0, sizeof(f));
	memset(g, 0, sizeof(g));
	if (identical) {
		/* Q(t,s) = (A(t) - A(s)) / (t - s)
		 *        = sum_k a_k sum_{j=0}^{k-1} t^(k-1-j) s^j */
		for (k = 0; k <= a->deg; k++) {
			size_t j;
			for (j = 0; j < k; j++) {
				f[k - 1 - j][j] +=
					a->coef[d1][k];
				g[k - 1 - j][j] +=
					a->coef[d2][k];
			}
		}
	} else {
		for (k = 0; k <= a->deg; k++)
			f[k][0] = a->coef[d1][k];
		for (k = 0; k <= b->deg; k++)
			f[0][k] -= b->coef[d1][k];
		for (k = 0; k <= a->deg; k++)
			g[k][0] = a->coef[d2][k];
		for (k = 0; k <= b->deg; k++)
			g[0][k] -= b->coef[d2][k];
	}

	for (k = 1; k <= a->deg; k++) {
		if (!tsi_is_zero(f[k][0])) mt = k;
		if (!tsi_is_zero(g[k][0])) gt = k;
	}
	if (identical) {
		/* After division the t-degree drops by one. */
		mt = 0;
		gt = 0;
		for (k = 1; k < a->deg; k++) {
			size_t j;
			for (j = 0; j < 4; j++) {
				if (!tsi_is_zero(f[k][j])) mt = k;
				if (!tsi_is_zero(g[k][j])) gt = k;
			}
		}
		/* Highest possible t-power is deg-1 in column 0. */
		for (i = 0; i < 4; i++) {
			if (!tsi_is_zero(f[a->deg - 1][i])) mt = a->deg - 1;
			if (!tsi_is_zero(g[a->deg - 1][i])) gt = a->deg - 1;
		}
	}
	if (mt == 0 || gt == 0)
		return TS_SUCCESS;
	TSI_CALL(tsi_resultant(f, mt, g, gt, res));
	{
		/* An identically vanishing resultant means the two
		 * component equations share a common factor and hence a
		 * whole continuum of solutions that is not an affine
		 * coincidence. The caller must leave the box pending
		 * rather than report a (false) empty intersection. */
		tsReal res_scale = 0;
		tsReal in_scale = 0;
		size_t zi;
		for (zi = 0; zi <= mt * gt; zi++)
			res_scale = tsi_max(res_scale,
			                    tsi_abs(res[zi]));
		for (zi = 0; zi < 4; zi++) {
			size_t zj;
			for (zj = 0; zj < 4; zj++) {
				in_scale = tsi_max(
					in_scale, tsi_abs(f[zi][zj]));
				in_scale = tsi_max(
					in_scale, tsi_abs(g[zi][zj]));
			}
		}
		if (res_scale <= in_scale * 1e-12)
			return TS_NO_RESULT;
	}
	/* Remove determinant roundoff so the Sturm chain sees the true
	 * degree of the resultant rather than a noise-inflated one. */
	tsi_poly_normalize(res, mt * gt, 1e-10);
	nr = 0;
	TSI_CALL(tsi_poly_real_roots(res, mt * gt, 0, 1,
	                             s_roots, 10, &nr));
	for (i = 0; i < nr; i++) {
		tsReal poly_t[4];
		tsReal t_roots[4];
		size_t tr = 0, j;
		if (identical) {
			/* Solve Q_d1(t, s) = 0 for t. */
			for (k = 0; k <= mt; k++)
				poly_t[k] =
					tsi_poly_eval(f[k], a->deg - 1,
					              s_roots[i]);
		} else {
			for (k = 0; k <= a->deg; k++)
				poly_t[k] = f[k][0];
			poly_t[0] += tsi_poly_eval(
				f[0], b->deg, s_roots[i]);
		}
		TSI_CALL(tsi_poly_real_roots(
			poly_t, identical ? mt : a->deg,
			0, 1, t_roots, 4, &tr));
		for (j = 0; j < tr; j++) {
			tsi_seed seed;
			if (*num_seeds >= TSI_MAX_SEEDS)
				return TS_NO_RESULT;
			seed.t = t_roots[j];
			seed.s = s_roots[i];
			seeds[(*num_seeds)++] = seed;
		}
	}
	return TS_SUCCESS;
}

/* Newton refinement on one component pair. A singular Jacobian (a
 * tangency) simply leaves the seed untouched. */
static void
tsi_newton_refine(const tsi_curve *a, const tsi_curve *b,
                  size_t d1, size_t d2, tsReal *t, tsReal *s)
{
	int iter;
	for (iter = 0; iter < 8; iter++) {
		tsReal da1[4], da2[4], db1[4], db2[4];
		tsReal J[4], rhs[2], det;
		tsReal f1, f2;
		tsi_poly_deriv(a->coef[d1], a->deg, da1);
		tsi_poly_deriv(a->coef[d2], a->deg, da2);
		tsi_poly_deriv(b->coef[d1], b->deg, db1);
		tsi_poly_deriv(b->coef[d2], b->deg, db2);
		f1 = tsi_poly_eval(a->coef[d1], a->deg, *t) -
		     tsi_poly_eval(b->coef[d1], b->deg, *s);
		f2 = tsi_poly_eval(a->coef[d2], a->deg, *t) -
		     tsi_poly_eval(b->coef[d2], b->deg, *s);
		J[0] = tsi_poly_eval(da1, a->deg - 1, *t);
		J[2] = tsi_poly_eval(da2, a->deg - 1, *t);
		J[1] = -tsi_poly_eval(db1, b->deg - 1, *s);
		J[3] = -tsi_poly_eval(db2, b->deg - 1, *s);
		det = J[0] * J[3] - J[1] * J[2];
		if (fabs(det) < 1e-300)
			return;
		rhs[0] = (J[3] * f1 - J[1] * f2) / det;
		rhs[1] = (-J[2] * f1 + J[0] * f2) / det;
		*t -= rhs[0];
		*s -= rhs[1];
		if (*t < -1e-9 || *t > 1 + 1e-9 ||
		    *s < -1e-9 || *s > 1 + 1e-9)
			return;
		*t = tsi_min(1, tsi_max(0, *t));
		*s = tsi_min(1, tsi_max(0, *s));
		if (fabs(rhs[0]) < 1e-13 && fabs(rhs[1]) < 1e-13)
			break;
	}
}

static tsReal
tsi_seed_distance(const tsi_curve *ca, const tsi_curve *cb,
                  tsReal t, tsReal s)
{
	tsReal pa[3], pb[3];
	tsReal sum = 0;
	size_t d;
	tsi_bezier_eval(ca->bez, ca->dim, ca->deg, t, pa);
	tsi_bezier_eval(cb->bez, cb->dim, cb->deg, s, pb);
	for (d = 0; d < ca->dim; d++) {
		tsReal e = pa[d] - pb[d];
		sum += e * e;
	}
	return (tsReal) sqrt(sum);
}
/*! @} */


/*! @name Worklist and emission
 * @{
 */

typedef struct
{
	size_t ia, ib;
	tsReal u0, u1, v0, v1; /* original parameter bounds */
	int full;              /* covers the whole interval pair */
} tsi_workbox;

typedef struct
{
	tsi_workbox *data;
	size_t num, cap;
} tsi_worklist;

static tsError
tsi_worklist_push(tsi_worklist *l, const tsi_workbox *v)
{
	if (l->num == l->cap) {
		size_t ncap = l->cap ? l->cap * 2 : 32;
		tsi_workbox *p = (tsi_workbox *) realloc(
			l->data, ncap * sizeof(tsi_workbox));
		if (!p)
			return TS_MALLOC;
		l->data = p;
		l->cap = ncap;
	}
	l->data[l->num++] = *v;
	return TS_SUCCESS;
}

static tsReal
tsi_to_local(const tsi_decomposition *d, size_t i, tsReal u)
{
	return (u - d->bounds[i]) / d->spans[i];
}

static tsError
tsi_emit_roots(const tsi_decomposition *da,
               const tsi_decomposition *db,
               const tsi_workbox *box, const tsi_curve *ca,
               const tsi_curve *cb,
               tsReal spatial_tol, tsReal tol_a, tsReal tol_b,
               const tsi_seed *seeds, size_t num_seeds,
               const tsi_overlap_list *overlaps,
               tsi_isolated_list *isolated)
{
	size_t i;
	for (i = 0; i < num_seeds; i++) {
		tsReal t = seeds[i].t, s = seeds[i].s;
		tsReal best_t, best_s;
		tsReal best_dist;
		tsReal pa[3], pb[3];
		tsReal u, v;
		size_t ia, ib, d, j2;
		tsIntersection rec;
		int dup = 0;

		/* Algebraic seeds are isolated inside the box; anything
		 * outside a small boundary margin is not a box root. */
		if (t < -1e-7 || t > 1 + 1e-7 ||
		    s < -1e-7 || s > 1 + 1e-7)
			continue;
		t = tsi_min(1, tsi_max(0, t));
		s = tsi_min(1, tsi_max(0, s));
		best_t = t;
		best_s = s;

		/* Refine on every component pair and keep the closest
		 * candidate; the final tolerance test is the only proof
		 * that the seed is an actual intersection. Every refined
		 * candidate is projected back into the box first, so an
		 * escaping Newton step can never leave the domain. */
		best_dist = tsi_seed_distance(ca, cb, t, s);
		{
			const size_t pairs[3][2] = {
				{0, 1}, {0, 2}, {1, 2}
			};
			size_t pi;
			for (pi = 0; pi < (da->dim == 2 ? 1 : 3); pi++) {
				tsReal tt = t, ss = s;
				tsReal dist;
				tsi_newton_refine(ca, cb,
				                  pairs[pi][0],
				                  pairs[pi][1],
				                  &tt, &ss);
				tt = tsi_min(1, tsi_max(0, tt));
				ss = tsi_min(1, tsi_max(0, ss));
				dist = tsi_seed_distance(ca, cb, tt, ss);
				if (dist < best_dist) {
					best_dist = dist;
					best_t = tt;
					best_s = ss;
				}
			}
		}
		if (best_dist > spatial_tol)
			continue;

		tsi_bezier_eval(ca->bez, ca->dim, ca->deg, best_t, pa);
		tsi_bezier_eval(cb->bez, cb->dim, cb->deg, best_s, pb);
		/* best_t/best_s are local to the current box; map them
		 * back through the box's own original bounds. The
		 * interval identity is the box's own interval, so the two
		 * sides of a true break keep separate identities. */
		u = box->u0 + best_t * (box->u1 - box->u0);
		v = box->v0 + best_s * (box->v1 - box->v0);
		ia = box->ia;
		ib = box->ib;
		if (tsi_on_coincidence(overlaps, u, v, tol_b))
			continue;

		for (j2 = 0; j2 < isolated->num; j2++) {
			const tsIntersection *x = &isolated->data[j2];
			tsReal pdiff = 0;
			size_t d3;
			if (x->interval_a != ia ||
			    x->interval_b != ib)
				continue;
			if (fabs(x->u - u) > 2 * tol_a ||
			    fabs(x->v - v) > 2 * tol_b)
				continue;
			for (d3 = 0; d3 < 3; d3++) {
				tsReal e = x->point[d3] - pa[d3];
				pdiff += e * e;
			}
			/* Same parameter pair and same location: a
			 * duplicate algebraic seed. A different location
			 * at the same parameter pair cannot occur for a
			 * continuous interval. */
			if (sqrt(pdiff) <= spatial_tol) {
				dup = 1;
				break;
			}
		}
		if (dup)
			continue;

		memset(&rec, 0, sizeof(rec));
		rec.interval_a = ia;
		rec.interval_b = ib;
		rec.u = u;
		rec.v = v;
		rec.u_first = tsi_max(da->bounds[ia], u - tol_a / 2);
		rec.u_last = tsi_min(da->bounds[ia + 1],
		                     u + tol_a / 2);
		rec.v_first = tsi_max(db->bounds[ib], v - tol_b / 2);
		rec.v_last = tsi_min(db->bounds[ib + 1],
		                     v + tol_b / 2);
		for (d = 0; d < 3; d++)
			rec.point[d] = (pa[d] + pb[d]) / 2;
		TSI_CALL(tsi_isolated_push(isolated, &rec));
	}
	return TS_SUCCESS;
}

static int
tsi_isolated_less(const tsIntersection *x, const tsIntersection *y)
{
	if (x->interval_a != y->interval_a)
		return x->interval_a < y->interval_a;
	if (x->interval_b != y->interval_b)
		return x->interval_b < y->interval_b;
	if (!tsi_equal(x->u, y->u))
		return x->u < y->u;
	return x->v < y->v;
}

static int
tsi_overlap_less(const tsCoincidence *x, const tsCoincidence *y)
{
	if (x->interval_a != y->interval_a)
		return x->interval_a < y->interval_a;
	if (x->interval_b != y->interval_b)
		return x->interval_b < y->interval_b;
	return x->u_first < y->u_first;
}

static int
tsi_pending_less(const tsPendingBox *x, const tsPendingBox *y)
{
	if (x->interval_a != y->interval_a)
		return x->interval_a < y->interval_a;
	if (x->interval_b != y->interval_b)
		return x->interval_b < y->interval_b;
	if (!tsi_equal(x->u_first, y->u_first))
		return x->u_first < y->u_first;
	return x->v_first < y->v_first;
}

/* Solves one full interval pair algebraically. All edge and resultant
 * seeds are generated up front on the complete [0,1]^2 box, refined with
 * Newton iterations, and accepted only when the back-substituted
 * locations agree within the spatial tolerance. Returns TS_NO_RESULT when
 * the seed buffer overflows; the caller then leaves the pair pending. */
static tsError
tsi_solve_pair(const tsi_decomposition *da,
               const tsi_decomposition *db,
               const tsi_workbox *box,
               const tsi_curve *ca, const tsi_curve *cb,
               tsReal spatial_tol, tsReal tol_a, tsReal tol_b,
               const tsi_overlap_list *overlaps,
               tsi_isolated_list *isolated)
{
	tsi_seed seeds[TSI_MAX_SEEDS];
	size_t nseeds = 0;
	int identical = tsi_curves_same_param(ca, cb);

	memset(seeds, 0, sizeof(seeds));
	TSI_CALL(tsi_edge_seeds(ca, cb, seeds, &nseeds));
	if (da->dim == 2) {
		TSI_CALL(tsi_resultant_seeds(ca, cb, 0, 1,
		                             identical, seeds, &nseeds));
	} else {
		TSI_CALL(tsi_resultant_seeds(ca, cb, 0, 1,
		                             identical, seeds, &nseeds));
		TSI_CALL(tsi_resultant_seeds(ca, cb, 0, 2,
		                             identical, seeds, &nseeds));
		TSI_CALL(tsi_resultant_seeds(ca, cb, 1, 2,
		                             identical, seeds, &nseeds));
	}
	TSI_CALL(tsi_emit_roots(da, db, box, ca, cb,
	                        spatial_tol, tol_a, tol_b,
	                        seeds, nseeds, overlaps, isolated));
	return TS_SUCCESS;
}
/*! @} */


/*! @name Public API
 * @{
 */

tsIntersections
ts_intersections_init(void)
{
	tsIntersections r;
	r.isolated = NULL;
	r.num_isolated = 0;
	r.overlaps = NULL;
	r.num_overlaps = 0;
	r.pending = NULL;
	r.num_pending = 0;
	r.complete = 0;
	r.boxes_expanded = 0;
	r.reason = TS_INTERSECTION_COMPLETE;
	return r;
}

tsError
ts_intersections_copy(const tsIntersections *src,
                      tsIntersections *dest,
                      tsStatus *status)
{
	tsIntersections tmp = ts_intersections_init();
	if (src->num_isolated) {
		tmp.isolated = (tsIntersection *) malloc(
			src->num_isolated * sizeof(tsIntersection));
		if (!tmp.isolated)
			TS_RETURN_0(status, TS_MALLOC, "out of memory")
		memcpy(tmp.isolated, src->isolated,
		       src->num_isolated * sizeof(tsIntersection));
		tmp.num_isolated = src->num_isolated;
	}
	if (src->num_overlaps) {
		tmp.overlaps = (tsCoincidence *) malloc(
			src->num_overlaps * sizeof(tsCoincidence));
		if (!tmp.overlaps) {
			free(tmp.isolated);
			TS_RETURN_0(status, TS_MALLOC, "out of memory")
		}
		memcpy(tmp.overlaps, src->overlaps,
		       src->num_overlaps * sizeof(tsCoincidence));
		tmp.num_overlaps = src->num_overlaps;
	}
	if (src->num_pending) {
		tmp.pending = (tsPendingBox *) malloc(
			src->num_pending * sizeof(tsPendingBox));
		if (!tmp.pending) {
			free(tmp.isolated);
			free(tmp.overlaps);
			TS_RETURN_0(status, TS_MALLOC, "out of memory")
		}
		memcpy(tmp.pending, src->pending,
		       src->num_pending * sizeof(tsPendingBox));
		tmp.num_pending = src->num_pending;
	}
	tmp.complete = src->complete;
	tmp.boxes_expanded = src->boxes_expanded;
	tmp.reason = src->reason;
	ts_intersections_free(dest);
	*dest = tmp;
	TS_RETURN_SUCCESS(status)
}

void
ts_intersections_free(tsIntersections *result)
{
	free(result->isolated);
	free(result->overlaps);
	free(result->pending);
	*result = ts_intersections_init();
}

static tsError
tsi_validate_spline(const tsBSpline *s)
{
	const tsReal *ctrlp;
	const tsReal *knots;
	size_t dim, deg, n, i, num_knots;
	if (s == NULL || s->pImpl == NULL)
		return TS_NO_RESULT;
	dim = ts_bspline_dimension(s);
	deg = ts_bspline_degree(s);
	n = ts_bspline_num_control_points(s);
	if (dim != 2 && dim != 3)
		return TS_DIM_ZERO;
	if (deg < 1 || deg > 3)
		return TS_DEG_GE_NCTRLP;
	if (n <= deg)
		return TS_DEG_GE_NCTRLP;
	ctrlp = ts_bspline_control_points_ptr(s);
	for (i = 0; i < n * dim; i++) {
		if (!tsi_is_finite(ctrlp[i]))
			return TS_NO_RESULT;
		if (fabs(ctrlp[i]) > 100)
			return TS_NO_RESULT;
	}
	knots = ts_bspline_knots_ptr(s);
	num_knots = ts_bspline_num_knots(s);
	for (i = 0; i < num_knots; i++) {
		if (!tsi_is_finite(knots[i]) || fabs(knots[i]) > 100)
			return TS_NO_RESULT;
	}
	/* Clamped: degree+1 equal end knots on both sides. */
	for (i = 0; i <= deg; i++) {
		if (!tsi_equal(knots[i], knots[0]) ||
		    !tsi_equal(knots[num_knots - 1 - i], knots[num_knots - 1]))
			return TS_NO_RESULT;
	}
	for (i = 0; i + 1 < num_knots; i++) {
		if (knots[i + 1] < knots[i])
			return TS_NO_RESULT;
		if (knots[i + 1] > knots[i] &&
		    knots[i + 1] - knots[i] < 1e-4)
			return TS_NO_RESULT;
	}
	/* Fully constant splines are explicitly rejected. */
	{
		int constant = 1;
		for (i = dim; i < n * dim && constant; i++)
			if (!tsi_equal(ctrlp[i], ctrlp[i % dim]))
				constant = 0;
		if (constant)
			return TS_NO_RESULT;
	}
	return TS_SUCCESS;
}

tsError
ts_bspline_intersect(const tsBSpline *a,
                     const tsBSpline *b,
                     tsReal spatial_tolerance,
                     tsReal param_tolerance_a,
                     tsReal param_tolerance_b,
                     size_t box_budget,
                     tsIntersections *result,
                     tsStatus *status)
{
	tsError err;
	tsBSpline bez_a = ts_bspline_init();
	tsBSpline bez_b = ts_bspline_init();
	tsi_decomposition da = {0}, db = {0};
	tsi_worklist work = {0};
	tsi_isolated_list isolated = {0};
	tsi_overlap_list overlaps = {0};
	tsi_pending_list pending = {0};
	tsIntersections built;
	size_t ia, ib;
	size_t boxes_expanded = 0;
	int reason = TS_INTERSECTION_COMPLETE;

	if (result == NULL)
		TS_RETURN_0(status, TS_NO_RESULT, "null result object")
	err = tsi_validate_spline(a);
	if (err)
		TS_RETURN_0(status, err, "invalid first spline")
	err = tsi_validate_spline(b);
	if (err)
		TS_RETURN_0(status, err, "invalid second spline")
	if (ts_bspline_dimension(a) != ts_bspline_dimension(b))
		TS_RETURN_0(status, TS_DIM_ZERO,
		            "splines must have matching dimensions")
	if (spatial_tolerance < 1e-8 || spatial_tolerance > 1e-4 ||
	    param_tolerance_a < 1e-8 || param_tolerance_a > 1e-4 ||
	    param_tolerance_b < 1e-8 || param_tolerance_b > 1e-4)
		TS_RETURN_0(status, TS_NO_RESULT,
		            "tolerances must be in [1e-8, 1e-4]")
	if (box_budget == 0)
		TS_RETURN_0(status, TS_NO_RESULT,
		            "box budget must be positive")

	memset(&built, 0, sizeof(built));
	TS_TRY(try, err, status)
		TS_CALL(try, err, tsi_decompose(a, &bez_a, &da))
		TS_CALL(try, err, tsi_decompose(b, &bez_b, &db))

		for (ia = 0; ia < da.num; ia++) {
			for (ib = 0; ib < db.num; ib++) {
				tsi_workbox wb;
				memset(&wb, 0, sizeof(wb));
				wb.ia = ia;
				wb.ib = ib;
				wb.u0 = da.bounds[ia];
				wb.u1 = da.bounds[ia + 1];
				wb.v0 = db.bounds[ib];
				wb.v1 = db.bounds[ib + 1];
				wb.full = 1;
				TS_CALL(try, err,
				        tsi_worklist_push(&work, &wb))
			}
		}

		while (work.num > 0) {
			tsi_workbox wb = work.data[--work.num];
			tsi_curve ca, cb;
			tsReal t0, t1, s0, s1;
			tsReal lower;
			tsReal wu, wv;
			tsError solve_err;

			t0 = tsi_to_local(&da, wb.ia, wb.u0);
			t1 = tsi_to_local(&da, wb.ia, wb.u1);
			s0 = tsi_to_local(&db, wb.ib, wb.v0);
			s1 = tsi_to_local(&db, wb.ib, wb.v1);
			tsi_curve_restrict(&da.curves[wb.ia],
			                   t0, t1, &ca);
			tsi_curve_restrict(&db.curves[wb.ib],
			                   s0, s1, &cb);

			/* Conservative exclusion via the convex hull
			 * property: disjoint bounding boxes cannot meet. */
			lower = tsi_lower_bound(&ca, &cb);
			if (lower > spatial_tolerance)
				continue;

			if (boxes_expanded >= box_budget) {
				tsPendingBox pb;
				memset(&pb, 0, sizeof(pb));
				pb.interval_a = wb.ia;
				pb.interval_b = wb.ib;
				pb.u_first = wb.u0;
				pb.u_last = wb.u1;
				pb.v_first = wb.v0;
				pb.v_last = wb.v1;
				TS_CALL(try, err,
				        tsi_pending_push(&pending, &pb))
				reason = TS_INTERSECTION_BUDGET_EXHAUSTED;
				continue;
			}
			boxes_expanded++;

			if (wb.full)
				TS_CALL(try, err, tsi_detect_coincidence(
					&da, &db, wb.ia, wb.ib, &overlaps))

			/* Complete algebraic solve of this box. */
			solve_err = tsi_solve_pair(
				&da, &db, &wb, &ca, &cb,
				spatial_tolerance,
				param_tolerance_a, param_tolerance_b,
				&overlaps, &isolated);
			if (solve_err == TS_SUCCESS) {
				/* The resultant enumerates every root of
				 * the box, so the whole box is classified. */
				continue;
			}

			/* Solver could not separate the candidates. Split
			 * the box for better conditioning, or record a
			 * pending box once the precision floor is hit. */
			wu = wb.u1 - wb.u0;
			wv = wb.v1 - wb.v0;
			if ((wu <= param_tolerance_a &&
			     wv <= param_tolerance_b) ||
			    (wu <= TS_INTERSECT_PRECISION_FLOOR *
			           da.spans[wb.ia] &&
			     wv <= TS_INTERSECT_PRECISION_FLOOR *
			           db.spans[wb.ib])) {
				tsPendingBox pb;
				memset(&pb, 0, sizeof(pb));
				pb.interval_a = wb.ia;
				pb.interval_b = wb.ib;
				pb.u_first = wb.u0;
				pb.u_last = wb.u1;
				pb.v_first = wb.v0;
				pb.v_last = wb.v1;
				TS_CALL(try, err,
				        tsi_pending_push(&pending, &pb))
				if (reason == TS_INTERSECTION_COMPLETE)
					reason = TS_INTERSECTION_PRECISION_LIMIT;
			} else {
				tsi_workbox c1 = wb, c2 = wb;
				c1.full = 0;
				c2.full = 0;
				if (wu / da.spans[wb.ia] >=
				    wv / db.spans[wb.ib]) {
					tsReal mid = (wb.u0 + wb.u1) / 2;
					c1.u1 = mid;
					c2.u0 = mid;
				} else {
					tsReal mid = (wb.v0 + wb.v1) / 2;
					c1.v1 = mid;
					c2.v0 = mid;
				}
				TS_CALL(try, err,
				        tsi_worklist_push(&work, &c1))
				TS_CALL(try, err,
				        tsi_worklist_push(&work, &c2))
			}
		}

		/* Merge duplicate reports on a continuous shared knot into
		 * the right-hand interval. The two sides of a true break
		 * (different locations) are deliberately left untouched. */
		{
			char *keep = (char *) calloc(
				isolated.num ? isolated.num : 1,
				sizeof(char));
			size_t x, y, kept = 0;
			if (!keep)
				TS_THROW_0(try, err, status,
				           TS_MALLOC, "out of memory")
			for (x = 0; x < isolated.num; x++)
				keep[x] = 1;
			for (x = 0; x < isolated.num; x++) {
				if (!keep[x])
					continue;
				for (y = x + 1; y < isolated.num; y++) {
					tsReal pdiff = 0;
					size_t d3;
					int knot_a, knot_b, right;
					if (!keep[y])
						continue;
					if (fabs(isolated.data[x].u -
					         isolated.data[y].u) >
					    4 * param_tolerance_a ||
					    fabs(isolated.data[x].v -
					         isolated.data[y].v) >
					    4 * param_tolerance_b)
						continue;
					for (d3 = 0; d3 < 3; d3++) {
						tsReal e = isolated.data[x].point[d3] -
						           isolated.data[y].point[d3];
						pdiff += e * e;
					}
					if (sqrt(pdiff) > spatial_tolerance)
						continue; /* true break */
					/* Same point and parameter pair: this is the
					 * continuous-knot duplicate; keep the
					 * report on the right-hand interval. */
					knot_a = (int) isolated.data[y].interval_a -
					         (int) isolated.data[x].interval_a;
					knot_b = (int) isolated.data[y].interval_b -
					         (int) isolated.data[x].interval_b;
					if (knot_a < -1 || knot_a > 1 ||
					    knot_b < -1 || knot_b > 1 ||
					    (knot_a == 0 && knot_b == 0))
						continue;
					right = (knot_a >= 0 && knot_b >= 0) ?
						(int) y : (int) x;
					if (right == (int) x) {
						keep[y] = 0;
					} else {
						keep[x] = 0;
						break;
					}
				}
			}
			for (x = 0; x < isolated.num; x++) {
				if (keep[x]) {
					if (kept != x)
						isolated.data[kept] =
							isolated.data[x];
					kept++;
				}
			}
			isolated.num = kept;
			free(keep);
		}

		/* Deterministic ordering of all result arrays. */
		{
			size_t x, y;
			for (x = 0; x < isolated.num; x++)
				for (y = x + 1; y < isolated.num; y++)
					if (tsi_isolated_less(
						    &isolated.data[y],
						    &isolated.data[x])) {
						tsIntersection tmp2 =
							isolated.data[x];
						isolated.data[x] =
							isolated.data[y];
						isolated.data[y] = tmp2;
					}
			for (x = 0; x < overlaps.num; x++)
				for (y = x + 1; y < overlaps.num; y++)
					if (tsi_overlap_less(
						    &overlaps.data[y],
						    &overlaps.data[x])) {
						tsCoincidence tmp2 =
							overlaps.data[x];
						overlaps.data[x] =
							overlaps.data[y];
						overlaps.data[y] = tmp2;
					}
			for (x = 0; x < pending.num; x++)
				for (y = x + 1; y < pending.num; y++)
					if (tsi_pending_less(
						    &pending.data[y],
						    &pending.data[x])) {
						tsPendingBox tmp2 =
							pending.data[x];
						pending.data[x] =
							pending.data[y];
						pending.data[y] = tmp2;
					}
		}

		built.isolated = isolated.data;
		built.num_isolated = isolated.num;
		built.overlaps = overlaps.data;
		built.num_overlaps = overlaps.num;
		built.pending = pending.data;
		built.num_pending = pending.num;
		built.complete = pending.num == 0 ? 1 : 0;
		built.boxes_expanded = boxes_expanded;
		built.reason = pending.num == 0 ?
			TS_INTERSECTION_COMPLETE : reason;

		/* Success (complete or pending): replace atomically. */
		ts_intersections_free(result);
		*result = built;
	TS_CATCH(err)
		/* On error the caller's result object is untouched. */
	TS_FINALLY
		ts_bspline_free(&bez_a);
		ts_bspline_free(&bez_b);
		tsi_decomposition_free(&da);
		tsi_decomposition_free(&db);
		free(work.data);
		if (err) {
			free(isolated.data);
			free(overlaps.data);
			free(pending.data);
		}
	TS_END_TRY_RETURN(err)
}
/*! @} */

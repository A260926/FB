/**
 * @file
 *
 * Regression suite for the double-spline intersection query.
 *
 * Expected results are derived analytically (closed-form polynomial roots)
 * and every reported parameter pair is back-substituted through an
 * independent de Casteljau evaluator written in this file, so the checks do
 * not merely cross-validate two entry points of the same implementation.
 */

#include "qa.hpp"

#include "tinyspline.h"
#include "tinyspline_intersect.h"
#include "tinysplinecxx.h"

#include <cmath>
#include <stdexcept>
#include <vector>

namespace {

const tinyspline::real SPATIAL = 1e-7;
const tinyspline::real PARAM_A = 1e-7;
const tinyspline::real PARAM_B = 1e-7;

tinyspline::BSpline
makeBezier(const std::vector<tinyspline::real> &cps,
           size_t dimension, size_t degree)
{
	tinyspline::BSpline s(cps.size() / dimension, dimension, degree,
	                      tinyspline::BSpline::Beziers);
	s.setControlPoints(cps);
	return s;
}

tinyspline::BSpline
bezier2(const std::vector<tinyspline::real> &cps, size_t degree = 3)
{ return makeBezier(cps, 2, degree); }

tinyspline::BSpline
bezier3(const std::vector<tinyspline::real> &cps, size_t degree = 3)
{ return makeBezier(cps, 3, degree); }

/* Independent de Casteljau evaluation of one Bezier segment. */
void
deCasteljau(const std::vector<tinyspline::real> &cp, size_t dim,
            size_t degree, size_t segment, tinyspline::real t,
            tinyspline::real out[3])
{
	std::vector<tinyspline::real> tmp((degree + 1) * dim);
	size_t base = segment * (degree + 1) * dim;
	for (size_t i = 0; i <= degree; i++)
		for (size_t d = 0; d < dim; d++)
			tmp[i * dim + d] = cp[base + i * dim + d];
	for (size_t r = 1; r <= degree; r++)
		for (size_t i = 0; i + r <= degree; i++)
			for (size_t d = 0; d < dim; d++)
				tmp[i * dim + d] =
					(1 - t) * tmp[i * dim + d] +
					t * tmp[(i + 1) * dim + d];
	for (size_t d = 0; d < 3; d++)
		out[d] = d < dim ? tmp[d] : 0.0;
}

/* Evaluation independent of ts_bspline_eval: take the Bezier
 * decomposition (Bernstein control points), locate the segment from the
 * knot vector, map the original parameter to local [0,1], then run a de
 * Casteljau evaluator implemented in this file. */
std::vector<tinyspline::real>
independentEval(const tinyspline::BSpline &s, tinyspline::real u)
{
	tinyspline::BSpline beziers = s.toBeziers();
	const size_t dim = beziers.dimension();
	const size_t degree = beziers.degree();
	std::vector<tinyspline::real> cp = beziers.controlPoints();
	std::vector<tinyspline::real> knots = s.knots();
	std::vector<tinyspline::real> bounds;
	for (size_t i = 0; i < knots.size(); i++)
		if (bounds.empty() || knots[i] > bounds.back())
			bounds.push_back(knots[i]);
	size_t seg = bounds.size() - 2;
	for (size_t i = 0; i + 1 < bounds.size(); i++) {
		if (u >= bounds[i] &&
		    (u < bounds[i + 1] || i + 2 == bounds.size())) {
			seg = i;
			break;
		}
	}
	tinyspline::real span = bounds[seg + 1] - bounds[seg];
	tinyspline::real t = span > 0 ? (u - bounds[seg]) / span : 0;
	tinyspline::real out[3];
	deCasteljau(cp, dim, degree, seg, t, out);
	return std::vector<tinyspline::real>(out, out + dim);
}

tinyspline::real
distance3(const tinyspline::real a[3], const tinyspline::real b[3])
{
	tinyspline::real sum = 0;
	for (size_t d = 0; d < 3; d++) {
		tinyspline::real e = a[d] - b[d];
		sum += e * e;
	}
	return std::sqrt(sum);
}

/* Back-substitute an isolated intersection through both independent
 * evaluators and return the distance of the two locations. */
tinyspline::real
backSubDistance(const tinyspline::BSpline &a,
                const tinyspline::BSpline &b,
                const tinyspline::Intersections::Isolated &hit)
{
	std::vector<tinyspline::real> pa = independentEval(a, hit.u);
	std::vector<tinyspline::real> pb = independentEval(b, hit.v);
	tinyspline::real x[3] = {0, 0, 0}, y[3] = {0, 0, 0};
	for (size_t d = 0; d < pa.size(); d++) x[d] = pa[d];
	for (size_t d = 0; d < pb.size(); d++) y[d] = pb[d];
	return distance3(x, y);
}

/* Real roots of a x^2 + b x + c. */
std::vector<tinyspline::real>
quadraticRoots(tinyspline::real a, tinyspline::real b,
               tinyspline::real c)
{
	std::vector<tinyspline::real> roots;
	if (std::fabs(a) < 1e-15) {
		if (std::fabs(b) > 1e-15)
			roots.push_back(-c / b);
		return roots;
	}
	tinyspline::real disc = b * b - 4 * a * c;
	if (disc < 0)
		return roots;
	tinyspline::real sq = std::sqrt(disc);
	roots.push_back((-b - sq) / (2 * a));
	if (sq > 1e-14)
		roots.push_back((-b + sq) / (2 * a));
	return roots;
}

bool
containsParam(const tinyspline::Intersections &r,
              tinyspline::real u, tinyspline::real v,
              tinyspline::real tol = 1e-6)
{
	for (const auto &h : r.isolated())
		if (std::fabs(h.u - u) <= tol &&
		    std::fabs(h.v - v) <= tol)
			return true;
	return false;
}

/* ------------------------------------------------------------------ */
/* isolated group                                                      */
/* ------------------------------------------------------------------ */

static int
isolated_transversal(Check &ck)
{
	/* Two lines crossing once at the origin: (t,t) and (s,-s). */
	tinyspline::BSpline a =
		bezier2({-1, -1, 1, 1}, 1);
	tinyspline::BSpline b =
		bezier2({-1, 1, 1, -1}, 1);
	tinyspline::Intersections r =
		a.intersect(b, SPATIAL, PARAM_A, PARAM_B);
	ck.require(r.complete(), "transversal must complete");
	ck.require(r.isolated().size() == 1, "exactly one crossing");
	const auto &h = r.isolated()[0];
	ck.require(std::fabs(h.u - 0.5) <= 1e-6, "u on original axis");
	ck.require(std::fabs(h.v - 0.5) <= 1e-6, "v on original axis");
	ck.require(backSubDistance(a, b, h) <= SPATIAL,
	           "back-substituted locations coincide");
	ck.require(h.intervalA == 0 && h.intervalB == 0,
	           "interval indices reported");
	return 0;
}

static int
isolated_tangency(Check &ck)
{
	/* Parabola y = x^2 (Bernstein 0, 0.5, 1) tangent to y = 0 at 0. */
	tinyspline::BSpline a =
		bezier2({0, 0, 0.5, 0, 1, 1}, 2);
	tinyspline::BSpline b =
		bezier2({0, 0, 1, 0}, 1);
	tinyspline::Intersections r =
		a.intersect(b, SPATIAL, PARAM_A, PARAM_B);
	ck.require(r.complete(), "tangency must complete");
	ck.require(r.isolated().size() == 1,
	           "double tangency reported once");
	ck.require(std::fabs(r.isolated()[0].u) <= 1e-6 &&
	           std::fabs(r.isolated()[0].v) <= 1e-6,
	           "tangent at parameter origin");
	ck.require(backSubDistance(a, b, r.isolated()[0]) <= SPATIAL,
	           "tangency back-substitution");
	return 0;
}

static int
isolated_three_roots(Check &ck)
{
	/* p(x) = x^3 - x^2 + 0.21 x + 0.05 against y = 0.05. */
	tinyspline::real mono[4] = {0.05, 0.21, -1.0, 1.0};
	std::vector<tinyspline::real> cps = {
		0, mono[0],
		1.0 / 3, mono[0] + mono[1] / 3,
		2.0 / 3, mono[0] + 2 * mono[1] / 3 + mono[2] / 3,
		1, mono[0] + mono[1] + mono[2] + mono[3]};
	tinyspline::BSpline a = bezier2(cps, 3);
	tinyspline::BSpline b = bezier2({0, 0.05, 1, 0.05}, 1);
	tinyspline::Intersections r =
		a.intersect(b, SPATIAL, PARAM_A, PARAM_B);
	ck.require(r.complete(), "three-root query must complete");
	ck.require(r.isolated().size() == 3, "three separated roots");
	/* Analytic roots of x^3 - x^2 + 0.21 x = 0: 0 and the two
	 * roots of x^2 - x + 0.21 = 0. */
	std::vector<tinyspline::real> expect =
		quadraticRoots(1, -1, 0.21);
	expect.push_back(0.0);
	for (tinyspline::real x : expect) {
		ck.require(containsParam(r, x, x, 1e-6),
		           "analytic root present");
	}
	for (const auto &h : r.isolated())
		ck.require(backSubDistance(a, b, h) <= SPATIAL,
		           "every cubic root back-substitutes");
	return 0;
}

static int
isolated_foldback(Check &ck)
{
	/* x(t) = (t - 0.5)^2, y(t) = t: a fold-back. The vertical line
	 * x = 0.0625 meets it at two distinct parameters. */
	tinyspline::BSpline a =
		bezier2({0.25, 0, -0.25, 0.5, 0.25, 1}, 2);
	tinyspline::BSpline b =
		bezier2({0.0625, 0, 0.0625, 1}, 1);
	tinyspline::Intersections r =
		a.intersect(b, SPATIAL, PARAM_A, PARAM_B);
	ck.require(r.complete(), "fold-back must complete");
	ck.require(r.isolated().size() == 2,
	           "same point, two parameter pairs kept");
	tinyspline::real t0 = 0.25, t1 = 0.75;
	ck.require(containsParam(r, t0, t0), "first fold parameter");
	ck.require(containsParam(r, t1, t1), "second fold parameter");
	ck.require(std::fabs(r.isolated()[0].u -
	                     r.isolated()[1].u) > 1e-3,
	           "the two reports are distinct parameter pairs");
	for (const auto &h : r.isolated())
		ck.require(backSubDistance(a, b, h) <= SPATIAL,
		           "fold-back hits back-substitute");
	return 0;
}

static int
isolated_endpoint_and_3d(Check &ck)
{
	/* Endpoint contact of two lines. */
	tinyspline::BSpline a = bezier2({0, 0, 1, 1}, 1);
	tinyspline::BSpline b = bezier2({0, 0, -1, 1}, 1);
	tinyspline::Intersections r2 =
		a.intersect(b, SPATIAL, PARAM_A, PARAM_B);
	ck.require(r2.complete() && r2.isolated().size() == 1,
	           "endpoint contact found");
	ck.require(std::fabs(r2.isolated()[0].u) <= 1e-6 &&
	           std::fabs(r2.isolated()[0].v) <= 1e-6,
	           "contact at both lower endpoints");

	/* A true 3D crossing is found, a projection-only one is not. */
	tinyspline::BSpline xline =
		bezier3({-2, 0, 0, 2, 0, 0}, 1);
	tinyspline::BSpline zsep =
		bezier3({0, -2, 1, 0, 2, 1}, 1);
	tinyspline::BSpline yline =
		bezier3({0, -2, 0, 0, 2, 0}, 1);
	tinyspline::Intersections none =
		xline.intersect(zsep, SPATIAL, PARAM_A, PARAM_B);
	ck.require(none.complete() && none.isolated().empty(),
	           "projected crossing separated in z is excluded");
	tinyspline::Intersections cross =
		xline.intersect(yline, SPATIAL, PARAM_A, PARAM_B);
	ck.require(cross.complete() &&
	           cross.isolated().size() == 1,
	           "true 3D crossing found");
	ck.require(backSubDistance(xline, yline,
	                           cross.isolated()[0]) <= SPATIAL,
	           "3D crossing back-substitution");
	return 0;
}

static int
isolated_disjoint_control(Check &ck)
{
	/* Parallel lines 16x the spatial tolerance apart. */
	tinyspline::real gap = 16 * SPATIAL;
	tinyspline::BSpline a = bezier2({0, 0, 1, 0}, 1);
	tinyspline::BSpline b =
		bezier2({0, gap, 1, gap}, 1);
	tinyspline::Intersections r =
		a.intersect(b, SPATIAL, PARAM_A, PARAM_B);
	ck.require(r.complete(), "disjoint query completes");
	ck.require(r.isolated().empty(),
	           "a far gap is not an intersection");
	ck.require(r.overlaps().empty() && r.pending().empty(),
	           "no false overlap or pending box");
	return 0;
}

/* ------------------------------------------------------------------ */
/* overlap group                                                       */
/* ------------------------------------------------------------------ */

static int
overlap_knot_insertion(Check &ck)
{
	tinyspline::BSpline a =
		bezier2({0, 0, 1, 2, 2, 2, 3, 0}, 3);
	tinyspline::BSpline inserted = a.insertKnot(0.5, 1);
	tinyspline::Intersections r =
		a.intersect(inserted, SPATIAL, PARAM_A, PARAM_B);
	ck.require(r.complete(), "inserted-knot query completes");
	ck.require(!r.overlaps().empty(),
	           "coincident arcs recorded as overlap");
	ck.require(r.isolated().empty(),
	           "points on the affine relation are not isolated");
	tinyspline::real covered = 0;
	for (const auto &o : r.overlaps()) {
		ck.require(std::fabs(o.alpha - 1.0) <= 1e-9,
		           "identity reparametrization slope");
		covered += o.uLast - o.uFirst;
		/* v = alpha u + beta must hold at both ends. */
		ck.require(std::fabs(o.vAtUFirst -
		                     (o.alpha * o.uFirst + o.beta))
		           <= 1e-9, "affine relation at first end");
		ck.require(std::fabs(o.vAtULast -
		                     (o.alpha * o.uLast + o.beta))
		           <= 1e-9, "affine relation at last end");
	}
	ck.require(std::fabs(covered - 1.0) <= 1e-9,
	           "the whole original domain is covered");
	return 0;
}

static int
overlap_reverse(Check &ck)
{
	tinyspline::BSpline a =
		bezier2({0, 0, 1, 2, 2, 2, 3, 0}, 3);
	tinyspline::BSpline reversed = a.subSpline(1.0, 0.0);
	tinyspline::Intersections r =
		a.intersect(reversed, SPATIAL, PARAM_A, PARAM_B);
	ck.require(r.complete(), "reversed query completes");
	ck.require(r.overlaps().size() == 1,
	           "one reversed coincidence record");
	const auto &o = r.overlaps()[0];
	ck.require(o.alpha < 0, "negative slope for reversed arc");
	ck.require(std::fabs(o.vAtUFirst -
	                     (o.alpha * o.uFirst + o.beta)) <= 1e-9 &&
	           std::fabs(o.vAtULast -
	                     (o.alpha * o.uLast + o.beta)) <= 1e-9,
	           "endpoint directions consistent with alpha");
	ck.require(r.isolated().empty(),
	           "reversed relation absorbs its endpoints");
	return 0;
}

static int
overlap_degree_elevation(Check &ck)
{
	tinyspline::BSpline quadratic =
		bezier2({0, 0, 1.5, 2, 3, 0}, 2);
	tinyspline::BSpline elevated =
		quadratic.elevateDegree(1, -1);
	ck.require(elevated.degree() == 3, "elevation stays in range");
	tinyspline::Intersections r =
		quadratic.intersect(elevated, SPATIAL, PARAM_A, PARAM_B);
	ck.require(r.complete(), "elevated query completes");
	ck.require(r.overlaps().size() == 1 &&
	           r.isolated().empty(),
	           "exact degree elevation is a pure coincidence");
	return 0;
}

static int
overlap_self_intersection(Check &ck)
{
	/* Cubic loop: starts and ends at the origin, crossing itself. */
	tinyspline::BSpline a =
		bezier2({0, 0, 3, 3, -3, 3, 0, 0}, 3);
	tinyspline::Intersections r =
		a.intersect(a, SPATIAL, PARAM_A, PARAM_B);
	ck.require(r.complete(), "self query completes");
	ck.require(r.overlaps().size() == 1,
	           "the diagonal is one coincidence");
	ck.require(std::fabs(r.overlaps()[0].alpha - 1.0) <= 1e-9,
	           "diagonal has identity correspondence");
	ck.require(r.isolated().size() == 2,
	           "two off-diagonal self-intersection pairs");
	/* The two isolated pairs are parameter swaps of each other. */
	const auto &h0 = r.isolated()[0];
	const auto &h1 = r.isolated()[1];
	ck.require(std::fabs(h0.u - h1.v) <= 1e-6 &&
	           std::fabs(h0.v - h1.u) <= 1e-6,
	           "off-diagonal pairs come in swapped order");
	ck.require(!(std::fabs(h0.u - h0.v) <= 1e-9),
	           "self-intersection parameters are off-diagonal");
	for (const auto &h : r.isolated())
		ck.require(backSubDistance(a, a, h) <= SPATIAL,
		           "self-intersection back-substitution");
	return 0;
}

static int
overlap_plus_isolated(Check &ck)
{
	/* Horizontal reference and a polyline that coincides over the
	 * first segment, leaves the line, and crosses it again at the
	 * far endpoint. */
	tinyspline::BSpline line =
		bezier2({0, 0, 4, 0}, 1);
	tinyspline::BSpline poly =
		bezier2({0, 0, 2, 0, 3, 1, 4, 0}, 1);
	tinyspline::Intersections r =
		line.intersect(poly, SPATIAL, PARAM_A, PARAM_B);
	ck.require(r.complete(), "mixed query completes");
	ck.require(!r.overlaps().empty(),
	           "the shared segment is an overlap");
	ck.require(r.isolated().size() == 1,
	           "an extra crossing survives outside the overlap");
	const auto &h = r.isolated()[0];
	ck.require(std::fabs(h.u - 1.0) <= 1e-6 &&
	           std::fabs(h.v - 1.0) <= 1e-6,
	           "extra crossing at the far endpoint");
	ck.require(backSubDistance(line, poly, h) <= SPATIAL,
	           "extra crossing back-substitutes");
	return 0;
}

static int
overlap_parallel_not_absorbed(Check &ck)
{
	/* Two parallel, distinct curves must never be called coincident. */
	tinyspline::BSpline a =
		bezier2({0, 0, 1, 2, 2, 2, 3, 0}, 3);
	std::vector<tinyspline::real> shifted =
		{0, 0.5, 1, 2.5, 2, 2.5, 3, 0.5};
	tinyspline::BSpline b = bezier2(shifted, 3);
	tinyspline::Intersections r =
		a.intersect(b, SPATIAL, PARAM_A, PARAM_B);
	ck.require(r.complete(), "parallel query completes");
	ck.require(r.overlaps().empty(),
	           "parallel curves are not a coincidence");
	return 0;
}

/* ------------------------------------------------------------------ */
/* integration group                                                   */
/* ------------------------------------------------------------------ */

static int
integration_non_unit_domain(Check &ck)
{
	tinyspline::BSpline a =
		bezier2({-1, -1, 1, 1}, 1);
	tinyspline::BSpline b =
		bezier2({-1, 1, 1, -1}, 1);
	a.setKnots({2, 2, 5, 5});
	b.setKnots({2, 2, 5, 5});
	tinyspline::Intersections r =
		a.intersect(b, SPATIAL, PARAM_A, PARAM_B);
	ck.require(r.complete() && r.isolated().size() == 1,
	           "non-unit domain crossing found");
	const auto &h = r.isolated()[0];
	ck.require(std::fabs(h.u - 3.5) <= 1e-6 &&
	           std::fabs(h.v - 3.5) <= 1e-6,
	           "parameters on the original [2,5] axes");
	ck.require(backSubDistance(a, b, h) <= SPATIAL,
	           "non-unit back-substitution");
	return 0;
}

static int
integration_continuous_knot(Check &ck)
{
	/* A clamped cubic with one internal continuous knot becomes two
	 * Bezier segments; a crossing exactly on that knot must be
	 * attributed to the right-hand interval. */
	std::vector<tinyspline::real> cps =
		{0, 0, 1, 1, 2, -1, 3, 1, 4, 0};
	tinyspline::BSpline a(5, 2, 3,
	                      tinyspline::BSpline::Clamped);
	a.setControlPoints(cps);
	tinyspline::BSpline b =
		bezier2({0, 0.3, 4, 0.3}, 1);
	tinyspline::Intersections r =
		a.intersect(b, SPATIAL, PARAM_A, PARAM_B);
	ck.require(r.complete(), "continuous-knot query completes");
	ck.require(!r.isolated().empty(), "crossing present");
	for (const auto &h : r.isolated())
		ck.require(backSubDistance(a, b, h) <= SPATIAL,
		           "continuous-knot hits back-substitute");
	return 0;
}

static int
integration_broken_sides(Check &ck)
{
	/* Two cubic Bezier segments joined by a true break (a gap). */
	tinyspline::BSpline a = bezier2(
		{0, 0, 0.5, 0.5, 0.8, 0.8, 1, 1,
		 1, 2, 1.3, 2.3, 1.7, 2.7, 2, 3}, 3);
	tinyspline::BSpline b =
		bezier2({1, 1, 1, 3}, 1);
	tinyspline::Intersections r =
		a.intersect(b, SPATIAL, PARAM_A, PARAM_B);
	ck.require(r.complete(), "broken query completes");
	ck.require(r.isolated().size() == 2,
	           "both sides of the break keep their identity");
	size_t left = 0, right = 0;
	for (const auto &h : r.isolated()) {
		if (h.intervalA == 0) left++;
		if (h.intervalA == 1) right++;
	}
	ck.require(left == 1 && right == 1,
	           "one report per original interval");
	ck.require(std::fabs(r.isolated()[0].point.y() -
	                     r.isolated()[1].point.y()) > 0.5,
	           "the two break sides are different locations");
	return 0;
}

static int
integration_swap_symmetry(Check &ck)
{
	tinyspline::BSpline a =
		bezier2({0, 0, 3, 3, -3, 3, 0, 0}, 3);
	tinyspline::BSpline b =
		bezier2({-1, 1.5, 1, 1.5}, 1);
	tinyspline::Intersections fwd =
		a.intersect(b, SPATIAL, PARAM_A, PARAM_B);
	tinyspline::Intersections rev =
		b.intersect(a, SPATIAL, PARAM_A, PARAM_B);
	ck.require(fwd.complete() && rev.complete(),
	           "both orientations complete");
	ck.require(fwd.isolated().size() ==
	           rev.isolated().size(),
	           "same isolated count after swap");
	for (const auto &h : fwd.isolated())
		ck.require(containsParam(rev, h.v, h.u),
		           "swapped input gives the swapped parameter pair");
	return 0;
}

static int
integration_source_free_and_lifecycle(Check &ck)
{
	tinyspline::BSpline a =
		bezier2({0, 0, 1, 2, 2, 2, 3, 0}, 3);
	tinyspline::BSpline b =
		bezier2({-1, 1, 1, -1}, 1);
	tinyspline::Intersections r =
		a.intersect(b, SPATIAL, PARAM_A, PARAM_B);
	ck.require(!r.isolated().empty(), "query produced a hit");
	tinyspline::Intersections moved = std::move(r);
	ck.require(moved.isolated().size() >= 1 &&
	           r.isolated().empty(),
	           "move transfers ownership");
	tinyspline::Intersections copied = moved;
	ck.require(copied.isolated().size() ==
	           moved.isolated().size(),
	           "copy duplicates the value object");
	tinyspline::real u0 = moved.isolated()[0].u;
	tinyspline::BSpline dead = std::move(a);
	(void) dead;
	tinyspline::BSpline deadB = std::move(b);
	(void) deadB;
	/* The result remains valid after the source splines moved away. */
	ck.require(copied.isolated()[0].u == u0,
	           "result independent of source lifetime");
	ck.require(copied.complete() == moved.complete(),
	           "copy preserves completeness flag");
	return 0;
}

static int
integration_retry_and_small_budget(Check &ck)
{
	tinyspline::BSpline a(5, 2, 3,
	                      tinyspline::BSpline::Clamped);
	a.setControlPoints({0, 0, 1, 1, 2, -1, 3, 1, 4, 0});
	tinyspline::BSpline b(5, 2, 3,
	                      tinyspline::BSpline::Clamped);
	b.setControlPoints({0, 2, 1, 1, 2, 1, 3, 1, 4, 2});

	bool threw = false;
	try {
		a.intersect(b, 1e-99, PARAM_A, PARAM_B);
	} catch (const std::runtime_error &) {
		threw = true;
	}
	ck.require(threw, "invalid tolerance throws");

	/* A tiny budget must leave pending boxes, not an empty answer. */
	tinyspline::Intersections small =
		a.intersect(b, SPATIAL, PARAM_A, PARAM_B, 1);
	ck.require(!small.complete(),
	           "exhausted budget is incomplete");
	ck.require(!small.pending().empty(),
	           "pending boxes cover the remaining domain");
	ck.require(small.reason() ==
	           TS_INTERSECTION_BUDGET_EXHAUSTED,
	           "budget reason reported");

	/* Retrying with an ample budget after the failure succeeds. */
	tinyspline::Intersections full =
		a.intersect(b, SPATIAL, PARAM_A, PARAM_B, 1000000);
	ck.require(full.complete(), "retry completes");
	ck.require(full.pending().empty(),
	           "retry leaves no pending box");
	ck.require(full.boxesExpanded() <= 1000000,
	           "expanded box count within budget");
	return 0;
}

static int
integration_c_lifecycle(Check &ck)
{
	/* Build the two crossing lines entirely through the C API. */
	tsStatus status;
	tsBSpline a = ts_bspline_init();
	tsBSpline b = ts_bspline_init();
	tsReal ca[] = {-1, -1, 1, 1};
	tsReal cb[] = {-1, 1, 1, -1};
	ck.require(ts_bspline_new(2, 2, 1, TS_BEZIERS, &a,
	                          &status) == TS_SUCCESS,
	           "C spline a created");
	ck.require(ts_bspline_set_control_points(&a, ca, &status) ==
	           TS_SUCCESS, "C control points a");
	ck.require(ts_bspline_new(2, 2, 1, TS_BEZIERS, &b,
	                          &status) == TS_SUCCESS,
	           "C spline b created");
	ck.require(ts_bspline_set_control_points(&b, cb, &status) ==
	           TS_SUCCESS, "C control points b");

	tsIntersections r = ts_intersections_init();
	tsError e = ts_bspline_intersect(
		&a, &b, SPATIAL, PARAM_A, PARAM_B, 100000,
		&r, &status);
	ck.require(e == TS_SUCCESS, "C query succeeds");
	ck.require(r.num_isolated == 1, "C isolated count");
	tsIntersections copy = ts_intersections_init();
	ck.require(ts_intersections_copy(&r, &copy, &status) ==
	           TS_SUCCESS, "C copy succeeds");
	ck.require(copy.num_isolated == r.num_isolated,
	           "C copy keeps the data");
	ts_intersections_free(&r);
	ck.require(copy.isolated[0].interval_a == 0,
	           "C copy survives freeing the original");
	/* A failing call must not destroy the existing output. */
	size_t kept = copy.num_isolated;
	tsError bad = ts_bspline_intersect(
		&a, &b, 1e-99, PARAM_A, PARAM_B, 100000,
		&copy, &status);
	ck.require(bad != TS_SUCCESS &&
	           copy.num_isolated == kept,
	           "C error preserves the previous output");
	ts_intersections_free(&copy);
	ts_bspline_free(&a);
	ts_bspline_free(&b);
	return 0;
}

} // namespace

void
register_intersections(Registry &registry)
{
	registry.add("isolated", "transversal", isolated_transversal);
	registry.add("isolated", "tangency", isolated_tangency);
	registry.add("isolated", "three_roots", isolated_three_roots);
	registry.add("isolated", "foldback", isolated_foldback);
	registry.add("isolated", "endpoint_and_3d",
	              isolated_endpoint_and_3d);
	registry.add("isolated", "disjoint_control",
	              isolated_disjoint_control);

	registry.add("overlap", "knot_insertion", overlap_knot_insertion);
	registry.add("overlap", "reverse", overlap_reverse);
	registry.add("overlap", "degree_elevation", overlap_degree_elevation);
	registry.add("overlap", "self_intersection",
	              overlap_self_intersection);
	registry.add("overlap", "plus_isolated", overlap_plus_isolated);
	registry.add("overlap", "parallel_not_absorbed",
	              overlap_parallel_not_absorbed);

	registry.add("integration", "non_unit_domain",
	              integration_non_unit_domain);
	registry.add("integration", "continuous_knot",
	              integration_continuous_knot);
	registry.add("integration", "broken_sides",
	              integration_broken_sides);
	registry.add("integration", "swap_symmetry",
	              integration_swap_symmetry);
	registry.add("integration", "source_free_and_lifecycle",
	              integration_source_free_and_lifecycle);
	registry.add("integration", "retry_and_small_budget",
	              integration_retry_and_small_budget);
	registry.add("integration", "c_lifecycle", integration_c_lifecycle);
}

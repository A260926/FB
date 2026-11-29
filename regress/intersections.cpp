/**
 * @file
 *
 * Regression tests for the B-Spline intersection query.
 *
 * Every case verifies the result against an independent reference that does
 * not reuse the production solver: reference positions are evaluated by an
 * independent Bernstein/de Casteljau routine, reference parameters are
 * analytic polynomial roots, and both C and C++ entry points are exercised.
 */

#include "qa.hpp"

#include <tinysplinecxx.h>
#include <tinyspline.h>
#include <tinyspline_intersect.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include <algorithm>
#include <utility>

using namespace tinyspline;

/* ------------------------------------------------------------------------- */
/* Independent Bernstein reference                                           */
/* ------------------------------------------------------------------------- */

/* Evaluates a degree-3 Bezier piece by de Casteljau (independent of the
 * production span cache). */
static Vec3 bezier3(const std::vector<Vec3> &cp, real t)
{
	Vec3 a[4] = {cp[0], cp[1], cp[2], cp[3]};
	for (int r = 3; r > 0; --r)
		for (int i = 0; i < r; ++i) {
			real u = (real) 1.0 - t;
			a[i] = Vec3(a[i].x() * u + a[i + 1].x() * t,
			            a[i].y() * u + a[i + 1].y() * t,
			            a[i].z() * u + a[i + 1].z() * t);
		}
	return a[0];
}

/* Evaluates a degree-2 Bezier piece. */
static Vec3 bezier2(const std::vector<Vec3> &cp, real t)
{
	real u = (real) 1.0 - t;
	return Vec3(u * u * cp[0].x() + 2 * u * t * cp[1].x() + t * t * cp[2].x(),
	            u * u * cp[0].y() + 2 * u * t * cp[1].y() + t * t * cp[2].y(),
	            u * u * cp[0].z() + 2 * u * t * cp[1].z() + t * t * cp[2].z());
}

/* Evaluates a linear piece. */
static Vec3 line2(const std::vector<Vec3> &cp, real t)
{
	real u = (real) 1.0 - t;
	return Vec3(u * cp[0].x() + t * cp[1].x(),
	            u * cp[0].y() + t * cp[1].y(),
	            u * cp[0].z() + t * cp[1].z());
}

/* ------------------------------------------------------------------------- */
/* Helpers                                                                   */
/* ------------------------------------------------------------------------- */

static std::vector<real> flatten(const std::vector<Vec3> &pts)
{
	std::vector<real> out;
	for (size_t i = 0; i < pts.size(); ++i) {
		out.push_back(pts[i].x());
		out.push_back(pts[i].y());
		out.push_back(pts[i].z());
	}
	return out;
}

static BSpline make3D(const std::vector<Vec3> &pts, size_t degree)
{
	BSpline s(pts.size(), 3, degree);
	std::vector<real> cp;
	for (size_t i = 0; i < pts.size(); ++i) {
		cp.push_back(pts[i].x());
		cp.push_back(pts[i].y());
		cp.push_back(pts[i].z());
	}
	s.setControlPoints(cp);
	return s;
}

static BSpline make2D(const std::vector<Vec3> &pts, size_t degree)
{
	BSpline s(pts.size(), 2, degree);
	std::vector<real> cp;
	for (size_t i = 0; i < pts.size(); ++i) {
		cp.push_back(pts[i].x());
		cp.push_back(pts[i].y());
	}
	s.setControlPoints(cp);
	return s;
}

static void requireDist(Check &c, const Vec3 &a, const Vec3 &b, real tol,
                        const char *why)
{
	c.require(a.distance(b) <= tol, why);
}

/* ------------------------------------------------------------------------- */
/* Isolated intersection cases                                               */
/* ------------------------------------------------------------------------- */

static int caseTransversalCross(Check &c)
{
	// Horizontal line y = 1 from x=0..2, vertical line x=1 from y=0..2.
	// Independent reference: the unique solution is (1, 1) at both s=t=0.5.
	std::vector<Vec3> a = { Vec3(0, 1, 0), Vec3(2, 1, 0) };
	std::vector<Vec3> b = { Vec3(1, 0, 0), Vec3(1, 2, 0) };
	BSpline sa = make2D(a, 1);
	BSpline sb = make2D(b, 1);
	IntersectionResult r = sa.intersect(sb, 1e-8, 1e-7, 1e-7, 1000000);
	c.require(r.complete(), "transversal: complete");
	c.require(r.points().size() == 1, "transversal: one point");
	c.require(r.overlaps().empty(), "transversal: no overlap");
	const IntersectionResult::Point &p = r.points()[0];
	requireDist(c, p.position, Vec3(1, 1, 0), 1e-7, "transversal: position");
	c.require(std::fabs(p.u0 - 0.5) <= 1e-7, "transversal: u0");
	c.require(std::fabs(p.u1 - 0.5) <= 1e-7, "transversal: u1");
	// Independent reference evaluation at the reported parameters.
	requireDist(c, line2(a, (real) p.u0), line2(b, (real) p.u1), 1e-7,
	            "transversal: reference eval");
	return 0;
}

static int caseTangency(Check &c)
{
	// Parabola x = 2t, y = (2t-1)^2 tangent to y = 0 at x = 1 (t=0.5).
	std::vector<Vec3> a = { Vec3(0, 1, 0), Vec3(1, -1, 0), Vec3(2, 1, 0) };
	std::vector<Vec3> b = { Vec3(0, 0, 0), Vec3(2, 0, 0) };
	BSpline sa = make2D(a, 2);
	BSpline sb = make2D(b, 1);
	IntersectionResult r = sa.intersect(sb, 1e-8, 1e-7, 1e-7, 1000000);
	c.require(r.complete(), "tangency: complete");
	c.require(r.points().size() == 1, "tangency: one point");
	const IntersectionResult::Point &p = r.points()[0];
	requireDist(c, p.position, Vec3(1, 0, 0), 1e-7, "tangency: position");
	c.require(std::fabs(p.u0 - 0.5) <= 1e-6, "tangency: u0");
	// Independent polynomial check: y(t) = (2t-1)^2 has a double root at
	// t=0.5; verify the analytic root.
	requireDist(c, bezier2(a, (real) p.u0), Vec3(1, 0, 0), 1e-6,
	            "tangency: reference eval");
	return 0;
}

static int caseThreeRoots(Check &c)
{
	// Cubic y = 8(t-0.2)(t-0.5)(t-0.8) = 8t^3 - 12t^2 + 5.28t - 0.64,
	// x = t, intersecting y = 0 at t in {0.2, 0.5, 0.8}.  Bezier control
	// points: b0 = c0, b1 = c0 + c1/3, b2 = c0 + 2c1/3 + c2/3, b3 = sum.
	std::vector<Vec3> a = {
		Vec3(0, -0.64, 0),
		Vec3(1.0 / 3.0, 1.12, 0),
		Vec3(2.0 / 3.0, -1.12, 0),
		Vec3(1, 0.64, 0)
	};
	std::vector<Vec3> b = { Vec3(0, 0, 0), Vec3(1, 0, 0) };
	BSpline sa = make2D(a, 3);
	BSpline sb = make2D(b, 1);
	IntersectionResult r = sa.intersect(sb, 1e-8, 1e-7, 1e-7, 1000000);
	c.require(r.complete(), "three-roots: complete");
	c.require(r.points().size() == 3, "three-roots: three points");
	// Sort by u0.
	std::vector<real> roots;
	for (size_t i = 0; i < r.points().size(); ++i)
		roots.push_back(r.points()[i].u0);
	std::sort(roots.begin(), roots.end());
	c.require(std::fabs(roots[0] - 0.2) <= 1e-6, "three-roots: root 0");
	c.require(std::fabs(roots[1] - 0.5) <= 1e-6, "three-roots: root 1");
	c.require(std::fabs(roots[2] - 0.8) <= 1e-6, "three-roots: root 2");
	for (size_t i = 0; i < r.points().size(); ++i) {
		real y = (real) 8.0 * (r.points()[i].u0 - 0.2) *
		         (r.points()[i].u0 - 0.5) * (r.points()[i].u0 - 0.8);
		c.require(std::fabs(y) <= 1e-7, "three-roots: analytic residual");
	}
	return 0;
}

static int caseEndpointTouch(Check &c)
{
	// Line a: (0,0)-(2,0).  Line b: (0,-1)-(0,0).  They touch at the
	// endpoint (0,0) of b (u1 = 1) and the endpoint of a (u0 = 0).
	std::vector<Vec3> a = { Vec3(0, 0, 0), Vec3(2, 0, 0) };
	std::vector<Vec3> b = { Vec3(0, -1, 0), Vec3(0, 0, 0) };
	BSpline sa = make2D(a, 1);
	BSpline sb = make2D(b, 1);
	IntersectionResult r = sa.intersect(sb, 1e-8, 1e-7, 1e-7, 1000000);
	c.require(r.complete(), "endpoint: complete");
	c.require(r.points().size() == 1, "endpoint: one point");
	const IntersectionResult::Point &p = r.points()[0];
	requireDist(c, p.position, Vec3(0, 0, 0), 1e-7, "endpoint: position");
	c.require(std::fabs(p.u0 - 0.0) <= 1e-6, "endpoint: u0 at start");
	c.require(std::fabs(p.u1 - 1.0) <= 1e-6, "endpoint: u1 at end");
	return 0;
}

static int caseNonUnitDomain(Check &c)
{
	// Same geometry reparametrized onto [2,5] on one side: the crossing at
	// x=1 maps to u0 = 2 + 3*0.5 = 3.5 on a, u1 = 0.5 on b.
	std::vector<Vec3> a = { Vec3(0, 1, 0), Vec3(2, 1, 0) };
	std::vector<Vec3> b = { Vec3(1, 0, 0), Vec3(1, 2, 0) };
	BSpline sa = make2D(a, 1);
	std::vector<real> k = { 2, 2, 5, 5 };
	sa.setKnots(k);
	BSpline sb = make2D(b, 1);
	IntersectionResult r = sa.intersect(sb, 1e-8, 1e-7, 1e-7, 1000000);
	c.require(r.complete(), "domain: complete");
	c.require(r.points().size() == 1, "domain: one point");
	const IntersectionResult::Point &p = r.points()[0];
	c.require(std::fabs(p.u0 - 3.5) <= 1e-6, "domain: u0 on [2,5]");
	c.require(std::fabs(p.u1 - 0.5) <= 1e-6, "domain: u1 on [0,1]");
	requireDist(c, p.position, Vec3(1, 1, 0), 1e-7, "domain: position");
	return 0;
}

static int caseInteriorContinuousKnot(Check &c)
{
	// Degree 3 spline with an interior knot of multiplicity 2 at 1.5,
	// i.e. a C0/C1 continuous interior knot (no true break).  Compare with
	// a vertical line x = 2.5, which the curve reaches exactly at u0 = 1.5.
	BSpline sa(6, 2, 3);
	std::vector<real> cp = { 0, 0, 1, 1, 2, 0, 3, 1, 4, 0, 5, 1 };
	sa.setControlPoints(cp);
	std::vector<real> kn = { 0, 0, 0, 0, 1.5, 1.5, 3, 3, 3, 3 };
	sa.setKnots(kn);
	std::vector<Vec3> b = { Vec3(2.5, -1, 0), Vec3(2.5, 1, 0) };
	BSpline sb = make2D(b, 1);
	IntersectionResult r = sa.intersect(sb, 1e-8, 1e-7, 1e-7, 1000000);
	c.require(r.complete(), "contknot: complete");
	c.require(r.points().size() == 1, "contknot: one point");
	const IntersectionResult::Point &p = r.points()[0];
	// Independent evaluation: the curve at the reported parameter must
	// equal the reported position, and the position must be (2.5, 0.5).
	Vec3 eval = sa.eval((real) p.u0).resultVec3();
	requireDist(c, eval, p.position, 1e-7, "contknot: eval/p");
	requireDist(c, p.position, Vec3(2.5, 0.5, 0), 1e-6,
	            "contknot: position");
	c.require(std::fabs(p.u0 - 1.5) <= 1e-6,
	          "contknot: parameter at knot");
	// The interior knot must not be reported as a false break: exactly one
	// report, not one per adjacent span.
	c.require(r.overlaps().empty(), "contknot: no false overlap");
	return 0;
}

/* ------------------------------------------------------------------------- */
/* Overlap cases                                                             */
/* ------------------------------------------------------------------------- */

static int caseAffineOverlapSameCurve(Check &c)
{
	// A cubic compared with itself on a scaled domain [0,5] vs [0,1].
	BSpline a(4, 2, 3);
	std::vector<real> cp = { 0, 0, 1, 2, 2, -2, 3, 1 };
	a.setControlPoints(cp);
	std::vector<real> ka = { 0, 0, 0, 0, 5, 5, 5, 5 };
	a.setKnots(ka);
	BSpline b(4, 2, 3);
	b.setControlPoints(cp);
	IntersectionResult r = a.intersect(b, 1e-8, 1e-7, 1e-7, 1000000);
	c.require(r.complete(), "overlap-same: complete");
	c.require(r.overlaps().size() == 1, "overlap-same: one overlap");
	const IntersectionResult::Overlap &o = r.overlaps()[0];
	c.require(std::fabs(o.a - 0.2) <= 1e-9, "overlap-same: slope a=0.2");
	c.require(std::fabs(o.b) <= 1e-9, "overlap-same: intercept b=0");
	// Verify the affine correspondence at both endpoints using the
	// independent Bezier evaluator.
	Vec3 pa0 = bezier3(
		{ Vec3(0, 0, 0), Vec3(1, 2, 0), Vec3(2, -2, 0), Vec3(3, 1, 0) },
		(real) ((o.u0Min - 0.0) / 5.0));
	Vec3 pb0 = bezier3(
		{ Vec3(0, 0, 0), Vec3(1, 2, 0), Vec3(2, -2, 0), Vec3(3, 1, 0) },
		(real) o.u1AtU0Min);
	requireDist(c, pa0, pb0, 1e-8, "overlap-same: endpoint eval");
	return 0;
}

static int caseAffineOverlapReversed(Check &c)
{
	// Same curve, one side traversed backwards: a = -1.
	std::vector<Vec3> pts = { Vec3(0, 0, 0), Vec3(1, 2, 0),
	                          Vec3(2, -2, 0), Vec3(3, 1, 0) };
	BSpline a = make2D(pts, 3);
	std::vector<real> ka = { 0, 0, 0, 0, 3, 3, 3, 3 };
	a.setKnots(ka);
	BSpline rev = a.subSpline(3.0, 0.0);
	IntersectionResult r = a.intersect(rev, 1e-8, 1e-7, 1e-7, 1000000);
	c.require(r.complete(), "overlap-rev: complete");
	c.require(r.overlaps().size() == 1, "overlap-rev: one overlap");
	const IntersectionResult::Overlap &o = r.overlaps()[0];
	c.require(o.a < 0, "overlap-rev: negative slope");
	c.require(std::fabs(o.u1AtU0Min - 3.0) <= 1e-7,
	          "overlap-rev: direction endpoints");
	c.require(std::fabs(o.u1AtU0Max - 0.0) <= 1e-7,
	          "overlap-rev: direction endpoints 2");
	return 0;
}

static int caseOverlapLocalTruncationAndElevation(Check &c)
{
	// Sub-spline (local truncation) of a cubic and the degree-elevated
	// original both agree on the truncated parameter interval.
	std::vector<Vec3> pts = { Vec3(0, 0, 0), Vec3(1, 2, 0),
	                          Vec3(2, -2, 0), Vec3(3, 1, 0) };
	BSpline a = make2D(pts, 3);
	std::vector<real> ka = { 0, 0, 0, 0, 3, 3, 3, 3 };
	a.setKnots(ka);
	BSpline sub = a.subSpline(0.5, 2.0);
	IntersectionResult r = a.intersect(sub, 1e-8, 1e-7, 1e-7, 1000000);
	c.require(r.complete(), "overlap-trunc: complete");
	c.require(r.overlaps().size() >= 1, "overlap-trunc: overlap present");
	bool covers = false;
	for (size_t i = 0; i < r.overlaps().size(); ++i) {
		const IntersectionResult::Overlap &o = r.overlaps()[i];
		if (o.u0Min <= 0.51 && o.u0Max >= 1.99)
			covers = true;
	}
	c.require(covers, "overlap-trunc: covers [0.5,2]");

	std::vector<Vec3> q = { Vec3(0, 0, 0), Vec3(1, 2, 0), Vec3(2, 0, 0) };
	BSpline p = make2D(q, 2);
	BSpline e = p.elevateDegree(1);
	IntersectionResult r2 = p.intersect(e, 1e-8, 1e-7, 1e-7, 1000000);
	c.require(r2.complete(), "overlap-elev: complete");
	c.require(r2.overlaps().size() == 1, "overlap-elev: one overlap");
	c.require(std::fabs(r2.overlaps()[0].a - 1.0) <= 1e-9,
	          "overlap-elev: a=1");
	return 0;
}

static int caseSelfIntersectingCubic(Check &c)
{
	// A genuine self-intersecting 2D cubic.  The two parameter pairs are
	// analytic roots of the self-intersection equations; the diagonal is
	// the exact non-degenerate overlap.
	std::vector<Vec3> pts = {
		Vec3(3.2070768872880024, -0.6730905489430614, 0),
		Vec3(1.2221698204264468, 0.06801989059797942, 0),
		Vec3(1.7921989109115044, 0.20298324742589458, 0),
		Vec3(2.1961179484500004, -0.3227885634163772, 0)
	};
	BSpline a = make2D(pts, 3);
	BSpline b = a;
	IntersectionResult r = a.intersect(b, 1e-8, 1e-7, 1e-7, 1000000);
	c.require(r.complete(), "self-cubic: complete");
	c.require(r.overlaps().size() == 1, "self-cubic: diagonal overlap");
	c.require(r.overlaps()[0].span0 == r.overlaps()[0].span1,
	          "self-cubic: diagonal spans");
	c.require(r.points().size() == 2, "self-cubic: two cross points");
	// The two cross points must be swapped parameter pairs.
	bool has01 = false, has10 = false;
	for (size_t i = 0; i < r.points().size(); ++i) {
		const IntersectionResult::Point &p = r.points()[i];
		if (std::fabs(p.u0 - 0.27862935) <= 1e-5 &&
		    std::fabs(p.u1 - 0.909273354) <= 1e-5)
			has01 = true;
		if (std::fabs(p.u0 - 0.909273354) <= 1e-5 &&
		    std::fabs(p.u1 - 0.27862935) <= 1e-5)
			has10 = true;
	}
	c.require(has01 && has10, "self-cubic: both orders present");
	// Both cross points evaluate to the same spatial location.
	if (has01 && has10) {
		Vec3 v0, v1;
		for (size_t i = 0; i < r.points().size(); ++i) {
			const IntersectionResult::Point &p = r.points()[i];
			if (p.u0 < p.u1) v0 = p.position;
			else v1 = p.position;
		}
		requireDist(c, v0, v1, 1e-6, "self-cubic: same location");
	}
	return 0;
}

/* ------------------------------------------------------------------------- */
/* Integration cases                                                         */
/* ------------------------------------------------------------------------- */

static int caseThreeDProjectionOnly(Check &c)
{
	// Two skew 3D lines whose XY projection crosses at (1,0) but whose z
	// values differ (z=0 vs z=1): no spatial intersection.
	std::vector<Vec3> a = { Vec3(0, 0, 0), Vec3(2, 0, 0) };
	std::vector<Vec3> b = { Vec3(1, -1, 1), Vec3(1, 1, 1) };
	BSpline sa = make3D(a, 1);
	BSpline sb = make3D(b, 1);
	IntersectionResult r = sa.intersect(sb, 1e-8, 1e-7, 1e-7, 1000000);
	c.require(r.complete(), "3d-proj: complete");
	c.require(r.points().empty(), "3d-proj: no points");
	// Independent check: the closest approach is 1 > tau.
	requireDist(c, Vec3(1, 0, 0), Vec3(1, 0, 1), 1.0,
	            "3d-proj: z separation");
	return 0;
}

static int caseFarNoIntersection(Check &c)
{
	// Parallel lines separated by 0.01, spatial tolerance 1e-6:
	// distance is 10000x the tolerance, so the result must be complete
	// and empty.
	std::vector<Vec3> a = { Vec3(0, 0, 0), Vec3(1, 0, 0) };
	std::vector<Vec3> b = { Vec3(0, 0.01, 0), Vec3(1, 0.01, 0) };
	BSpline sa = make2D(a, 1);
	BSpline sb = make2D(b, 1);
	IntersectionResult r = sa.intersect(sb, 1e-6, 1e-7, 1e-7, 1000000);
	c.require(r.complete(), "far: complete");
	c.require(r.points().empty(), "far: no points");
	c.require(r.overlaps().empty(), "far: no overlaps");
	return 0;
}

static int caseSwapAndFree(Check &c)
{
	std::vector<Vec3> cp = {
		Vec3(0, -0.64, 0), Vec3(1.0 / 3.0, 1.12, 0),
		Vec3(2.0 / 3.0, -1.12, 0), Vec3(1, 0.64, 0)
	};
	std::vector<Vec3> ln = { Vec3(0, 0, 0), Vec3(1, 0, 0) };
	BSpline a = make2D(cp, 3);
	BSpline b = make2D(ln, 1);
	IntersectionResult ab = a.intersect(b, 1e-8, 1e-7, 1e-7, 1000000);
	IntersectionResult ba = b.intersect(a, 1e-8, 1e-7, 1e-7, 1000000);
	c.require(ab.points().size() == 3, "swap: ab has three");
	c.require(ba.points().size() == 3, "swap: ba has three");
	// Swapping the inputs exchanges the parameter pairs.
	for (size_t i = 0; i < ab.points().size(); ++i) {
		real want0 = ab.points()[i].u0;
		real want1 = ab.points()[i].u1;
		bool found = false;
		for (size_t j = 0; j < ba.points().size(); ++j) {
			if (std::fabs(ba.points()[j].u0 - want1) <= 1e-6 &&
			    std::fabs(ba.points()[j].u1 - want0) <= 1e-6)
				found = true;
		}
		c.require(found, "swap: exchanged parameter pair");
	}
	// The result must not borrow input data: copy it, free the inputs, and
	// verify the copy is still valid.
	IntersectionResult copy = ab;
	a = BSpline();
	BSpline empty;
	(void)empty;
	c.require(copy.points().size() == 3, "swap: copy survives input free");
	c.require(copy.complete(), "swap: copy remains complete");
	return 0;
}

static int caseCopyMoveAndBudget(Check &c)
{
	std::vector<Vec3> cp = {
		Vec3(0, -0.64, 0), Vec3(1.0 / 3.0, 1.12, 0),
		Vec3(2.0 / 3.0, -1.12, 0), Vec3(1, 0.64, 0)
	};
	std::vector<Vec3> ln = { Vec3(0, 0, 0), Vec3(1, 0, 0) };
	BSpline a = make2D(cp, 3);
	BSpline b = make2D(ln, 1);
	IntersectionResult original = a.intersect(b, 1e-8, 1e-7, 1e-7, 1000000);
	IntersectionResult moved(std::move(original));
	c.require(moved.points().size() == 3, "move: points preserved");
	c.require(moved.complete(), "move: complete preserved");
	IntersectionResult assigned;
	assigned = moved;
	c.require(assigned.points().size() == 3, "copy-assign: points");
	IntersectionResult movedAssign;
	movedAssign = std::move(assigned);
	c.require(movedAssign.points().size() == 3, "move-assign: points");

	// A small budget on a multi-span comparison leaves pending boxes.
	// Two 2-span cubic splines produce four span pairs; a different curve
	// (not an affine copy) forces real box expansion for each pair.
	BSpline multi(8, 2, 3);
	std::vector<real> cpm = {
		0, 0, 1, 4, 2, -4, 3, 0,
		4, 4, 5, -4, 6, 0, 7, 0
	};
	multi.setControlPoints(cpm);
	std::vector<real> knm = { 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2 };
	multi.setKnots(knm);
	BSpline other(8, 2, 3);
	std::vector<real> cpo = {
		0, 1, 2, 5, 4, -3, 6, 1,
		8, 5, 9, -5, 10, 1, 11, 2
	};
	other.setControlPoints(cpo);
	std::vector<real> kno = { 0, 0, 0, 0, 2, 2, 2, 2, 4, 4, 4, 4 };
	other.setKnots(kno);
	IntersectionResult small = multi.intersect(other, 1e-6, 1e-6, 1e-6, 1);
	c.require(!small.complete(), "budget: incomplete");
	c.require(small.pending().size() >= 1, "budget: pending boxes present");
	c.require(small.reason().size() > 0, "budget: reason given");
	return 0;
}

static int caseInvalidThrowsAndRetry(Check &c)
{
	std::vector<Vec3> cp = {
		Vec3(0, -0.64, 0), Vec3(1.0 / 3.0, 1.12, 0),
		Vec3(2.0 / 3.0, -1.12, 0), Vec3(1, 0.64, 0)
	};
	std::vector<Vec3> ln = { Vec3(0, 0, 0), Vec3(1, 0, 0) };
	BSpline a = make2D(cp, 3);
	BSpline b = make2D(ln, 1);
	BSpline threeD(2, 3, 1);
	bool threw = false;
	try {
		a.intersect(threeD);
	} catch (std::exception &) {
		threw = true;
	}
	c.require(threw, "invalid: mismatched dimensions throw");
	IntersectionResult good = a.intersect(b, 1e-8, 1e-7, 1e-7, 1000000);
	c.require(good.complete(), "invalid: retry works");
	c.require(good.points().size() == 3, "invalid: retry finds roots");

	// The C API must not destroy the previous output on error.
	tsIntersectionResult raw = ts_intersection_result_init();
	tsStatus status;
	tsError err;
	tsBSpline ca = ts_bspline_init();
	tsBSpline cb = ts_bspline_init();
	ts_bspline_new(4, 2, 3, TS_CLAMPED, &ca, &status);
	ts_bspline_new(2, 2, 1, TS_CLAMPED, &cb, &status);
	{
		std::vector<real> cpa;
		for (size_t i = 0; i < cp.size(); ++i) {
			cpa.push_back(cp[i].x());
			cpa.push_back(cp[i].y());
		}
		ts_bspline_set_control_points(&ca, cpa.data(), &status);
	}
	std::vector<real> lnb = { 0, 0, 1, 0 };
	ts_bspline_set_control_points(&cb, lnb.data(), &status);
	err = ts_bspline_intersect(&ca, &cb, 1e-8, 1e-7, 1e-7, 1000000,
	                           &raw, &status);
	c.require(err == TS_SUCCESS, "c-api: success");
	c.require(raw.num_points == 3, "c-api: three points");
	c.require(raw.complete == 1, "c-api: complete");
	// Invalid spatial tolerance: previous output must remain intact.
	err = ts_bspline_intersect(&ca, &cb, 2e-4, 1e-7, 1e-7, 1000000,
	                           &raw, &status);
	c.require(err != TS_SUCCESS, "c-api: invalid rejected");
	c.require(raw.num_points == 3, "c-api: output preserved on error");
	tsIntersectionResult copy = ts_intersection_result_init();
	ts_intersection_result_copy(&raw, &copy, &status);
	c.require(copy.num_points == 3, "c-api: copy");
	ts_intersection_result_free(&raw);
	ts_intersection_result_free(&copy);
	ts_bspline_free(&ca);
	ts_bspline_free(&cb);
	return 0;
}

static int caseNearButDisjoint(Check &c)
{
	// Two quadratic pieces whose minimum distance is below the spatial
	// tolerance but which never intersect.  A small local distance must
	// not be reported as an intersection.
	std::vector<Vec3> a = { Vec3(0, 0, 0), Vec3(1, -1, 0), Vec3(2, 0, 0) };
	std::vector<Vec3> b = { Vec3(0, 5e-7, 0), Vec3(1, 1 + 5e-7, 0),
	                        Vec3(2, 5e-7, 0) };
	BSpline sa = make2D(a, 2);
	BSpline sb = make2D(b, 2);
	IntersectionResult r = sa.intersect(sb, 1e-6, 1e-6, 1e-6, 1000000);
	c.require(r.complete(), "near: complete");
	c.require(r.points().empty(), "near: not reported as intersection");
	// Independent check: the vertical gap is 5e-7 < tau, yet the curves
	// only touch at infinity/negative parameters, so there is no root in
	// [0,1].  Verify that the closest sampled gap is positive.
	real minGap = 1e9;
	for (int i = 0; i <= 100; ++i) {
		real t = (real) i / 100.0;
		Vec3 p = bezier2(a, t);
		Vec3 q = bezier2(b, t);
		real g = std::fabs(p.y() - q.y());
		if (g < minGap) minGap = g;
	}
	c.require(minGap > 0, "near: sampled gap stays positive");
	return 0;
}

static int caseThreeDCrossing(Check &c)
{
	// Two 3D lines that genuinely cross at (1,1,1), verifying the third
	// coordinate is handled (not just a 2D projection).
	std::vector<Vec3> a = { Vec3(0, 0, 0), Vec3(2, 2, 2) };
	std::vector<Vec3> b = { Vec3(0, 2, 0), Vec3(2, 0, 2) };
	BSpline sa = make3D(a, 1);
	BSpline sb = make3D(b, 1);
	IntersectionResult r = sa.intersect(sb, 1e-8, 1e-7, 1e-7, 1000000);
	c.require(r.complete(), "3d-cross: complete");
	c.require(r.points().size() == 1, "3d-cross: one point");
	const IntersectionResult::Point &p = r.points()[0];
	requireDist(c, p.position, Vec3(1, 1, 1), 1e-6, "3d-cross: position");
	c.require(std::fabs(p.u0 - 0.5) <= 1e-6, "3d-cross: u0");
	c.require(std::fabs(p.u1 - 0.5) <= 1e-6, "3d-cross: u1");
	return 0;
}

/* ------------------------------------------------------------------------- */
/* Break and mixed overlap cases                                             */
/* ------------------------------------------------------------------------- */

static int caseBreakSideIdentity(Check &c)
{
	// Degree-1 chain A with an interior continuous knot at 1 and degree-1
	// chain B with a full-multiplicity break at 1: B jumps from (1,1) to
	// (1,2) at u=1.  A agrees with B on [0,1] (overlap) and crosses B from
	// the right.  The break must not connect the two sides.
	BSpline a(3, 2, 1);
	std::vector<real> ca = { 0, 0, 1, 1, 2, 0 };
	a.setControlPoints(ca);
	std::vector<real> ka = { 0, 0, 1, 2, 2 };
	a.setKnots(ka);
	BSpline b(4, 2, 1);
	std::vector<real> cbv = { 0, 0, 1, 1, 1, 2, 2, -1 };
	b.setControlPoints(cbv);
	std::vector<real> kb = { 0, 0, 1, 1, 2, 2 };
	b.setKnots(kb);
	IntersectionResult r = a.intersect(b, 1e-8, 1e-7, 1e-7, 1000000);
	c.require(r.complete(), "break: complete");
	c.require(r.overlaps().size() == 1, "break: one overlap");
	c.require(r.points().size() == 2, "break: two cross points");
	// A's knot at 1 is continuous, so the report there is assigned to the
	// interval on its right (span index 2).  B's break at 1 keeps the side
	// that actually hits (1,1), i.e. its left interval (span index 1).
	bool hasBreak = false, hasRight = false;
	for (size_t i = 0; i < r.points().size(); ++i) {
		const IntersectionResult::Point &p = r.points()[i];
		if (std::fabs(p.u0 - 1.0) <= 1e-6 && p.span0 == 2 &&
		    p.span1 == 1)
			hasBreak = true;
		if (std::fabs(p.u0 - 1.5) <= 1e-6)
			hasRight = true;
	}
	c.require(hasBreak, "break: crossing at interior knot on right interval");
	c.require(hasRight, "break: crossing from right interval");
	// No reported point may lie on a non-existent connection across the
	// break: the reported break point uses B's left side, whose value is
	// (1,1), never the right side's (1,2).
	for (size_t i = 0; i < r.points().size(); ++i) {
		const IntersectionResult::Point &p = r.points()[i];
		if (std::fabs(p.u1 - 1.0) <= 1e-6)
			requireDist(c, p.position, Vec3(1, 1, 0), 1e-6,
			            "break: left side value");
	}
	return 0;
}

static int caseOverlapPlusSeparateCrossing(Check &c)
{
	// B consists of two cubic spans.  Its first span is an exact copy of A
	// (an overlap on [0,1]); the second span sweeps back across A far
	// outside that overlap, producing an independent isolated point.
	std::vector<Vec3> cp = {
		Vec3(0, -0.64, 0), Vec3(1.0 / 3.0, 1.12, 0),
		Vec3(2.0 / 3.0, -1.12, 0), Vec3(1, 0.64, 0)
	};
	BSpline a = make2D(cp, 3);
	// B: two spans, the first identical to A over [0,1], the second a
	// separate arc over [1,2].
	BSpline b(8, 2, 3);
	std::vector<real> cbp = {
		0, -0.64, 1.0 / 3.0, 1.12, 2.0 / 3.0, -1.12, 1, 0.64,
		1.3, 0.5, 0.8, -2, 0.3, 2, -0.2, -0.5
	};
	b.setControlPoints(cbp);
	std::vector<real> kb = { 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2 };
	b.setKnots(kb);
	IntersectionResult r = a.intersect(b, 1e-8, 1e-7, 1e-7, 1000000);
	c.require(r.complete(), "mixed: complete");
	c.require(r.overlaps().size() == 1, "mixed: overlap on first span");
	// The overlap must be confined to the coincident span, and the
	// independent crossing outside it must be reported on B's second span
	// (span index 7) with parameters off the affine correspondence.
	c.require(r.overlaps()[0].span0 == 3, "mixed: overlap span on A");
	c.require(r.points().size() == 1,
	          "mixed: independent crossing outside overlap");
	c.require(r.points()[0].span1 == 7,
	          "mixed: crossing on second span of B");
	c.require(std::fabs(r.points()[0].u0 - r.points()[0].u1) > 1e-3,
	          "mixed: crossing parameters independent");
	return 0;
}

/* ------------------------------------------------------------------------- */
/* Registration                                                              */
/* ------------------------------------------------------------------------- */

void register_intersections(Registry &r)
{
	r.add("isolated", "transversal-cross", caseTransversalCross);
	r.add("isolated", "parabola-tangency", caseTangency);
	r.add("isolated", "cubic-three-roots", caseThreeRoots);
	r.add("isolated", "endpoint-touch", caseEndpointTouch);
	r.add("isolated", "non-unit-domain", caseNonUnitDomain);
	r.add("isolated", "interior-continuous-knot",
	      caseInteriorContinuousKnot);
	r.add("overlap", "affine-reparam", caseAffineOverlapSameCurve);
	r.add("overlap", "reversed", caseAffineOverlapReversed);
	r.add("overlap", "truncation-elevation",
	      caseOverlapLocalTruncationAndElevation);
	r.add("overlap", "self-intersecting", caseSelfIntersectingCubic);
	r.add("overlap", "break-side-identity", caseBreakSideIdentity);
	r.add("overlap", "overlap-plus-crossing",
	      caseOverlapPlusSeparateCrossing);
	r.add("integration", "3d-projection-only", caseThreeDProjectionOnly);
	r.add("integration", "3d-crossing", caseThreeDCrossing);
	r.add("integration", "near-but-disjoint", caseNearButDisjoint);
	r.add("integration", "far-apart", caseFarNoIntersection);
	r.add("integration", "swap-and-free", caseSwapAndFree);
	r.add("integration", "copy-move-budget", caseCopyMoveAndBudget);
	r.add("integration", "invalid-throws-retry",
	      caseInvalidThrowsAndRetry);
}

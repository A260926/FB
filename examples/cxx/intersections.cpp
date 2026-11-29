/*
 * Intersection of two three-dimensional spline rails.
 *
 * The first rail is a straight guide and the second is a curved rail that
 * crosses it once. A third rail is the projection of the curved one into
 * a parallel plane offset in Z: an XY-only test would report a crossing,
 * but the full three-dimensional query correctly finds none. The program
 * also shows how an incomplete result (box budget exhausted) is handled
 * through its pending boxes rather than being mistaken for an empty
 * intersection.
 */

#include "tinysplinecxx.h"

#include <cstdio>

int
main()
{
	using tinyspline::real;

	/* First rail: straight line along the X axis through the origin. */
	tinyspline::BSpline guide =
		tinyspline::BSpline(2, 3, 1,
		                     tinyspline::BSpline::Beziers);
	guide.setControlPoints({-3, 0, 0, 3, 0, 0});

	/* Curved rail in the plane z = 0. Its y coordinate runs from -3
	 * to +3, so it must cross the X axis exactly once. */
	tinyspline::BSpline rail =
		tinyspline::BSpline(4, 3, 3,
		                     tinyspline::BSpline::Clamped);
	rail.setControlPoints({
		0, -3, 0,
		-4, 1, 0,
		4, 1, 0,
		0, 3, 0
	});

	/* Same shape lifted to z = 2. It overlaps the first rail in the
	 * XY projection but never approaches it in 3D. */
	tinyspline::BSpline lifted =
		tinyspline::BSpline(4, 3, 3,
		                     tinyspline::BSpline::Clamped);
	lifted.setControlPoints({
		0, -3, 2,
		-4, 1, 2,
		4, 1, 2,
		0, 3, 2
	});

	const real spatial = 1e-6;
	const real paramU = 1e-6;
	const real paramV = 1e-6;

	/* A generous budget lets the query classify the whole domain. */
	tinyspline::Intersections crossing =
		guide.intersect(rail, spatial, paramU, paramV, 1000000);
	std::printf("curved rail:  complete=%d isolated=%zu overlaps=%zu "
	            "pending=%zu boxes=%zu\n",
	            crossing.complete() ? 1 : 0,
	            crossing.isolated().size(),
	            crossing.overlaps().size(),
	            crossing.pending().size(),
	            crossing.boxesExpanded());
	for (const auto &hit : crossing.isolated()) {
		std::printf("  crossing u=%.6f v=%.6f at (%.6f, %.6f, %.6f) "
		            "intervals=(%zu, %zu)\n",
		            hit.u, hit.v,
		            hit.point.x(), hit.point.y(), hit.point.z(),
		            hit.intervalA, hit.intervalB);
	}

	tinyspline::Intersections projectedOnly =
		guide.intersect(lifted, spatial, paramU, paramV, 1000000);
	std::printf("lifted rail:  complete=%d isolated=%zu "
	            "(projection-only crossing rejected in 3D)\n",
	            projectedOnly.complete() ? 1 : 0,
	            projectedOnly.isolated().size());

	/* Two long, mutually overlapping clamped rails exercise the box
	 * budget. With a budget of one the query cannot classify every
	 * interval pair, so it must return pending boxes instead of an
	 * empty intersection. */
	tinyspline::BSpline longA =
		tinyspline::BSpline(5, 3, 3,
		                     tinyspline::BSpline::Clamped);
	longA.setControlPoints({0, 0, 0, 1, 1, 0, 2, -1, 0,
	                        3, 1, 0, 4, 0, 0});
	tinyspline::BSpline longB =
		tinyspline::BSpline(5, 3, 3,
		                     tinyspline::BSpline::Clamped);
	longB.setControlPoints({0, 2, 0, 1, 1, 0, 2, 1, 0,
	                        3, 1, 0, 4, 2, 0});

	tinyspline::Intersections tight =
		longA.intersect(longB, spatial, paramU, paramV, 1);
	std::printf("tight budget: complete=%d isolated=%zu pending=%zu "
	            "reason=%d (1 = budget exhausted)\n",
	            tight.complete() ? 1 : 0,
	            tight.isolated().size(),
	            tight.pending().size(),
	            tight.reason());
	for (const auto &box : tight.pending()) {
		std::printf("  pending u[%.6f, %.6f] v[%.6f, %.6f] "
		            "intervals=(%zu, %zu)\n",
		            box.uFirst, box.uLast,
		            box.vFirst, box.vLast,
		            box.intervalA, box.intervalB);
	}

	/* Re-running the same query with an ample budget completes it. */
	tinyspline::Intersections retry =
		longA.intersect(longB, spatial, paramU, paramV, 1000000);
	std::printf("retry:        complete=%d isolated=%zu pending=%zu\n",
	            retry.complete() ? 1 : 0,
	            retry.isolated().size(),
	            retry.pending().size());

	return 0;
}

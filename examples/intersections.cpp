/**
 * @file
 *
 * Intersection of two three-dimensional spline rails.
 *
 * The example constructs two clamped cubic B-Splines in three dimensions and
 * queries their intersections.  It shows the isolated intersection points,
 * an exact coincident segment (produced by reparametrizing the same curve),
 * and how an incomplete result is detected with a small box budget.
 */

#include <tinysplinecxx.h>
#include <cstdio>
#include <vector>

using namespace tinyspline;

static void printResult(const char *name, const IntersectionResult &r)
{
	std::printf("%s: complete=%s boxes=%zu points=%zu overlaps=%zu "
	            "pending=%zu\n",
	            name,
	            r.complete() ? "true" : "false",
	            r.numBoxes(),
	            r.points().size(),
	            r.overlaps().size(),
	            r.pending().size());
	for (std::size_t i = 0; i < r.points().size(); ++i) {
		const IntersectionResult::Point &p = r.points()[i];
		std::printf("  point %zu: u0=%.9g u1=%.9g "
		            "position=(%.9g, %.9g, %.9g)\n",
		            i, p.u0, p.u1,
		            p.position.x(), p.position.y(), p.position.z());
	}
	for (std::size_t i = 0; i < r.overlaps().size(); ++i) {
		const IntersectionResult::Overlap &o = r.overlaps()[i];
		std::printf("  overlap %zu: u0=[%.9g, %.9g] "
		            "u1=[%.9g, %.9g] a=%.9g b=%.9g\n",
		            i, o.u0Min, o.u0Max,
		            o.u1AtU0Min, o.u1AtU0Max, o.a, o.b);
	}
	if (!r.complete()) {
		std::printf("  reason: %s\n", r.reason().c_str());
	}
}

int main()
{
	// A spatial rail: a cubic curve rising and falling in z.
	BSpline rail1(4, 3, 3);
	std::vector<real> ctrlp1 = {
		0, 0, 0,
		1, 2, 2,
		2, -2, 2,
		3, 0, 0
	};
	rail1.setControlPoints(ctrlp1);

	// A second rail that passes through two points of rail1, i.e. it
	// crosses rail1 twice in space.
	BSpline rail2(4, 3, 3);
	std::vector<real> ctrlp2 = {
		1.5, 0.0, 1.5,
		1.8, -0.192, 1.32,
		2.1, -0.384, 1.14,
		2.4, -0.576, 0.96
	};
	rail2.setControlPoints(ctrlp2);

	std::printf("Crossing 3D rails:\n");
	IntersectionResult crossing = rail1.intersect(rail2);
	printResult("crossing", crossing);

	// The same rail against an exactly reparametrized copy.  This produces
	// an overlap interval rather than a cloud of isolated points.
	BSpline reparam(4, 3, 3);
	std::vector<real> ctrlp3 = ctrlp1;
	reparam.setControlPoints(ctrlp3);
	std::vector<real> knots = {0, 0, 0, 0, 5, 5, 5, 5};
	reparam.setKnots(knots);

	std::printf("\nCoincident rails (affine reparametrization):\n");
	IntersectionResult coincident = rail1.intersect(reparam);
	printResult("coincident", coincident);

	// A deliberately small box budget leaves part of the parameter domain
	// unresolved.  The result is incomplete and carries pending boxes; it
	// must not be mistaken for an empty intersection.
	BSpline multi(8, 3, 3);
	std::vector<real> ctrlp4 = {
		0, 0, 0,
		1, 4, 1,
		2, -4, -1,
		3, 0, 0,
		4, 4, 1,
		5, -4, -1,
		6, 0, 0,
		7, 0, 0
	};
	std::vector<real> knots4 = {0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2};
	multi.setControlPoints(ctrlp4);
	multi.setKnots(knots4);

	std::printf("\nBudget-limited query:\n");
	IntersectionResult limited = multi.intersect(multi, 1e-6, 1e-6, 1e-6, 1);
	printResult("limited", limited);
	std::printf("  incomplete result has %zu pending parameter boxes\n",
	            limited.pending().size());

	return 0;
}

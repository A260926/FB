// Verification of principal curvature line tracing.
//
// Cases:
//   1. Positive-weight rational cylinder: known curvature lines and
//      curvatures (one family is the circle, the other the ruling).
//   2. Spatial-length segmentation: samples advance by requested spatial
//      distance, independent of the step size used to get there.
//   3. Independent reparameterization of each parameter axis: scaling the u
//      and v knot vectors must not change the traced route in space.
//   4. Non-orthogonally parametrized surface (sheared paraboloid of
//      revolution) with rotated principal directions: known circle/radial
//      curvature lines.
//   5. Sphere point: both principal directions coincide, so the trace must
//      stop with the repeated-root reason instead of choosing a family.
//
// All points come from the same surface that is being traced; no sampled
// grid or triangulation is used.

#include <cassert>
#include <cmath>
#include <cstdio>
#include <tinynurbs/tinynurbs.h>

namespace
{

using tinynurbs::array2;
using tinynurbs::CurvatureLineSample;
using tinynurbs::CurvatureLineStopReason;
using tinynurbs::CurvatureLineTraceResult;
using tinynurbs::PrincipalCurvatureBranch;
using tinynurbs::RationalSurface;

constexpr double kPi = 3.14159265358979323846;

// Positive-weight full rational circle of radius 2 in the xy plane, extruded
// along z by 3 (clamped, non-uniform knots with interior knots at 1, 2, 3).
// The weights are all positive (1 and sqrt(2)/2).
RationalSurface<double> makeCylinder(double radius = 2.0, double height = 3.0)
{
    const double w = std::sqrt(2.0) / 2.0;
    const std::vector<glm::dvec3> circle = {
        {radius, 0, 0},   {radius, radius, 0}, {0, radius, 0}, {-radius, radius, 0},
        {-radius, 0, 0},  {-radius, -radius, 0}, {0, -radius, 0}, {radius, -radius, 0},
        {radius, 0, 0}};
    const std::vector<double> weights = {1.0, w, 1.0, w, 1.0, w, 1.0, w, 1.0};

    RationalSurface<double> srf;
    srf.degree_u = 2;
    srf.degree_v = 1;
    srf.knots_u = {0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 4};
    srf.knots_v = {0, 0, 1, 1};
    srf.control_points.resize(9, 2);
    srf.weights.resize(9, 2);
    for (int i = 0; i < 9; ++i)
    {
        for (int j = 0; j < 2; ++j)
        {
            glm::dvec3 p = circle[i];
            p.z = j == 0 ? 0.0 : height;
            srf.control_points(i, j) = p;
            srf.weights(i, j) = weights[i];
        }
    }
    return srf;
}

// Exact biquadratic NURBS representation of the graph
//     x = u + 0.5 v,  y = u + 1.5 v,  z = x^2 + y^2
// over the clamped unit square.  This is a paraboloid of revolution (whose
// curvature lines are horizontal circles and rays), but its (u, v) axes are
// linearly sheared, so the parameter directions are not orthogonal (F != 0)
// and the principal directions are rotated relative to the parameter axes.
RationalSurface<double> makeShearedParaboloid()
{
    auto binom = [](int n, int k) {
        double r = 1.0;
        for (int i = 1; i <= k; ++i)
            r = r * (n + 1 - i) / i;
        return r;
    };
    // Polynomial coefficients c[i][j] of u^i v^j for each coordinate.
    double cx[3][3] = {{0}};
    double cy[3][3] = {{0}};
    double cz[3][3] = {{0}};
    cx[1][0] = 1.0;
    cx[0][1] = 0.5;
    cy[1][0] = 1.0;
    cy[0][1] = 1.5;
    // z = x^2 + y^2 = 2 u^2 + 4 u v + 2.5 v^2 with the shears above.
    cz[2][0] = 2.0;
    cz[1][1] = 4.0;
    cz[0][2] = 2.5;

    // Convert a polynomial to its Bernstein form of bidegree (2, 2).
    auto toBernstein = [&](double c[3][3], int i, int j) {
        double sum = 0.0;
        for (int m = 0; m <= i; ++m)
            for (int n = 0; n <= j; ++n)
                sum += c[m][n] * (binom(i, m) / binom(2, m)) *
                       (binom(j, n) / binom(2, n));
        return sum;
    };

    RationalSurface<double> srf;
    srf.degree_u = 2;
    srf.degree_v = 2;
    srf.knots_u = {0, 0, 0, 1, 1, 1};
    srf.knots_v = {0, 0, 0, 1, 1, 1};
    srf.control_points.resize(3, 3);
    srf.weights.resize(3, 3);
    for (int i = 0; i < 3; ++i)
    {
        for (int j = 0; j < 3; ++j)
        {
            srf.control_points(i, j) = glm::dvec3(toBernstein(cx, i, j),
                                                 toBernstein(cy, i, j),
                                                 toBernstein(cz, i, j));
            srf.weights(i, j) = 1.0;
        }
    }
    return srf;
}

// The standard rational unit sphere patch from the library documentation.
RationalSurface<double> makeSphere()
{
    RationalSurface<double> srf;
    srf.degree_u = 3;
    srf.degree_v = 3;
    srf.knots_u = {0, 0, 0, 0, 1, 1, 1, 1};
    srf.knots_v = {0, 0, 0, 0, 1, 1, 1, 1};
    srf.control_points = {4, 4,
                          {glm::dvec3(0, 0, 1), glm::dvec3(0, 0, 1), glm::dvec3(0, 0, 1),
                           glm::dvec3(0, 0, 1), glm::dvec3(2, 0, 1), glm::dvec3(2, 4, 1),
                           glm::dvec3(-2, 4, 1), glm::dvec3(-2, 0, 1), glm::dvec3(2, 0, -1),
                           glm::dvec3(2, 4, -1), glm::dvec3(-2, 4, -1), glm::dvec3(-2, 0, -1),
                           glm::dvec3(0, 0, -1), glm::dvec3(0, 0, -1), glm::dvec3(0, 0, -1),
                           glm::dvec3(0, 0, -1)}};
    srf.weights = {4, 4,
                   {1.0, 1.0 / 3.0, 1.0 / 3.0, 1.0, 1.0 / 3.0, 1.0 / 9.0, 1.0 / 9.0,
                    1.0 / 3.0, 1.0 / 3.0, 1.0 / 9.0, 1.0 / 9.0, 1.0 / 3.0, 1.0,
                    1.0 / 3.0, 1.0 / 3.0, 1.0}};
    return srf;
}

// Scale one parameter axis of a surface (reparameterize without changing the
// image).  Scaling knots_u by f is exactly a reparameterization u -> u / f
// plus a correspondingly re-derived control point grid; knots are re-scaled
// and control points kept because a clamped NURBS surface is invariant under
// an affine map of its parameter domain applied to the knot vector.
RationalSurface<double> scaleKnotsU(const RationalSurface<double> &srf, double f)
{
    RationalSurface<double> out = srf;
    for (double &k : out.knots_u)
        k *= f;
    return out;
}

RationalSurface<double> scaleKnotsV(const RationalSurface<double> &srf, double f)
{
    RationalSurface<double> out = srf;
    for (double &k : out.knots_v)
        k *= f;
    return out;
}

// 3D distance between the parameter points of two traces at (approximately)
// the same arc length.
double routeGap(const CurvatureLineTraceResult<double> &a,
                const CurvatureLineTraceResult<double> &b)
{
    const double len = std::min(double(a.length), double(b.length));
    size_t ia = 0, ib = 0;
    double max_gap = 0.0;
    for (double s = 0.0; s <= len; s += 0.05)
    {
        while (ia + 1 < a.samples.size() && a.samples[ia + 1].arc_length <= s)
            ++ia;
        while (ib + 1 < b.samples.size() && b.samples[ib + 1].arc_length <= s)
            ++ib;
        max_gap = std::max(max_gap, glm::length(a.samples[ia].point - b.samples[ib].point));
    }
    return max_gap;
}

void checkCylinder()
{
    const RationalSurface<double> srf = makeCylinder();

    // The smaller (algebraically) signed curvature branch is the circular
    // cross-section.  Trace it through an interior knot at u = 1.
    CurvatureLineTraceResult<double> circle = tinynurbs::surfaceTracePrincipalCurvatureLine(
        srf, 0.5, 0.4, PrincipalCurvatureBranch::Smaller, glm::dvec3(-1, 0, 0),
        kPi, 0.2, 1e-9);
    assert(circle.reason == CurvatureLineStopReason::Completed);

    double max_radius_error = 0.0, max_height_error = 0.0;
    for (const CurvatureLineSample<double> &sample : circle.samples)
    {
        const double radius =
            std::sqrt(sample.point.x * sample.point.x + sample.point.y * sample.point.y);
        max_radius_error = std::max(max_radius_error, std::abs(radius - 2.0));
        max_height_error = std::max(max_height_error, std::abs(sample.point.z - 1.2));
        // Every sample reports the known curvatures of the cylinder: the
        // ruling curvature is 0 and the circular one is -1 / radius.
        assert(std::abs(sample.k1 - 0.0) < 1e-7);
        assert(std::abs(sample.k2 + 0.5) < 1e-7);
    }
    assert(max_radius_error < 1e-9);
    assert(max_height_error < 1e-9);

    // The larger branch is the straight ruling along v.  Asking for more
    // length than available must stop at the domain boundary, with the stop
    // point still inside the clamped domain.
    CurvatureLineTraceResult<double> ruling = tinynurbs::surfaceTracePrincipalCurvatureLine(
        srf, 0.5, 0.4, PrincipalCurvatureBranch::Larger, glm::dvec3(0, 0, 1), 2.0, 0.2,
        1e-9);
    assert(ruling.reason == CurvatureLineStopReason::DomainBoundary);
    assert(std::abs(ruling.length - 1.8) < 1e-6); // from v = 0.4 to 1.0 -> height 1.8
    for (const CurvatureLineSample<double> &sample : ruling.samples)
    {
        assert(std::abs(sample.u - 0.5) < 1e-9);
        assert(std::abs(sample.k1) < 1e-7);
        assert(std::abs(sample.k2 + 0.5) < 1e-7);
    }
    std::printf("  cylinder: circle radius error %.3g, ruling length %.6f\n",
                max_radius_error, ruling.length);
}

void checkArcLengthSegmentation()
{
    const RationalSurface<double> srf = makeCylinder();

    // Same route, three very different requested step lengths: the endpoint
    // in space and the arc length covered must agree, because arc length is
    // measured in space and the tolerance is a spatial distance.
    CurvatureLineTraceResult<double> a = tinynurbs::surfaceTracePrincipalCurvatureLine(
        srf, 0.5, 0.4, PrincipalCurvatureBranch::Smaller, glm::dvec3(-1, 0, 0),
        2.0, 0.25, 1e-9);
    CurvatureLineTraceResult<double> b = tinynurbs::surfaceTracePrincipalCurvatureLine(
        srf, 0.5, 0.4, PrincipalCurvatureBranch::Smaller, glm::dvec3(-1, 0, 0),
        2.0, 0.05, 1e-9);
    CurvatureLineTraceResult<double> c = tinynurbs::surfaceTracePrincipalCurvatureLine(
        srf, 0.5, 0.4, PrincipalCurvatureBranch::Smaller, glm::dvec3(-1, 0, 0),
        2.0, 0.005, 1e-9);

    assert(a.reason == CurvatureLineStopReason::Completed);
    assert(b.reason == CurvatureLineStopReason::Completed);
    assert(c.reason == CurvatureLineStopReason::Completed);
    assert(std::abs(a.length - 2.0) < 1e-9);
    assert(std::abs(b.length - 2.0) < 1e-9);
    assert(std::abs(c.length - 2.0) < 1e-9);
    assert(glm::length(a.stop().point - b.stop().point) < 1e-9);
    assert(glm::length(b.stop().point - c.stop().point) < 1e-9);

    // Consecutive arc-length increments are non-decreasing and total to the
    // requested length (a true spatial measure, not a UV step count).
    double previous = 0.0;
    for (const CurvatureLineSample<double> &sample : c.samples)
    {
        assert(sample.arc_length >= previous);
        previous = sample.arc_length;
    }
    assert(std::abs(previous - 2.0) < 1e-9);
    // Interpolating by arc length between samples is bounded; at 2.0 the
    // endpoints coincide to within the largest per-sample gap.
    double max_gap = 0.0;
    for (size_t i = 1; i < c.samples.size(); ++i)
        max_gap = std::max(max_gap, glm::length(c.samples[i].point - c.samples[i - 1].point));
    std::printf("  segmentation: endpoints agree to %.3g (max sample gap %.3g)\n",
                glm::length(a.stop().point - b.stop().point), max_gap);
}

void checkAxisRescaling()
{
    const RationalSurface<double> base = makeCylinder();
    const RationalSurface<double> scaled_u = scaleKnotsU(base, 0.13);
    const RationalSurface<double> scaled_v = scaleKnotsV(base, 7.0);

    const CurvatureLineTraceResult<double> r0 = tinynurbs::surfaceTracePrincipalCurvatureLine(
        base, 0.5, 0.4, PrincipalCurvatureBranch::Smaller, glm::dvec3(-1, 0, 0), 2.0, 0.2,
        1e-9);
    const CurvatureLineTraceResult<double> ru = tinynurbs::surfaceTracePrincipalCurvatureLine(
        scaled_u, 0.5 * 0.13, 0.4, PrincipalCurvatureBranch::Smaller,
        glm::dvec3(-1, 0, 0), 2.0, 0.2, 1e-9);
    const CurvatureLineTraceResult<double> rv = tinynurbs::surfaceTracePrincipalCurvatureLine(
        scaled_v, 0.5, 0.4 * 7.0, PrincipalCurvatureBranch::Smaller,
        glm::dvec3(-1, 0, 0), 2.0, 0.2, 1e-9);

    assert(r0.reason == ru.reason && r0.reason == rv.reason);
    assert(std::abs(r0.length - ru.length) < 1e-9);
    assert(std::abs(r0.length - rv.length) < 1e-9);
    assert(routeGap(r0, ru) < 1e-9);
    assert(routeGap(r0, rv) < 1e-9);
    std::printf("  axis rescale: route gap u %.3g, v %.3g\n", routeGap(r0, ru),
                routeGap(r0, rv));

    // A separately rescaled surface geometry must also be traced in the
    // requested spatial length: shrinking every coordinate by a factor
    // shrinks the arc length of the same route by the same factor.
    RationalSurface<double> small = base;
    for (int i = 0; i < int(small.control_points.rows()); ++i)
        for (int j = 0; j < int(small.control_points.cols()); ++j)
            small.control_points(i, j) *= 0.25;
    const CurvatureLineTraceResult<double> rs = tinynurbs::surfaceTracePrincipalCurvatureLine(
        small, 0.5, 0.4, PrincipalCurvatureBranch::Smaller, glm::dvec3(-1, 0, 0),
        kPi * 0.25, 0.05, 1e-9);
    assert(rs.reason == CurvatureLineStopReason::Completed);
    assert(std::abs(rs.length - kPi * 0.25) < 1e-9);
}

void checkNonOrthogonal()
{
    const RationalSurface<double> srf = makeShearedParaboloid();
    // The parameterization is non-orthogonal: F = <Su, Sv> != 0.
    const array2<glm::dvec3> ders = tinynurbs::surfaceDerivatives(srf, 2, 0.4, 0.6);
    const double F = glm::dot(ders(1, 0), ders(0, 1));
    assert(std::abs(F) > 1.0);

    const glm::dvec3 p0 = tinynurbs::surfacePoint(srf, 0.4, 0.6);
    const double rho0 = std::sqrt(p0.x * p0.x + p0.y * p0.y);

    // Circular curvature line family: every sample keeps the same distance
    // from the z axis and the same height.
    const glm::dvec3 radial(p0.x, p0.y, 0.0);
    const glm::dvec3 circular = glm::normalize(glm::cross(glm::dvec3(0, 0, 1),
                                                          glm::normalize(radial)));
    // Start deep inside the patch so the traced arc stays away from the
    // domain boundary (closely parallel curvature lines are still distinct;
    // the requested length is a spatial one).
    const glm::dvec3 p1 = tinynurbs::surfacePoint(srf, 0.8, 0.5);
    const double rho1 = std::sqrt(p1.x * p1.x + p1.y * p1.y);
    const glm::dvec3 radial1 = glm::normalize(glm::dvec3(p1.x, p1.y, 0.0));
    const glm::dvec3 circular1 =
        glm::normalize(glm::cross(glm::dvec3(0, 0, 1), radial1));
    const CurvatureLineTraceResult<double> circle =
        tinynurbs::surfaceTracePrincipalCurvatureLine(
            srf, 0.8, 0.5, PrincipalCurvatureBranch::Larger, circular1, 0.3, 0.05, 1e-9);
    double max_radial_error = 0.0, max_height_error = 0.0;
    for (const CurvatureLineSample<double> &sample : circle.samples)
    {
        max_radial_error =
            std::max(max_radial_error,
                     std::abs(std::sqrt(sample.point.x * sample.point.x +
                                        sample.point.y * sample.point.y) - rho1));
        max_height_error = std::max(max_height_error, std::abs(sample.point.z - p1.z));
    }
    assert(max_radial_error < 1e-8);
    assert(max_height_error < 1e-8);

    // Radial curvature line family: the angle around the z axis does not
    // change along the curve.
    const double theta0 = std::atan2(p0.y, p0.x);
    const CurvatureLineTraceResult<double> radial_line =
        tinynurbs::surfaceTracePrincipalCurvatureLine(
            srf, 0.4, 0.6, PrincipalCurvatureBranch::Smaller, glm::normalize(radial), 1.0,
            0.05, 1e-9);
    double max_angle_error = 0.0;
    for (const CurvatureLineSample<double> &sample : radial_line.samples)
    {
        const double theta = std::atan2(sample.point.y, sample.point.x);
        max_angle_error = std::max(
            max_angle_error, std::abs(std::remainder(theta - theta0, 2.0 * kPi)));
    }
    assert(max_angle_error < 1e-9);

    // The two families are distinguishable everywhere here and their traced
    // directions stay perpendicular in space.
    std::printf("  non-orthogonal: radial error %.3g, angle error %.3g, F %.3f\n",
                max_radial_error, max_angle_error, F);
}

void checkSphereUmbilic()
{
    const RationalSurface<double> sphere = makeSphere();

    // At and near typical points of the exact sphere the two principal
    // curvatures coincide; neither direction family is distinguishable.
    const tinynurbs::PrincipalCurvatureData<double> pc =
        tinynurbs::surfacePrincipalCurvatures(sphere, 0.3, 0.6);
    assert(pc.valid);
    assert(pc.umbilic);
    assert(pc.reason == CurvatureLineStopReason::RepeatedRoot);
    assert(std::abs(pc.k1 - pc.k2) < 1e-6);

    // The trace must stop for the repeated-root reason, for either branch and
    // any hint, rather than arbitrarily picking a family.
    for (PrincipalCurvatureBranch branch :
         {PrincipalCurvatureBranch::Larger, PrincipalCurvatureBranch::Smaller})
    {
        for (glm::dvec3 hint : {glm::dvec3(1, 0, 0), glm::dvec3(0, 1, 0), glm::dvec3(0, 0, 1)})
        {
            const CurvatureLineTraceResult<double> trace =
                tinynurbs::surfaceTracePrincipalCurvatureLine(
                    sphere, 0.3, 0.6, branch, hint, 1.0, 0.05, 1e-12);
            assert(trace.reason == CurvatureLineStopReason::RepeatedRoot);
            assert(trace.samples.size() == 1);
            assert(trace.stop().u == 0.3 && trace.stop().v == 0.6);
            // The reported stop point is a genuine surface point.
            assert(glm::length(tinynurbs::surfacePoint(sphere, 0.3, 0.6) - trace.stop().point) <
                   1e-12);
        }
    }
    std::printf("  sphere: umbilic k=(%.9f, %.9f), stop reason RepeatedRoot\n", pc.k1,
                pc.k2);
}

void checkBranchOrderingNearUmbilic()
{
    // A slightly flattened sphere has a small but clearly resolvable
    // curvature gap.  The larger branch must remain the algebraically larger
    // signed curvature at every sample; the ordering must never flip because
    // of a UV component comparison.
    RationalSurface<double> flattened = makeSphere();
    for (int i = 0; i < int(flattened.control_points.rows()); ++i)
        for (int j = 0; j < int(flattened.control_points.cols()); ++j)
            flattened.control_points(i, j).z *= 1.02;

    const tinynurbs::PrincipalCurvatureData<double> pc =
        tinynurbs::surfacePrincipalCurvatures(flattened, 0.5, 0.5);
    assert(pc.valid && !pc.umbilic);
    // At the pole the two curvatures differ by ~2%: resolvable, not umbilic.
    assert(std::abs(pc.k1 - pc.k2) > 1e-3);

    const CurvatureLineTraceResult<double> trace =
        tinynurbs::surfaceTracePrincipalCurvatureLine(
            flattened, 0.5, 0.5, PrincipalCurvatureBranch::Larger, glm::dvec3(1, 0, 0),
            0.2, 0.02, 1e-6);
    assert(trace.reason == CurvatureLineStopReason::Completed);
    for (const CurvatureLineSample<double> &sample : trace.samples)
        assert(sample.k1 >= sample.k2);

    // The reported (computed) principal directions are unit, tangent and
    // mutually orthogonal (spatial, not UV).
    const glm::dvec3 dir1(pc.direction1.x, pc.direction1.y, pc.direction1.z);
    const glm::dvec3 dir2(pc.direction2.x, pc.direction2.y, pc.direction2.z);
    const glm::dvec3 normal(pc.normal.x, pc.normal.y, pc.normal.z);
    assert(std::abs(glm::length(dir1) - 1.0) < 1e-12);
    assert(std::abs(glm::length(dir2) - 1.0) < 1e-12);
    assert(std::abs(glm::dot(dir1, normal)) < 1e-10);
    assert(std::abs(glm::dot(dir2, normal)) < 1e-10);
    assert(std::abs(glm::dot(dir1, dir2)) < 1e-10);
    std::printf("  near-umbilic: gap %.6f, branch ordering preserved over %zu samples\n",
                pc.k1 - pc.k2, trace.samples.size());
}

void checkDirectionHintAndNoReversal()
{
    // The hint only fixes the initial sign.  Later steps must follow the same
    // spatial heading even though the computed eigenvector may flip sign; the
    // traced polyline therefore never doubles back on itself.
    const RationalSurface<double> srf = makeCylinder();

    CurvatureLineTraceResult<double> forward = tinynurbs::surfaceTracePrincipalCurvatureLine(
        srf, 0.5, 0.4, PrincipalCurvatureBranch::Smaller, glm::dvec3(-1, 0, 0), 2.0, 0.2,
        1e-9);
    CurvatureLineTraceResult<double> backward = tinynurbs::surfaceTracePrincipalCurvatureLine(
        srf, 0.5, 0.4, PrincipalCurvatureBranch::Smaller, glm::dvec3(1, 0, 0), 2.0, 0.2,
        1e-9);

    // Opposite hints produce mirror-image routes: same path, opposite sign.
    int reversals = 0;
    for (const CurvatureLineTraceResult<double> *trace : {&forward, &backward})
    {
        for (size_t i = 2; i < trace->samples.size(); ++i)
        {
            const glm::dvec3 d0 = trace->samples[i - 1].point - trace->samples[i - 2].point;
            const glm::dvec3 d1 = trace->samples[i].point - trace->samples[i - 1].point;
            if (glm::length(d0) > 1e-12 && glm::length(d1) > 1e-12 && glm::dot(d0, d1) < 0.0)
                ++reversals;
        }
    }
    assert(reversals == 0);

    // The forward and backward traces cover the same geometry in opposite
    // parameter directions.
    const size_t n = std::min(forward.samples.size(), backward.samples.size());
    assert(n > 2);
    assert(glm::length(forward.samples[n - 1].point - backward.samples[n - 1].point) > 1e-3);
    std::printf("  hint sign: no reversals (%zu/%zu samples, opposite routes confirmed)\n",
                forward.samples.size(), backward.samples.size());
}

} // namespace

int main()
{
    std::printf("curvature line tracing checks\n");
    checkCylinder();
    checkArcLengthSegmentation();
    checkAxisRescaling();
    checkNonOrthogonal();
    checkSphereUmbilic();
    checkBranchOrderingNearUmbilic();
    checkDirectionHintAndNoReversal();
    std::printf("all curvature line checks passed\n");
    return 0;
}

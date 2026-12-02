/**
 * Functions for evaluating principal curvatures and tracing principal
 * curvature lines on (rational) NURBS surfaces.
 *
 * The curvature data is obtained from the point and the first and second
 * derivatives of the surface itself; no triangulation or sampled grid is
 * involved.  The tracer advances in the tangent plane and measures its step
 * length as an actual spatial (arc) length, so it is independent of the scale
 * of either parameter axis.
 *
 * Use of this source code is governed by a BSD-style license that can be found in
 * the LICENSE file.
 */

#ifndef TINYNURBS_CURVATURE_H
#define TINYNURBS_CURVATURE_H

#include "../util/util.h"
#include "evaluate.h"
#include "glm/glm.hpp"
#include "surface.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>
#include <vector>

namespace tinynurbs
{

/**
 * Which one of the two signed principal curvature branches to follow.
 * "Larger" is the algebraically larger signed curvature (k1) and "Smaller"
 * is the algebraically smaller one (k2); both are ordered by the sign of the
 * curvature, not by magnitude and not by a component of the direction.
 */
enum class PrincipalCurvatureBranch
{
    Larger = 0,
    Smaller = 1,
    // Convenience aliases for the two signed branches
    Max = Larger,
    Min = Smaller,
    K1 = Larger,
    K2 = Smaller,
    k1 = Larger,
    k2 = Smaller
};

/** Legacy aliases for PrincipalCurvatureBranch. */
using CurvatureBranch = PrincipalCurvatureBranch;
using CurvatureLineBranch = PrincipalCurvatureBranch;
using PrincipalBranch = PrincipalCurvatureBranch;

/** Legacy spellings of the two branches. */
static const PrincipalCurvatureBranch kLargerCurvature = PrincipalCurvatureBranch::Larger;
static const PrincipalCurvatureBranch kSmallerCurvature = PrincipalCurvatureBranch::Smaller;

/** Convenience constant names for the branches. */
static const PrincipalCurvatureBranch kPrincipalCurvatureLarger =
    PrincipalCurvatureBranch::Larger;
static const PrincipalCurvatureBranch kPrincipalCurvatureSmaller =
    PrincipalCurvatureBranch::Smaller;

/**
 * Reason why a principal curvature line trace stopped.
 * Every value describes a different event and can be tested independently.
 */
enum class CurvatureLineStopReason
{
    /** The requested spatial length was reached. */
    Completed = 0,
    /** The two principal curvatures coincided (umbilic point); the two
     * curvature line families cannot be distinguished there. */
    RepeatedRoot,
    /** The surface parametrization is singular (vanishing/parallel tangents)
     * at the evaluated point. */
    DegenerateParametrization,
    /** The trace reached the boundary of the clamped parameter domain. */
    DomainBoundary,
    /** The surface is not smooth enough to continue: its point, first or
     * second derivatives (and therefore its principal directions/curvatures)
     * differ between the two sides of an interior knot. */
    DerivativeDiscontinuity,
    /** The starting parameter or the requested length is invalid. */
    InvalidInput,
    /** The maximum number of steps was exhausted before covering the
     * requested length. */
    MaxSteps,
    // Aliases for convenience
    Done = Completed,
    Umbilic = RepeatedRoot,
    Degenerate = DegenerateParametrization,
    Boundary = DomainBoundary,
    Discontinuity = DerivativeDiscontinuity
};

/** Convenience constant names for the stop reasons. */
static const CurvatureLineStopReason kCurvatureLineCompleted =
    CurvatureLineStopReason::Completed;
static const CurvatureLineStopReason kCurvatureLineRepeatedRoot =
    CurvatureLineStopReason::RepeatedRoot;
static const CurvatureLineStopReason kCurvatureLineDegenerate =
    CurvatureLineStopReason::DegenerateParametrization;
static const CurvatureLineStopReason kCurvatureLineBoundary =
    CurvatureLineStopReason::DomainBoundary;
static const CurvatureLineStopReason kCurvatureLineDiscontinuity =
    CurvatureLineStopReason::DerivativeDiscontinuity;

/** Legacy aliases for CurvatureLineStopReason. */
using CurvatureTraceStopReason = CurvatureLineStopReason;
using CurvatureLineStop = CurvatureLineStopReason;
using CurvatureLineStopStatus = CurvatureLineStopReason;

/** Human readable name of a stop reason (useful for diagnostics/tests). */
inline const char *curvatureLineStopReasonName(CurvatureLineStopReason reason)
{
    switch (reason)
    {
    case CurvatureLineStopReason::Completed:
        return "Completed";
    case CurvatureLineStopReason::RepeatedRoot:
        return "RepeatedRoot";
    case CurvatureLineStopReason::DegenerateParametrization:
        return "DegenerateParametrization";
    case CurvatureLineStopReason::DomainBoundary:
        return "DomainBoundary";
    case CurvatureLineStopReason::DerivativeDiscontinuity:
        return "DerivativeDiscontinuity";
    case CurvatureLineStopReason::InvalidInput:
        return "InvalidInput";
    case CurvatureLineStopReason::MaxSteps:
        return "MaxSteps";
    }
    return "Unknown";
}

/**
 * Principal curvature data at one parameter value.
 * k1 is the algebraically larger and k2 the algebraically smaller signed
 * principal curvature.  direction1/direction2 are the corresponding unit
 * spatial principal directions (zero vectors when the point is umbilic or
 * the parametrization is degenerate).
 */
template <typename T> struct PrincipalCurvatureData
{
    bool valid = false;
    bool umbilic = false;
    CurvatureLineStopReason reason = CurvatureLineStopReason::InvalidInput;
    T k1 = T(0);
    T k2 = T(0);
    glm::vec<3, T> point = glm::vec<3, T>(T(0));
    glm::vec<3, T> normal = glm::vec<3, T>(T(0));
    glm::vec<3, T> direction1 = glm::vec<3, T>(T(0));
    glm::vec<3, T> direction2 = glm::vec<3, T>(T(0));
};

/**
 * One sample along a traced principal curvature line.
 * The point is evaluated directly from the same surface at (u, v); k1/k2 are
 * the two signed principal curvatures at that sample.
 */
template <typename T> struct CurvatureLineSample
{
    T u = T(0);
    T v = T(0);
    T arc_length = T(0);
    glm::vec<3, T> point = glm::vec<3, T>(T(0));
    T k1 = T(0);
    T k2 = T(0);
};

/**
 * Options for the curvature line tracer.
 * A non-positive step_length or tolerance selects an automatic value derived
 * from the control point bounding box of the surface.  step_length is the
 * actual spatial arc length between consecutive samples; tolerance is a
 * spatial distance.  Internally each requested step is integrated with
 * adaptive subdivision so that the local position error stays below the
 * tolerance, but the total spatial advance of a step is always the requested
 * step_length.  Samples are therefore spaced evenly in space and their
 * arc_length fields are true spatial distances.
 */
template <typename T> struct CurvatureLineTraceOptions
{
    /** Spatial arc length between consecutive samples (<= 0: automatic). */
    T step_length = T(0);
    /** Spatial distance tolerance (<= 0: automatic).  A step is refined until
     * the local position error is below this value. */
    T tolerance = T(0);
    /** Relative curvature tolerance used to detect repeated roots
     * (<= 0: automatic, based on machine epsilon). */
    T umbilic_tolerance = T(0);
    /** Hard limit on the number of accepted steps (<= 0: automatic). */
    int max_steps = 0;
};

/**
 * Result of tracing one principal curvature line.
 * samples always contains the start point and then each accepted step; the
 * last sample is the stop point and is guaranteed to lie inside the clamped
 * parameter domain.
 */
template <typename T> struct CurvatureLineTraceResult
{
    std::vector<CurvatureLineSample<T>> samples;
    CurvatureLineStopReason reason = CurvatureLineStopReason::InvalidInput;
    /** Actually traced spatial length (may be shorter than requested when a
     * stop event occurred). */
    T length = T(0);
    /** Number of accepted integration steps. */
    int steps = 0;
    /** Number of rejected/refined sub-steps (diagnostic). */
    int rejected_steps = 0;

    const CurvatureLineSample<T> &stop() const { return samples.back(); }
    CurvatureLineSample<T> &stop() { return samples.back(); }
};

/////////////////////////////////////////////////////////////////////

namespace internal
{

template <typename T> inline glm::dvec3 toDvec(const glm::vec<3, T> &v)
{
    return glm::dvec3(double(v.x), double(v.y), double(v.z));
}

template <typename T> inline glm::vec<3, T> fromDvec(const glm::dvec3 &v)
{
    return glm::vec<3, T>(T(v.x), T(v.y), T(v.z));
}

/** Same rational surface with double precision data.  The differential
 * geometry is always evaluated in double, which keeps curvature estimates
 * meaningful even when the input surface uses float.  This does not change
 * the surface: points and derivatives describe the identical rational
 * patch. */
inline RationalSurface<double> toDoubleSurface(const RationalSurface<double> &srf)
{
    return srf;
}

template <typename T> RationalSurface<double> toDoubleSurface(const RationalSurface<T> &srf)
{
    RationalSurface<double> out;
    out.degree_u = srf.degree_u;
    out.degree_v = srf.degree_v;
    out.knots_u.assign(srf.knots_u.begin(), srf.knots_u.end());
    out.knots_v.assign(srf.knots_v.begin(), srf.knots_v.end());
    out.control_points.resize(srf.control_points.rows(), srf.control_points.cols());
    out.weights.resize(srf.weights.rows(), srf.weights.cols());
    for (int i = 0; i < int(srf.control_points.rows()); ++i)
    {
        for (int j = 0; j < int(srf.control_points.cols()); ++j)
        {
            out.control_points(i, j) = toDvec(srf.control_points(i, j));
            out.weights(i, j) = double(srf.weights(i, j));
        }
    }
    return out;
}

/** A parameter-axis knot crossing found while advancing one step. */
struct KnotCrossing
{
    double lambda;   // fractional position along the step: 0 at start, 1 at end
    bool in_u;       // true: u-axis knot, false: v-axis knot
    double knot;     // knot value
};

/** Relative threshold used for geometric degeneracy. */
inline double curvatureDegenerateEps()
{
    return 1e-12;
}

/** Relative threshold used for repeated curvature roots.
 * Root separation computed from B^2 - 4AC suffers cancellation, so the
 * resolvable relative separation is of the order of sqrt(machine epsilon)
 * rather than machine epsilon itself.  The empirical noise floor of an exact
 * umbilic (a unit sphere) is well below these values while clearly
 * distinguishable gaps in the same precision stay above them. */
template <typename T> inline double curvatureUmbilicEps()
{
    // The differential geometry is evaluated in double regardless of the
    // input precision.  sqrt(eps) is the relative resolution of a discriminant
    // computed as B^2 - 4AC.  The floor accounts for surfaces whose control
    // data were rounded (e.g. float control points evaluated exactly in
    // double): such a sphere is only an approximate sphere and shows a
    // relative curvature gap of order 1e-7.  Genuinely distinguishable pairs
    // used for branch selection are far above this floor.
    (void)sizeof(T);
    double floor_value = 1e-6;
    return std::max(floor_value,
                    8.0 * std::sqrt(double(std::numeric_limits<double>::epsilon())));
}

/** Numerical floor for the discriminant, relative to B^2 + |4AC|. */
inline double curvatureDiscriminantEps()
{
    return 16.0 * double(std::numeric_limits<double>::epsilon());
}

/** Internal, double precision evaluation of the differential geometry. */
struct SurfaceCurvatureEvaluation
{
    bool valid = false;
    bool umbilic = false;
    CurvatureLineStopReason reason = CurvatureLineStopReason::InvalidInput;
    double k1 = 0.0, k2 = 0.0;
    glm::dvec3 point = glm::dvec3(0.0);
    glm::dvec3 Su = glm::dvec3(0.0), Sv = glm::dvec3(0.0), normal = glm::dvec3(0.0);
    glm::dvec3 dir1 = glm::dvec3(0.0), dir2 = glm::dvec3(0.0);
    double E = 0.0, F = 0.0, G = 0.0;
    double L = 0.0, M = 0.0, N = 0.0;
};

/**
 * Compute the principal curvatures and directions from the point and the
 * first/second derivatives of the surface.  The shape operator is
 *      W = I^{-1} II = [[E F],[F G]]^{-1} [[L M],[M N]]
 * whose eigenvalues are the signed principal curvatures
 *      k = (B +- sqrt(B^2 - 4 A C)) / (2 A)
 * with A = EG - F^2, B = EN + GL - 2 FM, C = LN - M^2.
 * The roots are ordered analytically (A > 0), so k1 >= k2 always holds,
 * even when the two curvatures are close but still distinguishable.
 */
SurfaceCurvatureEvaluation evaluateSurfaceCurvature(const RationalSurface<double> &srf, double u,
                                                     double v, double scale, double umbilic_rel)
{
    SurfaceCurvatureEvaluation out;

    array2<glm::dvec3> ders = surfaceDerivatives(srf, 2, u, v);
    glm::dvec3 p = ders(0, 0);
    glm::dvec3 Su = ders(1, 0);
    glm::dvec3 Sv = ders(0, 1);
    glm::dvec3 Suu = ders(2, 0);
    glm::dvec3 Suv = ders(1, 1);
    glm::dvec3 Svv = ders(0, 2);

    out.point = p;
    out.Su = Su;
    out.Sv = Sv;

    double su_len = glm::length(Su);
    double sv_len = glm::length(Sv);
    double cross_len = glm::length(glm::cross(Su, Sv));

    // A singular patch has vanishing (or parallel) first derivatives.
    double denom = su_len * sv_len;
    double deg_rel = curvatureDegenerateEps();
    if (!(denom > 0.0) || !(cross_len > 0.0) ||
        cross_len <= deg_rel * denom || std::isnan(cross_len))
    {
        out.reason = CurvatureLineStopReason::DegenerateParametrization;
        return out;
    }
    if (!(scale > 0.0))
    {
        scale = std::max(std::max(su_len, sv_len), 1.0);
    }

    out.E = glm::dot(Su, Su);
    out.F = glm::dot(Su, Sv);
    out.G = glm::dot(Sv, Sv);
    out.normal = glm::cross(Su, Sv) / cross_len;

    out.L = glm::dot(out.normal, Suu);
    out.M = glm::dot(out.normal, Suv);
    out.N = glm::dot(out.normal, Svv);

    double A = out.E * out.G - out.F * out.F;
    if (!(A > 0.0) || A <= deg_rel * out.E * out.G)
    {
        out.reason = CurvatureLineStopReason::DegenerateParametrization;
        return out;
    }

    double B = out.E * out.N + out.G * out.L - 2.0 * out.F * out.M;
    double C = out.L * out.N - out.M * out.M;
    double disc = B * B - 4.0 * A * C;

    // Relative measure of how well conditioned the quadratic is; used to
    // distinguish "genuinely degenerate" from "round-off at a repeated root".
    double disc_scale = std::abs(B * B) + std::abs(4.0 * A * C);
    double disc_eps = curvatureDiscriminantEps();
    double root_eps = curvatureUmbilicEps<double>();

    if (disc < 0.0 && -disc > disc_eps * std::max(disc_scale, 0.0))
    {
        // A genuinely negative discriminant means the second fundamental
        // form is inconsistent with the first one at this (singular) point.
        out.reason = CurvatureLineStopReason::DegenerateParametrization;
        return out;
    }
    // A tiny negative or tiny positive discriminant means the two roots
    // coincide to within round-off: an umbilic (repeated root).
    double sqrt_disc = disc > 0.0 ? std::sqrt(disc) : 0.0;
    double root_span = sqrt_disc / std::max(std::abs(B), 1e-300);
    // A zero or tiny discriminant is round-off at a repeated root; a large
    // relative span is a genuinely distinguishable pair of roots.
    bool repeat_robust = disc <= 0.0 || root_span <= root_eps;

    out.k1 = (B + sqrt_disc) / (2.0 * A);
    out.k2 = (B - sqrt_disc) / (2.0 * A);

    // Repeated roots make both curvature line families indistinguishable.
    // Two tests are used: a relative curvature gap (scaled by the geometry)
    // and the round-off based root-span test above.
    double gap = sqrt_disc / A; // k1 - k2 (A > 0)
    double curv_scale = std::max(std::max(std::abs(out.k1), std::abs(out.k2)),
                                 scale > 0.0 ? 1.0 / scale : 1.0);
    if (repeat_robust || gap <= umbilic_rel * curv_scale)
    {
        out.umbilic = true;
        out.reason = CurvatureLineStopReason::RepeatedRoot;
        out.valid = true;
        return out;
    }

    // Unit spatial eigen directions.  Each direction is obtained from the
    // singular system (II - k I) d = 0; the row with the larger coefficient
    // norm is used so that the result is well conditioned.  The branch is
    // selected by curvature ordering only - never by UV component size.
    for (int which = 0; which < 2; ++which)
    {
        double k = which == 0 ? out.k1 : out.k2;
        double a1 = out.L - k * out.E;
        double b1 = out.M - k * out.F;
        double a2 = out.M - k * out.F;
        double b2 = out.N - k * out.G;
        double n1 = a1 * a1 + b1 * b1;
        double n2 = a2 * a2 + b2 * b2;
        if (!(n1 > 0.0) && !(n2 > 0.0))
        {
            out.umbilic = true;
            out.reason = CurvatureLineStopReason::RepeatedRoot;
            out.valid = true;
            return out;
        }
        double a, b;
        if (n1 >= n2)
        {
            a = a1;
            b = b1;
        }
        else
        {
            a = a2;
            b = b2;
        }
        // d = (b, -a) is perpendicular to (a, b).
        glm::dvec3 tangent = b * Su - a * Sv;
        double tlen = glm::length(tangent);
        if (!(tlen > 0.0))
        {
            out.valid = false;
            out.reason = CurvatureLineStopReason::DegenerateParametrization;
            return out;
        }
        tangent /= tlen;
        if (which == 0)
            out.dir1 = tangent;
        else
            out.dir2 = tangent;
    }

    out.valid = true;
    out.reason = CurvatureLineStopReason::Completed;
    return out;
}

/** Align a direction with a reference direction (sign only). */
inline glm::dvec3 alignDirection(const glm::dvec3 &dir, const glm::dvec3 &reference)
{
    double ref_len = glm::length(reference);
    if (ref_len > 0.0 && glm::dot(dir, reference) < 0.0)
    {
        return -dir;
    }
    return dir;
}

/** Return the unit spatial principal direction of the requested branch. */
inline bool branchDirection(const SurfaceCurvatureEvaluation &e,
                            PrincipalCurvatureBranch branch, glm::dvec3 &dir)
{
    if (!e.valid || e.umbilic)
    {
        return false;
    }
    dir = (int(branch) == int(PrincipalCurvatureBranch::Larger)) ? e.dir1 : e.dir2;
    return glm::length(dir) > 0.0;
}

/** Maximum of the two parameter domain bounds. */
template <typename T> double knotDomainMin(const std::vector<T> &knots, unsigned int degree)
{
    return double(knots[degree]);
}

template <typename T> double knotDomainMax(const std::vector<T> &knots, unsigned int degree,
                                           size_t num_ctrl)
{
    return double(knots[degree + num_ctrl]);
}

/** Distinct interior knots of one parameter axis. */
template <typename T> std::vector<double> interiorKnots(const std::vector<T> &knots,
                                                        unsigned int degree, size_t num_ctrl)
{
    std::vector<double> result;
    double lo = knotDomainMin(knots, degree);
    double hi = knotDomainMax(knots, degree, num_ctrl);
    for (size_t i = 0; i < knots.size(); ++i)
    {
        double k = double(knots[i]);
        if (k > lo && k < hi)
        {
            if (result.empty() || k > result.back())
                result.push_back(k);
        }
    }
    return result;
}

/** Control point bounding box diagonal (valid scale for rational surfaces
 * with positive weights). */
template <typename T> double controlPointScale(const array2<glm::vec<3, T>> &cps)
{
    if (cps.rows() == 0 || cps.cols() == 0)
        return 1.0;
    glm::dvec3 mn = toDvec(cps(0, 0));
    glm::dvec3 mx = toDvec(cps(0, 0));
    for (int i = 0; i < int(cps.rows()); ++i)
    {
        for (int j = 0; j < int(cps.cols()); ++j)
        {
            glm::dvec3 p = toDvec(cps(i, j));
            mn = glm::dvec3(std::min(mn.x, p.x), std::min(mn.y, p.y), std::min(mn.z, p.z));
            mx = glm::dvec3(std::max(mx.x, p.x), std::max(mx.y, p.y), std::max(mx.z, p.z));
        }
    }
    double d = glm::length(mx - mn);
    return d > 0.0 ? d : 1.0;
}

/** Parameter-space velocity of the curvature line for the requested branch,
 * scaled to unit spatial speed (so integrating it with a step h advances an
 * arc length h on the surface). */
inline bool curvatureLineParamVelocity(const SurfaceCurvatureEvaluation &e,
                                       PrincipalCurvatureBranch branch,
                                       const glm::dvec3 &reference, glm::dvec2 &velocity)
{
    if (!e.valid || e.umbilic)
        return false;

    glm::dvec3 tangent;
    if (!branchDirection(e, branch, tangent))
        return false;
    tangent = alignDirection(tangent, reference);

    // Recover the parameter direction d = (du, dv) for this eigenvector.
    // II - k I has rank one; use the better conditioned row exactly as when
    // the direction was computed.
    double k = (int(branch) == int(PrincipalCurvatureBranch::Larger)) ? e.k1 : e.k2;
    double a1 = e.L - k * e.E;
    double b1 = e.M - k * e.F;
    double a2 = e.M - k * e.F;
    double b2 = e.N - k * e.G;
    double n1 = a1 * a1 + b1 * b1;
    double n2 = a2 * a2 + b2 * b2;
    double a, b;
    if (n1 >= n2)
    {
        a = a1;
        b = b1;
    }
    else
    {
        a = a2;
        b = b2;
    }
    if (!(n1 > 0.0) && !(n2 > 0.0))
        return false;

    glm::dvec2 d(b, -a);
    double dlen = glm::length(d);
    if (!(dlen > 0.0))
        return false;

    // Sign chosen by the (already aligned) spatial tangent.
    glm::dvec3 candidate = d.x * e.Su + d.y * e.Sv;
    if (glm::dot(candidate, tangent) < 0.0)
    {
        d = -d;
        candidate = -candidate;
    }
    double speed = glm::length(candidate);
    if (!(speed > 0.0))
        return false;

    velocity = d / speed;
    return true;
}

/** Spatial point exactly from the original surface (same rational patch). */
template <typename T>
glm::dvec3 exactSurfacePoint(const RationalSurface<T> &srf, double u, double v)
{
    return toDvec(surfacePoint(srf, T(u), T(v)));
}

/** Add a sample if it differs from the previous one. */
template <typename T>
void pushSample(std::vector<CurvatureLineSample<T>> &samples, double u, double v, double arc_length,
                const glm::dvec3 &point, double k1, double k2)
{
    if (!samples.empty())
    {
        CurvatureLineSample<T> &last = samples.back();
        if (double(last.u) == u && double(last.v) == v)
            return;
    }
    CurvatureLineSample<T> s;
    s.u = T(u);
    s.v = T(v);
    s.arc_length = T(arc_length);
    s.point = fromDvec<T>(point);
    s.k1 = T(k1);
    s.k2 = T(k2);
    samples.push_back(s);
}

/** Fill a sample's curvature data, falling back to the previous sample if the
 * evaluation is not possible at an event point (e.g. exactly on the boundary,
 * where a curvature line can still be reported). */
template <typename T>
void pushEventSample(std::vector<CurvatureLineSample<T>> &samples,
                     const RationalSurface<double> &srf_double, const RationalSurface<T> &srf,
                     double u, double v, double arc_length,
                     const SurfaceCurvatureEvaluation *fallback)
{
    double scale = controlPointScale(srf_double.control_points);
    SurfaceCurvatureEvaluation local = evaluateSurfaceCurvature(
        srf_double, u, v, scale, curvatureUmbilicEps<double>());
    glm::dvec3 point = exactSurfacePoint(srf, u, v);
    double k1 = 0.0, k2 = 0.0;
    bool have = false;
    if (local.valid)
    {
        k1 = local.k1;
        k2 = local.k2;
        have = true;
    }
    else if (fallback && fallback->valid)
    {
        k1 = fallback->k1;
        k2 = fallback->k2;
        have = true;
    }
    if (!have && !samples.empty())
    {
        k1 = double(samples.back().k1);
        k2 = double(samples.back().k2);
    }
    pushSample(samples, u, v, arc_length, point, k1, k2);
}

/**
 * One RK4 step of the curvature line in parameter space.
 * The step is h spatial arc length.  If any stage evaluation fails the
 * failing point is reported through fail_u/fail_v/fail_reason instead of
 * taking the step.
 */
struct StepOutcome
{
    bool ok = false;
    bool failed = false;
    CurvatureLineStopReason reason = CurvatureLineStopReason::Completed;
    double u = 0.0, v = 0.0;      // new point (ok) or failing point (failed)
    double fail_u = 0.0, fail_v = 0.0;
};

StepOutcome rk4CurvatureLineStep(const RationalSurface<double> &srf, double scale,
                                 double umbilic_rel, double u, double v, double h,
                                 PrincipalCurvatureBranch branch, const glm::dvec3 &reference)
{
    StepOutcome out;
    auto field = [&](double qu, double qv, glm::dvec2 &vel, SurfaceCurvatureEvaluation &e) -> bool {
        e = evaluateSurfaceCurvature(srf, qu, qv, scale, umbilic_rel);
        if (!e.valid)
            return false;
        if (e.umbilic)
            return false;
        return curvatureLineParamVelocity(e, branch, reference, vel);
    };

    SurfaceCurvatureEvaluation e0;
    glm::dvec2 k1;
    if (!field(u, v, k1, e0))
    {
        out.failed = true;
        out.reason = e0.valid ? CurvatureLineStopReason::RepeatedRoot : e0.reason;
        out.fail_u = u;
        out.fail_v = v;
        return out;
    }

    SurfaceCurvatureEvaluation e1, e2, e3;
    glm::dvec2 k2v, k3v, k4v;
    if (!field(u + 0.5 * h * k1.x, v + 0.5 * h * k1.y, k2v, e1))
    {
        out.failed = true;
        out.reason = e1.valid ? CurvatureLineStopReason::RepeatedRoot : e1.reason;
        out.fail_u = u + 0.5 * h * k1.x;
        out.fail_v = v + 0.5 * h * k1.y;
        return out;
    }
    if (!field(u + 0.5 * h * k2v.x, v + 0.5 * h * k2v.y, k3v, e2))
    {
        out.failed = true;
        out.reason = e2.valid ? CurvatureLineStopReason::RepeatedRoot : e2.reason;
        out.fail_u = u + 0.5 * h * k2v.x;
        out.fail_v = v + 0.5 * h * k2v.y;
        return out;
    }
    if (!field(u + h * k3v.x, v + h * k3v.y, k4v, e3))
    {
        out.failed = true;
        out.reason = e3.valid ? CurvatureLineStopReason::RepeatedRoot : e3.reason;
        out.fail_u = u + h * k3v.x;
        out.fail_v = v + h * k3v.y;
        return out;
    }

    out.ok = true;
    out.u = u + (h / 6.0) * (k1.x + 2.0 * k2v.x + 2.0 * k3v.x + k4v.x);
    out.v = v + (h / 6.0) * (k1.y + 2.0 * k2v.y + 2.0 * k3v.y + k4v.y);
    // The caller is responsible for handling points that leave the clamped
    // parameter domain (they are reported as DomainBoundary).
    return out;
}

/**
 * Integrate the curvature line over a fixed spatial arc length `h`, with
 * internal bisection for local accuracy.  The arc length budget is never
 * reduced: subdivision only splits the interval into smaller parameter steps
 * whose spatial lengths still sum to h.  `used_h` therefore always equals the
 * requested h (up to ODE truncation error < tolerance), which guarantees that
 * consecutive samples are spaced by the requested spatial distance.
 */
struct ArcStepOutcome
{
    bool ok = false;
    bool failed = false;
    CurvatureLineStopReason reason = CurvatureLineStopReason::Completed;
    double u = 0.0, v = 0.0;
    double used_h = 0.0;
    double fail_u = 0.0, fail_v = 0.0;
    int refinements = 0;
};

inline ArcStepOutcome integrateArcStep(const RationalSurface<double> &srf, double scale,
                                       double umbilic_rel, double u, double v, double h,
                                       double tolerance, PrincipalCurvatureBranch branch,
                                       const glm::dvec3 &reference, double min_h)
{
    ArcStepOutcome out;
    if (!(h > 0.0))
    {
        out.ok = true;
        out.u = u;
        out.v = v;
        out.used_h = 0.0;
        return out;
    }

    double remaining = h;
    double cu = u, cv = v;
    double attempt = h;
    int guard = 0;
    while (remaining > 0.0 && guard++ < 100000)
    {
        double L = std::min(attempt, remaining);
        if (!(L > 0.0))
            break;

        // Refine this sub-interval until the step-doubling error is within the
        // share of the tolerance allotted to its arc length.
        for (int attempt_count = 0;; ++attempt_count)
        {
            StepOutcome full =
                rk4CurvatureLineStep(srf, scale, umbilic_rel, cu, cv, L, branch, reference);
            if (full.failed)
            {
                if (L > min_h && attempt_count < 80)
                {
                    L *= 0.5;
                    ++out.refinements;
                    continue;
                }
                out.failed = true;
                out.reason = full.reason;
                out.fail_u = full.fail_u;
                out.fail_v = full.fail_v;
                out.used_h = 0.0;
                return out;
            }
            StepOutcome first = rk4CurvatureLineStep(srf, scale, umbilic_rel, cu, cv, 0.5 * L,
                                                     branch, reference);
            if (first.failed)
            {
                if (L > min_h && attempt_count < 80)
                {
                    L *= 0.5;
                    ++out.refinements;
                    continue;
                }
                out.failed = true;
                out.reason = first.reason;
                out.fail_u = first.fail_u;
                out.fail_v = first.fail_v;
                out.used_h = 0.0;
                return out;
            }
            StepOutcome second = rk4CurvatureLineStep(srf, scale, umbilic_rel, first.u,
                                                      first.v, 0.5 * L, branch, reference);
            if (second.failed)
            {
                if (L > min_h && attempt_count < 80)
                {
                    L *= 0.5;
                    ++out.refinements;
                    continue;
                }
                out.failed = true;
                out.reason = second.reason;
                out.fail_u = second.fail_u;
                out.fail_v = second.fail_v;
                out.used_h = 0.0;
                return out;
            }

            glm::dvec3 full_pt = exactSurfacePoint(srf, full.u, full.v);
            glm::dvec3 half_pt = exactSurfacePoint(srf, second.u, second.v);
            double error = glm::length(full_pt - half_pt);
            // The share of the spatial tolerance for this sub-interval.
            double allowed = tolerance * (L / h);
            if (error <= allowed || L <= min_h || attempt_count >= 80)
            {
                cu = second.u;
                cv = second.v;
                break;
            }
            L *= 0.5;
            ++out.refinements;
        }
        remaining -= L;
        if (remaining <= 1e-15 * std::max(h, 1.0))
            break;
        // Try a longer sub-interval next; this keeps the number of sub-steps
        // low on gently curved pieces.
        attempt = std::min(remaining, 2.0 * L);
    }

    out.ok = true;
    out.u = cu;
    out.v = cv;
    out.used_h = h;
    return out;
}

/**
 * Decide whether the surface is smooth enough to cross an interior knot.
 *
 * The point, first and second derivative data are evaluated just before and
 * just after the knot at two different probe offsets.  Genuine jumps persist
 * when the offset shrinks, while smooth (continuous) variation shrinks with
 * the offset.  This distinguishes a jump from a large-but-continuous second
 * derivative without relying on the parameter scaling.
 */
enum class KnotContinuity
{
    Continuous,   // the principal data agree on both sides
    Discontinuous,// the point, tangent plane or curvature jump
    Umbilic       // one side (or the knot itself) is an umbilic point
};

// Jump of a scalar, normalised so that a smooth quantity (varying linearly
// with the probe offset) is clearly smaller than a genuine jump.
inline bool jumpIsSmooth(double jump_coarse, double jump_fine, double abs_tolerance,
                         double rel_tolerance)
{
    if (!(jump_fine > abs_tolerance))
        return true;
    // Smooth variation halves (or better) when the probe offset shrinks 4x.
    double shrink = jump_fine / std::max(jump_coarse, 1e-300);
    return shrink <= 0.5 + rel_tolerance;
}

inline KnotContinuity curvatureContinuousAcrossKnot(const RationalSurface<double> &srf, double u,
                                                    double v, bool crossing_u,
                                                    double knot_value, double tolerance,
                                                    double scale, double umbilic_rel,
                                                    PrincipalCurvatureBranch branch,
                                                    glm::dvec3 &incoming_dir,
                                                    SurfaceCurvatureEvaluation &incoming_eval)
{
    double span_u = knotDomainMax(srf.knots_u, srf.degree_u, srf.control_points.rows()) -
                    knotDomainMin(srf.knots_u, srf.degree_u);
    double span_v = knotDomainMax(srf.knots_v, srf.degree_v, srf.control_points.cols()) -
                    knotDomainMin(srf.knots_v, srf.degree_v);
    double base = crossing_u ? span_u : span_v;
    if (!(base > 0.0))
        base = 1.0;

    double lo_u = knotDomainMin(srf.knots_u, srf.degree_u),
           hi_u = knotDomainMax(srf.knots_u, srf.degree_u, srf.control_points.rows());
    double lo_v = knotDomainMin(srf.knots_v, srf.degree_v),
           hi_v = knotDomainMax(srf.knots_v, srf.degree_v, srf.control_points.cols());
    // Probe scales: a coarse and a fine offset (factor 4 apart).
    double coarse = 1e-6 * base;
    double fine = 0.25 * coarse;
    if (u - coarse <= lo_u || u + coarse >= hi_u || v - coarse <= lo_v || v + coarse >= hi_v)
        return KnotContinuity::Continuous; // boundary; handled by the boundary event

    auto evalSide = [&](double offset) {
        double ul = crossing_u ? knot_value - offset : u;
        double vl = crossing_u ? v : knot_value - offset;
        double ur = crossing_u ? knot_value + offset : u;
        double vr = crossing_u ? v : knot_value + offset;
        return std::make_pair(evaluateSurfaceCurvature(srf, ul, vl, scale, umbilic_rel),
                              evaluateSurfaceCurvature(srf, ur, vr, scale, umbilic_rel));
    };
    auto coarse_pair = evalSide(coarse);
    auto fine_pair = evalSide(fine);
    const SurfaceCurvatureEvaluation &left_c = coarse_pair.first;
    const SurfaceCurvatureEvaluation &right_c = coarse_pair.second;
    const SurfaceCurvatureEvaluation &left_f = fine_pair.first;
    const SurfaceCurvatureEvaluation &right_f = fine_pair.second;
    if (!left_c.valid || !right_c.valid || !left_f.valid || !right_f.valid)
        return KnotContinuity::Discontinuous;

    // Any umbilic side (or the knot itself, since it must be single valued)
    // makes the branch ambiguous.  Skip this test when the curvatures are
    // (numerically) indistinguishable because the surface is planar there - the
    // branch is then simply undefined but the trace may still continue on a
    // straight line if the geometry allows it.  For a curved surface the
    // umbilic test is the correct repeated-root stop.
    SurfaceCurvatureEvaluation at_knot =
        evaluateSurfaceCurvature(srf, crossing_u ? knot_value : u,
                                 crossing_u ? v : knot_value, scale, umbilic_rel);
    bool planar = std::abs(left_c.k1) + std::abs(left_c.k2) <= 1e-9 / std::min(scale, 1e-300);
    if (!planar &&
        (left_c.umbilic || right_c.umbilic || left_f.umbilic || right_f.umbilic ||
         (at_knot.valid && at_knot.umbilic)))
        return KnotContinuity::Umbilic;

    // Point continuity: a genuine gap persists at both probe scales.
    double point_coarse = glm::length(left_c.point - right_c.point);
    double point_fine = glm::length(left_f.point - right_f.point);
    if (!jumpIsSmooth(point_coarse, point_fine, tolerance, 0.25))
        return KnotContinuity::Discontinuous;

    // First derivatives: the one-sided tangent vectors must agree (direction
    // and magnitude), not merely the normal.
    double su_coarse = glm::length(left_c.Su - right_c.Su);
    double su_fine = glm::length(left_f.Su - right_f.Su);
    double sv_coarse = glm::length(left_c.Sv - right_c.Sv);
    double sv_fine = glm::length(left_f.Sv - right_f.Sv);
    if (!jumpIsSmooth(su_coarse, su_fine, tolerance, 0.25) ||
        !jumpIsSmooth(sv_coarse, sv_fine, tolerance, 0.25))
        return KnotContinuity::Discontinuous;

    // Normal (tangent plane) continuity.
    double normal_coarse = glm::length(left_c.normal - right_c.normal);
    double normal_fine = glm::length(left_f.normal - right_f.normal);
    if (!jumpIsSmooth(normal_coarse, normal_fine, 1e-9, 0.25))
        return KnotContinuity::Discontinuous;

    // Principal direction continuity for the traced branch.
    glm::dvec3 left_dir_c = (int(branch) == int(PrincipalCurvatureBranch::Larger))
                                ? left_c.dir1
                                : left_c.dir2;
    glm::dvec3 right_dir_c = (int(branch) == int(PrincipalCurvatureBranch::Larger))
                                 ? right_c.dir1
                                 : right_c.dir2;
    glm::dvec3 left_dir_f = (int(branch) == int(PrincipalCurvatureBranch::Larger))
                                ? left_f.dir1
                                : left_f.dir2;
    glm::dvec3 right_dir_f = (int(branch) == int(PrincipalCurvatureBranch::Larger))
                                 ? right_f.dir1
                                 : right_f.dir2;
    left_dir_c = alignDirection(left_dir_c, incoming_dir);
    right_dir_c = alignDirection(right_dir_c, incoming_dir);
    left_dir_f = alignDirection(left_dir_f, incoming_dir);
    right_dir_f = alignDirection(right_dir_f, incoming_dir);
    double dir_coarse = glm::length(left_dir_c - right_dir_c);
    double dir_fine = glm::length(left_dir_f - right_dir_f);
    if (!jumpIsSmooth(dir_coarse, dir_fine, 1e-9, 0.25))
        return KnotContinuity::Discontinuous;

    // Second derivative: curvature continuity.
    double curv_coarse = std::abs(left_c.k1 - right_c.k1) + std::abs(left_c.k2 - right_c.k2);
    double curv_fine = std::abs(left_f.k1 - right_f.k1) + std::abs(left_f.k2 - right_f.k2);
    double curv_scale = std::max(std::max(std::abs(left_c.k1), std::abs(left_c.k2)), 1.0 / scale);
    if (!jumpIsSmooth(curv_coarse, curv_fine, umbilic_rel * curv_scale, 0.25))
        return KnotContinuity::Discontinuous;

    incoming_eval = left_f;
    incoming_dir = left_dir_f;
    return KnotContinuity::Continuous;
}

} // namespace internal

/////////////////////////////////////////////////////////////////////

/**
 * Evaluate the signed principal curvatures and principal directions at one
 * parameter value of a rational surface.  The directions are computed from
 * the point and the first and second derivatives (not from any mesh).
 */
template <typename T>
PrincipalCurvatureData<T> surfacePrincipalCurvatures(const RationalSurface<T> &srf, double u,
                                                     double v)
{
    RationalSurface<double> srf_double = internal::toDoubleSurface(srf);
    double scale = internal::controlPointScale(srf_double.control_points);
    internal::SurfaceCurvatureEvaluation e = internal::evaluateSurfaceCurvature(
        srf_double, u, v, scale, internal::curvatureUmbilicEps<double>());

    PrincipalCurvatureData<T> out;
    out.valid = e.valid;
    out.umbilic = e.umbilic;
    out.reason = e.reason;
    out.k1 = T(e.k1);
    out.k2 = T(e.k2);
    if (e.valid)
    {
        out.point = internal::fromDvec<T>(e.point);
        out.normal = internal::fromDvec<T>(e.normal);
    }
    if (e.valid && !e.umbilic)
    {
        out.direction1 = internal::fromDvec<T>(e.dir1);
        out.direction2 = internal::fromDvec<T>(e.dir2);
    }
    return out;
}

/** Non-rational overload (weights are all one). */
template <typename T>
PrincipalCurvatureData<T> surfacePrincipalCurvatures(const Surface<T> &srf, double u, double v)
{
    RationalSurface<T> rational(srf, array2<T>(srf.control_points.rows(),
                                               srf.control_points.cols(), T(1)));
    return surfacePrincipalCurvatures(std::move(rational), u, v);
}

/**
 * Trace a principal curvature line starting at (u, v).
 *
 * @param[in] srf Rational NURBS surface.
 * @param[in] u,v Starting parameter values (must lie in the clamped domain).
 * @param[in] branch Larger (k1) or Smaller (k2) signed curvature branch.
 * @param[in] direction_hint Spatial direction hint.  It is only used to
 *            choose the sign of the initial tangent; the sign of an
 *            eigenvector is tracked by continuity afterwards, so the traced
 *            curve never reverses because an eigenvector changed sign.
 * @param[in] length Requested spatial arc length to trace.
 * @param[in] options Step length (spatial), spatial tolerance, umbilic
 *            tolerance and step limit.
 * @return Samples (parameter point, surface point and both principal
 *         curvatures), the stop reason and the traced length.
 */
template <typename T, typename HintT>
CurvatureLineTraceResult<T>
surfaceTracePrincipalCurvatureLine(const RationalSurface<T> &srf, double u, double v,
                                   PrincipalCurvatureBranch branch,
                                   const glm::vec<3, HintT> &direction_hint, double length,
                                   const CurvatureLineTraceOptions<T> &options =
                                       CurvatureLineTraceOptions<T>())
{
    CurvatureLineTraceResult<T> result;
    result.reason = CurvatureLineStopReason::InvalidInput;

    double du0 = u, dv0 = v;
    RationalSurface<double> srf_double = internal::toDoubleSurface(srf);
    double scale = internal::controlPointScale(srf_double.control_points);
    double lo_u = internal::knotDomainMin(srf.knots_u, srf.degree_u);
    double hi_u = internal::knotDomainMax(srf.knots_u, srf.degree_u, srf.control_points.rows());
    double lo_v = internal::knotDomainMin(srf.knots_v, srf.degree_v);
    double hi_v = internal::knotDomainMax(srf.knots_v, srf.degree_v, srf.control_points.cols());

    if (!(lo_u <= du0 && du0 <= hi_u && lo_v <= dv0 && dv0 <= hi_v) ||
        !(length >= 0.0) || !std::isfinite(du0) || !std::isfinite(dv0))
    {
        result.reason = CurvatureLineStopReason::InvalidInput;
        return result;
    }

    // Resolve automatic options.
    double umbilic_rel = double(options.umbilic_tolerance);
    if (!(umbilic_rel > 0.0))
        umbilic_rel = internal::curvatureUmbilicEps<double>();
    double step_length = double(options.step_length);
    if (!(step_length > 0.0))
        step_length = scale / 64.0;
    if (!(step_length > 0.0))
        step_length = 1.0;
    double tolerance = double(options.tolerance);
    if (!(tolerance > 0.0))
        tolerance = scale * (sizeof(T) <= 4 ? 1e-5 : 1e-8);
    int max_steps = options.max_steps > 0 ? options.max_steps : 200000;

    internal::SurfaceCurvatureEvaluation start_eval =
        internal::evaluateSurfaceCurvature(srf_double, du0, dv0, scale, umbilic_rel);
    glm::dvec3 hint = internal::toDvec(glm::vec<3, T>(direction_hint));
    double hint_len = glm::length(hint);

    // Record the start point even if the trace cannot advance.
    internal::pushSample(result.samples, du0, dv0, 0.0,
                         internal::exactSurfacePoint(srf, du0, dv0),
                         start_eval.valid ? start_eval.k1 : 0.0,
                         start_eval.valid ? start_eval.k2 : 0.0);
    if (!start_eval.valid)
    {
        result.reason = start_eval.reason;
        return result;
    }
    if (start_eval.umbilic)
    {
        result.reason = CurvatureLineStopReason::RepeatedRoot;
        return result;
    }

    glm::dvec3 tangent;
    if (!internal::branchDirection(start_eval, branch, tangent))
    {
        result.reason = CurvatureLineStopReason::RepeatedRoot;
        return result;
    }
    if (hint_len > 0.0)
        tangent = internal::alignDirection(tangent, hint);

    double cur_u = du0, cur_v = dv0;
    double traced = 0.0;
    int steps = 0;
    std::vector<double> ku = internal::interiorKnots(srf.knots_u, srf.degree_u,
                                                     srf.control_points.rows());
    std::vector<double> kv = internal::interiorKnots(srf.knots_v, srf.degree_v,
                                                     srf.control_points.cols());

    if (length == 0.0)
    {
        result.reason = CurvatureLineStopReason::Completed;
        result.length = T(0);
        return result;
    }

    result.reason = CurvatureLineStopReason::MaxSteps;
    double min_h = std::max(step_length * 1e-9, scale * 1e-14);
    while (traced < length && steps < max_steps)
    {
        double h = std::min(step_length, length - traced);
        if (!(h > 0.0))
            break;

        internal::ArcStepOutcome step = internal::integrateArcStep(
            srf_double, scale, umbilic_rel, cur_u, cur_v, h, tolerance, branch, tangent,
            min_h);

        result.rejected_steps += step.refinements;
        if (step.failed)
        {
            double fu = std::min(std::max(step.fail_u, lo_u), hi_u);
            double fv = std::min(std::max(step.fail_v, lo_v), hi_v);
            internal::pushEventSample(result.samples, srf_double, srf, fu, fv, traced,
                                       &start_eval);
            result.reason = step.reason;
            result.length = T(traced);
            result.steps = steps;
            return result;
        }
        if (!step.ok)
        {
            result.reason = CurvatureLineStopReason::MaxSteps;
            result.length = T(traced);
            result.steps = steps;
            return result;
        }

        double next_u = step.u, next_v = step.v;

        // Boundary event: stop before leaving the clamped domain.  The
        // largest arc length that still lands inside the domain is found by
        // bisecting the step, so the reported arc length is accurate even for
        // strongly curved paths (no linear parameter interpolation).
        if (next_u < lo_u || next_u > hi_u || next_v < lo_v || next_v > hi_v)
        {
            double inside_h = 0.0;
            double outside_h = h;
            double inside_u = cur_u, inside_v = cur_v;
            for (int i = 0; i < 64; ++i)
            {
                double mid_h = 0.5 * (inside_h + outside_h);
                if (!(mid_h > 0.0))
                    break;
                internal::ArcStepOutcome probe = internal::integrateArcStep(
                    srf_double, scale, umbilic_rel, cur_u, cur_v, mid_h, tolerance, branch,
                    tangent, min_h);
                if (!probe.ok)
                    break;
                const bool inside = probe.u >= lo_u && probe.u <= hi_u && probe.v >= lo_v &&
                                    probe.v <= hi_v;
                if (inside)
                {
                    inside_h = mid_h;
                    inside_u = probe.u;
                    inside_v = probe.v;
                }
                else
                {
                    outside_h = mid_h;
                }
            }
            double bu = std::min(std::max(inside_u, lo_u), hi_u);
            double bv = std::min(std::max(inside_v, lo_v), hi_v);
            internal::pushEventSample(result.samples, srf_double, srf, bu, bv,
                                       traced + inside_h, &start_eval);
            result.reason = CurvatureLineStopReason::DomainBoundary;
            result.length = T(traced + inside_h);
            result.steps = steps + 1;
            return result;
        }

        // Interior knot events: the segment may cross knots in u and/or v.
        // Detect the earliest discontinuous crossing, if any.  Knots that lie
        // within the rounding error of the segment endpoints are skipped
        // (the next accepted step begins on the knot line).
        std::vector<internal::KnotCrossing> crossings;
        auto collectCrossings = [&](const std::vector<double> &knots, double from, double to,
                                    bool in_u) {
            double denominator = to - from;
            if (denominator == 0.0)
                return;
            double param_scale = std::max(std::abs(from), std::abs(to));
            double param_eps = 1e-12 * std::max(param_scale, 1.0);
            for (size_t i = 0; i < knots.size(); ++i)
            {
                double lambda = (knots[i] - from) / denominator;
                if (!(lambda > 0.0 && lambda < 1.0))
                    continue;
                double cu = from + lambda * denominator;
                if (std::abs(cu - knots[i]) > param_eps)
                    continue;
                // Skip knots in the rounding neighbourhood of the segment start.
                if (std::abs(knots[i] - from) <= param_eps)
                    continue;
                crossings.push_back({lambda, in_u, knots[i]});
            }
        };
        collectCrossings(ku, cur_u, next_u, true);
        collectCrossings(kv, cur_v, next_v, false);
        std::sort(crossings.begin(), crossings.end(),
                  [](const internal::KnotCrossing &a, const internal::KnotCrossing &b) {
                      return a.lambda < b.lambda;
                  });

        glm::dvec3 incoming_dir = tangent;
        for (size_t ci = 0; ci < crossings.size(); ++ci)
        {
            const internal::KnotCrossing &c = crossings[ci];
            double cu = cur_u + c.lambda * (next_u - cur_u);
            double cv = cur_v + c.lambda * (next_v - cur_v);
            internal::SurfaceCurvatureEvaluation incoming_eval;
            internal::KnotContinuity continuity = internal::curvatureContinuousAcrossKnot(
                srf_double, cu, cv, c.in_u, c.knot, tolerance, scale, umbilic_rel, branch,
                incoming_dir, incoming_eval);
            if (continuity != internal::KnotContinuity::Continuous)
            {
                double stop_u = std::min(std::max(cu, lo_u), hi_u);
                double stop_v = std::min(std::max(cv, lo_v), hi_v);
                internal::pushEventSample(result.samples, srf_double, srf, stop_u, stop_v,
                                           traced + step.used_h * c.lambda, &incoming_eval);
                result.reason = continuity == internal::KnotContinuity::Umbilic
                                    ? CurvatureLineStopReason::RepeatedRoot
                                    : CurvatureLineStopReason::DerivativeDiscontinuity;
                result.length = T(traced + step.used_h * c.lambda);
                result.steps = steps + 1;
                return result;
            }
        }

        // Accept the point.  If it lands numerically on an interior knot
        // line, nudge it a tiny amount in the direction of travel so that the
        // following step genuinely leaves the knot instead of being reported
        // as another crossing.
        double prev_u = cur_u, prev_v = cur_v;
        cur_u = next_u;
        cur_v = next_v;
        auto nudge = [](double value, double previous) {
            if (!(value > previous))
            {
                // travelling backwards (or standing still)
                double candidate = std::nextafter(value, -std::numeric_limits<double>::infinity());
                return candidate;
            }
            return std::nextafter(value, std::numeric_limits<double>::infinity());
        };
        for (size_t i = 0; i < ku.size(); ++i)
            if (std::abs(next_u - ku[i]) < 1e-14 * std::max(1.0, std::abs(ku[i])))
                cur_u = nudge(next_u, prev_u);
        for (size_t i = 0; i < kv.size(); ++i)
            if (std::abs(next_v - kv[i]) < 1e-14 * std::max(1.0, std::abs(kv[i])))
                cur_v = nudge(next_v, prev_v);
        traced += step.used_h;
        ++steps;

        internal::SurfaceCurvatureEvaluation eval =
            internal::evaluateSurfaceCurvature(srf_double, cur_u, cur_v, scale, umbilic_rel);
        if (!eval.valid || eval.umbilic)
        {
            internal::pushEventSample(result.samples, srf_double, srf, cur_u, cur_v, traced,
                                       &start_eval);
            result.reason =
                eval.valid ? CurvatureLineStopReason::RepeatedRoot : eval.reason;
            result.length = T(traced);
            result.steps = steps;
            return result;
        }

        glm::dvec3 new_dir;
        if (!internal::branchDirection(eval, branch, new_dir))
        {
            internal::pushEventSample(result.samples, srf_double, srf, cur_u, cur_v, traced, &eval);
            result.reason = CurvatureLineStopReason::RepeatedRoot;
            result.length = T(traced);
            result.steps = steps;
            return result;
        }
        tangent = internal::alignDirection(new_dir, tangent);

        internal::pushSample(result.samples, cur_u, cur_v, traced,
                             internal::exactSurfacePoint(srf, cur_u, cur_v), eval.k1, eval.k2);

        if (traced >= length)
        {
            result.reason = CurvatureLineStopReason::Completed;
            result.length = T(traced);
            result.steps = steps;
            return result;
        }
    }

    result.length = T(traced);
    result.steps = steps;
    if (traced >= length)
        result.reason = CurvatureLineStopReason::Completed;
    else
        result.reason = CurvatureLineStopReason::MaxSteps;
    return result;
}

/** Non-rational overload. */
template <typename T, typename HintT>
CurvatureLineTraceResult<T>
surfaceTracePrincipalCurvatureLine(const Surface<T> &srf, double u, double v,
                                   PrincipalCurvatureBranch branch,
                                   const glm::vec<3, HintT> &direction_hint, double length,
                                   const CurvatureLineTraceOptions<T> &options =
                                       CurvatureLineTraceOptions<T>())
{
    // A non-rational surface is the rational surface with unit weights.
    RationalSurface<T> rational(srf, array2<T>(srf.control_points.rows(),
                                               srf.control_points.cols(), T(1)));
    return surfaceTracePrincipalCurvatureLine(std::move(rational), u, v, branch,
                                              direction_hint, length, options);
}

/**
 * Convenience overload with an explicit spatial step length and tolerance.
 */
template <typename T, typename HintT>
CurvatureLineTraceResult<T>
surfaceTracePrincipalCurvatureLine(const RationalSurface<T> &srf, double u, double v,
                                   PrincipalCurvatureBranch branch,
                                   const glm::vec<3, HintT> &direction_hint, double length,
                                   double step_length, double tolerance)
{
    CurvatureLineTraceOptions<T> options;
    options.step_length = step_length;
    options.tolerance = tolerance;
    return surfaceTracePrincipalCurvatureLine(srf, u, v, branch, direction_hint, length, options);
}

template <typename T, typename HintT>
CurvatureLineTraceResult<T>
surfaceTracePrincipalCurvatureLine(const Surface<T> &srf, double u, double v,
                                   PrincipalCurvatureBranch branch,
                                   const glm::vec<3, HintT> &direction_hint, double length,
                                   double step_length, double tolerance)
{
    CurvatureLineTraceOptions<T> options;
    options.step_length = T(step_length);
    options.tolerance = T(tolerance);
    RationalSurface<T> rational(srf, array2<T>(srf.control_points.rows(),
                                               srf.control_points.cols(), T(1)));
    return surfaceTracePrincipalCurvatureLine(std::move(rational), u, v, branch,
                                              direction_hint, length, options);
}

/** Alias matching the "curvature line" naming used by some callers. */
template <typename T, typename HintT>
CurvatureLineTraceResult<T>
surfaceTraceCurvatureLine(const RationalSurface<T> &srf, double u, double v,
                          PrincipalCurvatureBranch branch,
                          const glm::vec<3, HintT> &direction_hint, double length,
                          const CurvatureLineTraceOptions<T> &options =
                              CurvatureLineTraceOptions<T>())
{
    return surfaceTracePrincipalCurvatureLine(srf, u, v, branch, direction_hint, length,
                                              options);
}

template <typename T, typename HintT>
CurvatureLineTraceResult<T>
surfaceTraceCurvatureLine(const Surface<T> &srf, double u, double v,
                          PrincipalCurvatureBranch branch,
                          const glm::vec<3, HintT> &direction_hint, double length,
                          const CurvatureLineTraceOptions<T> &options =
                              CurvatureLineTraceOptions<T>())
{
    RationalSurface<T> rational(srf, array2<T>(srf.control_points.rows(),
                                               srf.control_points.cols(), T(1)));
    return surfaceTracePrincipalCurvatureLine(std::move(rational), u, v, branch,
                                              direction_hint, length, options);
}

} // namespace tinynurbs

#endif // TINYNURBS_CURVATURE_H

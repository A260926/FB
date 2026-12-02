
#include "morph-edge-coloring.h"

#include <algorithm>
#include <cmath>

#include "arithmetics.hpp"
#include "edge-coloring.h"
#include "equation-solver.h"

namespace msdfgen {

namespace {

const double MORPH_PI = 3.14159265358979323846264338327950288;

inline bool finitePoint(const Point2 &p) {
    return std::isfinite(p.x) && std::isfinite(p.y);
}

inline int controlPointCountForType(int type) {
    if (type == LinearSegment::EDGE_TYPE)
        return 2;
    if (type == QuadraticSegment::EDGE_TYPE)
        return 3;
    if (type == CubicSegment::EDGE_TYPE)
        return 4;
    return 0;
}

/// Endpoint-adjacent control-point difference at the start of an edge.
inline Vector2 startTangentDifference(const EdgeSegment &edge) {
    const Point2 *p = edge.controlPoints();
    return p[1]-p[0];
}

/// Endpoint-adjacent control-point difference at the end of an edge.
inline Vector2 endTangentDifference(const EdgeSegment &edge) {
    const Point2 *p = edge.controlPoints();
    int count = controlPointCountForType(edge.type());
    return p[count-1]-p[count-2];
}

/// v(u) = (1-u)*a + u*b for u in [0, 1].
inline Vector2 affineVector(const Vector2 &a, const Vector2 &b, double u) {
    return a+(b-a)*u;
}

/**
 * Checks whether the affine vector segment between a = v(0) and b = v(1)
 * contains the zero vector for some u in [0, 1].
 */
bool affineVectorHitsZero(const Vector2 &a, const Vector2 &b) {
    if ((a.x == 0.0 && a.y == 0.0) || (b.x == 0.0 && b.y == 0.0))
        return true;
    Vector2 d = b-a;
    double a2 = dotProduct(d, d);
    if (a2 == 0.0)
        return false; // Constant non-zero vector.
    // Minimize |a + u*d|^2 over [0, 1].
    double b1 = 2.0*dotProduct(a, d);
    double c0 = dotProduct(a, a);
    double u = -b1/(2.0*a2);
    if (u < 0.0) u = 0.0;
    else if (u > 1.0) u = 1.0;
    Vector2 nearest = a+d*u;
    double norm2 = dotProduct(nearest, nearest);
    double scale = (std::max)(1.0, (std::max)(c0, dotProduct(b, b)));
    // Relative tolerance only absorbs floating-point cancellation at an exact
    // crossing; a genuinely small but non-zero tangent is not rejected.
    return norm2 <= 1e-24*scale;
}

/**
 * Maximum unsigned turning angle theta(u) = atan2(|cross(in, out)|, dot(in, out))
 * between two affine vector functions over the whole interval u in [0, 1].
 *
 * The maximum is attained at an interval endpoint, at a root of the cross
 * product C(u) (parallel tangents, theta is 0 or PI), or at a stationary
 * point of the signed angle. Writing C and D = dot as quadratic polynomials,
 * the stationary equation D*C' - C*D' = 0 reduces to a quadratic because the
 * cubic coefficients cancel. No fixed-interval sampling is used.
 */
double maximumTurningAngle(const Vector2 &inA, const Vector2 &inB,
                           const Vector2 &outA, const Vector2 &outB) {
    Vector2 di = inB-inA;
    Vector2 do_ = outB-outA;

    // C(u) = cross(in(u), out(u)) = c0 + c1 u + c2 u^2
    double c0 = crossProduct(inA, outA);
    double c1 = crossProduct(di, outA)+crossProduct(inA, do_);
    double c2 = crossProduct(di, do_);
    // D(u) = dot(in(u), out(u)) = d0 + d1 u + d2 u^2
    double d0 = dotProduct(inA, outA);
    double d1 = dotProduct(di, outA)+dotProduct(inA, do_);
    double d2 = dotProduct(di, do_);

    double best = 0.0;
    std::vector<double> candidates;
    candidates.push_back(0.0);
    candidates.push_back(1.0);

    double crossRoots[2];
    int crossRootCount = solveQuadratic(crossRoots, c2, c1, c0);
    for (int i = 0; i < crossRootCount; ++i)
        candidates.push_back(crossRoots[i]);

    // N(u) = D*C' - C*D' = n0 + n1 u + n2 u^2
    double n0 = d0*c1-c0*d1;
    double n1 = 2.0*(d0*c2-c0*d2);
    double n2 = d1*c2-d2*c1;
    double stationaryRoots[2];
    int stationaryRootCount = solveQuadratic(stationaryRoots, n2, n1, n0);
    for (int i = 0; i < stationaryRootCount; ++i)
        candidates.push_back(stationaryRoots[i]);

    for (size_t i = 0; i < candidates.size(); ++i) {
        double u = candidates[i];
        if (!std::isfinite(u))
            continue;
        // Root solvers may return values a few ulps outside the interval.
        if (u < -1e-12 || u > 1.0+1e-12)
            continue;
        if (u < 0.0) u = 0.0;
        if (u > 1.0) u = 1.0;
        Vector2 tin = affineVector(inA, inB, u);
        Vector2 tout = affineVector(outA, outB, u);
        double c = crossProduct(tin, tout);
        double d = dotProduct(tin, tout);
        double theta = std::atan2(std::fabs(c), d);
        if (theta > best)
            best = theta;
    }
    return best;
}

/// Validates one endpoint contour: present edges, finite control points and a
/// closed edge chain (same check as Shape::validate, with status reporting).
int checkEndpointContour(const Contour &contour) {
    for (size_t i = 0; i < contour.edges.size(); ++i) {
        const EdgeHolder &holder = contour.edges[i];
        if (!holder)
            return MORPH_EDGE_PLAN_MISMATCH;
        const EdgeSegment &edge = *holder;
        int count = controlPointCountForType(edge.type());
        if (count == 0)
            return MORPH_EDGE_PLAN_MISMATCH;
        const Point2 *p = edge.controlPoints();
        for (int k = 0; k < count; ++k)
            if (!finitePoint(p[k]))
                return MORPH_EDGE_PLAN_NON_FINITE_CONTROL_POINT;
    }
    Point2 corner = contour.edges.back()->point(1);
    for (size_t i = 0; i < contour.edges.size(); ++i) {
        const EdgeSegment &edge = *contour.edges[i];
        if (edge.point(0) != corner)
            return MORPH_EDGE_PLAN_NOT_CLOSED;
        corner = edge.point(1);
    }
    return MORPH_EDGE_PLAN_OK;
}

} // namespace

MorphEdgeColorPlan::MorphEdgeColorPlan()
    : mValid(false),
      mLastStatus(MORPH_EDGE_PLAN_NOT_BUILT),
      mAngleThreshold(0.0),
      mSeed(0),
      mYAxisOrientation(Y_UPWARD) { }

bool MorphEdgeColorPlan::build(const Shape &from, const Shape &to, double angleThreshold, unsigned long long seed) {
    // Validate the threshold domain first; a rejected attempt never touches
    // the held plan.
    if (!std::isfinite(angleThreshold) || !(angleThreshold > 0.0) || !(angleThreshold < 0.5*MORPH_PI)) {
        mLastStatus = MORPH_EDGE_PLAN_INVALID_THRESHOLD;
        return false;
    }
    if (from.getYAxisOrientation() != to.getYAxisOrientation()) {
        mLastStatus = MORPH_EDGE_PLAN_MISMATCH;
        return false;
    }
    if (from.contours.size() != to.contours.size()) {
        mLastStatus = MORPH_EDGE_PLAN_MISMATCH;
        return false;
    }

    // Build the new plan data in a local structure; it is committed only after
    // every check and the shared coloring pass have succeeded.
    std::vector<ContourPlan> newContours;
    newContours.reserve(from.contours.size());

    for (size_t ci = 0; ci < from.contours.size(); ++ci) {
        const Contour &contourFrom = from.contours[ci];
        const Contour &contourTo = to.contours[ci];

        if (contourFrom.edges.empty() || contourTo.edges.empty()) {
            if (contourFrom.edges.empty() && contourTo.edges.empty()) {
                newContours.push_back(ContourPlan());
                continue;
            }
            mLastStatus = MORPH_EDGE_PLAN_MISMATCH;
            return false;
        }
        if (contourFrom.edges.size() != contourTo.edges.size()) {
            mLastStatus = MORPH_EDGE_PLAN_MISMATCH;
            return false;
        }

        int status = checkEndpointContour(contourFrom);
        if (status == MORPH_EDGE_PLAN_OK)
            status = checkEndpointContour(contourTo);
        if (status != MORPH_EDGE_PLAN_OK) {
            mLastStatus = status;
            return false;
        }

        int edgeCount = (int) contourFrom.edges.size();
        for (int i = 0; i < edgeCount; ++i) {
            if (contourFrom.edges[i]->type() != contourTo.edges[i]->type()) {
                mLastStatus = MORPH_EDGE_PLAN_MISMATCH;
                return false;
            }
        }

        ContourPlan contourPlan;
        contourPlan.maxAngles.assign(edgeCount, 0.0);

        // Examine every joint over the full morph interval. Joint k is the
        // joint at the start of edge k; its incoming edge is k-1 (wrapped).
        for (int k = 0; k < edgeCount; ++k) {
            int prev = (k-1+edgeCount)%edgeCount;

            Vector2 tangentInFrom = endTangentDifference(*contourFrom.edges[prev]);
            Vector2 tangentInTo = endTangentDifference(*contourTo.edges[prev]);
            Vector2 tangentOutFrom = startTangentDifference(*contourFrom.edges[k]);
            Vector2 tangentOutTo = startTangentDifference(*contourTo.edges[k]);

            if (affineVectorHitsZero(tangentInFrom, tangentInTo) ||
                affineVectorHitsZero(tangentOutFrom, tangentOutTo)) {
                mLastStatus = MORPH_EDGE_PLAN_ZERO_TANGENT;
                return false;
            }

            double maxAngle = maximumTurningAngle(tangentInFrom, tangentInTo,
                                                  tangentOutFrom, tangentOutTo);
            contourPlan.maxAngles[k] = maxAngle;
            if (maxAngle >= angleThreshold-MSDFGEN_MORPH_CORNER_ANGLE_TOLERANCE)
                contourPlan.corners.push_back(k);
        }

        newContours.push_back(contourPlan);
    }

    // Feed the unified corner sets into the existing simple coloring rules,
    // once per endpoint topology. The rule's structural decisions depend only
    // on contour/edge counts and corner indices, so both templates end up with
    // the identical frozen slot topology and the same seed-driven colors.
    Shape templateFrom = from;
    Shape templateTo = to;
    std::vector<std::vector<int> > cornerIndices;
    cornerIndices.reserve(newContours.size());
    for (size_t ci = 0; ci < newContours.size(); ++ci)
        cornerIndices.push_back(newContours[ci].corners);

    edgeColoringSimpleWithCorners(templateFrom, cornerIndices, seed);
    edgeColoringSimpleWithCorners(templateTo, cornerIndices, seed);

    for (size_t ci = 0; ci < newContours.size(); ++ci) {
        ContourPlan &contourPlan = newContours[ci];
        const Contour &coloredFrom = templateFrom.contours[ci];
        const Contour &coloredTo = templateTo.contours[ci];
        if (coloredFrom.edges.size() != coloredTo.edges.size()) {
            mLastStatus = MORPH_EDGE_PLAN_MISMATCH;
            return false;
        }
        contourPlan.edges.reserve(coloredFrom.edges.size());
        for (size_t ei = 0; ei < coloredFrom.edges.size(); ++ei) {
            const EdgeSegment &slotFrom = *coloredFrom.edges[ei];
            const EdgeSegment &slotTo = *coloredTo.edges[ei];
            int count = controlPointCountForType(slotFrom.type());
            if (count == 0 || slotFrom.type() != slotTo.type()) {
                mLastStatus = MORPH_EDGE_PLAN_MISMATCH;
                return false;
            }
            EdgeSlot slot;
            slot.type = slotFrom.type();
            slot.controlPointCount = count;
            slot.color = slotFrom.color; // Colors are frozen from the canonical run.
            const Point2 *pFrom = slotFrom.controlPoints();
            const Point2 *pTo = slotTo.controlPoints();
            for (int k = 0; k < count; ++k) {
                slot.fromControlPoints[k] = pFrom[k];
                slot.toControlPoints[k] = pTo[k];
            }
            contourPlan.edges.push_back(slot);
        }
    }

    // Commit the new plan. The previous plan remains usable until this point.
    mContours.swap(newContours);
    mCornerIndices.clear();
    mJointMaxAngles.clear();
    mCornerIndices.reserve(mContours.size());
    mJointMaxAngles.reserve(mContours.size());
    for (size_t ci = 0; ci < mContours.size(); ++ci) {
        mCornerIndices.push_back(mContours[ci].corners);
        mJointMaxAngles.push_back(mContours[ci].maxAngles);
    }
    mAngleThreshold = angleThreshold;
    mSeed = seed;
    mYAxisOrientation = from.getYAxisOrientation();
    mValid = true;
    mLastStatus = MORPH_EDGE_PLAN_OK;
    return true;
}

bool MorphEdgeColorPlan::valid() const {
    return mValid;
}

int MorphEdgeColorPlan::lastStatus() const {
    return mLastStatus;
}

double MorphEdgeColorPlan::angleThreshold() const {
    return mAngleThreshold;
}

unsigned long long MorphEdgeColorPlan::seed() const {
    return mSeed;
}

const std::vector<std::vector<int> > &MorphEdgeColorPlan::corners() const {
    return mCornerIndices;
}

const std::vector<std::vector<double> > &MorphEdgeColorPlan::jointMaxAngles() const {
    return mJointMaxAngles;
}

Shape MorphEdgeColorPlan::sample(double morph) const {
    Shape result;
    result.setYAxisOrientation(mYAxisOrientation);
    if (!mValid)
        return result;

    double u = morph;
    if (u < 0.0) u = 0.0;
    else if (u > 1.0) u = 1.0;

    for (size_t ci = 0; ci < mContours.size(); ++ci) {
        const ContourPlan &contourPlan = mContours[ci];
        if (contourPlan.edges.empty())
            continue;
        Contour &contour = result.addContour();
        for (size_t ei = 0; ei < contourPlan.edges.size(); ++ei) {
            const EdgeSlot &slot = contourPlan.edges[ei];
            Point2 cp[4];
            for (int k = 0; k < slot.controlPointCount; ++k)
                cp[k] = mix(slot.fromControlPoints[k], slot.toControlPoints[k], u);
            EdgeSegment *segment = NULL;
            if (slot.type == LinearSegment::EDGE_TYPE)
                segment = new LinearSegment(cp[0], cp[1], slot.color);
            else if (slot.type == QuadraticSegment::EDGE_TYPE)
                segment = new QuadraticSegment(cp[0], cp[1], cp[2], slot.color);
            else if (slot.type == CubicSegment::EDGE_TYPE)
                segment = new CubicSegment(cp[0], cp[1], cp[2], cp[3], slot.color);
            if (segment)
                contour.addEdge(EdgeHolder(segment));
        }
    }
    return result;
}

bool createMorphEdgeColorPlan(const Shape &from, const Shape &to, double angleThreshold,
                              MorphEdgeColorPlan &plan, unsigned long long seed) {
    return plan.build(from, to, angleThreshold, seed);
}

} // namespace msdfgen

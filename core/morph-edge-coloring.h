
#pragma once

#include <vector>
#include "Shape.h"
#include "EdgeColor.h"

namespace msdfgen {

/// Borderline classification tolerance in radians: a joint whose maximum turning
/// angle over the morph interval is within this distance below the requested
/// threshold is still treated as a corner.
#define MSDFGEN_MORPH_CORNER_ANGLE_TOLERANCE 1e-9

/// Status of a MorphEdgeColorPlan::build attempt.
enum MorphEdgeColorPlanStatus {
    /// No plan has been built yet.
    MORPH_EDGE_PLAN_NOT_BUILT = -1,
    /// The plan was built successfully.
    MORPH_EDGE_PLAN_OK = 0,
    /// angleThreshold is not finite or not strictly within (0, PI/2).
    MORPH_EDGE_PLAN_INVALID_THRESHOLD,
    /// One of the input contours is not a closed edge chain.
    MORPH_EDGE_PLAN_NOT_CLOSED,
    /// The two shapes cannot be aligned (contour/edge count or order, curve type
    /// or Y-axis orientation differ, or an edge is missing).
    MORPH_EDGE_PLAN_MISMATCH,
    /// A control point of one of the endpoint shapes is non-finite.
    MORPH_EDGE_PLAN_NON_FINITE_CONTROL_POINT,
    /// An endpoint-adjacent tangent vector becomes zero at some morph parameter.
    MORPH_EDGE_PLAN_ZERO_TANGENT
};

/**
 * A reusable, frame-independent edge coloring plan for a linear morph between
 * two topologically aligned shapes (regular vs. bold weight, ...).
 *
 * The two endpoint shapes must already be closed and share, contour by contour
 * and edge by edge: contour order and count, edge order and count, curve type
 * (linear / quadratic / cubic) and Y-axis orientation. Corresponding control
 * points are interpolated linearly for every morph parameter u in [0, 1].
 * Glyph pairing and any contour resampling are the caller's responsibility.
 *
 * At build time every joint is examined over the ENTIRE deformation interval:
 * the turning angle between the incoming and outgoing tangents - defined as
 * the control-point difference adjacent to the corresponding edge endpoint -
 * is maximized analytically (interval endpoints plus all stationary points),
 * so a corner that appears only inside a short middle window is still found.
 * The union of all such corner indices is fed once into the existing simple
 * edge coloring rules (edgeColoringSimpleWithCorners), preserving the
 * no-corner, single-corner (including the fixed-parameter thirds split for
 * one- or two-edge loops) and multi-corner handling.
 *
 * The resulting split topology and per-slot edge colors are frozen. sample(u)
 * only interpolates the stored control points into that topology and returns
 * a self-owned Shape ready for generateMTSDF/generateSDF; coloring is never
 * recomputed per frame. The plan owns all control-point data, so the endpoint
 * shapes may be released after build(). Querying the same u in any order
 * yields identical curves and edge colors.
 *
 * A failed build() leaves the previously held plan (if any) completely
 * untouched and returns false; lastStatus() reports the reason.
 */
class MorphEdgeColorPlan {

public:
    MorphEdgeColorPlan();

    /**
     * Validates the endpoint pair and constructs the frozen plan.
     * @return true on success; false on validation/analysis failure, in which
     *         case the previous plan is preserved.
     */
    bool build(const Shape &from, const Shape &to, double angleThreshold, unsigned long long seed = 0);

    /// Whether a valid plan is currently held.
    bool valid() const;

    /// Status of the most recent build() attempt (MORPH_EDGE_PLAN_OK while the
    /// held plan is valid; a failure code after a rejected rebuild).
    int lastStatus() const;

    /// Corner threshold (radians) of the held plan.
    double angleThreshold() const;

    /// Seed used by the shared simple coloring rules.
    unsigned long long seed() const;

    /// Unified corner indices per contour. A corner index is the index of the
    /// edge that starts at the joint (same convention as edgeColoringSimple).
    const std::vector<std::vector<int> > &corners() const;

    /// Maximum turning angle (radians) found over u in [0, 1] at each original
    /// joint, indexed [contour][joint/edge index]. Empty when no plan is held.
    const std::vector<std::vector<double> > &jointMaxAngles() const;

    /**
     * Returns the colored shape for morph parameter @p morph (clamped to
     * [0, 1]). The returned Shape owns every edge segment and can be passed
     * directly to generateMTSDF or generateSDF. The call is deterministic and
     * does not mutate the plan.
     */
    Shape sample(double morph) const;

private:
    /// One final colored edge slot of the frozen topology.
    struct EdgeSlot {
        int type; ///< LinearSegment::EDGE_TYPE, QuadraticSegment::EDGE_TYPE or CubicSegment::EDGE_TYPE
        int controlPointCount; ///< 2, 3 or 4
        EdgeColor color;
        Point2 fromControlPoints[4]; ///< Slot control points at u = 0
        Point2 toControlPoints[4]; ///< Slot control points at u = 1
    };

    struct ContourPlan {
        std::vector<int> corners; ///< Unified corner joint indices (sorted)
        std::vector<double> maxAngles; ///< Per original joint index
        std::vector<EdgeSlot> edges; ///< Frozen final edge slots (after any split)
    };

    bool mValid;
    int mLastStatus;
    double mAngleThreshold;
    unsigned long long mSeed;
    YAxisOrientation mYAxisOrientation;
    std::vector<ContourPlan> mContours;
    /// Exposed copies of the unified corner tables (one vector per contour).
    std::vector<std::vector<int> > mCornerIndices;
    /// Exposed copies of the per-joint maximum angle tables.
    std::vector<std::vector<double> > mJointMaxAngles;

};

/**
 * One-shot convenience builder. On success @p plan holds the new plan and
 * true is returned. On failure false is returned and @p plan is left
 * unchanged (so an existing plan keeps serving frames).
 */
bool createMorphEdgeColorPlan(const Shape &from, const Shape &to, double angleThreshold,
                              MorphEdgeColorPlan &plan, unsigned long long seed = 0);

} // namespace msdfgen

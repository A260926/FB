// Pure C++ regression for the reusable morph edge coloring plan
// (msdfgen::MorphEdgeColorPlan). Build with the same core-only command as
// task_support/baseline.sh, or run task_support/morph_regression.sh.
//
// Coverage:
//   1. Two endpoint shapes that are smooth at the tested joint, yet a corner
//      appears only inside a very narrow middle window of the morph. The plan
//      must find it by analyzing the whole [0, 1] interval and freeze one
//      coloring topology for every frame (no per-frame recoloring).
//   2. Closed loops with a single corner and only one / two edges: both
//      endpoints split at the same original-edge parameter positions (thirds)
//      and the split curves reproduce the original trajectory.
//   3. A holed contour morph: MTSDF alpha equals the true SDF distance of each
//      sampled frame, hole/outside signs are correct and alpha tracks the
//      morph direction.
//   4. Failed builds (bad threshold, unclosed, misaligned, non-finite, zero
//      tangent in interval) return false and the previous plan keeps serving
//      identical frames.
//
// The program exits non-zero if any check fails.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

#include "msdfgen.h"

using namespace msdfgen;

static int g_checkCount = 0;
static int g_failureCount = 0;

static void reportCheck(bool condition, const char *expression, const char *file, int line) {
    ++g_checkCount;
    if (!condition) {
        ++g_failureCount;
        std::printf("    CHECK FAILED at %s:%d: %s\n", file, line, expression);
    }
}

#define CHECK(cond) reportCheck((cond), #cond, __FILE__, __LINE__)

static bool pointsNear(const Point2 &a, const Point2 &b, double eps = 1e-9) {
    return std::fabs(a.x-b.x) <= eps && std::fabs(a.y-b.y) <= eps;
}

static int segmentControlCount(const EdgeSegment &edge) {
    if (edge.type() == LinearSegment::EDGE_TYPE) return 2;
    if (edge.type() == QuadraticSegment::EDGE_TYPE) return 3;
    if (edge.type() == CubicSegment::EDGE_TYPE) return 4;
    return 0;
}

static Vector2 edgeStartTangent(const EdgeSegment &edge) {
    const Point2 *p = edge.controlPoints();
    return p[1]-p[0];
}

static Vector2 edgeEndTangent(const EdgeSegment &edge) {
    const Point2 *p = edge.controlPoints();
    int n = segmentControlCount(edge);
    return p[n-1]-p[n-2];
}

static std::string shapeFingerprint(const Shape &shape) {
    std::string out;
    char buffer[96];
    for (size_t ci = 0; ci < shape.contours.size(); ++ci) {
        const Contour &contour = shape.contours[ci];
        std::snprintf(buffer, sizeof(buffer), "C%zu:%zu|", ci, contour.edges.size());
        out += buffer;
        for (size_t ei = 0; ei < contour.edges.size(); ++ei) {
            const EdgeSegment &edge = *contour.edges[ei];
            std::snprintf(buffer, sizeof(buffer), "E%d,c%d,", edge.type(), (int) edge.color);
            out += buffer;
            int n = segmentControlCount(edge);
            const Point2 *p = edge.controlPoints();
            for (int k = 0; k < n; ++k) {
                std::snprintf(buffer, sizeof(buffer), "%.17g,%.17g;", p[k].x, p[k].y);
                out += buffer;
            }
        }
    }
    return out;
}

static std::vector<int> colorSequence(const Shape &shape) {
    std::vector<int> colors;
    for (size_t ci = 0; ci < shape.contours.size(); ++ci)
        for (size_t ei = 0; ei < shape.contours[ci].edges.size(); ++ei)
            colors.push_back((int) shape.contours[ci].edges[ei]->color);
    return colors;
}

static bool containsInt(const std::vector<int> &values, int value) {
    return std::find(values.begin(), values.end(), value) != values.end();
}

/// Test-side direct turning angle at joint k of contour ci at morph u, using
/// exactly the control-point-difference definition required by the spec.
static double jointTurningAngle(const Shape &from, const Shape &to, int contourIndex, int joint, double u) {
    const Contour &contourFrom = from.contours[contourIndex];
    const Contour &contourTo = to.contours[contourIndex];
    int m = (int) contourFrom.edges.size();
    int previous = (joint-1+m)%m;
    Vector2 incomingFrom = edgeEndTangent(*contourFrom.edges[previous]);
    Vector2 incomingTo = edgeEndTangent(*contourTo.edges[previous]);
    Vector2 outgoingFrom = edgeStartTangent(*contourFrom.edges[joint]);
    Vector2 outgoingTo = edgeStartTangent(*contourTo.edges[joint]);
    Vector2 incoming = incomingFrom+(incomingTo-incomingFrom)*u;
    Vector2 outgoing = outgoingFrom+(outgoingTo-outgoingFrom)*u;
    return std::atan2(std::fabs(crossProduct(incoming, outgoing)), dotProduct(incoming, outgoing));
}

static double gridMaximumJointAngle(const Shape &from, const Shape &to, int contourIndex, int joint, int steps = 20000) {
    double maximum = 0.0;
    for (int i = 0; i <= steps; ++i) {
        double angle = jointTurningAngle(from, to, contourIndex, joint, (double) i/steps);
        if (angle > maximum) maximum = angle;
    }
    return maximum;
}

/// Builds a reference edge of the same type by linearly interpolating the
/// corresponding control points of the two endpoint edges.
static EdgeSegment *mixedReferenceEdge(const EdgeSegment &from, const EdgeSegment &to, double u) {
    const Point2 *pFrom = from.controlPoints();
    const Point2 *pTo = to.controlPoints();
    int n = segmentControlCount(from);
    Point2 cp[4];
    for (int k = 0; k < n; ++k)
        cp[k] = mix(pFrom[k], pTo[k], u);
    if (from.type() == LinearSegment::EDGE_TYPE)
        return new LinearSegment(cp[0], cp[1], WHITE);
    if (from.type() == QuadraticSegment::EDGE_TYPE)
        return new QuadraticSegment(cp[0], cp[1], cp[2], WHITE);
    return new CubicSegment(cp[0], cp[1], cp[2], cp[3], WHITE);
}

/// Checks that frozen slot @p slotIndex of @p sampled reproduces third @p third
/// (0..2) of the reference source edge curve.
static void checkThirdTrajectory(const Shape &sampled, int contourIndex, int slotIndex,
                                  const EdgeSegment &reference, int third, const char *tag) {
    const EdgeSegment &slot = *sampled.contours[contourIndex].edges[slotIndex];
    for (int q = 0; q <= 24; ++q) {
        double local = q/24.0;
        Point2 slotPoint = slot.point(local);
        Point2 referencePoint = reference.point((third+local)/3.0);
        if (!pointsNear(slotPoint, referencePoint, 1e-9)) {
            std::printf("    TRAJECTORY FAIL [%s] slot=%d third=%d q=%.2f slot=(%.12f,%.12f) ref=(%.12f,%.12f)\n",
                        tag, slotIndex, third, local, slotPoint.x, slotPoint.y,
                        referencePoint.x, referencePoint.y);
            ++g_failureCount;
            return;
        }
    }
}

/// Renders MTSDF from @p shape and compares its alpha channel with a plain SDF
/// render of the same frame (alpha must be this frame's true distance).
static double checkAlphaAgainstSDF(const Shape &shape, int width, int height,
                                   const Projection &projection, double rangeWidth, const char *tag) {
    Bitmap<float, 4> mtsdf(width, height);
    Bitmap<float, 1> sdf(width, height);
    Range range(rangeWidth);
    generateMTSDF(mtsdf, shape, projection, range);
    generateSDF(sdf, shape, projection, range);

    int nonFinite = 0;
    int alphaMismatches = 0;
    double maxAlphaDifference = 0.0;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const float *pixel = mtsdf(x, y);
            if (!std::isfinite(pixel[0]) || !std::isfinite(pixel[1]) ||
                !std::isfinite(pixel[2]) || !std::isfinite(pixel[3]))
                ++nonFinite;
            double difference = std::fabs((double) pixel[3]-(double) *sdf(x, y));
            if (difference > maxAlphaDifference) maxAlphaDifference = difference;
            if (difference > 1e-6) ++alphaMismatches;
        }
    }
    CHECK(nonFinite == 0);
    if (alphaMismatches != 0)
        std::printf("    ALPHA FAIL [%s] mismatching pixels=%d maxDiff=%.3e\n",
                    tag, alphaMismatches, maxAlphaDifference);
    CHECK(alphaMismatches == 0);
    return maxAlphaDifference;
}

// ---------------------------------------------------------------------------
// Scenario 1: smooth at both ends, narrow middle-only fold (2 cubic edges).
//
// At joint 0 the incoming/outgoing tangent pairs are affine vector functions
// whose endpoint directions agree at u=0 and u=1 (angle exactly 0), while the
// analytic maximum is ~0.855 rad around u~0.477 and the angle stays above
// the 0.6 threshold only over a window of width ~0.073. Joint 1 is kept
// tangent-continuous for every frame with a constant shared tangent.
// ---------------------------------------------------------------------------
static Shape narrowFoldShape(bool endpointB) {
    Shape shape;
    shape.setYAxisOrientation(Y_UPWARD);
    Contour &contour = shape.addContour();

    const Point2 joint0(7.0, 8.0);
    const Point2 joint1(7.0, 11.0);
    const Vector2 smoothAtJoint1(0.0, 3.0);
    const double d = 0.1;
    const double k = 3.0;

    const Vector2 tangentOutA = Vector2(-1.0, d)*k;   // e0 start tangent at J0
    const Vector2 tangentInA  = Vector2(-1.0, d)*k;   // e1 end tangent at J0
    const Vector2 tangentOutB = Vector2(1.2, 1.2*d)*k;
    const Vector2 tangentInB  = Vector2(1.0, d)*k;

    if (!endpointB) {
        Point2 e0Control1 = joint0+tangentOutA;
        Point2 e0Control2 = joint1-smoothAtJoint1;
        contour.addEdge(EdgeHolder(new CubicSegment(joint0, e0Control1, e0Control2, joint1)));
        Point2 e1Control1 = joint1+smoothAtJoint1;
        Point2 e1Control2 = joint0-tangentInA;
        contour.addEdge(EdgeHolder(new CubicSegment(joint1, e1Control1, e1Control2, joint0)));
    } else {
        Point2 e0Control1 = joint0+tangentOutB;
        Point2 e0Control2 = joint1-smoothAtJoint1;
        contour.addEdge(EdgeHolder(new CubicSegment(joint0, e0Control1, e0Control2, joint1)));
        Point2 e1Control1 = joint1+smoothAtJoint1;
        Point2 e1Control2 = joint0-tangentInB;
        contour.addEdge(EdgeHolder(new CubicSegment(joint1, e1Control1, e1Control2, joint0)));
    }
    return shape;
}

static void runScenario1() {
    std::puts("MORPH-REGRESSION [1/4] narrow middle-only fold");
    Shape from = narrowFoldShape(false);
    Shape to = narrowFoldShape(true);
    CHECK(from.contours[0].edges.size() == 2);
    CHECK(to.contours[0].edges.size() == 2);
    CHECK(from.contours[0].edges[0]->type() == CubicSegment::EDGE_TYPE);
    CHECK(from.contours[0].edges[1]->type() == CubicSegment::EDGE_TYPE);
    CHECK(to.contours[0].edges[0]->type() == CubicSegment::EDGE_TYPE);
    CHECK(to.contours[0].edges[1]->type() == CubicSegment::EDGE_TYPE);
    CHECK(from.validate());
    CHECK(to.validate());

    const double threshold = 0.6;
    MorphEdgeColorPlan plan;
    CHECK(plan.build(from, to, threshold, 0));
    CHECK(plan.valid());
    CHECK(plan.lastStatus() == MORPH_EDGE_PLAN_OK);
    if (!plan.valid()) return;

    const std::vector<int> &corners = plan.corners()[0];
    std::printf("    unified corners=%zu (joint0 maxAngle=%.6f rad)\n",
                corners.size(), plan.jointMaxAngles()[0][0]);
    CHECK(corners.size() == 1);
    CHECK(containsInt(corners, 0));
    CHECK(!containsInt(corners, 1)); // The other joint is smooth for every frame.
    CHECK(plan.jointMaxAngles()[0][0] > 0.8);

    // Both endpoint frames are genuinely smooth at the fold joint.
    CHECK(jointTurningAngle(from, to, 0, 0, 0.0) < 1e-9);
    CHECK(jointTurningAngle(from, to, 0, 0, 1.0) < 1e-9);

    // The plan's analytic maximum agrees with an independent dense scan and
    // the above-threshold interval is genuinely narrow and interior.
    double gridMaximum = gridMaximumJointAngle(from, to, 0, 0);
    double analyticMaximum = plan.jointMaxAngles()[0][0];
    std::printf("    max angle analytic=%.8f grid=%.8f\n", analyticMaximum, gridMaximum);
    CHECK(std::fabs(analyticMaximum-gridMaximum) < 1e-4);

    double firstAbove = -1.0, lastAbove = -1.0;
    int aboveCount = 0;
    const int gridSteps = 20000;
    for (int i = 0; i <= gridSteps; ++i) {
        double u = (double) i/gridSteps;
        if (jointTurningAngle(from, to, 0, 0, u) > threshold) {
            if (firstAbove < 0.0) firstAbove = u;
            lastAbove = u;
            ++aboveCount;
        }
    }
    double windowWidth = lastAbove-firstAbove;
    std::printf("    above-threshold window u in [%.4f, %.4f] width=%.4f (samples=%d)\n",
                firstAbove, lastAbove, windowWidth, aboveCount);
    CHECK(firstAbove > 0.30);
    CHECK(lastAbove < 0.65);
    CHECK(windowWidth < 0.12);

    // The frozen single-corner m=2 teardrop topology is identical at every
    // frame: 6 cubic slots with the seed-0 simple-rule colors.
    const int expectedColorArray[6] = {
        (int) MAGENTA, (int) MAGENTA, (int) WHITE,
        (int) WHITE, (int) YELLOW, (int) YELLOW
    };
    const std::vector<int> expectedColors(expectedColorArray, expectedColorArray+6);
    const double frames[] = { 0.0, 0.25, 0.44, 0.477, 0.5, 0.55, 0.75, 1.0 };
    std::string referenceFingerprint;
    std::vector<int> referenceColors;
    for (size_t i = 0; i < sizeof(frames)/sizeof(frames[0]); ++i) {
        Shape frame = plan.sample(frames[i]);
        CHECK(frame.contours.size() == 1);
        CHECK(frame.contours[0].edges.size() == 6);
        for (size_t e = 0; e < frame.contours[0].edges.size(); ++e)
            CHECK(frame.contours[0].edges[e]->type() == CubicSegment::EDGE_TYPE);
        std::vector<int> colors = colorSequence(frame);
        if (referenceColors.empty()) {
            referenceColors = colors;
            CHECK(colors == expectedColors);
            referenceFingerprint = shapeFingerprint(frame);
        } else {
            CHECK(colors == referenceColors); // RGB edge identity is frame-invariant.
        }
    }

    // Out-of-order re-query of the same frame is bit-identical, and interleaving
    // other frames does not perturb the plan.
    std::string fingerprintMid = shapeFingerprint(plan.sample(0.477));
    Shape interleaved0 = plan.sample(0.0);
    Shape interleaved1 = plan.sample(1.0);
    Shape interleavedMid = plan.sample(0.477);
    (void) interleaved0;
    (void) interleaved1;
    CHECK(shapeFingerprint(interleavedMid) == fingerprintMid);
    CHECK(shapeFingerprint(plan.sample(0.477)) == fingerprintMid);

    double maxAlphaDiff = checkAlphaAgainstSDF(plan.sample(0.5), 16, 16,
        Projection(Vector2(1, 1), Vector2(0, 0)), 4.0, "scenario1-mid");
    std::printf("    scenario1 mid-frame alpha maxDiff=%.3e\n", maxAlphaDiff);
}

// ---------------------------------------------------------------------------
// Scenario 2a: one-edge closed single-corner loop (closed cubic teardrop).
// ---------------------------------------------------------------------------
static Shape singleEdgeTeardropA() {
    Shape shape;
    Contour &contour = shape.addContour();
    contour.addEdge(EdgeHolder(Point2(3, 2), Point2(2, 10), Point2(11, 7), Point2(3, 2)));
    return shape;
}

static Shape singleEdgeTeardropB() {
    Shape shape;
    Contour &contour = shape.addContour();
    contour.addEdge(EdgeHolder(Point2(3, 2), Point2(1, 11), Point2(12, 8), Point2(3, 2)));
    return shape;
}

static void runScenario2a() {
    std::puts("MORPH-REGRESSION [2a/4] one-edge single-corner closed loop");
    Shape from = singleEdgeTeardropA();
    Shape to = singleEdgeTeardropB();
    CHECK(from.validate() && to.validate());

    MorphEdgeColorPlan plan;
    CHECK(plan.build(from, to, 0.5, 0));
    if (!plan.valid()) return;
    CHECK(plan.corners().size() == 1);
    CHECK(plan.corners()[0].size() == 1);
    CHECK(containsInt(plan.corners()[0], 0));
    std::printf("    one-edge plan corners=%zu maxAngle=%.6f\n",
                plan.corners()[0].size(), plan.jointMaxAngles()[0][0]);

    // Seed 0, single contour, one corner, m=1 -> splitInThirds -> colors
    // [MAGENTA, WHITE, YELLOW].
    std::vector<int> expectedColors(3);
    expectedColors[0] = (int) MAGENTA;
    expectedColors[1] = (int) WHITE;
    expectedColors[2] = (int) YELLOW;

    const double frameParameters[] = { 0.0, 0.5, 1.0 };
    for (size_t fi = 0; fi < 3; ++fi) {
        double u = frameParameters[fi];
        Shape frame = plan.sample(u);
        CHECK(frame.contours[0].edges.size() == 3);
        CHECK(colorSequence(frame) == expectedColors);
        for (size_t e = 0; e < 3; ++e)
            CHECK(frame.contours[0].edges[e]->type() == CubicSegment::EDGE_TYPE);

        EdgeSegment *reference = mixedReferenceEdge(*from.contours[0].edges[0],
                                                   *to.contours[0].edges[0], u);
        for (int third = 0; third < 3; ++third)
            checkThirdTrajectory(frame, 0, third, *reference, third, "one-edge");
        delete reference;
    }

    // Explicit same-parameter split positions at both endpoints.
    Shape at0 = plan.sample(0.0);
    Shape at1 = plan.sample(1.0);
    const EdgeSegment &origA = *from.contours[0].edges[0];
    const EdgeSegment &origB = *to.contours[0].edges[0];
    CHECK(pointsNear(at0.contours[0].edges[0]->point(1.0), origA.point(1.0/3.0), 1e-12));
    CHECK(pointsNear(at0.contours[0].edges[1]->point(0.0), origA.point(1.0/3.0), 1e-12));
    CHECK(pointsNear(at0.contours[0].edges[1]->point(1.0), origA.point(2.0/3.0), 1e-12));
    CHECK(pointsNear(at0.contours[0].edges[2]->point(0.0), origA.point(2.0/3.0), 1e-12));
    CHECK(pointsNear(at1.contours[0].edges[0]->point(1.0), origB.point(1.0/3.0), 1e-12));
    CHECK(pointsNear(at1.contours[0].edges[1]->point(1.0), origB.point(2.0/3.0), 1e-12));

    double maxAlphaDiff = checkAlphaAgainstSDF(plan.sample(0.5), 14, 14,
        Projection(Vector2(1, 1), Vector2(0, 0)), 4.0, "one-edge-mid");
    std::printf("    one-edge mid-frame alpha maxDiff=%.3e\n", maxAlphaDiff);
}

// ---------------------------------------------------------------------------
// Scenario 2b: two-edge single-corner closed lens (quadratic sides). Joint 0
// is the sharp top tip at both endpoints; joint 1 is tangent-continuous.
// ---------------------------------------------------------------------------
static Shape twoEdgeLensA() {
    Shape shape;
    Contour &contour = shape.addContour();
    Point2 tip(7, 12), bottom(7, 2);
    contour.addEdge(EdgeHolder(tip, Point2(13, 2), bottom));       // Right side.
    contour.addEdge(EdgeHolder(bottom, Point2(1, 2), tip));         // Left side.
    return shape;
}

static Shape twoEdgeLensB() {
    Shape shape;
    Contour &contour = shape.addContour();
    Point2 tip(7, 12), bottom(7, 2);
    contour.addEdge(EdgeHolder(tip, Point2(14, 2), bottom));       // Bolder right.
    contour.addEdge(EdgeHolder(bottom, Point2(0, 2), tip));         // Bolder left.
    return shape;
}

static void runScenario2b() {
    std::puts("MORPH-REGRESSION [2b/4] two-edge single-corner closed loop");
    Shape from = twoEdgeLensA();
    Shape to = twoEdgeLensB();
    CHECK(from.validate() && to.validate());
    CHECK(from.contours[0].edges[0]->type() == QuadraticSegment::EDGE_TYPE);
    CHECK(from.contours[0].edges[1]->type() == QuadraticSegment::EDGE_TYPE);

    MorphEdgeColorPlan plan;
    CHECK(plan.build(from, to, 0.6, 0));
    if (!plan.valid()) return;
    CHECK(plan.corners().size() == 1);
    CHECK(plan.corners()[0] == std::vector<int>(1, 0));
    std::printf("    two-edge plan corners=%zu maxAngle[0]=%.6f maxAngle[1]=%.6f\n",
                plan.corners()[0].size(),
                plan.jointMaxAngles()[0][0], plan.jointMaxAngles()[0][1]);
    CHECK(plan.jointMaxAngles()[0][0] > 1.5);
    CHECK(plan.jointMaxAngles()[0][1] < 1e-9); // Smooth bottom joint stays smooth.

    std::vector<int> expectedColors(6);
    expectedColors[0] = expectedColors[1] = (int) MAGENTA;
    expectedColors[2] = expectedColors[3] = (int) WHITE;
    expectedColors[4] = expectedColors[5] = (int) YELLOW;

    const double frameParameters[] = { 0.0, 0.25, 0.5, 0.75, 1.0 };
    for (size_t fi = 0; fi < 5; ++fi) {
        double u = frameParameters[fi];
        Shape frame = plan.sample(u);
        CHECK(frame.contours[0].edges.size() == 6);
        CHECK(colorSequence(frame) == expectedColors);
        for (size_t e = 0; e < 6; ++e)
            CHECK(frame.contours[0].edges[e]->type() == QuadraticSegment::EDGE_TYPE);

        EdgeSegment *reference0 = mixedReferenceEdge(*from.contours[0].edges[0],
                                                     *to.contours[0].edges[0], u);
        EdgeSegment *reference1 = mixedReferenceEdge(*from.contours[0].edges[1],
                                                     *to.contours[0].edges[1], u);
        for (int third = 0; third < 3; ++third) {
            checkThirdTrajectory(frame, 0, third, *reference0, third, "two-edge-e0");
            checkThirdTrajectory(frame, 0, 3+third, *reference1, third, "two-edge-e1");
        }
        delete reference0;
        delete reference1;
    }

    // Same original parameter positions at both endpoints.
    Shape at0 = plan.sample(0.0);
    Shape at1 = plan.sample(1.0);
    const EdgeSegment &e0A = *from.contours[0].edges[0];
    const EdgeSegment &e1A = *from.contours[0].edges[1];
    const EdgeSegment &e0B = *to.contours[0].edges[0];
    const EdgeSegment &e1B = *to.contours[0].edges[1];
    CHECK(pointsNear(at0.contours[0].edges[2]->point(1.0), e0A.point(1.0), 1e-12));
    CHECK(pointsNear(at0.contours[0].edges[2]->point(0.0), e0A.point(2.0/3.0), 1e-12));
    CHECK(pointsNear(at0.contours[0].edges[3]->point(0.0), e1A.point(0.0), 1e-12));
    CHECK(pointsNear(at0.contours[0].edges[3]->point(0.0), e0A.point(1.0), 1e-12)); // Shared J1.
    CHECK(pointsNear(at1.contours[0].edges[2]->point(1.0), e0B.point(1.0), 1e-12));
    CHECK(pointsNear(at1.contours[0].edges[5]->point(1.0), e1B.point(1.0), 1e-12));

    double maxAlphaDiff = checkAlphaAgainstSDF(plan.sample(0.5), 16, 16,
        Projection(Vector2(1, 1), Vector2(0, 0)), 4.0, "two-edge-mid");
    std::printf("    two-edge mid-frame alpha maxDiff=%.3e\n", maxAlphaDiff);
}

// ---------------------------------------------------------------------------
// Scenario 3: outer contour + hole, morphing regular -> bold. Alpha comparison.
// ---------------------------------------------------------------------------
static Shape holedRegular() {
    Shape shape;
    Contour &outer = shape.addContour();
    outer.addEdge(EdgeHolder(Point2(1, 1), Point2(1, 13)));
    outer.addEdge(EdgeHolder(Point2(1, 13), Point2(13, 13)));
    outer.addEdge(EdgeHolder(Point2(13, 13), Point2(13, 1)));
    outer.addEdge(EdgeHolder(Point2(13, 1), Point2(1, 1)));
    Contour &hole = shape.addContour();
    hole.addEdge(EdgeHolder(Point2(5, 5), Point2(9, 5)));
    hole.addEdge(EdgeHolder(Point2(9, 5), Point2(9, 9)));
    hole.addEdge(EdgeHolder(Point2(9, 9), Point2(5, 9)));
    hole.addEdge(EdgeHolder(Point2(5, 9), Point2(5, 5)));
    return shape;
}

static Shape holedBold() {
    Shape shape;
    Contour &outer = shape.addContour();
    outer.addEdge(EdgeHolder(Point2(0.5, 0.5), Point2(0.5, 13.5)));
    outer.addEdge(EdgeHolder(Point2(0.5, 13.5), Point2(13.5, 13.5)));
    outer.addEdge(EdgeHolder(Point2(13.5, 13.5), Point2(13.5, 0.5)));
    outer.addEdge(EdgeHolder(Point2(13.5, 0.5), Point2(0.5, 0.5)));
    Contour &hole = shape.addContour();
    hole.addEdge(EdgeHolder(Point2(5.5, 5.5), Point2(8.5, 5.5)));
    hole.addEdge(EdgeHolder(Point2(8.5, 5.5), Point2(8.5, 8.5)));
    hole.addEdge(EdgeHolder(Point2(8.5, 8.5), Point2(5.5, 8.5)));
    hole.addEdge(EdgeHolder(Point2(5.5, 8.5), Point2(5.5, 5.5)));
    return shape;
}

static float mtsdfAlphaAt(const Shape &shape, int x, int y) {
    Bitmap<float, 4> image(16, 16);
    generateMTSDF(image, shape, Projection(Vector2(1, 1), Vector2(0, 0)), Range(4));
    return image(x, y)[3];
}

static void runScenario3(MorphEdgeColorPlan &plan) {
    std::puts("MORPH-REGRESSION [3/4] holed contour alpha comparison");
    {
        Shape regular = holedRegular();
        Shape bold = holedBold();
        CHECK(regular.validate() && bold.validate());
        // Endpoint shapes are released as soon as this block ends; the plan
        // must keep owning all geometry.
        CHECK(plan.build(regular, bold, 0.4, 3));
    }
    if (!plan.valid()) {
        std::puts("    scenario3 plan build failed; skipping remaining checks");
        return;
    }
    CHECK(plan.valid());
    CHECK(plan.corners().size() == 2);
    CHECK(plan.corners()[0].size() == 4); // Outer square: four joints.
    CHECK(plan.corners()[1].size() == 4); // Hole square: four joints.

    const double frames[] = { 0.0, 0.25, 0.5, 0.75, 1.0 };
    std::vector<int> referenceColors;
    double worstAlphaDiff = 0.0;
    for (size_t i = 0; i < sizeof(frames)/sizeof(frames[0]); ++i) {
        double u = frames[i];
        Shape frame = plan.sample(u);
        CHECK(frame.contours.size() == 2);
        CHECK(frame.contours[0].edges.size() == 4);
        CHECK(frame.contours[1].edges.size() == 4);
        std::vector<int> colors = colorSequence(frame);
        if (referenceColors.empty()) referenceColors = colors;
        else CHECK(colors == referenceColors);
        double maxDiff = checkAlphaAgainstSDF(frame, 16, 16,
            Projection(Vector2(1, 1), Vector2(0, 0)), 4.0, "holed-frame");
        if (maxDiff > worstAlphaDiff) worstAlphaDiff = maxDiff;
    }
    std::printf("    holed frames alpha maxDiff worst=%.3e\n", worstAlphaDiff);
    CHECK(worstAlphaDiff < 1e-6);

    // Sign layout at the middle frame: outer interior positive, hole and
    // outside negative (alpha mapped as 0.5 + distance/4).
    Shape middle = plan.sample(0.5);
    Bitmap<float, 4> image(16, 16);
    generateMTSDF(image, middle, Projection(Vector2(1, 1), Vector2(0, 0)), Range(4));
    CHECK(image(3, 7)[3] > 0.5f);   // (3.5,7.5): inside outer, outside hole.
    CHECK(image(6, 7)[3] < 0.5f);   // (6.5,7.5): inside the morphing hole.
    CHECK(image(7, 7)[3] < 0.5f);   // (7.5,7.5): hole center.
    CHECK(image(0, 7)[3] < 0.5f);   // (0.5,7.5): outside the expanded outer.
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x)
            CHECK(std::isfinite(image(x, y)[0]) && std::isfinite(image(x, y)[1]) &&
                  std::isfinite(image(x, y)[2]));

    // Alpha tracks the actual morph direction: the hole shrinks (its interior
    // points become less negative) and the outer expands (its interior points
    // become more positive) from regular (u=0) to bold (u=1).
    float holeAlpha0 = mtsdfAlphaAt(plan.sample(0.0), 6, 7);
    float holeAlpha1 = mtsdfAlphaAt(plan.sample(1.0), 6, 7);
    float outerAlpha0 = mtsdfAlphaAt(plan.sample(0.0), 3, 7);
    float outerAlpha1 = mtsdfAlphaAt(plan.sample(1.0), 3, 7);
    std::printf("    alpha hole(6,7) u0=%.4f u1=%.4f; outer(3,7) u0=%.4f u1=%.4f\n",
                holeAlpha0, holeAlpha1, outerAlpha0, outerAlpha1);
    CHECK(holeAlpha1 > holeAlpha0);
    CHECK(outerAlpha1 > outerAlpha0);
}

// ---------------------------------------------------------------------------
// Scenario 4: failed rebuilds preserve the previous plan and its output.
// ---------------------------------------------------------------------------
static Shape unclosedPairA() {
    Shape shape;
    Contour &contour = shape.addContour();
    contour.addEdge(EdgeHolder(Point2(1, 1), Point2(13, 1)));
    contour.addEdge(EdgeHolder(Point2(13, 1), Point2(13, 13)));
    contour.addEdge(EdgeHolder(Point2(13, 13), Point2(2, 13))); // Does not close.
    return shape;
}

static Shape unclosedPairB() {
    Shape shape;
    Contour &contour = shape.addContour();
    contour.addEdge(EdgeHolder(Point2(1, 1), Point2(13, 1)));
    contour.addEdge(EdgeHolder(Point2(13, 1), Point2(13, 13)));
    contour.addEdge(EdgeHolder(Point2(13, 13), Point2(3, 13))); // Also open.
    return shape;
}

static Shape typeMismatchB() {
    Shape shape = holedBold();
    // Replace the first outer line by a cubic with the same endpoints.
    shape.contours[0].edges[0] = EdgeHolder(new CubicSegment(
        Point2(0.5, 0.5), Point2(0.5, 4.5), Point2(0.5, 9.5), Point2(0.5, 13.5)));
    return shape;
}

static Shape nonFiniteB() {
    Shape shape = holedBold();
    Point2 *control = const_cast<Point2 *>(shape.contours[0].edges[0]->controlPoints());
    control[0].x = std::numeric_limits<double>::quiet_NaN();
    return shape;
}

static Shape zeroTangentPairA() {
    Shape shape;
    Contour &contour = shape.addContour();
    // Closed single cubic whose start/end adjacent tangents are +X at u=0.
    contour.addEdge(EdgeHolder(new CubicSegment(
        Point2(7, 7), Point2(9, 7), Point2(5, 7), Point2(7, 7))));
    return shape;
}

static Shape zeroTangentPairB() {
    Shape shape;
    Contour &contour = shape.addContour();
    // Same topology, tangents -X at u=1 -> the affine tangent crosses zero at u=0.5.
    contour.addEdge(EdgeHolder(new CubicSegment(
        Point2(7, 7), Point2(5, 7), Point2(9, 7), Point2(7, 7))));
    return shape;
}

static void runScenario4(MorphEdgeColorPlan &plan) {
    std::puts("MORPH-REGRESSION [4/4] failed build keeps previous plan");
    CHECK(plan.valid());
    const std::string preservedFingerprint = shapeFingerprint(plan.sample(0.5));
    const std::vector<int> preservedColors = colorSequence(plan.sample(0.5));

    struct FailureCase {
        const char *label;
        Shape from;
        Shape to;
        double threshold;
        int expectedStatus;
    };

    std::vector<FailureCase> cases;
    cases.push_back(FailureCase{"threshold-zero", holedRegular(), holedBold(), 0.0, MORPH_EDGE_PLAN_INVALID_THRESHOLD});
    cases.push_back(FailureCase{"threshold-right-angle", holedRegular(), holedBold(), 0.5*3.14159265358979323846, MORPH_EDGE_PLAN_INVALID_THRESHOLD});
    cases.push_back(FailureCase{"threshold-negative", holedRegular(), holedBold(), -0.2, MORPH_EDGE_PLAN_INVALID_THRESHOLD});
    cases.push_back(FailureCase{"threshold-nan", holedRegular(), holedBold(), std::numeric_limits<double>::quiet_NaN(), MORPH_EDGE_PLAN_INVALID_THRESHOLD});
    cases.push_back(FailureCase{"unclosed", unclosedPairA(), unclosedPairB(), 0.4, MORPH_EDGE_PLAN_NOT_CLOSED});
    cases.push_back(FailureCase{"contour-count", holedRegular(), (Shape() /* replaced below */), 0.4, MORPH_EDGE_PLAN_MISMATCH});
    {
        Shape extra = holedBold();
        extra.addContour();
        cases.back().to = extra;
    }
    {
        Shape fewer = holedRegular();
        fewer.contours[0].edges.pop_back();
        cases.push_back(FailureCase{"edge-count", fewer, holedBold(), 0.4, MORPH_EDGE_PLAN_MISMATCH});
    }
    {
        Shape yDown = holedBold();
        yDown.setYAxisOrientation(Y_DOWNWARD);
        cases.push_back(FailureCase{"y-orientation", holedRegular(), yDown, 0.4, MORPH_EDGE_PLAN_MISMATCH});
    }
    cases.push_back(FailureCase{"curve-type", holedRegular(), typeMismatchB(), 0.4, MORPH_EDGE_PLAN_MISMATCH});
    cases.push_back(FailureCase{"non-finite", holedRegular(), nonFiniteB(), 0.4, MORPH_EDGE_PLAN_NON_FINITE_CONTROL_POINT});
    cases.push_back(FailureCase{"zero-tangent-interval", zeroTangentPairA(), zeroTangentPairB(), 0.5, MORPH_EDGE_PLAN_ZERO_TANGENT});

    for (size_t i = 0; i < cases.size(); ++i) {
        const FailureCase &test = cases[i];
        bool accepted = plan.build(test.from, test.to, test.threshold, 3);
        CHECK(!accepted);
        CHECK(plan.valid()); // The previous plan must still be held.
        if (plan.lastStatus() != test.expectedStatus) {
            std::printf("    STATUS FAIL [%s] expected=%d actual=%d\n",
                        test.label, test.expectedStatus, plan.lastStatus());
            ++g_failureCount;
        }
        std::string currentFingerprint = shapeFingerprint(plan.sample(0.5));
        if (currentFingerprint != preservedFingerprint) {
            std::printf("    RETENTION FAIL [%s] sampled output changed after rejected build\n", test.label);
            ++g_failureCount;
        }
        CHECK(colorSequence(plan.sample(0.5)) == preservedColors);
        std::printf("    rejected %-24s status=%d previous-plan-ok\n", test.label, plan.lastStatus());
    }

    // A fresh plan that only sees invalid input stays empty and safe to sample.
    MorphEdgeColorPlan fresh;
    CHECK(!fresh.build(holedRegular(), holedBold(), 0.0, 0));
    CHECK(!fresh.valid());
    CHECK(fresh.sample(0.0).contours.empty());
    CHECK(fresh.sample(0.5).edgeCount() == 0);

    // The retained plan can still render real textures after all failures.
    double maxDiff = checkAlphaAgainstSDF(plan.sample(0.25), 16, 16,
        Projection(Vector2(1, 1), Vector2(0, 0)), 4.0, "retained-plan");
    std::printf("    retained plan render alpha maxDiff=%.3e\n", maxDiff);
    CHECK(maxDiff < 1e-6);
}

int main() {
    std::puts("MORPH_REGRESSION: MorphEdgeColorPlan core regression");
    runScenario1();
    runScenario2a();
    runScenario2b();

    MorphEdgeColorPlan holedPlan;
    runScenario3(holedPlan);
    runScenario4(holedPlan);

    std::printf("MORPH_REGRESSION summary checks=%d failures=%d\n", g_checkCount, g_failureCount);
    if (g_failureCount != 0) {
        std::puts("MORPH_REGRESSION FAILED");
        return 1;
    }
    std::puts("MORPH_REGRESSION OK narrow-fold=detected split-thirds=stable holed-alpha=matches-sdf failure-retention=ok");
    return 0;
}

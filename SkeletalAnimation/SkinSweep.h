#pragma once

// Continuous single-mesh skinned-surface proximity query.
//
// SkinSweep answers, for one mesh of a SkeletalModel and an absolute seconds
// interval [beginSeconds, endSeconds], whether the surfaces of two eligible
// triangles ever come within delta (closed-triangle Euclidean distance
// <= delta) anywhere between key frames.  It is a genuine continuous sweep:
// the production double-precision animation/FK/LBS evaluator is sampled at
// adaptive times and every time interval is either conservatively excluded
// with a hierarchical rotation + multi-bone-weight velocity bound or refined
// down to timeTolerance with a real distance witness.  Fixed frame samples
// and endpoint linear sweeps are not used as a guarantee.
//
// Status semantics (see task_support/sweep-contract.md for the full contract):
//   Hit         - [intervalLo, intervalHi] brackets the earliest event,
//                 hi-lo <= timeTolerance, and the witness at intervalHi has
//                 certified closed-triangle distance <= delta.  Every time
//                 before intervalLo has been conservatively excluded for all
//                 eligible pairs.
//   Clear       - the whole queried interval is strictly farther than delta
//                 for every eligible pair (conservative certificate).
//   Unresolved  - budget exhaustion, exact tangency or numerically
//                 indistinguishable contact.  intervalLo/intervalHi is the
//                 earliest interval not yet certified; unresolvedPairs lists
//                 the candidate pair set; work counters report actual units.
//                 Unresolved is never a safety proof and never a collision
//                 proof.
//   Invalid     - illegal request/model or overflowing computation.  The
//                 out-reference result passed to SkinSweepQuery is left
//                 untouched so a caller can keep its previous result.
//
// The query is const: it never changes the playback cursor, bone
// FinalTransformation matrices or displayed vertices of the model.

#include "SkeletalModel.h"

#include <glm/glm.hpp>

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace SA
{

enum class SkinSweepStatus
{
	Clear,
	Hit,
	Unresolved,
	Invalid
};

// Inputs.  All times are absolute seconds on the animation timeline
// ([0, Duration / TicksPerSecond]); the interval is never wrapped.
struct SkinSweepRequest
{
	double beginSeconds = 0.0;
	double endSeconds = 0.0;
	double delta = 0.0;                 // positive world/model distance threshold
	double timeTolerance = 0.0;        // maximum Hit bracket width in seconds
	unsigned long long maxWork = 0;   // positive work-unit budget
	unsigned int meshIndex = 0;        // the single mesh to sweep
};

// Actual work performed.  One unit is exactly one of:
//   poseEvaluations             - a full palette + skin evaluation at a new time;
//   boundEvaluations            - one conservative temporal bound for one
//                                 (time interval, candidate pair);
//   triangleDistanceEvaluations - one instantaneous closed-triangle pair
//                                 distance evaluation.
// Cached reuse is not a new evaluation.  total() is the sum enforced against
// maxWork; no loop hides additional evaluations inside one unit.
struct SkinSweepWork
{
	unsigned long long poseEvaluations = 0;
	unsigned long long boundEvaluations = 0;
	unsigned long long triangleDistanceEvaluations = 0;

	unsigned long long total() const
	{
		return poseEvaluations + boundEvaluations + triangleDistanceEvaluations;
	}
};

struct SkinSweepUnresolvedPair
{
	unsigned int pairIndex = 0;     // index into SkinSweepEnumeratePairs output
	unsigned int triangleA = 0;     // triangle ordinal in the index buffer
	unsigned int triangleB = 0;
};

struct SkinSweepResult
{
	SkinSweepStatus status = SkinSweepStatus::Invalid;

	// Hit: earliest-event bracket [intervalLo, intervalHi] (width <= tolerance).
	// Unresolved: earliest remaining interval.
	// Clear: echoes [beginSeconds, endSeconds].
	double intervalLo = 0.0;
	double intervalHi = 0.0;

	// Hit witness: eligible face pair (triangle ordinals, i.e. the face whose
	// indices are pIndices[3*triangle .. +2]).
	unsigned int triangleA = 0;
	unsigned int triangleB = 0;
	unsigned int vertexA[3] = {0u, 0u, 0u}; // original vertex indices of face A
	unsigned int vertexB[3] = {0u, 0u, 0u}; // original vertex indices of face B

	// Barycentric coordinates on the two original triangles, each >= 0 and
	// summing to 1.
	double baryA[3] = {0.0, 0.0, 0.0};
	double baryB[3] = {0.0, 0.0, 0.0};

	// Actual skinned surface points at witnessTime (== intervalHi for Hit).
	double pointA[3] = {0.0, 0.0, 0.0};
	double pointB[3] = {0.0, 0.0, 0.0};
	double witnessTime = 0.0;
	double distance = 0.0; // Euclidean distance between pointA and pointB

	// Unresolved candidate set (empty for Clear/Hit).
	std::vector<SkinSweepUnresolvedPair> unresolvedPairs;

	SkinSweepWork work;
	std::string message;
};

// Primary entry point.  On Invalid returns SkinSweepStatus::Invalid and does
// not modify `out` (callers may retain a previous result).  On any other
// status `out` is completely filled and the same status is returned.
SkinSweepStatus SkinSweepQuery(const SkeletalModel& model,
                               const SkinSweepRequest& request,
                               SkinSweepResult& out);

// Request-based convenience: returns an owned result (status Invalid on bad
// input; no caller-owned result is involved).
SkinSweepResult SkinSweepQuery(const SkeletalModel& model,
                               const SkinSweepRequest& request);

// Positional convenience: returns an owned result (status Invalid on bad
// input; no caller-owned result is involved).
SkinSweepResult SkinSweepQuery(const SkeletalModel& model,
                               double beginSeconds,
                               double endSeconds,
                               double delta,
                               double timeTolerance,
                               unsigned long long maxWork,
                               unsigned int meshIndex = 0);

// Enumerate the eligible unordered triangle pairs for one mesh.  Two triangles
// are eligible iff they share NO original vertex index (coincident coordinates
// with distinct indices do not make them adjacent).  Returns false and fills
// `error` for illegal topology/indices/weights/parameters.
bool SkinSweepEnumeratePairs(const SkeletalModel& model,
                            unsigned int meshIndex,
                            std::vector<std::pair<unsigned int, unsigned int> >& pairs,
                            std::string* error = nullptr);

// Exact-in-double closed-triangle Euclidean distance with closest points and
// barycentric coordinates on both faces.  Covers vertex-face, edge-edge,
// vertex-vertex and coplanar/intersecting cases.  This is the same geometry
// kernel used by the sweep's instantaneous evaluations; tests may cross-check
// it against an independent reference.
struct SkinTriangleClosest
{
	double distance = 0.0;
	double baryA[3] = {0.0, 0.0, 0.0};
	double baryB[3] = {0.0, 0.0, 0.0};
	double pointA[3] = {0.0, 0.0, 0.0};
	double pointB[3] = {0.0, 0.0, 0.0};
};

bool SkinSweepTriangleDistance(const glm::dvec3& a0, const glm::dvec3& a1, const glm::dvec3& a2,
                              const glm::dvec3& b0, const glm::dvec3& b1, const glm::dvec3& b2,
                              SkinTriangleClosest& out);

} // namespace SA

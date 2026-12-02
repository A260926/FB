#include "SkeletalAnimation/SkinSweep.h"

#include "SkeletalAnimation/SkinEval.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>
#include <set>
#include <unordered_map>
#include <vector>

namespace SA
{

namespace
{

using skineval::DMat4;
using skineval::DQuat;
using skineval::DVec3;

// ---------------------------------------------------------------------------
// Small math helpers
// ---------------------------------------------------------------------------

static double Dot3(const DVec3& a, const DVec3& b) { return glm::dot(a, b); }
static DVec3 Cross3(const DVec3& a, const DVec3& b) { return glm::cross(a, b); }
static double Length3(const DVec3& a) { return glm::length(a); }
static double ClampD(double x, double lo, double hi) { return std::max(lo, std::min(hi, x)); }

static bool FiniteD(double x) { return std::isfinite(x); }

static bool FiniteMat4(const glm::mat4& m)
{
	for (int c = 0; c < 4; ++c)
		for (int r = 0; r < 4; ++r)
			if (!std::isfinite(static_cast<double>(m[c][r])))
				return false;
	return true;
}

// A proper rigid transform has orthonormal linear part with positive
// determinant (contract guarantees this; validation rejects violations).
static bool IsProperRigid(const glm::mat4& m)
{
	const double tol = 1e-4;
	DVec3 col0(static_cast<double>(m[0][0]), static_cast<double>(m[0][1]), static_cast<double>(m[0][2]));
	DVec3 col1(static_cast<double>(m[1][0]), static_cast<double>(m[1][1]), static_cast<double>(m[1][2]));
	DVec3 col2(static_cast<double>(m[2][0]), static_cast<double>(m[2][1]), static_cast<double>(m[2][2]));
	if (std::fabs(Length3(col0) - 1.0) > tol) return false;
	if (std::fabs(Length3(col1) - 1.0) > tol) return false;
	if (std::fabs(Length3(col2) - 1.0) > tol) return false;
	if (std::fabs(Dot3(col0, col1)) > tol) return false;
	if (std::fabs(Dot3(col0, col2)) > tol) return false;
	if (std::fabs(Dot3(col1, col2)) > tol) return false;
	const double det = Dot3(col0, Cross3(col1, col2));
	return det > 1.0 - tol;
}

// ---------------------------------------------------------------------------
// Closed-triangle distance kernel (double).
//
// The minimum distance between two closed triangles is attained by one of the
// complete feature combinations enumerated below:
//   * every vertex of A against triangle B (vertex-face / vertex-edge /
//     vertex-vertex), and symmetrically;
//   * all 9 edge-edge pairs;
//   * all 6 edges against the other triangle via a segment-triangle test,
//     which supplies the zero witness when an edge pierces a face interior
//     (the case vertex/edge-edge enumeration alone can miss).
// Degenerate (momentarily collapsed) triangles are handled by reducing the
// point-triangle query to its three edge segments.
// ---------------------------------------------------------------------------

struct PointTriResult
{
	DVec3 point;
	double b0, b1, b2; // barycentric w.r.t. (a, b, c)
};

// Closest point on segment [a,b] to p.
static PointTriResult ClosestPointSegmentGeneric(const DVec3& p, const DVec3& a, const DVec3& b)
{
	const DVec3 ab = b - a;
	const double len2 = Dot3(ab, ab);
	double t = 0.0;
	if (len2 > 1e-300)
		t = ClampD(Dot3(p - a, ab) / len2, 0.0, 1.0);
	const DVec3 q = a + ab * t;
	// Barycentric on the segment expressed as a degenerate triangle edge is
	// provided by the caller; here just return the point with (1-t, t).
	PointTriResult r;
	r.point = q;
	r.b0 = 1.0 - t;
	r.b1 = t;
	r.b2 = 0.0;
	return r;
}

static PointTriResult ClosestPointTriangleRobust(const DVec3& p, const DVec3& a,
                                                const DVec3& b, const DVec3& c)
{
	const DVec3 ab = b - a;
	const DVec3 ac = c - a;
	const DVec3 areaCross = Cross3(ab, ac);
	const double area2 = Dot3(areaCross, areaCross);
	const double scale2 = std::max(1.0, std::max(Dot3(ab, ab), Dot3(ac, ac)));

	// Degenerate triangle: closest point lies on one of its three edges.
	if (!(area2 > 1e-24 * scale2))
	{
		const DVec3 tv[3] = {a, b, c};
		const int edges[3][2] = {{0, 1}, {1, 2}, {2, 0}};
		PointTriResult best;
		best.point = a;
		best.b0 = 1.0; best.b1 = 0.0; best.b2 = 0.0;
		double bestD2 = std::numeric_limits<double>::infinity();
		for (int e = 0; e < 3; ++e)
		{
			const PointTriResult q = ClosestPointSegmentGeneric(p, tv[edges[e][0]], tv[edges[e][1]]);
			const double d2 = Dot3(p - q.point, p - q.point);
			if (d2 < bestD2)
			{
				bestD2 = d2;
				best.point = q.point;
				best.b0 = best.b1 = best.b2 = 0.0;
				// q.b0/q.b1 are weights on the two edge endpoints in order.
				const double w0 = q.b0, w1 = q.b1;
				if (edges[e][0] == 0) best.b0 = w0;
				if (edges[e][0] == 1) best.b1 = w0;
				if (edges[e][0] == 2) best.b2 = w0;
				if (edges[e][1] == 0) best.b0 = w1;
				if (edges[e][1] == 1) best.b1 = w1;
				if (edges[e][1] == 2) best.b2 = w1;
			}
		}
		// Renormalize defensively.
		const double sum = best.b0 + best.b1 + best.b2;
		if (sum > 1e-300) { best.b0 /= sum; best.b1 /= sum; best.b2 /= sum; }
		return best;
	}

	// Ericson, Real-Time Collision Detection, closest point on triangle.
	const DVec3 ap = p - a;
	const double d1 = Dot3(ab, ap);
	const double d2 = Dot3(ac, ap);
	if (d1 <= 0.0 && d2 <= 0.0)
		return PointTriResult{a, 1.0, 0.0, 0.0};

	const DVec3 bp = p - b;
	const double d3 = Dot3(ab, bp);
	const double d4 = Dot3(ac, bp);
	if (d3 >= 0.0 && d4 <= d3)
		return PointTriResult{b, 0.0, 1.0, 0.0};

	const double vc = d1 * d4 - d3 * d2;
	if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0)
	{
		const double v = d1 / (d1 - d3);
		return PointTriResult{a + ab * v, 1.0 - v, v, 0.0};
	}

	const DVec3 cp = p - c;
	const double d5 = Dot3(ab, cp);
	const double d6 = Dot3(ac, cp);
	if (d6 >= 0.0 && d5 <= d6)
		return PointTriResult{c, 0.0, 0.0, 1.0};

	const double vb = d5 * d2 - d1 * d6;
	if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0)
	{
		const double w = d2 / (d2 - d6);
		return PointTriResult{a + ac * w, 1.0 - w, 0.0, w};
	}

	const double va = d3 * d6 - d5 * d4;
	if (va <= 0.0 && (d4 - d3) >= 0.0 && (d5 - d6) >= 0.0)
	{
		const double w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
		return PointTriResult{b + (c - b) * w, 0.0, 1.0 - w, w};
	}

	const double denom = 1.0 / (va + vb + vc);
	const double v = vb * denom;
	const double w = vc * denom;
	return PointTriResult{a + ab * v + ac * w, 1.0 - v - w, v, w};
}

struct SegSegResult
{
	DVec3 c1, c2;
	double s, t;
	double dist2;
};

// Closest points between two segments (Ericson).  Handles zero-length
// segments and near-parallel cases.
static SegSegResult ClosestSegments(const DVec3& p1, const DVec3& p2,
                                    const DVec3& q1, const DVec3& q2)
{
	const DVec3 d1 = p2 - p1;
	const DVec3 d2 = q2 - q1;
	const DVec3 r = p1 - q1;
	const double a = Dot3(d1, d1);
	const double e = Dot3(d2, d2);
	const double f = Dot3(d2, r);

	double s = 0.0, t = 0.0;
	const double kEps = 1e-300;

	if (a <= kEps && e <= kEps)
	{
		s = 0.0; t = 0.0;
	}
	else if (a <= kEps)
	{
		s = 0.0;
		t = ClampD(f / e, 0.0, 1.0);
	}
	else
	{
		const double c = Dot3(d1, r);
		if (e <= kEps)
		{
			t = 0.0;
			s = ClampD(-c / a, 0.0, 1.0);
		}
		else
		{
			const double b = Dot3(d1, d2);
			const double denom = a * e - b * b;
			if (denom > 1e-24 * std::max(1.0, a * e))
				s = ClampD((b * f - c * e) / denom, 0.0, 1.0);
			else
				s = 0.0;

			t = (b * s + f) / e;
			if (t < 0.0)
			{
				t = 0.0;
				s = ClampD(-c / a, 0.0, 1.0);
			}
			else if (t > 1.0)
			{
				t = 1.0;
				s = ClampD((b - c) / a, 0.0, 1.0);
			}
		}
	}

	const DVec3 c1 = p1 + d1 * s;
	const DVec3 c2 = q1 + d2 * t;
	return SegSegResult{c1, c2, s, t, Dot3(c1 - c2, c1 - c2)};
}

// Moller-Trumbore segment vs triangle.  Only used to emit a zero-ish witness
// for an edge piercing a face interior; tolerance is tight and the candidate
// distance is afterwards recomputed from barycentric points.
static bool SegmentTriangleHit(const DVec3& s0, const DVec3& s1,
                              const DVec3& t0, const DVec3& t1, const DVec3& t2,
                              double& outT, double& outU, double& outV)
{
	const DVec3 e1 = t1 - t0;
	const DVec3 e2 = t2 - t0;
	const DVec3 dir = s1 - s0;
	const DVec3 pvec = Cross3(dir, e2);
	const double det = Dot3(e1, pvec);
	const double detScale = std::max(1.0, std::max(Dot3(e1, e1), Dot3(e2, e2)) * Dot3(dir, dir));
	if (std::fabs(det) <= 1e-18 * detScale)
		return false; // parallel/coplanar: covered by vertex/edge candidates

	const double invDet = 1.0 / det;
	const DVec3 tvec = s0 - t0;
	const double u = Dot3(tvec, pvec) * invDet;
	const DVec3 qvec = Cross3(tvec, e1);
	const double v = Dot3(dir, qvec) * invDet;
	const double hitT = Dot3(e2, qvec) * invDet;

	const double kTol = 1e-10;
	if (u < -kTol || u > 1.0 + kTol) return false;
	if (v < -kTol || u + v > 1.0 + kTol) return false;
	if (hitT < -kTol || hitT > 1.0 + kTol) return false;

	outT = ClampD(hitT, 0.0, 1.0);
	outU = ClampD(u, 0.0, 1.0);
	outV = ClampD(v, 0.0, 1.0 - outU);
	return true;
}

struct DistanceKernelResult
{
	SkinTriangleClosest closest;
	double errorBound; // conservative absolute bound on the distance roundoff
};

static DVec3 BaryPoint(const DVec3 v[3], const double b[3])
{
	return v[0] * b[0] + v[1] * b[1] + v[2] * b[2];
}

static DistanceKernelResult ComputeTriangleDistance(const DVec3& a0, const DVec3& a1, const DVec3& a2,
                                                   const DVec3& b0, const DVec3& b1, const DVec3& b2)
{
	const DVec3 A[3] = {a0, a1, a2};
	const DVec3 B[3] = {b0, b1, b2};

	double bestD = std::numeric_limits<double>::infinity();
	double bestBA[3] = {1.0, 0.0, 0.0};
	double bestBB[3] = {1.0, 0.0, 0.0};

	auto consider = [&](const double ba[3], const double bb[3])
	{
		DVec3 pa = BaryPoint(A, ba);
		DVec3 pb = BaryPoint(B, bb);
		const double d = Length3(pa - pb);
		if (FiniteD(d) && d < bestD)
		{
			bestD = d;
			for (int i = 0; i < 3; ++i) { bestBA[i] = ba[i]; bestBB[i] = bb[i]; }
		}
	};

	// 1) Each vertex of A against B, and each vertex of B against A.
	for (int i = 0; i < 3; ++i)
	{
		const PointTriResult q = ClosestPointTriangleRobust(A[i], B[0], B[1], B[2]);
		double ba[3] = {0, 0, 0}; ba[i] = 1.0;
		const double bb[3] = {q.b0, q.b1, q.b2};
		consider(ba, bb);
	}
	for (int i = 0; i < 3; ++i)
	{
		const PointTriResult q = ClosestPointTriangleRobust(B[i], A[0], A[1], A[2]);
		const double ba[3] = {q.b0, q.b1, q.b2};
		double bb[3] = {0, 0, 0}; bb[i] = 1.0;
		consider(ba, bb);
	}

	// 2) All nine edge-edge pairs.  Edge e of a triangle is (e, (e+1)%3).
	for (int ea = 0; ea < 3; ++ea)
	{
		const int ai0 = ea, ai1 = (ea + 1) % 3;
		for (int eb = 0; eb < 3; ++eb)
		{
			const int bi0 = eb, bi1 = (eb + 1) % 3;
			const SegSegResult ss = ClosestSegments(A[ai0], A[ai1], B[bi0], B[bi1]);
			double ba[3] = {0, 0, 0};
			ba[ai0] = 1.0 - ss.s;
			ba[ai1] = ss.s;
			double bb[3] = {0, 0, 0};
			bb[bi0] = 1.0 - ss.t;
			bb[bi1] = ss.t;
			consider(ba, bb);
		}
	}

	// 3) Edge piercing the other face interior -> contact witness at distance 0.
	for (int ea = 0; ea < 3; ++ea)
	{
		const int ai0 = ea, ai1 = (ea + 1) % 3;
		double t, u, v;
		if (SegmentTriangleHit(A[ai0], A[ai1], B[0], B[1], B[2], t, u, v))
		{
			double ba[3] = {0, 0, 0};
			ba[ai0] = 1.0 - t;
			ba[ai1] = t;
			const double bb[3] = {1.0 - u - v, u, v};
			consider(ba, bb);
		}
	}
	for (int eb = 0; eb < 3; ++eb)
	{
		const int bi0 = eb, bi1 = (eb + 1) % 3;
		double t, u, v;
		if (SegmentTriangleHit(B[bi0], B[bi1], A[0], A[1], A[2], t, u, v))
		{
			const double ba[3] = {1.0 - u - v, u, v};
			double bb[3] = {0, 0, 0};
			bb[bi0] = 1.0 - t;
			bb[bi1] = t;
			consider(ba, bb);
		}
	}

	if (!FiniteD(bestD))
	{
		// Extremely defensive fallback: vertex-vertex minimum.
		bestD = std::numeric_limits<double>::infinity();
		for (int i = 0; i < 3; ++i)
			for (int j = 0; j < 3; ++j)
			{
				const double d = Length3(A[i] - B[j]);
				if (d < bestD)
				{
					bestD = d;
					for (int k = 0; k < 3; ++k) { bestBA[k] = 0; bestBB[k] = 0; }
					bestBA[i] = 1.0; bestBB[j] = 1.0;
				}
			}
	}

	SkinTriangleClosest out;
	for (int i = 0; i < 3; ++i) { out.baryA[i] = bestBA[i]; out.baryB[i] = bestBB[i]; }
	const DVec3 pa = BaryPoint(A, out.baryA);
	const DVec3 pb = BaryPoint(B, out.baryB);
	for (int i = 0; i < 3; ++i)
	{
		out.pointA[i] = pa[i];
		out.pointB[i] = pb[i];
	}
	out.distance = Length3(pa - pb);

	double scale = 1.0;
	for (int i = 0; i < 3; ++i)
	{
		scale = std::max(scale, std::fabs(A[i][0])); scale = std::max(scale, std::fabs(A[i][1]));
		scale = std::max(scale, std::fabs(A[i][2]));
		scale = std::max(scale, std::fabs(B[i][0])); scale = std::max(scale, std::fabs(B[i][1]));
		scale = std::max(scale, std::fabs(B[i][2]));
	}
	// Conservative roundoff bound for double matrix/geometry arithmetic at
	// this coordinate scale; far below the 1e-4 fixture margins.
	const double errorBound = 1e-10 * (1.0 + scale) + 1e-12;

	DistanceKernelResult result;
	result.closest = out;
	result.errorBound = errorBound;
	return result;
}

} // anonymous namespace

// ---------------------------------------------------------------------------
// Public geometry entry point
// ---------------------------------------------------------------------------

bool SkinSweepTriangleDistance(const glm::dvec3& a0, const glm::dvec3& a1, const glm::dvec3& a2,
                              const glm::dvec3& b0, const glm::dvec3& b1, const glm::dvec3& b2,
                              SkinTriangleClosest& out)
{
	const DistanceKernelResult r = ComputeTriangleDistance(a0, a1, a2, b0, b1, b2);
	out = r.closest;
	return true;
}

// ---------------------------------------------------------------------------
// Validation, pair enumeration and temporal velocity envelopes
// ---------------------------------------------------------------------------

namespace
{

struct EligiblePair
{
	unsigned int triA; // triangle ordinal in pIndices
	unsigned int triB;
};

struct WeightRef
{
	unsigned int boneIndex;
	double weight;
};

struct SpeedSegment
{
	double t0 = 0.0; // seconds
	double t1 = 0.0;
	double angularSpeed = 0.0; // rad/s of the local rotation
	double translationSpeed = 0.0; // units/s of the local translation
};

struct LinkEnvelope
{
	double translationMax = 0.0; // max |local translation| over time
	std::vector<SpeedSegment> segments;
};

struct BoneEnvelope
{
	std::vector<unsigned int> chain; // root .. this bone, storage indices
	std::vector<LinkEnvelope> links; // parallel to chain
	double offsetTranslation = 0.0; // |OffsetMatrix translation|
};

struct SweepData
{
	const SkeletalModel* model = nullptr;
	unsigned int meshIndex = 0;
	const sAnimatedMesh* mesh = nullptr;
	double ticksPerSecond = 1.0;
	double durationSeconds = 0.0;

	std::vector<EligiblePair> pairs;
	std::vector<std::vector<WeightRef> > vertexWeights; // per original vertex
	std::vector<BoneEnvelope> boneEnvelopes;           // per bone storage index
};

static bool EnumeratePairsForMesh(const sAnimatedMesh& mesh, std::vector<EligiblePair>& pairs,
                                 std::string* error)
{
	pairs.clear();
	if (mesh.pIndices == nullptr || mesh.NumIndices < 3 || (mesh.NumIndices % 3u) != 0u)
	{
		if (error) *error = "mesh has no indexed triangle list (NumIndices must be a positive multiple of 3)";
		return false;
	}
	const unsigned int triCount = mesh.NumIndices / 3u;
	if (triCount == 0)
	{
		if (error) *error = "mesh contains no triangles";
		return false;
	}

	std::vector<std::set<unsigned int> > triVertices(triCount);
	for (unsigned int t = 0; t < triCount; ++t)
	{
		for (int k = 0; k < 3; ++k)
		{
			const unsigned int idx = mesh.pIndices[3u * t + k];
			if (idx >= mesh.NumVertices)
			{
				if (error) *error = "triangle index out of vertex range";
				return false;
			}
			triVertices[t].insert(idx);
		}
		// Bind-pose nondegeneracy (intermediate degeneracy is allowed).
		const DVec3 p0 = skineval::PromoteVec3(mesh.pVertices[mesh.pIndices[3u * t + 0]]);
		const DVec3 p1 = skineval::PromoteVec3(mesh.pVertices[mesh.pIndices[3u * t + 1]]);
		const DVec3 p2 = skineval::PromoteVec3(mesh.pVertices[mesh.pIndices[3u * t + 2]]);
		const DVec3 e1 = p1 - p0, e2 = p2 - p0;
		const DVec3 n = Cross3(e1, e2);
		const double area2 = Dot3(n, n);
		const double scale2 = std::max(1.0, std::max(Dot3(e1, e1), Dot3(e2, e2)));
		if (!(area2 > 1e-20 * scale2))
		{
			if (error) *error = "a bind-pose triangle is degenerate";
			return false;
		}
	}

	for (unsigned int a = 0; a < triCount; ++a)
	{
		for (unsigned int b = a + 1; b < triCount; ++b)
		{
			bool sharesVertex = false;
			for (unsigned int idx : triVertices[a])
			{
				if (triVertices[b].count(idx) != 0) { sharesVertex = true; break; }
			}
			if (!sharesVertex)
				pairs.push_back(EligiblePair{a, b});
		}
	}
	return true;
}

static bool BuildEnvelopes(const SkeletalModel& model, SweepData& data, std::string* error)
{
	const sSkeleton& skeleton = model.GetSkeleton();
	const sAnimation& anim = model.GetAnimation();
	const size_t boneCount = skeleton.Bones.size();
	data.boneEnvelopes.assign(boneCount, BoneEnvelope());

	// Parent map from the root tree traversal.
	std::vector<int> parent(boneCount, -1);
	std::vector<unsigned int> order;
	order.reserve(boneCount);
	std::vector<unsigned int> stack;
	stack.push_back(0);
	while (!stack.empty())
	{
		const unsigned int bi = stack.back();
		stack.pop_back();
		order.push_back(bi);
		const sBone& bone = skeleton.Bones[bi];
		for (unsigned int c = 0; c < bone.NumChildren; ++c)
		{
			const unsigned int ci = bone.pChildren[c];
			if (ci >= boneCount) { if (error) *error = "bone child index out of range"; return false; }
			if (parent[ci] != -1) { if (error) *error = "skeleton tree has a node with two parents"; return false; }
			parent[ci] = static_cast<int>(bi);
			stack.push_back(ci);
		}
	}
	if (order.size() != boneCount)
	{
		if (error) *error = "not all bones are reachable from bone 0 in one rooted tree";
		return false;
	}

	const double tps = static_cast<double>(anim.TicksPerSecond);
	for (unsigned int bi = 0; bi < boneCount; ++bi)
	{
		BoneEnvelope& env = data.boneEnvelopes[bi];
		const sBone& bone = skeleton.Bones[bi];

		env.offsetTranslation = std::sqrt(
			static_cast<double>(bone.OffsetMatrix[3][0]) * bone.OffsetMatrix[3][0] +
			static_cast<double>(bone.OffsetMatrix[3][1]) * bone.OffsetMatrix[3][1] +
			static_cast<double>(bone.OffsetMatrix[3][2]) * bone.OffsetMatrix[3][2]);

		// Chain root..bi.
		std::vector<unsigned int> rev;
		for (int cur = static_cast<int>(bi); cur != -1; cur = parent[cur])
			rev.push_back(static_cast<unsigned int>(cur));
		std::reverse(rev.begin(), rev.end());
		env.chain = rev;
		env.links.resize(rev.size());

		for (size_t k = 0; k < rev.size(); ++k)
		{
			const sBone& linkBone = skeleton.Bones[rev[k]];
			LinkEnvelope& le = env.links[k];
			const sNodeAnimation* track = FindNodeAnim(anim, linkBone.Name);

			if (track == nullptr)
			{
				le.translationMax = std::sqrt(
					static_cast<double>(linkBone.NodeTransform[3][0]) * linkBone.NodeTransform[3][0] +
					static_cast<double>(linkBone.NodeTransform[3][1]) * linkBone.NodeTransform[3][1] +
					static_cast<double>(linkBone.NodeTransform[3][2]) * linkBone.NodeTransform[3][2]);
				continue;
			}

			// Translation envelope: linear segments, speed = |delta p| / seconds.
			const std::vector<sNodeAnimationKey<glm::vec3> >& pk = track->PositionKeys;
			for (const auto& key : pk)
			{
				const DVec3 p = skineval::PromoteVec3(key.Value);
				le.translationMax = std::max(le.translationMax, Length3(p));
			}
			for (unsigned int i = 0; i + 1 < pk.size(); ++i)
			{
				const double t0 = static_cast<double>(pk[i].Time) / tps;
				const double t1 = static_cast<double>(pk[i + 1].Time) / tps;
				const double secSpan = t1 - t0;
				if (!(secSpan > 0.0)) { if (error) *error = "position key times are not strictly increasing"; return false; }
				const DVec3 dp = skineval::PromoteVec3(pk[i + 1].Value) - skineval::PromoteVec3(pk[i].Value);
				SpeedSegment seg;
				seg.t0 = t0; seg.t1 = t1;
				seg.translationSpeed = Length3(dp) / secSpan;
				le.segments.push_back(seg);
			}

			// Rotation envelope: each shortest-arc SLERP segment rotates at a
			// constant angular speed = (2 * acos(|dot|)) / seconds.
			const std::vector<sNodeAnimationKey<glm::quat> >& rk = track->RotationKeys;
			for (unsigned int i = 0; i + 1 < rk.size(); ++i)
			{
				DQuat q0 = skineval::NormalizeQuat(skineval::PromoteQuat(rk[i].Value));
				DQuat q1 = skineval::NormalizeQuat(skineval::PromoteQuat(rk[i + 1].Value));
				double dot = q0.w * q1.w + q0.x * q1.x + q0.y * q1.y + q0.z * q1.z;
				dot = std::fabs(dot); // shortest hemisphere per segment
				dot = ClampD(dot, -1.0, 1.0);
				const double rotationAngle = 2.0 * std::acos(dot);
				const double t0 = static_cast<double>(rk[i].Time) / tps;
				const double t1 = static_cast<double>(rk[i + 1].Time) / tps;
				const double secSpan = t1 - t0;
				if (!(secSpan > 0.0)) { if (error) *error = "rotation key times are not strictly increasing"; return false; }
				SpeedSegment seg;
				seg.t0 = t0; seg.t1 = t1;
				seg.angularSpeed = rotationAngle / secSpan;
				// Translation and rotation key boundaries may differ; the two
				// kinds of segments are stored together with the other speed
				// left at zero, and the interval query takes the separate max
				// of each kind over overlapping segments.
				le.segments.push_back(seg);
			}
		}
	}

	// Non-finite speeds mean overflowing/illegal computation.
	for (const BoneEnvelope& be : data.boneEnvelopes)
		for (const LinkEnvelope& le : be.links)
			for (const SpeedSegment& s : le.segments)
				if (!FiniteD(s.angularSpeed) || !FiniteD(s.translationSpeed) ||
				        s.angularSpeed > 1e12 || s.translationSpeed > 1e12)
				{
					if (error) *error = "temporal velocity bound overflowed";
					return false;
				}
	return true;
}

static bool ValidateAndBuild(const SkeletalModel& model, const SkinSweepRequest& req,
                            SweepData& data, std::string* error)
{
	if (req.maxWork == 0) { if (error) *error = "maxWork must be positive"; return false; }
	if (!FiniteD(req.beginSeconds) || !FiniteD(req.endSeconds) ||
	    !FiniteD(req.delta) || !FiniteD(req.timeTolerance))
	{ if (error) *error = "query parameters must be finite"; return false; }
	if (req.delta <= 0.0) { if (error) *error = "delta must be positive"; return false; }
	if (req.timeTolerance <= 0.0) { if (error) *error = "timeTolerance must be positive"; return false; }
	if (req.endSeconds < req.beginSeconds) { if (error) *error = "endSeconds precedes beginSeconds"; return false; }

	const sSkeleton& skeleton = model.GetSkeleton();
	if (skeleton.Bones.empty()) { if (error) *error = "model has no skeleton bones"; return false; }
	if (model.GetNumMeshes() == 0 || req.meshIndex >= model.GetNumMeshes())
	{ if (error) *error = "meshIndex is out of range"; return false; }

	const sAnimatedMesh& mesh = model.GetMesh(req.meshIndex);
	data.model = &model;
	data.meshIndex = req.meshIndex;
	data.mesh = &mesh;
	if (mesh.NumVertices == 0 || mesh.pVertices == nullptr)
	{ if (error) *error = "mesh has no vertices"; return false; }

	const sAnimation& anim = model.GetAnimation();
	if (!(anim.TicksPerSecond > 0.0f) || !std::isfinite(anim.TicksPerSecond) ||
	    !(anim.Duration > 0.0f) || !std::isfinite(anim.Duration))
	{ if (error) *error = "animation TicksPerSecond/Duration must be positive finite"; return false; }
	data.ticksPerSecond = static_cast<double>(anim.TicksPerSecond);
	data.durationSeconds = static_cast<double>(anim.Duration) / data.ticksPerSecond;

	const double epsT = 1e-9 * std::max(1.0, data.durationSeconds);
	if (req.beginSeconds < -epsT || req.endSeconds > data.durationSeconds + epsT)
	{ if (error) *error = "query interval lies outside [0, Duration/TicksPerSecond]"; return false; }
	if (req.endSeconds - req.beginSeconds > 10.0 + 1e-9)
	{ if (error) *error = "query interval length exceeds the supported 10 seconds"; return false; }

	if (!FiniteMat4(model.GetGlobalInverseTransform()) || !IsProperRigid(model.GetGlobalInverseTransform()))
	{ if (error) *error = "globalInverse is not a finite proper rigid transform"; return false; }

	std::set<std::string> boneNames;
	for (unsigned int bi = 0; bi < skeleton.Bones.size(); ++bi)
	{
		const sBone& bone = skeleton.Bones[bi];
		if (bone.Name.empty() || !boneNames.insert(bone.Name).second)
		{ if (error) *error = "bone names must be nonempty and unique"; return false; }
		if (!FiniteMat4(bone.NodeTransform) || !IsProperRigid(bone.NodeTransform) ||
		    !FiniteMat4(bone.OffsetMatrix) || !IsProperRigid(bone.OffsetMatrix))
		{ if (error) *error = "bone NodeTransform/OffsetMatrix must be finite proper rigid"; return false; }
		if (bone.NumChildren > 0 && bone.pChildren == nullptr)
		{ if (error) *error = "bone child array is missing"; return false; }
		if (bone.NumWeights > 0 && bone.pWeights == nullptr)
		{ if (error) *error = "bone weight array is missing"; return false; }
		for (unsigned int wi = 0; wi < bone.NumWeights; ++wi)
		{
			const sWeight& w = bone.pWeights[wi];
			if (w.VertexID >= mesh.NumVertices) { if (error) *error = "weight references unknown vertex"; return false; }
			if (!std::isfinite(w.Weight) || w.Weight < 0.0f) { if (error) *error = "weight must be finite and nonnegative"; return false; }
		}
	}

	std::set<std::string> trackNames;
	for (const sNodeAnimation& track : anim.NodeAnimations)
	{
		if (!trackNames.insert(track.Name).second) { if (error) *error = "animation channel names must be unique"; return false; }
		if (Skeleton_FindBoneIndex(skeleton, track.Name) == static_cast<unsigned int>(-1))
		{ if (error) *error = "animation channel has no matching bone"; return false; }
		if (track.PositionKeys.empty() || track.RotationKeys.empty())
		{ if (error) *error = "animation channel needs nonempty position and rotation keys"; return false; }
		for (const auto& k : track.PositionKeys)
			if (!std::isfinite(k.Time) || !std::isfinite(k.Value.x) || !std::isfinite(k.Value.y) || !std::isfinite(k.Value.z))
			{ if (error) *error = "non-finite position key"; return false; }
		for (const auto& k : track.RotationKeys)
			if (!std::isfinite(k.Time) || !std::isfinite(k.Value.w) || !std::isfinite(k.Value.x) ||
			    !std::isfinite(k.Value.y) || !std::isfinite(k.Value.z))
			{ if (error) *error = "non-finite rotation key"; return false; }
		for (size_t i = 1; i < track.PositionKeys.size(); ++i)
			if (!(track.PositionKeys[i].Time > track.PositionKeys[i - 1].Time))
			{ if (error) *error = "position key times must strictly increase"; return false; }
		for (size_t i = 1; i < track.RotationKeys.size(); ++i)
			if (!(track.RotationKeys[i].Time > track.RotationKeys[i - 1].Time))
			{ if (error) *error = "rotation key times must strictly increase"; return false; }
	}

	data.vertexWeights.assign(mesh.NumVertices, std::vector<WeightRef>());
	for (unsigned int bi = 0; bi < skeleton.Bones.size(); ++bi)
	{
		const sBone& bone = skeleton.Bones[bi];
		for (unsigned int wi = 0; wi < bone.NumWeights; ++wi)
		{
			const sWeight& w = bone.pWeights[wi];
			if (w.Weight > 0.0f)
				data.vertexWeights[w.VertexID].push_back(WeightRef{bi, static_cast<double>(w.Weight)});
		}
	}
	for (unsigned int v = 0; v < mesh.NumVertices; ++v)
	{
		double sum = 0.0;
		for (const WeightRef& wr : data.vertexWeights[v]) sum += wr.weight;
		if (!(sum > 0.0) || std::fabs(sum - 1.0) > 1e-3)
		{ if (error) *error = "vertex weights must be nonnegative and sum to 1"; return false; }
	}

	if (!EnumeratePairsForMesh(mesh, data.pairs, error))
		return false;
	if (!BuildEnvelopes(model, data, error))
		return false;

	return true;
}

// ---------------------------------------------------------------------------
// Work budget and the adaptive time-ordered sweep
// ---------------------------------------------------------------------------

enum class NodeOutcome
{
	Clear,
	Hit,
	Unresolved
};

struct NodeResult
{
	NodeOutcome outcome = NodeOutcome::Clear;
	double lo = 0.0;
	double hi = 0.0;
	unsigned int pairIndex = 0;
	SkinTriangleClosest witness;
	std::vector<unsigned int> pendingPairs;
	std::string reason;
};

struct PoseData
{
	std::vector<DMat4> palette;
	std::vector<DVec3> vertices;
};

struct DistanceCacheEntry
{
	SkinTriangleClosest closest;
	double errorBound = 0.0;
};

class SweepSolver
{
public:
	SweepSolver(const SkinSweepRequest& request, const SweepData& data)
		: req_(request), data_(data), budget_(request.maxWork) {}

	SkinSweepStatus Run(SkinSweepResult& out)
	{
		out = SkinSweepResult();
		out.work = SkinSweepWork();

		// Initial pose at the left endpoint: an event already present at
		// begin is reported as the zero-width earliest bracket.
		{
			const PoseData* pose = GetPose(req_.beginSeconds);
			if (pose == nullptr)
				return FinishUnresolved(out, req_.beginSeconds, req_.endSeconds, AllPairs(),
				                         "work budget exhausted at initial pose");

			const unsigned int P = static_cast<unsigned int>(data_.pairs.size());
			for (unsigned int p = 0; p < P; ++p)
			{
				DistanceCacheEntry dc;
				if (!GetDistance(req_.beginSeconds, p, dc))
					return FinishUnresolved(out, req_.beginSeconds, req_.endSeconds, AllPairs(),
					                         "work budget exhausted at initial distance evaluation");
				if (CertifiedContact(dc))
				{
					FillHit(out, p, req_.beginSeconds, req_.beginSeconds, dc.closest);
					out.message = "initial pose is within delta";
					return SkinSweepStatus::Hit;
				}
			}
		}

		NodeResult root;
		const NodeOutcome oc = SweepNode(req_.beginSeconds, req_.endSeconds, 0, root);
		CopyWork(out);

		if (oc == NodeOutcome::Hit)
		{
			FillHit(out, root.pairIndex, root.lo, root.hi, root.witness);
			out.message = "earliest event bracketed within timeTolerance";
			return SkinSweepStatus::Hit;
		}
		if (oc == NodeOutcome::Unresolved)
		{
			FillUnresolved(root, out);
			return SkinSweepStatus::Unresolved;
		}

		out.status = SkinSweepStatus::Clear;
		out.intervalLo = req_.beginSeconds;
		out.intervalHi = req_.endSeconds;
		out.message = "every eligible pair is strictly farther than delta over the interval";
		return SkinSweepStatus::Clear;
	}

private:
	struct Budget
	{
		unsigned long long limit;
		unsigned long long pose = 0, bound = 0, dist = 0;
		explicit Budget(unsigned long long l) : limit(l) {}
		bool charge(unsigned kind)
		{
			const unsigned long long used = pose + bound + dist;
			if (used >= limit) return false;
			if (kind == 0) ++pose;
			else if (kind == 1) ++bound;
			else ++dist;
			return true;
		}
	};

	static constexpr unsigned kKindPose = 0;
	static constexpr unsigned kKindBound = 1;
	static constexpr unsigned kKindDist = 2;
	static constexpr int kMaxDepth = 80;
	static constexpr double kMinWidth = 1e-13; // numerical floor for tangency decisions
	static constexpr unsigned long long kMaxNodes = 400000;

	SkinSweepRequest req_;
	const SweepData& data_;
	Budget budget_;
	unsigned long long nodes_ = 0;

	std::map<double, PoseData> poseCache_;
	std::map<std::pair<double, unsigned int>, DistanceCacheEntry> distCache_;

	std::vector<unsigned int> AllPairs() const
	{
		std::vector<unsigned int> v;
		for (unsigned int i = 0; i < data_.pairs.size(); ++i) v.push_back(i);
		return v;
	}

	void CopyWork(SkinSweepResult& out) const
	{
		out.work.poseEvaluations = budget_.pose;
		out.work.boundEvaluations = budget_.bound;
		out.work.triangleDistanceEvaluations = budget_.dist;
	}

	// A witness certifies the true distance as <= delta only when the
	// conservative upper bound (computed distance + roundoff allowance) is.
	bool CertifiedContact(const DistanceCacheEntry& dc) const
	{
		return dc.closest.distance + dc.errorBound <= req_.delta;
	}

	const PoseData* GetPose(double seconds)
	{
		auto it = poseCache_.find(seconds);
		if (it != poseCache_.end())
			return &it->second;
		if (!budget_.charge(kKindPose))
			return nullptr;

		PoseData pose;
		const double tickTime = seconds * data_.ticksPerSecond;
		skineval::BuildPalette(*data_.model, tickTime, pose.palette);
		skineval::SkinMeshPositions(*data_.model, data_.meshIndex, pose.palette, pose.vertices);

		auto inserted = poseCache_.emplace(seconds, std::move(pose));
		return &inserted.first->second;
	}

	bool GetDistance(double seconds, unsigned int pairIndex, DistanceCacheEntry& out)
	{
		const auto key = std::make_pair(seconds, pairIndex);
		auto it = distCache_.find(key);
		if (it != distCache_.end())
		{
			out = it->second;
			return true;
		}
		if (!budget_.charge(kKindDist))
			return false;

		const PoseData* pose = GetPose(seconds);
		if (pose == nullptr)
			return false; // pose charge failure already counted? GetPose charges itself; if it fails here the pose unit was not taken.

		const EligiblePair& pr = data_.pairs[pairIndex];
		const sAnimatedMesh& mesh = *data_.mesh;
		const unsigned int ta = pr.triA, tb = pr.triB;

		const DVec3 A[3] = {
			pose->vertices[mesh.pIndices[3u * ta + 0]],
			pose->vertices[mesh.pIndices[3u * ta + 1]],
			pose->vertices[mesh.pIndices[3u * ta + 2]]
		};
		const DVec3 B[3] = {
			pose->vertices[mesh.pIndices[3u * tb + 0]],
			pose->vertices[mesh.pIndices[3u * tb + 1]],
			pose->vertices[mesh.pIndices[3u * tb + 2]]
		};

		const DistanceKernelResult kr = ComputeTriangleDistance(A[0], A[1], A[2], B[0], B[1], B[2]);
		DistanceCacheEntry entry;
		entry.closest = kr.closest;
		entry.errorBound = kr.errorBound;
		distCache_.emplace(key, entry);
		out = entry;
		return true;
	}

	// Conservative speed bound (units/second) of a material point of the given
	// original vertex over [a,b], crossing the full parent chain and all
	// weights that touch the vertex.
	double VertexSpeedBound(unsigned int vertexId, double a, double b) const
	{
		double speed = 0.0;
		for (const WeightRef& wr : data_.vertexWeights[vertexId])
		{
			const BoneEnvelope& env = data_.boneEnvelopes[wr.boneIndex];
			const DVec3 u = skineval::PromoteVec3(data_.mesh->pVertices[vertexId]);
			const double vertexRadius = Length3(u) + env.offsetTranslation;

			// Unroll the chain product from the bone itself (deepest link)
			// back to the root; link k's rotation acts on the point after
			// all deeper links, whose static translation accumulation is
			// `downstreamTranslation`.
			double boneSpeed = 0.0;
			double downstreamTranslation = 0.0;
			for (int k = static_cast<int>(env.chain.size()) - 1; k >= 0; --k)
			{
				const LinkEnvelope& le = env.links[k];
				double omega = 0.0;
				double vtrans = 0.0;
				for (const SpeedSegment& s : le.segments)
				{
					// Speed segments for translation and rotation were pushed
					// separately with their own key boundaries; both carry
					// their kind via the nonzero field.
					if (s.t1 > a && s.t0 < b)
					{
						omega = std::max(omega, s.angularSpeed);
						vtrans = std::max(vtrans, s.translationSpeed);
					}
				}
				boneSpeed += omega * (vertexRadius + downstreamTranslation) + vtrans;
				downstreamTranslation += le.translationMax;
			}
			speed += wr.weight * boneSpeed;
		}
		// Inflate for double roundoff in the analytic envelope.
		return speed * (1.0 + 1e-12) + 1e-10;
	}

	double PairSpeedBound(unsigned int pairIndex, double a, double b) const
	{
		const EligiblePair& pr = data_.pairs[pairIndex];
		const sAnimatedMesh& mesh = *data_.mesh;
		double sa = 0.0, sb = 0.0;
		for (int k = 0; k < 3; ++k)
		{
			sa = std::max(sa, VertexSpeedBound(mesh.pIndices[3u * pr.triA + k], a, b));
			sb = std::max(sb, VertexSpeedBound(mesh.pIndices[3u * pr.triB + k], a, b));
		}
		return sa + sb;
	}

	// Recursive chronological sweep of one time interval.  Precondition: every
	// time before `a` has already been certified clear for all pairs (DFS
	// left-first order).
	NodeOutcome SweepNode(double a, double b, int depth, NodeResult& nr)
	{
		nr = NodeResult();
		++nodes_;
		if (nodes_ > kMaxNodes)
		{
			nr.outcome = NodeOutcome::Unresolved;
			nr.lo = a; nr.hi = b;
			nr.pendingPairs = AllPairs();
			nr.reason = "internal node cap reached";
			return NodeOutcome::Unresolved;
		}
		if (depth > kMaxDepth)
		{
			nr.outcome = NodeOutcome::Unresolved;
			nr.lo = a; nr.hi = b;
			nr.pendingPairs = AllPairs();
			nr.reason = "maximum subdivision depth reached";
			return NodeOutcome::Unresolved;
		}

		const double m = a + (b - a) * 0.5;
		const PoseData* pose = GetPose(m);
		if (pose == nullptr)
		{
			nr.outcome = NodeOutcome::Unresolved; nr.lo = a; nr.hi = b;
			nr.pendingPairs = AllPairs(); nr.reason = "work budget exhausted";
			return NodeOutcome::Unresolved;
		}

		const unsigned int P = static_cast<unsigned int>(data_.pairs.size());
		std::vector<DistanceCacheEntry> dm(P);
		std::vector<double> lowerBound(P);
		std::vector<unsigned char> danger(P, 0);

		for (unsigned int p = 0; p < P; ++p)
		{
			if (!GetDistance(m, p, dm[p]))
			{
				nr.outcome = NodeOutcome::Unresolved; nr.lo = a; nr.hi = b;
				nr.pendingPairs = AllPairs(); nr.reason = "work budget exhausted";
				return NodeOutcome::Unresolved;
			}
			if (!budget_.charge(kKindBound))
			{
				nr.outcome = NodeOutcome::Unresolved; nr.lo = a; nr.hi = b;
				nr.pendingPairs = AllPairs(); nr.reason = "work budget exhausted";
				return NodeOutcome::Unresolved;
			}

			// Conservative lower bound on min_{t in [a,b]} d_p(t):
			//   d(t) >= d(m) - (S_A + S_B) * |t - m|
			// where S_* are the chain+weight velocity envelopes of the
			// material triangle points (a barycentric point speed is bounded
			// by the max of its vertices' bounds).  Subtract the geometry
			// roundoff allowance at m as well.
			const double speed = PairSpeedBound(p, a, b);
			const double halfWidth = (b - a) * 0.5;
			lowerBound[p] = dm[p].closest.distance - dm[p].errorBound - speed * halfWidth;
			if (lowerBound[p] <= req_.delta)
				danger[p] = 1;
		}

		bool anyDanger = false;
		for (unsigned int p = 0; p < P; ++p)
			if (danger[p]) { anyDanger = true; break; }

		if (!anyDanger)
			return NodeOutcome::Clear; // whole closed interval excluded for every pair

		// At/below the requested tolerance, try to certify a real witness from
		// samples at a, m, b.  A witness yields the Hit bracket [a, w] whose
		// width is <= this interval's width <= timeTolerance.  If no witness is
		// certified yet, keep subdividing *below* the tolerance: a conservative
		// halo leaf just before a real crossing must not be reported as
		// Unresolved while refinement can still separate it.  Only at the
		// numerical floor (or budget/deadline) do we return Unresolved, which
		// is the exact-tangency / roundoff case.
		const bool atNumericalFloor = (b - a) <= kMinWidth;
		if ((b - a) <= req_.timeTolerance || atNumericalFloor)
		{
			WitnessTry wt = TryWitness(a, b, m, dm, danger, nr);
			if (wt == WitnessTry::Hit)
				return NodeOutcome::Hit;
			if (wt == WitnessTry::BudgetDead)
				return NodeOutcome::Unresolved;
			if (atNumericalFloor)
			{
				nr.outcome = NodeOutcome::Unresolved;
				nr.lo = a; nr.hi = b;
				nr.pendingPairs = DanglingPairs(danger);
				nr.reason = "contact not certifiable at numerical floor (tangency or roundoff)";
				return NodeOutcome::Unresolved;
			}
		}

		// Chronological order: left half first.  A Hit/Unresolved in the left
		// half is necessarily earlier than anything in the right half.
		NodeResult left;
		const NodeOutcome ol = SweepNode(a, m, depth + 1, left);
		if (ol != NodeOutcome::Clear)
		{
			nr = std::move(left);
			return ol;
		}
		NodeResult right;
		const NodeOutcome orr = SweepNode(m, b, depth + 1, right);
		nr = std::move(right);
		return orr;
	}

	enum class WitnessTry { Hit, NoWitness, BudgetDead };

	// Scan a node's a/m/b samples for a certified contact witness.  On Hit
	// fills nr with the earliest witness bracket; on budget death fills nr as
	// Unresolved.  Returns NoWitness when no sample certifies contact.
	WitnessTry TryWitness(double a, double b, double m,
	                      const std::vector<DistanceCacheEntry>& dm,
	                      const std::vector<unsigned char>& danger, NodeResult& nr)
	{
		struct WitnessCandidate
		{
			double t;
			unsigned int pair;
			DistanceCacheEntry dc;
		};
		std::vector<WitnessCandidate> witnesses;

		const unsigned int P = static_cast<unsigned int>(data_.pairs.size());
		for (unsigned int p = 0; p < P; ++p)
		{
			if (danger[p] && CertifiedContact(dm[p]))
				witnesses.push_back(WitnessCandidate{m, p, dm[p]});
		}

		const double endpointTimes[2] = {a, b};
		for (double t : endpointTimes)
		{
			const PoseData* pose = GetPose(t);
			if (pose == nullptr)
			{
				nr.outcome = NodeOutcome::Unresolved; nr.lo = a; nr.hi = b;
				nr.pendingPairs = DanglingPairs(danger); nr.reason = "work budget exhausted at witness endpoint";
				return WitnessTry::BudgetDead;
			}
			for (unsigned int p = 0; p < P; ++p)
			{
				if (!danger[p]) continue;
				DistanceCacheEntry dc;
				if (!GetDistance(t, p, dc))
				{
					nr.outcome = NodeOutcome::Unresolved; nr.lo = a; nr.hi = b;
					nr.pendingPairs = DanglingPairs(danger); nr.reason = "work budget exhausted at witness distance";
					return WitnessTry::BudgetDead;
				}
				if (CertifiedContact(dc))
					witnesses.push_back(WitnessCandidate{t, p, dc});
			}
		}

		if (witnesses.empty())
			return WitnessTry::NoWitness;

		// Earliest witness time wins; ties: lowest pair index.
		std::sort(witnesses.begin(), witnesses.end(),
		          [](const WitnessCandidate& x, const WitnessCandidate& y)
		          {
		              if (x.t != y.t) return x.t < y.t;
		              return x.pair < y.pair;
		          });
		const WitnessCandidate& w = witnesses.front();
		nr.outcome = NodeOutcome::Hit;
		nr.lo = a;
		nr.hi = w.t; // witness sits at the right end of the reported bracket
		nr.pairIndex = w.pair;
		nr.witness = w.dc.closest;
		nr.reason = "certified witness within tolerance";
		return WitnessTry::Hit;
	}

	std::vector<unsigned int> DanglingPairs(const std::vector<unsigned char>& danger) const
	{
		std::vector<unsigned int> v;
		for (unsigned int p = 0; p < danger.size(); ++p)
			if (danger[p]) v.push_back(p);
		if (v.empty()) return AllPairs();
		return v;
	}

	void FillHit(SkinSweepResult& out, unsigned int pairIndex, double lo, double hi,
	            const SkinTriangleClosest& wit)
	{
		CopyWork(out);
		const EligiblePair& pr = data_.pairs[pairIndex];
		const sAnimatedMesh& mesh = *data_.mesh;

		out.status = SkinSweepStatus::Hit;
		out.intervalLo = lo;
		out.intervalHi = hi;
		out.triangleA = pr.triA;
		out.triangleB = pr.triB;
		for (int k = 0; k < 3; ++k)
		{
			out.vertexA[k] = mesh.pIndices[3u * pr.triA + k];
			out.vertexB[k] = mesh.pIndices[3u * pr.triB + k];
			out.baryA[k] = wit.baryA[k];
			out.baryB[k] = wit.baryB[k];
			out.pointA[k] = wit.pointA[k];
			out.pointB[k] = wit.pointB[k];
		}
		out.witnessTime = hi;
		out.distance = wit.distance;
		out.unresolvedPairs.clear();
	}

	SkinSweepStatus FinishUnresolved(SkinSweepResult& out, double lo, double hi,
	                                const std::vector<unsigned int>& pairs, const std::string& reason)
	{
		CopyWork(out);
		FillUnresolvedFields(out, lo, hi, pairs, reason);
		return SkinSweepStatus::Unresolved;
	}

	void FillUnresolved(NodeResult& nr, SkinSweepResult& out)
	{
		CopyWork(out);
		FillUnresolvedFields(out, nr.lo, nr.hi, nr.pendingPairs, nr.reason);
	}

	void FillUnresolvedFields(SkinSweepResult& out, double lo, double hi,
	                         const std::vector<unsigned int>& pairIndices, const std::string& reason)
	{
		out.status = SkinSweepStatus::Unresolved;
		out.intervalLo = lo;
		out.intervalHi = hi;
		out.witnessTime = 0.0;
		out.distance = 0.0;
		out.unresolvedPairs.clear();
		for (unsigned int pi : pairIndices)
		{
			if (pi >= data_.pairs.size()) continue;
			SkinSweepUnresolvedPair up;
			up.pairIndex = pi;
			up.triangleA = data_.pairs[pi].triA;
			up.triangleB = data_.pairs[pi].triB;
			out.unresolvedPairs.push_back(up);
		}
		out.message = reason;
	}
};

} // anonymous namespace

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

bool SkinSweepEnumeratePairs(const SkeletalModel& model, unsigned int meshIndex,
                            std::vector<std::pair<unsigned int, unsigned int> >& pairs,
                            std::string* error)
{
	pairs.clear();
	if (model.GetNumMeshes() == 0 || meshIndex >= model.GetNumMeshes())
	{
		if (error) *error = "meshIndex is out of range";
		return false;
	}
	std::vector<EligiblePair> internal;
	if (!EnumeratePairsForMesh(model.GetMesh(meshIndex), internal, error))
		return false;
	for (const EligiblePair& p : internal)
		pairs.push_back(std::make_pair(p.triA, p.triB));
	return true;
}

SkinSweepStatus SkinSweepQuery(const SkeletalModel& model,
                               const SkinSweepRequest& request,
                               SkinSweepResult& out)
{
	SweepData data;
	std::string error;
	if (!ValidateAndBuild(model, request, data, &error))
	{
		// Invalid must not touch the caller's previous result.
		return SkinSweepStatus::Invalid;
	}

	SweepSolver solver(request, data);
	SkinSweepResult result;
	const SkinSweepStatus status = solver.Run(result);
	if (status == SkinSweepStatus::Invalid)
		return SkinSweepStatus::Invalid; // defensive; solver currently never returns Invalid

	out = std::move(result);
	return status;
}

SkinSweepResult SkinSweepQuery(const SkeletalModel& model, const SkinSweepRequest& request)
{
	SkinSweepResult result;
	const SkinSweepStatus status = SkinSweepQuery(model, request, result);
	if (status == SkinSweepStatus::Invalid)
	{
		result.status = SkinSweepStatus::Invalid;
		if (result.message.empty())
			result.message = "invalid request or model";
	}
	return result;
}

SkinSweepResult SkinSweepQuery(const SkeletalModel& model,
                              double beginSeconds, double endSeconds,
                              double delta, double timeTolerance,
                              unsigned long long maxWork, unsigned int meshIndex)
{
	SkinSweepRequest request;
	request.beginSeconds = beginSeconds;
	request.endSeconds = endSeconds;
	request.delta = delta;
	request.timeTolerance = timeTolerance;
	request.maxWork = maxWork;
	request.meshIndex = meshIndex;
	return SkinSweepQuery(model, request);
}

} // namespace SA

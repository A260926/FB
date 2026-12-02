// Regression suite for the continuous SkinSweep query.
//
// Registered with task_support/check.h under the three groups required by
// task_support/run.sh: sweep, first_event, playback.  This file has no main;
// task_support/driver.c provides it.
//
// The suite exercises:
//   * the production triangle-distance kernel against an independent plain
//     double reference (plane-projection point/triangle + segment solves);
//   * analytic piecewise-SLERP motions (narrow transient missed by a coarse
//     frame grid, translating edge/vertex events, exact tangency);
//   * multi-bone LBS weights, non-commuting parent/child rotations, differing
//     translation/rotation key times and non-unit Offset/globalInverse,
//     cross-checked against an independent scalar FK;
//   * shared-original-vertex adjacency exclusion, coincident distinct indices,
//     initial contact, coplanarity, two pairs with different event times;
//   * Hit/Clear/Unresolved/Invalid status semantics and the 50000-unit budget;
//   * the .task-build/sweep.csv demonstration written only after checks;
//   * query const-ness and post-query Update equivalence with an untouched
//     independent character.

#include "task_support/check.h"

#include "SkeletalAnimation/SkinSweep.h"
#include "SkeletalAnimation/SkinEval.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

namespace tc
{

static const double kPi = 3.1415926535897932384626433832795;

static std::string CsvRow(const std::vector<std::string>& fields)
{
	std::string s;
	for (size_t i = 0; i < fields.size(); ++i)
	{
		if (i) s += ',';
		s += fields[i];
	}
	return s;
}

template <typename T>
static std::string Num(T x)
{
	std::ostringstream os;
	os.precision(12);
	os << x;
	return os.str();
}

// ---------------------------------------------------------------------------
// Independent scalar geometry oracle (plain doubles, no GLM matrix kernel)
// ---------------------------------------------------------------------------

struct R3
{
	double x, y, z;
	R3(double x_ = 0, double y_ = 0, double z_ = 0) : x(x_), y(y_), z(z_) {}
};
static R3 operator+(const R3& a, const R3& b) { return R3(a.x + b.x, a.y + b.y, a.z + b.z); }
static R3 operator-(const R3& a, const R3& b) { return R3(a.x - b.x, a.y - b.y, a.z - b.z); }
static R3 operator*(const R3& a, double s) { return R3(a.x * s, a.y * s, a.z * s); }
static double dot3(const R3& a, const R3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static R3 cross3(const R3& a, const R3& b)
{
	return R3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
static double len3(const R3& a) { return std::sqrt(dot3(a, a)); }
static R3 scale3(const R3& a, double s) { return a * s; }

struct M4
{
	double e[4][4]; // row-major, column vectors
	M4() { for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c) e[r][c] = 0.0; }
	static M4 identity() { M4 m; for (int i = 0; i < 4; ++i) m.e[i][i] = 1.0; return m; }
	static M4 translation(const R3& t) { M4 m = identity(); m.e[0][3] = t.x; m.e[1][3] = t.y; m.e[2][3] = t.z; return m; }
	static M4 rotX(double a)
	{
		M4 m = identity(); double c = std::cos(a), s = std::sin(a);
		m.e[1][1] = c; m.e[1][2] = -s; m.e[2][1] = s; m.e[2][2] = c; return m;
	}
	static M4 rotY(double a)
	{
		M4 m = identity(); double c = std::cos(a), s = std::sin(a);
		m.e[0][0] = c; m.e[0][2] = s; m.e[2][0] = -s; m.e[2][2] = c; return m;
	}
	static M4 rotZ(double a)
	{
		M4 m = identity(); double c = std::cos(a), s = std::sin(a);
		m.e[0][0] = c; m.e[0][1] = -s; m.e[1][0] = s; m.e[1][1] = c; return m;
	}
	static M4 fromQuat(double w, double x, double y, double z)
	{
		M4 m;
		m.e[0][0] = 1 - 2 * (y * y + z * z); m.e[0][1] = 2 * (x * y - w * z); m.e[0][2] = 2 * (x * z + w * y); m.e[0][3] = 0;
		m.e[1][0] = 2 * (x * y + w * z); m.e[1][1] = 1 - 2 * (x * x + z * z); m.e[1][2] = 2 * (y * z - w * x); m.e[1][3] = 0;
		m.e[2][0] = 2 * (x * z - w * y); m.e[2][1] = 2 * (y * z + w * x); m.e[2][2] = 1 - 2 * (x * x + y * y); m.e[2][3] = 0;
		m.e[3][0] = 0; m.e[3][1] = 0; m.e[3][2] = 0; m.e[3][3] = 1;
		return m;
	}
	static M4 fromGlm(const glm::mat4& g)
	{
		M4 m;
		for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c) m.e[r][c] = static_cast<double>(g[c][r]);
		return m;
	}
};
static M4 mulM(const M4& a, const M4& b)
{
	M4 out;
	for (int row = 0; row < 4; ++row)
		for (int col = 0; col < 4; ++col)
		{
			double s = 0;
			for (int k = 0; k < 4; ++k) s += a.e[row][k] * b.e[k][col];
			out.e[row][col] = s;
		}
	return out;
}
static R3 xformPoint(const M4& m, const R3& p)
{
	return R3(m.e[0][0] * p.x + m.e[0][1] * p.y + m.e[0][2] * p.z + m.e[0][3],
	          m.e[1][0] * p.x + m.e[1][1] * p.y + m.e[1][2] * p.z + m.e[1][3],
	          m.e[2][0] * p.x + m.e[2][1] * p.y + m.e[2][2] * p.z + m.e[2][3]);
}

struct Q4 { double w, x, y, z; };
static Q4 qNorm(Q4 q)
{
	double l = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
	if (!(l > 0)) return Q4{1, 0, 0, 0};
	return Q4{q.w / l, q.x / l, q.y / l, q.z / l};
}
static Q4 qSlerp(Q4 a, Q4 b, double f)
{
	a = qNorm(a); b = qNorm(b);
	double d = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
	if (d < 0) { d = -d; b = Q4{-b.w, -b.x, -b.y, -b.z}; }
	const double lin = 1.0 - static_cast<double>(std::numeric_limits<float>::epsilon());
	if (d > lin)
		return qNorm(Q4{a.w * (1 - f) + b.w * f, a.x * (1 - f) + b.x * f,
		                a.y * (1 - f) + b.y * f, a.z * (1 - f) + b.z * f});
	d = std::max(-1.0, std::min(1.0, d));
	double th = std::acos(d), st = std::sin(th);
	double w0 = std::sin((1 - f) * th) / st, w1 = std::sin(f * th) / st;
	return qNorm(Q4{a.w * w0 + b.w * w1, a.x * w0 + b.x * w1,
	                a.y * w0 + b.y * w1, a.z * w0 + b.z * w1});
}

static unsigned segIndex(const std::vector<SA::sNodeAnimationKey<glm::quat> >& k, double t)
{
	for (unsigned i = 0; i + 1 < k.size(); ++i)
		if (t < static_cast<double>(k[i + 1].Time)) return i;
	return static_cast<unsigned>(k.size()) - 2;
}
static R3 refSamplePos(const SA::sNodeAnimation& tr, double tick)
{
	const auto& k = tr.PositionKeys;
	if (k.size() == 1) return R3(k[0].Value.x, k[0].Value.y, k[0].Value.z);
	unsigned si = 0;
	for (unsigned j = 0; j + 1 < k.size(); ++j)
		if (tick < static_cast<double>(k[j + 1].Time)) { si = j; break; }
	if (tick >= static_cast<double>(k.back().Time)) si = static_cast<unsigned>(k.size()) - 2;
	double t0 = static_cast<double>(k[si].Time), t1 = static_cast<double>(k[si + 1].Time);
	double f = (t1 > t0) ? (tick - t0) / (t1 - t0) : 0;
	f = std::max(0.0, std::min(1.0, f));
	R3 p0(k[si].Value.x, k[si].Value.y, k[si].Value.z);
	R3 p1(k[si + 1].Value.x, k[si + 1].Value.y, k[si + 1].Value.z);
	return p0 * (1 - f) + p1 * f;
}
static Q4 refSampleRot(const SA::sNodeAnimation& tr, double tick)
{
	const auto& k = tr.RotationKeys;
	if (k.size() == 1) return qNorm(Q4{k[0].Value.w, k[0].Value.x, k[0].Value.y, k[0].Value.z});
	unsigned si = 0;
	for (unsigned j = 0; j + 1 < k.size(); ++j)
		if (tick < static_cast<double>(k[j + 1].Time)) { si = j; break; }
	if (tick >= static_cast<double>(k.back().Time)) si = static_cast<unsigned>(k.size()) - 2;
	double t0 = k[si].Time, t1 = k[si + 1].Time;
	double f = (t1 > t0) ? (tick - t0) / (t1 - t0) : 0;
	f = std::max(0.0, std::min(1.0, f));
	return qSlerp(Q4{k[si].Value.w, k[si].Value.x, k[si].Value.y, k[si].Value.z},
	              Q4{k[si + 1].Value.w, k[si + 1].Value.x, k[si + 1].Value.y, k[si + 1].Value.z}, f);
}

// Independent full palette + skinning for the whole mesh at tick time.
static std::vector<R3> refSkinnedVertices(const SA::SkeletalModel& model, double tick)
{
	const SA::sSkeleton& sk = model.GetSkeleton();
	const size_t n = sk.Bones.size();
	std::vector<M4> pal(n, M4::identity());
	const M4 gin = M4::fromGlm(model.GetGlobalInverseTransform());

	struct Frame { unsigned idx; M4 parent; };
	std::vector<Frame> stk;
	stk.push_back(Frame{0, M4::identity()});
	while (!stk.empty())
	{
		Frame f = stk.back(); stk.pop_back();
		const SA::sBone& b = sk.Bones[f.idx];
		M4 local = M4::fromGlm(b.NodeTransform);
		const SA::sNodeAnimation* tr = SA::FindNodeAnim(model.GetAnimation(), b.Name);
		if (tr != nullptr)
		{
			R3 p = refSamplePos(*tr, tick);
			Q4 q = refSampleRot(*tr, tick);
			M4 rm = M4::fromQuat(q.w, q.x, q.y, q.z);
			M4 tm = M4::translation(p);
			local = mulM(tm, rm);
		}
		M4 global = mulM(f.parent, local);
		pal[f.idx] = mulM(mulM(gin, global), M4::fromGlm(b.OffsetMatrix));
		for (unsigned c = 0; c < b.NumChildren; ++c)
			if (b.pChildren[c] < n) stk.push_back(Frame{b.pChildren[c], global});
	}

	const SA::sAnimatedMesh& mesh = model.GetMesh(0);
	std::vector<R3> out(mesh.NumVertices, R3());
	for (unsigned bi = 0; bi < n; ++bi)
	{
		const SA::sBone& b = sk.Bones[bi];
		for (unsigned wi = 0; wi < b.NumWeights; ++wi)
		{
			const SA::sWeight& w = b.pWeights[wi];
			if (!(w.Weight > 0.0f) || w.VertexID >= mesh.NumVertices) continue;
			R3 u(mesh.pVertices[w.VertexID].x, mesh.pVertices[w.VertexID].y, mesh.pVertices[w.VertexID].z);
			R3 sp = xformPoint(pal[bi], u);
			out[w.VertexID] = out[w.VertexID] + sp * static_cast<double>(w.Weight);
		}
	}
	return out;
}

// ---- Independent triangle distance (plane-projection point/triangle plus
// ---- segment solves; deliberately written differently from production).

static R3 refClosestPointSegment(R3 p, R3 a, R3 b, double* tOut)
{
	R3 ab = b - a; double l2 = dot3(ab, ab);
	double t = (l2 > 1e-300) ? dot3(p - a, ab) / l2 : 0.0;
	t = std::max(0.0, std::min(1.0, t));
	if (tOut) *tOut = t;
	return a + ab * t;
}

struct RefPtTri { R3 p; double b[3]; };
static RefPtTri refClosestPointTriangle(R3 p, R3 a, R3 b, R3 c)
{
	R3 ab = b - a, ac = c - a;
	R3 n = cross3(ab, ac);
	double area2 = dot3(n, n);
	double scale2 = std::max(1.0, std::max(dot3(ab, ab), dot3(ac, ac)));
	if (!(area2 > 1e-24 * scale2))
	{
		// Degenerate: best edge.
		R3 tv[3] = {a, b, c};
		int edges[3][2] = {{0, 1}, {1, 2}, {2, 0}};
		RefPtTri best; best.p = a; best.b[0] = 1; best.b[1] = best.b[2] = 0;
		double bd = std::numeric_limits<double>::infinity();
		for (int e = 0; e < 3; ++e)
		{
			double t; R3 q = refClosestPointSegment(p, tv[edges[e][0]], tv[edges[e][1]], &t);
			double d = len3(p - q);
			if (d < bd)
			{
				bd = d; best.p = q; best.b[0] = best.b[1] = best.b[2] = 0;
				double w0 = 1 - t, w1 = t;
				if (edges[e][0] == 0) best.b[0] = w0;
				if (edges[e][0] == 1) best.b[1] = w0;
				if (edges[e][0] == 2) best.b[2] = w0;
				if (edges[e][1] == 0) best.b[0] += w1;
				if (edges[e][1] == 1) best.b[1] += w1;
				if (edges[e][1] == 2) best.b[2] += w1;
			}
		}
		return best;
	}
	R3 v0 = ab, v1 = ac, v2 = p - a;
	double d00 = dot3(v0, v0), d01 = dot3(v0, v1), d11 = dot3(v1, v1);
	double d20 = dot3(v2, v0), d21 = dot3(v2, v1);
	double den = d00 * d11 - d01 * d01;
	double vb = (d11 * d20 - d01 * d21) / den; // weight on b
	double wc = (d00 * d21 - d01 * d20) / den; // weight on c
	double ua = 1 - vb - wc;
	const double tol = 1e-10;
	if (ua >= -tol && vb >= -tol && wc >= -tol)
	{
		double bs[3] = {std::max(0.0, ua), std::max(0.0, vb), std::max(0.0, wc)};
		double s = bs[0] + bs[1] + bs[2];
		for (int i = 0; i < 3; ++i) bs[i] /= s;
		return RefPtTri{a + ab * bs[1] + ac * bs[2], {bs[0], bs[1], bs[2]}};
	}
	// Outside the projected triangle: closest feature is an edge/vertex.
	R3 tv[3] = {a, b, c};
	int edges[3][2] = {{0, 1}, {1, 2}, {2, 0}};
	RefPtTri best; best.p = a; best.b[0] = 1; best.b[1] = best.b[2] = 0;
	double bd = std::numeric_limits<double>::infinity();
	for (int e = 0; e < 3; ++e)
	{
		double t; R3 q = refClosestPointSegment(p, tv[edges[e][0]], tv[edges[e][1]], &t);
		double d = len3(p - q);
		if (d < bd)
		{
			bd = d; best.p = q; best.b[0] = best.b[1] = best.b[2] = 0;
			if (edges[e][0] == 0) best.b[0] = 1 - t;
			if (edges[e][0] == 1) best.b[1] = 1 - t;
			if (edges[e][0] == 2) best.b[2] = 1 - t;
			if (edges[e][1] == 0) best.b[0] += t;
			if (edges[e][1] == 1) best.b[1] += t;
			if (edges[e][1] == 2) best.b[2] += t;
		}
	}
	return best;
}

static void refSegSeg(R3 p1, R3 p2, R3 q1, R3 q2, double& ds, double& dt, R3& cp, R3& cq)
{
	R3 d1 = p2 - p1, d2 = q2 - q1, r = p1 - q1;
	double A = dot3(d1, d1), E = dot3(d2, d2), F = dot3(d2, r);
	double s = 0, t = 0;
	if (A > 1e-300 && E > 1e-300)
	{
		double C = dot3(d1, r), B = dot3(d1, d2);
		double den = A * E - B * B;
		s = (den > 1e-24 * std::max(1.0, A * E)) ? std::max(0.0, std::min(1.0, (B * F - C * E) / den)) : 0.0;
		t = (B * s + F) / E;
		if (t < 0) { t = 0; s = std::max(0.0, std::min(1.0, -C / A)); }
		else if (t > 1) { t = 1; s = std::max(0.0, std::min(1.0, (B - C) / A)); }
	}
	cp = p1 + d1 * s; cq = q1 + d2 * t; ds = s; dt = t;
}

// Moller-Trumbore edge-triangle hit for the oracle's zero cases.
static bool refEdgeTriHit(R3 s0, R3 s1, R3 t0, R3 t1, R3 t2)
{
	R3 e1 = t1 - t0, e2 = t2 - t0, dir = s1 - s0;
	R3 pvec = cross3(dir, e2);
	double det = dot3(e1, pvec);
	double scale = std::max(1.0, std::max(dot3(e1, e1), dot3(e2, e2)) * dot3(dir, dir));
	if (std::fabs(det) <= 1e-18 * scale) return false;
	double inv = 1.0 / det;
	R3 tv = s0 - t0;
	double u = dot3(tv, pvec) * inv;
	R3 qvec = cross3(tv, e1);
	double v = dot3(dir, qvec) * inv;
	double tt = dot3(e2, qvec) * inv;
	return u >= -1e-10 && u <= 1 + 1e-10 && v >= -1e-10 && u + v <= 1 + 1e-10 && tt >= -1e-10 && tt <= 1 + 1e-10;
}

// Independent full triangle-triangle distance.
static double refTriangleDistance(const R3 A[3], const R3 B[3])
{
	double best = std::numeric_limits<double>::infinity();
	for (int i = 0; i < 3; ++i)
	{
		RefPtTri q = refClosestPointTriangle(A[i], B[0], B[1], B[2]);
		best = std::min(best, len3(A[i] - q.p));
		RefPtTri q2 = refClosestPointTriangle(B[i], A[0], A[1], A[2]);
		best = std::min(best, len3(B[i] - q2.p));
	}
	for (int ea = 0; ea < 3; ++ea)
		for (int eb = 0; eb < 3; ++eb)
		{
			int a0 = ea, a1 = (ea + 1) % 3, b0 = eb, b1 = (eb + 1) % 3;
			double s, t; R3 cp, cq;
			refSegSeg(A[a0], A[a1], B[b0], B[b1], s, t, cp, cq);
			best = std::min(best, len3(cp - cq));
		}
	for (int e = 0; e < 3; ++e)
	{
		if (refEdgeTriHit(A[e], A[(e + 1) % 3], B[0], B[1], B[2])) best = 0.0;
		if (refEdgeTriHit(B[e], B[(e + 1) % 3], A[0], A[1], A[2])) best = 0.0;
	}
	return best;
}

static glm::dvec3 gv(R3 r) { return glm::dvec3(r.x, r.y, r.z); }
static R3 rg(const glm::dvec3& g) { return R3(g.x, g.y, g.z); }

// ---------------------------------------------------------------------------
// Model construction helpers
// ---------------------------------------------------------------------------

struct BoneSpec
{
	std::string name;
	glm::mat4 node = glm::mat4(1.0f);
	glm::mat4 offset = glm::mat4(1.0f);
	std::vector<std::pair<unsigned int, float> > weights; // (vertex id, weight)
	std::vector<unsigned int> children;
};
struct TrackSpec
{
	std::string name;
	std::vector<std::pair<glm::vec3, float> > pos;   // (value, tick time)
	std::vector<std::pair<glm::quat, float> > rot;  // (value, tick time)
};
struct ModelSpec
{
	std::vector<glm::vec3> vertices;
	std::vector<glm::vec3> normals;
	std::vector<unsigned int> indices;
	std::vector<BoneSpec> bones;
	std::vector<TrackSpec> tracks;
	float tps = 1.0f;
	float duration = 1.0f;
	glm::mat4 globalInverse = glm::mat4(1.0f);
};

static void BuildModel(SA::SkeletalModel& m, const ModelSpec& spec)
{
	m.SetGlobalInverseTransform(spec.globalInverse);

	SA::sAnimatedMesh mesh{};
	mesh.NumVertices = static_cast<unsigned int>(spec.vertices.size());
	mesh.pVertices = new glm::vec3[mesh.NumVertices];
	mesh.pNormals = new glm::vec3[mesh.NumVertices];
	for (unsigned i = 0; i < mesh.NumVertices; ++i)
	{
		mesh.pVertices[i] = spec.vertices[i];
		mesh.pNormals[i] = (i < spec.normals.size()) ? spec.normals[i] : glm::vec3(0, 0, 1);
	}
	mesh.pTransformedVertices = new glm::vec3[mesh.NumVertices];
	mesh.pTransformedNormals = new glm::vec3[mesh.NumVertices];
	mesh.NumIndices = static_cast<unsigned int>(spec.indices.size());
	mesh.pIndices = new unsigned int[mesh.NumIndices];
	for (unsigned i = 0; i < mesh.NumIndices; ++i) mesh.pIndices[i] = spec.indices[i];
	m.AddMesh(mesh);

	for (const BoneSpec& bs : spec.bones)
	{
		SA::sBone b{};
		b.Name = bs.name;
		b.NodeTransform = bs.node;
		b.OffsetMatrix = bs.offset;
		b.FinalTransformation = glm::mat4(1.0f);
		b.NumWeights = static_cast<unsigned int>(bs.weights.size());
		b.pWeights = new SA::sWeight[b.NumWeights];
		for (unsigned i = 0; i < b.NumWeights; ++i)
			b.pWeights[i] = SA::sWeight{bs.weights[i].first, bs.weights[i].second};
		b.NumChildren = static_cast<unsigned int>(bs.children.size());
		b.pChildren = new unsigned int[b.NumChildren];
		for (unsigned i = 0; i < b.NumChildren; ++i) b.pChildren[i] = bs.children[i];
		m.GetSkeleton().Bones.push_back(b);
	}

	SA::sAnimation& anim = m.GetAnimation();
	anim.TicksPerSecond = spec.tps;
	anim.Duration = spec.duration;
	for (const TrackSpec& ts : spec.tracks)
	{
		SA::sNodeAnimation tr;
		tr.Name = ts.name;
		for (const auto& p : ts.pos) tr.PositionKeys.push_back(SA::sNodeAnimationKey<glm::vec3>{p.first, p.second});
		for (const auto& q : ts.rot) tr.RotationKeys.push_back(SA::sNodeAnimationKey<glm::quat>{q.first, q.second});
		anim.NodeAnimations.push_back(tr);
	}
}

static glm::quat QY(double angle) { return glm::quat(static_cast<float>(std::cos(angle * 0.5)), 0.0f,
	                                                  static_cast<float>(std::sin(angle * 0.5)), 0.0f); }
static glm::quat QX(double angle) { return glm::quat(static_cast<float>(std::cos(angle * 0.5)),
	                                                  static_cast<float>(std::sin(angle * 0.5)), 0.0f, 0.0f); }
static glm::quat QZ(double angle) { return glm::quat(static_cast<float>(std::cos(angle * 0.5)), 0.0f, 0.0f,
	                                                  static_cast<float>(std::sin(angle * 0.5))); }
static glm::quat QID() { return glm::quat(1.0f, 0.0f, 0.0f, 0.0f); }

// The flagship narrow-transient scene: a small rotating finger triangle whose
// tip traces a circular arc over a large static sheet.  Both end frames are
// far from the sheet; the below-delta window is a narrow cusp around the
// middle key and is missed by a coarse frame grid.
static ModelSpec WhipSpec(double thetaMax)
{
	ModelSpec s;
	s.tps = 1.0f; s.duration = 1.0f;
	s.vertices = {
		glm::vec3(0.0f, 0.0f, 1.0f),    // 0 tip (moving tri A, vertex 0)
		glm::vec3(-0.3f, 0.4f, 1.2f),  // 1
		glm::vec3(-0.3f, -0.4f, 1.2f), // 2
		glm::vec3(-3.0f, -3.0f, 0.0f), // 3 sheet B
		glm::vec3(3.0f, -3.0f, 0.0f),  // 4
		glm::vec3(0.0f, 4.0f, 0.0f)    // 5
	};
	s.indices = {0, 1, 2, 3, 4, 5};
	BoneSpec root; root.name = "root"; root.children = {1, 2};
	BoneSpec finger; finger.name = "finger";
	finger.weights = {{0, 1.0f}, {1, 1.0f}, {2, 1.0f}};
	BoneSpec sheet; sheet.name = "sheet";
	sheet.weights = {{3, 1.0f}, {4, 1.0f}, {5, 1.0f}};
	s.bones = {root, finger, sheet};
	TrackSpec ft; ft.name = "finger";
	ft.pos = {{glm::vec3(0, 0, 0), 0.0f}};
	ft.rot = {{QID(), 0.0f}, {QY(thetaMax), 0.5f}, {QID(), 1.0f}};
	s.tracks = {ft};
	return s;
}

// Static two-triangle scene with coincident coordinates but distinct vertex
// indices (initial contact / adjacency rule).
static ModelSpec TouchSpec()
{
	ModelSpec s;
	s.tps = 1.0f; s.duration = 1.0f;
	s.vertices = {
		glm::vec3(0, 0, 0), glm::vec3(1, 0, 0), glm::vec3(0, 1, 0),
		glm::vec3(0, 0, 0), glm::vec3(1, 0, 0), glm::vec3(0, -1, 0)
	};
	s.indices = {0, 1, 2, 3, 4, 5};
	BoneSpec root; root.name = "root";
	root.weights = {{0,1.f},{1,1.f},{2,1.f},{3,1.f},{4,1.f},{5,1.f}};
	s.bones = {root};
	return s;
}

// Translating triangle with a known edge/vertex-plane approach.
// Moving A: X-edge at y=0 (apex A2 at (0,0.2)); static B lies in z=0.003 with
// its Y-edge on x=0.  A translates z(t)=2-4t (linear position keys).
static ModelSpec TranslateEdgeSpec()
{
	ModelSpec s;
	s.tps = 1.0f; s.duration = 1.0f;
	s.vertices = {
		glm::vec3(-1, 0, 0), glm::vec3(1, 0, 0), glm::vec3(0, 0.2f, 0),
		glm::vec3(0, -1, 0.003f), glm::vec3(0, 1, 0.003f), glm::vec3(0.3f, 0, 0.003f)
	};
	s.indices = {0, 1, 2, 3, 4, 5};
	BoneSpec root; root.name = "root"; root.children = {1, 2};
	BoneSpec mover; mover.name = "mover";
	mover.weights = {{0,1.f},{1,1.f},{2,1.f}};
	BoneSpec sheet; sheet.name = "sheet";
	sheet.weights = {{3,1.f},{4,1.f},{5,1.f}};
	s.bones = {root, mover, sheet};
	TrackSpec mt; mt.name = "mover";
	mt.pos = {{glm::vec3(0, 0, 2), 0.0f}, {glm::vec3(0, 0, -2), 1.0f}};
	mt.rot = {{QID(), 0.0f}};
	s.tracks = {mt};
	return s;
}

// Rich hierarchy: non-commuting Z then X then Y rotations, mismatched key
// times on rotation and translation channels, multi-bone weights and non-unit
// Offset/globalInverse.  A large static sheet sits in the y=-0.7 plane so the
// chain motion produces a robust mid-interval approach.
static ModelSpec HierarchySpec()
{
	ModelSpec s;
	s.tps = 1.0f; s.duration = 1.0f;
	s.globalInverse = glm::rotate(glm::mat4(1.0f), 0.25f, glm::vec3(0, 0, 1));

	s.vertices = {
		glm::vec3(0.0f, 0.0f, 1.0f),     // 0 weighted 0.5 arm / 0.5 finger
		glm::vec3(0.02f, 0.05f, 1.02f), // 1 finger
		glm::vec3(-0.02f, -0.05f, 1.02f),// 2 finger
		glm::vec3(-4.0f, -0.7f, -4.0f),  // 3 sheet B
		glm::vec3(4.0f, -0.7f, -4.0f),   // 4
		glm::vec3(0.0f, -0.7f, 4.0f)     // 5
	};
	s.indices = {0, 1, 2, 3, 4, 5};

	BoneSpec root; root.name = "root"; root.children = {1, 3};
	BoneSpec arm; arm.name = "arm";
	arm.weights = {{0, 0.5f}};
	arm.children = {2};
	BoneSpec finger; finger.name = "finger";
	finger.offset = glm::translate(glm::mat4(1.0f), glm::vec3(0.15f, 0.10f, 0.05f));
	finger.weights = {{0, 0.5f}, {1, 1.0f}, {2, 1.0f}};
	BoneSpec sheet; sheet.name = "sheet";
	sheet.weights = {{3,1.f},{4,1.f},{5,1.f}};
	s.bones = {root, arm, finger, sheet};

	TrackSpec armT; armT.name = "arm";
	armT.pos = {{glm::vec3(0,0,0), 0.0f}};
	armT.rot = {{QID(), 0.0f}, {QZ(0.45), 0.3f}, {QZ(-0.2), 0.7f}, {QZ(0.1), 1.0f}};
	TrackSpec fingerT; fingerT.name = "finger";
	fingerT.pos = {{glm::vec3(0,0,0), 0.0f}, {glm::vec3(0.05f, 0.0f, 0.02f), 0.5f}, {glm::vec3(0,0,0), 1.0f}};
	fingerT.rot = {{QID(), 0.0f}, {QX(0.7), 0.2f}, {QX(0.25), 0.8f}, {QID(), 1.0f}};
	s.tracks = {armT, fingerT};
	return s;
}

// Demo scene for the first_event CSV and the budget case: the analytic whip
// pair plus four distant static triangles (two shared-edge sheets whose
// intra-sheet pairs must be excluded).  6 triangles / 13 eligible pairs.
static ModelSpec DemoSpec()
{
	ModelSpec s = WhipSpec(kPi * 0.5 - 0.01);
	// Append distant sheet C (plane x=6, two triangles sharing vertices 7,8).
	s.vertices.push_back(glm::vec3(6, -2, -2)); // 6
	s.vertices.push_back(glm::vec3(6, 2, -2));  // 7
	s.vertices.push_back(glm::vec3(6, 0, 3));   // 8
	s.vertices.push_back(glm::vec3(6, 2, 3));   // 9
	// Append distant sheet D (plane z=-6, two triangles sharing vertices 11,12).
	s.vertices.push_back(glm::vec3(-2, -2, -6)); // 10
	s.vertices.push_back(glm::vec3(2, -2, -6));  // 11
	s.vertices.push_back(glm::vec3(0, 3, -6));   // 12
	s.vertices.push_back(glm::vec3(2, 3, -6));   // 13
	s.indices.insert(s.indices.end(), {6,7,8, 8,7,9, 10,11,12, 12,11,13});

	BoneSpec sheetC; sheetC.name = "sheetC";
	sheetC.weights = {{6,1.f},{7,1.f},{8,1.f},{9,1.f}};
	BoneSpec sheetD; sheetD.name = "sheetD";
	sheetD.weights = {{10,1.f},{11,1.f},{12,1.f},{13,1.f}};
	s.bones.push_back(sheetC);
	s.bones.push_back(sheetD);
	s.bones[0].children.push_back(3); // root children: finger(1), sheet(2), sheetC(3), sheetD(4)
	s.bones[0].children.push_back(4);
	return s;
}

static SA::SkinSweepRequest Req(double begin, double end, double delta, double tol, unsigned long long work)
{
	SA::SkinSweepRequest r;
	r.beginSeconds = begin; r.endSeconds = end; r.delta = delta;
	r.timeTolerance = tol; r.maxWork = work; r.meshIndex = 0;
	return r;
}

// Verify a Hit witness against the independent scalar FK and the common
// production sampler at hi.  Returns false (with TASK_CHECK emitted by caller
// via the macro at the call site pattern) -- here we use direct checks.
static void CheckWitnessAgainstOracle(const SA::SkeletalModel& m, const SA::SkinSweepResult& r, bool* ok)
{
	*ok = true;
	const double tick = r.witnessTime * m.GetAnimation().TicksPerSecond;
	std::vector<R3> refV = refSkinnedVertices(m, tick);

	auto check = [&](bool cond, const char* expr) { if (!cond) { std::printf("WITNESS CHECK FAIL: %s\n", expr); *ok = false; } };

	double sumA = 0, sumB = 0;
	for (int k = 0; k < 3; ++k)
	{
		check(r.baryA[k] >= -1e-9 && r.baryA[k] <= 1 + 1e-9, "baryA range");
		check(r.baryB[k] >= -1e-9 && r.baryB[k] <= 1 + 1e-9, "baryB range");
		sumA += r.baryA[k]; sumB += r.baryB[k];
	}
	check(std::fabs(sumA - 1.0) < 1e-9, "baryA sum");
	check(std::fabs(sumB - 1.0) < 1e-9, "baryB sum");

	R3 expA(0,0,0), expB(0,0,0);
	for (int k = 0; k < 3; ++k)
	{
		expA = expA + refV[r.vertexA[k]] * r.baryA[k];
		expB = expB + refV[r.vertexB[k]] * r.baryB[k];
	}
	for (int k = 0; k < 3; ++k)
	{
		check(std::fabs(r.pointA[k] - (k==0?expA.x:k==1?expA.y:expA.z)) < 1e-7, "pointA vs scalar FK");
		check(std::fabs(r.pointB[k] - (k==0?expB.x:k==1?expB.y:expB.z)) < 1e-7, "pointB vs scalar FK");
	}

	// Common production sampler at hi must reproduce the reported points.
	std::vector<glm::dmat4> pal;
	std::vector<glm::dvec3> prodV;
	SA::skineval::BuildPalette(m, tick, pal);
	SA::skineval::SkinMeshPositions(m, 0, pal, prodV);
	glm::dvec3 prodA(0,0,0), prodB(0,0,0);
	for (int k = 0; k < 3; ++k)
	{
		prodA += prodV[r.vertexA[k]] * r.baryA[k];
		prodB += prodV[r.vertexB[k]] * r.baryB[k];
	}
	check(glm::length(prodA - glm::dvec3(r.pointA[0], r.pointA[1], r.pointA[2])) < 1e-9, "pointA vs common sampler");
	check(glm::length(prodB - glm::dvec3(r.pointB[0], r.pointB[1], r.pointB[2])) < 1e-9, "pointB vs common sampler");

	R3 A[3] = {refV[r.vertexA[0]], refV[r.vertexA[1]], refV[r.vertexA[2]]};
	R3 B[3] = {refV[r.vertexB[0]], refV[r.vertexB[1]], refV[r.vertexB[2]]};
	double dRef = refTriangleDistance(A, B);
	check(std::fabs(dRef - r.distance) < 1e-6, "reported distance vs independent tri distance");
	check(r.distance <= dRef + 1e-6, "reported distance consistent with oracle");
}

} // namespace tc

// ---------------------------------------------------------------------------
// Test cases: sweep group
// ---------------------------------------------------------------------------

static int CaseGeometryKernel()
{
	using namespace tc;
	// 1) Interior vertex-face feature with analytic foot.
	{
		glm::dvec3 A0(0.3, 0.4, 0.007), A1(0.31, 0.41, 0.05), A2(0.29, 0.39, 0.05);
		glm::dvec3 B0(-5, -5, 0), B1(5, -5, 0), B2(0, 5, 0);
		SA::SkinTriangleClosest c;
		TASK_CHECK(SA::SkinSweepTriangleDistance(A0, A1, A2, B0, B1, B2, c));
		TASK_CHECK(std::fabs(c.distance - 0.007) < 1e-9);
		TASK_CHECK(std::fabs(c.baryA[0] - 1.0) < 1e-9);
		TASK_CHECK(c.baryB[0] > 0 && c.baryB[1] > 0 && c.baryB[2] > 0);
		TASK_CHECK(std::fabs(c.pointB[0] - 0.3) < 1e-9 && std::fabs(c.pointB[1] - 0.4) < 1e-9 && std::fabs(c.pointB[2]) < 1e-9);
		R3 Ar[3] = {rg(A0), rg(A1), rg(A2)}, Br[3] = {rg(B0), rg(B1), rg(B2)};
		TASK_CHECK(std::fabs(refTriangleDistance(Ar, Br) - c.distance) < 1e-9);
	}
	// 2) Edge-edge closest with interior params (0.5, 0.5), gap 0.01.  Use
	// degenerate triangles (third vertex duplicated on an endpoint) so the
	// closed simplices are exactly the two crossing segments; the kernel's
	// degeneracy path reduces the point-triangle queries to edges and the
	// main edge-edge candidate is the unique minimum.
	{
		glm::dvec3 a0(-1, -0.2, 0.01), a1(1, 0.2, 0.01), a2(a0);
		glm::dvec3 b0(-0.2, 1, 0), b1(0.2, -1, 0), b2(b0);
		SA::SkinTriangleClosest c;
		TASK_CHECK(SA::SkinSweepTriangleDistance(a0, a1, a2, b0, b1, b2, c));
		TASK_CHECK(std::fabs(c.distance - 0.01) < 1e-9);
		TASK_CHECK(std::fabs(c.baryA[0] - 0.5) < 1e-6 && std::fabs(c.baryA[1] - 0.5) < 1e-6 && c.baryA[2] < 1e-9);
		TASK_CHECK(std::fabs(c.baryB[0] - 0.5) < 1e-6 && std::fabs(c.baryB[1] - 0.5) < 1e-6 && c.baryB[2] < 1e-9);
		TASK_CHECK(std::fabs(c.pointA[0]) < 1e-9 && std::fabs(c.pointA[1]) < 1e-9 && std::fabs(c.pointA[2] - 0.01) < 1e-9);
	}
	// 3) Coplanar separated: exact 1.0 gap.
	{
		glm::dvec3 A0(0,0,0), A1(1,0,0), A2(0,1,0);
		glm::dvec3 B0(2,0,0), B1(3,0,0), B2(2,1,0);
		SA::SkinTriangleClosest c;
		TASK_CHECK(SA::SkinSweepTriangleDistance(A0,A1,A2,B0,B1,B2,c));
		TASK_CHECK(std::fabs(c.distance - 1.0) < 1e-12);
	}
	// 4) Coplanar overlapping -> zero.
	{
		glm::dvec3 A0(0,0,0), A1(1,0,0), A2(0,1,0);
		glm::dvec3 B0(0.2,0.2,0), B1(1.2,0.2,0), B2(0.2,1.2,0);
		SA::SkinTriangleClosest c;
		TASK_CHECK(SA::SkinSweepTriangleDistance(A0,A1,A2,B0,B1,B2,c));
		TASK_CHECK(c.distance < 1e-12);
	}
	// 5) Edge piercing a face interior -> zero witness.
	{
		glm::dvec3 A0(-5,-5,0), A1(5,-5,0), A2(0,5,0);
		glm::dvec3 B0(0.3,0.4,-1), B1(0.3,0.4,1), B2(0.9,0.9,1);
		SA::SkinTriangleClosest c;
		TASK_CHECK(SA::SkinSweepTriangleDistance(A0,A1,A2,B0,B1,B2,c));
		TASK_CHECK(c.distance < 1e-10);
	}
	// 6) Deterministic random battery against the independent reference.
	{
		unsigned seed = 1234567u;
		auto rnd = [&]() { seed = seed * 1103515245u + 12345u; return (seed >> 8) / 16777216.0; };
		for (int it = 0; it < 40; ++it)
		{
			R3 Ar[3], Br[3]; glm::dvec3 Ag[3], Bg[3];
			for (int i = 0; i < 3; ++i)
			{
				Ar[i] = R3(rnd()*6-3, rnd()*6-3, rnd()*4-2);
				Br[i] = R3(rnd()*6-3, rnd()*6-3, rnd()*4-2);
				Ag[i] = gv(Ar[i]); Bg[i] = gv(Br[i]);
			}
			SA::SkinTriangleClosest c;
			TASK_CHECK(SA::SkinSweepTriangleDistance(Ag[0],Ag[1],Ag[2],Bg[0],Bg[1],Bg[2],c));
			double dRef = refTriangleDistance(Ar, Br);
			TASK_CHECK(std::fabs(c.distance - dRef) < 1e-7);
			double sA = c.baryA[0]+c.baryA[1]+c.baryA[2];
			double sB = c.baryB[0]+c.baryB[1]+c.baryB[2];
			TASK_CHECK(std::fabs(sA-1) < 1e-9 && std::fabs(sB-1) < 1e-9);
			for (int k = 0; k < 3; ++k) { TASK_CHECK(c.baryA[k] >= -1e-9 && c.baryB[k] >= -1e-9); }
		}
	}
	std::printf("CASE geometry_kernel: feature probes + 40 reference comparisons OK\n");
	return 0;
}

static int CasePairEnumeration()
{
	using namespace tc;
	SA::SkeletalModel m;
	ModelSpec s;
	s.vertices = {glm::vec3(0,0,0),glm::vec3(1,0,0),glm::vec3(0,1,0),
	              glm::vec3(0,0,0),glm::vec3(2,0,0),glm::vec3(0,2,0),
	              glm::vec3(5,5,0),glm::vec3(6,5,0),glm::vec3(5,6,0)};
	// tri0=(0,1,2); tri1=(2,3,4) shares vertex 2 -> excluded;
	// tri2=(3,5,? ...) let me define: tri1=(3,4,5) uses coincident coords at idx3=(0,0,0) distinct from idx0;
	// tri2=(6,7,8) far.
	s.indices = {0,1,2, 3,4,5, 6,7,8};
	BoneSpec root; root.name="root";
	for (unsigned i = 0; i < 9; ++i) root.weights.push_back({i, 1.0f});
	s.bones = {root};
	BuildModel(m, s);

	std::vector<std::pair<unsigned,unsigned> > pairs;
	std::string err;
	TASK_CHECK(SA::SkinSweepEnumeratePairs(m, 0, pairs, &err));
	// tri0 vs tri1: disjoint index sets {0,1,2} vs {3,4,5} (coincident coords
	// do not count) -> eligible. tri0 vs tri2 eligible; tri1 vs tri2 eligible.
	TASK_CHECK(pairs.size() == 3);
	bool saw01 = false, saw02 = false, saw12 = false;
	for (auto& p : pairs)
	{
		if (p.first==0 && p.second==1) saw01 = true;
		if (p.first==0 && p.second==2) saw02 = true;
		if (p.first==1 && p.second==2) saw12 = true;
	}
	TASK_CHECK(saw01 && saw02 && saw12);

	// Explicit shared-index case: tri1 reuses vertex 2.
	SA::SkeletalModel m2;
	ModelSpec s2;
	s2.vertices = {glm::vec3(0,0,0),glm::vec3(1,0,0),glm::vec3(0,1,0),
	               glm::vec3(0,2,0),glm::vec3(2,0,0)};
	s2.indices = {0,1,2, 2,3,4}; // tri1 shares original vertex 2
	BoneSpec r2; r2.name="root";
	for (unsigned i = 0; i < 5; ++i) r2.weights.push_back({i,1.f});
	s2.bones = {r2};
	BuildModel(m2, s2);
	std::vector<std::pair<unsigned,unsigned> > p2;
	TASK_CHECK(SA::SkinSweepEnumeratePairs(m2, 0, p2, &err));
	TASK_CHECK(p2.empty()); // the only pair shares a vertex -> nothing eligible
	// An empty eligible set is a vacuous Clear (no pair can ever event).
	SA::SkinSweepResult rEmpty;
	TASK_CHECK(SA::SkinSweepQuery(m2, Req(0, 1, 0.05, 1e-5, 1000), rEmpty) == SA::SkinSweepStatus::Clear);
	TASK_CHECK(rEmpty.work.total() <= 10);
	std::printf("CASE pair_enumeration: shared-index skip + coincident-distinct kept OK\n");
	return 0;
}

static int CaseWhipNarrowHit()
{
	using namespace tc;
	const double thetaMax = kPi * 0.5 - 0.01;
	SA::SkeletalModel m;
	BuildModel(m, WhipSpec(thetaMax));

	// Recover the stored middle-key angle (float-promoted) for the analytic
	// entry time t_e: d(t)=cos(theta(t)), theta ascends linearly 0->thetaMid
	// over [0,0.5]; first d <= delta at theta_e=acos(delta).
	const SA::sNodeAnimation& ft = m.GetAnimation().NodeAnimations[0];
	Q4 q0{ft.RotationKeys[0].Value.w, ft.RotationKeys[0].Value.x, ft.RotationKeys[0].Value.y, ft.RotationKeys[0].Value.z};
	Q4 qm{ft.RotationKeys[1].Value.w, ft.RotationKeys[1].Value.x, ft.RotationKeys[1].Value.y, ft.RotationKeys[1].Value.z};
	q0 = qNorm(q0); qm = qNorm(qm);
	double dot = std::fabs(q0.w*qm.w + q0.x*qm.x + q0.y*qm.y + q0.z*qm.z);
	double thetaMid = 2.0 * std::acos(std::max(-1.0, std::min(1.0, dot)));
	const double delta = 0.05, tol = 1e-5;
	double thetaEntry = std::acos(delta);
	double tExpected = 0.5 * thetaEntry / thetaMid;
	std::printf("  whip: thetaMid=%.10f t_entry_analytic=%.10f\n", thetaMid, tExpected);

	SA::SkinSweepResult r;
	SA::SkinSweepStatus st = SA::SkinSweepQuery(m, Req(0, 1, delta, tol, 50000), r);
	std::printf("  whip query status=%d lo=%.10f hi=%.10f pair=%u,%u d=%.8f work=%llu (pose=%llu bound=%llu dist=%llu)\n",
	            (int)st, r.intervalLo, r.intervalHi, r.triangleA, r.triangleB, r.distance,
	            r.work.total(), r.work.poseEvaluations, r.work.boundEvaluations, r.work.triangleDistanceEvaluations);
	TASK_CHECK(st == SA::SkinSweepStatus::Hit);
	TASK_CHECK(r.triangleA == 0 && r.triangleB == 1);
	TASK_CHECK(r.intervalHi - r.intervalLo <= tol + 1e-12);
	TASK_CHECK(r.intervalLo <= tExpected + 2e-6 && r.intervalHi >= tExpected - 2e-6);
	TASK_CHECK(r.distance <= delta);
	TASK_CHECK(r.work.total() <= 50000);

	bool ok = false;
	CheckWitnessAgainstOracle(m, r, &ok);
	TASK_CHECK(ok);
	// The flagship witness is the tip vertex (A vertex 0) against sheet interior.
	TASK_CHECK(r.vertexA[0] == 0);
	TASK_CHECK(std::fabs(r.baryA[0] - 1.0) < 1e-4);
	TASK_CHECK(r.baryB[0] > 0.05 && r.baryB[1] > 0.05 && r.baryB[2] > 0.05);

	// Coarse frame grid (spacing 0.2 s, phase 0) must miss the transient.
	{
		double grid[6] = {0.0, 0.2, 0.4, 0.6, 0.8, 1.0};
		std::vector<glm::dmat4> pal; std::vector<glm::dvec3> v;
		bool allSafe = true; double minGrid = 1e9;
		for (double t : grid)
		{
			SA::skineval::BuildPalette(m, t * m.GetAnimation().TicksPerSecond, pal);
			SA::skineval::SkinMeshPositions(m, 0, pal, v);
			glm::dvec3 A[3] = {v[0], v[1], v[2]}, B[3] = {v[3], v[4], v[5]};
			SA::SkinTriangleClosest c;
			SA::SkinSweepTriangleDistance(A[0],A[1],A[2],B[0],B[1],B[2],c);
			minGrid = std::min(minGrid, c.distance);
			if (c.distance <= delta) allSafe = false;
		}
		TASK_CHECK(allSafe);
		TASK_CHECK(minGrid > delta + 0.1); // nearest coarse frame is ~0.316 away
		std::printf("  whip coarse grid min distance=%.4f (> delta %.3f): frames miss the event\n", minGrid, delta);
	}
	// Dense auxiliary scan confirms the narrow window really exists.
	{
		std::vector<glm::dmat4> pal; std::vector<glm::dvec3> v;
		double minD = 1e9; double tMin = -1;
		for (int i = 0; i <= 1000; ++i)
		{
			double t = i / 1000.0;
			SA::skineval::BuildPalette(m, t * m.GetAnimation().TicksPerSecond, pal);
			SA::skineval::SkinMeshPositions(m, 0, pal, v);
			glm::dvec3 A[3] = {v[0], v[1], v[2]}, B[3] = {v[3], v[4], v[5]};
			SA::SkinTriangleClosest c;
			SA::SkinSweepTriangleDistance(A[0],A[1],A[2],B[0],B[1],B[2],c);
			if (c.distance < minD) { minD = c.distance; tMin = t; }
		}
		TASK_CHECK(minD < delta);
		TASK_CHECK(std::fabs(tMin - 0.5) < 0.01);
		std::printf("  whip dense auxiliary min distance=%.6f at t=%.3f\n", minD, tMin);
	}
	return 0;
}

static int CaseClearControls()
{
	using namespace tc;
	// Fast whip with a huge clearance margin -> Clear within budget.
	{
		SA::SkeletalModel m;
		BuildModel(m, WhipSpec(0.3)); // dmin ~= cos(0.3) ~= 0.955
		SA::SkinSweepResult r;
		SA::SkinSweepStatus st = SA::SkinSweepQuery(m, Req(0, 1, 0.05, 1e-5, 50000), r);
		std::printf("  clear-whip status=%d work=%llu\n", (int)st, r.work.total());
		TASK_CHECK(st == SA::SkinSweepStatus::Clear);
		TASK_CHECK(r.work.total() <= 50000);
		TASK_CHECK(r.intervalLo == 0.0 && r.intervalHi == 1.0);
	}
	// Explicitly safe static parallel sheets separated by 5 units.
	{
		ModelSpec s;
		s.vertices = {glm::vec3(0,0,0),glm::vec3(1,0,0),glm::vec3(0,1,0),
		               glm::vec3(0,0,5),glm::vec3(1,0,5),glm::vec3(0,1,5)};
		s.indices = {0,1,2,3,4,5};
		BoneSpec root; root.name="root";
		for (unsigned i=0;i<6;++i) root.weights.push_back({i,1.f});
		s.bones={root};
		SA::SkeletalModel m; BuildModel(m, s);
		SA::SkinSweepResult r;
		SA::SkinSweepStatus st = SA::SkinSweepQuery(m, Req(0, 1, 0.1, 1e-5, 1000), r);
		TASK_CHECK(st == SA::SkinSweepStatus::Clear);
		TASK_CHECK(r.work.total() <= 20); // root bound excludes immediately
		std::printf("  clear-static work=%llu\n", r.work.total());
	}
	return 0;
}

static int CaseInitialContact()
{
	using namespace tc;
	SA::SkeletalModel m;
	BuildModel(m, TouchSpec());
	SA::SkinSweepResult r;
	SA::SkinSweepStatus st = SA::SkinSweepQuery(m, Req(0, 1, 0.01, 1e-5, 5000), r);
	std::printf("  initial-contact status=%d lo=%.6f hi=%.6f d=%.3e pair=%u,%u work=%llu\n",
	            (int)st, r.intervalLo, r.intervalHi, r.distance, r.triangleA, r.triangleB, r.work.total());
	TASK_CHECK(st == SA::SkinSweepStatus::Hit);
	TASK_CHECK(r.intervalLo == 0.0 && r.intervalHi == 0.0);
	TASK_CHECK(r.distance < 1e-10);
	TASK_CHECK(r.triangleA == 0 && r.triangleB == 1);
	bool ok = false; CheckWitnessAgainstOracle(m, r, &ok); TASK_CHECK(ok);
	return 0;
}

static int CaseTranslateEdgeEvent()
{
	using namespace tc;
	SA::SkeletalModel m;
	BuildModel(m, TranslateEdgeSpec());
	const double delta = 0.02, tol = 1e-5;
	// zA(t) = 2 - 4t; B plane z=0.003; earliest |zA-0.003|<=delta on descent:
	// zA = 0.003 + delta = 0.023 -> t_e = (2 - 0.023)/4.
	const double tExpected = (2.0 - (0.003 + delta)) / 4.0;
	SA::SkinSweepResult r;
	SA::SkinSweepStatus st = SA::SkinSweepQuery(m, Req(0, 1, delta, tol, 50000), r);
	std::printf("  translate-edge status=%d lo=%.10f hi=%.10f tE=%.10f d=%.8f work=%llu\n",
	            (int)st, r.intervalLo, r.intervalHi, tExpected, r.distance, r.work.total());
	TASK_CHECK(st == SA::SkinSweepStatus::Hit);
	TASK_CHECK(r.intervalHi - r.intervalLo <= tol + 1e-12);
	TASK_CHECK(r.intervalLo <= tExpected + 2e-6 && r.intervalHi >= tExpected - 2e-6);
	TASK_CHECK(r.distance <= delta);
	TASK_CHECK(r.work.total() <= 50000);
	bool ok = false; CheckWitnessAgainstOracle(m, r, &ok); TASK_CHECK(ok);
	// The approach is driven by the linear translation channel: witness time
	// position must match the analytic z profile.
	std::vector<R3> rv = refSkinnedVertices(m, r.witnessTime * m.GetAnimation().TicksPerSecond);
	double zApex = rv[2].z;
	TASK_CHECK(std::fabs(zApex - (2.0 - 4.0 * r.witnessTime)) < 1e-6);
	return 0;
}

static int CaseHierarchyMultibone()
{
	using namespace tc;
	SA::SkeletalModel m;
	BuildModel(m, HierarchySpec());

	// First verify the shared production evaluator against the independent
	// scalar FK at key boundaries and mid-segment times (this is where
	// non-commuting parent rotations, mismatched key times, multi-weight and
	// non-unit bind all meet).
	double probeTimes[7] = {0.0, 0.2, 0.3, 0.5, 0.7, 0.8, 0.95};
	for (double t : probeTimes)
	{
		std::vector<R3> refV = refSkinnedVertices(m, t * m.GetAnimation().TicksPerSecond);
		std::vector<glm::dmat4> pal; std::vector<glm::dvec3> prodV;
		SA::skineval::BuildPalette(m, t * m.GetAnimation().TicksPerSecond, pal);
		SA::skineval::SkinMeshPositions(m, 0, pal, prodV);
		for (unsigned v = 0; v < m.GetMesh(0).NumVertices; ++v)
		{
			double err = std::max(std::fabs(prodV[v].x - refV[v].x),
			              std::max(std::fabs(prodV[v].y - refV[v].y), std::fabs(prodV[v].z - refV[v].z)));
			if (err > 1e-8)
				std::printf("  hierarchy FK mismatch t=%.3f v=%u err=%.3e\n", t, v, err);
			TASK_CHECK(err < 1e-8);
		}
	}
	std::printf("  hierarchy: production core matches scalar FK at 7 probe times\n");

	// Sweep with a generous threshold; oracle finds the earliest crossing via
	// an independent coarse scan + bisection on the scalar-FK reference distance.
	const double delta = 0.2, tol = 1e-5;
	SA::SkinSweepResult r;
	SA::SkinSweepStatus st = SA::SkinSweepQuery(m, Req(0, 1, delta, tol, 50000), r);
	std::printf("  hierarchy sweep status=%d lo=%.8f hi=%.8f pair=%u,%u d=%.6f work=%llu\n",
	            (int)st, r.intervalLo, r.intervalHi, r.triangleA, r.triangleB, r.distance, r.work.total());
	TASK_CHECK(st == SA::SkinSweepStatus::Hit);
	TASK_CHECK(r.intervalHi - r.intervalLo <= tol + 1e-12);
	TASK_CHECK(r.work.total() <= 50000);
	bool ok = false; CheckWitnessAgainstOracle(m, r, &ok); TASK_CHECK(ok);

	// Independent earliest-event time.
	auto oracleDist = [&](double t)
	{
		std::vector<R3> rv = refSkinnedVertices(m, t); // TPS=1
		R3 A[3] = {rv[0], rv[1], rv[2]}, B[3] = {rv[3], rv[4], rv[5]};
		return refTriangleDistance(A, B);
	};
	double tFirst = -1;
	double prevT = 0, prevD = oracleDist(0);
	for (int i = 1; i <= 2000; ++i)
	{
		double t = i / 2000.0;
		double d = oracleDist(t);
		if (d <= delta)
		{
			double lo = prevT, hi = t;
			for (int b = 0; b < 60; ++b)
			{
				double mid = 0.5 * (lo + hi);
				if (oracleDist(mid) <= delta) hi = mid; else lo = mid;
			}
			tFirst = hi;
			break;
		}
		prevT = t; prevD = d;
	}
	TASK_CHECK(tFirst > 0.0 && tFirst < 1.0);
	TASK_CHECK(r.intervalLo <= tFirst + 3e-6 && r.intervalHi >= tFirst - 3e-6);
	std::printf("  hierarchy oracle earliest t=%.10f vs bracket [%.8f, %.8f]\n", tFirst, r.intervalLo, r.intervalHi);
	return 0;
}

static int CaseTangencyAndTinyBudget()
{
	using namespace tc;
	const double thetaMax = kPi * 0.5 - 0.01;
	SA::SkeletalModel m;
	BuildModel(m, WhipSpec(thetaMax));

	// Measure the exact peak distance produced by the common sampler + kernel
	// at the middle key; use that as delta so the motion is a true tangency
	// (d >= delta everywhere, equality at t=0.5).
	std::vector<glm::dmat4> pal; std::vector<glm::dvec3> v;
	SA::skineval::BuildPalette(m, 0.5 * m.GetAnimation().TicksPerSecond, pal);
	SA::skineval::SkinMeshPositions(m, 0, pal, v);
	glm::dvec3 A[3] = {v[0],v[1],v[2]}, B[3] = {v[3],v[4],v[5]};
	SA::SkinTriangleClosest peak;
	SA::SkinSweepTriangleDistance(A[0],A[1],A[2],B[0],B[1],B[2],peak);
	const double tangentDelta = peak.distance;
	std::printf("  tangency peak d=%.12f set delta=%.12f\n", tangentDelta, tangentDelta);

	SA::SkinSweepResult r;
	SA::SkinSweepStatus st = SA::SkinSweepQuery(m, Req(0, 1, tangentDelta, 1e-5, 50000), r);
	std::printf("  tangency status=%d lo=%.12f hi=%.12f pending=%zu work=%llu\n",
	            (int)st, r.intervalLo, r.intervalHi, r.unresolvedPairs.size(), r.work.total());
	TASK_CHECK(st == SA::SkinSweepStatus::Unresolved);
	TASK_CHECK(r.unresolvedPairs.size() >= 1);
	TASK_CHECK(std::fabs(r.intervalHi - 0.5) < 1e-5);
	TASK_CHECK(r.work.total() <= 50000);
	TASK_CHECK(r.work.total() == r.work.poseEvaluations + r.work.boundEvaluations + r.work.triangleDistanceEvaluations);

	// Deliberately tiny budget must visibly return Unresolved and report the
	// actual counters without exceeding the budget.
	SA::SkinSweepResult rb;
	SA::SkinSweepStatus stb = SA::SkinSweepQuery(m, Req(0, 1, 0.05, 1e-5, 4), rb);
	std::printf("  tiny-budget status=%d work=%llu (pose=%llu bound=%llu dist=%llu)\n",
	            (int)stb, rb.work.total(), rb.work.poseEvaluations, rb.work.boundEvaluations, rb.work.triangleDistanceEvaluations);
	TASK_CHECK(stb == SA::SkinSweepStatus::Unresolved);
	TASK_CHECK(rb.work.total() >= 1);
	TASK_CHECK(rb.work.total() <= 4);
	TASK_CHECK(rb.work.total() == rb.work.poseEvaluations + rb.work.boundEvaluations + rb.work.triangleDistanceEvaluations);
	TASK_CHECK(!rb.unresolvedPairs.empty() || rb.intervalHi > rb.intervalLo);
	return 0;
}

static int ExpectInvalidKeepsResult(const SA::SkeletalModel& m,
                                   const SA::SkinSweepRequest& q,
                                   const SA::SkinSweepResult& sentinel)
{
	SA::SkinSweepResult keep = sentinel;
	SA::SkinSweepStatus s2 = SA::SkinSweepQuery(m, q, keep);
	if (s2 != SA::SkinSweepStatus::Invalid)
	{
		std::printf("FAIL ExpectInvalid: status=%d (expected Invalid)\n", static_cast<int>(s2));
		return 1;
	}
	if (keep.triangleA != 777 || keep.triangleB != 888 ||
	    keep.status != SA::SkinSweepStatus::Hit || keep.intervalLo != 12.5)
	{
		std::printf("FAIL ExpectInvalid: caller result was modified\n");
		return 1;
	}
	return 0;
}

static int CaseInvalidPreservesResult()
{
	using namespace tc;
	SA::SkeletalModel m;
	BuildModel(m, WhipSpec(1.2));

	SA::SkinSweepResult sentinel;
	sentinel.status = SA::SkinSweepStatus::Hit;
	sentinel.triangleA = 777; sentinel.triangleB = 888;
	sentinel.intervalLo = 12.5; sentinel.intervalHi = 13.5;
	sentinel.distance = 0.4242;
	for (int k = 0; k < 3; ++k) { sentinel.baryA[k] = 0.11 * k; sentinel.pointA[k] = 9.0 + k; }

	SA::SkinSweepRequest bad = Req(0, 1, std::numeric_limits<double>::quiet_NaN(), 1e-5, 100);
	SA::SkinSweepStatus st = SA::SkinSweepQuery(m, bad, sentinel);
	TASK_CHECK(st == SA::SkinSweepStatus::Invalid);
	TASK_CHECK(sentinel.status == SA::SkinSweepStatus::Hit);
	TASK_CHECK(sentinel.triangleA == 777 && sentinel.triangleB == 888);
	TASK_CHECK(sentinel.intervalLo == 12.5 && sentinel.intervalHi == 13.5);
	TASK_CHECK(sentinel.distance == 0.4242);
	TASK_CHECK(sentinel.pointA[1] == 10.0);

	// Negative delta / reversed interval / zero budget / bad mesh index.
	TASK_CHECK(ExpectInvalidKeepsResult(m, Req(0, 1, -0.01, 1e-5, 100), sentinel) == 0);
	TASK_CHECK(ExpectInvalidKeepsResult(m, Req(0.5, 0.2, 0.05, 1e-5, 100), sentinel) == 0);
	TASK_CHECK(ExpectInvalidKeepsResult(m, Req(0, 1, 0.05, 1e-5, 0), sentinel) == 0);
	{
		SA::SkinSweepRequest q = Req(0, 1, 0.05, 1e-5, 100); q.meshIndex = 99;
		TASK_CHECK(ExpectInvalidKeepsResult(m, q, sentinel) == 0);
	}
	// Convenience overload reports Invalid.
	SA::SkinSweepResult conv = SA::SkinSweepQuery(m, 0.0, 1.0, -1.0, 1e-5, 100);
	TASK_CHECK(conv.status == SA::SkinSweepStatus::Invalid);

	// Illegal weights (sum != 1) -> Invalid.
	{
		ModelSpec s = TouchSpec();
		s.bones[0].weights[0].second = 0.2f; // vertex 0 now sums 0.2 across the single root bone
		SA::SkeletalModel mw; BuildModel(mw, s);
		SA::SkinSweepResult rr;
		SA::SkinSweepStatus sw = SA::SkinSweepQuery(mw, Req(0, 1, 0.01, 1e-5, 100), rr);
		TASK_CHECK(sw == SA::SkinSweepStatus::Invalid);
	}
	// Out-of-range index -> Invalid.
	{
		ModelSpec s = TouchSpec();
		s.indices[0] = 1234;
		SA::SkeletalModel mw; BuildModel(mw, s);
		SA::SkinSweepResult rr;
		SA::SkinSweepStatus sw = SA::SkinSweepQuery(mw, Req(0, 1, 0.01, 1e-5, 100), rr);
		TASK_CHECK(sw == SA::SkinSweepStatus::Invalid);
	}
	std::printf("CASE invalid: all bad inputs Invalid and caller result preserved OK\n");
	return 0;
}

static int CaseBudget50000()
{
	using namespace tc;
	SA::SkeletalModel m;
	BuildModel(m, DemoSpec()); // 6 triangles, 13 eligible pairs
	SA::SkinSweepResult hit;
	SA::SkinSweepStatus sh = SA::SkinSweepQuery(m, Req(0, 1, 0.05, 1e-5, 50000), hit);
	std::printf("  budget demo Hit status=%d pair=%u,%u t=[%.8f,%.8f] work=%llu\n",
	            (int)sh, hit.triangleA, hit.triangleB, hit.intervalLo, hit.intervalHi, hit.work.total());
	TASK_CHECK(sh == SA::SkinSweepStatus::Hit);
	TASK_CHECK(hit.work.total() <= 50000);
	TASK_CHECK(hit.intervalHi - hit.intervalLo <= 1e-5 + 1e-12);
	SA::SkinSweepResult clr;
	SA::SkinSweepStatus sc = SA::SkinSweepQuery(m, Req(0, 1, 1e-5, 1e-5, 50000), clr);
	std::printf("  budget demo Clear status=%d work=%llu\n", (int)sc, clr.work.total());
	TASK_CHECK(sc == SA::SkinSweepStatus::Clear);
	TASK_CHECK(clr.work.total() <= 50000);
	TASK_CHECK(clr.work.total() == clr.work.poseEvaluations + clr.work.boundEvaluations + clr.work.triangleDistanceEvaluations);
	return 0;
}

// Maximum stated small-fixture size: 16 vertex-disjoint triangles (120
// eligible pairs), one real whip event among them.  Both Hit and Clear must
// finish inside the 50000-unit budget.
static int CaseBudgetSixteenTriangles()
{
	using namespace tc;
	ModelSpec s = WhipSpec(kPi * 0.5 - 0.01); // tri 0 = moving whip A, tri 1 = sheet B
	BoneSpec& sheet = s.bones[2];            // "sheet" bone holds the static vertices
	for (int k = 0; k < 14; ++k)
	{
		unsigned base = static_cast<unsigned>(s.vertices.size());
		double cx = 9.0 + (k % 4) * 2.5;
		double cy = -4.0 + (k / 4) * 2.5;
		double cz = 2.0 + (k % 3) * 1.5;
		s.vertices.push_back(glm::vec3(static_cast<float>(cx), static_cast<float>(cy), static_cast<float>(cz)));
		s.vertices.push_back(glm::vec3(static_cast<float>(cx + 0.8), static_cast<float>(cy), static_cast<float>(cz)));
		s.vertices.push_back(glm::vec3(static_cast<float>(cx), static_cast<float>(cy + 0.8), static_cast<float>(cz + 0.3)));
		s.indices.insert(s.indices.end(), {base, base + 1, base + 2});
		sheet.weights.push_back({base, 1.0f});
		sheet.weights.push_back({base + 1, 1.0f});
		sheet.weights.push_back({base + 2, 1.0f});
	}
	TASK_CHECK(s.indices.size() / 3 == 16);
	TASK_CHECK(s.vertices.size() == 48);

	SA::SkeletalModel m;
	BuildModel(m, s);
	std::vector<std::pair<unsigned, unsigned> > pairs;
	std::string err;
	TASK_CHECK(SA::SkinSweepEnumeratePairs(m, 0, pairs, &err));
	TASK_CHECK(pairs.size() == 120);

	SA::SkinSweepResult hit;
	SA::SkinSweepStatus sh = SA::SkinSweepQuery(m, Req(0, 1, 0.05, 1e-5, 50000), hit);
	std::printf("  16-tri Hit status=%d pair=%u,%u work=%llu (pose=%llu bound=%llu dist=%llu)\n",
	            (int)sh, hit.triangleA, hit.triangleB, hit.work.total(),
	            hit.work.poseEvaluations, hit.work.boundEvaluations, hit.work.triangleDistanceEvaluations);
	TASK_CHECK(sh == SA::SkinSweepStatus::Hit);
	TASK_CHECK(hit.triangleA == 0 && hit.triangleB == 1);
	TASK_CHECK(hit.work.total() <= 50000);

	SA::SkinSweepResult clr;
	SA::SkinSweepStatus sc = SA::SkinSweepQuery(m, Req(0, 1, 1e-5, 1e-5, 50000), clr);
	std::printf("  16-tri Clear status=%d work=%llu\n", (int)sc, clr.work.total());
	TASK_CHECK(sc == SA::SkinSweepStatus::Clear);
	TASK_CHECK(clr.work.total() <= 50000);
	TASK_CHECK(clr.work.total() == clr.work.poseEvaluations + clr.work.boundEvaluations + clr.work.triangleDistanceEvaluations);
	return 0;
}

static int CaseRepeatedAndOrder()
{
	using namespace tc;
	SA::SkeletalModel m;
	BuildModel(m, WhipSpec(kPi * 0.5 - 0.01));
	SA::SkinSweepResult a = SA::SkinSweepQuery(m, Req(0, 1, 0.05, 1e-5, 50000));
	SA::SkinSweepResult b = SA::SkinSweepQuery(m, Req(0, 1, 0.05, 1e-5, 50000));
	TASK_CHECK(a.status == SA::SkinSweepStatus::Hit && b.status == SA::SkinSweepStatus::Hit);
	TASK_CHECK(a.intervalLo == b.intervalLo && a.intervalHi == b.intervalHi);
	TASK_CHECK(a.triangleA == b.triangleA && a.triangleB == b.triangleB);
	TASK_CHECK(std::fabs(a.distance - b.distance) < 1e-12);

	// Sub-intervals queried in reverse chronological order are independent.
	SA::SkinSweepResult early = SA::SkinSweepQuery(m, Req(0, 0.45, 0.05, 1e-5, 50000));
	SA::SkinSweepResult mid = SA::SkinSweepQuery(m, Req(0.46, 0.5, 0.05, 1e-5, 50000));
	SA::SkinSweepResult late = SA::SkinSweepQuery(m, Req(0.52, 1.0, 0.05, 1e-5, 50000));
	std::printf("  order: [0,.45]=%d [.46,.5]=%d [.52,1]=%d\n",
	            (int)early.status, (int)mid.status, (int)late.status);
	TASK_CHECK(early.status == SA::SkinSweepStatus::Clear); // entry ~0.487 outside
	TASK_CHECK(mid.status == SA::SkinSweepStatus::Hit);
	TASK_CHECK(late.status == SA::SkinSweepStatus::Clear); // exit ~0.513 before 0.52

	// Timebase conversion: same motion in seconds expressed with TPS=2 and
	// Duration=2 ticks (all key times doubled).  The seconds-domain result
	// must be identical to the TPS=1 model.
	{
		ModelSpec s2 = WhipSpec(kPi * 0.5 - 0.01);
		s2.tps = 2.0f; s2.duration = 2.0f;
		for (TrackSpec& tr : s2.tracks)
		{
			for (auto& k : tr.pos) k.second *= 2.0f;
			for (auto& k : tr.rot) k.second *= 2.0f;
		}
		SA::SkeletalModel m2;
		BuildModel(m2, s2);
		SA::SkinSweepResult r2 = SA::SkinSweepQuery(m2, Req(0, 1, 0.05, 1e-5, 50000));
		TASK_CHECK(r2.status == SA::SkinSweepStatus::Hit);
		TASK_CHECK(std::fabs(r2.intervalLo - a.intervalLo) < 1e-6);
		TASK_CHECK(std::fabs(r2.witnessTime - a.witnessTime) < 1e-6);
		std::printf("  tps-scaling: TPS=2 reproduces bracket [%.10f, %.10f]\n", r2.intervalLo, r2.intervalHi);
	}
	return 0;
}

// ---------------------------------------------------------------------------
// Test cases: first_event group (also writes sweep.csv)
// ---------------------------------------------------------------------------

static int CaseFirstEventCsv()
{
	using namespace tc;
	SA::SkeletalModel m;
	BuildModel(m, DemoSpec());

	SA::SkinSweepResult hit;
	SA::SkinSweepStatus sh = SA::SkinSweepQuery(m, Req(0, 1, 0.05, 1e-5, 50000), hit);
	TASK_CHECK(sh == SA::SkinSweepStatus::Hit);
	TASK_CHECK(hit.triangleA == 0 && hit.triangleB == 1);
	TASK_CHECK(hit.intervalHi - hit.intervalLo <= 1e-5 + 1e-12);
	bool ok = false; CheckWitnessAgainstOracle(m, hit, &ok); TASK_CHECK(ok);
	TASK_CHECK(hit.work.total() <= 50000);

	SA::SkinSweepResult clr;
	SA::SkinSweepStatus sc = SA::SkinSweepQuery(m, Req(0, 1, 1e-5, 1e-5, 50000), clr);
	TASK_CHECK(sc == SA::SkinSweepStatus::Clear);

	// Write the demonstration CSV only after the actual query results pass.
	const char* paths[2] = {".task-build/sweep.csv", "sweep.csv"};
	std::ofstream csv;
	const char* usedPath = nullptr;
	for (const char* p : paths)
	{
		csv.open(p, std::ios::out | std::ios::trunc);
		if (csv.is_open()) { usedPath = p; break; }
	}
	TASK_CHECK(csv.is_open());
	csv << "status,mesh,delta,time_tolerance,interval_lo,interval_hi,witness_time,distance,"
	       "tri_a,tri_b,vertex_a0,vertex_a1,vertex_a2,vertex_b0,vertex_b1,vertex_b2,"
	       "bary_a0,bary_a1,bary_a2,bary_b0,bary_b1,bary_b2,"
	       "point_a_x,point_a_y,point_a_z,point_b_x,point_b_y,point_b_z,"
	       "work_pose,work_bound,work_dist,work_total\n";

	std::vector<std::string> hitRow;
	hitRow.push_back("Hit"); hitRow.push_back("0"); hitRow.push_back(Num(0.05)); hitRow.push_back(Num(1e-5));
	hitRow.push_back(Num(hit.intervalLo)); hitRow.push_back(Num(hit.intervalHi));
	hitRow.push_back(Num(hit.witnessTime)); hitRow.push_back(Num(hit.distance));
	hitRow.push_back(Num(hit.triangleA)); hitRow.push_back(Num(hit.triangleB));
	for (int k = 0; k < 3; ++k) hitRow.push_back(Num(hit.vertexA[k]));
	for (int k = 0; k < 3; ++k) hitRow.push_back(Num(hit.vertexB[k]));
	for (int k = 0; k < 3; ++k) hitRow.push_back(Num(hit.baryA[k]));
	for (int k = 0; k < 3; ++k) hitRow.push_back(Num(hit.baryB[k]));
	for (int k = 0; k < 3; ++k) hitRow.push_back(Num(hit.pointA[k]));
	for (int k = 0; k < 3; ++k) hitRow.push_back(Num(hit.pointB[k]));
	hitRow.push_back(Num(hit.work.poseEvaluations));
	hitRow.push_back(Num(hit.work.boundEvaluations));
	hitRow.push_back(Num(hit.work.triangleDistanceEvaluations));
	hitRow.push_back(Num(hit.work.total()));
	TASK_CHECK(hitRow.size() == 32);
	csv << CsvRow(hitRow) << '\n';

	std::vector<std::string> clearRow(32, "");
	clearRow[0] = "Clear"; clearRow[1] = "0"; clearRow[2] = Num(1e-5); clearRow[3] = Num(1e-5);
	clearRow[4] = Num(clr.intervalLo); clearRow[5] = Num(clr.intervalHi);
	clearRow[28] = Num(clr.work.poseEvaluations);
	clearRow[29] = Num(clr.work.boundEvaluations);
	clearRow[30] = Num(clr.work.triangleDistanceEvaluations);
	clearRow[31] = Num(clr.work.total());
	csv << CsvRow(clearRow) << '\n';
	csv.close();
	std::printf("  first_event CSV written to %s (hit d=%.6f t=[%.9f,%.9f])\n",
	            usedPath ? usedPath : "?", hit.distance, hit.intervalLo, hit.intervalHi);

	// Read it back and check the required content.
	std::ifstream in(usedPath);
	TASK_CHECK(in.is_open());
	std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	TASK_CHECK(content.find("status,mesh,delta") != std::string::npos);
	TASK_CHECK(content.find("Hit,") != std::string::npos);
	TASK_CHECK(content.find("Clear,") != std::string::npos);
	TASK_CHECK(content.find("bary_a0") != std::string::npos);
	TASK_CHECK(content.find(",0,1,") != std::string::npos); // hit faces tri_a=0 tri_b=1
	return 0;
}

// ---------------------------------------------------------------------------
// Test cases: playback group
// ---------------------------------------------------------------------------

static int CasePlaybackEquivalence()
{
	using namespace tc;
	SA::SkeletalModel mA, mB;
	BuildModel(mA, DemoSpec());
	BuildModel(mB, DemoSpec());

	mA.Update(0.0f); mB.Update(0.0f);

	// Snapshot all public playback state of A.
	std::vector<glm::vec3> snapV(mA.GetMesh(0).NumVertices);
	std::vector<glm::mat4> snapF(mA.GetSkeleton().Bones.size());
	for (unsigned i = 0; i < mA.GetMesh(0).NumVertices; ++i)
		snapV[i] = mA.GetMesh(0).pTransformedVertices[i];
	for (unsigned i = 0; i < mA.GetSkeleton().Bones.size(); ++i)
		snapF[i] = mA.GetSkeleton().Bones[i].FinalTransformation;

	// Query A (Hit) -- must not touch playback state.
	SA::SkinSweepResult qr;
	SA::SkinSweepStatus qs = SA::SkinSweepQuery(mA, Req(0, 1, 0.05, 1e-5, 50000), qr);
	TASK_CHECK(qs == SA::SkinSweepStatus::Hit);
	for (unsigned i = 0; i < mA.GetMesh(0).NumVertices; ++i)
		TASK_CHECK(mA.GetMesh(0).pTransformedVertices[i] == snapV[i]);
	for (unsigned i = 0; i < mA.GetSkeleton().Bones.size(); ++i)
		TASK_CHECK(mA.GetSkeleton().Bones[i].FinalTransformation == snapF[i]);

	// Advance both identically; the next Update on the queried character must
	// be bit-for-bit identical to the never-queried independent character.
	mA.Update(0.2f); mB.Update(0.2f);
	for (unsigned i = 0; i < mA.GetMesh(0).NumVertices; ++i)
		TASK_CHECK(mA.GetMesh(0).pTransformedVertices[i] == mB.GetMesh(0).pTransformedVertices[i]);
	for (unsigned i = 0; i < mA.GetSkeleton().Bones.size(); ++i)
		TASK_CHECK(mA.GetSkeleton().Bones[i].FinalTransformation == mB.GetSkeleton().Bones[i].FinalTransformation);

	// Query again between frames, then keep stepping.
	SA::SkinSweepResult qr2;
	TASK_CHECK(SA::SkinSweepQuery(mA, Req(0, 1, 0.05, 1e-5, 50000), qr2) == SA::SkinSweepStatus::Hit);
	for (int step = 0; step < 6; ++step)
	{
		mA.Update(0.1f); mB.Update(0.1f);
		for (unsigned i = 0; i < mA.GetMesh(0).NumVertices; ++i)
			TASK_CHECK(mA.GetMesh(0).pTransformedVertices[i] == mB.GetMesh(0).pTransformedVertices[i]);
		for (unsigned i = 0; i < mA.GetSkeleton().Bones.size(); ++i)
			TASK_CHECK(mA.GetSkeleton().Bones[i].FinalTransformation == mB.GetSkeleton().Bones[i].FinalTransformation);
	}
	std::printf("  playback: queried character stays identical to independent character across 8 Updates\n");

	// Two independent characters queried separately agree.
	SA::SkinSweepResult qA = SA::SkinSweepQuery(mA, Req(0, 1, 0.05, 1e-5, 50000));
	SA::SkinSweepResult qB2 = SA::SkinSweepQuery(mB, Req(0, 1, 0.05, 1e-5, 50000));
	TASK_CHECK(qA.status == qB2.status && qA.intervalLo == qB2.intervalLo && qA.intervalHi == qB2.intervalHi);
	return 0;
}

static int CaseFloatPlaybackAgreement()
{
	using namespace tc;
	const double thetaMax = kPi * 0.5 - 0.01;
	double times[5] = {0.13, 0.37, 0.487, 0.62, 0.9};
	for (double t : times)
	{
		SA::SkeletalModel m;
		BuildModel(m, WhipSpec(thetaMax));
		m.Update(static_cast<float>(t)); // single delta from cursor 0; TPS=1

		// Double core at the exact requested seconds vs float playback output.
		std::vector<glm::dmat4> pal; std::vector<glm::dvec3> dv;
		SA::skineval::BuildPalette(m, t * m.GetAnimation().TicksPerSecond, pal);
		SA::skineval::SkinMeshPositions(m, 0, pal, dv);
		double maxErr = 0;
		for (unsigned i = 0; i < m.GetMesh(0).NumVertices; ++i)
		{
			glm::vec3 fv = m.GetMesh(0).pTransformedVertices[i];
			maxErr = std::max(maxErr, std::fabs(static_cast<double>(fv.x) - dv[i].x));
			maxErr = std::max(maxErr, std::fabs(static_cast<double>(fv.y) - dv[i].y));
			maxErr = std::max(maxErr, std::fabs(static_cast<double>(fv.z) - dv[i].z));
		}
		std::printf("  float agreement t=%.3f maxErr=%.3e\n", t, maxErr);
		TASK_CHECK(maxErr < 2e-5); // contract: ordinary float playback agrees within 2e-5
	}
	// Baseline-style analytic spot check through the public Update path.
	{
		SA::SkeletalModel m;
		SA::sBone b{}; b.Name = "root"; b.NodeTransform = b.OffsetMatrix = glm::mat4(1);
		b.NumWeights = 1; b.pWeights = new SA::sWeight[1]{{0, 1}}; b.NumChildren = 0; b.pChildren = nullptr;
		m.GetSkeleton().Bones.push_back(b);
		SA::sAnimatedMesh mesh{}; mesh.NumVertices = 1;
		mesh.pVertices = new glm::vec3[1]{glm::vec3(1, 0, 0)};
		mesh.pNormals = new glm::vec3[1]{glm::vec3(0, 0, 1)};
		mesh.pTransformedVertices = new glm::vec3[1];
		mesh.pTransformedNormals = new glm::vec3[1];
		mesh.NumIndices = 0; mesh.pIndices = nullptr;
		m.AddMesh(mesh);
		auto& a = m.GetAnimation(); a.Duration = 2; a.TicksPerSecond = 1;
		SA::sNodeAnimation tr; tr.Name = "root";
		tr.PositionKeys.push_back({glm::vec3(0), 0});
		tr.RotationKeys.push_back({QID(), 0});
		tr.RotationKeys.push_back({glm::angleAxis(glm::radians(120.0f), glm::vec3(0, 0, 1)), 2});
		a.NodeAnimations.push_back(tr);
		m.Update(0.5f);
		glm::vec3 v = m.GetMesh(0).pTransformedVertices[0];
		TASK_CHECK(std::fabs(v.x - std::sqrt(3.0) / 2.0) < 2e-6);
		TASK_CHECK(std::fabs(v.y - 0.5) < 2e-6);
	}
	return 0;
}

// Two independent whip subsystems in one mesh produce two eligible pairs
// with events at different times (~0.29 s and ~0.68 s).  The full-interval
// query must return the EARLY pair; a late-only sub-interval must return the
// late pair.  This proves time-ordered candidate handling (a later witness can
// never make the solver return before the earlier event is excluded).
static int CaseTwoPairsDifferentTimes()
{
	using namespace tc;
	ModelSpec s;
	s.tps = 1.0f; s.duration = 1.0f;
	BoneSpec root; root.name = "root";
	s.bones.push_back(root);

	const double theta = kPi * 0.5 - 0.01;
	const double delta = 0.05, tol = 1e-5;

	// Returns the analytic first-entry time for a whip whose cusp is at midSec.
	auto analyticEntry = [&](const SA::SkeletalModel& m, unsigned trackIdx, double midSec)
	{
		const SA::sNodeAnimation& tr = m.GetAnimation().NodeAnimations[trackIdx];
		Q4 q0{tr.RotationKeys[0].Value.w, tr.RotationKeys[0].Value.x, tr.RotationKeys[0].Value.y, tr.RotationKeys[0].Value.z};
		Q4 qm{tr.RotationKeys[1].Value.w, tr.RotationKeys[1].Value.x, tr.RotationKeys[1].Value.y, tr.RotationKeys[1].Value.z};
		q0 = qNorm(q0); qm = qNorm(qm);
		double dot = std::fabs(q0.w * qm.w + q0.x * qm.x + q0.y * qm.y + q0.z * qm.z);
		double thetaMid = 2.0 * std::acos(std::max(-1.0, std::min(1.0, dot)));
		double mStored = static_cast<double>(tr.RotationKeys[1].Time);
		(void)midSec;
		return mStored * std::acos(delta) / thetaMid;
	};

	auto addWhip = [&](double midSec, const glm::vec3& off, const char* fingerName, const char* sheetName)
	{
		unsigned vbase = static_cast<unsigned>(s.vertices.size());
		s.vertices.push_back(glm::vec3(0, 0, 1));
		s.vertices.push_back(glm::vec3(-0.3f, 0.4f, 1.2f));
		s.vertices.push_back(glm::vec3(-0.3f, -0.4f, 1.2f));
		s.vertices.push_back(glm::vec3(-3, -3, 0));
		s.vertices.push_back(glm::vec3(3, -3, 0));
		s.vertices.push_back(glm::vec3(0, 4, 0));
		s.indices.insert(s.indices.end(), {vbase + 0, vbase + 1, vbase + 2,
		                                  vbase + 3, vbase + 4, vbase + 5});

		unsigned fingerIdx = static_cast<unsigned>(s.bones.size());
		BoneSpec finger; finger.name = fingerName;
		finger.weights = {{vbase + 0, 1.0f}, {vbase + 1, 1.0f}, {vbase + 2, 1.0f}};
		s.bones.push_back(finger);

		unsigned sheetIdx = static_cast<unsigned>(s.bones.size());
		BoneSpec sheet; sheet.name = sheetName;
		sheet.node = glm::translate(glm::mat4(1.0f), off);
		sheet.weights = {{vbase + 3, 1.0f}, {vbase + 4, 1.0f}, {vbase + 5, 1.0f}};
		s.bones.push_back(sheet);

		s.bones[0].children.push_back(fingerIdx);
		s.bones[0].children.push_back(sheetIdx);

		TrackSpec tr; tr.name = fingerName;
		tr.pos.push_back({off, 0.0f}); // single constant offset key
		tr.rot.push_back({QID(), 0.0f});
		tr.rot.push_back({QY(theta), static_cast<float>(midSec)});
		tr.rot.push_back({QID(), 1.0f});
		s.tracks.push_back(tr);
	};

	addWhip(0.30, glm::vec3(0, 0, 0), "fingerA", "sheetA");   // early event ~0.292
	addWhip(0.70, glm::vec3(8, 0, 0), "fingerB", "sheetB");   // late event ~0.682

	SA::SkeletalModel m;
	BuildModel(m, s);
	std::vector<std::pair<unsigned, unsigned> > pairs;
	std::string err;
	TASK_CHECK(SA::SkinSweepEnumeratePairs(m, 0, pairs, &err));
	TASK_CHECK(pairs.size() == 6); // 4 triangles, no shared indices

	const double tEarly = analyticEntry(m, 0, 0.30);
	const double tLate = analyticEntry(m, 1, 0.70);
	std::printf("  two-pair analytic entries: early=%.10f late=%.10f\n", tEarly, tLate);
	TASK_CHECK(tEarly < 0.35 && tLate > 0.60);

	// Full interval: the earliest event must be subsystem A pair (tri 0,1).
	SA::SkinSweepResult all;
	SA::SkinSweepStatus stAll = SA::SkinSweepQuery(m, Req(0, 1, delta, tol, 50000), all);
	std::printf("  two-pair full status=%d pair=%u,%u bracket=[%.9f,%.9f] d=%.6f work=%llu\n",
	            (int)stAll, all.triangleA, all.triangleB, all.intervalLo, all.intervalHi, all.distance, all.work.total());
	TASK_CHECK(stAll == SA::SkinSweepStatus::Hit);
	TASK_CHECK(all.triangleA == 0 && all.triangleB == 1);
	TASK_CHECK(all.intervalHi - all.intervalLo <= tol + 1e-12);
	TASK_CHECK(all.intervalLo <= tEarly + 2e-6 && all.intervalHi >= tEarly - 2e-6);
	TASK_CHECK(all.work.total() <= 50000);
	bool ok = false; CheckWitnessAgainstOracle(m, all, &ok); TASK_CHECK(ok);

	// Late-only sub-interval [0.5,1]: early subsystem is already safe; the
	// late pair (tri 2,3) must be reported.
	SA::SkinSweepResult late;
	SA::SkinSweepStatus stLate = SA::SkinSweepQuery(m, Req(0.5, 1.0, delta, tol, 50000), late);
	std::printf("  two-pair late-window status=%d pair=%u,%u bracket=[%.9f,%.9f]\n",
	            (int)stLate, late.triangleA, late.triangleB, late.intervalLo, late.intervalHi);
	TASK_CHECK(stLate == SA::SkinSweepStatus::Hit);
	TASK_CHECK(late.triangleA == 2 && late.triangleB == 3);
	TASK_CHECK(late.intervalLo <= tLate + 3e-6 && late.intervalHi >= tLate - 3e-6);
	bool okLate = false; CheckWitnessAgainstOracle(m, late, &okLate); TASK_CHECK(okLate);

	// An interval covering only the early window must not report the late pair.
	SA::SkinSweepResult earlyOnly;
	SA::SkinSweepStatus stEarly = SA::SkinSweepQuery(m, Req(0.2, 0.4, delta, tol, 50000), earlyOnly);
	TASK_CHECK(stEarly == SA::SkinSweepStatus::Hit);
	TASK_CHECK(earlyOnly.triangleA == 0 && earlyOnly.triangleB == 1);
	return 0;
}

// ---------------------------------------------------------------------------
// Registration
// ---------------------------------------------------------------------------

const struct task_case task_cases[] = {
	{"sweep", "geometry_kernel_features", CaseGeometryKernel},
	{"sweep", "pair_enumeration_shared_vertices", CasePairEnumeration},
	{"sweep", "whip_narrow_transient_hit", CaseWhipNarrowHit},
	{"sweep", "clear_controls", CaseClearControls},
	{"sweep", "initial_contact_zero_bracket", CaseInitialContact},
	{"sweep", "translate_edge_event", CaseTranslateEdgeEvent},
	{"sweep", "hierarchy_multibone_scalar_fk", CaseHierarchyMultibone},
	{"sweep", "tangency_and_tiny_budget_unresolved", CaseTangencyAndTinyBudget},
	{"sweep", "invalid_preserves_old_result", CaseInvalidPreservesResult},
	{"sweep", "budget_50000_demo_scene", CaseBudget50000},
	{"sweep", "budget_16_triangles_120_pairs", CaseBudgetSixteenTriangles},
	{"sweep", "repeated_and_interval_order", CaseRepeatedAndOrder},
	{"sweep", "two_pairs_different_event_times", CaseTwoPairsDifferentTimes},
	{"first_event", "demo_model_sweep_csv", CaseFirstEventCsv},
	{"playback", "query_then_update_matches_independent", CasePlaybackEquivalence},
	{"playback", "float_playback_agreement", CaseFloatPlaybackAgreement},
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

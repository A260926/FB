/*
 * Hard chart constraint tests for xatlas.
 * Registered with the task_support driver: grouping, parameterization and lifecycle groups.
 * No main() is defined here; task_support/driver.c provides it.
 */
#include "source/xatlas/xatlas.h"
#include "task_support/check.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <vector>

namespace {

const float kPixelEpsilon = 1e-5f;

struct Vec2
{
	float x, y;
};

struct Tri2
{
	Vec2 v[3];
	uint32_t face;
};

static float cross2(const Vec2 &a, const Vec2 &b)
{
	return a.x * b.y - a.y * b.x;
}

static Vec2 sub2(const Vec2 &a, const Vec2 &b)
{
	return Vec2{ a.x - b.x, a.y - b.y };
}

static float triArea2(const Tri2 &t)
{
	return 0.5f * cross2(sub2(t.v[1], t.v[0]), sub2(t.v[2], t.v[0]));
}

// Strict interior segment intersection. Shared endpoints and collinear edge contact do not count,
// matching the rule that neighbouring triangles touching along an edge are not overlapping.
static bool segmentsCross(const Vec2 &p1, const Vec2 &p2, const Vec2 &q1, const Vec2 &q2)
{
	const Vec2 r = sub2(p2, p1);
	const Vec2 s = sub2(q2, q1);
	const float rxs = cross2(r, s);
	if (std::fabs(rxs) <= kPixelEpsilon)
		return false;
	const Vec2 qp = sub2(q1, p1);
	const float t = cross2(qp, s) / rxs;
	const float u = cross2(qp, r) / rxs;
	return t > kPixelEpsilon && t < 1.0f - kPixelEpsilon && u > kPixelEpsilon && u < 1.0f - kPixelEpsilon;
}

static bool trianglesIntersect(const Tri2 &a, const Tri2 &b)
{
	for (int i = 0; i < 3; i++) {
		for (int j = 0; j < 3; j++) {
			if (segmentsCross(a.v[i], a.v[(i + 1) % 3], b.v[j], b.v[(j + 1) % 3]))
				return true;
		}
	}
	return false;
}

struct TestMesh
{
	std::vector<float> positions;
	std::vector<uint32_t> indices;
	std::vector<uint32_t> materials;
	uint32_t vertexCount = 0;
	uint32_t faceCount = 0;

	xatlas::MeshDecl decl()
	{
		xatlas::MeshDecl d;
		d.vertexPositionData = positions.data();
		d.vertexCount = vertexCount;
		d.vertexPositionStride = sizeof(float) * 3;
		d.indexData = indices.data();
		d.indexCount = (uint32_t)indices.size();
		d.indexFormat = xatlas::IndexFormat::UInt32;
		return d;
	}
};

// Coplanar grid of nx by nz square cells, two triangles each, wound consistently.
static TestMesh makePlaneGrid(uint32_t nx, uint32_t nz)
{
	TestMesh m;
	m.vertexCount = (nx + 1) * (nz + 1);
	m.positions.resize(m.vertexCount * 3);
	for (uint32_t z = 0; z <= nz; z++) {
		for (uint32_t x = 0; x <= nx; x++) {
			float *p = &m.positions[((z * (nx + 1)) + x) * 3];
			p[0] = float(x);
			p[1] = 0.0f;
			p[2] = float(z);
		}
	}
	auto vid = [&](uint32_t x, uint32_t z) { return z * (nx + 1) + x; };
	for (uint32_t z = 0; z < nz; z++) {
		for (uint32_t x = 0; x < nx; x++) {
			const uint32_t a = vid(x, z), b = vid(x + 1, z), c = vid(x + 1, z + 1), d = vid(x, z + 1);
			m.indices.push_back(a); m.indices.push_back(b); m.indices.push_back(c);
			m.indices.push_back(a); m.indices.push_back(c); m.indices.push_back(d);
		}
	}
	m.faceCount = (uint32_t)m.indices.size() / 3;
	m.materials.assign(m.faceCount, 0);
	return m;
}

// Half cylinder side patch: a topological disk bent 180 degrees, so no plane projection can
// avoid flipped triangles. nSeg divisions around the half circle, nAxial along the axis.
static TestMesh makeHalfCylinder(uint32_t nSeg, uint32_t nAxial, float radius = 1.0f)
{
	TestMesh m;
	m.vertexCount = (nSeg + 1) * (nAxial + 1);
	m.positions.resize(m.vertexCount * 3);
	for (uint32_t a = 0; a <= nAxial; a++) {
		for (uint32_t s = 0; s <= nSeg; s++) {
			const float theta = 3.14159265358979323846f * float(s) / float(nSeg);
			float *p = &m.positions[((a * (nSeg + 1)) + s) * 3];
			p[0] = radius * cosf(theta);
			p[1] = radius * sinf(theta);
			p[2] = float(a);
		}
	}
	auto vid = [&](uint32_t s, uint32_t a) { return a * (nSeg + 1) + s; };
	for (uint32_t a = 0; a < nAxial; a++) {
		for (uint32_t s = 0; s < nSeg; s++) {
			const uint32_t p0 = vid(s, a), p1 = vid(s + 1, a), p2 = vid(s + 1, a + 1), p3 = vid(s, a + 1);
			m.indices.push_back(p0); m.indices.push_back(p1); m.indices.push_back(p2);
			m.indices.push_back(p0); m.indices.push_back(p2); m.indices.push_back(p3);
		}
	}
	m.faceCount = (uint32_t)m.indices.size() / 3;
	m.materials.assign(m.faceCount, 0);
	return m;
}

// Find the corner of face f whose directed edge runs v0 -> v1.
static int cornerOfEdge(const TestMesh &m, uint32_t f, uint32_t v0, uint32_t v1)
{
	for (int c = 0; c < 3; c++) {
		const uint32_t a = m.indices[f * 3 + c];
		const uint32_t b = m.indices[f * 3 + (c + 1) % 3];
		if (a == v0 && b == v1)
			return c;
	}
	return -1;
}

static void markEdge(std::vector<uint8_t> &flags, const TestMesh &m, uint32_t v0, uint32_t v1, uint8_t value)
{
	for (uint32_t f = 0; f < m.faceCount; f++) {
		const int c = cornerOfEdge(m, f, v0, v1);
		if (c >= 0)
			flags[f * 3 + c] = value;
		const int c2 = cornerOfEdge(m, f, v1, v0);
		if (c2 >= 0)
			flags[f * 3 + c2] = value;
	}
}

// Mark every internal shared edge of the mesh as a hard join.
static void joinAllInternalEdges(std::vector<uint8_t> &flags, const TestMesh &m)
{
	flags.assign(m.faceCount * 3, 0);
	std::map<std::pair<uint32_t, uint32_t>, uint32_t> edgeFace;
	for (uint32_t f = 0; f < m.faceCount; f++) {
		for (int c = 0; c < 3; c++) {
			const uint32_t a = m.indices[f * 3 + c];
			const uint32_t b = m.indices[f * 3 + (c + 1) % 3];
			edgeFace[std::make_pair(a, b)] = f;
		}
	}
	for (uint32_t f = 0; f < m.faceCount; f++) {
		for (int c = 0; c < 3; c++) {
			const uint32_t a = m.indices[f * 3 + c];
			const uint32_t b = m.indices[f * 3 + (c + 1) % 3];
			if (edgeFace.find(std::make_pair(b, a)) != edgeFace.end())
				flags[f * 3 + c] = 2;
		}
	}
}

// Cut all edges separating grid column x-1 from column x (runs across the full strip width).
static void cutGridColumnBoundary(std::vector<uint8_t> &flags, const TestMesh &m, uint32_t nx, uint32_t nz, uint32_t x)
{
	auto vid = [&](uint32_t gx, uint32_t gz) { return gz * (nx + 1) + gx; };
	for (uint32_t z = 0; z < nz; z++) {
		markEdge(flags, m, vid(x, z), vid(x, z + 1), 1);
	}
}

struct FaceChart
{
	std::map<uint32_t, int32_t> faceToChart;
	std::map<int32_t, std::vector<uint32_t> > chartFaces;
};

// Build a face -> global chart index map from a packed output mesh and check per-corner xrefs.
static bool buildFaceChartAndXrefs(xatlas::Atlas *atlas, uint32_t meshIndex, const TestMesh &input, FaceChart &out)
{
	const xatlas::Mesh &m = atlas->meshes[meshIndex];
	if (m.indexCount != input.indices.size())
		return false;
	for (uint32_t f = 0; f < input.faceCount; f++) {
		for (int c = 0; c < 3; c++) {
			const uint32_t outVertex = m.indexArray[f * 3 + c];
			const xatlas::Vertex &v = m.vertexArray[outVertex];
			if (v.xref != input.indices[f * 3 + c])
				return false; // Per-corner xref must trace back to the input.
			if (v.chartIndex < 0)
				return false;
			out.faceToChart[f] = v.chartIndex;
		}
	}
	for (std::map<uint32_t, int32_t>::const_iterator it = out.faceToChart.begin(); it != out.faceToChart.end(); ++it)
		out.chartFaces[it->second].push_back(it->first);
	return true;
}

// Every valid input face appears exactly once across Chart.faceArray, and chart/atlas indices agree.
static bool checkFaceCoverage(xatlas::Atlas *atlas, uint32_t meshIndex, uint32_t faceCount)
{
	const xatlas::Mesh &m = atlas->meshes[meshIndex];
	std::set<uint32_t> seen;
	uint32_t totalChartFaces = 0;
	for (uint32_t c = 0; c < m.chartCount; c++) {
		const xatlas::Chart &chart = m.chartArray[c];
		totalChartFaces += chart.faceCount;
		for (uint32_t j = 0; j < chart.faceCount; j++) {
			const uint32_t f = chart.faceArray[j];
			if (f >= faceCount || !seen.insert(f).second)
				return false;
		}
	}
	if (totalChartFaces != faceCount || seen.size() != faceCount)
		return false;
	for (uint32_t f = 0; f < faceCount; f++) {
		if (!seen.count(f))
			return false;
	}
	return true;
}

// Independent geometric assertions: nonzero, consistently wound UV area for every triangle and
// no interior intersection between non-adjacent triangles of the same chart.
static bool checkChartGeometry(xatlas::Atlas *atlas, uint32_t meshIndex, const TestMesh &input)
{
	const xatlas::Mesh &m = atlas->meshes[meshIndex];
	std::map<int32_t, std::vector<Tri2> > chartTris;
	std::map<int32_t, std::set<uint32_t> > chartInputVerts;
	for (uint32_t f = 0; f < input.faceCount; f++) {
		const int32_t chart = m.vertexArray[m.indexArray[f * 3]].chartIndex;
		Tri2 t;
		t.face = f;
		for (int c = 0; c < 3; c++) {
			const xatlas::Vertex &v = m.vertexArray[m.indexArray[f * 3 + c]];
			if (v.chartIndex != chart)
				return false;
			t.v[c] = Vec2{ v.uv[0], v.uv[1] };
			chartInputVerts[chart].insert(input.indices[f * 3 + c]);
		}
		const float area = triArea2(t);
		if (!std::isfinite(area) || std::fabs(area) <= kPixelEpsilon)
			return false;
		chartTris[chart].push_back(t);
	}
	for (std::map<int32_t, std::vector<Tri2> >::iterator it = chartTris.begin(); it != chartTris.end(); ++it) {
		const std::vector<Tri2> &tris = it->second;
		float sign = 0.0f;
		for (size_t i = 0; i < tris.size(); i++) {
			const float area = triArea2(tris[i]);
			if (sign == 0.0f)
				sign = area > 0.0f ? 1.0f : -1.0f;
			if ((sign > 0.0f && area <= 0.0f) || (sign < 0.0f && area >= 0.0f))
				return false; // Winding must be consistent inside a chart.
		}
		const std::set<uint32_t> &verts = chartInputVerts[it->first];
		for (size_t i = 0; i < tris.size(); i++) {
			for (size_t j = i + 1; j < tris.size(); j++) {
				// Adjacent triangles share an input vertex; edge contact is allowed.
				bool adjacent = false;
				for (int c = 0; c < 3 && !adjacent; c++) {
					if (verts.count(input.indices[tris[j].face * 3 + c]))
						adjacent = true;
				}
				if (adjacent)
					continue;
				if (trianglesIntersect(tris[i], tris[j]))
					return false;
			}
		}
	}
	return true;
}

static bool addSingleMesh(xatlas::Atlas *atlas, const TestMesh &m, const uint32_t *materials = nullptr)
{
	xatlas::MeshDecl d;
	d.vertexPositionData = m.positions.data();
	d.vertexCount = m.vertexCount;
	d.vertexPositionStride = sizeof(float) * 3;
	d.indexData = m.indices.data();
	d.indexCount = (uint32_t)m.indices.size();
	d.indexFormat = xatlas::IndexFormat::UInt32;
	if (materials) {
		d.faceMaterialData = materials;
		d.faceCount = m.faceCount;
	}
	return xatlas::AddMesh(atlas, d) == xatlas::AddMeshError::Success;
}

static bool constrain(xatlas::Atlas *atlas, uint32_t meshIndex, const std::vector<uint8_t> &flags)
{
	return xatlas::SetMeshChartConstraints(atlas, meshIndex, flags.data(), (uint32_t)flags.size());
}

// ---------------------------------------------------------------------------------------
// grouping
// ---------------------------------------------------------------------------------------

// Transitive joins keep a multi-face component in one chart while a full-width hard cut
// separates two independently joined components.
static int test_grouping_transitive_join()
{
	const uint32_t nx = 4, nz = 1;
	TestMesh m = makePlaneGrid(nx, nz);
	std::vector<uint8_t> flags(m.faceCount * 3, 0);
	// Join every internal edge: the transitive closure covers the whole strip.
	joinAllInternalEdges(flags, m);
	xatlas::Atlas *atlas = xatlas::Create();
	TASK_CHECK(addSingleMesh(atlas, m));
	TASK_CHECK(constrain(atlas, 0, flags));
	TASK_CHECK(xatlas::ComputeChartsConstrained(atlas));
	xatlas::PackCharts(atlas);
	TASK_CHECK(atlas->chartCount == 1);
	FaceChart fc;
	TASK_CHECK(buildFaceChartAndXrefs(atlas, 0, m, fc));
	TASK_CHECK(fc.chartFaces.size() == 1);
	TASK_CHECK(fc.chartFaces.begin()->second.size() == m.faceCount);
	TASK_CHECK(checkFaceCoverage(atlas, 0, m.faceCount));
	TASK_CHECK(checkChartGeometry(atlas, 0, m));
	xatlas::Destroy(atlas);
	// Two joined components separated by a cut across the full width. Each side keeps its own
	// transitive join closure; the cut edges are removed from the join first.
	TestMesh m2 = makePlaneGrid(nx, nz);
	std::vector<uint8_t> flags2(m2.faceCount * 3, 0);
	joinAllInternalEdges(flags2, m2);
	auto vid2 = [&](uint32_t gx, uint32_t gz) { return gz * (nx + 1) + gx; };
	for (uint32_t z = 0; z < nz; z++)
		markEdge(flags2, m2, vid2(2, z), vid2(2, z + 1), 0); // Undo the join on the cut line.
	cutGridColumnBoundary(flags2, m2, nx, nz, 2);
	atlas = xatlas::Create();
	TASK_CHECK(addSingleMesh(atlas, m2));
	TASK_CHECK(constrain(atlas, 0, flags2));
	TASK_CHECK(xatlas::ComputeChartsConstrained(atlas));
	xatlas::PackCharts(atlas);
	TASK_CHECK(atlas->chartCount == 2);
	FaceChart fc2;
	TASK_CHECK(buildFaceChartAndXrefs(atlas, 0, m2, fc2));
	TASK_CHECK(fc2.chartFaces.size() == 2);
	for (std::map<int32_t, std::vector<uint32_t> >::const_iterator it = fc2.chartFaces.begin(); it != fc2.chartFaces.end(); ++it)
		TASK_CHECK(it->second.size() == 4); // Two cells, four triangles per side.
	// The cut edge's two faces must land in different charts.
	std::map<std::pair<uint32_t, uint32_t>, std::vector<uint32_t> > edgeFaces;
	for (uint32_t f = 0; f < m2.faceCount; f++) {
		for (int c = 0; c < 3; c++) {
			const uint32_t a = m2.indices[f * 3 + c], b = m2.indices[f * 3 + (c + 1) % 3];
			edgeFaces[std::make_pair(std::min(a, b), std::max(a, b))].push_back(f);
		}
	}
	for (uint32_t f = 0; f < m2.faceCount; f++) {
		for (int c = 0; c < 3; c++) {
			if (flags2[f * 3 + c] != 1)
				continue;
			const uint32_t a = m2.indices[f * 3 + c], b = m2.indices[f * 3 + (c + 1) % 3];
			const std::vector<uint32_t> &incident = edgeFaces[std::make_pair(std::min(a, b), std::max(a, b))];
			TASK_CHECK(incident.size() == 2);
			TASK_CHECK(fc2.faceToChart[incident[0]] != fc2.faceToChart[incident[1]]);
		}
	}
	TASK_CHECK(checkFaceCoverage(atlas, 0, m2.faceCount));
	TASK_CHECK(checkChartGeometry(atlas, 0, m2));
	xatlas::Destroy(atlas);
	return 0;
}

// A cut whose two faces are already in the same join closure (through an alternative path)
// is unsatisfiable. The setter accepts the per-edge syntax; compute must reject it.
static int test_grouping_cut_vs_join_closure()
{
	const uint32_t nx = 2, nz = 2; // Four cells form a loop.
	TestMesh m = makePlaneGrid(nx, nz);
	std::vector<uint8_t> flags(m.faceCount * 3, 0);
	joinAllInternalEdges(flags, m); // One join component containing every face.
	// Pick an internal edge and mark it as a cut; it stays a valid 1/1 edge for the setter.
	const uint32_t v0 = 1, v1 = 4; // Internal vertical edge of the 2x2 grid.
	markEdge(flags, m, v0, v1, 1);
	xatlas::Atlas *atlas = xatlas::Create();
	TASK_CHECK(addSingleMesh(atlas, m));
	TASK_CHECK(constrain(atlas, 0, flags)); // Syntax and per-edge rules are fine.
	TASK_CHECK(!xatlas::ComputeChartsConstrained(atlas)); // Closure contradiction.
	xatlas::Destroy(atlas);
	// A direct 1+2 contradiction on one shared edge is a setter failure.
	TestMesh m2 = makePlaneGrid(1, 1);
	std::vector<uint8_t> f2(m2.faceCount * 3, 0);
	f2[2] = 1; // First triangle, shared edge corner 2.
	f2[3] = 2; // Opposite winding edge on the neighbouring triangle.
	atlas = xatlas::Create();
	TASK_CHECK(addSingleMesh(atlas, m2));
	TASK_CHECK(!constrain(atlas, 0, f2));
	xatlas::Destroy(atlas);
	return 0;
}

// The planar fast path must respect hard relations: an unconstrained coplanar strip is one
// chart, a full-width cut gives exactly two charts and the remaining free edges stay merged.
static int test_grouping_planar_fast_path()
{
	const uint32_t nx = 4, nz = 1;
	TestMesh m = makePlaneGrid(nx, nz);
	xatlas::Atlas *atlas = xatlas::Create();
	TASK_CHECK(addSingleMesh(atlas, m));
	std::vector<uint8_t> empty(m.faceCount * 3, 0);
	TASK_CHECK(constrain(atlas, 0, empty));
	TASK_CHECK(xatlas::ComputeChartsConstrained(atlas));
	xatlas::PackCharts(atlas);
	TASK_CHECK(atlas->chartCount == 1); // No hard relations: reuse the regular partition.
	TASK_CHECK(checkFaceCoverage(atlas, 0, m.faceCount));
	TASK_CHECK(checkChartGeometry(atlas, 0, m));
	xatlas::Destroy(atlas);
	TestMesh m2 = makePlaneGrid(nx, nz);
	std::vector<uint8_t> cut(m2.faceCount * 3, 0);
	cutGridColumnBoundary(cut, m2, nx, nz, 2);
	atlas = xatlas::Create();
	TASK_CHECK(addSingleMesh(atlas, m2));
	TASK_CHECK(constrain(atlas, 0, cut));
	TASK_CHECK(xatlas::ComputeChartsConstrained(atlas));
	xatlas::PackCharts(atlas);
	TASK_CHECK(atlas->chartCount == 2); // Not one island per face: free edges still merge.
	FaceChart fc;
	TASK_CHECK(buildFaceChartAndXrefs(atlas, 0, m2, fc));
	for (std::map<int32_t, std::vector<uint32_t> >::const_iterator it = fc.chartFaces.begin(); it != fc.chartFaces.end(); ++it)
		TASK_CHECK(it->second.size() == 4);
	TASK_CHECK(checkFaceCoverage(atlas, 0, m2.faceCount));
	TASK_CHECK(checkChartGeometry(atlas, 0, m2));
	xatlas::Destroy(atlas);
	return 0;
}

// Several grow/reseed iterations on a curved strip with a join component that must never split.
static int test_grouping_multi_round_reseeding()
{
	TestMesh m = makeHalfCylinder(8, 3);
	std::vector<uint8_t> flags(m.faceCount * 3, 0);
	joinAllInternalEdges(flags, m);
	xatlas::ChartOptions options;
	options.maxIterations = 3; // Forces multiple clustered growth/reseed rounds.
	xatlas::Atlas *atlas = xatlas::Create();
	TASK_CHECK(addSingleMesh(atlas, m));
	TASK_CHECK(constrain(atlas, 0, flags));
	TASK_CHECK(xatlas::ComputeChartsConstrained(atlas, options));
	xatlas::PackCharts(atlas);
	TASK_CHECK(atlas->chartCount == 1);
	FaceChart fc;
	TASK_CHECK(buildFaceChartAndXrefs(atlas, 0, m, fc));
	TASK_CHECK(fc.chartFaces.begin()->second.size() == m.faceCount);
	TASK_CHECK(checkFaceCoverage(atlas, 0, m.faceCount));
	TASK_CHECK(checkChartGeometry(atlas, 0, m));
	xatlas::Destroy(atlas);
	return 0;
}

// ---------------------------------------------------------------------------------------
// parameterization
// ---------------------------------------------------------------------------------------

// A disk bent so far that any plane projection flips triangles must still parameterize as one
// un-split join chart, with valid non-degenerate, non-self-intersecting UVs.
static int test_parameterization_folded_disk()
{
	TestMesh m = makeHalfCylinder(10, 4);
	std::vector<uint8_t> flags(m.faceCount * 3, 0);
	joinAllInternalEdges(flags, m);
	xatlas::Atlas *atlas = xatlas::Create();
	TASK_CHECK(addSingleMesh(atlas, m));
	TASK_CHECK(constrain(atlas, 0, flags));
	TASK_CHECK(xatlas::ComputeChartsConstrained(atlas));
	xatlas::PackCharts(atlas);
	TASK_CHECK(atlas->chartCount == 1); // Piecewise fallback is not allowed to split the join.
	FaceChart fc;
	TASK_CHECK(buildFaceChartAndXrefs(atlas, 0, m, fc));
	TASK_CHECK(fc.chartFaces.begin()->second.size() == m.faceCount);
	TASK_CHECK(checkFaceCoverage(atlas, 0, m.faceCount));
	TASK_CHECK(checkChartGeometry(atlas, 0, m));
	xatlas::Destroy(atlas);
	// Without joins the same folded surface still succeeds through the regular parameterization.
	TestMesh m2 = makeHalfCylinder(10, 4);
	atlas = xatlas::Create();
	TASK_CHECK(addSingleMesh(atlas, m2));
	TASK_CHECK(xatlas::ComputeChartsConstrained(atlas));
	xatlas::PackCharts(atlas);
	TASK_CHECK(atlas->meshCount == 1);
	TASK_CHECK(checkFaceCoverage(atlas, 0, m2.faceCount));
	TASK_CHECK(checkChartGeometry(atlas, 0, m2));
	xatlas::Destroy(atlas);
	return 0;
}

// A join landing on a real boundary edge and a join spanning different materials both fail,
// and every resulting chart still has valid UV geometry where computation succeeds.
static int test_parameterization_material_conflict()
{
	TestMesh m = makePlaneGrid(1, 1);
	std::vector<uint32_t> materials(2, 0);
	materials[1] = 7;
	std::vector<uint8_t> flags(m.faceCount * 3, 0);
	// The two triangles share edge 2->0 (triangle 0 corner 2) / 0->2 (triangle 1 corner 0).
	flags[0 * 3 + 2] = 2;
	flags[1 * 3 + 0] = 2;
	xatlas::Atlas *atlas = xatlas::Create();
	TASK_CHECK(addSingleMesh(atlas, m, materials.data()));
	TASK_CHECK(constrain(atlas, 0, flags));
	TASK_CHECK(!xatlas::ComputeChartsConstrained(atlas)); // Cross-material join.
	xatlas::Destroy(atlas);
	// Join on a boundary edge is rejected as early as the setter.
	TestMesh m2 = makePlaneGrid(1, 1);
	std::vector<uint8_t> boundary(m2.faceCount * 3, 0);
	boundary[0] = 2; // Outer bottom edge of the first triangle.
	atlas = xatlas::Create();
	TASK_CHECK(addSingleMesh(atlas, m2));
	TASK_CHECK(!constrain(atlas, 0, boundary));
	xatlas::Destroy(atlas);
	// Removing the join leaves a legal material seam: two charts with valid geometry.
	TestMesh m3 = makePlaneGrid(1, 1);
	std::vector<uint8_t> none(m3.faceCount * 3, 0);
	atlas = xatlas::Create();
	TASK_CHECK(addSingleMesh(atlas, m3, materials.data()));
	TASK_CHECK(constrain(atlas, 0, none));
	TASK_CHECK(xatlas::ComputeChartsConstrained(atlas));
	xatlas::PackCharts(atlas);
	TASK_CHECK(checkFaceCoverage(atlas, 0, m3.faceCount));
	TASK_CHECK(checkChartGeometry(atlas, 0, m3));
	xatlas::Destroy(atlas);
	return 0;
}

// ---------------------------------------------------------------------------------------
// lifecycle
// ---------------------------------------------------------------------------------------

// Global chart indices are unique and contiguous across multiple meshes and all faces survive.
static int test_lifecycle_multi_mesh_global_indices()
{
	TestMesh a = makePlaneGrid(2, 1);
	TestMesh b = makePlaneGrid(2, 1);
	std::vector<uint8_t> fa(a.faceCount * 3, 0), fb(b.faceCount * 3, 0);
	cutGridColumnBoundary(fa, a, 2, 1, 1);
	cutGridColumnBoundary(fb, b, 2, 1, 1);
	xatlas::Atlas *atlas = xatlas::Create();
	TASK_CHECK(addSingleMesh(atlas, a));
	TASK_CHECK(addSingleMesh(atlas, b));
	TASK_CHECK(constrain(atlas, 0, fa));
	TASK_CHECK(constrain(atlas, 1, fb));
	TASK_CHECK(xatlas::ComputeChartsConstrained(atlas));
	xatlas::PackCharts(atlas);
	TASK_CHECK(atlas->meshCount == 2);
	TASK_CHECK(atlas->chartCount == 4);
	std::set<int32_t> globalCharts;
	uint32_t totalFaces = 0;
	for (uint32_t mi = 0; mi < 2; mi++) {
		const TestMesh &input = mi == 0 ? a : b;
		FaceChart fc;
		TASK_CHECK(buildFaceChartAndXrefs(atlas, mi, input, fc));
		TASK_CHECK(checkFaceCoverage(atlas, mi, input.faceCount));
		TASK_CHECK(checkChartGeometry(atlas, mi, input));
		for (std::map<int32_t, std::vector<uint32_t> >::const_iterator it = fc.chartFaces.begin(); it != fc.chartFaces.end(); ++it) {
			TASK_CHECK(globalCharts.insert(it->first).second);
			totalFaces += (uint32_t)it->second.size();
		}
	}
	TASK_CHECK(globalCharts.size() == 4);
	for (int32_t i = 0; i < 4; i++)
		TASK_CHECK(globalCharts.count(i) == 1);
	TASK_CHECK(totalFaces == a.faceCount + b.faceCount);
	xatlas::Destroy(atlas);
	return 0;
}

// Constraint input is copied: the caller's buffer can be released before compute and pack.
static int test_lifecycle_input_release()
{
	TestMesh m = makePlaneGrid(3, 1);
	std::vector<uint8_t> flags(m.faceCount * 3, 0);
	joinAllInternalEdges(flags, m);
	uint8_t *flagsCopy = new uint8_t[m.faceCount * 3];
	memcpy(flagsCopy, flags.data(), m.faceCount * 3);
	xatlas::Atlas *atlas = xatlas::Create();
	TASK_CHECK(addSingleMesh(atlas, m));
	TASK_CHECK(xatlas::SetMeshChartConstraints(atlas, 0, flagsCopy, m.faceCount * 3));
	delete[] flagsCopy; // Input released immediately after the setter returns.
	TASK_CHECK(xatlas::ComputeChartsConstrained(atlas));
	xatlas::PackCharts(atlas);
	TASK_CHECK(atlas->chartCount == 1);
	TASK_CHECK(checkFaceCoverage(atlas, 0, m.faceCount));
	TASK_CHECK(checkChartGeometry(atlas, 0, m));
	// Clearing with count 0 / null also works and restores the unconstrained partition.
	TASK_CHECK(xatlas::SetMeshChartConstraints(atlas, 0, nullptr, 0));
	TASK_CHECK(xatlas::ComputeChartsConstrained(atlas));
	xatlas::PackCharts(atlas);
	TASK_CHECK(atlas->chartCount == 1);
	xatlas::Destroy(atlas);
	return 0;
}

// A failed constrained compute leaves the previous charts and packed atlas usable, and the old
// PackCharts entry point can repack them; a later legal constraint succeeds again.
static int test_lifecycle_repack_after_failure()
{
	TestMesh m = makePlaneGrid(2, 2);
	std::vector<uint8_t> good(m.faceCount * 3, 0);
	cutGridColumnBoundary(good, m, 2, 2, 1);
	xatlas::Atlas *atlas = xatlas::Create();
	TASK_CHECK(addSingleMesh(atlas, m));
	TASK_CHECK(constrain(atlas, 0, good));
	TASK_CHECK(xatlas::ComputeChartsConstrained(atlas));
	xatlas::PackCharts(atlas);
	const uint32_t oldChartCount = atlas->chartCount;
	TASK_CHECK(oldChartCount >= 2);
	const uint32_t oldIndexCount = atlas->meshes[0].indexCount;
	// Contradictory constraints: all faces joined, then an internal cut.
	std::vector<uint8_t> bad(m.faceCount * 3, 0);
	joinAllInternalEdges(bad, m);
	markEdge(bad, m, 1, 4, 1);
	TASK_CHECK(constrain(atlas, 0, bad));
	TASK_CHECK(!xatlas::ComputeChartsConstrained(atlas));
	// Previous output is untouched and still repackable through the regular entry point.
	TASK_CHECK(atlas->chartCount == oldChartCount);
	TASK_CHECK(atlas->meshes[0].indexCount == oldIndexCount);
	xatlas::PackOptions po;
	po.texelsPerUnit = 8.0f;
	xatlas::PackCharts(atlas, po);
	TASK_CHECK(atlas->chartCount == oldChartCount);
	TASK_CHECK(checkFaceCoverage(atlas, 0, m.faceCount));
	TASK_CHECK(checkChartGeometry(atlas, 0, m));
	// Legal constraints again: computation and packing recover.
	TASK_CHECK(constrain(atlas, 0, good));
	TASK_CHECK(xatlas::ComputeChartsConstrained(atlas));
	xatlas::PackCharts(atlas);
	TASK_CHECK(atlas->chartCount == oldChartCount);
	TASK_CHECK(checkFaceCoverage(atlas, 0, m.faceCount));
	TASK_CHECK(checkChartGeometry(atlas, 0, m));
	xatlas::Destroy(atlas);
	return 0;
}

// A -> B -> A recomputation starts from the original input each time, so both A runs produce
// the identical face-to-chart partition instead of inheriting the previous split vertices.
static int test_lifecycle_aba_recompute()
{
	const uint32_t nx = 4, nz = 1;
	TestMesh m = makePlaneGrid(nx, nz);
	std::vector<uint8_t> flagsA(m.faceCount * 3, 0), flagsB(m.faceCount * 3, 0);
	cutGridColumnBoundary(flagsA, m, nx, nz, 1);
	cutGridColumnBoundary(flagsB, m, nx, nz, 3);
	xatlas::Atlas *atlas = xatlas::Create();
	TASK_CHECK(addSingleMesh(atlas, m));
	// Compare partitions as equivalence relations: chart ids may be renumbered between runs.
	auto partition = [&]() -> std::vector<std::vector<uint32_t> > {
		xatlas::PackCharts(atlas);
		FaceChart fc;
		if (!buildFaceChartAndXrefs(atlas, 0, m, fc))
			return std::vector<std::vector<uint32_t> >();
		std::vector<std::vector<uint32_t> > groups;
		for (std::map<int32_t, std::vector<uint32_t> >::const_iterator it = fc.chartFaces.begin(); it != fc.chartFaces.end(); ++it) {
			std::vector<uint32_t> faces = it->second;
			std::sort(faces.begin(), faces.end());
			groups.push_back(faces);
		}
		std::sort(groups.begin(), groups.end());
		return groups;
	};
	TASK_CHECK(constrain(atlas, 0, flagsA));
	TASK_CHECK(xatlas::ComputeChartsConstrained(atlas));
	std::vector<std::vector<uint32_t> > firstA = partition();
	TASK_CHECK(!firstA.empty());
	TASK_CHECK(firstA.size() == 2);
	TASK_CHECK(constrain(atlas, 0, flagsB));
	TASK_CHECK(xatlas::ComputeChartsConstrained(atlas));
	std::vector<std::vector<uint32_t> > partitionB = partition();
	TASK_CHECK(!partitionB.empty());
	TASK_CHECK(partitionB.size() == 2);
	TASK_CHECK(partitionB != firstA); // The B cut really changes the partition.
	TASK_CHECK(constrain(atlas, 0, flagsA));
	TASK_CHECK(xatlas::ComputeChartsConstrained(atlas));
	std::vector<std::vector<uint32_t> > secondA = partition();
	TASK_CHECK(!secondA.empty());
	TASK_CHECK(secondA == firstA); // Recomputed from scratch with A again.
	TASK_CHECK(checkFaceCoverage(atlas, 0, m.faceCount));
	TASK_CHECK(checkChartGeometry(atlas, 0, m));
	xatlas::Destroy(atlas);
	return 0;
}

} // namespace

const struct task_case task_cases[] = {
	{ "grouping", "transitive_join", test_grouping_transitive_join },
	{ "grouping", "cut_vs_join_closure", test_grouping_cut_vs_join_closure },
	{ "grouping", "planar_fast_path", test_grouping_planar_fast_path },
	{ "grouping", "multi_round_reseeding", test_grouping_multi_round_reseeding },
	{ "parameterization", "folded_disk", test_parameterization_folded_disk },
	{ "parameterization", "material_conflict", test_parameterization_material_conflict },
	{ "lifecycle", "multi_mesh_global_indices", test_lifecycle_multi_mesh_global_indices },
	{ "lifecycle", "input_release", test_lifecycle_input_release },
	{ "lifecycle", "repack_after_failure", test_lifecycle_repack_after_failure },
	{ "lifecycle", "aba_recompute", test_lifecycle_aba_recompute },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

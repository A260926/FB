#include "task_support/check.h"
#include "TextureLabelPlan.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>
#include <vector>

using namespace trimesh;

typedef std::array<std::array<double, 2>, 3> CornerUV;
typedef std::array<double, 3> Rgb;
typedef std::vector<CornerUV> UvList;
typedef std::vector<Rgb> Palette;

namespace {

const double kTol = 1e-9;

// ---------------------------------------------------------------------
// Mesh and color helpers.
// ---------------------------------------------------------------------

TriMesh makeQuadMesh()
{
	TriMesh m;
	m.vertices = { point(0, 0, 0), point(1, 0, 0), point(1, 1, 0),
	               point(0, 1, 0) };
	m.faces = { TriMesh::Face(0, 1, 2), TriMesh::Face(0, 2, 3) };
	return m;
}

// Two quads sharing one geometric edge (vertices 1 and 2), six vertices.
TriMesh makeStripMesh()
{
	TriMesh m;
	m.vertices = { point(0, 0, 0), point(1, 0, 0), point(1, 1, 0),
	               point(0, 1, 0), point(2, 0, 0), point(2, 1, 0) };
	m.faces = { TriMesh::Face(0, 1, 2), TriMesh::Face(0, 2, 3),
	            TriMesh::Face(1, 4, 5), TriMesh::Face(1, 5, 2) };
	return m;
}

Palette threeColors()
{
	Palette p(3);
	p[0] = Rgb{{0.0, 0.0, 0.0}};
	p[1] = Rgb{{1.0, 0.0, 0.0}};
	p[2] = Rgb{{0.0, 0.0, 1.0}};
	return p;
}

Palette twoColors()
{
	Palette p(2);
	p[0] = Rgb{{1.0, 0.0, 0.0}};
	p[1] = Rgb{{0.0, 1.0, 0.0}};
	return p;
}

// UV layout of the two-quad strip used by several graph tests.
UvList stripUv()
{
	UvList uv(4);
	uv[0] = CornerUV{{{{0.0, 0.0}}, {{0.5, 0.0}}, {{0.5, 1.0}}}};
	uv[1] = CornerUV{{{{0.0, 0.0}}, {{0.5, 1.0}}, {{0.0, 1.0}}}};
	uv[2] = CornerUV{{{{0.5, 0.0}}, {{1.0, 0.0}}, {{1.0, 1.0}}}};
	uv[3] = CornerUV{{{{0.5, 0.0}}, {{1.0, 1.0}}, {{0.5, 1.0}}}};
	return uv;
}

std::map<std::pair<size_t, size_t>, double> edgeWeightMap(
	const TextureLabelPlan &plan)
{
	std::map<std::pair<size_t, size_t>, double> m;
	for (size_t i = 0; i < plan.edges().size(); i++) {
		const TextureEdge &e = plan.edges()[i];
		m[std::make_pair(e.a, e.b)] += e.weight;
	}
	return m;
}

double totalWeight(const TextureLabelPlan &plan)
{
	double s = 0;
	for (size_t i = 0; i < plan.edges().size(); i++)
		s += plan.edges()[i].weight;
	return s;
}

// Total weight and per-edge map, used to verify all contributions, not
// merely node counts.
int checkEdgeSum(const TextureLabelPlan &plan, double expected)
{
	TASK_CHECK(std::abs(totalWeight(plan) - expected) < kTol);
	return 0;
}

// Energy defined by the task statement.
double energyOf(const TextureLabelPlan &plan, const Palette &pal,
                const std::vector<double> &unary,
                const std::vector<unsigned> &labels)
{
	size_t k = pal.size();
	double e = 0;
	for (size_t p = 0; p < labels.size(); p++)
		e += unary[p * k + labels[p]];
	for (size_t i = 0; i < plan.edges().size(); i++) {
		const TextureEdge &ed = plan.edges()[i];
		unsigned a = labels[ed.a], b = labels[ed.b];
		if (a == b)
			continue;
		double d = 0.01;
		for (int c = 0; c < 3; c++)
			d += std::abs(pal[a][(size_t) c] - pal[b][(size_t) c]);
		e += ed.weight * d;
	}
	return e;
}

// Exhaustive best energy over all binary "keep or alpha" choices.
double bruteExpansion(const TextureLabelPlan &plan, const Palette &pal,
                      const std::vector<double> &unary,
                      const std::vector<unsigned> &labels, unsigned alpha)
{
	size_t n = labels.size();
	double best = std::numeric_limits<double>::infinity();
	unsigned limit = 1u << n;
	for (unsigned mask = 0; mask < limit; mask++) {
		std::vector<unsigned> lab(labels);
		for (size_t p = 0; p < n; p++)
			if (mask & (1u << p))
				lab[p] = alpha;
		best = std::min(best, energyOf(plan, pal, unary, lab));
	}
	return best;
}

// Exhaustive global optimum (small graphs only).
double bruteOptimal(const TextureLabelPlan &plan, const Palette &pal,
                    const std::vector<double> &unary)
{
	size_t n = plan.nodes().size(), k = pal.size();
	double best = std::numeric_limits<double>::infinity();
	unsigned long long total = 1;
	for (size_t i = 0; i < n; i++)
		total *= k;
	for (unsigned long long code = 0; code < total; code++) {
		unsigned long long c = code;
		std::vector<unsigned> lab(n);
		for (size_t i = 0; i < n; i++) {
			lab[i] = (unsigned) (c % k);
			c /= k;
		}
		best = std::min(best, energyOf(plan, pal, unary, lab));
	}
	return best;
}

// Reference implementation of the sweep loop using exhaustive subproblems.
// Returns the trace of accepted energies; only used to verify the solver's
// expansion energies, so ties only need to agree in energy.
std::vector<double> referenceTrace(const TextureLabelPlan &plan,
                                   const Palette &pal,
                                   const std::vector<double> &unary,
                                   const std::vector<unsigned> &init,
                                   size_t max_sweeps)
{
	size_t k = pal.size();
	std::vector<unsigned> labels(init);
	double e = energyOf(plan, pal, unary, labels);
	std::vector<double> trace;
	trace.push_back(e);
	bool converged = false;
	for (size_t sweep = 0; sweep < max_sweeps && !converged; sweep++) {
		bool any = false;
		for (unsigned alpha = 0; alpha < (unsigned) k; alpha++) {
			size_t n = labels.size();
			double best = std::numeric_limits<double>::infinity();
			std::vector<unsigned> bestLab;
			// Enumerate all subsets (small n only).
			unsigned limit = 1u << n;
			for (unsigned mask = 0; mask < limit; mask++) {
				std::vector<unsigned> lab(labels);
				for (size_t p = 0; p < n; p++)
					if (mask & (1u << p))
						lab[p] = alpha;
				double en = energyOf(plan, pal, unary, lab);
				if (en < best) {
					best = en;
					bestLab = lab;
				}
			}
			double eps = 1e-10 * std::max(1.0, e);
			if (e - best > eps) {
				labels = bestLab;
				e = best;
				trace.push_back(e);
				any = true;
			}
		}
		if (!any)
			converged = true;
	}
	return trace;
}

TextureLabelPlan makeQuadPlan(Palette &pal)
{
	static TriMesh m;
	m = makeQuadMesh();
	UvList uv(2);
	uv[0] = CornerUV{{{{0, 0}}, {{1, 0}}, {{1, 1}}}};
	uv[1] = CornerUV{{{{0, 0}}, {{1, 1}}, {{0, 1}}}};
	std::vector<unsigned> ch = { 0, 0 };
	pal = threeColors();
	return TextureLabelPlan(m, uv, ch, 2, 2, pal, 1.0, 1.0);
}

// The unary field of the "must move together" trap.
std::vector<double> trapUnary()
{
	const double a[12] = {
		0.4, 0.4, 2.0,  0.0, 1.0, 0.8,
		2.0, 1.5, 0.6,  2.0, 0.6, 0.0
	};
	return std::vector<double>(a, a + 12);
}

std::vector<unsigned> trapInit()
{
	std::vector<unsigned> v;
	v.push_back(1); v.push_back(1); v.push_back(0); v.push_back(2);
	return v;
}

// A case where the whole patch must switch from label 0 to label 1 at once:
// every single-node switch increases the energy, but switching all four
// lowers it.  Greedy pointwise descent stalls; alpha-expansion succeeds.
std::vector<double> blockUnary()
{
	std::vector<double> u(12);
	for (size_t p = 0; p < 4; p++) {
		u[p * 3 + 0] = 1.0;
		u[p * 3 + 1] = 0.0;
		u[p * 3 + 2] = 1.5;
	}
	return u;
}

// ---------------------------------------------------------------------
// Graph group.
// ---------------------------------------------------------------------

int testGraphQuad()
{
	TriMesh::set_verbose(0);
	TriMesh m = makeQuadMesh();
	UvList uv(2);
	uv[0] = CornerUV{{{{0, 0}}, {{1, 0}}, {{1, 1}}}};
	uv[1] = CornerUV{{{{0, 0}}, {{1, 1}}, {{0, 1}}}};
	std::vector<unsigned> ch = { 0, 0 };
	TextureLabelPlan plan(m, uv, ch, 2, 2, twoColors(), 1.0, 1.0);

	TASK_CHECK(plan.nodes().size() == 4);
	for (size_t i = 0; i < 4; i++) {
		TASK_CHECK(plan.nodes()[i].chart == 0);
		TASK_CHECK(plan.nodes()[i].x == i % 2);
		TASK_CHECK(plan.nodes()[i].y == i / 2);
	}
	// Order is chart, then y, then x.
	for (size_t i = 1; i < plan.nodes().size(); i++) {
		const TextureNode &a = plan.nodes()[i - 1], &b = plan.nodes()[i];
		TASK_CHECK(a.chart < b.chart ||
		           (a.chart == b.chart &&
		            (a.y < b.y || (a.y == b.y && a.x < b.x))));
	}
	TASK_CHECK(plan.edges().size() == 4);
	TASK_CHECK(checkEdgeSum(plan, 4.0) == 0);
	std::map<std::pair<size_t, size_t>, double> w = edgeWeightMap(plan);
	TASK_CHECK(w.size() == 4);
	for (std::map<std::pair<size_t, size_t>, double>::const_iterator it =
			w.begin(); it != w.end(); ++it) {
		TASK_CHECK(it->first.first < it->first.second);
		TASK_CHECK(std::abs(it->second - 1.0) < kTol);
	}
	for (size_t i = 1; i < plan.edges().size(); i++) {
		const TextureEdge &p = plan.edges()[i - 1], &c = plan.edges()[i];
		TASK_CHECK(p.a < p.b && c.a < c.b);
		TASK_CHECK(std::make_pair(p.a, p.b) < std::make_pair(c.a, c.b));
	}
	return 0;
}

int testGraphPartialCoverage()
{
	TriMesh::set_verbose(0);
	// A triangle tucked into the lower-left corner, with the hypotenuse
	// u+v=0.5 passing exactly through a cell corner.  The fourth cell only
	// touches at that point: no positive area, no node.
	TriMesh one;
	one.vertices = { point(0, 0, 0), point(1, 0, 0), point(0, 1, 0) };
	one.faces = { TriMesh::Face(0, 1, 2) };
	UvList uv(1);
	uv[0] = CornerUV{{{{0.05, 0.05}}, {{0.45, 0.05}}, {{0.05, 0.45}}}};
	std::vector<unsigned> ch = { 7 };
	TextureLabelPlan plan(one, uv, ch, 4, 4, twoColors(), 1.0, 0.0);

	TASK_CHECK(plan.nodes().size() == 3);
	TASK_CHECK(plan.nodes()[0].x == 0 && plan.nodes()[0].y == 0);
	TASK_CHECK(plan.nodes()[1].x == 1 && plan.nodes()[1].y == 0);
	TASK_CHECK(plan.nodes()[2].x == 0 && plan.nodes()[2].y == 1);
	for (size_t i = 0; i < plan.nodes().size(); i++)
		TASK_CHECK(plan.nodes()[i].chart == 7);
	// Only edge-adjacent cells connect; the diagonal pair is not linked.
	TASK_CHECK(checkEdgeSum(plan, 2.0) == 0);
	std::map<std::pair<size_t, size_t>, double> w = edgeWeightMap(plan);
	TASK_CHECK(w.size() == 2);
	return 0;
}

int testGraphMirrorAndSampling()
{
	TriMesh::set_verbose(0);
	// Chart 0 occupies the left half and chart 1 the right half; both
	// sample v at the same rate, so the seam has four segments.
	TriMesh m = makeStripMesh();
	UvList uv = stripUv();
	std::vector<unsigned> ch = { 0, 0, 1, 1 };
	TextureLabelPlan plan(m, uv, ch, 4, 4, twoColors(), 1.0, 1.0);

	TASK_CHECK(plan.nodes().size() == 16);
	size_t left = 0, right = 0;
	for (size_t i = 0; i < plan.nodes().size(); i++) {
		const TextureNode &n = plan.nodes()[i];
		if (n.chart == 0) {
			left++;
			TASK_CHECK(n.x < 2);
		} else {
			right++;
			TASK_CHECK(n.x >= 2);
		}
	}
	TASK_CHECK(left == 8 && right == 8);

	std::map<std::pair<size_t, size_t>, double> w = edgeWeightMap(plan);
	double spatial = 0, seam = 0;
	for (std::map<std::pair<size_t, size_t>, double>::const_iterator it =
			w.begin(); it != w.end(); ++it) {
		if (it->second == 1.0)
			spatial += 1.0;
		else
			seam += it->second;
	}
	TASK_CHECK(std::abs(spatial - 20.0) < kTol);
	// The shared world edge has length 1; split at v=0,.25,.5,.75,1.
	TASK_CHECK(std::abs(seam - 1.0) < kTol);
	TASK_CHECK(checkEdgeSum(plan, 21.0) == 0);

	// Every seam pair joins matching rows on the two sides.
	for (std::map<std::pair<size_t, size_t>, double>::const_iterator it =
			w.begin(); it != w.end(); ++it) {
		if (std::abs(it->second - 1.0) < kTol)
			continue;
		const TextureNode &a = plan.nodes()[it->first.first];
		const TextureNode &b = plan.nodes()[it->first.second];
		TASK_CHECK(a.chart != b.chart);
		TASK_CHECK(a.y == b.y);
		TASK_CHECK(a.x == 1 && b.x == 2);
		TASK_CHECK(std::abs(it->second - 0.25) < kTol);
	}
	return 0;
}

int testGraphDifferentDensity()
{
	TriMesh::set_verbose(0);
	// Both charts share the geometric edge (vertices 1,2), but chart 1
	// maps it to a shorter UV span, so the two sides cross different
	// numbers of texel grid lines.  The merged parameter list must contain
	// the union of both sides' events.
	//
	// Chart 0: shared edge at u=0.5, v from 0 to 1 -> v-lines at .25,.5,.75.
	// Chart 1: shared edge at u=0.5, v from 0.25 to 0.75 -> v-line at .5.
	// Union in t: 0, .25, .5, .75, 1.
	TriMesh m = makeStripMesh();
	UvList uv(4);
	uv[0] = CornerUV{{{{0.0, 0.0}}, {{0.5, 0.0}}, {{0.5, 1.0}}}};
	uv[1] = CornerUV{{{{0.0, 0.0}}, {{0.5, 1.0}}, {{0.0, 1.0}}}};
	uv[2] = CornerUV{{{{0.5, 0.25}}, {{1.0, 0.25}}, {{1.0, 0.75}}}};
	uv[3] = CornerUV{{{{0.5, 0.25}}, {{1.0, 0.75}}, {{0.5, 0.75}}}};
	std::vector<unsigned> ch = { 0, 0, 1, 1 };
	TextureLabelPlan plan(m, uv, ch, 4, 4, twoColors(), 1.0, 1.0);

	std::map<std::pair<size_t, size_t>, double> w = edgeWeightMap(plan);
	double seam = 0;
	int seamEdges = 0;
	for (std::map<std::pair<size_t, size_t>, double>::const_iterator it =
			w.begin(); it != w.end(); ++it) {
		const TextureNode &a = plan.nodes()[it->first.first];
		const TextureNode &b = plan.nodes()[it->first.second];
		if (a.chart == b.chart)
			continue;
		seam += it->second;
		seamEdges++;
		// Each merged segment covers 1/4 of the parameter range and has
		// world length 1.
		TASK_CHECK(std::abs(it->second - 0.25) < kTol);
	}
	TASK_CHECK(seamEdges == 4);
	TASK_CHECK(std::abs(seam - 1.0) < kTol);
	return 0;
}

int testGraphMirror()
{
	TriMesh::set_verbose(0);
	// Chart 1 is mirrored across the shared edge: it occupies [0, 0.5] in
	// u (the opposite side from the non-mirrored layout, and overlapping
	// chart 0 in UV, which is fine across charts).  The shared vertices
	// still carry identical UVs in both charts.
	TriMesh m = makeStripMesh();
	UvList uv(4);
	uv[0] = CornerUV{{{{0.0, 0.0}}, {{0.5, 0.0}}, {{0.5, 1.0}}}};
	uv[1] = CornerUV{{{{0.0, 0.0}}, {{0.5, 1.0}}, {{0.0, 1.0}}}};
	// Vertex 1 -> (0.5, 0), vertex 2 -> (0.5, 1), chart extends left.
	uv[2] = CornerUV{{{{0.5, 0.0}}, {{0.0, 0.0}}, {{0.0, 1.0}}}};
	uv[3] = CornerUV{{{{0.5, 0.0}}, {{0.0, 1.0}}, {{0.5, 1.0}}}};
	std::vector<unsigned> ch = { 0, 0, 1, 1 };
	TextureLabelPlan plan(m, uv, ch, 4, 4, twoColors(), 1.0, 1.0);

	// Both charts' triangles next to the seam have their opposite corner
	// at u = 0, so the probe must move left (into texel column 1), not
	// right.  All seam pairs therefore join chart-0 x=1 cells with
	// chart-1 x=1 cells, and the weights still sum to the world length 1.
	std::map<std::pair<size_t, size_t>, double> w = edgeWeightMap(plan);
	double seam = 0;
	int seamEdges = 0;
	for (std::map<std::pair<size_t, size_t>, double>::const_iterator it =
			w.begin(); it != w.end(); ++it) {
		const TextureNode &a = plan.nodes()[it->first.first];
		const TextureNode &b = plan.nodes()[it->first.second];
		if (a.chart == b.chart)
			continue;
		seam += it->second;
		seamEdges++;
		TASK_CHECK(a.x == 1 && b.x == 1);
		TASK_CHECK(a.y == b.y);
		TASK_CHECK(std::abs(it->second - 0.25) < kTol);
	}
	TASK_CHECK(seamEdges == 4);
	TASK_CHECK(std::abs(seam - 1.0) < kTol);
	return 0;
}

int testGraphOnGridLine()
{
	TriMesh::set_verbose(0);
	// The shared edge lies exactly on the vertical texel line u = 0.5 of a
	// 2x4 texture.  Every seam segment must resolve to the cell on the
	// side facing each face's opposite UV corner -- chart 0 to x=0 and
	// chart 1 to x=1 -- never the other side.
	TriMesh m = makeStripMesh();
	UvList uv = stripUv();
	std::vector<unsigned> ch = { 0, 0, 1, 1 };
	TextureLabelPlan plan(m, uv, ch, 2, 4, twoColors(), 1.0, 1.0);
	TASK_CHECK(plan.nodes().size() == 8);

	std::map<std::pair<size_t, size_t>, double> w = edgeWeightMap(plan);
	double seam = 0;
	for (std::map<std::pair<size_t, size_t>, double>::const_iterator it =
			w.begin(); it != w.end(); ++it) {
		const TextureNode &a = plan.nodes()[it->first.first];
		const TextureNode &b = plan.nodes()[it->first.second];
		if (a.chart == b.chart)
			continue;
		seam += it->second;
		TASK_CHECK(a.y == b.y);
		TASK_CHECK(a.chart == 0 && b.chart == 1);
		TASK_CHECK(a.x == 0 && b.x == 1);
	}
	TASK_CHECK(std::abs(seam - 1.0) < kTol);
	return 0;
}

int testGraphSparseChartsAndShells()
{
	TriMesh::set_verbose(0);
	// Two disjoint shells at different world positions but overlapping UV.
	// They use sparse, large chart ids; neither invents image arrays.
	TriMesh m;
	// The second shell starts just past the first one, so the two are
	// spatially close yet share no vertex or edge.
	m.vertices = { point(0, 0, 0), point(1, 0, 0), point(1, 1, 0),
	               point(0, 1, 0), point(1.001, 0, 0), point(2.001, 0, 0),
	               point(2.001, 1, 0), point(1.001, 1, 0) };
	m.faces = { TriMesh::Face(0, 1, 2), TriMesh::Face(0, 2, 3),
	            TriMesh::Face(4, 5, 6), TriMesh::Face(4, 6, 7) };
	UvList uv(4);
	uv[0] = CornerUV{{{{0, 0}}, {{1, 0}}, {{1, 1}}}};
	uv[1] = CornerUV{{{{0, 0}}, {{1, 1}}, {{0, 1}}}};
	uv[2] = CornerUV{{{{0, 0}}, {{1, 0}}, {{1, 1}}}};
	uv[3] = CornerUV{{{{0, 0}}, {{1, 1}}, {{0, 1}}}};
	std::vector<unsigned> ch = { 3, 3, 1000000u, 1000000u };
	TextureLabelPlan plan(m, uv, ch, 2, 2, twoColors(), 1.0, 1.0);
	TASK_CHECK(plan.nodes().size() == 8);
	size_t c0 = 0, c1 = 0;
	for (size_t i = 0; i < plan.nodes().size(); i++) {
		if (plan.nodes()[i].chart == 3)
			c0++;
		else if (plan.nodes()[i].chart == 1000000u)
			c1++;
	}
	TASK_CHECK(c0 == 4 && c1 == 4);
	// No shared geometric edge -> no seam; 4 spatial edges per shell.
	TASK_CHECK(plan.edges().size() == 8);
	TASK_CHECK(checkEdgeSum(plan, 8.0) == 0);
	return 0;
}

int testGraphStripInput()
{
	TriMesh::set_verbose(0);
	// Strip 0,1,2,3 unrolls to triangles (0,1,2) and (2,1,3), which split
	// the square along its (1,2) diagonal in the vertex layout below.
	TriMesh m;
	m.vertices = { point(0, 0, 0), point(1, 0, 0), point(0, 1, 0),
	               point(1, 1, 0) };
	m.tstrips = { 0, 1, 2, 3, -1 };

	// Per-corner data follows the face order need_faces produces on a copy.
	TriMesh ref(m);
	ref.need_faces();
	TASK_CHECK(ref.faces.size() == 2);
	UvList uv(ref.faces.size());
	const double uvxy[4][2] = { {0, 0}, {1, 0}, {0, 1}, {1, 1} };
	for (size_t f = 0; f < ref.faces.size(); f++)
		for (int k = 0; k < 3; k++) {
			int v = ref.faces[f][k];
			uv[f][k][0] = uvxy[v][0];
			uv[f][k][1] = uvxy[v][1];
		}
	std::vector<unsigned> ch(ref.faces.size(), 0);
	TextureLabelPlan plan(m, uv, ch, 2, 2, twoColors(), 1.0, 1.0);
	TASK_CHECK(plan.nodes().size() == 4);
	TASK_CHECK(plan.edges().size() == 4);
	TASK_CHECK(checkEdgeSum(plan, 4.0) == 0);
	// Independent raster check: the square's four texels, rows then
	// columns, all in the one chart.
	for (size_t i = 0; i < 4; i++) {
		TASK_CHECK(plan.nodes()[i].chart == 0);
		TASK_CHECK(plan.nodes()[i].x == i % 2);
		TASK_CHECK(plan.nodes()[i].y == i / 2);
	}
	// The source strips are untouched and no faces were written back.
	TASK_CHECK(m.tstrips.size() == 5 && m.faces.empty());
	return 0;
}

int testGraphSourceUnchanged()
{
	TriMesh::set_verbose(0);
	// The source mesh already has some caches: the plan must not add or
	// modify anything, not even adjacency.
	TriMesh m = makeQuadMesh();
	m.need_normals();
	size_t nv = m.vertices.size();
	UvList uv(2);
	uv[0] = CornerUV{{{{0, 0}}, {{1, 0}}, {{1, 1}}}};
	uv[1] = CornerUV{{{{0, 0}}, {{1, 1}}, {{0, 1}}}};
	std::vector<unsigned> ch = { 0, 0 };
	TextureLabelPlan plan(m, uv, ch, 2, 2, twoColors(), 1.0, 1.0);
	TASK_CHECK(m.vertices.size() == nv);
	TASK_CHECK(m.faces.size() == 2);
	TASK_CHECK(m.across_edge.empty());
	TASK_CHECK(m.adjacentfaces.empty());
	TASK_CHECK(m.neighbors.empty());
	TASK_CHECK(m.normals.size() == nv);
	return 0;
}

int testGraphInvalidInputs()
{
	TriMesh::set_verbose(0);
	TriMesh m = makeQuadMesh();
	UvList uv(2);
	uv[0] = CornerUV{{{{0, 0}}, {{1, 0}}, {{1, 1}}}};
	uv[1] = CornerUV{{{{0, 0}}, {{1, 1}}, {{0, 1}}}};
	std::vector<unsigned> ch = { 0, 0 };
	bool threw;

	threw = false;
	try { TextureLabelPlan p(m, uv, ch, 1, 2, twoColors(), 1, 1); }
	catch (const std::invalid_argument &) { threw = true; }
	TASK_CHECK(threw);

	threw = false;
	try { TextureLabelPlan p(m, uv, ch, 2, 65, twoColors(), 1, 1); }
	catch (const std::invalid_argument &) { threw = true; }
	TASK_CHECK(threw);

	threw = false;
	try {
		UvList bad(uv);
		bad.pop_back();
		TextureLabelPlan p(m, bad, ch, 2, 2, twoColors(), 1, 1);
	} catch (const std::invalid_argument &) { threw = true; }
	TASK_CHECK(threw);

	threw = false;
	try {
		std::vector<unsigned> bad;
		bad.push_back(0);
		TextureLabelPlan p(m, uv, bad, 2, 2, twoColors(), 1, 1);
	} catch (const std::invalid_argument &) { threw = true; }
	TASK_CHECK(threw);

	threw = false;
	try {
		Palette one(1);
		one[0] = Rgb{{1, 0, 0}};
		TextureLabelPlan p(m, uv, ch, 2, 2, one, 1, 1);
	} catch (const std::invalid_argument &) { threw = true; }
	TASK_CHECK(threw);

	threw = false;
	try {
		Palette nine(9);
		for (size_t i = 0; i < 9; i++)
			nine[i] = Rgb{{0, 0, 0}};
		TextureLabelPlan p(m, uv, ch, 2, 2, nine, 1, 1);
	} catch (const std::invalid_argument &) { threw = true; }
	TASK_CHECK(threw);

	threw = false;
	try {
		Palette bad = twoColors();
		bad[0][0] = std::numeric_limits<double>::quiet_NaN();
		TextureLabelPlan p(m, uv, ch, 2, 2, bad, 1, 1);
	} catch (const std::invalid_argument &) { threw = true; }
	TASK_CHECK(threw);

	threw = false;
	try { TextureLabelPlan p(m, uv, ch, 2, 2, twoColors(), -1, 1); }
	catch (const std::invalid_argument &) { threw = true; }
	TASK_CHECK(threw);

	threw = false;
	try { TextureLabelPlan p(m, uv, ch, 2, 2, twoColors(), 1, -1); }
	catch (const std::invalid_argument &) { threw = true; }
	TASK_CHECK(threw);

	threw = false;
	try {
		UvList bad(uv);
		bad[1][1][0] = 1.5;
		TextureLabelPlan p(m, bad, ch, 2, 2, twoColors(), 1, 1);
	} catch (const std::invalid_argument &) { threw = true; }
	TASK_CHECK(threw);

	threw = false;
	try {
		UvList bad(uv);
		bad[1][0] = bad[1][1];
		TextureLabelPlan p(m, bad, ch, 2, 2, twoColors(), 1, 1);
	} catch (const std::invalid_argument &) { threw = true; }
	TASK_CHECK(threw);

	// Non-manifold: three faces on the same geometric edge.
	threw = false;
	try {
		TriMesh nm;
		nm.vertices = { point(0, 0, 0), point(1, 0, 0), point(0, 1, 0),
		                point(0, -1, 0), point(0, 0, 1) };
		nm.faces = { TriMesh::Face(0, 1, 2), TriMesh::Face(1, 0, 3),
		             TriMesh::Face(0, 1, 4) };
		UvList u3(3);
		u3[0] = CornerUV{{{{0, 0}}, {{1, 0}}, {{1, 1}}}};
		u3[1] = CornerUV{{{{0, 0}}, {{1, 0}}, {{0, 1}}}};
		u3[2] = CornerUV{{{{0, 0}}, {{1, 1}}, {{0, 1}}}};
		std::vector<unsigned> c3 = { 0, 1, 2 };
		TextureLabelPlan p(nm, u3, c3, 2, 2, twoColors(), 1, 1);
	} catch (const std::invalid_argument &) { threw = true; }
	TASK_CHECK(threw);

	// Chart not edge-connected.
	threw = false;
	try {
		TriMesh m2 = makeStripMesh();
		UvList u4 = stripUv();
		std::vector<unsigned> c4 = { 0, 1, 0, 1 };
		TextureLabelPlan p(m2, u4, c4, 4, 4, twoColors(), 1, 1);
	} catch (const std::invalid_argument &) { threw = true; }
	TASK_CHECK(threw);

	// Overlapping triangles inside a single chart.
	threw = false;
	try {
		TriMesh one;
		one.vertices = { point(0, 0, 0), point(1, 0, 0), point(0, 1, 0),
		                 point(1, 1, 0) };
		one.faces = { TriMesh::Face(0, 1, 2), TriMesh::Face(1, 3, 2) };
		UvList u5(2);
		u5[0] = CornerUV{{{{0, 0}}, {{0.6, 0}}, {{0, 0.6}}}};
		u5[1] = CornerUV{{{{0.2, 0.2}}, {{0.8, 0.2}}, {{0.2, 0.8}}}};
		std::vector<unsigned> c5 = { 0, 0 };
		TextureLabelPlan p(one, u5, c5, 4, 4, twoColors(), 1, 1);
	} catch (const std::invalid_argument &) { threw = true; }
	TASK_CHECK(threw);

	// Bow-tie vertex: two faces sharing only vertex 0 with no geometric
	// edge between them, plus a consistent orientation.
	threw = false;
	try {
		TriMesh bow;
		bow.vertices = { point(0, 0, 0), point(1, 0, 0), point(0, 1, 0),
		                 point(-1, 0, 0), point(0, -1, 0) };
		bow.faces = { TriMesh::Face(0, 1, 2), TriMesh::Face(0, 3, 4) };
		UvList u6(2);
		u6[0] = CornerUV{{{{0.0, 0.0}}, {{0.4, 0.0}}, {{0.0, 0.4}}}};
		u6[1] = CornerUV{{{{0.6, 0.6}}, {{1.0, 0.6}}, {{1.0, 1.0}}}};
		std::vector<unsigned> c6 = { 0, 0 };
		TextureLabelPlan p(bow, u6, c6, 4, 4, twoColors(), 1, 1);
	} catch (const std::invalid_argument &) { threw = true; }
	TASK_CHECK(threw);

	// Discontinuous UV inside a single chart along a shared edge.
	threw = false;
	try {
		UvList bad(uv);
		bad[1][0][0] = 0.1; // corner shared with face 0 no longer matches
		TextureLabelPlan p(m, bad, ch, 2, 2, twoColors(), 1, 1);
	} catch (const std::invalid_argument &) { threw = true; }
	TASK_CHECK(threw);
	return 0;
}

int testGraphTooManyNodes()
{
	TriMesh::set_verbose(0);
	// A quad chart alone fills the 64x64 texture with exactly 4096 cells.
	// A second shell (separate chart) adds cells on top of that; charts
	// may overlap in UV, so the total exceeds the limit.
	TriMesh m;
	// The second shell starts just past the first one, so the two are
	// spatially close yet share no vertex or edge.
	m.vertices = { point(0, 0, 0), point(1, 0, 0), point(1, 1, 0),
	               point(0, 1, 0), point(1.001, 0, 0), point(2.001, 0, 0),
	               point(2.001, 1, 0), point(1.001, 1, 0) };
	m.faces = { TriMesh::Face(0, 1, 2), TriMesh::Face(0, 2, 3),
	            TriMesh::Face(4, 5, 6), TriMesh::Face(4, 6, 7) };
	UvList uv(4);
	uv[0] = CornerUV{{{{0.0, 0.0}}, {{1.0, 0.0}}, {{1.0, 1.0}}}};
	uv[1] = CornerUV{{{{0.0, 0.0}}, {{1.0, 1.0}}, {{0.0, 1.0}}}};
	// A small separate chart overlapping the first one in UV.
	uv[2] = CornerUV{{{{0.0, 0.0}}, {{0.1, 0.0}}, {{0.1, 0.1}}}};
	uv[3] = CornerUV{{{{0.0, 0.0}}, {{0.1, 0.1}}, {{0.0, 0.1}}}};
	std::vector<unsigned> ch = { 0, 0, 1, 1 };
	bool threw = false;
	try {
		TextureLabelPlan p(m, uv, ch, 64, 64, twoColors(), 1, 1);
		(void) p;
	} catch (const std::length_error &) {
		threw = true;
	}
	TASK_CHECK(threw);

	// And exactly at the limit: a lone full-square chart is accepted.
	TriMesh one;
	one.vertices = { point(0, 0, 0), point(1, 0, 0), point(1, 1, 0),
	                 point(0, 1, 0) };
	one.faces = { TriMesh::Face(0, 1, 2), TriMesh::Face(0, 2, 3) };
	UvList uq(2);
	uq[0] = CornerUV{{{{0, 0}}, {{1, 0}}, {{1, 1}}}};
	uq[1] = CornerUV{{{{0, 0}}, {{1, 1}}, {{0, 1}}}};
	std::vector<unsigned> cq = { 0, 0 };
	TextureLabelPlan ok(one, uq, cq, 64, 64, twoColors(), 1, 1);
	TASK_CHECK(ok.nodes().size() == 4096);
	return 0;
}

// ---------------------------------------------------------------------
// Expansion group.
// ---------------------------------------------------------------------

int testExpansionMatchesBrute()
{
	TriMesh::set_verbose(0);
	Palette pal;
	TextureLabelPlan plan = makeQuadPlan(pal);
	size_t n = plan.nodes().size(), k = pal.size();
	TASK_CHECK(n == 4 && k == 3);

	std::vector<double> unary = trapUnary();
	std::vector<unsigned> init = trapInit();
	double e0 = energyOf(plan, pal, unary, init);
	TASK_CHECK(std::abs(e0 - 7.43) < 1e-9);

	// One full sweep already reaches the global optimum here; with the
	// budget exhausted after that sweep, the solver cannot yet claim
	// convergence because the next sweep has not verified stability.
	TextureLabelResult r1 = plan.solve(unary, init, 1);
	TASK_CHECK(!r1.converged);
	std::vector<double> ref1 = referenceTrace(plan, pal, unary, init, 1);
	TASK_CHECK(r1.energy_trace.size() == ref1.size());
	for (size_t i = 0; i < ref1.size(); i++)
		TASK_CHECK(std::abs(r1.energy_trace[i] - ref1[i]) < 1e-9);
	TASK_CHECK(std::abs(r1.energy_trace.back() - 3.4) < 1e-9);

	// Two sweeps reach the optimum energy, but the budget stops before the
	// confirming sweep, so this result is still not converged.
	std::vector<double> ref2 = referenceTrace(plan, pal, unary, init, 2);
	TextureLabelResult r2 = plan.solve(unary, init, 2);
	TASK_CHECK(r2.energy_trace.size() == ref2.size());
	for (size_t i = 0; i < ref2.size(); i++)
		TASK_CHECK(std::abs(r2.energy_trace[i] - ref2[i]) < 1e-9);
	TASK_CHECK(!r2.converged);

	TextureLabelResult full = plan.solve(unary, init, 64);
	TASK_CHECK(full.converged);
	TASK_CHECK(std::abs(full.energy_trace.back() - 3.02) < 1e-9);
	double opt = bruteOptimal(plan, pal, unary);
	TASK_CHECK(std::abs(opt - 3.02) < 1e-9);
	TASK_CHECK(full.energy_trace.back() >= opt - 1e-9);

	// At the reported final labeling, no alpha-expansion can improve.
	for (unsigned a = 0; a < (unsigned) k; a++) {
		double best = bruteExpansion(plan, pal, unary, full.labels, a);
		TASK_CHECK(full.energy_trace.back() - best <=
		           1e-10 * std::max(1.0, full.energy_trace.back()) + 1e-9);
	}
	TASK_CHECK(full.max_expansion_decrease <= 1e-9);
	for (size_t i = 0; i < n; i++)
		for (int c = 0; c < 3; c++)
			TASK_CHECK(full.colors[i][c] == pal[full.labels[i]][c]);
	return 0;
}

int testExpansionExhaustiveEnergy()
{
	TriMesh::set_verbose(0);
	Palette pal;
	TextureLabelPlan plan = makeQuadPlan(pal);
	size_t k = pal.size();

	// Compare every accepted trace value of the production solver with an
	// exhaustive binary search at each alpha (via referenceTrace), over
	// several initial labelings and unary fields.
	for (int trial = 0; trial < 12; trial++) {
		std::vector<double> unary(4 * k);
		for (size_t i = 0; i < unary.size(); i++)
			unary[i] = (double) ((i * 37 + trial * 101 + 13) % 19) / 4.0;
		std::vector<unsigned> init(4);
		for (size_t i = 0; i < 4; i++)
			init[i] = (unsigned) ((i + 3 * trial) % k);
		TextureLabelResult r = plan.solve(unary, init, 8);
		std::vector<double> ref = referenceTrace(plan, pal, unary, init, 8);
		TASK_CHECK(r.energy_trace.size() == ref.size());
		for (size_t i = 0; i < ref.size(); i++)
			TASK_CHECK(std::abs(r.energy_trace[i] - ref[i]) < 1e-9);
		TASK_CHECK(r.energy_trace.back() >=
		           bruteOptimal(plan, pal, unary) - 1e-9);
		for (unsigned a = 0; a < (unsigned) k; a++) {
			double best = bruteExpansion(plan, pal, unary,
			                             r.labels, a);
			TASK_CHECK(r.energy_trace.back() - best <= 1e-9);
		}
	}

	// A hand-checked expansion optimum: with these costs the first alpha=0
	// pass switches node 0 only (objective 4.4), which is exactly the
	// exhaustive binary optimum for that subproblem.
	std::vector<double> unary = trapUnary();
	std::vector<unsigned> init = trapInit();
	double best0 = bruteExpansion(plan, pal, unary, init, 0);
	TASK_CHECK(std::abs(best0 - 4.4) < 1e-9);

	// Whole-patch switch: pointwise greedy descent is stuck at 4.0 while
	// the alpha-expansion over the 3-label palette reaches 0.0.
	std::vector<double> bunary = blockUnary();
	std::vector<unsigned> cur(4, 0);
	double e = energyOf(plan, pal, bunary, cur);
	TASK_CHECK(std::abs(e - 4.0) < 1e-9);
	for (;;) {
		bool moved = false;
		for (size_t p = 0; p < cur.size(); p++) {
			for (unsigned l = 0; l < (unsigned) k; l++) {
				if (l == cur[p])
					continue;
				std::vector<unsigned> nxt = cur;
				nxt[p] = l;
				double en = energyOf(plan, pal, bunary, nxt);
				if (en < e - 1e-12) {
					cur = nxt;
					e = en;
					moved = true;
				}
			}
		}
		if (!moved)
			break;
	}
	TASK_CHECK(std::abs(e - 4.0) < 1e-9);
	TextureLabelResult r = plan.solve(bunary, cur, 64);
	TASK_CHECK(r.converged);
	TASK_CHECK(std::abs(r.energy_trace.back()) < 1e-12);
	for (size_t p = 0; p < 4; p++)
		TASK_CHECK(r.labels[p] == 1);
	TASK_CHECK(r.energy_trace.back() < e - 0.1);

	// The earlier trap exercises multi-round acceptance and ends at 3.02.
	TextureLabelResult rt = plan.solve(unary, trapInit(), 64);
	TASK_CHECK(rt.converged);
	TASK_CHECK(std::abs(rt.energy_trace.back() - 3.02) < 1e-9);
	TASK_CHECK(rt.energy_trace.size() >= 5);
	return 0;
}

int testExpansionZeroWeights()
{
	TriMesh::set_verbose(0);
	Palette pal = threeColors();
	TriMesh m = makeQuadMesh();
	UvList uv(2);
	uv[0] = CornerUV{{{{0, 0}}, {{1, 0}}, {{1, 1}}}};
	uv[1] = CornerUV{{{{0, 0}}, {{1, 1}}, {{0, 1}}}};
	std::vector<unsigned> ch = { 0, 0 };
	TextureLabelPlan plan(m, uv, ch, 2, 2, pal, 0.0, 0.0);
	// Zero-weight edges are still graph edges; they just cannot influence
	// the objective.
	TASK_CHECK(plan.edges().size() == 4);
	for (size_t i = 0; i < plan.edges().size(); i++)
		TASK_CHECK(plan.edges()[i].weight == 0.0);

	size_t n = plan.nodes().size(), k = pal.size();
	std::vector<double> unary(n * k, 5.0);
	for (size_t p = 0; p < n; p++)
		unary[p * k + (p % k)] = 0.0;
	std::vector<unsigned> init(n, 0);
	TextureLabelResult r = plan.solve(unary, init, 64);
	TASK_CHECK(r.converged);
	for (size_t p = 0; p < n; p++)
		TASK_CHECK(r.labels[p] == (unsigned) (p % k));
	TASK_CHECK(std::abs(r.energy_trace.back()) < 1e-12);
	TASK_CHECK(r.max_expansion_decrease <= 1e-12);
	return 0;
}

int testExpansionSameColorLabels()
{
	TriMesh::set_verbose(0);
	// Palette entries 0 and 1 are identical; the tie adds +0.01 for a
	// differing label, so the solver must keep a consistent labeling.
	Palette pal(3);
	pal[0] = Rgb{{1, 0, 0}};
	pal[1] = Rgb{{1, 0, 0}};
	pal[2] = Rgb{{0, 0, 1}};
	TriMesh m = makeQuadMesh();
	UvList uv(2);
	uv[0] = CornerUV{{{{0, 0}}, {{1, 0}}, {{1, 1}}}};
	uv[1] = CornerUV{{{{0, 0}}, {{1, 1}}, {{0, 1}}}};
	std::vector<unsigned> ch = { 0, 0 };
	TextureLabelPlan plan(m, uv, ch, 2, 2, pal, 1.0, 1.0);
	size_t n = plan.nodes().size();

	std::vector<double> unary(n * pal.size(), 0.0);
	std::vector<unsigned> init(n, 2);
	TextureLabelResult r = plan.solve(unary, init, 64);
	TASK_CHECK(r.converged);
	for (size_t p = 0; p < n; p++)
		TASK_CHECK(r.labels[p] == 2);
	TASK_CHECK(std::abs(r.energy_trace.back()) < 1e-12);

	// Prefer label 0 in unary: it must win over the identical label 1.
	std::vector<double> u2(n * pal.size(), 1.0);
	for (size_t p = 0; p < n; p++)
		u2[p * pal.size() + 0] = 0.0;
	TextureLabelResult r2 = plan.solve(u2, init, 64);
	TASK_CHECK(r2.converged);
	for (size_t p = 0; p < n; p++)
		TASK_CHECK(r2.labels[p] == 0);
	TASK_CHECK(std::abs(r2.energy_trace.back()) < 1e-12);
	return 0;
}

int testExpansionParallelEdges()
{
	TriMesh::set_verbose(0);
	// A tetrahedron split into two charts of two faces each.  Four distinct
	// geometric edges connect the two charts, and the UV layout packs each
	// chart entirely inside texel (0,0) of a 2x2 texture.  All four seams
	// therefore land on the same node pair and their contributions must be
	// summed into a single edge, not four parallel edges.
	TriMesh m;
	m.vertices = { point(1, 1, 1), point(-1, -1, 1), point(-1, 1, -1),
	               point(1, -1, -1) };
	// Outward-oriented tetrahedron faces.
	m.faces = { TriMesh::Face(0, 2, 1), TriMesh::Face(0, 1, 3),
	            TriMesh::Face(0, 3, 2), TriMesh::Face(1, 2, 3) };
	std::vector<unsigned> ch = { 0, 0, 1, 1 };

	// Unfold chart 0 (faces 0,1) around shared edge (0,1): vertex 0 at the
	// left, 1 at the right, 2 above and 3 below.
	const double u0[4][2] = { {0.05, 0.20}, {0.25, 0.20}, {0.15, 0.30},
	                          {0.15, 0.10} };
	// Chart 1 (faces 2,3) unfolds around edge (2,3), packed into the same
	// texel but a different chart.
	const double u1[4][2] = { {0.20, 0.30}, {0.20, 0.10}, {0.10, 0.20},
	                          {0.30, 0.20} };
	UvList uv(m.faces.size());
	for (size_t f = 0; f < m.faces.size(); f++) {
		for (int k = 0; k < 3; k++) {
			int v = m.faces[f][k];
			if (f < 2) {
				uv[f][k][0] = u0[v][0];
				uv[f][k][1] = u0[v][1];
			} else {
				uv[f][k][0] = u1[v][0];
				uv[f][k][1] = u1[v][1];
			}
		}
	}
	TextureLabelPlan plan(m, uv, ch, 2, 2, twoColors(), 1.0, 1.0);
	// One node per chart, both at (0,0).
	TASK_CHECK(plan.nodes().size() == 2);
	TASK_CHECK(plan.nodes()[0].chart == 0 && plan.nodes()[0].x == 0 &&
	           plan.nodes()[0].y == 0);
	TASK_CHECK(plan.nodes()[1].chart == 1 && plan.nodes()[1].x == 0 &&
	           plan.nodes()[1].y == 0);
	// No spatial edges (one cell each).  The four seams merge into one
	// edge whose weight is the sum of the four world edge lengths
	// (each 2*sqrt(2)).
	TASK_CHECK(plan.edges().size() == 1);
	TASK_CHECK(plan.edges()[0].a == 0 && plan.edges()[0].b == 1);
	TASK_CHECK(plan.edges()[0].weight > 0.0);
	// World lengths come from float vertices, so allow a float-sized
	// tolerance rather than the double tolerance used elsewhere.
	double expected = 8.0 * std::sqrt(2.0);
	TASK_CHECK(std::abs(plan.edges()[0].weight - expected) < 1e-5);
	// Key uniqueness and canonical orientation.
	std::set<std::pair<size_t, size_t> > keys;
	for (size_t i = 0; i < plan.edges().size(); i++) {
		const TextureEdge &e = plan.edges()[i];
		TASK_CHECK(e.a < e.b);
		TASK_CHECK(keys.insert(std::make_pair(e.a, e.b)).second);
		TASK_CHECK(e.weight > 0.0);
	}

	// Separately, the strip layout still produces no duplicate keys.
	TriMesh strip = makeStripMesh();
	UvList suv = stripUv();
	std::vector<unsigned> sch = { 0, 0, 1, 1 };
	TextureLabelPlan stripPlan(strip, suv, sch, 4, 4, twoColors(), 1.0, 1.0);
	std::set<std::pair<size_t, size_t> > skeys;
	for (size_t i = 0; i < stripPlan.edges().size(); i++) {
		const TextureEdge &e = stripPlan.edges()[i];
		TASK_CHECK(e.a < e.b);
		TASK_CHECK(skeys.insert(std::make_pair(e.a, e.b)).second);
	}
	return 0;
}

// ---------------------------------------------------------------------
// Iteration group.
// ---------------------------------------------------------------------

int testIterationTrace()
{
	TriMesh::set_verbose(0);
	Palette pal;
	TextureLabelPlan plan = makeQuadPlan(pal);
	std::vector<double> unary = trapUnary();
	std::vector<unsigned> init = trapInit();

	TextureLabelResult r = plan.solve(unary, init, 64);
	TASK_CHECK(r.converged);
	// Three sweeps with acceptances: the trap requires cooperation.
	TASK_CHECK(r.energy_trace.size() == 5);
	TASK_CHECK(std::abs(r.energy_trace.front() -
	                    energyOf(plan, pal, unary, init)) < 1e-9);
	for (size_t i = 1; i < r.energy_trace.size(); i++) {
		TASK_CHECK(r.energy_trace[i] < r.energy_trace[i - 1]);
		double eps = 1e-10 * std::max(1.0, r.energy_trace[i - 1]);
		TASK_CHECK(r.energy_trace[i - 1] - r.energy_trace[i] > eps);
	}
	// External recomputation of the final energy from the trace and the
	// returned labeling agrees.
	TASK_CHECK(std::abs(r.energy_trace.back() -
	                    energyOf(plan, pal, unary, r.labels)) < 1e-9);
	TASK_CHECK(r.max_expansion_decrease <= 1e-9);
	return 0;
}

int testIterationBudget()
{
	TriMesh::set_verbose(0);
	Palette pal;
	TextureLabelPlan plan = makeQuadPlan(pal);
	std::vector<double> unary = trapUnary();
	std::vector<unsigned> init = trapInit();

	// Two sweeps are needed to reach the optimum; with a budget of two the
	// second sweep is the one that improves, so the solver cannot know the
	// labeling is stable yet and reports not converged.
	TextureLabelResult r2 = plan.solve(unary, init, 2);
	TASK_CHECK(!r2.converged);
	TASK_CHECK(r2.energy_trace.size() == 5);
	TASK_CHECK(std::abs(r2.energy_trace.back() - 3.02) < 1e-9);
	TASK_CHECK(std::abs(r2.energy_trace.back() -
	                    energyOf(plan, pal, unary, r2.labels)) < 1e-9);
	double bestDec = 0;
	for (unsigned a = 0; a < (unsigned) pal.size(); a++) {
		double b = bruteExpansion(plan, pal, unary, r2.labels, a);
		bestDec = std::max(bestDec, r2.energy_trace.back() - b);
	}
	TASK_CHECK(std::abs(bestDec - r2.max_expansion_decrease) < 1e-9);
	TASK_CHECK(r2.max_expansion_decrease <= 1e-9);

	TextureLabelResult r3 = plan.solve(unary, init, 3);
	TASK_CHECK(r3.converged);
	TASK_CHECK(std::abs(r3.energy_trace.back() - 3.02) < 1e-9);

	// A genuinely unconverged result: one sweep leaves a positive
	// improvement available for some alpha.
	TextureLabelResult one = plan.solve(unary, init, 1);
	TASK_CHECK(!one.converged);
	double dec1 = 0;
	for (unsigned a = 0; a < (unsigned) pal.size(); a++) {
		double b = bruteExpansion(plan, pal, unary, one.labels, a);
		dec1 = std::max(dec1, one.energy_trace.back() - b);
	}
	TASK_CHECK(std::abs(dec1 - one.max_expansion_decrease) < 1e-9);
	TASK_CHECK(one.max_expansion_decrease > 1e-9);

	TextureLabelResult r1 = plan.solve(unary, init, 1);
	TASK_CHECK(!r1.converged);
	TASK_CHECK(r1.energy_trace.size() >= 2);
	TASK_CHECK(std::abs(r1.energy_trace.back() -
	                    energyOf(plan, pal, unary, r1.labels)) < 1e-9);
	// More budget never hurts.
	TASK_CHECK(r3.energy_trace.back() <= r2.energy_trace.back() + 1e-12);
	TASK_CHECK(r2.energy_trace.back() <= r1.energy_trace.back() + 1e-12);
	return 0;
}

int testIterationInvalid()
{
	TriMesh::set_verbose(0);
	Palette pal;
	TextureLabelPlan plan = makeQuadPlan(pal);
	size_t n = plan.nodes().size(), k = pal.size();
	std::vector<double> unary(n * k, 0.0);
	std::vector<unsigned> init(n, 0);
	bool threw;

	threw = false;
	try { plan.solve(std::vector<double>(n * k - 1, 0.0), init, 4); }
	catch (const std::invalid_argument &) { threw = true; }
	TASK_CHECK(threw);

	threw = false;
	try { plan.solve(unary, std::vector<unsigned>(n - 1, 0), 4); }
	catch (const std::invalid_argument &) { threw = true; }
	TASK_CHECK(threw);

	threw = false;
	try {
		std::vector<unsigned> bad(n, 0);
		bad[0] = (unsigned) k;
		plan.solve(unary, bad, 4);
	} catch (const std::invalid_argument &) { threw = true; }
	TASK_CHECK(threw);

	threw = false;
	try { plan.solve(unary, init, 0); }
	catch (const std::invalid_argument &) { threw = true; }
	TASK_CHECK(threw);

	threw = false;
	try { plan.solve(unary, init, 129); }
	catch (const std::invalid_argument &) { threw = true; }
	TASK_CHECK(threw);

	threw = false;
	try {
		std::vector<double> bad = unary;
		bad[0] = -1.0;
		plan.solve(bad, init, 4);
	} catch (const std::invalid_argument &) { threw = true; }
	TASK_CHECK(threw);

	threw = false;
	try {
		std::vector<double> bad = unary;
		bad[0] = std::numeric_limits<double>::infinity();
		plan.solve(bad, init, 4);
	} catch (const std::invalid_argument &) { threw = true; }
	TASK_CHECK(threw);
	return 0;
}

int testIterationLargeNonUniform()
{
	TriMesh::set_verbose(0);
	// A real 5x5 vertex grid, 32 triangles, 8x8 texture.  The unary field
	// prefers a stripe pattern, so the answer is genuinely non-uniform.
	TriMesh m;
	const int W = 5, H = 5;
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++)
			m.vertices.push_back(point((float) x, (float) y, 0.0f));
	for (int y = 0; y + 1 < H; y++) {
		for (int x = 0; x + 1 < W; x++) {
			int a = y * W + x, b = a + 1, c = a + W + 1, d = a + W;
			m.faces.push_back(TriMesh::Face(a, b, c));
			m.faces.push_back(TriMesh::Face(a, c, d));
		}
	}
	const size_t nf = m.faces.size();
	UvList uv(nf);
	for (size_t f = 0; f < nf; f++) {
		for (int k = 0; k < 3; k++) {
			int v = m.faces[f][k];
			int x = v % W, y = v / W;
			uv[f][k][0] = (double) x / (W - 1);
			uv[f][k][1] = (double) y / (H - 1);
		}
	}
	std::vector<unsigned> ch(nf, 0);
	Palette pal = threeColors();
	TextureLabelPlan plan(m, uv, ch, 8, 8, pal, 0.5, 1.0);
	const size_t n = plan.nodes().size(), k = pal.size();
	TASK_CHECK(n > 16);

	std::vector<double> unary(n * k, 2.0);
	for (size_t p = 0; p < n; p++) {
		const TextureNode &node = plan.nodes()[p];
		unsigned preferred = (unsigned) (node.x % k);
		unary[p * k + preferred] = 0.0;
	}
	std::vector<unsigned> init(n, 2);
	TextureLabelResult r = plan.solve(unary, init, 128);
	TASK_CHECK(r.converged);
	TASK_CHECK(r.labels.size() == n && r.colors.size() == n);
	bool nonUniform = false, sawNonZero = false;
	for (size_t p = 1; p < n; p++)
		if (r.labels[p] != r.labels[0])
			nonUniform = true;
	for (size_t p = 0; p < n; p++)
		if (r.labels[p] != 2)
			sawNonZero = true;
	TASK_CHECK(nonUniform && sawNonZero);
	TASK_CHECK(std::abs(r.energy_trace.back() -
	                    energyOf(plan, pal, unary, r.labels)) < 1e-7);
	for (size_t i = 1; i < r.energy_trace.size(); i++)
		TASK_CHECK(r.energy_trace[i] <= r.energy_trace[i - 1] + 1e-10);
	TASK_CHECK(r.max_expansion_decrease <= 1e-7);
	// Determinism on the larger instance.
	TextureLabelResult r2 = plan.solve(unary, init, 128);
	TASK_CHECK(r2.labels == r.labels);
	TASK_CHECK(r2.energy_trace == r.energy_trace);
	return 0;
}

// ---------------------------------------------------------------------
// Ownership group.
// ---------------------------------------------------------------------

int testOwnershipInterleaved()
{
	TriMesh::set_verbose(0);
	Palette pal;
	TextureLabelPlan plan = makeQuadPlan(pal);
	size_t n = plan.nodes().size(), k = pal.size();

	std::vector<double> u1(n * k, 3.0);
	for (size_t p = 0; p < n; p++)
		u1[p * k + 0] = 0.1 * (double) p;
	std::vector<unsigned> i1(n, 2);

	std::vector<double> u2(n * k, 3.0);
	for (size_t p = 0; p < n; p++)
		u2[p * k + 1] = 0.1 * (double) p;
	std::vector<unsigned> i2(n, 0);

	TextureLabelResult r1 = plan.solve(u1, i1, 64);
	std::vector<unsigned> r1labels = r1.labels;
	std::vector<double> r1trace = r1.energy_trace;
	std::vector<std::array<double, 3> > r1colors = r1.colors;
	bool r1conv = r1.converged;
	double r1dec = r1.max_expansion_decrease;

	TextureLabelResult r2 = plan.solve(u2, i2, 64);
	TASK_CHECK(r1.labels == r1labels);
	TASK_CHECK(r1.energy_trace == r1trace);
	TASK_CHECK(r1.colors == r1colors);
	TASK_CHECK(r1.converged == r1conv);
	TASK_CHECK(r1.max_expansion_decrease == r1dec);

	// Inputs untouched.
	for (size_t p = 0; p < n; p++) {
		TASK_CHECK(i1[p] == 2 && i2[p] == 0);
		TASK_CHECK(u1[p * k] == 0.1 * (double) p);
	}
	bool differ = false;
	for (size_t p = 0; p < n; p++)
		if (r1.labels[p] != r2.labels[p])
			differ = true;
	TASK_CHECK(differ);

	TextureLabelResult r3 = plan.solve(u1, i1, 64);
	TASK_CHECK(r3.labels == r1.labels);
	TASK_CHECK(r3.energy_trace == r1.energy_trace);
	TASK_CHECK(r3.colors == r1.colors);
	return 0;
}

int testOwnershipPlanGraphStable()
{
	TriMesh::set_verbose(0);
	Palette pal;
	TextureLabelPlan plan = makeQuadPlan(pal);
	std::vector<TextureNode> nodes = plan.nodes();
	std::vector<TextureEdge> edges = plan.edges();
	std::vector<double> unary(4 * pal.size(), 0.0);
	std::vector<unsigned> init(4, 0);
	TextureLabelResult r = plan.solve(unary, init, 64);
	TASK_CHECK(r.labels.size() == 4);
	TASK_CHECK(plan.nodes().size() == nodes.size());
	TASK_CHECK(plan.edges().size() == edges.size());
	for (size_t i = 0; i < nodes.size(); i++) {
		TASK_CHECK(plan.nodes()[i].chart == nodes[i].chart);
		TASK_CHECK(plan.nodes()[i].x == nodes[i].x);
		TASK_CHECK(plan.nodes()[i].y == nodes[i].y);
	}
	for (size_t i = 0; i < edges.size(); i++) {
		TASK_CHECK(plan.edges()[i].a == edges[i].a);
		TASK_CHECK(plan.edges()[i].b == edges[i].b);
		TASK_CHECK(plan.edges()[i].weight == edges[i].weight);
	}
	// A returned result owns its storage; mutating it cannot disturb later
	// solves.
	r.labels[0] = 99;
	r.energy_trace.push_back(123.0);
	r.colors.clear();
	TextureLabelResult r2 = plan.solve(unary, init, 64);
	TASK_CHECK(r2.labels.size() == 4);
	TASK_CHECK(r2.labels[0] != 99);
	TASK_CHECK(r2.energy_trace.size() >= 1);
	TASK_CHECK(r2.colors.size() == 4);
	return 0;
}

int testOwnershipCopyIndependent()
{
	TriMesh::set_verbose(0);
	Palette pal;
	TextureLabelPlan plan = makeQuadPlan(pal);
	TextureLabelPlan copy = plan;
	TextureLabelPlan assigned = makeQuadPlan(pal);
	assigned = plan;
	std::vector<double> unary(12);
	for (size_t i = 0; i < unary.size(); i++)
		unary[i] = (double) (i % 5);
	std::vector<unsigned> init(4, 1);
	TextureLabelResult a = plan.solve(unary, init, 64);
	TextureLabelResult b = copy.solve(unary, init, 64);
	TextureLabelResult c = assigned.solve(unary, init, 64);
	TASK_CHECK(a.labels == b.labels && a.labels == c.labels);
	TASK_CHECK(a.energy_trace == b.energy_trace);
	TASK_CHECK(a.energy_trace == c.energy_trace);
	// Copying the plan after a solve still yields the same graph.
	TASK_CHECK(copy.nodes().size() == plan.nodes().size());
	return 0;
}

} // namespace

const struct task_case task_cases[] = {
	{ "graph", "quad", testGraphQuad },
	{ "graph", "partial_coverage", testGraphPartialCoverage },
	{ "graph", "mirror_sampling", testGraphMirrorAndSampling },
	{ "graph", "different_density", testGraphDifferentDensity },
	{ "graph", "mirror", testGraphMirror },
	{ "graph", "on_grid_line", testGraphOnGridLine },
	{ "graph", "sparse_charts_shells", testGraphSparseChartsAndShells },
	{ "graph", "strip_input", testGraphStripInput },
	{ "graph", "source_unchanged", testGraphSourceUnchanged },
	{ "graph", "invalid_inputs", testGraphInvalidInputs },
	{ "graph", "too_many_nodes", testGraphTooManyNodes },
	{ "expansion", "matches_brute", testExpansionMatchesBrute },
	{ "expansion", "exhaustive_energy", testExpansionExhaustiveEnergy },
	{ "expansion", "zero_weights", testExpansionZeroWeights },
	{ "expansion", "same_color_labels", testExpansionSameColorLabels },
	{ "expansion", "parallel_edges", testExpansionParallelEdges },
	{ "iteration", "trace", testIterationTrace },
	{ "iteration", "budget", testIterationBudget },
	{ "iteration", "invalid", testIterationInvalid },
	{ "iteration", "large_nonuniform", testIterationLargeNonUniform },
	{ "ownership", "interleaved", testOwnershipInterleaved },
	{ "ownership", "plan_graph_stable", testOwnershipPlanGraphStable },
	{ "ownership", "copy_independent", testOwnershipCopyIndependent },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

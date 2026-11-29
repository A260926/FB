/*
TextureLabelPlan graph construction.

Builds the discrete label graph of a charted UV parameterization.  Everything
here is deterministic and uses only the C++11 standard library.
*/

#include "TextureLabelPlan.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

namespace trimesh {

namespace {

// Merge tolerance for coincident seam parameters.  Distinct events are
// guaranteed to be at least 1e-8 apart by the input contract.
const double kParamEps = 1e-12;

// Tiny positive offset used when the oriented seam segment lies exactly on a
// texture grid line.  The probe must stay far below the 1e-8 spacing of real
// events.
const double kProbe = 1e-10;

// Geometric tolerance for "touching" versus "positive overlap".  UV
// coordinates live in [0,1], so an absolute tolerance is safe.
const double kTouchEps = 1e-12;

// UV at barycentric-free index q (0,1,2) of the corner triangle.
inline double uvx(const TextureLabelPlan::CornerUV &t, int q)
{
	return t[(size_t) q][0];
}
inline double uvy(const TextureLabelPlan::CornerUV &t, int q)
{
	return t[(size_t) q][1];
}

// Exact incidence test between an axis-aligned cell [x,x+1]x[y,y+1] and the
// corner triangle.  Uses the separating-axis test: two closed convex sets are
// disjoint iff a separating axis exists among the two cell axes and the three
// triangle edge normals.  Results are unaffected by the (fixed) vertices,
// whereas a center-in-triangle test would depend on rounding.
bool cellTouchesTriangle(double x0, double y0, double x1, double y1,
                         const TextureLabelPlan::CornerUV &t)
{
	double vx[3] = { uvx(t, 0), uvx(t, 1), uvx(t, 2) };
	double vy[3] = { uvy(t, 0), uvy(t, 1), uvy(t, 2) };

	double tminx = std::min(vx[0], std::min(vx[1], vx[2]));
	double tmaxx = std::max(vx[0], std::max(vx[1], vx[2]));
	double tminy = std::min(vy[0], std::min(vy[1], vy[2]));
	double tmaxy = std::max(vy[0], std::max(vy[1], vy[2]));

	// Cell axes.  Strict comparisons: a cell that only touches the
	// triangle along an edge or at a corner has zero overlap area and is
	// not a node.
	if (tmaxx <= x0 + kTouchEps || tminx >= x1 - kTouchEps)
		return false;
	if (tmaxy <= y0 + kTouchEps || tminy >= y1 - kTouchEps)
		return false;

	// Edge axes of the triangle: the cell corners projected onto the inward
	// normal must straddle the triangle's vertex interval.  The cell is a
	// rectangle, so its projection onto any axis is spanned by its corners,
	// which are evaluated exactly.
	double cx[4] = { x0, x1, x0, x1 };
	double cy[4] = { y0, y0, y1, y1 };
	for (int e = 0; e < 3; e++) {
		int n = (e + 1) % 3;
		double ex = vx[n] - vx[e];
		double ey = vy[n] - vy[e];
		// Edge normal; the triangle spans from the edge line to the
		// opposite vertex.
		double ax = ey;
		double ay = -ex;
		double tmn = ax * vx[0] + ay * vy[0];
		double tmx = tmn;
		for (int v = 1; v < 3; v++) {
			double d = ax * vx[v] + ay * vy[v];
			if (d < tmn) tmn = d;
			if (d > tmx) tmx = d;
		}
		double cmin = ax * cx[0] + ay * cy[0];
		double cmax = cmin;
		for (int c = 1; c < 4; c++) {
			double d = ax * cx[c] + ay * cy[c];
			if (d < cmin) cmin = d;
			if (d > cmax) cmax = d;
		}
		if (cmax <= tmn + kTouchEps || cmin >= tmx - kTouchEps)
			return false;
	}
	return true;
}

// Positive-area overlap test between two UV triangles.  Both are convex, so
// a separating line, if any, is parallel to one of their edges.  For each
// candidate normal the projections are open intervals; overlap is strict.
bool trianglesOverlap(const TextureLabelPlan::CornerUV &p,
                      const TextureLabelPlan::CornerUV &q)
{
	double px[3] = { uvx(p, 0), uvx(p, 1), uvx(p, 2) };
	double py[3] = { uvy(p, 0), uvy(p, 1), uvy(p, 2) };
	double qx[3] = { uvx(q, 0), uvx(q, 1), uvx(q, 2) };
	double qy[3] = { uvy(q, 0), uvy(q, 1), uvy(q, 2) };
	for (int tri = 0; tri < 2; tri++) {
		const double *ax = tri ? qx : px;
		const double *ay = tri ? qy : py;
		for (int e = 0; e < 3; e++) {
			int n = (e + 1) % 3;
			double nx = ay[n] - ay[e];
			double ny = -(ax[n] - ax[e]);
			double plo = nx * px[0] + ny * py[0];
			double phi = plo;
			for (int v = 1; v < 3; v++) {
				double d = nx * px[v] + ny * py[v];
				if (d < plo) plo = d;
				else if (d > phi) phi = d;
			}
			double qlo = nx * qx[0] + ny * qy[0];
			double qhi = qlo;
			for (int v = 1; v < 3; v++) {
				double d = nx * qx[v] + ny * qy[v];
				if (d < qlo) qlo = d;
				if (d > qhi) qhi = d;
			}
			if (phi <= qlo + kTouchEps || qhi <= plo + kTouchEps)
				return false;
		}
	}
	return true;
}

// Texel index of a UV coordinate; the texture spans [0,1] in both axes.
inline size_t cellIndex(double s, size_t n, double scale)
{
	long k = (long) std::floor(s * scale);
	if (k < 0) k = 0;
	if ((size_t) k >= n) k = (long) n - 1;
	return (size_t) k;
}

// Map key ordered by chart, then y, then x so that the node array comes out
// in the required chart / y / x order.
inline std::pair<unsigned, std::pair<size_t, size_t> > cellKey(unsigned chart,
                                                               size_t x,
                                                               size_t y)
{
	return std::make_pair(chart, std::make_pair(y, x));
}

} // namespace

TextureLabelPlan::TextureLabelPlan(
	const TriMesh &mesh,
	const std::vector<CornerUV> &uv,
	const std::vector<unsigned> &chart_ids,
	size_t width, size_t height,
	const std::vector<std::array<double, 3> > &palette,
	double spatial_weight, double seam_weight)
	: palette_(palette), width_(width), height_(height)
{
	// ---- Argument validation -------------------------------------------
	if (width < 2 || width > 64 || height < 2 || height > 64)
		throw std::invalid_argument(
			"TextureLabelPlan: texture dimensions must lie in 2..64");
	if (palette.size() < 2 || palette.size() > 8)
		throw std::invalid_argument(
			"TextureLabelPlan: palette must hold 2..8 colors");
	for (size_t i = 0; i < palette.size(); i++) {
		for (int c = 0; c < 3; c++) {
			double v = palette[i][(size_t) c];
			if (!std::isfinite(v) || v < 0.0 || v > 1.0)
				throw std::invalid_argument(
					"TextureLabelPlan: palette components must be in [0,1]");
		}
	}
	if (!std::isfinite(spatial_weight) || spatial_weight < 0.0)
		throw std::invalid_argument(
			"TextureLabelPlan: spatial weight must be finite and non-negative");
	if (!std::isfinite(seam_weight) || seam_weight < 0.0)
		throw std::invalid_argument(
			"TextureLabelPlan: seam weight must be finite and non-negative");

	// The faces are unpacked on a private copy so the source mesh (and all
	// of its lazily-computed caches) is left exactly as it was.
	TriMesh work(mesh);
	work.need_faces();
	const std::vector<TriMesh::Face> &faces = work.faces;

	if (uv.size() != faces.size() || chart_ids.size() != faces.size())
		throw std::invalid_argument(
			"TextureLabelPlan: per-corner UV and chart ids must match faces");

	// Validate corners: finite, inside the unit square, non-degenerate.
	for (size_t f = 0; f < faces.size(); f++) {
		const CornerUV &t = uv[f];
		for (int q = 0; q < 3; q++) {
			double su = uvx(t, q), sv = uvy(t, q);
			if (!std::isfinite(su) || !std::isfinite(sv) ||
			    su < 0.0 || su > 1.0 || sv < 0.0 || sv > 1.0)
				throw std::invalid_argument(
					"TextureLabelPlan: UV corners must lie in [0,1]");
		}
		double area2 = (uvx(t, 1) - uvx(t, 0)) * (uvy(t, 2) - uvy(t, 0)) -
		               (uvy(t, 1) - uvy(t, 0)) * (uvx(t, 2) - uvx(t, 0));
		if (std::abs(area2) < 1e-14)
			throw std::invalid_argument(
				"TextureLabelPlan: UV triangle is degenerate");
	}

	// Validate geometry: finite, non-degenerate, consistently oriented, and
	// manifold (every undirected edge has at most two incident faces).
	const size_t nf = faces.size();
	if (nf == 0)
		throw std::invalid_argument("TextureLabelPlan: mesh has no faces");
	if (mesh.vertices.empty())
		throw std::invalid_argument("TextureLabelPlan: mesh has no vertices");

	for (size_t v = 0; v < mesh.vertices.size(); v++) {
		const point &p = mesh.vertices[v];
		if (!std::isfinite(p[0]) || !std::isfinite(p[1]) ||
		    !std::isfinite(p[2]))
			throw std::invalid_argument(
				"TextureLabelPlan: vertex coordinates must be finite");
	}

	bool have_area = false;

	for (size_t f = 0; f < nf; f++) {
		const TriMesh::Face &fc = faces[f];
		for (int j = 0; j < 3; j++) {
			int a = fc[j], b = fc[(j + 1) % 3];
			if (a < 0 || b < 0 || a == b ||
			    (size_t) a >= mesh.vertices.size() ||
			    (size_t) b >= mesh.vertices.size())
				throw std::invalid_argument(
					"TextureLabelPlan: invalid face vertex index");
		}
		point e1 = mesh.vertices[fc[1]] - mesh.vertices[fc[0]];
		point e2 = mesh.vertices[fc[2]] - mesh.vertices[fc[0]];
		double n2 = (double) length2(cross(e1, e2));
		if (n2 == 0.0)
			throw std::invalid_argument(
				"TextureLabelPlan: degenerate geometric triangle");
		have_area = true;
	}
	if (!have_area)
		throw std::invalid_argument("TextureLabelPlan: mesh has no area");

	// Adjacency comes from TriMesh's own across-edge map, computed on the
	// private copy.  across_edge[f][e] is the face across the edge opposite
	// corner e, i.e. the edge (e+1, e+2).
	work.need_across_edge();
	if (work.across_edge.size() != nf)
		throw std::invalid_argument("TextureLabelPlan: bad mesh connectivity");
	const std::vector<TriMesh::Face> &across = work.across_edge;

	// Edge index e is opposite corner e; its endpoints are corners e+1
	// and e+2 (mod 3).  In the neighboring face the same edge runs in the
	// opposite direction.
	// Reject duplicated directed half-edges (which would indicate a
	// non-manifold or inconsistently oriented edge) and undirected edges
	// shared by more than two faces.
	{
		std::set<std::pair<int, int> > seen;
		for (size_t f = 0; f < nf; f++) {
			for (int e = 0; e < 3; e++) {
				int a = faces[f][(e + 1) % 3];
				int b = faces[f][(e + 2) % 3];
				if (!seen.insert(std::make_pair(a, b)).second)
					throw std::invalid_argument(
						"TextureLabelPlan: mesh is not a consistently "
						"oriented manifold");
			}
		}
	}

	for (size_t f = 0; f < nf; f++) {
		for (int e = 0; e < 3; e++) {
			int g = across[f][e];
			if (g < 0 || (size_t) g <= f)
				continue;
			int a = faces[f][(e + 1) % 3], b = faces[f][(e + 2) % 3];
			int kb = -1;
			for (int k = 0; k < 3; k++)
				if (faces[g][k] == b)
					kb = k;
			if (kb < 0 || faces[g][(kb + 1) % 3] != a)
				throw std::invalid_argument(
					"TextureLabelPlan: inconsistent mesh orientation");
			// A real geometric edge shared by two faces of the same chart
			// must not show a UV discontinuity.
			if (chart_ids[f] != chart_ids[g])
				continue;
			int ka = (kb + 1) % 3;
			const CornerUV &tf = uv[f];
			const CornerUV &tg = uv[g];
			double tol = 1e-9;
			if (std::abs(uvx(tf, (e + 1) % 3) - uvx(tg, ka)) > tol ||
			    std::abs(uvy(tf, (e + 1) % 3) - uvy(tg, ka)) > tol ||
			    std::abs(uvx(tf, (e + 2) % 3) - uvx(tg, kb)) > tol ||
			    std::abs(uvy(tf, (e + 2) % 3) - uvy(tg, kb)) > tol)
				throw std::invalid_argument(
					"TextureLabelPlan: UVs are discontinuous along "
					"a shared edge inside a chart");
		}
	}

	// Vertex-manifold check: the faces around each vertex must form a
	// single fan (a bow-tie vertex would be non-manifold).
	{
		std::vector<std::vector<size_t> > incident(mesh.vertices.size());
		for (size_t f = 0; f < nf; f++)
			for (int k = 0; k < 3; k++)
				incident[(size_t) faces[f][k]].push_back(f);
		for (size_t v = 0; v < incident.size(); v++) {
			const std::vector<size_t> &fs = incident[v];
			if (fs.size() < 2)
				continue;
			std::map<size_t, size_t> pos;
			for (size_t i = 0; i < fs.size(); i++)
				pos[fs[i]] = i;
			std::vector<size_t> parent(fs.size());
			for (size_t i = 0; i < fs.size(); i++)
				parent[i] = i;
			for (size_t i = 0; i < fs.size(); i++) {
				size_t f = fs[i];
				for (int e = 0; e < 3; e++) {
					int g = across[f][e];
					if (g < 0)
						continue;
					// Only edges of f that touch v matter.
					int a = faces[f][(e + 1) % 3];
					int b = faces[f][(e + 2) % 3];
					if (a != (int) v && b != (int) v)
						continue;
					std::map<size_t, size_t>::const_iterator it =
						pos.find((size_t) g);
					if (it == pos.end())
						continue;
					size_t x = i, y = it->second;
					while (parent[x] != x)
						x = parent[x] = parent[parent[x]];
					while (parent[y] != y)
						y = parent[y] = parent[parent[y]];
					if (x != y)
						parent[x] = y;
				}
			}
			size_t root = 0;
			while (parent[root] != root)
				root = parent[root];
			for (size_t i = 1; i < fs.size(); i++) {
				size_t r = i;
				while (parent[r] != r)
					r = parent[r];
				if (r != root)
					throw std::invalid_argument(
						"TextureLabelPlan: non-manifold vertex");
			}
		}
	}

	// Every chart must be edge-connected: faces of one chart that sit in
	// different components of the chart's face graph are rejected.
	{
		std::vector<size_t> parent(nf);
		for (size_t f = 0; f < nf; f++)
			parent[f] = f;
		for (size_t f = 0; f < nf; f++) {
			for (int e = 0; e < 3; e++) {
				int g = across[f][e];
				if (g < 0 || (size_t) g <= f)
					continue;
				if (chart_ids[f] != chart_ids[g])
					continue;
				// Union with path halving (iterative find).
				size_t a = f, b = (size_t) g;
				while (parent[a] != a) a = parent[a] = parent[parent[a]];
				while (parent[b] != b) b = parent[b] = parent[parent[b]];
				if (a != b)
					parent[a] = b;
			}
		}
		std::map<unsigned, size_t> chart_root;
		for (size_t f = 0; f < nf; f++) {
			size_t r = f;
			while (parent[r] != r) r = parent[r];
			std::map<unsigned, size_t>::iterator it =
				chart_root.find(chart_ids[f]);
			if (it == chart_root.end())
				chart_root.insert(std::make_pair(chart_ids[f], r));
			else if (it->second != r)
				throw std::invalid_argument(
					"TextureLabelPlan: a chart is not edge-connected");
		}
	}

	// Pairwise positive-area overlap inside a single chart.  Triangles that
	// merely share an edge or a corner have zero overlap and are legal.
	for (size_t f = 0; f < nf; f++) {
		for (size_t g = f + 1; g < nf; g++) {
			if (chart_ids[f] != chart_ids[g])
				continue;
			if (trianglesOverlap(uv[f], uv[g]))
				throw std::invalid_argument(
					"TextureLabelPlan: UV triangles overlap inside "
					"a chart");
		}
	}

	// ---- Effective (chart, x, y) cells --------------------------------
	// A cell is a node when it has positive-area overlap with one of the
	// chart's UV triangles.  Different charts at the same texel stay apart.
	typedef std::pair<unsigned, std::pair<size_t, size_t> > CellKey;
	std::set<CellKey> cells;
	for (size_t f = 0; f < nf; f++) {
		const CornerUV &t = uv[f];
		unsigned c = chart_ids[f];
		double tminx = std::min(uvx(t, 0), std::min(uvx(t, 1), uvx(t, 2)));
		double tmaxx = std::max(uvx(t, 0), std::max(uvx(t, 1), uvx(t, 2)));
		double tminy = std::min(uvy(t, 0), std::min(uvy(t, 1), uvy(t, 2)));
		double tmaxy = std::max(uvy(t, 0), std::max(uvy(t, 1), uvy(t, 2)));
		// Cell range of the triangle's bounding box (indices are clamped
		// to the texture, so a coordinate of exactly 1 maps to the last
		// cell).
		size_t x0 = cellIndex(tminx, width_, (double) width_);
		size_t x1 = cellIndex(tmaxx, width_, (double) width_);
		size_t y0 = cellIndex(tminy, height_, (double) height_);
		size_t y1 = cellIndex(tmaxy, height_, (double) height_);
		for (size_t y = y0; y <= y1; y++) {
			for (size_t x = x0; x <= x1; x++) {
				double cx0 = (double) x / (double) width_;
				double cx1 = (double) (x + 1) / (double) width_;
				double cy0 = (double) y / (double) height_;
				double cy1 = (double) (y + 1) / (double) height_;
				if (cellTouchesTriangle(cx0, cy0, cx1, cy1, t)) {
					cells.insert(cellKey(c, x, y));
					if (cells.size() > 4096)
						throw std::length_error(
							"TextureLabelPlan: more than 4096 "
							"effective texture cells");
				}
			}
		}
	}

	if (cells.size() > 4096)
		throw std::length_error(
			"TextureLabelPlan: more than 4096 effective texture cells");

	// Sorted by chart / y / x already.
	std::map<CellKey, size_t> index;
	for (std::set<CellKey>::const_iterator it = cells.begin();
	     it != cells.end(); ++it) {
		size_t id = nodes_.size();
		nodes_.push_back(TextureNode(it->first, it->second.second,
		                             it->second.first));
		index.insert(std::make_pair(*it, id));
	}

	// ---- Spatial 4-neighborhood inside each chart ----------------------
	std::map<std::pair<size_t, size_t>, double> weights;
	for (size_t i = 0; i < nodes_.size(); i++) {
		const TextureNode &n = nodes_[i];
		static const int dx[2] = { 1, 0 };
		static const int dy[2] = { 0, 1 };
		for (int d = 0; d < 2; d++) {
			long nx = (long) n.x + dx[d];
			long ny = (long) n.y + dy[d];
			if (nx < 0 || ny < 0 ||
			    (size_t) nx >= width_ || (size_t) ny >= height_)
				continue;
			std::map<CellKey, size_t>::const_iterator it = index.find(
				cellKey(n.chart, (size_t) nx, (size_t) ny));
			if (it == index.end())
				continue;
			std::pair<size_t, size_t> key(i, it->second);
			if (key.first == key.second)
				continue;
			if (key.second < key.first)
				std::swap(key.first, key.second);
			weights[key] += spatial_weight;
		}
	}

	// ---- Seam edges across real mesh edges between different charts ---
	for (size_t f = 0; f < nf; f++) {
		for (int j = 0; j < 3; j++) {
			int g = across[f][j];
			if (g < 0 || (size_t) g <= f)
				continue; // boundary or already handled pair
			unsigned c1 = chart_ids[f], c2 = chart_ids[g];
			if (c1 == c2)
				continue;
			int ia = faces[f][(j + 1) % 3];
			int ib = faces[f][(j + 2) % 3];
			// Orient from the smaller vertex index to the larger one.
			bool oriented = ia < ib;
			const CornerUV &ta = uv[f];
			const CornerUV &tb = uv[g];
			// Corner position of a mesh vertex in each triangle.
			int fa[3], fb[3];
			for (int k = 0; k < 3; k++) {
				fa[k] = faces[f][k];
				fb[k] = faces[g][k];
			}
			int aIn1 = -1, bIn1 = -1, aIn2 = -1, bIn2 = -1;
			for (int k = 0; k < 3; k++) {
				if (fa[k] == ia) aIn1 = k;
				if (fa[k] == ib) bIn1 = k;
				if (fb[k] == ia) aIn2 = k;
				if (fb[k] == ib) bIn2 = k;
			}
			if (aIn1 < 0 || bIn1 < 0 || aIn2 < 0 || bIn2 < 0)
				continue; // inconsistent topology, should not happen

			// Endpoint UVs in the canonical (lo vertex first) order.
			double u0[2], v0[2], u1[2], v1[2];
			int la1 = oriented ? aIn1 : bIn1;
			int lb1 = oriented ? bIn1 : aIn1;
			int la2 = oriented ? aIn2 : bIn2;
			int lb2 = oriented ? bIn2 : aIn2;
			u0[0] = uvx(ta, la1); v0[0] = uvy(ta, la1);
			u1[0] = uvx(ta, lb1); v1[0] = uvy(ta, lb1);
			u0[1] = uvx(tb, la2); v0[1] = uvy(tb, la2);
			u1[1] = uvx(tb, lb2); v1[1] = uvy(tb, lb2);

			// UV of the corner opposite the shared edge in each face; a
			// seam lying exactly on a grid line is resolved by stepping
			// from the edge towards this corner.
			int opp1 = 3 - aIn1 - bIn1;
			int opp2 = 3 - aIn2 - bIn2;
			double ou[2] = { uvx(ta, opp1), uvx(tb, opp2) };
			double ov[2] = { uvy(ta, opp1), uvy(tb, opp2) };

			// Grid-line crossings of both sides.
			std::vector<double> params;
			params.push_back(0.0);
			params.push_back(1.0);
			for (int side = 0; side < 2; side++) {
				double du = u1[side] - u0[side];
				double dv = v1[side] - v0[side];
				if (du != 0.0) {
					double lo = std::min(u0[side], u1[side]);
					double hi = std::max(u0[side], u1[side]);
					long k0 = (long) std::ceil(lo * (double) width_);
					long k1 = (long) std::floor(hi * (double) width_);
					for (long k = k0; k <= k1; k++) {
						double gu = (double) k / (double) width_;
						double s = (gu - u0[side]) / du;
						if (s > 0.0 && s < 1.0)
							params.push_back(s);
					}
				}
				if (dv != 0.0) {
					double lo = std::min(v0[side], v1[side]);
					double hi = std::max(v0[side], v1[side]);
					long k0 = (long) std::ceil(lo * (double) height_);
					long k1 = (long) std::floor(hi * (double) height_);
					for (long k = k0; k <= k1; k++) {
						double gv = (double) k / (double) height_;
						double s = (gv - v0[side]) / dv;
						if (s > 0.0 && s < 1.0)
							params.push_back(s);
					}
				}
			}
			std::sort(params.begin(), params.end());
			std::vector<double> merged;
			for (size_t i = 0; i < params.size(); i++) {
				if (!merged.empty() &&
				    params[i] - merged.back() <= kParamEps)
					continue;
				merged.push_back(params[i]);
			}
			// Exact endpoints are present; zero-length end segments cannot
			// occur because distinct events are at least 1e-8 apart.

			point pa = mesh.vertices[ia], pb = mesh.vertices[ib];
			double world = (double) length(pb - pa);

			// One representative probe per segment on each side.
			for (size_t s = 0; s + 1 < merged.size(); s++) {
				double t0 = merged[s], t1 = merged[s + 1];
				if (t1 - t0 <= kParamEps)
					continue;
				double tm = 0.5 * (t0 + t1);

				size_t nodeA = static_cast<size_t>(-1);
				size_t nodeB = static_cast<size_t>(-1);
				bool ok = true;
				for (int side = 0; side < 2 && ok; side++) {
					double u = u0[side] + tm * (u1[side] - u0[side]);
					double v = v0[side] + tm * (v1[side] - v0[side]);
					// If the shared edge runs exactly along a vertical
					// (resp. horizontal) grid line, step a tiny amount
					// towards the face's opposite UV corner so the
					// intended side of the line is unambiguous.  The
					// corner cannot lie on that same line, otherwise the
					// UV triangle would be degenerate.
					double gu = std::floor(u * (double) width_ + 0.5) /
					            (double) width_;
					if (std::abs(u - gu) <= kParamEps &&
					    std::abs(u0[side] - gu) <= kParamEps &&
					    std::abs(u1[side] - gu) <= kParamEps)
						u += (ou[side] > gu) ? kProbe : -kProbe;
					double gv = std::floor(v * (double) height_ + 0.5) /
					            (double) height_;
					if (std::abs(v - gv) <= kParamEps &&
					    std::abs(v0[side] - gv) <= kParamEps &&
					    std::abs(v1[side] - gv) <= kParamEps)
						v += (ov[side] > gv) ? kProbe : -kProbe;
					size_t cx = cellIndex(u, width_, (double) width_);
					size_t cy = cellIndex(v, height_, (double) height_);
					std::map<CellKey, size_t>::const_iterator it =
						index.find(cellKey(side == 0 ? c1 : c2,
							cx, cy));
					if (it == index.end())
						ok = false;
					else if (side == 0)
						nodeA = it->second;
					else
						nodeB = it->second;
				}
				if (!ok || nodeA == nodeB)
					continue;
				std::pair<size_t, size_t> key(nodeA, nodeB);
				if (key.second < key.first)
					std::swap(key.first, key.second);
				weights[key] += seam_weight * world * (t1 - t0);
			}
		}
	}

	// ---- Emit summed, sorted, undirected edges -------------------------
	edges_.reserve(weights.size());
	for (std::map<std::pair<size_t, size_t>, double>::const_iterator it =
			weights.begin(); it != weights.end(); ++it) {
		edges_.push_back(TextureEdge(it->first.first, it->first.second,
		                             it->second));
	}
}

} // namespace trimesh

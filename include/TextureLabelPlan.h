#ifndef TEXTURELABELPLAN_H
#define TEXTURELABELPLAN_H
/*
Discrete texture labeling across UV charts.

A TextureLabelPlan turns a triangulated mesh together with a per-corner UV
parameterization and per-face chart ids into a label graph: one node per
texture cell that overlaps an unfolded triangle of a chart (not merely its
center), plus a spatial 4-neighborhood inside each chart and weighted seam
edges joining the cells on either side of every real mesh edge whose two
faces live in different charts.  solve() then runs alpha-expansions over a
fixed palette with exact max-flow/min-cut subproblems.

The plan takes a private copy of the geometry it needs.  The source TriMesh is
never modified (its lazily computed connectivity caches stay untouched).
*/

#include "TriMesh.h"
#include <array>
#include <cstddef>
#include <vector>

namespace trimesh {

struct TextureNode {
	unsigned chart;
	size_t x;
	size_t y;

	TextureNode() : chart(0), x(0), y(0) {}
	TextureNode(unsigned c, size_t xx, size_t yy) : chart(c), x(xx), y(yy) {}

	// Nodes are ordered by chart, then y, then x.
	bool operator<(const TextureNode &o) const
	{
		if (chart != o.chart) return chart < o.chart;
		if (y != o.y) return y < o.y;
		return x < o.x;
	}
	bool operator==(const TextureNode &o) const
	{
		return chart == o.chart && x == o.x && y == o.y;
	}
	bool operator!=(const TextureNode &o) const { return !(*this == o); }
};

struct TextureEdge {
	size_t a;
	size_t b;
	double weight;

	TextureEdge() : a(0), b(0), weight(0) {}
	TextureEdge(size_t aa, size_t bb, double w) : a(aa), b(bb), weight(w) {}
};

struct TextureLabelResult {
	std::vector<unsigned> labels;
	std::vector<std::array<double, 3> > colors;
	std::vector<double> energy_trace;
	bool converged;
	double max_expansion_decrease;

	TextureLabelResult()
		: converged(false), max_expansion_decrease(0.0) {}
};

class TextureLabelPlan {
public:
	typedef std::array<std::array<double, 2>, 3> CornerUV;

	TextureLabelPlan(const TriMesh &mesh,
	                 const std::vector<CornerUV> &uv,
	                 const std::vector<unsigned> &chart_ids,
	                 size_t width, size_t height,
	                 const std::vector<std::array<double, 3> > &palette,
	                 double spatial_weight, double seam_weight);

	const std::vector<TextureNode> &nodes() const { return nodes_; }
	const std::vector<TextureEdge> &edges() const { return edges_; }
	const std::vector<std::array<double, 3> > &palette() const
		{ return palette_; }

	TextureLabelResult solve(const std::vector<double> &unary,
	                         const std::vector<unsigned> &initial,
	                         size_t max_sweeps = 64) const;

private:
	std::vector<TextureNode> nodes_;
	std::vector<TextureEdge> edges_;
	std::vector<std::array<double, 3> > palette_;
	size_t width_;
	size_t height_;
};

} // namespace trimesh

#endif

/*
Texture label example.

Builds a small two-chart mesh whose charts share a geometric edge but use
different UV sampling densities, labels every effective texel with the real
TextureLabelPlan, and writes one P3 image per chart plus a report.
*/

#include "TextureLabelPlan.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace trimesh;

namespace {

typedef std::array<std::array<double, 2>, 3> CornerUV;

// Two quads sharing the edge (1,2).  Chart 0 is the left half, chart 1 the
// right half; chart 1 is given a denser texel footprint by a 2:1 texture,
// so the same shared world edge crosses different numbers of grid lines on
// the two sides.
void buildMesh(TriMesh &m, std::vector<CornerUV> &uv,
               std::vector<unsigned> &chart)
{
	m.vertices = {
		point(0, 0, 0), point(1, 0, 0), point(1, 1, 0), point(0, 1, 0),
		point(2, 0, 0), point(2, 1, 0)
	};
	m.faces = {
		TriMesh::Face(0, 1, 2), TriMesh::Face(0, 2, 3),
		TriMesh::Face(1, 4, 5), TriMesh::Face(1, 5, 2)
	};
	uv.resize(4);
	// Chart 0 maps the left quad to u in [0, 0.5], v in [0, 1]; on an 8x8
	// texture that is four columns and eight rows.
	uv[0] = CornerUV{{{{0.0, 0.0}}, {{0.5, 0.0}}, {{0.5, 1.0}}}};
	uv[1] = CornerUV{{{{0.0, 0.0}}, {{0.5, 1.0}}, {{0.0, 1.0}}}};
	// Chart 1 maps the right quad to u in [0.5, 1] but a shorter v band,
	// [0.2, 0.8].  The shared geometric vertices (1,2) therefore have
	// different UV samples on the two sides of the seam: along the same
	// world edge chart 0 crosses eight texel rows while chart 1 crosses a
	// differently spaced set of rows, so the seam parameter lists must be
	// merged from both sides.
	uv[2] = CornerUV{{{{0.5, 0.2}}, {{1.0, 0.2}}, {{1.0, 0.8}}}};
	uv[3] = CornerUV{{{{0.5, 0.2}}, {{1.0, 0.8}}, {{0.5, 0.8}}}};
	chart = { 0, 0, 1, 1 };
}

void writePpm(const std::string &path, size_t texW, size_t texH,
              unsigned chart, const std::vector<TextureNode> &nodes,
              const std::vector<unsigned> &labels,
              const std::vector<std::array<double, 3> > &palette)
{
	// Blank background for texels with no node in this chart.
	std::vector<std::array<int, 3> > img(texW * texH);
	for (size_t i = 0; i < img.size(); i++) {
		img[i][0] = 16;
		img[i][1] = 16;
		img[i][2] = 16;
	}
	for (size_t i = 0; i < nodes.size(); i++) {
		if (nodes[i].chart != chart)
			continue;
		if (nodes[i].x >= texW || nodes[i].y >= texH)
			continue;
		const std::array<double, 3> &c = palette[labels[i]];
		std::array<int, 3> &px = img[nodes[i].y * texW + nodes[i].x];
		for (int k = 0; k < 3; k++) {
			double v = c[(size_t) k];
			if (v < 0) v = 0;
			if (v > 1) v = 1;
			px[(size_t) k] = (int) std::floor(v * 255.0 + 0.5);
		}
	}
	FILE *fp = std::fopen(path.c_str(), "w");
	if (!fp) {
		std::fprintf(stderr, "cannot write %s\n", path.c_str());
		std::exit(1);
	}
	std::fprintf(fp, "P3\n%zu %zu\n255\n", texW, texH);
	for (size_t y = 0; y < texH; y++) {
		for (size_t x = 0; x < texW; x++) {
			const std::array<int, 3> &px = img[y * texW + x];
			std::fprintf(fp, "%d %d %d\n", px[0], px[1], px[2]);
		}
	}
	std::fclose(fp);
}

} // namespace

int main(int argc, char **argv)
{
	if (argc != 2) {
		std::fprintf(stderr, "usage: %s <output-dir>\n", argv[0]);
		return 2;
	}
	const std::string dir = argv[1];

	TriMesh mesh;
	std::vector<CornerUV> uv;
	std::vector<unsigned> chart;
	buildMesh(mesh, uv, chart);

	const size_t texW = 8, texH = 8;
	std::vector<std::array<double, 3> > palette(3);
	palette[0] = std::array<double, 3>{{0.85, 0.2, 0.15}};
	palette[1] = std::array<double, 3>{{0.15, 0.7, 0.25}};
	palette[2] = std::array<double, 3>{{0.2, 0.3, 0.9}};

	TextureLabelPlan plan(mesh, uv, chart, texW, texH, palette, 0.35, 1.0);
	const size_t n = plan.nodes().size();
	const size_t k = palette.size();
	if (n == 0) {
		std::fprintf(stderr, "no effective texels\n");
		return 1;
	}

	// Unary costs: each node prefers a label derived from its position, so
	// the result is a real spatial pattern rather than one flat color.  The
	// initial labeling is all label 2, which is a poor fit for most texels,
	// so the solve must lower the energy.
	std::vector<double> unary(n * k, 1.2);
	for (size_t p = 0; p < n; p++) {
		const TextureNode &node = plan.nodes()[p];
		unsigned preferred = (unsigned) ((node.x / 2 + node.y / 2 +
		                                 node.chart) % k);
		unary[p * k + preferred] = 0.0;
	}

	std::vector<unsigned> initial(n, 2);
	TextureLabelResult result = plan.solve(unary, initial, 64);
	if (!result.converged) {
		std::fprintf(stderr, "solver did not converge\n");
		return 1;
	}
	if (result.energy_trace.size() < 2) {
		std::fprintf(stderr, "no energy decrease\n");
		return 1;
	}
	const double initialEnergy = result.energy_trace.front();
	const double finalEnergy = result.energy_trace.back();
	if (!(finalEnergy < initialEnergy)) {
		std::fprintf(stderr, "energy did not decrease\n");
		return 1;
	}

	// Distinct chart ids from the plan.
	std::vector<unsigned> charts;
	for (size_t i = 0; i < n; i++) {
		if (charts.empty() || charts.back() != plan.nodes()[i].chart)
			charts.push_back(plan.nodes()[i].chart);
	}
	if (charts.size() != 2) {
		std::fprintf(stderr, "expected two charts\n");
		return 1;
	}

	for (size_t c = 0; c < charts.size(); c++) {
		char name[64];
		std::snprintf(name, sizeof(name), "chart_%zu.ppm", c);
		writePpm(dir + "/" + name, texW, texH, charts[c],
		         plan.nodes(), result.labels, palette);
	}

	FILE *rep = std::fopen((dir + "/report.txt").c_str(), "w");
	if (!rep) {
		std::fprintf(stderr, "cannot write report\n");
		return 1;
	}
	std::fprintf(rep, "nodes %zu\n", n);
	std::fprintf(rep, "initial_energy %.12g\n", initialEnergy);
	std::fprintf(rep, "final_energy %.12g\n", finalEnergy);
	std::fprintf(rep, "converged %d\n", result.converged ? 1 : 0);
	std::fclose(rep);
	return 0;
}

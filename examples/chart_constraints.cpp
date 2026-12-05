/*
 * Hard chart constraint example.
 *
 * Builds a bent strip of triangles, pins a group of faces into one chart with hard joins,
 * forces a hard seam across the strip, runs ComputeChartsConstrained + PackCharts and writes an
 * SVG in which every source triangle is drawn colored by its resulting chart.
 *
 * Usage: chart_constraints <output.svg>
 */
#include "source/xatlas/xatlas.h"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

struct Mesh
{
	std::vector<float> positions;
	std::vector<uint32_t> indices;
	uint32_t vertexCount = 0;
	uint32_t faceCount = 0;
};

// A strip folded 90 degrees along its length: nCells square cells, alternating between a
// horizontal floor and a vertical wall, so the surface cannot be one planar projection.
static Mesh makeBentStrip(uint32_t nCells)
{
	Mesh m;
	m.vertexCount = (nCells + 1) * 2;
	m.positions.resize(m.vertexCount * 3);
	for (uint32_t i = 0; i <= nCells; i++) {
		const bool up = (i % 2) == 1;
		m.positions[(i * 2 + 0) * 3 + 0] = float(i);
		m.positions[(i * 2 + 0) * 3 + 1] = up ? 1.0f : 0.0f;
		m.positions[(i * 2 + 0) * 3 + 2] = 0.0f;
		m.positions[(i * 2 + 1) * 3 + 0] = float(i);
		m.positions[(i * 2 + 1) * 3 + 1] = up ? 1.0f : 0.0f;
		m.positions[(i * 2 + 1) * 3 + 2] = 1.0f;
	}
	for (uint32_t i = 0; i < nCells; i++) {
		const uint32_t a = i * 2, b = i * 2 + 1, c = (i + 1) * 2, d = (i + 1) * 2 + 1;
		m.indices.push_back(a); m.indices.push_back(b); m.indices.push_back(d);
		m.indices.push_back(a); m.indices.push_back(d); m.indices.push_back(c);
	}
	m.faceCount = (uint32_t)m.indices.size() / 3;
	return m;
}

static int cornerOfEdge(const Mesh &m, uint32_t f, uint32_t v0, uint32_t v1)
{
	for (int c = 0; c < 3; c++) {
		if (m.indices[f * 3 + c] == v0 && m.indices[f * 3 + (c + 1) % 3] == v1)
			return c;
	}
	return -1;
}

static void markEdge(std::vector<uint8_t> &flags, const Mesh &m, uint32_t v0, uint32_t v1, uint8_t value)
{
	for (uint32_t f = 0; f < m.faceCount; f++) {
		int c = cornerOfEdge(m, f, v0, v1);
		if (c >= 0)
			flags[f * 3 + c] = value;
		c = cornerOfEdge(m, f, v1, v0);
		if (c >= 0)
			flags[f * 3 + c] = value;
	}
}

static void chartColor(int32_t chartIndex, float rgb[3])
{
	static const float palette[][3] = {
		{ 0.86f, 0.44f, 0.36f }, { 0.37f, 0.66f, 0.84f }, { 0.55f, 0.76f, 0.42f },
		{ 0.92f, 0.74f, 0.34f }, { 0.62f, 0.52f, 0.78f }, { 0.34f, 0.78f, 0.74f }
	};
	const float *c = palette[((unsigned)chartIndex) % (sizeof(palette) / sizeof(palette[0]))];
	rgb[0] = c[0]; rgb[1] = c[1]; rgb[2] = c[2];
}

} // namespace

int main(int argc, char **argv)
{
	if (argc != 2) {
		std::fprintf(stderr, "usage: %s <output.svg>\n", argv[0]);
		return 1;
	}
	xatlas::SetPrint(nullptr, false);
	const uint32_t nCells = 6;
	const uint32_t cutAfterCell = 3;
	Mesh mesh = makeBentStrip(nCells);
	std::vector<uint8_t> flags(mesh.faceCount * 3, 0);
	// Hard join every internal shared edge, so each side of the strip is one transitive
	// join component.
	std::vector<bool> isDirected(mesh.vertexCount * mesh.vertexCount, false);
	for (uint32_t f = 0; f < mesh.faceCount; f++) {
		for (int c = 0; c < 3; c++) {
			const uint32_t a = mesh.indices[f * 3 + c];
			const uint32_t b = mesh.indices[f * 3 + (c + 1) % 3];
			isDirected[a * mesh.vertexCount + b] = true;
		}
	}
	for (uint32_t f = 0; f < mesh.faceCount; f++) {
		for (int c = 0; c < 3; c++) {
			const uint32_t a = mesh.indices[f * 3 + c];
			const uint32_t b = mesh.indices[f * 3 + (c + 1) % 3];
			if (isDirected[b * mesh.vertexCount + a])
				flags[f * 3 + c] = 2;
		}
	}
	// Force a seam across the full strip width between cutAfterCell and cutAfterCell + 1.
	// The two cells share the single edge (v2, v3); it is removed from the join first, leaving
	// two independent join components.
	const uint32_t v2 = (cutAfterCell + 1) * 2, v3 = (cutAfterCell + 1) * 2 + 1;
	markEdge(flags, mesh, v2, v3, 0);
	markEdge(flags, mesh, v2, v3, 1);

	xatlas::Atlas *atlas = xatlas::Create();
	xatlas::MeshDecl decl;
	decl.vertexPositionData = mesh.positions.data();
	decl.vertexCount = mesh.vertexCount;
	decl.vertexPositionStride = sizeof(float) * 3;
	decl.indexData = mesh.indices.data();
	decl.indexCount = (uint32_t)mesh.indices.size();
	decl.indexFormat = xatlas::IndexFormat::UInt32;
	if (xatlas::AddMesh(atlas, decl) != xatlas::AddMeshError::Success)
		return 2;
	if (!xatlas::SetMeshChartConstraints(atlas, 0, flags.data(), (uint32_t)flags.size()))
		return 3;
	if (!xatlas::ComputeChartsConstrained(atlas))
		return 4;
	xatlas::PackOptions packOptions;
	packOptions.padding = 4;
	packOptions.texelsPerUnit = 64.0f;
	xatlas::PackCharts(atlas, packOptions);
	if (atlas->chartCount < 2 || atlas->meshes[0].indexCount != mesh.indices.size())
		return 5;

	FILE *file = std::fopen(argv[1], "w");
	if (!file) {
		std::fprintf(stderr, "cannot open %s\n", argv[1]);
		return 6;
	}
	const xatlas::Mesh &out = atlas->meshes[0];
	const float margin = 8.0f;
	const float width = float(atlas->width) + margin * 2.0f;
	const float height = float(atlas->height) + margin * 2.0f;
	std::fprintf(file, "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%g\" height=\"%g\" viewBox=\"0 0 %g %g\">\n", width, height, width, height);
	std::fprintf(file, "<rect x=\"0\" y=\"0\" width=\"%g\" height=\"%g\" fill=\"#111418\"/>\n", width, height);
	// One filled polygon per source triangle, colored by the chart it was assigned to.
	for (uint32_t f = 0; f < mesh.faceCount; f++) {
		float rgb[3];
		int32_t chart = -1;
		std::fprintf(file, "<polygon points=\"");
		for (int c = 0; c < 3; c++) {
			const xatlas::Vertex &v = out.vertexArray[out.indexArray[f * 3 + c]];
			chart = v.chartIndex;
			std::fprintf(file, "%s%g,%g", c == 0 ? "" : " ", v.uv[0] + margin, v.uv[1] + margin);
		}
		chartColor(chart, rgb);
		std::fprintf(file, "\" fill=\"rgb(%d,%d,%d)\" stroke=\"#0c0e11\" stroke-width=\"1\"/>\n",
			int(rgb[0] * 255), int(rgb[1] * 255), int(rgb[2] * 255));
	}
	// Outline chart boundaries as paths so the hard seam is visible.
	std::fprintf(file, "<path d=\"");
	for (uint32_t c = 0; c < out.chartCount; c++) {
		const xatlas::Chart &chart = out.chartArray[c];
		for (uint32_t j = 0; j < chart.faceCount; j++) {
			const uint32_t f = chart.faceArray[j];
			for (int k = 0; k < 3; k++) {
				const xatlas::Vertex &v0 = out.vertexArray[out.indexArray[f * 3 + k]];
				const xatlas::Vertex &v1 = out.vertexArray[out.indexArray[f * 3 + (k + 1) % 3]];
				std::fprintf(file, "%sM%g,%gL%g,%g", k == 0 && j == 0 ? "" : " ", v0.uv[0] + margin, v0.uv[1] + margin, v1.uv[0] + margin, v1.uv[1] + margin);
			}
		}
	}
	std::fprintf(file, "\" fill=\"none\" stroke=\"#f4f6f8\" stroke-width=\"1.25\"/>\n");
	std::fprintf(file, "<text x=\"%g\" y=\"%g\" fill=\"#f4f6f8\" font-family=\"sans-serif\" font-size=\"12\">%u source faces, %u charts (hard joins + hard seam)</text>\n",
		margin, height - 4.0f, mesh.faceCount, atlas->chartCount);
	std::fprintf(file, "</svg>\n");
	std::fclose(file);
	const uint32_t chartCount = atlas->chartCount;
	const uint32_t atlasWidth = atlas->width;
	const uint32_t atlasHeight = atlas->height;
	xatlas::Destroy(atlas);
	std::printf("wrote %s: %u faces, %u charts, atlas %ux%u\n", argv[1], mesh.faceCount, chartCount, atlasWidth, atlasHeight);
	return 0;
}

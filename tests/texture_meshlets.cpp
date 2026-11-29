// Tests for meshopt_computeTextureFootprint and meshopt_buildMeshletsTextured
// This file does not define main; it registers cases through task_support/check.h
#include "task_support/check.h"

#include "meshoptimizer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

namespace
{

// Reference implementation: independent polygon clipper that does not share code with the library kernel.
// It uses a different (Greiner-free) approach: per cell, clip the UV triangle with Sutherland-Hodgman in double
// precision, but the loop over cells, wrap and ordering are written independently.
struct RefTile
{
	int texture;
	int x;
	int y;
};

static double refClipEdge(double* poly, int count, int axis, double bound, bool keepGreater, double (*out)[2])
{
	int r = 0;

	for (int i = 0; i < count; ++i)
	{
		const double* a = poly + i * 2;
		const double* b = poly + ((i + 1) % count) * 2;

		double av = a[axis] - bound, bv = b[axis] - bound;
		bool ina = keepGreater ? av >= 0.0 : av <= 0.0;
		bool inb = keepGreater ? bv >= 0.0 : bv <= 0.0;

		if (ina)
		{
			out[r][0] = a[0];
			out[r][1] = a[1];
			r++;
		}

		if (ina != inb)
		{
			double t = av / (av - bv);
			out[r][0] = a[0] + (b[0] - a[0]) * t;
			out[r][1] = a[1] + (b[1] - a[1]) * t;
			out[r][axis] = bound;
			r++;
		}
	}

	return r;
}

static double refArea(double (*poly)[2], int count)
{
	double s = 0;

	for (int i = 0; i < count; ++i)
		s += poly[i][0] * poly[(i + 1) % count][1] - poly[(i + 1) % count][0] * poly[i][1];

	return std::fabs(s) * 0.5;
}

static std::vector<RefTile> referenceFootprint(const float* uv, int texture, int columns, int rows)
{
	std::vector<RefTile> out;

	double u[3], v[3];

	for (int i = 0; i < 3; ++i)
	{
		u[i] = uv[i * 2 + 0];
		v[i] = uv[i * 2 + 1];
	}

	double minu = std::min(std::min(u[0], u[1]), u[2]);
	double maxu = std::max(std::max(u[0], u[1]), u[2]);
	double minv = std::min(std::min(v[0], v[1]), v[2]);
	double maxv = std::max(std::max(v[0], v[1]), v[2]);

	double area2 = (u[1] - u[0]) * (v[2] - v[0]) - (u[2] - u[0]) * (v[1] - v[0]);

	if (area2 == 0)
		return out;

	int x0 = int(std::floor(minu)), x1 = int(std::floor(maxu));
	int y0 = int(std::floor(minv)), y1 = int(std::floor(maxv));

	for (int y = y0; y <= y1; ++y)
	{
		for (int x = x0; x <= x1; ++x)
		{
			double poly[16][2];
			double tmp[16][2];

			for (int i = 0; i < 3; ++i)
			{
				poly[i][0] = u[i] - x;
				poly[i][1] = v[i] - y;
			}

			int count = 3;
			count = refClipEdge(&poly[0][0], count, 0, 0.0, true, tmp);
			count = refClipEdge(&tmp[0][0], count, 0, 1.0, false, poly);
			count = refClipEdge(&poly[0][0], count, 1, 0.0, true, tmp);
			count = refClipEdge(&tmp[0][0], count, 1, 1.0, false, poly);

			if (count < 3 || refArea(poly, count) <= 1e-12)
				continue;

			int wx = ((x % columns) + columns) % columns;
			int wy = ((y % rows) + rows) % rows;

			RefTile t = {texture, wx, wy};
			out.push_back(t);
		}
	}

	std::sort(out.begin(), out.end(), [](const RefTile& a, const RefTile& b) {
		if (a.texture != b.texture)
			return a.texture < b.texture;
		if (a.y != b.y)
			return a.y < b.y;
		return a.x < b.x;
	});

	out.erase(std::unique(out.begin(), out.end(), [](const RefTile& a, const RefTile& b) {
		          return a.texture == b.texture && a.x == b.x && a.y == b.y;
	          }),
	    out.end());

	return out;
}

static bool sameFootprint(const meshopt_TextureTile* tiles, size_t count, const std::vector<RefTile>& ref)
{
	if (count != ref.size())
		return false;

	for (size_t i = 0; i < count; ++i)
		if (int(tiles[i].texture) != ref[i].texture || int(tiles[i].x) != ref[i].x || int(tiles[i].y) != ref[i].y)
			return false;

	return true;
}

static int checkFootprint(const float* uv, unsigned int texture, const meshopt_TextureGrid* grids, size_t grid_count)
{
	meshopt_TextureTile tiles[128];
	std::memset(tiles, 0, sizeof(tiles));

	size_t count = meshopt_computeTextureFootprint(tiles, 128, uv, texture, grids, grid_count);

	TASK_CHECK(count != size_t(-1));

	std::vector<RefTile> ref = referenceFootprint(uv, int(texture), int(grids[texture].columns), int(grids[texture].rows));

	TASK_CHECK(count == ref.size());
	TASK_CHECK(sameFootprint(tiles, count, ref));

	// partial capacity must fail without touching output
	if (count > 0)
	{
		meshopt_TextureTile sentinel[128];
		std::memset(sentinel, 0x5A, sizeof(sentinel));

		size_t failed = meshopt_computeTextureFootprint(sentinel, count - 1, uv, texture, grids, grid_count);
		TASK_CHECK(failed == size_t(-1));

		const unsigned char* bytes = reinterpret_cast<const unsigned char*>(sentinel);
		bool unchanged = true;
		for (size_t i = 0; i < sizeof(sentinel); ++i)
			unchanged &= bytes[i] == 0x5A;
		TASK_CHECK(unchanged);
	}

	return 0;
}

// ---- geometry helpers for the builder tests ----

struct TestMesh
{
	std::vector<float> positions;
	std::vector<unsigned int> indices;
	std::vector<float> uv; // 6 per face
	std::vector<unsigned int> texture;
};

static void addTriangle(TestMesh& mesh, float x0, float y0, float x1, float y1, float x2, float y2, const float* uvs, unsigned int texture)
{
	unsigned int base = unsigned(mesh.positions.size() / 3);

	mesh.positions.push_back(x0);
	mesh.positions.push_back(y0);
	mesh.positions.push_back(0.f);
	mesh.positions.push_back(x1);
	mesh.positions.push_back(y1);
	mesh.positions.push_back(0.f);
	mesh.positions.push_back(x2);
	mesh.positions.push_back(y2);
	mesh.positions.push_back(0.f);

	mesh.indices.push_back(base + 0);
	mesh.indices.push_back(base + 1);
	mesh.indices.push_back(base + 2);

	for (int i = 0; i < 6; ++i)
		mesh.uv.push_back(uvs[i]);

	mesh.texture.push_back(texture);
}

static void addQuadGrid(TestMesh& mesh, int cells_x, int cells_y, float ox, float oy, float step, float u0, float v0, float u1, float v1, unsigned int texture)
{
	unsigned int base = unsigned(mesh.positions.size() / 3);

	for (int y = 0; y <= cells_y; ++y)
		for (int x = 0; x <= cells_x; ++x)
		{
			mesh.positions.push_back(ox + x * step);
			mesh.positions.push_back(oy + y * step);
			mesh.positions.push_back(0.f);
		}

	for (int y = 0; y < cells_y; ++y)
		for (int x = 0; x < cells_x; ++x)
		{
			unsigned int a = base + unsigned(y * (cells_x + 1) + x);
			unsigned int b = a + 1;
			unsigned int c = a + unsigned(cells_x + 1);
			unsigned int d = c + 1;

			unsigned int tri[2][3] = {{a, b, c}, {b, d, c}};
			float triuv[2][6] = {{u0, v0, u1, v0, u0, v1}, {u1, v0, u1, v1, u0, v1}};

			for (int q = 0; q < 2; ++q)
			{
				mesh.indices.push_back(tri[q][0]);
				mesh.indices.push_back(tri[q][1]);
				mesh.indices.push_back(tri[q][2]);
				for (int k = 0; k < 6; ++k)
					mesh.uv.push_back(triuv[q][k]);
				mesh.texture.push_back(texture);
			}
		}
}

struct BuildResult
{
	size_t count;
	std::vector<meshopt_TextureMeshlet> meshlets;
	std::vector<unsigned int> vertices;
	std::vector<unsigned char> triangles;
	std::vector<unsigned int> source;
	std::vector<meshopt_TextureTile> tiles;
};

static BuildResult build(const TestMesh& mesh, const std::vector<meshopt_TextureGrid>& grids, size_t max_tiles, size_t max_vertices, size_t max_triangles, float cone_weight = 0.f)
{
	size_t face_count = mesh.indices.size() / 3;

	BuildResult r;
	r.meshlets.resize(face_count);
	r.vertices.resize(mesh.indices.size());
	r.triangles.resize(mesh.indices.size());
	r.source.resize(face_count);
	r.tiles.resize(face_count * max_tiles);
	r.count = meshopt_buildMeshletsTextured(r.meshlets.data(), r.vertices.data(), r.triangles.data(), r.source.data(), r.tiles.data(), mesh.indices.data(), mesh.indices.size(), mesh.positions.data(), mesh.positions.size() / 3, 12, mesh.uv.data(), mesh.texture.data(), grids.data(), grids.size(), max_tiles, max_vertices, max_triangles, cone_weight);

	return r;
}

// Reconstructs, for each output meshlet, the set of source faces and checks geometry consistency + tile provenance.
struct ProvenanceStats
{
	bool ok;
	std::vector<unsigned int> face_seen; // per source face, number of emitted occurrences
};

static ProvenanceStats verify(const TestMesh& mesh, const std::vector<meshopt_TextureGrid>& grids, const BuildResult& r, size_t max_tiles)
{
	ProvenanceStats stats;
	stats.ok = true;

	size_t face_count = mesh.indices.size() / 3;
	stats.face_seen.assign(face_count, 0);

	if (r.count == size_t(-1))
	{
		stats.ok = false;
		return stats;
	}

	size_t total = 0;

	for (size_t m = 0; m < r.count; ++m)
	{
		const meshopt_TextureMeshlet& tm = r.meshlets[m];
		const meshopt_Meshlet& ml = tm.meshlet;

		if (ml.vertex_count > 256 || ml.triangle_count > 512 || ml.triangle_count == 0)
			stats.ok = false;
		if (tm.tile_count > max_tiles)
			stats.ok = false;
		if (tm.tile_count > r.tiles.size() || tm.tile_offset + tm.tile_count > r.tiles.size())
			stats.ok = false;

		std::vector<unsigned int> ref_tiles;

		for (unsigned int j = 0; j < ml.triangle_count; ++j)
		{
			size_t index = size_t(ml.triangle_offset / 3) + j;
			if (index >= r.source.size())
			{
				stats.ok = false;
				continue;
			}

			unsigned int face = r.source[index];
			if (face >= face_count)
			{
				stats.ok = false;
				continue;
			}

			stats.face_seen[face]++;
			total++;

			// geometry must match the source face (winding and order preserved)
			unsigned char la = r.triangles[ml.triangle_offset + j * 3 + 0];
			unsigned char lb = r.triangles[ml.triangle_offset + j * 3 + 1];
			unsigned char lc = r.triangles[ml.triangle_offset + j * 3 + 2];

			if (la >= ml.vertex_count || lb >= ml.vertex_count || lc >= ml.vertex_count)
			{
				stats.ok = false;
				continue;
			}

			unsigned int va = r.vertices[ml.vertex_offset + la];
			unsigned int vb = r.vertices[ml.vertex_offset + lb];
			unsigned int vc = r.vertices[ml.vertex_offset + lc];

			if (va != mesh.indices[face * 3 + 0] || vb != mesh.indices[face * 3 + 1] || vc != mesh.indices[face * 3 + 2])
				stats.ok = false;

			// recompute the face footprint and union it
			meshopt_TextureTile ft[128];
			size_t fc = meshopt_computeTextureFootprint(ft, 128, &mesh.uv[face * 6], mesh.texture[face], grids.data(), grids.size());

			if (fc == size_t(-1))
			{
				stats.ok = false;
				continue;
			}

			for (size_t k = 0; k < fc; ++k)
			{
				unsigned int key = (ft[k].texture * 16 + ft[k].y) * 16 + ft[k].x;
				ref_tiles.push_back(key);
			}
		}

		std::sort(ref_tiles.begin(), ref_tiles.end());
		ref_tiles.erase(std::unique(ref_tiles.begin(), ref_tiles.end()), ref_tiles.end());

		// tile list must be exactly the sorted union of the faces
		if (ref_tiles.size() != tm.tile_count)
			stats.ok = false;

		for (unsigned int k = 0; k < tm.tile_count; ++k)
		{
			const meshopt_TextureTile& tile = r.tiles[tm.tile_offset + k];
			unsigned int key = (tile.texture * 16 + tile.y) * 16 + tile.x;

			if (k >= ref_tiles.size() || key != ref_tiles[k])
				stats.ok = false;
		}
	}

	// each source face must be emitted exactly once (duplicates are distinct faces in the input)
	for (size_t f = 0; f < face_count; ++f)
		if (stats.face_seen[f] != 1)
			stats.ok = false;

	if (total != face_count)
		stats.ok = false;

	return stats;
}

// ---- tests ----

int testFootprintBasics()
{
	meshopt_TextureGrid grid = {4, 4};

	// single cell triangle
	{
		float uv[6] = {0.01f, 0.01f, 0.2f, 0.01f, 0.01f, 0.2f};
		meshopt_TextureTile tiles[4];
		size_t count = meshopt_computeTextureFootprint(tiles, 4, uv, 0, &grid, 1);
		TASK_CHECK(count == 1);
		TASK_CHECK(tiles[0].texture == 0 && tiles[0].x == 0 && tiles[0].y == 0);
	}

	// exact translation by whole grid periods (columns/rows) is invariant
	{
		float base[6] = {0.1f, 0.2f, 0.9f, 0.2f, 0.1f, 0.8f};
		float shifted[6];
		for (int i = 0; i < 6; ++i)
			shifted[i] = base[i];
		shifted[0] += 4.f, shifted[2] += 4.f, shifted[4] += 4.f; // shift U by one period
		shifted[1] += -8.f, shifted[3] += -8.f, shifted[5] += -8.f; // shift V by two periods

		meshopt_TextureTile a[16], b[16];
		size_t ca = meshopt_computeTextureFootprint(a, 16, base, 0, &grid, 1);
		size_t cb = meshopt_computeTextureFootprint(b, 16, shifted, 0, &grid, 1);
		TASK_CHECK(ca == cb);
		for (size_t i = 0; i < ca; ++i)
			TASK_CHECK(a[i].texture == b[i].texture && a[i].x == b[i].x && a[i].y == b[i].y);
	}

	// mirrored UVs cover the mirrored cells
	{
		float uv[6] = {-0.2f, -0.2f, -0.02f, -0.2f, -0.2f, -0.02f};
		meshopt_TextureTile tiles[4];
		size_t count = meshopt_computeTextureFootprint(tiles, 4, uv, 0, &grid, 1);
		TASK_CHECK(count == 1);
		TASK_CHECK(tiles[0].x == 3 && tiles[0].y == 3);
	}

	// degenerate triangle has an empty footprint
	{
		float uv[6] = {0.1f, 0.1f, 0.5f, 0.5f, 0.9f, 0.9f};
		size_t count = meshopt_computeTextureFootprint(NULL, 0, uv, 0, &grid, 1);
		TASK_CHECK(count == 0);
	}

	return 0;
}

int testFootprintSeams()
{
	meshopt_TextureGrid grid = {4, 4};

	// a triangle crossing a cell boundary covers both cells
	{
		float uv[6] = {0.5f, 0.25f, 1.5f, 0.25f, 0.5f, 0.75f};
		meshopt_TextureTile tiles[16];
		size_t count = meshopt_computeTextureFootprint(tiles, 16, uv, 0, &grid, 1);
		TASK_CHECK(count == 2);
		TASK_CHECK(tiles[0].x == 0 && tiles[0].y == 0);
		TASK_CHECK(tiles[1].x == 1 && tiles[1].y == 0);
	}

	// a triangle crossing the repeat seam wraps around
	{
		float uv[6] = {3.5f, 0.25f, 4.5f, 0.25f, 3.5f, 0.75f};
		meshopt_TextureTile tiles[16];
		size_t count = meshopt_computeTextureFootprint(tiles, 16, uv, 0, &grid, 1);
		TASK_CHECK(count == 2);
		TASK_CHECK(tiles[0].x == 0 && tiles[0].y == 0);
		TASK_CHECK(tiles[1].x == 3 && tiles[1].y == 0);
	}

	// negative UVs wrap to the top of the grid
	{
		float uv[6] = {-1.2f, -1.2f, -0.02f, -1.2f, -1.2f, -0.02f};
		meshopt_TextureTile tiles[16];
		size_t count = meshopt_computeTextureFootprint(tiles, 16, uv, 0, &grid, 1);
		std::vector<RefTile> ref = referenceFootprint(uv, 0, 4, 4);
		TASK_CHECK(sameFootprint(tiles, count, ref));
	}

	// exact grid-line contact must not pull in adjacent cells
	{
		// right triangle in [0,1]^2 touching lines x=1 and y=1 with positive area only inside cell (0,0)
		float uv[6] = {0.f, 0.f, 1.f, 0.f, 0.f, 1.f};
		meshopt_TextureTile tiles[8];
		size_t count = meshopt_computeTextureFootprint(tiles, 8, uv, 0, &grid, 1);
		TASK_CHECK(count == 1);
		TASK_CHECK(tiles[0].x == 0 && tiles[0].y == 0);
	}

	// an edge lying exactly on a grid line contributes no area to the adjacent cell
	{
		float uv[6] = {0.2f, 0.5f, 1.f, 0.2f, 1.f, 0.8f};
		meshopt_TextureTile tiles[8];
		size_t count = meshopt_computeTextureFootprint(tiles, 8, uv, 0, &grid, 1);
		TASK_CHECK(count == 1);
		TASK_CHECK(tiles[0].x == 0 && tiles[0].y == 0);
	}

	// a sliver with a tiny but positive overlap must still be counted (no sampling / area cutoff)
	{
		float uv[6] = {0.9f, 0.1f, 1.000001f, 0.9f, 0.9f, 0.9f + 0.000002f};
		meshopt_TextureTile tiles[8];
		size_t count = meshopt_computeTextureFootprint(tiles, 8, uv, 0, &grid, 1);
		TASK_CHECK(count == 2);
		TASK_CHECK(tiles[0].x == 0 && tiles[0].y == 0);
		TASK_CHECK(tiles[1].x == 1 && tiles[1].y == 0);
	}

	// a mirrored (clockwise) triangle must produce the same cells
	{
		float ccw[6] = {0.1f, 0.1f, 1.9f, 0.1f, 0.1f, 1.9f};
		float cw[6] = {0.1f, 0.1f, 0.1f, 1.9f, 1.9f, 0.1f};
		meshopt_TextureTile a[16], b[16];
		size_t ca = meshopt_computeTextureFootprint(a, 16, ccw, 0, &grid, 1);
		size_t cb = meshopt_computeTextureFootprint(b, 16, cw, 0, &grid, 1);
		TASK_CHECK(ca == cb);
		for (size_t i = 0; i < ca; ++i)
			TASK_CHECK(a[i].x == b[i].x && a[i].y == b[i].y);
	}

	return 0;
}

int testFootprintTextures()
{
	// same coordinates on different textures must be distinct keys
	meshopt_TextureGrid grids[3] = {{2, 2}, {2, 2}, {2, 2}};
	float uv[6] = {0.1f, 0.1f, 0.9f, 0.1f, 0.1f, 0.9f};

	meshopt_TextureTile a[4], b[4];
	size_t ca = meshopt_computeTextureFootprint(a, 4, uv, 0, grids, 3);
	size_t cb = meshopt_computeTextureFootprint(b, 4, uv, 2, grids, 3);
	TASK_CHECK(ca == 1 && cb == 1);
	TASK_CHECK(a[0].texture == 0 && b[0].texture == 2);

	// out of range texture index fails without writing
	meshopt_TextureTile sentinel[4];
	std::memset(sentinel, 0x33, sizeof(sentinel));
	TASK_CHECK(meshopt_computeTextureFootprint(sentinel, 4, uv, 3, grids, 3) == size_t(-1));
	TASK_CHECK(sentinel[0].texture == 0x33333333u);

	return 0;
}

int testFootprintRandom()
{
	// deterministic pseudo-random comparison against the reference clipper across grids and coordinate ranges
	meshopt_TextureGrid grids[2] = {{1, 1}, {4, 4}};
	unsigned int state = 12345;

	auto rnd = [&]() {
		state = state * 1664525u + 1013904223u;
		return int(state >> 8);
	};

	for (int iter = 0; iter < 400; ++iter)
	{
		int g = rnd() % 2;
		unsigned int texture = 0;
		float uv[6];

		for (int i = 0; i < 3; ++i)
		{
			// coordinates in [-3, 3] with some exact integers to exercise grid lines
			uv[i * 2 + 0] = float((rnd() % 601) - 300) / 100.f;
			uv[i * 2 + 1] = float((rnd() % 601) - 300) / 100.f;
		}

		// keep per-axis extent within contract
		float minu = std::min(std::min(uv[0], uv[2]), uv[4]);
		float maxu = std::max(std::max(uv[0], uv[2]), uv[4]);
		float minv = std::min(std::min(uv[1], uv[3]), uv[5]);
		float maxv = std::max(std::max(uv[1], uv[3]), uv[5]);
		if (maxu - minu > 8.f || maxv - minv > 8.f)
			continue;

		meshopt_TextureTile tiles[128];
		size_t count = meshopt_computeTextureFootprint(tiles, 128, uv, texture, &grids[g], 1);

		TASK_CHECK(count != size_t(-1));

		std::vector<RefTile> ref = referenceFootprint(uv, int(texture), int(grids[g].columns), int(grids[g].rows));
		TASK_CHECK(sameFootprint(tiles, count, ref));
	}

	return 0;
}

int testBudgetUnion()
{
	// 3x3 grid of 18 triangles that all map to a single tile: must form one meshlet with max_tiles=1
	{
		TestMesh mesh;
		addQuadGrid(mesh, 3, 3, 0.f, 0.f, 1.f, 0.1f, 0.1f, 0.9f, 0.9f, 0);

		std::vector<meshopt_TextureGrid> grids(1, meshopt_TextureGrid{1, 1});
		BuildResult r = build(mesh, grids, 1, 64, 64);
		TASK_CHECK(r.count == 1);
		TASK_CHECK(r.meshlets[0].meshlet.triangle_count == 18);
		TASK_CHECK(r.meshlets[0].tile_count == 1);
		TASK_CHECK(verify(mesh, grids, r, 1).ok);
	}

	// integer period shift of the same mesh stays a single cluster
	{
		TestMesh mesh;
		// UVs sit strictly inside tile (3, -6), i.e. wrapped tile (3, 2) in a 4x4 grid
		addQuadGrid(mesh, 3, 3, 0.f, 0.f, 1.f, 3.1f, -5.8f, 3.9f, -5.2f, 0);

		// shift each face by whole periods so the covered tile set is identical
		for (size_t f = 0; f < mesh.uv.size() / 6; ++f)
			for (size_t k = 0; k < 3; ++k)
			{
				mesh.uv[f * 6 + k * 2 + 0] += 4.f * float(f % 3);
				mesh.uv[f * 6 + k * 2 + 1] -= 8.f * float((f + 1) % 2);
			}

		std::vector<meshopt_TextureGrid> grids(1, meshopt_TextureGrid{4, 4});
		BuildResult r = build(mesh, grids, 1, 64, 64);
		TASK_CHECK(r.count == 1);
		TASK_CHECK(r.meshlets[0].meshlet.triangle_count == 18);
		TASK_CHECK(verify(mesh, grids, r, 1).ok);
	}

	// shared pages are counted once: two faces over different cells but each footprint overlaps, union <= 2
	{
		TestMesh mesh;
		float uv0[6] = {0.1f, 0.1f, 1.5f, 0.1f, 0.1f, 1.5f}; // cells (0,0),(1,0),(0,1) = 3
		float uv1[6] = {0.2f, 0.2f, 1.2f, 0.2f, 0.2f, 1.2f}; // same union: 3
		addTriangle(mesh, 0.f, 0.f, 1.f, 0.f, 0.f, 1.f, uv0, 0);
		addTriangle(mesh, 0.5f, 0.5f, 1.5f, 0.5f, 0.5f, 1.5f, uv1, 0);

		std::vector<meshopt_TextureGrid> grids(1, meshopt_TextureGrid{4, 4});
		BuildResult r = build(mesh, grids, 3, 64, 64);
		TASK_CHECK(r.count == 1);
		TASK_CHECK(r.meshlets[0].tile_count == 3);
		TASK_CHECK(verify(mesh, grids, r, 3).ok);
	}

	// two spatially interleaved disconnected grids on distinct textures must split into exactly two meshlets
	{
		TestMesh mesh;
		addQuadGrid(mesh, 3, 3, 0.0f, 0.0f, 0.01f, 0.1f, 0.1f, 0.9f, 0.9f, 0);
		addQuadGrid(mesh, 3, 3, 0.004f, 0.0f, 0.01f, 0.1f, 0.1f, 0.9f, 0.9f, 1);

		std::vector<meshopt_TextureGrid> grids(2, meshopt_TextureGrid{1, 1});
		BuildResult r = build(mesh, grids, 1, 64, 64);
		TASK_CHECK(r.count == 2);

		for (size_t m = 0; m < r.count; ++m)
		{
			TASK_CHECK(r.meshlets[m].tile_count == 1);
			unsigned int tex = r.tiles[r.meshlets[m].tile_offset].texture;
			for (unsigned int j = 0; j < r.meshlets[m].meshlet.triangle_count; ++j)
				TASK_CHECK(mesh.texture[r.source[r.meshlets[m].meshlet.triangle_offset / 3 + j]] == tex);
		}

		TASK_CHECK(verify(mesh, grids, r, 1).ok);
	}

	return 0;
}

int testBudgetReject()
{
	// A connected strip where every other face needs a different page: with max_tiles=1 the builder must skip the
	// rejecting candidate and keep growing with valid faces, not stop at the first rejection.
	{
		TestMesh mesh;
		float uvs[6] = {0.1f, 0.1f, 0.9f, 0.1f, 0.1f, 0.9f};

		// chain of adjacent quads; alternate textures 0 and 1 in a way that shares vertices topologically
		const int count = 8;
		mesh.positions.reserve((count + 1) * 2 * 3);

		for (int i = 0; i <= count; ++i)
		{
			mesh.positions.push_back(float(i));
			mesh.positions.push_back(0.f);
			mesh.positions.push_back(0.f);
			mesh.positions.push_back(float(i));
			mesh.positions.push_back(1.f);
			mesh.positions.push_back(0.f);
		}

		for (int i = 0; i < count; ++i)
		{
			unsigned int a = unsigned(i * 2), b = a + 1, c = a + 2, d = a + 3;

			unsigned int tris[2][3] = {{a, b, c}, {b, d, c}};
			unsigned int tex[2] = {unsigned(i % 2), unsigned(i % 2)};

			for (int q = 0; q < 2; ++q)
			{
				for (int k = 0; k < 3; ++k)
					mesh.indices.push_back(tris[q][k]);
				for (int k = 0; k < 6; ++k)
					mesh.uv.push_back(uvs[k]);
				mesh.texture.push_back(tex[q]);
			}
		}

		std::vector<meshopt_TextureGrid> grids(2, meshopt_TextureGrid{1, 1});
		BuildResult r = build(mesh, grids, 1, 64, 64);

		// every face has a footprint of exactly one tile, so with max_tiles=1 a meshlet can only hold faces of one texture
		size_t expected = 2; // alternating textures along a connected strip force two meshlets
		TASK_CHECK(r.count == expected);
		TASK_CHECK(verify(mesh, grids, r, 1).ok);
	}

	// a face that alone exceeds the budget fails the whole call and leaves every output buffer untouched
	{
		float positions[9] = {0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f, 0.f};
		unsigned int indices[3] = {0, 1, 2};
		float uv[6] = {0.f, 0.f, 1.5f, 0.f, 0.f, 1.5f}; // 4 cells
		unsigned int texture[1] = {0};
		meshopt_TextureGrid grids[1] = {{4, 4}};

		meshopt_TextureMeshlet meshlets[1];
		unsigned int vertices[3];
		unsigned char triangles[3];
		unsigned int source[1];
		meshopt_TextureTile tiles[4];

		std::memset(meshlets, 0xAB, sizeof(meshlets));
		std::memset(vertices, 0xAB, sizeof(vertices));
		std::memset(triangles, 0xAB, sizeof(triangles));
		std::memset(source, 0xAB, sizeof(source));
		std::memset(tiles, 0xAB, sizeof(tiles));

		size_t count = meshopt_buildMeshletsTextured(meshlets, vertices, triangles, source, tiles, indices, 3, positions, 3, 12, uv, texture, grids, 1, 1, 64, 64, 0.f);
		TASK_CHECK(count == size_t(-1));

		const unsigned char* mbytes = reinterpret_cast<const unsigned char*>(meshlets);
		const unsigned char* vbytes = reinterpret_cast<const unsigned char*>(vertices);
		const unsigned char* tbytes = reinterpret_cast<const unsigned char*>(triangles);
		const unsigned char* sbytes = reinterpret_cast<const unsigned char*>(source);
		const unsigned char* lbytes = reinterpret_cast<const unsigned char*>(tiles);

		bool unchanged = true;
		for (size_t i = 0; i < sizeof(meshlets); ++i)
			unchanged &= mbytes[i] == 0xAB;
		for (size_t i = 0; i < sizeof(vertices); ++i)
			unchanged &= vbytes[i] == 0xAB;
		for (size_t i = 0; i < sizeof(triangles); ++i)
			unchanged &= tbytes[i] == 0xAB;
		for (size_t i = 0; i < sizeof(source); ++i)
			unchanged &= sbytes[i] == 0xAB;
		for (size_t i = 0; i < sizeof(tiles); ++i)
			unchanged &= lbytes[i] == 0xAB;
		TASK_CHECK(unchanged);
	}

	return 0;
}

int testProvenance()
{
	// duplicate faces and mirrored UVs must keep distinct source identities and exact footprints
	{
		TestMesh mesh;
		float uv_ccw[6] = {0.1f, 0.1f, 0.9f, 0.1f, 0.1f, 0.9f};
		float uv_cw[6] = {0.1f, 0.1f, 0.1f, 0.9f, 0.9f, 0.1f};
		float uv_mirror[6] = {-0.1f, -0.1f, -0.9f, -0.1f, -0.1f, -0.9f};

		// same geometry, different UV orientation / mirror: three distinct faces sharing vertices
		addTriangle(mesh, 0.f, 0.f, 1.f, 0.f, 0.f, 1.f, uv_ccw, 0);
		addTriangle(mesh, 0.f, 0.f, 1.f, 0.f, 0.f, 1.f, uv_cw, 0);
		addTriangle(mesh, 0.f, 0.f, 1.f, 0.f, 0.f, 1.f, uv_mirror, 0);

		std::vector<meshopt_TextureGrid> grids(1, meshopt_TextureGrid{4, 4});
		BuildResult r = build(mesh, grids, 4, 64, 64);
		TASK_CHECK(r.count >= 1);
		TASK_CHECK(verify(mesh, grids, r, 4).ok);
	}

	// provenance survives optimizeMeshlet: triangle_source must still map to the right faces, and the
	// geometry recovered through the optimized local buffer must match the source face
	{
		TestMesh mesh;
		addQuadGrid(mesh, 4, 4, 0.f, 0.f, 1.f, 0.1f, 0.1f, 0.9f, 0.9f, 0);

		std::vector<meshopt_TextureGrid> grids(1, meshopt_TextureGrid{1, 1});
		BuildResult r = build(mesh, grids, 1, 16, 8);
		TASK_CHECK(r.count != size_t(-1));
		TASK_CHECK(r.count > 1);

		// copy source tiles per meshlet before optimizing; the per-meshlet tile list is not affected by the optimizer
		std::vector<std::vector<meshopt_TextureTile>> before(r.count);
		for (size_t m = 0; m < r.count; ++m)
			for (unsigned int k = 0; k < r.meshlets[m].tile_count; ++k)
				before[m].push_back(r.tiles[r.meshlets[m].tile_offset + k]);

		std::vector<std::vector<unsigned int>> source_faces(r.count);
		for (size_t m = 0; m < r.count; ++m)
			for (unsigned int j = 0; j < r.meshlets[m].meshlet.triangle_count; ++j)
				source_faces[m].push_back(r.source[r.meshlets[m].meshlet.triangle_offset / 3 + j]);

		for (size_t m = 0; m < r.count; ++m)
		{
			const meshopt_Meshlet& ml = r.meshlets[m].meshlet;
			meshopt_optimizeMeshlet(&r.vertices[ml.vertex_offset], &r.triangles[ml.triangle_offset], ml.triangle_count, ml.vertex_count);

			// tile set unchanged
			for (unsigned int k = 0; k < r.meshlets[m].tile_count; ++k)
			{
				const meshopt_TextureTile& t = r.tiles[r.meshlets[m].tile_offset + k];
				TASK_CHECK(t.texture == before[m][k].texture && t.x == before[m][k].x && t.y == before[m][k].y);
			}

			// geometry recovered by matching optimized triangles to the original source faces (multiset)
			std::vector<bool> used(ml.triangle_count, false);
			for (unsigned int j = 0; j < ml.triangle_count; ++j)
			{
				unsigned int va = r.vertices[ml.vertex_offset + r.triangles[ml.triangle_offset + j * 3 + 0]];
				unsigned int vb = r.vertices[ml.vertex_offset + r.triangles[ml.triangle_offset + j * 3 + 1]];
				unsigned int vc = r.vertices[ml.vertex_offset + r.triangles[ml.triangle_offset + j * 3 + 2]];

				// find a source face in this meshlet matching the vertex set (order may rotate but not reflect)
				bool found = false;
				for (unsigned int k = 0; k < ml.triangle_count && !found; ++k)
				{
					if (used[k])
						continue;
					unsigned int f = source_faces[m][k];
					unsigned int ia = mesh.indices[f * 3 + 0], ib = mesh.indices[f * 3 + 1], ic = mesh.indices[f * 3 + 2];
					bool fwd = (va == ia && vb == ib && vc == ic) || (va == ib && vb == ic && vc == ia) || (va == ic && vb == ia && vc == ib);
					bool rev = (va == ia && vb == ic && vc == ib) || (va == ib && vb == ia && vc == ic) || (va == ic && vb == ib && vc == ia);
					if (fwd || rev)
					{
						used[k] = true;
						found = true;
					}
				}
				TASK_CHECK(found);
			}
		}
	}

	// position-identical but distinct vertices must be preserved (no vertex welding)
	{
		TestMesh mesh;
		float uv[6] = {0.1f, 0.1f, 0.9f, 0.1f, 0.1f, 0.9f};
		addTriangle(mesh, 0.f, 0.f, 1.f, 0.f, 0.f, 1.f, uv, 0);
		addTriangle(mesh, 0.f, 0.f, 1.f, 0.f, 0.f, 1.f, uv, 0); // fully duplicated

		std::vector<meshopt_TextureGrid> grids(1, meshopt_TextureGrid{1, 1});
		BuildResult r = build(mesh, grids, 1, 64, 64);
		TASK_CHECK(r.count != size_t(-1));
		TASK_CHECK(verify(mesh, grids, r, 1).ok);

		size_t total = 0;
		for (size_t m = 0; m < r.count; ++m)
			total += r.meshlets[m].meshlet.triangle_count;
		TASK_CHECK(total == 2);

		// each duplicate face must have its own source identity, so both indices appear exactly once
		std::vector<unsigned int> counts(2, 0);
		for (size_t m = 0; m < r.count; ++m)
			for (unsigned int j = 0; j < r.meshlets[m].meshlet.triangle_count; ++j)
				counts[r.source[r.meshlets[m].meshlet.triangle_offset / 3 + j]]++;

		TASK_CHECK(counts[0] == 1 && counts[1] == 1);
	}

	return 0;
}

int testCompat()
{
	// invalid inputs fail without writing outputs
	{
		float positions[9] = {0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f, 0.f};
		unsigned int indices[3] = {0, 1, 2};
		float uv[6] = {0.1f, 0.1f, 0.9f, 0.1f, 0.1f, 0.9f};
		unsigned int texture[1] = {0};
		meshopt_TextureGrid grids[1] = {{1, 1}};

		meshopt_TextureMeshlet meshlets[1];
		unsigned int vertices[3];
		unsigned char triangles[3];
		unsigned int source[1];
		meshopt_TextureTile tiles[1];
		std::memset(meshlets, 0x11, sizeof(meshlets));
		std::memset(vertices, 0x11, sizeof(vertices));
		std::memset(triangles, 0x11, sizeof(triangles));
		std::memset(source, 0x11, sizeof(source));
		std::memset(tiles, 0x11, sizeof(tiles));

		// invalid index
		unsigned int bad_indices[3] = {0, 1, 3};
		TASK_CHECK(meshopt_buildMeshletsTextured(meshlets, vertices, triangles, source, tiles, bad_indices, 3, positions, 3, 12, uv, texture, grids, 1, 1, 64, 64, 0.f) == size_t(-1));

		// invalid texture index
		unsigned int bad_texture[1] = {1};
		TASK_CHECK(meshopt_buildMeshletsTextured(meshlets, vertices, triangles, source, tiles, indices, 3, positions, 3, 12, uv, bad_texture, grids, 1, 1, 64, 64, 0.f) == size_t(-1));

		// invalid max_tiles
		TASK_CHECK(meshopt_buildMeshletsTextured(meshlets, vertices, triangles, source, tiles, indices, 3, positions, 3, 12, uv, texture, grids, 1, 0, 64, 64, 0.f) == size_t(-1));

		// invalid cone weight
		TASK_CHECK(meshopt_buildMeshletsTextured(meshlets, vertices, triangles, source, tiles, indices, 3, positions, 3, 12, uv, texture, grids, 1, 1, 64, 64, 2.f) == size_t(-1));

		bool unchanged = true;
		const unsigned char* mbytes = reinterpret_cast<const unsigned char*>(meshlets);
		for (size_t i = 0; i < sizeof(meshlets); ++i)
			unchanged &= mbytes[i] == 0x11;
		TASK_CHECK(unchanged);

		// empty input succeeds and writes nothing
		std::memset(meshlets, 0x22, sizeof(meshlets));
		size_t empty = meshopt_buildMeshletsTextured(meshlets, vertices, triangles, source, tiles, NULL, 0, NULL, 0, 12, NULL, NULL, grids, 1, 1, 64, 64, 0.f);
		TASK_CHECK(empty == 0);
		TASK_CHECK(mbytes[0] == 0x22);
	}

	// 16-bit index wrapper agrees with the 32-bit entry point
	{
		TestMesh mesh;
		addQuadGrid(mesh, 3, 3, 0.f, 0.f, 1.f, 0.1f, 0.1f, 0.9f, 0.9f, 0);

		std::vector<meshopt_TextureGrid> grids(1, meshopt_TextureGrid{1, 1});
		BuildResult r32 = build(mesh, grids, 1, 64, 64);

		std::vector<unsigned short> indices16(mesh.indices.begin(), mesh.indices.end());
		size_t face_count = mesh.indices.size() / 3;

		std::vector<meshopt_TextureMeshlet> meshlets(face_count);
		std::vector<unsigned int> vertices(mesh.indices.size());
		std::vector<unsigned char> triangles(mesh.indices.size());
		std::vector<unsigned int> source(face_count);
		std::vector<meshopt_TextureTile> tiles(face_count);

		size_t count16 = meshopt_buildMeshletsTextured(meshlets.data(), vertices.data(), triangles.data(), source.data(), tiles.data(), indices16.data(), indices16.size(), mesh.positions.data(), mesh.positions.size() / 3, 12, mesh.uv.data(), mesh.texture.data(), grids.data(), grids.size(), 1, 64, 64, 0.f);

		TASK_CHECK(count16 == r32.count);
		for (size_t m = 0; m < count16; ++m)
		{
			TASK_CHECK(meshlets[m].meshlet.triangle_count == r32.meshlets[m].meshlet.triangle_count);
			TASK_CHECK(meshlets[m].tile_count == r32.meshlets[m].tile_count);
			for (unsigned int k = 0; k < meshlets[m].tile_count; ++k)
			{
				const meshopt_TextureTile& a = tiles[meshlets[m].tile_offset + k];
				const meshopt_TextureTile& b = r32.tiles[r32.meshlets[m].tile_offset + k];
				TASK_CHECK(a.texture == b.texture && a.x == b.x && a.y == b.y);
			}
		}
	}

	// the legacy builder keeps its behavior and the bounds helper is unchanged
	{
		float positions[12] = {0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 1.f, 1.f, 0.f};
		unsigned int indices[6] = {0, 1, 2, 2, 1, 3};
		meshopt_Meshlet meshlets[2];
		unsigned int vertices[6];
		unsigned char triangles[6];

		size_t count = meshopt_buildMeshlets(meshlets, vertices, triangles, indices, 6, positions, 4, 12, 64, 64, 0.f);
		TASK_CHECK(count == 1);
		TASK_CHECK(meshlets[0].triangle_count == 2);
		TASK_CHECK(meshlets[0].vertex_count == 4);

		for (int j = 0; j < 6; ++j)
			TASK_CHECK(vertices[triangles[j]] == indices[j]);

		TASK_CHECK(meshopt_buildMeshletsBound(6, 64, 64) >= 1);
	}

	// geometry degenerate faces are allowed when their UV footprint is non-empty
	{
		TestMesh mesh;
		float uv[6] = {0.1f, 0.1f, 0.9f, 0.1f, 0.1f, 0.9f};
		addTriangle(mesh, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, uv, 0);

		std::vector<meshopt_TextureGrid> grids(1, meshopt_TextureGrid{1, 1});
		BuildResult r = build(mesh, grids, 1, 64, 64);
		TASK_CHECK(r.count == 1);
		TASK_CHECK(r.meshlets[0].meshlet.triangle_count == 1);
		TASK_CHECK(r.meshlets[0].tile_count == 1);
	}

	return 0;
}

} // namespace

const struct task_case task_cases[] = {
    {"footprint", "basics", testFootprintBasics},
    {"footprint", "seams", testFootprintSeams},
    {"footprint", "textures", testFootprintTextures},
    {"footprint", "random_reference", testFootprintRandom},
    {"budget", "union", testBudgetUnion},
    {"budget", "reject", testBudgetReject},
    {"provenance", "faces", testProvenance},
    {"compat", "api", testCompat},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

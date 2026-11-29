// Example for meshopt_buildMeshletsTextured.
// Generates a mesh with UV seams and pages shared across faces, builds textured meshlets with a tile budget,
// and writes the per-meshlet tile list and source-face provenance in the documented text protocol.
#include "meshoptimizer.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace
{

struct Vertex
{
	float px, py, pz;
};

struct ExampleMesh
{
	std::vector<Vertex> vertices;
	std::vector<unsigned int> indices;
	std::vector<float> face_uv; // 6 floats per face
	std::vector<unsigned int> face_texture;
};

// Adds a quad split into two triangles. Counter-clockwise winding is preserved in positions and indices.
static void addQuad(ExampleMesh& mesh, const Vertex& a, const Vertex& b, const Vertex& c, const Vertex& d, float u0, float v0, float u1, float v1, unsigned int texture)
{
	unsigned int base = unsigned(mesh.vertices.size());

	mesh.vertices.push_back(a);
	mesh.vertices.push_back(b);
	mesh.vertices.push_back(c);
	mesh.vertices.push_back(d);

	unsigned int tris[2][3] = {{base + 0, base + 1, base + 2}, {base + 1, base + 3, base + 2}};
	float uvs[2][6] = {{u0, v0, u1, v0, u0, v1}, {u1, v0, u1, v1, u0, v1}};

	for (int q = 0; q < 2; ++q)
	{
		for (int k = 0; k < 3; ++k)
			mesh.indices.push_back(tris[q][k]);
		for (int k = 0; k < 6; ++k)
			mesh.face_uv.push_back(uvs[q][k]);
		mesh.face_texture.push_back(texture);
	}
}

static ExampleMesh buildExampleMesh()
{
	ExampleMesh mesh;

	// A 4x4 patch of quads: 16 quads = 32 faces, laid out in a 2D grid.
	// UVs are split into four quadrants that belong to different texture pages, so faces that share geometry
	// (connected at the seams) use different pages; some quads share a page and some pages are shared across seams.
	const int cells = 4;
	const float step = 1.0f;

	for (int y = 0; y < cells; ++y)
	{
		for (int x = 0; x < cells; ++x)
		{
			Vertex a = {x * step, y * step, 0.f};
			Vertex b = {(x + 1) * step, y * step, 0.f};
			Vertex c = {x * step, (y + 1) * step, 0.f};
			Vertex d = {(x + 1) * step, (y + 1) * step, 0.f};

			// four UV regions within a 4x4 tile grid; each quad maps to a single tile, and neighboring quads
			// deliberately use the same page in some places and a different page in others (UV seams)
			int region = ((x >= 2) ? 1 : 0) + ((y >= 2) ? 2 : 0);
			unsigned int texture = unsigned(region & 1);
			int tile_x = (x * 2 + region) % 4;
			int tile_y = (y + region * 2) % 4;

			// inset UVs so each quad sits strictly inside one tile (positive area, no grid-line contact)
			float u0 = float(tile_x) + 0.2f, v0 = float(tile_y) + 0.2f;
			float u1 = float(tile_x) + 0.8f, v1 = float(tile_y) + 0.8f;

			addQuad(mesh, a, b, c, d, u0, v0, u1, v1, texture);
		}
	}

	return mesh;
}

} // namespace

int main(int argc, char** argv)
{
	if (argc != 2)
	{
		std::fprintf(stderr, "usage: %s <output path>\n", argv[0]);
		return 1;
	}

	ExampleMesh mesh = buildExampleMesh();

	size_t face_count = mesh.indices.size() / 3;
	size_t max_tiles = 2;
	size_t max_vertices = 64;
	size_t max_triangles = 64;

	// different pages live in independent 4x4 grids
	meshopt_TextureGrid grids[2] = {{4, 4}, {4, 4}};

	std::vector<meshopt_TextureMeshlet> meshlets(face_count);
	std::vector<unsigned int> meshlet_vertices(mesh.indices.size());
	std::vector<unsigned char> meshlet_triangles(mesh.indices.size());
	std::vector<unsigned int> triangle_source(face_count);
	std::vector<meshopt_TextureTile> tiles(face_count * max_tiles);

	size_t meshlet_count = meshopt_buildMeshletsTextured(meshlets.data(), meshlet_vertices.data(), meshlet_triangles.data(), triangle_source.data(), tiles.data(), mesh.indices.data(), mesh.indices.size(), &mesh.vertices[0].px, mesh.vertices.size(), sizeof(Vertex), mesh.face_uv.data(), mesh.face_texture.data(), grids, 2, max_tiles, max_vertices, max_triangles, 0.f);

	if (meshlet_count == size_t(-1) || meshlet_count < 2)
	{
		std::fprintf(stderr, "textured meshlet construction failed\n");
		return 2;
	}

	FILE* file = std::fopen(argv[1], "w");
	if (!file)
	{
		std::fprintf(stderr, "failed to open %s\n", argv[1]);
		return 3;
	}

	std::fprintf(file, "TEXTURE_MESHLETS %u\n", unsigned(meshlet_count));

	for (size_t m = 0; m < meshlet_count; ++m)
	{
		const meshopt_TextureMeshlet& tm = meshlets[m];

		std::fprintf(file, "M %u %u %u\n", tm.meshlet.vertex_count, tm.meshlet.triangle_count, tm.tile_count);

		for (unsigned int k = 0; k < tm.tile_count; ++k)
		{
			const meshopt_TextureTile& tile = tiles[tm.tile_offset + k];
			std::fprintf(file, "P %u %u %u\n", tile.texture, tile.x, tile.y);
		}

		for (unsigned int t = 0; t < tm.meshlet.triangle_count; ++t)
		{
			unsigned int source = triangle_source[tm.meshlet.triangle_offset / 3 + t];
			std::fprintf(file, "F %u\n", source);
		}
	}

	std::fprintf(file, "END\n");
	std::fclose(file);

	return 0;
}

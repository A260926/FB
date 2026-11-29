/* Windowless C++ example: carve a solid region into a sparse HGrid with
 * fill_box, apply a single-voxel edit, and turn the result directly into
 * a renderable HMesh::Manifold through the sparse volume_polygonize
 * overload. No windowing or graphics toolkit is used: only GEL headers
 * and the C++ standard library.
 *
 * Build (from the repository root):
 *   c++ -std=c++20 -I./src examples/hgrid_fill_polygonize.cpp \
 *       <path-to>/libgel.a -o hgrid_fill_polygonize
 */

#include <GEL/Geometry/HGrid.h>
#include <GEL/Geometry/RGrid.h>
#include <GEL/Geometry/XForm.h>
#include <GEL/HMesh/Manifold.h>
#include <GEL/HMesh/polygonize.h>

#include <cstdio>

int main()
{
    using namespace CGLA;
    using namespace Geometry;
    using namespace HMesh;

    const Vec3i dims(32, 32, 32);

    // Sparse volume: everything starts as the background value -1 and
    // every 8x8x8 brick is stored as a single coalesced value.
    HGrid<float> sparse(dims, -1.0f);

    // Carve a solid box in one call. Bricks fully covered by the box are
    // merged into one value without being expanded voxel by voxel.
    sparse.fill_box(Vec3i(6, 6, 6), Vec3i(26, 20, 26), 1.0f);

    // Region editing still supports ordinary single-voxel stores on top
    // of a filled box.
    sparse.store(Vec3i(16, 16, 16), -1.0f);

    // Polygonize the sparse grid directly: it is never copied into a
    // dense RGrid, and uniform brick interiors are never scanned.
    const XForm xform(dims);
    SparsePolygonizeStats stats;
    Manifold surface = volume_polygonize(xform, sparse, 0.0f,
                                         true,   // triangles
                                         true,   // high values are inside
                                         false,  // marching cubes connectivity
                                         &stats);

    std::printf("sparse surface: %zu vertices, %zu faces\n",
                surface.no_vertices(), surface.no_faces());
    std::printf("work: %zu voxels visited, %zu scalar samples read\n",
                stats.visited_voxels, stats.sample_reads);

    // The same scalar values in a dense grid produce the same oriented
    // surface through the original RGrid entry point.
    RGrid<float> dense(dims, -1.0f);
    for(int k = 0; k < dims[2]; ++k)
        for(int j = 0; j < dims[1]; ++j)
            for(int i = 0; i < dims[0]; ++i)
                dense.store(Vec3i(i, j, k), sparse[Vec3i(i, j, k)]);
    Manifold reference = volume_polygonize(xform, dense, 0.0f, true,
                                           true, false);

    std::printf("dense reference: %zu vertices, %zu faces\n",
                reference.no_vertices(), reference.no_faces());
    return surface.no_faces() > 0 &&
           surface.no_faces() == reference.no_faces() ? 0 : 1;
}

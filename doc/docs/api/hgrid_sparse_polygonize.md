# Sparse Voxel Editing and Polygonization (C++)

The C++ API described here lets a `Geometry::HGrid` stay compressed while
solid regions are carved into it, and turns the sparse volume directly into
a renderable `HMesh::Manifold` without ever expanding it into a dense
`Geometry::RGrid`.

Headers:

```cpp
#include <GEL/Geometry/HGrid.h>
#include <GEL/HMesh/polygonize.h>
```

## `HGrid::fill_box`

```cpp
template<class T, class CellT = DefaultCell<T, 8>>
class HGrid : public AncestorGrid<T, HGrid<T, CellT>> {
public:
    void fill_box(const CGLA::Vec3i& lo, const CGLA::Vec3i& hi, const T& value);
};
```

Fills the half-open voxel box `[lo, hi)` with `value`.

- `lo` and `hi` are `CGLA::Vec3i` with `lo[k] <= hi[k]` on every axis.
- The box is clipped to the grid domain `[0, get_dims())`; any part outside
  the grid is ignored. If the clipped intersection is empty, nothing
  changes.
- Voxels outside the box keep their previous values.
- `value` must be finite.
- A brick (cell) completely covered by the box is coalesced straight to one
  representative value; it is never expanded and written voxel by voxel.
- A partially covered brick is subdivided only if needed, and just the
  affected voxels are written. Afterwards the brick is coalesced again if
  all of its *valid* voxels hold the same value.
- Grid dimensions need not be multiples of the brick dimension. Padding
  positions of end bricks are outside the voxel domain and never influence
  merging.

`store`, `clear`, `get_cell`, `operator[]` and copy construction keep their
original behavior, including after box fills. The template remains usable
for ordinary numeric types, e.g. `HGrid<int>`.

## Sparse `volume_polygonize`

```cpp
namespace HMesh {
    struct SparsePolygonizeStats {
        std::size_t visited_voxels = 0;
        std::size_t sample_reads   = 0;
    };

    Manifold volume_polygonize(const Geometry::XForm& xform,
                               const Geometry::HGrid<float>& grid,
                               float tau = 0,
                               bool make_triangles = true,
                               bool high_is_inside = true,
                               bool dual_connectivity = false,
                               SparsePolygonizeStats* stats = nullptr);
}
```

The parameter order and defaults of `tau`, `make_triangles`,
`high_is_inside` and `dual_connectivity` match the original
`RGrid<float>` overload; the optional `stats` pointer is appended and may
be `nullptr`. Counters are reset to zero on every call.

- `visited_voxels` counts voxels that actually undergo per-voxel face
  testing. The interior of a uniform (coalesced) brick is never scanned.
- `sample_reads` counts scalar samples that are actually read. Reading the
  single representative value of a coalesced brick counts as one read; no
  theoretical per-voxel number is reported.
- Values jumping across brick boundaries are linearly interpolated exactly
  as in the dense path. Positions outside the domain are treated as outside
  the surface, and `NaN` samples produce the same missing-sample holes.
- Threshold polarity, both connectivity modes, triangle/quad output and
  non-unit `XForm` projection behave identically to the dense entry. Both
  entries share the face-generation post-processing (stitching, dual or
  marching-cubes connectivity, projection, triangulation), so identical
  scalar values yield the same oriented surface. Vertex numbering and
  traversal order may differ; positions and connectivity agree within
  `1e-6`.
- The grid is never copied into an `RGrid`.

### Worked example

```cpp
using namespace CGLA;
using namespace Geometry;
using namespace HMesh;

HGrid<float> grid(Vec3i(32), -1.0f);          // background, all bricks coalesced
grid.fill_box(Vec3i(6, 6, 6), Vec3i(26, 20, 26), 1.0f);
grid.store(Vec3i(16, 16, 16), -1.0f);         // single-voxel edit still works

XForm xform(Vec3i(32));
SparsePolygonizeStats stats;
Manifold surface = volume_polygonize(xform, grid, 0.0f,
                                     true, true, false, &stats);
```

A complete windowless program is in
[`examples/hgrid_fill_polygonize.cpp`](../../examples/hgrid_fill_polygonize.cpp).

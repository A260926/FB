# Mesh voxelizer
_Header only mesh voxelizer in ANSI C_

![](images/capture.png)

**About**

Converts meshes and performs triangle-cube intersection to output a voxelized mesh.

**How to use**

Include the header only file as following once:
```c
#define VOXELIZER_IMPLEMENTATION
#include "voxelizer.h"
```

To generate a voxelized mesh, create an instance of `vx_mesh_t` and initialize its
vertices and indices like this:

```c
vx_mesh_t* mesh;
vx_mesh_t* result;

mesh = vx_mesh_alloc(nvertices, nindices);

// Add vertices and indices from the original mesh you want to voxelize
// [...]

// Precision factor to reduce "holes" artifact
float precision = 0.01;

// Run voxelization
result = vx_voxelize(mesh, 0.025, 0.025, 0.025, precision);

vx_mesh_free(result);
vx_mesh_free(mesh);
```

## Distance texture over the 3D RGBA grid

`vx_voxelize_snap_3dgrid` returns an x-fastest RGBA8 volume
(`index = x + y*width + z*width*height`, packed ABGR8888 words). On top of it,
`vx_distance_field_from_rgba3d` builds a per-cell distance texture with a
separable (axis-by-axis) Euclidean distance transform, so it is O(width*height*depth)
instead of comparing every cell against every occupied voxel. A cell whose alpha
channel is non-zero is treated as an occupied surface center.

For every cell the returned `vx_distance_field_t` gives:

- `distance[i]` — true Euclidean distance from this cell center to the nearest
  occupied center, using the caller-supplied physical spacing per axis;
- `source[i]` — linear index of that nearest cell in the original RGBA texture
  (`VX_DISTANCE_NO_SOURCE` when no source is within the search range);
- `has_source[i]` — explicit flag, `1` only when the nearest center is at
  distance `<= max_distance`;
- `safe_step[i]` — conservative ray step defined at this cell center:
  `max(0, distance - half_diagonal)` with a source, or
  `max(0, max_distance - half_diagonal)` without one, where
  `half_diagonal = 0.5*sqrt(sx^2 + sy^2 + sz^2)` is the occupied cell's half
  diagonal.

Exactly equal distances resolve to the smallest source linear index. A nearest
center beyond `max_distance` (and an all-empty volume) yields `distance = max_distance`,
`has_source = 0` and `source = VX_DISTANCE_NO_SOURCE`.

```c
#define VOXELIZER_IMPLEMENTATION
#include "voxelizer.h"

unsigned int* rgba = vx_voxelize_snap_3dgrid(mesh, 64, 64, 64);

vx_distance_field_t* df = vx_distance_field_from_rgba3d(
    rgba, 64, 64, 64,
    0.025f, 0.025f, 0.025f,  // strictly positive physical cell spacing per axis
    1.0f);                   // finite maximum search distance

for (size_t i = 0; i < 64*64*64; ++i) {
    float d = df->distance[i];       // sample the distance texture here
    float step = df->safe_step[i];   // safe empty-space march from this cell center
    unsigned int src = df->source[i];// index back into rgba for the surface color
    int has = df->has_source[i];
}

vx_distance_field_free(df);
free(rgba);
```

The mesh (`vx_voxelize`) and point cloud (`vx_voxelize_pc`) interfaces are unchanged.

## Examples and checks

- `task_support/baseline.c` / `task_support/baseline.sh` — original mesh and
  point cloud smoke test.
- `task_support/distance_example.c` / `task_support/distance_example.sh` —
  distance texture example with non-uniform x/y/z spacing, two exactly
  equidistant seeds of different colors (smallest index wins, including a
  cross-axis tie), a cell outside the search band, an empty RGBA field, an
  end-to-end run through `vx_voxelize_snap_3dgrid`, and deterministic randomized
  checks against an independent brute-force cell-by-cell oracle:

```sh
bash task_support/distance_example.sh
# or:
cc -std=c99 -O2 -Wall -Wextra -I. task_support/distance_example.c -lm -o distance_example
./distance_example
```

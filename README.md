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

**Distance texture**

For an empty-space accelerated sampler, build a distance texture from the
RGBA8 3D grid output. It stores, per cell, the Euclidean distance to the
nearest occupied cell center, that center's linear index, and a conservative
safe step:

```c
unsigned int width = 64, height = 64, depth = 64;

unsigned int* grid = vx_voxelize_snap_3dgrid(mesh, width, height, depth);

vx_distance_texture_t* distances = vx_distance_texture_from_3dgrid(
    grid, width, height, depth,
    0.1f, 0.1f, 0.1f,   // physical cell size per axis, all strictly positive
    10.0f);             // finite maximum search distance

// distances->distances[i]  : Euclidean distance to the nearest occupied center
// distances->nearest[i]    : linear index of that center, or VX_DISTANCE_NO_SOURCE
// distances->safe_steps[i] : max(0, distance - half diagonal of a cell)

vx_distance_texture_free(distances);
free(grid);
```

The grid is indexed with x fastest (`x + y * width + z * width * height`) and a
cell counts as occupied when its alpha channel is non-zero. Exact ties resolve
to the smallest linear index; cells with no source within `max_distance` report
`max_distance` and `VX_DISTANCE_NO_SOURCE`. The transform is separable per axis,
so it runs in O(width * height * depth) rather than scanning every occupied cell.

`task_support/distance_example.c` demonstrates the API on a non-uniform grid and
prints nearest index, distance and safe step for several probes.


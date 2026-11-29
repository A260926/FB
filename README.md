# TriMesh2 (v2.16)
[![C/C++ CI](https://github.com/Forceflow/trimesh2/actions/workflows/c-cpp.yml/badge.svg)](https://github.com/Forceflow/trimesh2/actions/workflows/c-cpp.yml) [![License: GPL v3](https://img.shields.io/badge/License-GPL%20v3-blue.svg)](https://www.gnu.org/licenses/gpl-3.0)

A C++ library and set of utilities for input, output, and basic manipulation of 3D triangle meshes.

![trimesh2 logo](https://raw.githubusercontent.com/Forceflow/trimesh2/main/html/trimesh_logo.jpg)

This is a fork of the [TriMesh2 library](http://gfx.cs.princeton.edu/proj/trimesh2/) (originally by [Szymon Rusinkiewicz](https://www.cs.princeton.edu/~smr/)), which I use a lot in my [other](https://github.com/Forceflow/ooc_svo_builder) [graphics](https://github.com/Forceflow/cuda_voxelizer) [projects](https://github.com/Forceflow/gpu_suggestive_contours). I like TriMesh2 because of the low setup costs required to do model loading, as well as the robust and powerful implementation of various model manipulation techniques.

The original TriMesh2 project is quite Linux/GCC-oriented, and only has limited Win32 support (through MinGW compilation targets). The primary aim of this fork is to add a stable Visual Studio solution, for both x86 and x64 targets, whilst staying as close as possible to the original codebase (and subsequent updates).
 
## Getting started
 * Download a [prebuilt release](https://github.com/Forceflow/trimesh2/releases) of trimesh2 or build the library yourself (see further below)
   * The static library will be called `trimesh.lib`, the debug version is `trimeshd.lib`.
 * Include the header `include/TriMesh.h`, and make sure the static library is in your build path. All Trimesh2 functions will be in the `TriMesh` namespace.
 * Typical ways to get started:
   * Loading a model : `TriMesh* themesh = TriMesh::read(filename);`.
   * This mesh class contains a data member `vertices` which will be filled with all the vertices of your model, and a data member `faces`, which will tell you which vertices make up a face.
   * If your model contains vertex normals, they will be in `normals`. You can (re)compute them by calling `need_normals` on the mesh. There's also `need_bbox` for a bounding box, `need_dcurv` for curvature, etc.
   * For inspiration on how to use the library and its various features, check out `include/TriMesh.h` and the utilities in the `utilsrc` folder.
## Building
### Dependencies
 * The library itself has no dependencies other than the standard C++ STL
 * The (optional) ``mesh_view`` utility has dependencies on OpenGL and Freeglut, because it needs to display a window with a textured model

### Build steps
  * For **Windows**, build solutions for VS2022 and VS2019 are provided in the `mscv`folder, verified working with the [free Community Editions](https://visualstudio.microsoft.com/vs/community/) of Visual Studio. The solutions contain both Debug and Release profiles for 32-bit and 64-bit builds.
    * The built libraries will be placed in a folder named `lib.(architecture).(visual studio version)` in the trimesh2 root folder. For example, for a 64-bit Visual Studio 2017 build, it will be `lib.win64.vs141`. The utilities will be placed in `util.(architecture).(visual studio version)`. This naming scheme is in place to avoid clashing trimesh2 versions.
   * For **Linux**, a makefile is provided. You might need additional packages before you can build the utilities on your system. On Ubuntu these are: `mesa-common-dev libglu1-mesa-dev libxi-dev`.
   * For **OSX**, I'm being told it builds using the makefile, but I have no way to check. If you encounter problems, please, file an issue report :)

## Info
For the original TriMesh2 project, see [the Trimesh2 homepage](http://gfx.cs.princeton.edu/proj/trimesh2/).
 
Features: 

 * Support for reading/writing PLY, OFF, OBJ files. Read-only: 3DS, SM, RAY.
 * Vec: a templated C++ class for constant-length vectors, with support for the usual arithmetic operations and XForm: a class for rigid-body transformations.
 * An OpenGL trackball/arcball implementation, with automatic selection of rotation center.
 * Algorithms for subdivision, smoothing, curvature estimation, triangle stripping, and various other simple mesh manipulations.

The following utility programs are included:

 * **mesh_view**: A simple 3D mesh viewer
 * **mesh_make**: Create arbitrarily-tessellated meshes of various simple shapes
 * **mesh_filter**: Applies a variety of simple transformations to a mesh, such as converting formats, flipping faces, subdivision, smoothing, rigid-body transformations, etc.
 * **mesh_cc**: List and/or extract connected components from a mesh
 * **mesh_cat**: Combine several meshes into a single file
 * **mesh_align**: Align 2 meshes using ICP
 * **mesh_shade**: A few procedural shaders for adding per-vertex color
 * **mesh_check**: Check for some kinds of topological oddities (e.g., more than 2 faces at an edge) in a mesh file.
 * **mesh_crunch**: Quick-n-dirty mesh decimation using the Rossignac-Borrel method of vertex collapse
 * **mesh_info**: Print out some information about a mesh
 * **xf**: Create or compose transformations in .xf files

## Fork Details

This fork stays as close as possible to the original [trimesh2](http://gfx.cs.princeton.edu/proj/trimesh2/) code, only changing the actual source files when a solution for compilation errors cannot be reached through VS pre-build steps or preprocessor magic.

Notable changes compared to vanilla trimesh2
 * MSVC project for Visual Studio Community Edition 2022, 2019 and 2017
 * Fixes for FreeGlut / Gluit compilation
 * Fixes for wingetopt replacement in MSVC
 * Added 64-bit MSVC compilation support

## See Also

Other software for importing and manipulating 3D models:
 * [Tiny OBJ Loader](https://github.com/syoyo/tinyobjloader) (by @syoyo)
 * [Tiny PLY](https://github.com/ddiakopoulos/tinyply) (by @ddiakopoulos)
 * [Open Asset Import Library](http://www.assimp.org/) (ASSIMP)

## Texture label planning

`TextureLabelPlan` (`include/TextureLabelPlan.h`, implemented in
`libsrc/texture_label_graph.cc` and `libsrc/texture_label_solve.cc`) turns a
UV-charted mesh into a discrete labeling problem for texture synthesis.

### Chart texels

For every face, the plan looks at the texels whose square has a *positive
area* overlap with the face's UV triangle. A texel merely touched along an
edge or at a corner does not count, and a texel containing only a triangle
vertex or edge midpoint does not count either. Nodes are identified by
`(chart, x, y)`: the same texel coordinate in two different charts yields two
distinct nodes, so charts never share labels or colors by accident. Node
order is chart, then row `y`, then column `x`. Inside one chart, orthogonally
adjacent nodes are connected with weight `spatial_weight`; diagonal
neighbors that only touch at a corner are not connected.

### Seam weights use world length

Consider a real geometric edge shared by two faces in *different* charts. The
plan orients it from the smaller vertex index to the larger one and walks
`t` from 0 to 1. On each side it collects the `t` values where the UV image
of that edge crosses a vertical or horizontal texel line, merges values that
coincide within `1e-12`, sorts the union, and emits one undirected edge per
segment. The segment's midpoint picks the node on each side. The weight is

    seam_weight * (world-space length of the geometric edge) * (segment's t length)

so a seam contributes in proportion to the real surface distance it covers,
not to the (possibly different) UV density on either side. Values that land
exactly on a texel line are resolved by stepping an infinitesimal amount from
the segment midpoint towards that face's UV corner opposite the shared edge;
this keeps mirrored charts and charts of differing sampling density
consistent. Contributions between the same pair of nodes are summed, and
edges are sorted by `(a, b)` with `a < b`.

All faces are unpacked on a private copy of the `TriMesh` (via
`need_faces`/`need_across_edge`), so the input mesh and its lazily computed
caches are never modified. Faces, `tstrips`, and grid inputs are supported.

### Solving

`solve` runs deterministic alpha-expansion over the fixed palette. For each
label `alpha`, the binary subproblem "keep the current label or switch to
`alpha`" is solved globally with a max-flow/min-cut on the exact
Kolmogorov–Zabih construction. Each candidate is rescored from the original
energy before acceptance, and a step is kept only if it improves the energy by
more than `1e-10 * max(1, E_old)`. A full sweep with no accepted move sets
`converged`. After the sweep budget is exhausted, `max_expansion_decrease`
reports the largest still-available expansion improvement (computed from the
final labeling, independently of the accepted trace); for a converged result
it is at most the same tolerance.

The energy is

    E = sum_p unary[p, label[p]] + sum_{edges (p,q)} weight[p,q] * d(label[p], label[q])

with `d(a,b) = sum_RGB |palette[a] - palette[b]| + 0.01 * (a != b)`.

**Local optimality is not global optimality.** Alpha-expansion is a
strong-move local search: it guarantees that no single-label expansion can
improve the result, but a multi-label change can still lower the true energy.
The trap used in the tests is a four-node patch initialized to a uniform
label; switching any single node to the preferred color raises the energy,
while switching the entire patch at once lowers it. Pointwise greedy descent
stalls, alpha-expansion succeeds, and yet some other configuration may still
be globally better. Do not treat `converged` as a certificate of a global
optimum.

### API sketch

```cpp
std::vector<std::array<std::array<double,2>,3>> uv; // per corner
std::vector<unsigned> chart_ids;                    // per face
triMesh::TextureLabelPlan plan(mesh, uv, chart_ids, width, height,
                               palette, spatial_weight, seam_weight);

triMesh::TextureLabelResult r =
    plan.solve(unary, initial_labels, 64);
```

`nodes()` and `edges()` return const references. Invalid arguments (bad
sizes, bad property lengths, malformed or non-manifold meshes, discontinuous
same-chart UVs, overlapping same-chart UV triangles, bad labels or budgets)
throw `std::invalid_argument`; more than 4096 effective nodes throws
`std::length_error`.

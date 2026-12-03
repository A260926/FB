Tarp (v0.1.6)
======

Overview
--------

*Tarp* is an *almost* single header C library to raster vector graphics. It provides a lightweight and portable API purely focussed on decently fast rendering without any gimmicks.

<p align="center"><img src="https://user-images.githubusercontent.com/10217168/40217212-6e979956-5a20-11e8-9012-0c30483df8a7.gif" alt="tarp demo" width="322px"/></p>

What can Tarp do?
--------
- Rasterize fills and strokes.
- Stroke joins (round, bevel, miter) and caps (round, square, butt).
- Dashed strokes.
- Gradients (linear and radial) as fill and strokes.
- Transformations for path, fills and strokes.
- EvenOdd and NonZero fill rules.
- Nested path clipping.
- Non-scaling stroke.
- Caching API to allow manual caching of a path with different styles, transforms, etc. 

What does Tarp not want to provide?
--------
- A matrix stack.
- Any form of document representation.
- Any form of document loading. (SVG etc.)
- Bezier math that goes beyond rendering.
- Raster image rendering
- Text rendering. (Dealing with fonts is a huge task by itself, you can easily build a font rasterizer on top of Tarp using *stb_truetype* or *freetype*, though)

Basic usage
--------

Install *Tarp* or add the Tarp folder to your source directory. Include it into your project with `#include <Tarp/Tarp.h>`. Specify the implementation you want to compile in **one** c/c++ file to create the implementation, i.e.:

```
/* include OpenGL here! */

/* tell Tarp to compile the opengl implementations */
#define TARP_IMPLEMENTATION_OPENGL
#include <Tarp/Tarp.h>
```

Here is a basic *Tarp* example:

```
tpContext ctx;
tpPath path;
tpStyle style;
tpMat4 proj;

/* initialize the tarp context */
ctx = tpContextCreate();
if (!tpContextIsValidHandle(ctx))
{
    printf("Could not init Tarp context: %s\n", tpErrorMessage());
    return EXIT_FAILURE;
}

/* set an orthographic projection based on the window size */
proj = tpMat4MakeOrtho(0, wwidth, wheight, 0, -1, 1);
tpSetProjection(ctx, &proj);

/* create a path and add one circle contour */
path = tpPathCreate();
tpPathAddCircle(path, 400, 300, 100);

/* add another custom contour to the path */
tpPathMoveTo(path, 400, 320);
tpPathLineTo(path, 420, 280);
tpPathQuadraticCurveTo(path, 400, 260, 380, 280);
tpPathClose(path); /* close the contour */

/* create a style that we can draw the path with */
style = tpStyleMake();
style.fill = tpPaintMakeColor(1.0f, 1.0f, 0.0f, 1.0f);
style.stroke = tpPaintMakeColor(1.0f, 0.6f, 0.1f, 1.0f);
style.strokeWidth = 10.0;
style.strokeJoin = kTpStrokeJoinRound;

/* ... */

/* call this at the beginning of your frame */
tpPrepareDrawing(ctx);

/* draw the path with our style */
tpDrawPath(ctx, path, &style);

/* call this when you are done with Tarp for the frame */
tpFinishDrawing(ctx);

/* ... */

/* clean up tarp */
tpPathDestroy(path);
tpContextDestroy(ctx);
```
Check out *HelloWorld.c* in the examples folder for the full source of this example using *OpenGL* and *GLFW*.

Building the examples using CMake
--------
```
cd Tarp
mkdir build
cd build
cmake ..
make
```

Building the examples using Meson & Ninja
--------
```
cd Tarp
meson build
cd build
ninja
```

Installing Tarp
--------
If you use Tarp a lot and you'd prefer to have it installed, you can do it in one of the following ways:
`make install` if you are using *CMake* and `ninja install` if you are using *Meson*.

TODO
--------
- Possibly an OpenGL ES based backend?
- Try out NV_path_rendering on linux as a backend?
- Vulkan backend?
- Metal backend on osx/ios?

How does Tarp rasterize
--------
The only available backend right now is one written in *OpenGL*. It is based on the *stencil and cover* method.

Resolution independent implicit curve triangles
-----------------------------------------------

In addition to the original OpenGL / flattening route (whose behavior is unchanged), Tarp can emit an **independent signed triangle mesh** whose curved triangles carry implicit curve attributes. It is enabled when the implementation unit `task_support/tarp.c` is compiled with `TARP_ENABLE_IMPLICIT`; the public entry points are declared in `Tarp/Tarp.h` and the numeric classification, implicitization and mesh construction live in `Tarp/TarpImplicit.h`. The new code is pure C99 + the standard library: it never calls GL, never creates a `tpContext` and never touches `gl3wInit`.

```c
typedef struct { double x, y, k, l, m; } tpImplicitVertex;
typedef struct {
    tpImplicitVertex v[3];
    int kind;   /* 0 = solid, 2 = quadratic (k*k-l), 3 = cubic (k*k*k-l*m) */
    int side;    /* -1 or +1 */
    int weight;  /* -1 or +1 */
} tpImplicitTriangle;
typedef struct { tpImplicitTriangle * triangles; size_t count; } tpImplicitMesh;

tpBool tpPathBuildImplicitMesh(tpPath path, tpImplicitMesh * out); /* tpFalse = success */
void   tpImplicitMeshClear(tpImplicitMesh * mesh);
int    tpImplicitMeshWinding(const tpImplicitMesh * mesh, double x, double y);
```

**What the片数据 (piece data) is for.** Every triangle stores object-space positions plus three scalar fields `k,l,m` whose values are affine-interpolated over the triangle from the vertex attributes (barycentric interpolation). For a query point inside a triangle the raster/CPU stage interpolates `k,l,m` and evaluates the contract test

- `kind == 0`: always passes;
- `kind == 2`: passes when `side * (k*k - l) <= 0`;
- `kind == 3`: passes when `side * (k*k*k - l*m) <= 0`.

A passing triangle contributes `weight * sign(cross(v1-v0, v2-v0))`. The whole mesh is summed first to the **signed winding number** of the original path; the consumer then applies its fill rule (`winding != 0` for non-zero, `abs(winding) % 2 == 1` for even-odd) to that integer. Fill rules are never applied per triangle. `tpImplicitMeshWinding` is the reference CPU consumer and only reads the mesh.

The geometry source is the raw path storage — anchors and in/out handles, paired as `(previous.position, previous.handleOut, current.handleIn, current.position)` (including the closed last segment) — **not** the `_tpGLFlattenContour` output. The KLM fields are genuine implicit curves recovered from the exact Bernstein control data; the control parameter `t` is never interpolated as a texture coordinate. General cubic S shapes, loops (self intersections), cusps and degree-reduced quadratic/line cases are handled by splitting at the exact algebraic branch parameters (inflection roots of `cross(C',C'')`, cusp roots of `C'=0`, and the loop node pair from the cubic power coefficients), with bounded deterministic midpoint fallback for numerically awkward pieces. The number of pieces therefore depends on algebra, not on pixel size, window size or a flatness tolerance: scaling the output does not require re-flattening the path.

The mesh is built as a signed oriented 2-chain: a chord fan over the refined anchor/split polygon plus, per curved arc, one gated curved triangle and one solid filler triangle. By additivity of oriented winding the accumulated per-triangle indicators equal the winding of the original contour chain, so holes, self-intersections and reversed contours are all interpreted by the same rule (opposite contour orientation simply contributes the opposite sign). The mesh owns its `triangles` storage: after a successful build the caller may clear, edit or destroy the source path and the old mesh stays readable; building again into the same `tpImplicitMesh` releases and replaces the old storage. On failure `out` and its previous contents are left untouched and `tpErrorMessage()` describes the problem.

Because `k,l,m,kind,side,weight` are independent of the vertex positions, an arbitrary reversible affine transform may be applied to all triangle vertices (non-uniform scale, shear, translation, reflection). Barycentric containment and the attribute fields are invariant under that transform; `sign(cross(...))` flips automatically for a reflection, so the query returns the transformed winding with the correct orientation sign. This is what makes a single mesh valid at any zoom level.

**Numerical scope and limits.** All attribute and query arithmetic is `double`; `tpFloat` (float) input values are interpreted as their exact stored float values. Coordinates must be finite and satisfy `|x|,|y| <= 4096`; empty paths and single-anchor contours produce an empty successful mesh; a non-closed contour with two or more anchors is an error. Comparisons are accurate for query points at least `1e-7 * max(1, bounding-box diagonal)` away from the true curves and triangle shared edges; the implicit zero-set residual normalized by the term magnitudes is around `1e-15` for the constructed fields (the contract ceiling is `1e-8`). No wide epsilon band is used to erase branches, and no fixed subdivision cap accepts wrong geometry: genuinely severe numerical pathology is reported as a build failure instead. The output is resolution-independent geometric pieces plus a point/ winding query; it is not an anti-aliased pixel-area rasterizer (the example uses pixel-center tests only).

**Testing and example.** `task_tests/implicit.c` registers the `algebra`, `winding` and `reuse` TASK_CHECK groups (independent Bernstein zero-set/side checks, an independent horizontal-ray cubic-root winding oracle against holes/self-intersections/shared edges, source lifetime/failure/rebuild and affine-transform/zoom reuse). `examples/implicit.c` writes a non-empty binary P6 PPM of a holed frame plus an S curve and a loop using only the mesh consumer. Run everything with:

```
bash task_support/run.sh target
```

The original OpenGL draw path and the existing `tpPathFlattenedContour` / baseline flattening behavior are untouched and are still exercised by `task_support/baseline.sh`.

Supported Platforms
-------------

Any platform that supports OpenGL 3.0+. Tested on *OSX*, *Linux* and *Windows* so far.


Credits & Inspiration
-------------
- [ShivaVG](https://github.com/ileben/ShivaVG) for some implementation ideas/specifics.
- [PaperJS](https://github.com/paperjs) as a lot of the tarp code is pulled out of my [C++ port](https://github.com/mokafolio/Paper) of it.
- [STB](https://github.com/nothings/stb) for the single header library style.


License
-------------

MIT License:

Copyright (c) 2018 Matthias Dörfelt

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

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

Implicit curve triangle meshes (resolution independent fills)
--------
Next to the flattening route, Tarp can convert a `tpPath` fill into a
**signed triangle mesh with implicit curve attributes** (see
`tpPathBuildImplicitMesh`, `tpImplicitMeshClear` and
`tpImplicitMeshWinding` in `Tarp.h`, implemented in
`Tarp/TarpImplicit.h`). This is a pure CPU feature: no `tpContext`, GL
function or window is required.

**What the patch data is for.** Every triangle carries, next to its
object space vertex positions `x`/`y`, three implicit attributes
`k`/`l`/`m`. The attributes form an *affine* field over the triangle
(they interpolate linearly with position; they are **not** curve
parameter "t" texture coordinates) and describe the true implicit curve
of the source segment:

- `kind == 0` (solid): no curve, the triangle always passes,
- `kind == 2` (quadratic): implicit `F(p) = k(p)^2 - l(p)`,
- `kind == 3` (cubic): implicit `F(p) = k(p)^3 - l(p) * m(p)`.

A query point inside a triangle passes the curve test if
`side * F(p) <= 0` and then contributes `weight * sign(cross(v1-v0,
v2-v0))` to the winding sum. The chord polygon of every contour is
covered by solid fan triangles while every curve piece contributes the
signed region between its arc and its chord through curved triangles;
the two telescope into the exact signed winding of the original path.
`tpImplicitMeshWinding` returns that sum for a point (shared triangle
edges use a consistent top-left half-open rule); the caller applies the
fill rule to the sum (`winding != 0` for nonzero, `abs(winding) % 2 ==
1` for evenodd). Holes, self-intersecting and reversed contours are all
interpreted by this single signed-winding rule.

**How it differs from the flattening route.** The classic route
(`_tpGLFlattenContour`, see `task_support/baseline.c`) refines every
curve into a polyline whose vertex count grows with the display size and
has to be redone whenever the zoom or window size changes. The implicit
mesh instead:

- is built **once** from the path anchors and in/out handles; its
  triangle count depends only on the algebraic structure of the curves
  (serpentine, loop, cusp, quadratic, line are classified and split at
  their exact algebraic branch parameters - inflections, the loop double
  point, cusps and extrema - never by pixel flatness), so it does **not**
  grow with the display size and needs no re-flattening on resize;
- keeps the curve boundary **algebraic**: at any zoom the boundary is
  still the original implicit curve, not a polyline approximation, so
  magnified fills stay exact where a fixed-tolerance polyline would
  deviate;
- is **independently owned**: clearing, editing or destroying the source
  path does not affect an already built mesh, and applying any
  invertible affine transform (scale, shear, reflection - reflection
  flips the winding sign) to the stored vertex positions yields the
  winding of the transformed fill without rebuilding.

**Numeric scope.** Input coordinates must be finite and within
`+/-4096`; computation happens in double precision in a per-segment
normalized frame. The implicit zero set of the `k`/`l`/`m` fields
matches the source curve with a term-normalized residual well below
`1e-8`, and the fields are never identically zero on curved patches.
Point queries should keep a distance of at least
`1e-7 * max(1, bounding box diagonal)` from the true curve and from
triangle edges; points exactly on the curve zero set are attributed by
the `<=` in the pass test. Zero-area triangles are never emitted and
zero-area curved regions are ignored. Open contours with two or more
anchors, invalid handles, `NULL` outputs and non-finite or oversized
coordinates are reported through `tpErrorMessage`; severely
ill-conditioned curves (beyond what double precision can classify) fail
explicitly instead of silently returning wrong geometry. The
construction does exact algebraic splitting and exact implicitization -
no numerical area integration and no pixel-size-driven refinement is
involved, and no anti-aliased pixel coverage is computed (the mesh
answers exact inside/outside point queries).

`examples/implicit.c` renders a holed contour, an S-shaped contour and
a single-segment loop into a PPM image using only this API, and
`task_tests/implicit.c` cross-checks the mesh against independently
evaluated curves (zero sets, ray-cast windings, affine transforms).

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

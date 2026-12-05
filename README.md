Blend2D
-------

2D Vector Graphics Powered by a JIT Compiler.

  * [Official Home Page (blend2d.com)](https://blend2d.com)
  * [Official Repository (blend2d/blend2d)](https://github.com/blend2d/blend2d)
  * [Public Chat Channel](https://app.element.io/#/room/#blend2d:matrix.org)
  * [Zlib License](./LICENSE.md)

See [blend2d.com](https://blend2d.com) page for more details.

Project Organization
--------------------

  * **`/`**                - Project root, contains this README.md, other markdown files, CMakeLists.txt, and scripts for developers
    * **src**              - Source code (always point include path in here)
      * **blend2d**        - Blend2D source code and headers, all core classes and public headers are here
        * **codec**        - Image codecs and codec utilities (BMP, JPEG, PNG, and QOI)
        * **compression**  - Implementation of compression and decompression algorithms (DEFLATE)
        * **opentype**     - TrueType and OpenType font support
        * **pipeline**     - 2D rendering pipeline definitions and implementations (reference and JIT)
        * **pixelops**     - Pixel operations helpers
        * **raster**       - 2D rendering context implementation
        * **simd**         - SIMD abstraction library Blend2D uses
        * **support**      - Support classes and utilities (arena allocator & containers, bit operations, string operations, ...)
        * **simd**         - SIMD abstraction library Blend2D uses
        * **tables**       - Lookup tables and SIMD constants
        * **threading**    - Multithreading abstraction (POSIX threads or Windows threads)
        * **unicode**      - Support for unicode and conversion between various unicode encodings
    * **testing**          - Testing, benchmarking, samples, and interactive demos (don't embed in your project)
    * **3rdparty**         - Place where to clone [asmjit](https://github.com/asmjit/asmjit) to enable JIT code generation or where to add dependencies for testing and benchmarking purposes

Roadmap
-------

  * See [Roadmap](https://asmjit.com/roadmap.html) page for more details

Documentation
-------------

  * [Documentation Index](https://blend2d.com/doc/index.html)

Contributing Guidelines
-----------------------

  * [CONTRIBUTING.md](./CONTRIBUTING.md)

Building
--------

Blend2D is almost self-containing library. The only dependency is AsmJit, which is only required by when JIT is enabled.

To fetch both Blend2D and AsmJit, type:

```bash
$ git clone https://github.com/blend2d/blend2d
$ git clone https://github.com/asmjit/asmjit blend2d/3rdparty/asmjit
```

Then you can simply configure and build blend2d with CMake:

```bash
$ cmake -S blend2d -B blend2d/build/Release -DCMAKE_BUILD_TYPE=Release -DBLEND2D_TEST=ON
$ cmake --build blend2d/build/Release --config Release
```

And run samples:

```
$ blend2d/build/Release/bl_sample_1
$ blend2d/build/Release/bl_sample_2
...
```

To build Blend2D with interactive demos and with benchmark targeting Qt and other libraries, use `BLEND2D_DEMOS=ON`

```bash
$ cmake -S blend2d -B blend2d/build/Release -DCMAKE_BUILD_TYPE=Release -DBLEND2D_TEST=ON -DBLEND2D_DEMOS=ON
$ cmake --build blend2d/build/Release --config Release
```

Please note that to build interactive demos and benchmarking backends, you need to have Qt installed, in addition to all rendering libraries you would like to benchmark.

For more information, visit [https://blend2d.com/doc/build-instructions.html](Build Instructions)

Bindings
--------

  * [Download Page](https://blend2d.com/download.html#Bindings) provides a list of Blend2D bindings

License
-------

  * [LICENSE.md](./LICENSE.md)

Affine and Fractional `fill_mask` Support
-----------------------------------------

This task tree completes the transformed branch of `BLContext::fill_mask` for
`BL_FORMAT_PRGB32` targets and `BL_FORMAT_A8` source masks, using the no-JIT fixed
pipeline (`BLEND2D_NO_JIT=ON`, static library, no AsmJit). All three fill-style
overloads are supported: the current fill style, an explicit `BLRgba32`, and an
explicit `BLGradient` / `BLPattern` (via the `Ext` entry points).

### Selection origin and pixel-center convention

`mask_area` is validated with the same rules as before (`BL_ERROR_INVALID_VALUE`
for an out-of-range / overflowing rectangle; an empty selection and a fully
clipped mask still return `BL_SUCCESS` and write no pixels). The coordinate
contract of the new sampler is:

  * The **top-left corner of the selected area** (`mask_area.x/y` inside the
    source image, or the whole mask when `mask_area` is `nullptr`) maps to the
    `origin` passed to `fill_mask` — the origin is **not** the whole mask image's
    `(0,0)` when a sub-selection is used.
  * Source pixel `(i, j)` inside the selection has its center at mask-local
    `(i + 0.5, j + 0.5)`.
  * For every destination device pixel center `(x + 0.5, y + 0.5)`, the context's
    **complete final transform** is inverted and the mask coordinate is
    recovered; coverage is then evaluated with bilinear interpolation.
  * Taps outside the selected rectangle contribute **zero**. The bilinear
    footprint may cross the selection boundary, but edge pixels are never clamped
    to the border and the last mask row/column is never repeated. Non-zero pixels
    immediately outside `mask_area` are never read.
  * Fractional translation, rotation, reflection, shear and non-uniform scaling
    are all handled for finite, invertible matrices.

The rectangular clip, global alpha and fill alpha keep applying as before, and
the mask coverage is multiplied exactly once. Composition reuses the existing
fixed-pipeline `SRC_OVER` and `SRC_COPY` kernels; partial-mask `SRC_COPY`
interpolates between the old destination and the source by coverage instead of
writing a translucent source that would erase the rest of the target.

### Brush and mask are independent coordinate systems

The mask is positioned by `origin` plus the context transform described above.
The brush is not: a gradient or pattern keeps its own matrix combined with the
context matrix exactly as for every other draw call. The `mask_area` offset and
the mask `origin` are never added to the brush transform, so moving or rotating
the mask does not shift gradient/pattern coordinates. The implementation routes
the sampled coverage through the existing raster command and `kMask` pipeline
chain (a new `kFillBoxMaskAffineA` command carries a per-call mapping snapshot
and a retained A8 image impl); it does not allocate a target-sized temporary
image and does not use `blitImage` to bypass the mask entry.

### Asynchronous data ownership and copy-on-write

In asynchronous (`thread_count > 0`) contexts the call is queued like any other
raster command. Each affine mask command retains the source `BLImageImpl` for the
lifetime of the batch and snapshots its transform/mapping and alpha. After the
calls have been queued the caller may:

  * release the source `BLImage` and temporary `BLGradient` / `BLPattern`
    objects;
  * mutate the caller-held shared mask through `BLImage::make_mutable` — the
    library's copy-on-write hands the caller a fresh buffer because the queued
    command holds a reference to the original impl, so the flushed pixels
    correspond to the source content at queue time;
  * replace the fill style and change the context transform / alpha.

Synchronous rendering and a `thread_count = 2` asynchronous render produce
byte-identical pixels; operations spanning multiple render bands keep queue
order because each band processes the commands in enqueue order over disjoint
row ranges. The previously reversed global-alpha mask-command type in the
asynchronous aligned-mask processor (which dropped partial global alpha) was
fixed to match the synchronous path; the old incorrect output is not preserved.

### Tests, build and example

The new assertions live in `task_tests/target.cpp` and register the
`sampling`, `styles`, `deferred` and `compatibility` groups through
`register_task_tests(Registry&)` (using `Case::check`, with no `main`). Run the
whole acceptance flow with:

```bash
bash task_support/target.sh
```

This builds the static no-JIT library with `task_support/build.sh target`,
compiles `task_support/main.cpp` + `task_tests/target.cpp`, runs all four groups,
and finally runs the legacy aligned-mask witness as `baseline --legacy`
(printing `BLEND2D_LEGACY_ALIGNED_MASK_OK`). The compatibility group includes the
required regression pixel: an A8 mask value `200`, `SRC_COPY` red and global alpha
`0.5` over a transparent background yields `0x64640000` on both sync and async
paths.

A standalone code-generated mask example is provided at
[`examples/affine_mask.cpp`](./examples/affine_mask.cpp); it generates a star A8
mask in code, applies an affine transform and an asymmetric gradient brush, and
writes a binary PPM (P6):

```bash
c++ -std=c++17 -O2 -DBL_STATIC -I. \
    examples/affine_mask.cpp <build-dir>/lib/libblend2d.a -lpthread \
    -o affine_mask
./affine_mask affine_mask.ppm
```

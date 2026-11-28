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

Transformed Mask Fills (`BLContext::fill_mask`)
-----------------------------------------------

`fill_mask()` paints a fill style through an A8 mask image. In addition to the original integer, pixel-aligned
fast path, the raster engine supports a general affine path that handles fractional (double) origins and any finite
invertible context transformation - translation, rotation/reflection, scaling (including non-uniform), and shear.

### Selection origin and coordinates

  * The optional `mask_area` selects a sub-rectangle of the source A8 image. When omitted the whole image is used.
  * The **top-left corner of the selection rectangle** is placed at the fill `origin` in user space - never the
    `(0, 0)` corner of the full mask image. Passing a `mask_area` therefore does not shift the placement; pixels
    outside the selection are simply not part of the rendered geometry.
  * Mask pixel centers are at `(i + 0.5, j + 0.5)`. For every destination pixel center, the engine maps the device
    coordinate back through the inverse of the context's final transformation and evaluates the mask with bilinear
    interpolation.

### Transparent filtering boundary

  * Only mask pixels inside the selection rectangle are read. Any bilinear tap that falls outside the selection
    contributes **zero** coverage. The footprint is not clamped to the edge and the last row/column is never
    repeated, so a scaled or rotated mask fades out across its selection boundary instead of smearing border pixels.
  * Non-zero pixels adjacent to the selection do not bleed in: they are outside the selected geometry and are never
    sampled.

### Two independent coordinate systems

  * The mask is positioned using the context's final transformation.
  * The fill style (a solid color, a `BLGradient`, or a `BLPattern`) keeps its own matrix, combined with the context
    transformation through the regular style-transform machinery. The mask origin and `mask_area` offset are never
    added to the style, so gradient/pattern coordinates are unaffected by where the mask is placed.
  * The rectangular clip, global alpha and fill alpha continue to apply. Coverage is multiplied by the combined
    alpha exactly once. With `BL_COMP_OP_SRC_COPY` a partially covered pixel interpolates between the old
    destination and the source (a translucent source cannot erase the rest of the destination); `SRC_OVER` keeps its
    standard source-over semantics.

### Asynchronous ownership (copy-on-write)

  * When a render call is queued on an asynchronous context, the mask image impl is retained for the lifetime of the
    render batch and released once the batch has been fully processed.
  * After queueing you may therefore release the caller-held `BLImage`, or call `make_mutable()`/modify a shared
    image. Copy-on-write detaches your copy, so the queued command keeps rendering the pixels that were present at
    call time; replacing the fill style or changing the transformation after the call likewise does not affect the
    already queued operation. No target-sized temporary image is created and the context is never force-flushed.

See `examples/affine_mask.cpp` for a self-contained program that generates an A8 mask and writes a rotated,
fractionally positioned rendering to a PPM image.


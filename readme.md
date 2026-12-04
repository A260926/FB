# Yocto/GL: Tiny C++ Libraries for Data-Oriented Physically-based Graphics

Yocto/GL is a collection of small C++17 libraries for building
physically-based graphics algorithms released under the MIT license.
Yocto/GL is written in a deliberately data-oriented style for ease of
development and use.
Yocto/GL is split into small libraries to make code navigation easier.
See each header file for documentation.

- `yocto/yocto_math.{h}`: fixed-size vectors, matrices, rigid frames,
  transforms
- `yocto/yocto_color.{h}`: color conversion, color adjustment,
  tone mapping functions, color grading, color maps, color spaces
- `yocto/yocto_geometry.{h}`: rays, bounding boxes,
  geometry functions, ray-primitive intersection, point-primitive overlap
- `yocto/yocto_noise.{h}`: Perlin noise
- `yocto/yocto_sampling.{h}`: random number generation, generation of points
  and directions, Monte Carlo utilities
- `yocto/yocto_shading.{h}`: evaluation and sampling of fresnel
  functions, bsdf lobes, transmittance lobes, phase functions
- `yocto/yocto_image.{h,cpp}`: simple image data type, image resizing,
  tonemapping, color correction, procedural images, procedural sun-sky
- `yocto/yocto_shape.{h,cpp}`: simple shape data structure, utilities 
  for manipulating triangle meshes, quads meshes and line sets, computation of 
  normals and tangents, linear and Catmull-Clark subdivision, 
  procedural shapes generation, ray intersection and closest point queries
- `yocto/yocto_scene.{h,cpp}`: scene representation and properties
  evaluation
- `yocto/yocto_bvh.{h,cpp}`: ray intersection and closest point queries
  of triangle meshes, quads meshes, line sets and instances scenes using a
  two-level bounding volume hierarchy
- `yocto/yocto_trace.{h,cpp}`: path tracing of surfaces and hairs supporting
  area and environment illumination, microfacet GGX and subsurface scattering,
  multiple importance sampling
- `yocto/yocto_sceneio.{h,cpp}`: image, shape and scene serialization
- `yocto/yocto_modelio.{h,cpp}`: low-level parsing and writing for 
  Ply, Obj, Stl formats
- `yocto/yocto_pbrtio.{h,cpp}`: low-level parsing and writing for 
  Pbrt format
- `yocto/yocto_cli.{h}`: printing utilities and command line parsing
- `yocto/yocto_parallel.h`: concurrency utilities (deprecated)

You can see Yocto/GL in action in the following applications written to
test the library:

- `apps/ytonemap.cpp`: image conversion and viewing
- `apps/ycolorgrade.cpp`: image color grading
- `apps/yconvert.cpp`: scene conversion
- `apps/yconverts.cpp`: shape conversion
- `apps/ytrace.cpp`: offline and interactive scene rendering
- `apps/ycutrace.cpp`: offline and interactive scene rendering with CUDA
- `apps/yview.cpp`: interactive scene viewing

Here are some test images rendered with the path tracer. More images are
included in the [project site](https://xelatihy.github.io/yocto-gl/).

![Example materials: matte, plastic, metal, glass, subsurface, normal mapping](images/features1.jpg)

![Example shapes: procedural shapes, Catmull-Clark subdivision, hairs, displacement mapping](images/features2.jpg)

![Image rendered with Yocto/GL path tracer. Model by Disney Animation Studios.](images/island.jpg)

## Design Considerations

Yocto/GL follows a "data-oriented programming model" that makes data explicit.
Data is stored in simple structs and accessed with free functions or directly.
All data is public, so we make no attempt at encapsulation.
We do this since this makes Yocto/GL easier to extend and quicker to learn,
with a more explicit data flow that is easier when writing parallel code.
Since Yocto/GL is mainly used for research and teaching,
explicit data is both more hackable and easier to understand.

Nearly all objects in Yocto/GL have value semantic. This means that everything
can be trivially copied and serialized and there is no need for memory management. 
While this has the drawback of potentially introducing spurious copies, it does
have the benefit of ensuring that no memory corruption can occur, which
turned out was a major issue for novice C++ users, even in a very small
library like this one.

In terms of code style we prefer a functional approach rather than an
object oriented one, favoring free functions to class methods. All functions
and data are defined in the `yocto` namespace so libraries can call each others
trivially.

The use of templates in Yocto was the reason for many refactoring, going
from no template to heavy template use. At this point, Yocto uses some templates
for readability. In the future, we will increase the use of templates in math
code, while keeping many APIs explicitly typed.

For error handling in IO we either return status object or an interface that
uses boolean flags and error strings. Internally exceptions are used when used
by external libraries, but otherwise no exception are used. At the moment,
exceptions are only used to report "programmer errors", namely when
preconditions or post conditions are violated in functions, just lime the
standard library does.

## License

The library is released under the MIT license. We include various external
dependencies in the distribution that each have thir own license, compatible
with the chosen one.

## Compilation

This library requires a C++17 compiler and is know to compiled on
OsX (Xcode >= 11), Windows (MSVC >= 2019) and Linux (gcc >= 9, clang >= 9).

You can build the example applications using CMake with
`mkdir build; cd build; cmake ..; cmake --build .`

Yocto/GL required dependencies are included in the distribution and do not
need to be installed separately.

Yocto/GL optionally supports building OpenGL demos. OpenGL support is enabled
by defining the cmake option `YOCTO_OPENGL`. 
OpenGL dependencies are included in this repo.

Yocto/GL optionally supports the use of Intel's Embree for ray casting.
See the main CMake file for how to link to it. Embree support is enabled by
defining the cmake option `YOCTO_EMBREE`. Embree needs to be installed separately.

Yocto/GL optionally supports the use of Intel's Open Image Denoise for denoising.
See the main CMake file for how to link to it. Open Image Denoise support
is enabled by defining the cmake option `YOCTO_DENOISE`.
OIDN needs to be installed separately.

## CPU SVGF low-sample preview path

This tree adds a self-maintained, CPU-only SVGF-style temporal denoiser for
low-sample diffuse preview renders in `libs/yocto/yocto_svgf.{h,cpp}`
(namespace `yocto`). It does **not** use OIDN or any external denoising
library; the existing naive renderer and the OIDN entry points are unchanged.

**Linear domain.** All statistics and filtering happen in linear RGB.
Each frame's independent naive path-tracing mean `radiance C` is converted to
an albedo-free signal `E = C / max(albedo, 1e-3)` (no HDR clamping). History
is bilinearly reprojected with per-tap surface correspondence tests
(instance id, world geometric normal dot, camera-space depth), temporal
moments `m1/m2` and history length are accumulated, and a short-history
bootstrap estimates spatial variance for newly exposed pixels. An edge-aware
a-trous wavelet (`[1,4,6,4,1]^2` kernel, strides `1,2,4,...`) filters `E`
with variance propagated through the squared weights. The displayed image is
the last wavelet layer multiplied by the **current** albedo (alpha fixed to
1); `svgf_result::feedback` always stores the **first** layer `E`, which is
the only history source for the next frame. The PPM files written by
`examples/svgf.cpp` store sRGB-encoded 8-bit bytes for display; the filtering
itself never leaves the linear domain.

**Supported scope.** Static, opaque, matte triangle meshes with a moving
pinhole perspective camera (zero aperture, perspective only; real
`film/lens/aspect` projection is used for the previous-camera reprojection).
Geometry channels come from jitter-free pixel-center rays via the original
`eval_camera`, `intersect_scene_bvh`, `eval_position` and
`eval_element_normal` entry points, and the color channel is the original
naive integrator run from a fresh per-frame `trace_state` seeded by
`trace_params.seed`. Transparent materials, normal maps, textures, vertex
colors and object animation are out of scope; sequences with a size change,
non-consecutive `sequence` ids, `camera_cut = true`, `reset()` or invalid data
drop the history (invalid input throws `std::invalid_argument` and keeps the
previous history).

**Minimal call.**

```cpp
#include "yocto/yocto_svgf.h"
#include "yocto/yocto_trace.h"
using namespace yocto;

svgf_filter filter;                 // owns the per-pixel history snapshot
for (uint64_t f = 0; f < frame_count; ++f) {
  scene.cameras[params.camera].frame = camera_frames[f];  // moving camera
  params.seed = 1000 + f;            // independent low-spp frame
  svgf_frame frame = make_svgf_frame(
      scene, params, camera_frames[f > 0 ? f - 1 : f], f, /*camera_cut=*/false);
  svgf_result result = filter.resolve(frame, svgf_settings{});
  // result.image      : final layer E * current albedo  -> display (linear)
  // result.feedback   : first layer E                    -> next frame history
  // result.moment1/2, result.variance, result.history_length : this frame stats
}
```

**Build and verify.** `bash task_support/run.sh baseline` builds the tree and
runs the old rendering baseline. `bash task_support/run.sh target` rebuilds
the production library, compiles `checks/svgf.cpp` (TASK_CHECK groups
`moments`, `wavelet`, `render` with hand-computed small arrays and a real
moving-camera MSE/edge sequence), the fixed API consumer and
`examples/svgf.cpp`, runs the three check groups and the demo, validates
`raw.ppm`/`filtered.ppm` with the native JS scaffold, and re-runs the old
baseline. The demo can also be run directly as
`.task-build/example <output_directory>` and prints
`SVGF_DEMO_COMPLETE` on success.

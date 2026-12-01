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
- `yocto/yocto_smc.{h,cpp}`: off-screen sequential Monte Carlo (annealed
  particle) light transport over deterministic primary-sample-vector paths,
  with a stateful `SMCRenderer` and a standalone single-level kernel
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

## Sequential Monte Carlo transport (`yocto_smc`)

`yocto/yocto_smc.{h,cpp}` adds an off-screen annealed sequential Monte Carlo
(particle filter) light transport estimator. It never selects bright pixels
from an existing image and never calibrates exposure against a path-traced
reference: every result is produced from the original primary-sample-space
light transport integral.

### Primary sample measure

The deterministic path map `F(u) -> (pixel, linear RGB)` is a pure function of
a fixed-size primary sample vector `u` in the unit cube `C = [0,1)^D`, with
`D = 4 + 3*maxBounces`. Components `u0,u1` are whole-film normalized film
coordinates and the pixel is `floor(W*u0), floor(H*u1)` (no tent filter);
`u2,u3` are aperture coordinates consumed through Yocto's `sample_disk`.
Each bounce owns exactly three components: one material-branch component and
two direction components; values unused by a specular reflection still belong
to that bounce and are never borrowed by another one. No hidden RNG is
consumed, so the same vector always gives the same pixel and RGB.

The production map in `smc_eval_path` is a finite-depth naive-style path that
uses the original perspective camera (`eval_camera`), the scene BVH
(`intersect_scene_bvh`), the material BSDFs (`sample_matte`/`sample_matte_pdf`
for matte surfaces, `sample_reflective`/`sample_reflective_pdf` for
roughness-0 mirrors), emissive surface hits and the constant emissive
environment. Russian roulette and explicit light selection are not used;
events are capped at `maxBounces`. Only opaque, untextured triangle scenes
with matte or roughness-0 reflective materials, finite nonnegative
emission/albedo in `[0,1]`, a constant environment and a perspective camera
are accepted by `smc_validate_scene`; the legacy trace interfaces keep their
full generality.

The per-pixel image is the primary-sample-space integral

```
I_p = W H * integral_C 1[p(u)=p] F(u) du.
```

### Annealing, resampling and mutation

With luminance `L = 0.2126 r + 0.7152 g + 0.0722 b` and a strictly positive
finite `epsilon`, the annealed targets are `gamma_t(u) = h(u)^beta_t` with
`h = epsilon + L`, a strictly increasing temperature table from `beta_0 = 0`
to `beta_T = 1`. Each level:

1. computes incremental log importance weights
   `G_t(u) = (beta_t-beta_{t-1}) log h(u)` on the pre-level population;
2. estimates the partition ratio
   `r_t = (1/N) sum_i exp(G_t(u_i))`, hence `Z_t = Z_{t-1} r_t`, with
   `Z_0 = 1` (all products tracked in log space with log-sum-exp);
3. draws exactly `N` multinomial ancestors from the normalized weights and
   copies the *whole* particle state (vector, pixel, RGB, h) per ancestor;
4. applies the requested number of wrapping symmetric Metropolis random
   walks, perturbing every dimension independently by
   `Uniform[-width,width]` modulo 1 and accepting with
   `min(1, gamma_t(u')/gamma_t(u))`. A rejection restores the whole state;
   the proposal random stream always advances.

### Final weights and full-image normalization

Let `Z_hat_T = product_t r_hat_t`. The final particles are approximately
drawn from `gamma_T/Z_T`, so `(1/N) sum g(u_i)/gamma_T(u_i)` estimates
`(1/Z_T) integral g du` for any statistic `g`. Multiplying the estimated
normalizing constant back gives the self-normalized, unbiased-in-mean pixel
estimator

```
I_hat_p = Z_hat_T * (W H / N) *
          sum_i 1[p_i=p] F(u_i) / h(u_i)^beta_T.
```

`epsilon` enters only the annealing target and the inverse target weight; it
is never added to the output color. On an all-black domain `h = epsilon` is
constant, `Z_hat_T = epsilon`, and the `1/h` weight cancels it exactly so the
image is zero. Each completed population contributes exactly one such
estimate; multiple independent populations (whose random streams are
deterministic functions of the seed and the round number) are averaged
arithmetically. A finite population produces variance, not a systematic
normalization bias.

### State, diagnostics and call order

`SMCRenderer` owns its independent state: a frozen copy of the scene and its
BVH are built at construction, so the caller must keep the source scene alive
and unchanged for the renderer's lifetime, and rebuilding a renderer clears
all history. Each `advance()` completes exactly one temperature level and
returns either `level_completed` (film untouched) or `population_completed`
(the one and only film submission of that round); the next call starts a
fresh uniform population. Incomplete populations never change the visible
image. A failed deterministic callback (non-finite/negative RGB or an
out-of-range pixel) throws and commits nothing: particles, film and the
random stream are unchanged and the repaired callback retries with the same
decisions. The generic `smc_engine` and the standalone `smc_advance_level`
kernel expose the same machinery for any user supplied deterministic map.

Data-owning read-only snapshots (`smc_snapshot`) expose the pre-level
population, every incremental weight and partition-ratio estimate, ancestor
indices, the post-resampling states, each Metropolis proposal with its
acceptance decision (storage may be capped, aggregate counts never are), the
cumulative log partition estimate, kernel evaluation counts and the final
per-pixel contribution. Toggling diagnostics consumes no extra random
numbers. Different renderer instances share no mutable state, so interleaved
advances of independent instances are bit-for-bit identical to advancing each
one straight.

### Dependencies and example

The SMC code, its checks (`checks/smc_transport.cpp`, registered with
`TASK_CHECK`/`task_cases` in the `bridge`, `mutation`, `film` and
`transport` groups) and the example use only C++17 and sources already in
this tree. The example takes an output directory:

```
bin/task_example <output-dir>     # writes <output-dir>/smc.pfm
```

It drives the production `SMCRenderer` through one `advance()` per
temperature level until `population_completed`, repeats for several
independent populations, and writes a small linear RGB PFM with at least one
nonzero pixel. The checks build with the CMake target `task_target`; the full
harness is `bash task_support/run.sh target`, which also re-runs the original
CPU path-tracing baseline.


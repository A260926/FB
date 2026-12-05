# Continuous Smith / GGX random-walk conductor (`smith_conductor`)

This directory documents the task-specific Smith micro-surface random walk added to
libYafaRay. It covers the public C++ API, direction and height conventions, the sampling
contract, the PathIntegrator `smith_walk` mode, the safety budget, and how the C example
and tests are built.

## Files

- `include/material/material_smith_conductor.h` — public material, the `smith_walk`
  model (parameters, RNG interface, observer, result), and all standalone math entry points.
- `src/material/material_smith_conductor.cc` — implementation of the continuous Smith
  height walk, visible-normal sampling, complex Fresnel, validation and the material glue.
- `src/integrator/surface/integrator_path_tracer.{h,cc}` — the explicit `smith_walk`
  transport mode added to the existing `pathtracing` integrator.
- `examples/smith_walk.c` — C API client rendering metal spheres; writes `smith.ppm`
  (binary PPM) and linear per-pixel `smith.csv`.
- `task_tests/smith_walk.cpp` — the `height`, `scattering` and `transport` test groups.
- `task_support/run.sh` — builds the static library, the new object, the C example and
  the tests, runs the example, runs all three groups, then runs the legacy baseline.

## Material parameters

Created through the existing `Material::factory` chain (`type = "smith_conductor"`),
so it is reachable from the C API with `yafaray_createMaterial`.

| Parameter | Type | Range / constraint | Default |
|-----------|------|--------------------|---------|
| `alpha_x` | float | finite, `[0.02, 1]` | `0.25` |
| `alpha_y` | float | finite, `[0.02, 1]` | `0.25` |
| `eta` | RGB color | every channel finite and strictly `> 0` | `(1,1,1)` |
| `k` | RGB color | every channel finite and `>= 0` | `(0,0,0)` |
| `unit_fresnel` | bool | force every micro reflection to reflectance 1 (ideal-reflector furnace test) | `false` |
| `max_internal_events` | int | integer `[1, 1000000]` | `4096` |

Invalid input never produces a half-built material: the factory logs an `Error` and
returns `YAFARAY_RESULT_ERROR_WHILE_CREATING`, which the C client can detect through
the result flags and the logger callback.

## Direction and tangent-frame conventions

- All vectors in the standalone `smith_walk` functions are expressed in a **local
  tangent frame** whose `+z` hemisphere contains the incoming observation direction.
- `walk()` takes the unit observation direction `wo` (`wo.z > 0`, finite) and starts
  with the forward travel direction `w = -wo`, i.e. pointing into the surface.
- `SmithConductorMaterial::localFrame()` builds the frame from a `SurfacePoint`:
  - normal `n = SurfacePoint::normalFaceForward(ng, n, wo)`, so it always faces the
    macro hemisphere that contains `wo`;
  - tangent = the existing `SurfacePoint::uvn_.u_` axis orthonormalized against that
    normal (an arbitrary perpendicular pair is rebuilt only in the degenerate case);
  - bitangent `b = n × tangent`, giving a consistently right-handed frame on both sides.
  This is the documented, consistent back-side flip rule: viewing the back of a surface
  flips the frame normal toward the viewer rather than rejecting the direction.
- The GGX widths `alpha_x` / `alpha_y` act along the local tangent / bitangent axes.

## Continuous height field

The height is stored only as its uniform-height CDF value `q` in `(0, 1]`. The walk
enters at `q = 1`. There are no fixed height layers and no angle buckets; after every
turn the current `q` is carried forward and is never reset to 1.

The Smith slope parameter for a unit travel direction `w` is

```
a(w) = [ sqrt(1 + (alpha_x^2 w.x^2 + alpha_y^2 w.y^2) / w.z^2) - 1 ] / 2
```

- Upward segment (`w.z > 0`): the collision-free probability to height `q'` is
  `(q/q')^a`; reaching `q' = 1` means escape. The exact vertical case `a = 0` always
  escapes immediately.
- Downward segment (`w.z < 0`): the transition law is `(q'/q)^(1+a)`.
- Exact horizontal (`w.z = 0`) is the continuous limit `a -> infinity`: the walk keeps
  the same height and continues colliding.

`sampleHeightStep()` exposes one pure transition (with an independent analytic
reference used by the tests), and `walk()` uses it directly, so the test and the
production path share the exact same code.

## Visible micro normals and reflection

At each real collision a micro normal `m` (`m.z > 0`) is drawn from

```
D(m) max(-w·m, 0) / projected(-w),
projected(v) = [ v.z + sqrt(v.z^2 + alpha_x^2 v.x^2 + alpha_y^2 v.y^2) ] / 2
```

where `D(m) = 1 / (pi alpha_x alpha_y ( (m.x/alpha_x)^2 + (m.y/alpha_y)^2 + m.z^2 )^2)`.
Sampling is the Heitz (2018) visible-normal routine driven by the view vector `v = -w`,
which stays valid when the travel direction is in the lower macro hemisphere. The travel
direction is then specularly reflected: `w' = w - 2 (w·m) m`. A lower-hemisphere `w` is
not rejected or flipped; it is handled through this density directly.

Each reflection multiplies the RGB weight by the exact unpolarized complex Fresnel
reflectance (average of the s and p intensity coefficients for `eta`, `k`). With
`unit_fresnel = true` every reflection contributes exactly 1, which makes energy
conservation testable in a furnace.

## Sampling contract (important)

This model cannot be expressed through the legacy `Material::sample/eval/pdf` BSDF
contract. The whole hidden micro-path (continuous height propagation plus several
micro reflections) produces **one escaped macro direction together with the full RGB
transport weight**. No single micro-normal PDF is presented as the marginal PDF of the
escaped macro direction, and the result must never enter an eval/pdf ratio or MIS.

- `SmithConductorMaterial::sampleSmithWalk()` returns a `SmithWalkResult` whose
  `transport_weight_` is the complete weight; the PathIntegrator multiplies it exactly
  once.
- The legacy `eval()` returns zero, `pdf()` returns zero and `sample()` returns
  `pdf = 0` / black, so incompatible entry points cannot accidentally combine the walk
  with MIS.
- `Material::supportsSmithWalk()` identifies the material;
  `Material::isSmithWalkCompatible()` marks the materials allowed inside the restricted
  `smith_walk` scene configuration.

## Random numbers

All randomness comes from a caller-owned `SmithRng` exposing `float next()` returning a
uniform number strictly inside `(0, 1)`. The walk consumes a **variable** number of
draws (one per height segment plus two per visible-normal sample, plus Russian
roulette draws). There is no shared or global RNG. `SmithWalkResult::random_consumed_`
reports the actual count, verified in the tests against an independent counting wrapper.
Russian roulette is fully compensated (survivors are divided by the survival probability)
and only absorbs energy; it never truncates the walk.

## Standalone entry point, statuses and observer

```cpp
smith_walk::SmithWalkResult walk(const smith_walk::SmithConductorParams&,
                                 const Vec3f& wo_local,
                                 smith_walk::SmithRng&,
                                 smith_walk::SmithObserver* = nullptr,
                                 int rr_min_events = 8);
```

`SmithWalkStatus` distinguishes:

- `Escaped` — escaped direction and full transport weight are valid;
- `Absorbed` — compensated Russian roulette ended the path;
- `BudgetExceeded` — the `max_internal_events` safety budget was exhausted.

The optional `SmithObserver` receives one `SmithEvent` per real micro collision
(heights before/after, incoming and outgoing directions, micro normal, per-event step
weight and cumulative weight) plus a final escape record.

## PathIntegrator `smith_walk` mode

Enable with the integrator parameter `smith_walk = true` (default `false`). When
disabled, the original material values, random flow and path are untouched and the old
numerical baseline keeps passing.

When enabled, transport follows one un-split macro path:

- no next-event estimation, no photon maps and no legacy specular recursive splits;
- light is gathered only through real successor rays hitting emissive geometry
  (original `emit` radiance) or escaping to the background;
- a camera ray that misses geometry returns the background; directly hit emitters are
  still visible; depth exhaustion stops further scattering but keeps the emission
  gathered so far;
- `bounces` counts real surface events only — internal Smith micro collisions are not
  counted;
- pure diffuse `shinydiffusemat` continues through the same macro loop and contributes
  its albedo (cosine/pdf cancellation).

### Explicit preprocessing failures

Preprocessing fails (with an `Error` log and the `RenderControl` canceled) when the
scene contains anything outside the supported scope: volumes / participating media,
materials with volumetric handlers, transparent shadows, photon-map caustics, or any
material other than `smith_conductor`, pure diffuse `shinydiffusemat` and `light_mat`.
Incompatible integrator entry points (e.g. direct lighting) are prevented by the
`supportsSmithWalk()` capability check rather than silently rendering black.

### Budget failure

If a walk returns `BudgetExceeded`, the integrator logs an `Error` once, cancels the
`RenderControl` and stops the render. The event is never turned into a black sample and
the path is not re-drawn. A C client observes this through the logger error callback and
the canceled render control, and must return non-zero without writing success artifacts.

## Building and running

```sh
# Full target pipeline: library + example + three test groups + legacy baseline
bash task_support/run.sh target

# Legacy baseline only
bash task_support/run.sh baseline
```

The C example takes an output directory, removes any stale `smith.ppm` / `smith.csv`
first, renders three roughness levels of a complex-IOR metal (as closed mesh spheres),
and writes both artifacts; any unexpected logger error makes it exit non-zero.
No window, GPU, image-format library or online service is required.

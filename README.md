# Horizon Ambient Occlusion

This project adds a horizon-angle ambient-occlusion path to the existing
forward and deferred rasterizers. The feature is opt-in and lives entirely in
the `horizon` namespace plus two new files:

- `includes/HorizonAO.h` / `src/HorizonAO.cpp` — sampling, evaluation and the
  world-position AABB pyramid.
- Rasterizer integration in `includes/Rasterizer.h`, `src/Rasterizer.cpp`,
  `src/ForwardRasterizer.cpp` and `src/DeferredRasterizer.cpp`.

## Enabling the feature

```cpp
horizon::Settings settings{/*radius*/ 4.0, /*bias*/ 0.0, /*directions*/ 8};
rasterizer.setHorizon(&settings); // copies the configuration; nullptr disables
rasterizer.render(true, false);   // shading on, shadow maps off
const horizon::Result& ao = rasterizer.horizonResult();
```

The path is active only when all of the following hold:

- `setHorizon` was called with a valid, non-null `Settings`;
- the render is shaded (`use_shade == true`);
- shadow maps are off (`use_shadow_maps == false`);
- the camera is a `PerspectiveCamera`.

Otherwise the renderers keep their original behaviour. The ordinary render
switches and the existing multi-light/shadow paths are unchanged.

## Sampling definition

A `horizon::Frame` is a 2D grid (`width * height`) that mirrors the
rasterizer output. Each cell is a `Sample` holding:

- `position` — the **world position of the surface that won the depth test**
  in that pixel;
- `normal` — that surface's actual material normal;
- `valid` — `false` for background cells.

The rasterizers first run their normal geometry pass and record, per pixel,
only the final depth-winning fragment (position and material normal). The
frame is built from those winners, so positions, material attributes and
depth always describe the same surface. Triangles that cross the near plane
are clipped in camera space **before** projection on the horizon path; the
Sutherland–Hodgman intersection vertices are interpolated in world space with
their color, texture coordinates and the original surface normal, then
re-triangulated as a fan.

For each valid centre `P` with unit normal `N`:

1. Pick the axis `A` whose `|A·N|` is smallest (ties resolved x, y, z), then
   `T0 = normalize(A × N)` and `B = N × T0`.
2. For direction `k` of `K`, the tangent is
   `T = cos(2πk/K)·T0 + sin(2πk/K)·B`.
3. The world segment `P + t·T`, `0 ≤ t ≤ R`, is clipped against the camera
   near/far planes in camera space, projected, and walked with a half-open 2D
   DDA. At a grid corner the walk steps only in `y`, so the diagonal neighbour
   cell is never visited.
4. Candidate samples are excluded when they are the centre, background, have
   `(Q − P)·T ≤ 0`, or are farther than `R`.
5. The horizon angle for the direction is
   `h = max over candidates of max(0, atan2((Q−P)·N − bias,
                                            |Q−P − ((Q−P)·N)N|))`,
   clamped to `π/2`.
6. `AO = mean of cos²h` over the directions; background cells report `AO = 1`.
7. The bent normal is the unit vector of
   `Σ (T·cos³h + N·(1 − sin³h))`; if the sum is zero it falls back to `N`, and
   background cells report a zero bent normal.

Only the fixed `0.1` ambient term of `Material::shade` is multiplied by the
per-pixel AO. Direct diffuse, specular highlights and the vertex-color
composition order are untouched: with `C` the vertex color and `D` the direct
contribution, shading changes from `C·(0.1 + D)` to `C·(0.1·AO + D)`.

## Hierarchy bounds (accelerated path)

`evaluate(..., accelerated = true)` builds a **non-power-of-two** pyramid over
the valid, in-view samples. Every node stores the screen rectangle it covers
and a world-space axis-aligned bounding box (AABB) of its samples; leaves hold
one cell or one sample. Internal nodes split their rectangle in half on each
axis, so arbitrary frame dimensions are supported without padding.

For a centre `P` and normal `N`, each node is tested against the projected
segment and pruned using two conservative world-space bounds derived from its
AABB (writing the AABB relative to `P`):

- **distance lower bound** — the distance from `P` to the AABB (zero when the
  AABB contains `P`). If it exceeds `R`, the whole node is out of range.
- **elevation upper bound** — let `v_hi` be the maximum of `(Q−P)·N` over the
  AABB and `d_min` the distance lower bound. A lower bound on the horizontal
  component is `sqrt(max(0, d_min² − v_span²))`, giving
  `atan2(max(0, v_hi − bias), horizontal_min)`. If this cannot exceed the
  horizon already established for the direction, the node is skipped.

The elevation bound uses the full 3D AABB rather than a minimum-depth
approximation, and leaves are visited during the traversal (never collected up
front). A leaf only contributes when its sample's own cell is one the DDA
actually crosses, which keeps the accelerated result bit-for-bit consistent
with the per-cell reference path (agreement within `1e-9`). On a frame with a
large empty region and an established high horizon, leaf visits drop below
half of the reference count.

`Result::visited_leaves` counts leaves where at least one candidate elevation
was actually evaluated; `Result::skipped_nodes` counts only non-leaf nodes that
were pruned. The reference walk reports zero skipped nodes.

## Buffer ownership and frame isolation

- `setHorizon` **copies** the `Settings`; passing `nullptr` disables the
  feature. The rasterizer retains no pointer to the caller's configuration.
- Every render rebuilds its depth/color/normal buffers and, on the horizon
  path, replaces the stored `horizon::Result`. Results, sample frames and
  per-pixel winner data are never carried between renders, so changing the
  camera, geometry, dimensions or switches, or interleaving the two
  renderers, cannot leak state across frames.
- `horizonResult()` returns a reference to the current render's result. The
  value type is copyable, so callers that need to keep a historical result can
  copy it before the next render.
- `evaluate` takes the `Frame` by const reference and never mutates it.
- The forward and deferred rasterizers consume the same geometry and produce
  one shared AO definition for a given frame.

## Validation

`evaluate` and `setHorizon` reject invalid input with
`std::invalid_argument`:

- `radius` must be a finite positive number;
- `bias` must be finite and non-negative;
- `directions` must be at least 4;
- frame dimensions must be non-zero and the sample array must equal
  `width * height`;
- valid samples need finite positions and finite, non-zero normals;
- the camera must be a `PerspectiveCamera`.

## Example and tests

- `examples/horizon.cpp` builds a ground plane with a thin occluding board,
  runs the real forward renderer with horizon AO and writes `ao.ppm` (the
  per-pixel occlusion) and `color.ppm` (the final shaded image) into the
  directory passed on the command line.
- `tests/horizon_target.cpp` contains the `capture`, `horizon`, `hierarchy`
  and `lighting` groups, including hand-computed horizon/AO/bent values,
  independent cell-traversal enumeration, near-plane clipping, radius/bias
  boundaries, reference/accelerated agreement and end-to-end rendering checks.

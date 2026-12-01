# Monte Carlo Ray Tracer — Glint Materials

This repository is a CPU path tracer (see `UPSTREAM_README.md` for the original
renderer documentation). It adds **finite-grain glint materials**: a rough metal
whose reflection is produced by a fixed, deterministic population of mirror
flakes instead of a continuous GGX lobe. The same surface shows stable grain when
the filter window is narrowed and smooths out as the window grows.

Everything below is implemented on top of the existing `Scene`, `Material`,
`Interaction`, `Ray` and `PathTracer`; there is no separate highlight-only
renderer. Direct light sampling, the BSDF continuation and next-event MIS all
evaluate the same glint field at the same hit position.

---

## 1. Material JSON

A material may carry an optional `glints` object. It is only valid together with
`perfect_mirror` or a conductor `ior`, and it replaces the rough specular metal
reflection. Transmission, diffuse reflection and emission are rejected, as is a
`specular_roughness` outside `[0.05, 1]`. Invalid combinations throw at load
time.

```json
{
  "metal": {
    "perfect_mirror": true,
    "specular_roughness": 0.4,
    "specular_reflectance": [0.92, 0.9, 0.86],
    "glints": {
      "flakes": 40000,
      "depth": 6,
      "seed": 11400714819323198485,
      "origin": [-1.0, -1.0, 0.0],
      "axis_u": [1.0, 0.0, 0.0],
      "axis_v": [0.0, 1.0, 0.0],
      "filter": [0.02, 0.02]
    }
  }
}
```

| field    | type        | constraint                                |
| -------- | ----------- | ----------------------------------------- |
| `flakes` | integer     | `[1, 1_000_000]`                           |
| `depth`  | integer     | `[0, 8]`                                   |
| `seed`   | integer     | unsigned 64-bit                            |
| `origin` | 3 numbers   | world-space origin of the material region  |
| `axis_u` | 3 numbers   | unit vector                                |
| `axis_v` | 3 numbers   | unit vector, orthogonal to `axis_u`        |
| `filter` | 2 numbers   | `[width_u, width_v]`, both positive finite |

`axis_u` and `axis_v` and their cross product define a right-handed frame
consistent with the geometry front face. Together with `origin` they define a
world-space material region `[0,1]²`: the plate corner is `origin`, `axis_u`
and `axis_v` span one unit each. `axis_u × axis_v` is the geometric front
normal.

### World-coordinate convention

The material region is **world space**, not per-triangle UV space:

- A hit point `p` is projected with `u = dot(p - origin, axis_u)` and
  `v = dot(p - origin, axis_v)`.
- Geometry is expected to already be in world space (the `Scene` applies
  surface transforms before the field is queried).
- Because the field never depends on which triangle was hit, the same material
  spans multiple coplanar triangles continuously. Points either side of a
  shared edge project to the same `(u, v)`.

The glint field's angular frame is the same frame: `axis_u`, `axis_v` and
`normal = normalize(axis_u × axis_v)`.

---

## 2. Fixed random field

### Angular discretization

Write a direction in the upper hemisphere as `u = sin²θ`,
`v = φ / (2π)`. The hemisphere is split into `8 × 16 = 128` angular cells
(`Δ = 1/128`). The projected-normal measure is

```
cosθ dω = π du dv .
```

With `a = specular_roughness` and

```
H(u) = u / (a² + (1 - a²) u) ,
```

cell `k = 16·iu + iv` has probability

```
p_k = (H((iu+1)/8) - H(iu/8)) / 16 .
```

These probabilities sum to one because `Σ_iu (H increment) = H(1) - H(0) = 1`
and each of the 16 azimuth cells shares it.

### Counts

The root node draws **exactly** `flakes` whole flakes across the 128 cells. It
uses 127 conditional binomials against the remaining mass, with the final cell
taking the remainder, so `Σ_k count_k = flakes` exactly. This is a true
multinomial draw, not a proportional rounding.

The spatial region is a quadtree. Each split takes a parent count `n` per
angular cell and produces four child counts with conditional binomials

```
n0 ~ Bin(n, 1/4)
n1 ~ Bin(n - n0, 1/3)
n2 ~ Bin(n - n0 - n1, 1/2)
n3 = n - n0 - n1 - n2
```

so the four children sum to the parent for every cell. Splitting continues to
`depth`.

### Random stream

All randomness is `SplitMix64` seeded by

```
mix64(hashCombine(seed, node_key, cell_index))
```

where `node_key` packs `(depth, x, y)` of the *parent* node for a split, or the
root key for the root draw. Every node and cell has its own stream. The stream
never touches the path tracer's `Sampler`, so rendering remains reproducible and
independent of query order, thread, or cache eviction.

Nodes are generated lazily and cached with a 4096-node LRU. Evicting and
recomputing a node reproduces identical counts because generation is a pure
function of `(seed, node, cell)`. The whole tree is never pre-generated.

### Filtered density

A hit point `p` is projected to `(u, v)`, a filter rectangle
`[u - w_u/2, u + w_u/2] × [v - w_v/2, v + w_v/2]` is formed and clipped to
`[0,1]²`. A point outside the region, or an empty clipped rectangle, yields a
zero response and an empty sample.

Inside a leaf the counts are a **uniform area density**. For a query rectangle
`R`, the effective count of cell `k` is

```
c_k = Σ_leaves count_leaf,k · overlap_area(leaf, R) / leaf_area .
```

A node completely covered by `R` is used directly as one term. Because leaf
overlap areas are additive, adjacent rectangles sum to the merged rectangle.

Let `A` be the clipped rectangle area, `N = flakes`, `C = Σ_k c_k`,
`Δ = 1/128`. The filtered NDF is

```
D(m) = c_k / (N · A · π · Δ) .
```

The denominator uses the **expected** flake count `N·A`, never the observed `C`,
so local density fluctuations are preserved. When `C = 0` the material returns
zero response, zero PDF, and no sample.

### Sampling measure

Direction sampling picks a cell with probability `c_k / C`, then samples `u` and
`v` uniformly inside that cell. The resulting microfacet-normal PDF over the
hemisphere is

```
p_m(m) = (c_k / C) · m.z / (π Δ) ,
```

and the reflected-direction PDF adds the Jacobian `1 / (4 |wo·m|)`:

```
p_wi(wi) = p_m(m) / (4 |wo·m|) ,  m = normalize(wo + wi) .
```

This is an NDF proposal, **not** a VNDF. A reflection that lands in the back
hemisphere is one zero-contribution sample: it is not resampled and successful
directions are not renormalized.

The BRDF keeps the existing metal Fresnel and `specular_reflectance` and the
nominal-roughness `SmithG2`, replacing only the distribution:

```
f(wi, wo) = specular_reflectance · D(m) · G2(wi, wo) / (4 wo.z wi.z) .
```

### Finite angular cells and uniform-within-leaf approximation

Two approximations define the model:

1. **Finite angular cells.** The continuous microfacet distribution is replaced
   by 128 discrete cells. The NDF is piecewise constant over each cell; the
   `π Δ` denominator is the exact projected measure of a cell, so the model is
   normalized but not smooth within a cell.
2. **Uniform within a leaf.** Flake density is uniform over each quadtree leaf.
   A query rectangle that partially covers a leaf receives a proportional
   fraction of that leaf's counts. This is exact for rectangles aligned to leaves
   and a controlled approximation otherwise; refining `depth` shrinks the error.

---

## 3. Read-only diagnostics

`Glints::Field::query(position)` / `queryRect(...)` return a `Glints::Hit` with:

- `counts[128]` and `C` — effective per-cell counts and their sum;
- `visited_nodes` — quadtree nodes actually examined;
- `generated_nodes` — nodes computed during this query;
- `cache_peak` — cache occupancy high-water mark for the query.

`Field::countsAt(depth, x, y)` / `rootCounts()` expose node counts for tests, and
`Field::cacheStats()` reports cache size, peak and total generated nodes. These
make it possible to verify additivity and that fully covered subtrees are
skipped.

---

## 4. Examples and tests

- `examples/glints.cpp` renders the same scene/seed with a narrow and a wide
  filter window using a real `Camera`, writing `narrow.ppm`, `wide.ppm` and the
  corresponding headerless linear RGB `narrow.csv`, `wide.csv`. Previous outputs
  are removed first.
- `task_tests/glints.cpp` registers `field`, `density` and `transport` groups
  through `task_support/check.h`:
  - field: integer-tree rectangle counts, parent/child conservation, additivity,
    zero counts, seed changes, query reordering, cache eviction, parallel
    queries, and per-seed statistics of the root/split multinomials;
  - density: the NDF formula, normal and direction PDF normalization, sampled
    cell frequencies, hemisphere BRDF integrals, proposal/BRDF consistency;
  - transport: direct-light and BSDF-hit-light estimates against an independent
    deterministic hemisphere quadrature, MIS identity, a diffuse control, a
    two-material path through a perfect mirror, cross-triangle continuity, the
    unmodified GGX/legacy baseline, and invalid-combination errors.

Run the production baseline and the full target suite with:

```sh
bash task_support/run.sh baseline
bash task_support/run.sh target
```

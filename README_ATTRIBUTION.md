# Reverse hull attribution for V-HACD

`include/HullAttribution.h` answers a question the decomposition itself does
not: **for every source triangle, which output convex hulls actually cover its
surface, and how much of its area does each hull cover?**

The debug shortcut of assigning each triangle to the hull whose center is
nearest misfires whenever a hull bridges a groove. This library instead clips
every source triangle against the **real half-space planes of the produced
hulls** and measures the surviving polygon area. The convex hulls themselves
are left exactly as V-HACD returned them.

## Files

| File | Role |
| --- | --- |
| `include/HullAttribution.h` | Header-only core: hull planes, polygon clipping, attribution table, tolerances, generation cache |
| `include/HullAttributionVHACD.h` | Converts `VHACD::IVHACD::ConvexHull` meshes into hull plane models |
| `include/HullAttributionAsync.h` | Generation-aware runner for the sync and async V-HACD solvers |
| `tests/test_attribution.cpp` | Geometry/rule unit tests with hand-computed areas |
| `tests/test_async.cpp` | Async publish, Cancel/Clean invalidation lifecycle tests |
| `example/attribution_demo.cpp` | Full pipeline on a real decomposition, with OBJ/PLY export |
| `task_support/attribution.sh` | Builds and runs all of the above |

## Result layout

`buildAttributionTable(...)` returns one `TriangleAttribution` per input
triangle, **in input triangle order**; hull ids in the records are the same
indices `IVHACD::GetConvexHull()` uses.

```cpp
struct HullOverlap {
    uint32_t hullId;
    double   area;   // absolute overlap area
    double   ratio;  // area / source triangle area
};

struct TriangleAttribution {
    uint32_t                   triangleIndex;
    TriangleStatus             status;       // PositiveArea | Unattributed | Degenerate
    double                     sourceArea;
    std::vector<HullOverlap>   overlaps;     // positive-area overlaps only
    int32_t                    primaryHull;  // deterministic owner, -1 if none
    bool                       conflict;     // same region covered by >1 hull
};
```

### Rules

1. **Real planes only.** Each hull is the intersection of the half-spaces
   derived from its output triangle mesh. A source triangle is Sutherland-
   Hodgman clipped against every plane of every hull.
2. **Positive area means positive area.** Point- or edge-only contact produces
   no overlap polygon of area above the area threshold and is never reported.
   A triangle lying *in* a hull face still has its full area covered.
3. **No nearest-point fill-in.** If no hull covers a triangle with positive
   area it is reported `Unattributed` (`primaryHull = -1`); the library never
   invents an owner from proximity.
4. **Overlaps are kept, not hidden.** When hulls overlap, every positive-area
   overlap is returned with its real area (the overlap area sum can therefore
   exceed the source area). The `primaryHull` is the largest overlap, ties
   broken by the lowest hull id, and `conflict` is set whenever the covered
   area sum exceeds the source area by more than the area tolerance. A clean
   disjoint partition across several hulls is not a conflict.
5. **Degenerate input is separate.** Zero-area source triangles get status
   `Degenerate` and are never clipped.

### Tolerances and transform invariance

All tolerances derive from one number, the input bounding-box diagonal
`sceneScale`:

- linear (on-plane / grazing) tolerance: `linearEpsRel * sceneScale`
- area threshold: `areaEpsRel * sceneScale^2`
- hull plane de-duplication distance: `planeMergeDistanceEpsRel * sceneScale`

Because every threshold scales with the geometry, a common translation or a
uniform scale leaves every status, hull id, primary owner, conflict flag and
area ratio unchanged within floating point precision (absolute areas scale by
the square of the uniform factor). The unit and integration tests assert this
directly.

### Optional clipping-polygon query

`queryOverlapPolygon(vertices, triangle, hull)` returns the actual clipped
polygon of one triangle inside one hull (empty for point/edge contact). The
demo uses it to emit per-hull surface patches instead of whole triangles.

## Async lifecycle

`AttributionCache` tags every result with a decomposition generation, and
`HullAttributionRunner` drives it:

- `start()` snapshots the mesh, opens a new generation and drops the previous
  table.
- `poll()` converts the hulls and publishes a table **only** when the
  generation is still the live one, so a table is always retrievable together
  with the same-generation hulls.
- `cancel()` / `clean()` invalidate immediately. A completion that arrives
  afterward, or a poll for a superseded generation, is refused and cannot
  republish stale data.
- An immutable table already handed to a caller remains valid; only the
  cache's published slot is retired.

## Demo geometry and the hand-checked numbers

The scene is two connected prisms forming an L-shaped groove, built entirely
in C++ (no OBJ import). At `resolution = 27000, shrinkWrap = false` V-HACD
returns two axis-aligned voxel hulls whose **shared cut plane is measured from
the real output** (e.g. `x = 1.023809524`, not the geometric seam `x = 1`).
Four probe triangles are then placed relative to that measured plane:

- **Split probe** straddles the cut with the cut line halfway up: a triangle
  cut at normalized distance `u0 = 1/2` splits into areas
  `1 - u0^2 = 3/4` (hull 0) and `u0^2 = 1/4` (hull 1). Disjoint, so no
  conflict; primary is hull 0.
- **Edge-only probe** extends past a hull cap into empty groove space and only
  touches along one edge: `Unattributed`, no fabricated owner.
- **Cut-plane probe** sits in the shared plane inside both footprints: each
  hull covers ratio 1.0, `conflict = true`, primary hull 0.
- **Degenerate probe** with collinear vertices: `Degenerate`.

The demo re-runs the whole pipeline on a translated and uniformly scaled copy
and checks that attributions and ratios match, then writes
`build/attribution_colored.ply` and `build/attribution_colored.obj` with face
colors equal to the primary hull (red = hull 0, blue = hull 1, gray =
unattributed). A tool that only reads final colors can therefore verify the
ownership without understanding the table.

Run everything:

```sh
./task_support/attribution.sh
```

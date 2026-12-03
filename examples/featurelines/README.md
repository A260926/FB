# Feature-line example (`examples/featurelines`)

This example exercises the optional **feature edge** mode added to
[`ln.Mesh`](../../ln/mesh.go) (see [`ln/feature.go`](../../ln/feature.go)).

It builds one scene and renders it from a **front** and a **back** camera:

- **Plate** — a vertical `2 × 2` square made of two STL-style triangles that
  share a coplanar diagonal (`examples/featurelines/main.go: buildPlate`).
  With the classic `Mesh.Paths()` every triangle edge is drawn, so the
  diagonal appears. In feature mode the diagonal is recognized as a
  coplanar shared edge and dropped; only the four welded open boundary edges
  remain, chained into one closed loop.
- **Open folded shell** — an open-top tray built from ten triangles
  (five triangulated panels) with duplicated coordinates, exactly like an
  STL list without shared indices (`buildShell`). The eight 90° folds are
  kept as creases (threshold `30°`), the four top-rim edges are kept as open
  contours, and the five panel diagonals are removed.
- **Occlusion block** — a plain `ln.Cube` placed in front of the shell's
  front top rim. Feature mode is **not** enabled on the Cube, so it keeps
  drawing its original twelve edges. The block participates in the Scene's
  ray-intersection tree; the existing `ClipFilter` / `Scene.Visible` pass
  clips the rim segment behind it, splitting the polyline with a gap.

## Run (offline)

The repository vendors all dependencies (`vendor/`), so no network access is
needed:

```sh
go run ./examples/featurelines
```

Outputs are written to `./feature_output/` (override with `-out`):

| File | Contents |
| --- | --- |
| `feature_front.svg` | Front-angle vector drawing (the requested SVG) |
| `feature_back.svg`  | Back-angle vector drawing (the requested SVG) |
| `feature_front.png` / `feature_back.png` | Raster previews of the same paths |
| `feature_counts.txt` | Feature-edge counts and the full selected-edge listing per view |

The program also prints the same report to stdout and exits non-zero if the
plate ever exposes more than its four open edges or if its diagonal is drawn.

## What to compare

1. **Diagonal removal** — the plate SVG is a single empty quadrilateral; the
   report says `unique edges=5` (4 boundary + 1 diagonal) but
   `selected ... 4 unique edges [open=4]` and the listed edges are only the
   boundary.
2. **Creases vs. triangulation** — the shell report lists
   `adjacency: open=4 crease>=30deg=8` and five coplanar diagonals that are
   absent from the selected edge list and from the SVG.
3. **Camera re-selection** — the world adjacency table (welded vertices,
   edge→faces, normals, dihedral angles) is built once and cached on the
   `Mesh`; each camera only re-runs the view-dependent silhouette test. The
   front and back reports therefore show the same cached topology but
   different `silhouette` reason bits and different numbers of SVG polylines
   after visibility clipping.
4. **Occlusion vs. selection** — the count report lists every selected edge in
   world coordinates; the SVG shows only the portions that survive
   `Scene.Visible`. In the front view the front top rim is selected as one
   edge but appears as two SVG polyline fragments with a gap exactly behind
   the small block. In the back view the block is mostly hidden by the shell
   (only its portion above the rim survives the ray test).

## Library API

```go
opts := mesh.EnableFeatures(30.0)          // crease threshold in degrees
opts.GrazingEpsilon = 1e-10                 // optional near-edge-on tolerance

edges := mesh.FeatureEdges(eye)             // selected FeatureEdge records
paths := mesh.FeaturePaths(eye)             // chained world-space Paths for eye

// Scene.Render already uses the camera-aware PathsForEye hook, so a
// feature-enabled Mesh inside a Scene gets per-camera silhouettes with the
// ordinary render pipeline (Chop -> ClipFilter visibility clipping ->
// Simplify -> projection -> SVG/PNG).
```

Feature mode is opt-in (`Mesh.Feature == nil` by default); without it
`Mesh.Paths`, `Cube.Paths` and all other shapes behave exactly as before.
The semantics are pinned by the tests in `ln/feature_test.go`
(welding, degenerate triangles, open edges, crease threshold, coplanar
diagonals, grazing determinism, three-faces-one-edge, loop edge uniqueness,
Transform invalidation and cache reuse). Run them with:

```sh
go test ./ln/
```

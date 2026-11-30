# Direct area-weighted NURBS surface sampling

`gemsiv/nurb_polyg/NurbSampling.cpp` implements
`nurb_sampling::Sampler` (declared in `task_support/sampling.hpp`).  It
turns a trimmed rational NURBS surface directly into a traceable,
approximately area-uniform proposal distribution over its surface, with
no intermediate triangle mesh of the 3-D surface.  The original Graphics
Gems `DrawEvaluation` / `DrawSubdivision` paths are unchanged and still
build and run.

## Supported input

- NURBS surface with a rectangular control net, degrees **1 to 3** in
  each direction.
- **Clamped, non-periodic** knot vectors, strictly positive domain width,
  interior knot multiplicity no greater than the degree.
- Finite control coordinates and **strictly positive, finite**
  homogeneous weights; the stored xyz are weight-premultiplied.
- One simple outer ring and zero or more simple, mutually non-touching
  interior holes, given as straight-line polygons in the **original UV
  domain**, no repeated first vertex.  Rings may be concave and may wind
  either way.  The outer ring may coincide with the domain boundary.

The constructor deep-copies the surface and rings, so the caller may
release them immediately; every later query uses one immutable, read-only
distribution.

## How the distribution is built

1. The closed parameter rectangle is cut into grid cells by every knot
   line and every ring-vertex coordinate.  Each cell is split with
   half-plane clips along the trimming edges that cross it; retained
   leaves are triangulated.  No triangle crosses an interior knot line,
   and no sliver is removed on area grounds.
2. Each knot cell is converted to an equivalent tensor-product rational
   Bezier patch by Boehm knot insertion.  Conservative, continuous
   component bounds for the surface and its original-parameter
   derivatives follow from the Bernstein convex-hull property; the
   quotient rule projects to Euclidean tangents and
   `J = |Su x Sv|` is bounded over the whole containing rectangle (and
   hence over every triangle inside it).  These are range bounds derived
   from the control net, not extrema of a finite point probe; every box
   is inflated outward to cover floating-point round-off.
3. Triangles whose Jacobian is not provably positive or whose
   `jmax/jmin` exceeds `1 + relative_spread` are de Casteljau-subdivided
   (with matching triangle clips) until the bounds qualify.  Reaching
   `max_depth` or `max_cells` first is a hard failure: the constructor
   throws `std::runtime_error` and never publishes a partial
   distribution.  Invalid inputs throw `std::invalid_argument`.

Cell mass is `m = UVArea * (jmin + jmax) / 2`.  `sample(x, y)` uses only
the two supplied `[0,1)` numbers: the first selects a cell through the
mass CDF, the conditional remainder and the second number map to an
area-uniform point inside that triangle.  No extra random numbers and no
rejection are used.

## The two densities and their measures

- `pdf_uv = cell_mass / total_mass / UV_area` is a density with respect
  to **two-dimensional parameter measure `dU dV`** on the original UV
  domain.  It is zero outside the outer ring and inside the open holes,
  and integrates to one over the retained parameter region.
- `pdf_area = pdf_uv / J`, where `J = |Su x Sv|` is the true parameter
  Jacobian at the query point, is a density with respect to **three-
  dimensional surface-area measure `dA = J dU dV`**.  It is defined per
  parameter branch: self-intersecting branches that coincide in space
  are never merged through world coordinates.

For an area integral, the importance estimator `f(x) / pdf_area(x)` is
unbiased for the surface-area measure.  Internal shared edges assign PDF
ownership to the smallest cell index; this changes only a zero-measure
set.

## Parameter derivatives

The shared `BasisDerivatives` in `NurbEval.c` previously multiplied the
Cox-de Boor derivative by the carrying knot-interval length, so non-unit
knot intervals reported tangents w.r.t. a locally normalized parameter.
It now returns derivatives w.r.t. the original `u`/`v`, which the area
Jacobian requires.  Unit parameter domains are numerically unchanged
(their interval length is one), so the legacy render outputs are
preserved.

## Layout

- `gemsiv/nurb_polyg/NurbSampling.cpp` — production implementation.
- `tests/surface_sampling.cpp` — `trim`, `measure`, `distribution`
  contract cases (no `main`; driven by `task_support/driver.c`).
- `examples/surface_sampling.cpp` — curved, holed area light rendered to
  a planar receiver as a P6 PPM using `pdf_area` importance sampling.
- `task_support/run.sh` — builds the legacy baseline and, in `target`
  mode, the production file, the fixed API consumer, all checks, the
  example and its image verification, then re-runs the old path.

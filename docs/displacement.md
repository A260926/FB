# Displaced NURBS surfaces (synchronous JavaScript)

`src/js/displaced-surface.cjs` adds a normal-displacement surface chain on top
of the shipped `build/js/verbHaxe.js` evaluator. It keeps verb's production
NURBS evaluation (`Eval.rationalSurfaceDerivatives`) and adaptive
triangulation (`AdaptiveRefinementNode`, `MeshData`) and requires no Haxe
rebuild, no workers and no npm packages.

## Model

A **chart** bundles

| field         | meaning |
|---------------|---------|
| `surface`     | `verb.core.NurbsSurfaceData`, positive weights, no singularities; the parameter domain need not be the unit square |
| `orientation` | `+1` or `-1`, correcting the base normal direction |
| `map`         | `(u,v) -> { point:[m0,m1], jacobian:[[dm0/du,dm0/dv],[dm1/du,dm1/dv]] }`, a smooth map from local parameters to the shared material coordinates; nonlinear scaling, axis swaps and reversals are allowed, singular jacobians are not |

A **height field** is `(m0,m1) -> { value, gradient:[dh/dm0,dh/dm1] }`: the
scalar height and its two partials in material coordinates.

The displaced surface is

```
P(u,v) = S(u,v) + s * h(m(u,v)) * N(u,v)
```

with `S` the base surface, `N` its unit normal and `s` the orientation flag.
Tangents are exact analytic derivatives: the height gradient is pulled back
through the map jacobian (`h_u = grad h . m_u`, `h_v = grad h . m_v`) and the
normal derivatives `N_u`, `N_v` come from the base surface's second-order
rational derivatives. The oriented unit normal is
`s * normalize(P_u x P_v)`, so reparameterized charts of one physical surface
produce identical geometry and normals. Zero height reproduces the base
geometry exactly; constant height yields the exact offset-surface normal.

## API

```js
const api = require('./src/js/displaced-surface.cjs');

const chart = api.createChart({ surface, orientation: 1, map });
const r = api.evaluate(chart, field, u, v);
// -> { point, du, dv, normal, degen, uv }

const result = api.tessellate(charts, field, options, seams);
// -> { mesh, chartOfPoint, seams, stats }
```

`evaluate` returns the displaced point, both local parametric tangent
derivatives and the oriented unit normal.

`tessellate` adaptively refines every chart through a
`DisplacedRefinementNode` (a subclass of verb's `AdaptiveRefinementNode`
whose evaluation, caching and split criteria run on the displaced surface)
and returns a combined `verb.core.MeshData` (`faces`, `points`, `normals`,
`uvs`). `chartOfPoint[i]` gives the chart that emitted point `i`; UVs and
analytic normals stay per chart and are never averaged across a seam.
`stats` reports `evaluations`, `nodes`, `faces`, `points`.

### Options

| option           | default | meaning |
|------------------|---------|---------|
| `normTol`        | `0.025` | normal-error split tolerance (squared normal difference, verb semantics) |
| `posTol`         | `0.01`  | position-error split tolerance: max allowed deviation of the displaced center/edge midpoints from the bilinear corner interpolation |
| `minDepth`       | `0`     | forced refinement depth |
| `maxDepth`       | `10`    | maximum refinement depth |
| `minDivsU`/`minDivsV` | `1` | minimum initial grid divisions (raised to the control net size) |
| `maxEvaluations` | `200000`| finite subdivision budget; exhaustion throws `SubdivisionBudgetError` (`code: 'SUBDIVISION_BUDGET_EXHAUSTED'`) and no partial mesh is published |
| `seamTolerance`  | `1e-8`  | maximum allowed pointwise gap between the two sides of a declared seam at the adopted edge stations |

### Seams

A seam declaration joins two chart edges along one physical edge:

```js
{ chartA: 0, edgeA: 1, chartB: 1, edgeB: 0, reversed: false }
```

Edges are numbered `0: v=vmin, 1: u=umax, 2: v=vmax, 3: u=umin` and carry a
canonical parameter `t` in `[0,1]` along the domain boundary; `reversed`
states that the two sides run in opposite directions (`tB = 1 - tA`). The two
charts may use different parameter densities and reversed directions.

During generation both sides are sampled at the **same physical edge
stations** (the union of both charts' refined boundary partitions), while
their interiors refine independently. Compatibility is verified at exactly
those adopted stations; a mismatch larger than `seamTolerance` throws
`IncompatibleSeamError`. Each side keeps its own render vertices (duplicated,
never merged or averaged), the positions agree pointwise, and
`result.seams[i].pairs` returns the corresponding vertex index pairs.
Charts that are merely nearby but not declared adjacent are never merged.

### Errors

Degenerate, non-finite and incompatible inputs are rejected:

* `createChart`: invalid knot/control-point relations, non-positive weights,
  degenerate parameter domain, orientation other than `+-1`, non-function map.
* `evaluate` / tessellation evaluations: non-finite parameters, parameters
  outside the domain, non-finite or singular map jacobians, non-finite height
  values or gradients.
* `tessellate`: malformed options, out-of-range seam chart/edge indices,
  self-gluing or doubly declared edges, incompatible seam edges, and
  subdivision-budget exhaustion (all before any mesh is returned).

### Chart construction utilities

`swapSurfaceAxes`, `flipSurfaceU`, `flipSurfaceV`, `rescaleSurfaceU`,
`rescaleSurfaceV` are exact NURBS reparameterizations (axis swap, reversal,
affine density change) useful for building multi-chart representations of one
physical surface; `verb.eval.Divide.surfaceSplit` splits a patch at a
non-knot parameter.

## Example

```
node examples/displacement.cjs <output-dir> [--norm-tol=f] [--pos-tol=f] \
     [--max-depth=n] [--width=n] [--height=n]
```

writes `surface.obj` (positions, per-chart UVs, analytic normals, faces with
normal references) and `shading.ppm` (Blinn-Phong shading from the analytic
normals) for a rational bump whose two charts meet along a nonlinear
parameter seam; the specular highlight crosses the seam smoothly.

## Tests

```
bash task_support/run.sh target
```

runs the `Displacement`, `Seams` and `Refinement` groups in
`tests/target.cjs`, the example output check, and the original verb baseline.
Test-side independent references may use finite differences; production code
never does.

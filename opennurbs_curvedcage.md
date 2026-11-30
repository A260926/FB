# ON_CurvedCageBinding

`ON_CurvedCageBinding` (declared in `opennurbs_curvedcage.h`, implemented in
`opennurbs_curvedcage.cpp`) lets you keep editing one render mesh with a
sequence of curved control cages.  It binds the mesh to a **rest** Bezier
volume once, then every `Apply` deforms the mesh from the stored rest data
with a **target** cage of the same orders.

## When to use it

Use a binding when you want to keep sculpting a mesh by moving a cubic (or
lower degree) Bezier cage, without first embedding the model in a
parallelepiped and restarting the deformation each time.

The rest cage must be a three dimensional, non rational tensor product
Bezier volume with degree 1 to 3 on every axis.  It may shear, bend and fold
locally.  The mesh must be made of non degenerate triangles.  Vertices use
double precision positions and may carry per-vertex normals, UVs and colors,
including duplicated positions along render seams.

## Binding

```cpp
#include "opennurbs_curvedcage.h"

ON_CurvedCageBinding binding;
ON_CurvedCageBinding::Options options;   // max_boxes, residual_tolerance, parameter_tolerance

ON_CurvedCageBinding::Status status =
    binding.Bind(rest_cage, mesh, options);
```

`Bind` solves, for every mesh vertex position `p`, the inverse problem
`F_rest(q) = p` over the whole parameter cube `[0,1]^3`.  It only succeeds
when every vertex has exactly one non singular interior preimage.  The
result is reported as:

| Status              | Meaning                                                        |
|---------------------|----------------------------------------------------------------|
| `Success`           | every vertex has one unique non singular interior preimage     |
| `NoPreimage`        | a vertex position is not in the image of the rest cage         |
| `MultiplePreimages` | a vertex position has two or more distinct preimages           |
| `Singular`          | the only preimage found has a singular differential            |
| `Undetermined`      | the work budget or numerical range did not settle the question |
| `InvalidInput`      | bad cage, mesh or options                                      |

Exhausting `max_boxes` never reports `NoPreimage` or `Success`; it reports
`Undetermined`.  A failed `Bind` leaves the previous binding untouched.

The search is not a local Newton solve dressed up as a global proof.  It
uses conservative interval bounds of the volume and of its Jacobian to
exclude whole sub-boxes, and it certifies a single root in a sub-box with
the interval Krawczyk operator (existence via `K(X) ⊂ X`, uniqueness via the
strict contraction bound `||I - C·J(X)|| < 1`).  Roots that lie exactly on an
internal subdivision face are deduplicated, and two genuinely distinct roots
are never merged.  Cases that cannot be certified are reported as
`Undetermined`.

After a successful bind the certified parameters are available per vertex:

```cpp
ON_3dPoint q;
if (binding.Parameter(vertex_index, q)) { /* rest parameter of that vertex */ }
```

## Applying a target cage

```cpp
ON_Mesh deformed;
if (binding.Apply(target_cage, deformed)) { /* independent deformed mesh */ }
```

`Apply` evaluates the target cage at the stored rest parameters.  Every
`Apply` starts from the stored rest data, so applying different targets does
not accumulate error and never searches for parameters again.

The local linearization is `J = DF_target(q) · DF_rest(q)^{-1}`.  When the
rest mesh has vertex normals, they are updated with
`normalize(cofactor(J) · n_rest)`, which preserves the surface orientation
and allows an overall reflection of the target cage.  When the rest mesh has
no vertex normals the output also has none.

The output mesh keeps the original triangle indices, UVs, colors and
per-vertex attribute identity (render seams are not welded).  Only the
positions and normals change; single and double precision vertices are both
updated, face normals are rebuilt, and stale spatial-tree, topology and
bounding-box caches are cleared.

`Apply` fails, leaving `output` unchanged, when the target has different
orders, the corresponding differential is singular, or a result is not
finite.

## Ownership

A binding owns copies of the rest cage and mesh data.  The caller may modify
or destroy the original objects after a successful `Bind` without affecting
later `Apply` calls.

## Numerical contract

Precision is defined in normalized coordinates: the origin is the center of
the rest control point bounding box, and the unit is the longest edge `S`
clamped to `[1e-3, 1e3]`.  Within the supported range, the round-trip and
parameter error are at most `1e-8` and `1e-7`, the position error is at most
`2e-5·S`, and the unit normal error is at most `2e-5`.  Parameter
classification is invariant under rigid motion and uniform scaling that stay
inside the supported numerical range.  Inputs that are too close to
degenerate or outside the supported range may be reported as `Undetermined`.

## Example

`examples/curvedcage_demo.cpp` is a small, self contained program:

```
curvedcage_demo output.3dm
```

It binds the fixed rest cage and mesh from `task_support/cage_fixture.h`,
applies the fixed target cage, and writes the resulting mesh to the given
`.3dm` file (version 80).

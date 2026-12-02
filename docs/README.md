# tinynurbs

[![Build Status](https://travis-ci.com/pradeep-pyro/tinynurbs.svg?branch=master)](https://travis-ci.com/pradeep-pyro/tinynurbs)

This is a lightweight header-only C++14 library for Non-Uniform Rational B-Spline curves and surfaces. The API is simple to use and the code is readable while being efficient.

Some of the main features include:

- Supports non-rational and rational curves and surfaces of any order
- Evaluate point and derivatives of any order
- Knot insertion, splitting without affecting the original shape
- Wavefront OBJ format I/O

The library is under development.

## Dependencies

- [glm] (version 0.9.9 where PR #584 is merged is required since tinynurbs uses the `glm::vec<dim, T>` type)
- C++14 compliant compiler

## Usage

The entire API consists of free functions named `curve*` and `surface*` which accept a `Curve` / `RationalCurve` and `Surface` / `RationalSurface` object, respectively.
Some example usage is given below.

Create a non-rational planar curve:
```cpp
tinynurbs::Curve<float> crv; // Planar curve using float32
crv.control_points = {glm::vec3(-1, 0, 0), // std::vector of 3D points
                      glm::vec3(0, 1, 0),
                      glm::vec3(1, 0, 0)
                     };
crv.knots = {0, 0, 0, 1, 1, 1}; // std::vector of floats
crv.degree = 2;
```

Check if created curve is valid:
```cpp
if (!tinynurbs::curveIsValid(crv)) {
    // check if degree, knots and control points are configured as per
    // #knots == #control points + degree + 1
}
```

Evaluate point and tangent on curve:
```cpp
glm::vec3 pt = tinynurbs::curvePoint(crv, 0.f);
// Outputs a point [-1, 0]
glm::vec3 tgt = tinynurbs::curveTangent(crv, 0.5f);
// Outputs a vector [1, 0]
```

Insert a single knot at u=0.25 and double knot at u=0.75:
```cpp
crv = tinynurbs::curveKnotInsert(crv, 0.25);
crv = tinynurbs::curveKnotInsert(crv, 0.75, 2);
```
Left: original curve, Right: after knot insertion

![curve knotinsert](curve-knot-insert.png)

Write the curve to an OBJ file:
```cpp
tinynurbs::curveSaveOBJ("output_curve.obj", crv);
```
creates a file with the following contents:
```
v -1 0 0 1
v -0.75 0.5 0 1
v 0 1.25 0 1
v 0.5 0.75 0 1
v 0.75 0.5 0 1
v 1 0 0 1
cstype bspline
deg 2
curv 0 1 1 2 3 4 5 6
parm u 0 0 0 0.25 0.75 0.75 1 1 1
end
```

Create a rational surface shaped like a hemisphere:

```cpp
tinynurbs::RationalSurface<float> srf;
srf.degree_u = 3;
srf.degree_v = 3;
srf.knots_u = {0, 0, 0, 0, 1, 1, 1, 1};
srf.knots_v = {0, 0, 0, 0, 1, 1, 1, 1};

// 2D array of control points using tinynurbs::array2<T> container
// Example from geometrictools.com/Documentation/NURBSCircleSphere.pdf
srf.control_points = {4, 4, 
                      {glm::vec3(0, 0, 1), glm::vec3(0, 0, 1), glm::vec3(0, 0, 1), glm::vec3(0, 0, 1),
                       glm::vec3(2, 0, 1), glm::vec3(2, 4, 1),  glm::vec3(-2, 4, 1),  glm::vec3(-2, 0, 1),
                       glm::vec3(2, 0, -1), glm::vec3(2, 4, -1), glm::vec3(-2, 4, -1), glm::vec3(-2, 0, -1),
                       glm::vec3(0, 0, -1), glm::vec3(0, 0, -1), glm::vec3(0, 0, -1), glm::vec3(0, 0, -1)
                      }
                     };
srf.weights = {4, 4,
               {1,       1.f/3.f, 1.f/3.f, 1,
               1.f/3.f, 1.f/9.f, 1.f/9.f, 1.f/3.f,
               1.f/3.f, 1.f/9.f, 1.f/9.f, 1.f/3.f,
               1,       1.f/3.f, 1.f/3.f, 1
               }
              };
```

Split the surface into two along v=0.25:
```cpp
tinynurbs::RationalSurface<float> left, right;
std::tie(left, right) = tinynurbs::surfaceSplitV(srf, 0.25);
```
Left: original surface, Right: after splitting

![split surface](split-surface.png)

Write the surface to an OBJ file:
```cpp
tinynurbs::surfaceSaveOBJ("output_surface.obj", srf);
```
creates a file with the following contents:
```
v 0 0 1 1
v 2 0 1 0.333333
v 2 0 -1 0.333333
v 0 0 -1 1
v 0 0 1 0.333333
v 2 4 1 0.111111
v 2 4 -1 0.111111
v 0 0 -1 0.333333
v 0 0 1 0.333333
v -2 4 1 0.111111
v -2 4 -1 0.111111
v 0 0 -1 0.333333
v 0 0 1 1
v -2 0 1 0.333333
v -2 0 -1 0.333333
v 0 0 -1 1
cstype rat bspline
deg 3 3
surf 0 1 0 1 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16
parm u 0 0 0 0 1 1 1 1
parm v 0 0 0 0 1 1 1 1
end
```

## Principal curvature lines

`tinynurbs` can evaluate the principal curvatures/directions of a rational
surface and trace its principal curvature lines. Everything is computed from
the point and the first and second derivatives of the surface itself (no
triangulation or sampled grid is involved), and the tracer advances on the
surface's tangent plane with steps measured as actual spatial arc length. The
two parameter axes may have different scales; the step length and the tolerance
are both spatial distances, so a trace is independent of how the (u, v) domain
is scaled.

The trace is scoped to a single surface (all samples come from that surface).

```cpp
#include <tinynurbs/tinynurbs.h>

// Curvatures and directions at one parameter value.
tinynurbs::PrincipalCurvatureData<double> pc =
    tinynurbs::surfacePrincipalCurvatures(srf, 0.4, 0.6);
// pc.k1, pc.k2        signed principal curvatures, ordered k1 >= k2
// pc.direction1/2     unit spatial principal directions
// pc.umbilic          true when the two curvatures coincide (repeated root)

// Trace one principal curvature line starting at (u, v):
//   - branch: PrincipalCurvatureBranch::Larger  (k1, algebraically larger)
//             PrincipalCurvatureBranch::Smaller (k2, algebraically smaller)
//   - direction_hint: spatial vector; used only to choose the sign of the
//     initial tangent. Later the sign is tracked by continuity, so the curve
//     never reverses just because an eigenvector changed sign.
//   - length: requested spatial arc length.
//   - options: spatial step length, spatial tolerance, umbilic tolerance.
tinynurbs::CurvatureLineTraceOptions<double> options;
options.step_length = 0.2;  // spatial arc length attempted per step
options.tolerance = 1e-6;   // spatial distance tolerance
tinynurbs::CurvatureLineTraceResult<double> trace =
    tinynurbs::surfaceTracePrincipalCurvatureLine(
        srf, 0.4, 0.6, tinynurbs::PrincipalCurvatureBranch::Larger,
        glm::dvec3(1, 0, 0), 2.0, options);

for (const auto &sample : trace.samples) {
    // sample.u, sample.v      parameter point inside the clamped domain
    // sample.point            surface point evaluated from the same surface
    // sample.k1, sample.k2    both principal curvatures at that sample
    // sample.arc_length       spatial arc length from the start
}

switch (trace.reason) {
case tinynurbs::CurvatureLineStopReason::Completed:
    // requested spatial length reached
    break;
case tinynurbs::CurvatureLineStopReason::RepeatedRoot:
    // umbilic point: the two curvature line families are indistinguishable
    break;
case tinynurbs::CurvatureLineStopReason::DegenerateParametrization:
    // vanishing/parallel first derivatives (singular parameterization)
    break;
case tinynurbs::CurvatureLineStopReason::DomainBoundary:
    // reached the boundary of the clamped parameter domain; the stop point
    // is still inside the domain
    break;
case tinynurbs::CurvatureLineStopReason::DerivativeDiscontinuity:
    // crossing an interior knot exposed a jump in the point/first/second
    // derivative data (the surface is not smooth enough to continue)
    break;
case tinynurbs::CurvatureLineStopReason::InvalidInput:
case tinynurbs::CurvatureLineStopReason::MaxSteps:
    break;
}
```

Notes:

- Interior knots are handled per side: the point and the first/second
  derivative data (hence the tangent plane, principal directions and
  curvatures) are evaluated on both sides of the knot. A continuous crossing
  continues the trace; a jump in the first or second derivative stops it with
  `DerivativeDiscontinuity`. A knot where the curvature becomes umbilic stops
  with `RepeatedRoot`.
- The "larger" branch is the algebraically larger signed curvature. Ordering
  is analytic (the discriminant is solved directly), so it is preserved even
  when the two curvatures are close but still distinguishable - the branch is
  never chosen by comparing UV components of a direction.
- Steps are subdivided until the local position error is below the spatial
  tolerance; the reported `arc_length` values are the true spatial lengths.

## Primary Reference

- "The NURBS Book," Les Piegl and Wayne Tiller, Springer-Verlag, 1995.

[glm]: https://github.com/g-truc/glm

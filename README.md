TinySpline
========

![CI](https://github.com/msteinbeck/tinyspline/actions/workflows/ci.yml/badge.svg)
![Security](https://github.com/msteinbeck/tinyspline/actions/workflows/codeql-analysis.yml/badge.svg)

TinySpline is a small, yet powerful library for interpolating, transforming,
and querying arbitrary NURBS, B-Splines, and Bézier curves. The core of the
library is written in ANSI C (C89) with a C++ wrapper for an object-oriented
programming model. Based on the C++ wrapper, auto-generated bindings for C#, D,
Go, Java, Javascript, Lua, Octave, PHP, Python, R, and Ruby are provided.

### Table of Contents

- [License](#license)
- [Features](#features)
- [Installation](#installation)
  * [Pre-built Binaries](#pre-built-binaries)
  * [Compiling From Source](#compiling-from-source)
- [Getting Started](#getting-started)
- [Spline Intersections](#spline-intersections)
- [Documentation](#documentation)
- [Publications](#publications)
- [Theoretical Backgrounds](#theoretical-backgrounds)

### License
MIT License - see the LICENSE file in the source distribution.

### Features

- Object-oriented programming model
- B-Splines of any degree and dimensionality
- Spline interpolation
  - Cubic natural
  - Centripetal Catmull–Rom
- Evaluation
  - Knots
  - Sampling (multiple knots at once)
  - Equidistant points
  - Components (find y for given x)
- Reparametrization by arc length
  - Mapping length <--> knot
- Knot insertion (refinement)
- Sub-spline extraction
- Bézier curve decomposition
  - (also known as subdivision)
- Derivative
- Degree elevation
- Computation of rotation minimizing frames
- Morphing
- Spline/spline intersection (isolated points, coincident segments, and
  conservative pending boxes)
- Serialization (JSON)
- Vector math

### Installation

#### Pre-built Binaries

Releases can be downloaded from the
[releases](https://github.com/msteinbeck/tinyspline/releases) page. In
addition, the following package manager are supported:

Conan (C/C++):  
https://conan.io/center/tinyspline

NuGet (C#):
```xml
<PackageReference Include="tinyspline" Version="0.6.0.1" />
```

Go:
```bash
go get github.com/tinyspline/go@v0.6.0
```

Luarocks (Lua):
```bash
luarocks install --server=https://tinyspline.github.io/lua tinyspline
```

Maven (Java):
```xml
<dependency>
   <groupId>org.tinyspline</groupId>
   <artifactId>tinyspline</artifactId>
   <version>0.6.0-1</version>
</dependency>
```

PyPI (Python):
```bash
python -m pip install tinyspline
```

RubyGems (Ruby):
```bash
gem install tinyspline
```

#### Compiling From Source

See [BUILD.md](BUILD.md).

### Getting Started

A variety of examples (tests) can be found in the [test](test)
subdirectory.

The following listing shows a Python example:

```python
from tinyspline import *
import matplotlib.pyplot as plt

spline = BSpline.interpolate_cubic_natural(
  [
     100, -100, # P1
    -100,  200, # P2
     100,  400, # P3
     400,  300, # P4
     700,  500  # P5
  ], 2) # <- dimensionality of the points

# Draw spline as polyline.
points = spline.sample(100)
x = points[0::2]
y = points[1::2]
plt.plot(x, y)

# Draw point at knot 0.3.
vec2 = spline.eval(0.3).result_vec2()
plt.plot(vec2.x, vec2.y, 'ro')

# Draw tangent at knot 0.7.
pos = spline(0.7).result_vec2() # operator () -> eval
der = spline.derive()(0.7).result_vec2().normalize() * 200
s = pos - der
t = pos + der
plt.plot([s.x, t.x], [s.y, t.y])

# Draw 15 normals with equidistant distribution.
knots = spline.equidistant_knot_seq(15)
frames = spline.compute_rmf(knots)
for i in range(frames.size()):
    pos = frames.at(i).position
    nor = pos + frames.at(i).normal * 20
    # You can also fetch the tangent and binormal:
    #     frames.at(i).tangent
    #     frames.at(i).binormal
    plt.plot([pos.x, nor.x], [pos.y, nor.y], 'g')

plt.show()
```
Result:

![Getting Started](res/getting_started.png)

### Spline Intersections

TinySpline can compute the intersections of two non-rational clamped
B-Splines of degree one to three. Both splines must have the same
dimensionality, either two or three. The query is available as
`ts_bspline_intersect` in the C interface (declared in
`tinyspline_intersect.h`) and as `tinyspline::BSpline::intersect` in the
C++ interface, which returns an owning `tinyspline::IntersectionResult`.

```c
tsIntersectionResult result = ts_intersection_result_init();
tsStatus status;
if (ts_bspline_intersect(&rail0, &rail1,
                         /* spatial tolerance */  1e-7,
                         /* u0 tolerance */        1e-7,
                         /* u1 tolerance */        1e-7,
                         /* box budget */          100000,
                         &result, &status)) {
    /* invalid input */
}
if (!result.complete) {
    /* The budget was exhausted or a degenerate region could not be
     * resolved; result.pending contains the unresolved parameter boxes. */
}
for (size_t i = 0; i < result.num_points; i++) {
    tsIntersectionPoint *p = &result.points[i];
    /* p->u0 / p->u1 are original parameters, p->position is 3D
     * (z = 0 for 2D splines). */
}
ts_intersection_result_free(&result);
```

The C++ example below produces the same result and additionally exposes the
overlap intervals and the pending boxes:

```cpp
tinyspline::BSpline rail0, rail1;   // two 3D splines
tinyspline::IntersectionResult r =
    rail0.intersect(rail1, 1e-7, 1e-7, 1e-7, 100000);
std::cout << r.toString() << std::endl;  // points, overlaps, pending
```

The result has three kinds of data:

- **Isolated points** (`points`): each entry stores a small parameter
  interval on both original parameter axes, a representative parameter pair
  `(u0, u1)`, the intersection position, and the indices of the original
  non-zero knot intervals (`span0`, `span1`). Both sides evaluate to
  positions that are at most the spatial tolerance apart; the parameter
  intervals are no wider than the corresponding parameter tolerance.
- **Coincident segments** (`overlaps`): each entry describes the maximal
  corresponding parameter segment `[u0_min, u0_max]` on a pair of original
  intervals and the affine correspondence `u1 = a * u0 + b` (or
  `u1 = alpha * t + beta` locally). The slope `a` may be negative; the
  parameter values at the two segment endpoints are stored explicitly
  (`u1_at_u0_min`, `u1_at_u0_max`), so the traversal direction is visible
  even when `a < 0`.
- **Pending boxes** (`pending`): the parameter boxes that could not be
  excluded or resolved. They are present only if `complete` is false.

Parameters always refer to the *original* knot domains. A decomposing
Bézier segment never leaks its local `[0, 1]` parameter into the result.

#### Implementation notes

The parameter domain of each spline is split into maximal non-zero knot
intervals. Each interval is a single polynomial piece and is cached in the
power basis in a local parameter `t ∈ [0, 1]`. For every pair of pieces:

1. **Affine coincidence.** The power-basis coefficients are compared. The
   two pieces coincide exactly under `u1 = alpha * t + beta` iff there is
   an `alpha` (and matching `beta`) such that all coefficients transform
   identically. This detects the same non-degenerate polynomial arc after
   affine reparametrization, reversal, local truncation, knot insertion, or
   exact degree elevation. The check compares *all* coefficients, not just
   endpoints, midpoints, or tangents, so merely parallel curves within the
   tolerance are never absorbed. An exact overlap is reported as an
   interval; isolated points that do not lie on the affine correspondence
   (for instance the two non-diagonal parameter pairs of a self-intersecting
   cubic compared with itself) are computed from the analytic
   self-intersection of the common cubic polynomial and reported
   separately.
2. **Exclusion.** A conservative oriented-box test bounds the curve pieces
   over the parameter interval by the Taylor expansion of the power-basis
   polynomial. If a direction is found in which the projections of the two
   pieces are farther apart than the spatial tolerance, the pair cannot
   contain an intersection and is discarded. This is an exact exclusion
   bound, not a sampling heuristic.
3. **Algebraic solve.** Otherwise, the two component equations are
   combined into the resultant with respect to the second parameter. Its
   real roots are isolated by a derivative-based subdivision, which also
   recovers multiple roots (tangential contacts). For each root the common
   parameter on the other curve is recovered from the component equations
   and the candidate is verified in full space (including the third
   coordinate for 3D splines). Only genuine zeros of the component
   difference are accepted; a small local distance is never used as proof
   that an intersection exists.

`complete` is true only if every parameter region has either been excluded
by a conservative bound or is represented by one of the returned entities.
If the work-box budget is exhausted, or if a degenerate or non-affinely
coincident region cannot be resolved within numerical precision, the
remaining parameter boxes are returned as `pending`, `complete` is false,
and the `reason` field explains why. An incomplete result is never a
successful report of "no intersection". A constant whole piece can be
rejected explicitly; a zero-velocity point is never used as a divisor.

### Documentation

The latest Doxygen documentation can be found at:
https://msteinbeck.github.io/tinyspline/

The documentation of the C interface
(https://msteinbeck.github.io/tinyspline/tinyspline_8h.html) is quite
extensive and also serves as an entry point for the C++ interface
documentation (as well as the documentation for the bindings created
from the C++ interface).

### Publications

If you use TinySpline in your research, please cite it as below.

```
@INPROCEEDINGS{Steinbeck:SANER:21,
  author =       {Steinbeck, Marcel and Koschke, Rainer},
  booktitle =    {2021 IEEE International Conference on Software
                  Analysis, Evolution and Reengineering (SANER)},
  title =        {TinySpline: A Small, yet Powerful Library for
                  Interpolating, Transforming, and Querying NURBS,
                  B-Splines, and Bézier Curves},
  year =         {2021},
  pages =        {572-576},
  doi =          {10.1109/SANER50967.2021.00068}
}
```

Other publications:

```
@INPROCEEDINGS{Steinbeck:VISSOFT:22,
  author =       {Steinbeck, Marcel and Koschke, Rainer},
  booktitle =    {2022 Working Conference on Software Visualization
                  (VISSOFT)},
  title =        {Edge Animation in Software Visualization},
  year =         {2022},
  pages =        {63-74},
  doi =          {10.1109/VISSOFT55257.2022.00015}
}
```

### Theoretical Backgrounds
[[1]](http://www.cs.mtu.edu/~shene/COURSES/cs3621/NOTES/spline/B-spline/bspline-curve.html)
is a very good starting point for B-Splines.

[[2]](http://www.cs.mtu.edu/~shene/COURSES/cs3621/NOTES/spline/B-spline/de-Boor.html)
explains De Boor's Algorithm and gives some pseudo code.

[[3]](http://www.codeproject.com/Articles/996281/NURBS-curve-made-easy)
provides a good overview of NURBS with some mathematical background.

[[4]](http://www.cs.mtu.edu/~shene/COURSES/cs3621/NOTES/spline/NURBS/NURBS-def.html)
is useful if you want to use NURBS in TinySpline.


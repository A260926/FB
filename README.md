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
- Double-spline intersection (isolated points, coincident arcs, pending
  boxes)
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

### Documentation

The latest Doxygen documentation can be found at:
https://msteinbeck.github.io/tinyspline/

The documentation of the C interface
(https://msteinbeck.github.io/tinyspline/tinyspline_8h.html) is quite
extensive and also serves as an entry point for the C++ interface
documentation (as well as the documentation for the bindings created
from the C++ interface).

### Intersecting Two Splines

`tinyspline_intersect.h` adds a double-spline intersection query for
non-rational, clamped B-splines of degree 1 to 3 and dimension 2 or 3
(double precision). Given two curves `a` and `b`, `ts_bspline_intersect`
(or the C++ method `BSpline::intersect`) returns three kinds of results:

- **Isolated intersections** (`tsIntersection`): transverse crossings,
  tangencies (no sign change required), and fold-back points where the
  same location is reached through different parameter pairs. Each entry
  stores a small parameter interval on both original knot axes, a
  representative parameter pair, the three-dimensional location (the
  third component is zero for 2D splines), and the lower index of the
  original non-zero knot interval on each axis. A parameter pair is only
  accepted when the two back-substituted locations are within the
  spatial tolerance, so a close approach or a local distance minimum by
  itself never produces a hit. De-duplication is done on the parameter
  pair, never on the spatial point.
- **Coincident arcs** (`tsCoincidence`): maximal segments on which the
  two curve restrictions are the same polynomial arc under the affine
  reparametrization `v = alpha * u + beta` (`alpha` may be negative).
  Coincidence is established by an exact polynomial-identity test after
  an affine substitution, not by sampling, so parallel but distinct
  curves are never absorbed. Isolated points lying on the affine
  correspondence are reported through the overlap rather than as
  isolated entries; an additional crossing outside the correspondence is
  still reported separately.
- **Pending boxes** (`tsPendingBox`): parameter regions that could
  neither be excluded nor fully classified. The result is complete only
  when the whole parameter domain has been classified; otherwise the
  pending boxes cover every solution not already reported. An
  incomplete result is a normal, valid answer and must not be mistaken
  for an empty intersection.

How the query works:

1. **Bézier decomposition and parameter bookkeeping.** Each spline is
   decomposed into one Bézier segment per original non-zero knot
   interval. Every segment keeps its original knot range, so all
   reported parameters lie on the spline's own knot domain rather than
   on a segment-local `[0, 1]`.
2. **Conservative exclusion.** Every pair of segments is enclosed in the
   axis-aligned bounding box of its Bézier control points (the convex
   hull property). If the per-component gap between two boxes exceeds the
   spatial tolerance, the pair cannot intersect and is discarded without
   solving.
3. **Local algebraic solving.** Each remaining box is solved on its
   local `[0, 1]^2` parameter domain. Two coordinate equations are
   eliminated through their Sylvester resultant; the resultant is
   evaluated numerically at Chebyshev nodes and reconstructed as a
   polynomial through a Vandermonde solve. Its real roots are isolated
   with a Sturm sequence and refined by bisection, which handles multiple
   roots and boundary roots robustly. Edge roots cover solutions on the
   box boundary, and for an identical-curve self-intersection the trivial
   `(t - s)` factor is divided out so the diagonal coincidence and the
   off-diagonal self-intersections are both recovered. Every algebraic
   seed is polished with Newton iterations and then verified by
   back-substitution against the spatial tolerance.
4. **Stopping conditions.** Subdivision continues until every box is
   excluded, contains a classified solution, reaches the parameter
   tolerances, or hits the double-precision floor. If the working-box
   budget is exhausted, or precision cannot separate two candidates, the
   remaining boxes are returned as pending with a machine-readable reason
   (`TS_INTERSECTION_BUDGET_EXHAUSTED` or
   `TS_INTERSECTION_PRECISION_LIMIT`).

The result object owns all of its arrays; it never references the input
splines' knots or control points, so the inputs can be released
immediately after the call. On invalid input the query returns an error
and leaves any pre-existing result untouched; on success (complete or
pending) the previous result is replaced atomically.

```cpp
tinyspline::BSpline a = /* ... */;
tinyspline::BSpline b = /* ... */;

tinyspline::Intersections r =
    a.intersect(b,
                1e-7,  // spatial tolerance
                1e-7,  // parameter tolerance on a's axis
                1e-7,  // parameter tolerance on b's axis
                1000000);  // working-box budget

if (!r.complete()) {
    // Inspect r.pending() instead of assuming "no intersection".
}
for (const auto &hit : r.isolated()) {
    // hit.u, hit.v are original knot-domain parameters.
}
for (const auto &arc : r.overlaps()) {
    // v = arc.alpha * u + arc.beta over [uFirst, uLast].
}
```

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


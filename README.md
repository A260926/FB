# `ln` The 3D Line Art Engine

`ln` is a vector-based 3D renderer written in Go. It is used to produce 2D
vector graphics (think SVGs) depicting 3D scenes.

*The output of an OpenGL pipeline is a rastered image. The output of `ln` is
a set of 2D vector paths.*

![Examples](http://i.imgur.com/HY2Fg2t.png)

## Motivation

I created this so I could plot 3D drawings with my
[Makeblock XY Plotter](http://www.makeblock.cc/xy-plotter-robot-kit/).

Here's one of my drawings from the plotter...

![Example](http://i.imgur.com/NbgpUhQ.jpg)

## Installation

	go get github.com/fogleman/ln/ln

## Features

- Primitives
	- Sphere
	- Cube
	- Triangle
	- Cylinder
	- 3D Functions
- Triangle Meshes
	- OBJ & STL
- Vector-based "Texturing"
- CSG (Constructive Solid Geometry) Operations
	- Intersection
	- Difference
	- Union
- Output to PNG or SVG

## How it Works

To understand how `ln` works, it's useful to start with the `Shape` interface:

```go
type Shape interface {
	Paths() Paths
	Intersect(Ray) Hit
	Contains(Vector, float64) bool
	BoundingBox() Box
	Compile()
}
```

Each shape must provide some `Paths` which are 3D polylines on the surface
of the solid. Ultimately anything drawn in the final image is based on these
paths. These paths can be anything. For a sphere they could be lat/lng grid
lines, a triangulated-looking surface, dots on the surface, etc. This is what
we call vector-based texturing. Each built-in `Shape` ships with a default
`Paths` function (e.g. a `Cube` simply draws the outline of a cube) but you
can easily provide your own.

Each shape must also provide an `Intersect` method that lets the engine test
for ray-solid intersection. This is how the engine knows what is visible to the
camera and what is hidden.

All of the `Paths` are chopped up to some granularity and each point is tested
by shooting a ray toward the camera. If there is no intersection, that point is
visible. If there is an intersection, it is hidden and will not be rendered.

The visible points are then transformed into 2D space using transformation
matrices. The result can then be rendered as PNG or SVG.

The `Contains` method is only needed for CSG (Constructive Solid Geometry)
operations.

## Hello World: A Single Cube

### The Code

```go
package main

import "github.com/fogleman/ln/ln"

func main() {
	// create a scene and add a single cube
	scene := ln.Scene{}
	scene.Add(ln.NewCube(ln.Vector{-1, -1, -1}, ln.Vector{1, 1, 1}))

	// define camera parameters
	eye := ln.Vector{4, 3, 2}    // camera position
	center := ln.Vector{0, 0, 0} // camera looks at
	up := ln.Vector{0, 0, 1}     // up direction

	// define rendering parameters
	width := 1024.0  // rendered width
	height := 1024.0 // rendered height
	fovy := 50.0     // vertical field of view, degrees
	znear := 0.1     // near z plane
	zfar := 10.0     // far z plane
	step := 0.01     // how finely to chop the paths for visibility testing

	// compute 2D paths that depict the 3D scene
	paths := scene.Render(eye, center, up, width, height, fovy, znear, zfar, step)

	// render the paths in an image
	paths.WriteToPNG("out.png", width, height)

	// save the paths as an svg
	paths.WriteToSVG("out.svg", width, height)
}
```

### The Output

![Cube](http://i.imgur.com/d2dGrOJ.png)

## Custom Texturing

Suppose we want to draw cubes with vertical stripes on their sides, as
shown in the skyscrapers example above. We can just define a new type
and override the `Paths()` function.

```go
type StripedCube struct {
	ln.Cube
	Stripes int
}

func (c *StripedCube) Paths() ln.Paths {
	var paths ln.Paths
	x1, y1, z1 := c.Min.X, c.Min.Y, c.Min.Z
	x2, y2, z2 := c.Max.X, c.Max.Y, c.Max.Z
	for i := 0; i <= c.Stripes; i++ {
		p := float64(i) / float64(c.Stripes)
		x := x1 + (x2-x1)*p
		y := y1 + (y2-y1)*p
		paths = append(paths, ln.Path{{x, y1, z1}, {x, y1, z2}})
		paths = append(paths, ln.Path{{x, y2, z1}, {x, y2, z2}})
		paths = append(paths, ln.Path{{x1, y, z1}, {x1, y, z2}})
		paths = append(paths, ln.Path{{x2, y, z1}, {x2, y, z2}})
	}
	return paths
}
```

Now `StripedCube` instances can be added to the scene.

## Constructive Solid Geometry (CSG)

You can easily construct complex solids using Intersection, Difference, Union.

```go
shape := ln.NewDifference(
	ln.NewIntersection(
		ln.NewSphere(ln.Vector{}, 1),
		ln.NewCube(ln.Vector{-0.8, -0.8, -0.8}, ln.Vector{0.8, 0.8, 0.8}),
	),
	ln.NewCylinder(0.4, -2, 2),
	ln.NewTransformedShape(ln.NewCylinder(0.4, -2, 2), ln.Rotate(ln.Vector{1, 0, 0}, ln.Radians(90))),
	ln.NewTransformedShape(ln.NewCylinder(0.4, -2, 2), ln.Rotate(ln.Vector{0, 1, 0}, ln.Radians(90))),
)
```

This is `(Sphere & Cube) - (Cylinder | Cylinder | Cylinder)`.

Unfortunately, it's difficult to compute the joint formed at the boundaries of these combined shapes, so sufficient texturing is needed on the original solids for a decent result.

![Example](http://i.imgur.com/gk8UtVK.gif)

## Four-Direction Field Strokes

`ln.NewFieldSurface` traces pen strokes along a *four-direction field* defined
on a triangle mesh, instead of drawing the triangle edges. Each face supplies
three complex coefficients; at barycentric position `b` the field is
`z = b0*c0 + b1*c1 + b2*c2`, and the four candidate stroke tangents have frame
angles `(arg z + 2*pi*k)/4`. The engine picks the branch nearest the initial
direction, then *lifts* that branch continuously, so a stroke does not jump by
90 degrees when the argument of `z` crosses `+pi` or `-pi`.

At a folded shared edge the incoming direction is carried across by unfolding
the two faces about the edge (never by projecting into a world plane or by
snapping to the nearest triangle), and the neighbouring face's branch is then
chosen nearest the transported direction. `Shape` uses the snapshot mesh for
occlusion and the trace paths for line geometry, so the strokes render through
the normal `Scene` while the original triangle mesh hides them.

### Field and gauge conventions

- `frames[f]` is the unit first tangent of face `f`; the second axis is
  `normal.Cross(first)`. Rotating a face's first axis by `phi` and multiplying
  all of its coefficients by `exp(-4*i*phi)` leaves every world-space result
  unchanged.
- The field is interpolated linearly in barycentric coordinates. Its low-field
  region is where `|z| <= MinMagnitude`; a trace stops (`singular`) the first
  time it reaches that region, including a tangential touch.
- Vertices are welded only by exact coordinate equality. Distinct sheets that
  merely lie close together stay separate.

### Tracing

```go
surface, err := ln.NewFieldSurface(mesh, frames, corners)
tr, err := surface.Trace(
	ln.FieldPoint{Face: 0, Bary: [3]float64{0.2, 0.5, 0.3}},
	ln.Vector{0, 1, 0}, // initial world direction, used only to choose the branch
	ln.TraceOptions{
		Length:       1.5,  // requested world arc length
		Tolerance:    1e-8, // integration error target
		MaxStep:      0.1,  // largest trial step in world length
		MinMagnitude: 1e-6, // low-field threshold
		MaxSteps:     20000, // all trials, including rejected ones
	},
)
scene := &ln.Scene{}
scene.Add(surface.Shape([]ln.FieldTrace{tr}))
```

`FieldTrace.Stop` is one of:

- `complete` — reached the requested length.
- `boundary` — reached an open edge of the surface.
- `singular` — reached a region with `|z| <= MinMagnitude`.
- `ambiguous` — reached a vertex, grazed an edge, or faced an exact branch tie.
- `budget` — ran out of `MaxSteps` trials.

Geometric stops and budget exhaustion return the valid accumulated prefix; a
malformed request (bad options, non-finite data, a start outside its face)
returns an error and an empty result. Each entry of `FieldTrace.Segments`
records one source face, its two barycentric endpoints and its world
arclength; `FieldTrace.Path` contains the world polyline with each crossing
point stored once.

### Example

```
go run ./examples/field_strokes out.svg
```

The example builds a folded multi-face strip, traces three distinct seeds and
renders them through the normal `Scene` alongside a separate blocker cube,
writing actual SVG polylines. Run `bash task_support/run.sh target` to execute
the field tests, the fixed API consumer, this example and the older rendering
baseline.

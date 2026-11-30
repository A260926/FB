// Command field_strokes traces three strokes along a folded multi-face
// four-direction field and renders them through the normal ln.Scene.
//
// Usage:
//
//	go run ./examples/field_strokes out.svg
//
// The first argument is the SVG file to write. The scene contains the traced
// strokes (with the source mesh as occluder) plus a separate blocker cube.
package main

import (
	"fmt"
	"os"

	"github.com/fogleman/ln/ln"
)

func main() {
	if len(os.Args) != 2 {
		fmt.Fprintln(os.Stderr, "usage: field_strokes <output.svg>")
		os.Exit(2)
	}
	out := os.Args[1]

	mesh, frames, corners := buildFoldedModel()
	surface, err := ln.NewFieldSurface(mesh, frames, corners)
	if err != nil {
		fmt.Fprintln(os.Stderr, "field surface:", err)
		os.Exit(1)
	}

	// Three distinct seeds, each walking into the fold. The field on both
	// faces is the same gauge (constant z=1), so the strokes cross the shared
	// edge and bend with the folded surface.
	type seed struct {
		start ln.FieldPoint
		dir   ln.Vector
		len   float64
	}
	seeds := []seed{
		{ln.FieldPoint{Face: 0, Bary: [3]float64{0.20, 0.50, 0.30}}, ln.Vector{0, -1, 0}, 1.7},
		{ln.FieldPoint{Face: 0, Bary: [3]float64{0.40, 0.35, 0.25}}, ln.Vector{0, -1, 0}, 1.7},
		{ln.FieldPoint{Face: 0, Bary: [3]float64{0.60, 0.25, 0.15}}, ln.Vector{0, -1, 0}, 1.7},
	}
	opts := ln.TraceOptions{
		Length:       0,
		Tolerance:    1e-8,
		MaxStep:      0.08,
		MinMagnitude: 1e-8,
		MaxSteps:     200000,
	}

	var traces []ln.FieldTrace
	for i, s := range seeds {
		opts.Length = s.len
		tr, err := surface.Trace(s.start, s.dir, opts)
		if err != nil {
			fmt.Fprintf(os.Stderr, "seed %d: %v\n", i, err)
			os.Exit(1)
		}
		faces := map[int]bool{}
		for _, seg := range tr.Segments {
			faces[seg.Face] = true
		}
		fmt.Printf("SEED %d stop=%s distance=%.4f segments=%d faces=%d\n", i, tr.Stop, tr.Distance, len(tr.Segments), len(faces))
		traces = append(traces, tr)
	}

	strokeShape := surface.Shape(traces)

	// A separate blocker sits between the camera and the strokes, so some of
	// the strokes are hidden by real occlusion rather than only by the mesh.
	blocker := ln.NewCube(ln.Vector{2.05, 1.4, 2.6}, ln.Vector{2.75, 2.1, 3.3})

	scene := &ln.Scene{}
	scene.Add(strokeShape)
	scene.Add(blocker)

	eye := ln.Vector{3.2, 3.4, 3.6}
	center := ln.Vector{1.0, 0.0, 0.45}
	up := ln.Vector{0, 0, 1}
	width, height := 900.0, 900.0
	paths := scene.Render(eye, center, up, width, height, 52, 0.1, 50, 0.01)
	if err := paths.WriteToSVG(out, width, height); err != nil {
		fmt.Fprintln(os.Stderr, "write svg:", err)
		os.Exit(1)
	}

	worldPaths := 0
	for _, tr := range traces {
		if len(tr.Path) >= 2 {
			worldPaths++
		}
	}
	fmt.Printf("FIELD_STROKES_OK world=%d projected=%d\n", worldPaths, len(paths))
}

// buildFoldedModel returns a folded multi-face strip (two folded quadrants,
// each split into triangles) with per-face tangent frames and coefficients.
// The field is the constant z=1 on every face, so the four sampled directions
// coincide with the face frame axes.
func buildFoldedModel() (*ln.Mesh, []ln.Vector, [][3]complex128) {
	// Vertices of a folded strip: an upper flat sheet in z=0 and a lower sheet
	// folded 90 degrees about the shared x axis.
	v00 := ln.Vector{0, 0, 0}
	v10 := ln.Vector{2, 0, 0}
	v20 := ln.Vector{4, 0, 0}
	v01 := ln.Vector{0, 2, 0}
	v11 := ln.Vector{2, 2, 0}
	v21 := ln.Vector{4, 2, 0}
	// Folded-down row: rotate the +y row about the x axis into -y and +z.
	v0f := ln.Vector{0, -2, 2}
	v1f := ln.Vector{2, -2, 2}
	v2f := ln.Vector{4, -2, 2}
	// And a final flat row below the fold to make a longer strip.
	v0g := ln.Vector{0, -4, 2}
	v1g := ln.Vector{2, -4, 2}
	v2g := ln.Vector{4, -4, 2}

	// Upper sheet triangles (winding +z).
	upper := [][3]ln.Vector{
		{v00, v10, v11}, {v00, v11, v01},
		{v10, v20, v21}, {v10, v21, v11},
	}
	// Fold triangles share the edges v00-v10 and v10-v20.
	fold := [][3]ln.Vector{
		{v10, v00, v0f}, {v10, v0f, v1f},
		{v20, v10, v1f}, {v20, v1f, v2f},
	}
	// Lower flat sheet continues from the fold.
	lower := [][3]ln.Vector{
		{v1f, v0f, v0g}, {v1f, v0g, v1g},
		{v2f, v1f, v1g}, {v2f, v1g, v2g},
	}

	var tris []*ln.Triangle
	for _, group := range [][][3]ln.Vector{upper, fold, lower} {
		for _, t := range group {
			tris = append(tris, ln.NewTriangle(t[0], t[1], t[2]))
		}
	}
	mesh := ln.NewMesh(tris)

	frames := make([]ln.Vector, len(mesh.Triangles))
	corners := make([][3]complex128, len(mesh.Triangles))
	for i, t := range mesh.Triangles {
		// First tangent: normalize the first edge, projected into the plane.
		first := t.V2.Sub(t.V1).Normalize()
		// Remove any component along the normal for numerical safety.
		n := t.V2.Sub(t.V1).Cross(t.V3.Sub(t.V1)).Normalize()
		first = first.Sub(n.MulScalar(first.Dot(n))).Normalize()
		frames[i] = first
		corners[i] = [3]complex128{1, 1, 1}
	}
	return mesh, frames, corners
}

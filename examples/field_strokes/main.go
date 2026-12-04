// Command field_strokes traces four-direction field strokes over a folded
// triangle strip and writes the rendered SVG.
//
// Usage:
//
//	go run ./examples/field_strokes out.svg
//
// It prints FIELD_STROKES_OK with the world and projected path counts.
package main

import (
	"fmt"
	"math"
	"os"

	"github.com/fogleman/ln/ln"
)

func main() {
	if len(os.Args) != 2 {
		fmt.Fprintln(os.Stderr, "usage: field_strokes <output.svg>")
		os.Exit(2)
	}
	svgPath := os.Args[1]

	// Folded strip: four triangles sharing welded edges. The faces alternate
	// slope so the field must be transported across folds.
	v := [][3]ln.Vector{
		{{0, 0, 0}, {2, 0, 0}, {1, 1, 0}},
		{{0, 0, 0}, {1, 1, 0}, {1, 2, 0.6}},
		{{1, 1, 0}, {2, 0, 0}, {3, 1, 0.3}},
		{{1, 1, 0}, {3, 1, 0.3}, {1, 2, 0.6}},
	}
	var tris []*ln.Triangle
	var frames []ln.Vector
	var coefs [][3]complex128
	for i, t := range v {
		tris = append(tris, ln.NewTriangle(t[0], t[1], t[2]))
		// First tangent: along the first edge.
		first := t[1].Sub(t[0]).Normalize()
		frames = append(frames, first)
		// A smooth-looking field: rotate the coefficient around the face so
		// neighbouring faces disagree by a quarter turn.
		phase := complex(math.Cos(float64(i)*0.7), math.Sin(float64(i)*0.7))
		coefs = append(coefs, [3]complex128{
			phase, phase * complex(1, 0.6), phase * complex(0.3, 1),
		})
	}
	mesh := ln.NewMesh(tris)
	surface, err := ln.NewFieldSurface(mesh, frames, coefs)
	if err != nil {
		fmt.Fprintln(os.Stderr, "field surface:", err)
		os.Exit(1)
	}

	opts := ln.TraceOptions{
		Length:       1.4,
		Tolerance:    1e-8,
		MaxStep:      0.15,
		MinMagnitude: 1e-3,
		MaxSteps:     20000,
	}
	seeds := []struct {
		start ln.FieldPoint
		dir   ln.Vector
	}{
		{ln.FieldPoint{Face: 0, Bary: [3]float64{0.5, 0.25, 0.25}}, ln.Vector{0.5, -1, 0}},
		{ln.FieldPoint{Face: 1, Bary: [3]float64{0.2, 0.5, 0.3}}, ln.Vector{0.2, 1, 0.2}},
		{ln.FieldPoint{Face: 2, Bary: [3]float64{0.4, 0.4, 0.2}}, ln.Vector{-0.6, 0.4, 0}},
	}
	var traces []ln.FieldTrace
	for i, sd := range seeds {
		tr, err := surface.Trace(sd.start, sd.dir, opts)
		if err != nil {
			fmt.Fprintf(os.Stderr, "trace %d: %v\n", i, err)
			os.Exit(1)
		}
		fmt.Printf("STROKE %d stop=%s distance=%.6f segments=%d\n", i, tr.Stop, tr.Distance, len(tr.Segments))
		traces = append(traces, tr)
	}

	shape := surface.Shape(traces)
	scene := &ln.Scene{}
	scene.Add(shape)
	// Original triangle mesh for occlusion.
	scene.Add(mesh)
	// A separate blocker in front of one part of the strip: the strokes are
	// actually hidden behind it in the rendered output.
	scene.Add(ln.NewCube(ln.Vector{2.5, -2, 1.5}, ln.Vector{3.6, 3, 3}))

	eye := ln.Vector{1.5, -6, 7}
	center := ln.Vector{1.4, 0.8, 0.4}
	up := ln.Vector{0, 0, 1}
	const width, height = 900.0, 700.0
	paths := scene.Render(eye, center, up, width, height, 42, 0.1, 100, 0.02)
	worldPaths := len(shape.Paths())
	if err := paths.WriteToSVG(svgPath, width, height); err != nil {
		fmt.Fprintln(os.Stderr, "write svg:", err)
		os.Exit(1)
	}
	fmt.Printf("FIELD_STROKES_OK world=%d projected=%d\n", worldPaths, len(paths))
}

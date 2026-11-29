package main

import (
	"fmt"
	"strings"

	"github.com/fogleman/ln/ln"
)

func main() {
	a, b, c, d := ln.Vector{}, ln.Vector{X: 1}, ln.Vector{X: 1, Y: 1}, ln.Vector{Y: 1}
	flat := ln.NewMesh([]*ln.Triangle{ln.NewTriangle(a, b, c), ln.NewTriangle(a, c, d)})
	if len(flat.Paths()) != 6 {
		panic("mesh no longer exposes all six input triangle edges")
	}
	s := &ln.Scene{}
	s.Add(ln.NewCube(ln.Vector{X: -1, Y: -1, Z: -1}, ln.Vector{X: 1, Y: 1, Z: 1}))
	p := s.Render(ln.Vector{X: 3, Y: 4, Z: 3}, ln.Vector{}, ln.Vector{Z: 1}, 128, 96, 45, 0.1, 100, 0.05)
	if len(p) == 0 || !strings.Contains(p.ToSVG(128, 96), "polyline") {
		panic("production scene emitted no SVG polylines")
	}
	fmt.Println("BASELINE production-render=1 svg-polyline=1")
}

package app

import (
	"fmt"
	"math"
	"strings"
)

// ExportResult is the POST /export payload. Points are the true contour P at
// every grid angle; SVG is a standalone document drawing the same closed
// contour. The grid is fixed-step sampling with knots unioned in; it is not a
// chord-error-certified approximation.
type ExportResult struct {
	Version int          `json:"version"`
	Points  [][2]float64 `json:"points"`
	SVG     string       `json:"svg"`
}

// ExportContour builds the grid, evaluates P at each point and renders the
// closed SVG.
func ExportContour(m *Model, version int, step float64) ExportResult {
	grid := AngleGrid(step, &m.Project)
	pts := make([][2]float64, 0, len(grid))
	for _, t := range grid {
		g := m.EvaluateAt(t)
		pts = append(pts, g.Profile)
	}
	return ExportResult{Version: version, Points: pts, SVG: RenderContourSVG(pts)}
}

// RenderContourSVG renders a standalone SVG with one closed path expressing
// exactly the supplied profile points. Math coordinates use y up; the SVG
// flips y so the cam is drawn in its conventional orientation.
func RenderContourSVG(pts [][2]float64) string {
	if len(pts) == 0 {
		return `<svg xmlns="http://www.w3.org/2000/svg"></svg>`
	}
	minX, maxX := math.Inf(1), math.Inf(-1)
	minY, maxY := math.Inf(1), math.Inf(-1)
	for _, p := range pts {
		minX = math.Min(minX, p[0])
		maxX = math.Max(maxX, p[0])
		minY = math.Min(minY, p[1])
		maxY = math.Max(maxY, p[1])
	}
	pad := math.Max(1.0, math.Max(maxX-minX, maxY-minY)*0.04)
	minX -= pad
	maxX += pad
	minY -= pad
	maxY += pad
	w := maxX - minX
	h := maxY - minY
	px := 900.0
	py := px * h / w

	var b strings.Builder
	b.WriteString(`<svg xmlns="http://www.w3.org/2000/svg" width="` + numF(px) + `" height="` + numF(py) +
		`" viewBox="` + numF(minX) + ` ` + numF(-maxY) + ` ` + numF(w) + ` ` + numF(h) + `">`)
	b.WriteString(`<rect x="` + numF(minX) + `" y="` + numF(-maxY) + `" width="` + numF(w) + `" height="` + numF(h) +
		`" fill="#ffffff"/>`)
	b.WriteString(`<path d="`)
	for i, p := range pts {
		// SVG y is downward: emit -p[1] inside the flipped viewBox.
		x, y := p[0], -p[1]
		if i == 0 {
			b.WriteString("M " + numF(x) + " " + numF(y))
		} else {
			b.WriteString(" L " + numF(x) + " " + numF(y))
		}
	}
	b.WriteString(" Z")
	b.WriteString(`" fill="#dbeafe" fill-opacity="0.55" stroke="#1d4ed8" stroke-width="` +
		numF(math.Max(0.02, math.Max(w, h)/900)) + `" stroke-linejoin="round"/>`)
	// Origin / cam center marker.
	b.WriteString(`<circle cx="0" cy="0" r="` + numF(math.Max(0.05, math.Max(w, h)/400)) +
		`" fill="#111827"/>`)
	b.WriteString(`</svg>`)
	return b.String()
}

func numF(v float64) string {
	return fmt.Sprintf("%.6f", v)
}

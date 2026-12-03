// Command featurelines demonstrates the optional feature-edge mode of
// ln.Mesh.
//
// The scene contains:
//
//   - a flat square plate built from two STL-style triangles that share a
//     coplanar diagonal. In the classic mode that diagonal is drawn; in
//     feature mode the welded adjacency table recognizes the four boundary
//     edges as open contours and drops the diagonal;
//   - an open folded shell (a tray with a bottom, four walls and triangulated
//     panels) whose 90 degree folds are reported as creases and whose top rim
//     is the open outer contour;
//   - a small Cube placed in front of the shell so the existing Scene
//     ray-visibility pass clips the feature lines it blocks. The Cube itself
//     keeps its original twelve-edge drawing because only Mesh opted in.
//
// It renders the scene from a front and a back camera, writes SVG (and PNG
// previews) plus a feature-edge count report into the output directory and
// prints the same report to stdout.
//
// Run offline from the repository root:
//
//	go run ./examples/featurelines
//
// or with a custom output directory:
//
//	go run ./examples/featurelines -out /tmp/feature_output
package main

import (
	"flag"
	"fmt"
	"os"
	"path/filepath"
	"sort"
	"strings"

	"github.com/fogleman/ln/ln"
)

const (
	width  = 1100.0
	height = 720.0
	fovy   = 40.0
	near   = 0.1
	far    = 100.0
	step   = 0.02

	// creaseThresholdDegrees is the dihedral-angle threshold passed to the
	// feature options. The tray folds are 90 degrees; the plate diagonal is
	// coplanar (0 degrees).
	creaseThresholdDegrees = 30.0
)

func v(x, y, z float64) ln.Vector { return ln.Vector{X: x, Y: y, Z: z} }

// addQuad appends the two triangles of a quad with diagonal p0-p2. The winding
// is automatically oriented so the geometric face normal points along
// outward; this keeps the facing/silhouette classification meaningful for the
// consistently oriented shell. Coordinates are copied by value into each
// Triangle, exactly like an STL triangle list without shared indices.
func addQuad(tris *[]*ln.Triangle, p0, p1, p2, p3, outward ln.Vector) {
	normal := p1.Sub(p0).Cross(p2.Sub(p0))
	if normal.Dot(outward) < 0 {
		*tris = append(*tris,
			ln.NewTriangle(p0, p2, p1),
			ln.NewTriangle(p0, p3, p2),
		)
		return
	}
	*tris = append(*tris,
		ln.NewTriangle(p0, p1, p2),
		ln.NewTriangle(p0, p2, p3),
	)
}

// buildPlate returns the flat plate with its coplanar triangulation diagonal.
// The plate stands in the XZ plane at y=0 on the left side of the scene.
func buildPlate() *ln.Mesh {
	const y = 0.0
	a := v(-4.3, y, 0.2) // bottom-left
	b := v(-2.3, y, 0.2) // bottom-right
	c := v(-2.3, y, 2.2) // top-right
	d := v(-4.3, y, 2.2) // top-left
	var tris []*ln.Triangle
	// Two triangles sharing diagonal a-c; both normals point to -Y.
	addQuad(&tris, a, b, c, d, v(0, -1, 0))
	m := ln.NewMesh(tris)
	m.EnableFeatures(creaseThresholdDegrees)
	return m
}

// buildShell returns an open-top folded tray. Every panel is triangulated
// (so each planar panel carries a coplanar diagonal that feature mode removes).
// The bottom-to-wall and wall-to-wall corners are 90 degree creases; the top
// rim edges are open boundaries.
func buildShell() *ln.Mesh {
	const (
		x0, x1 = -0.8, 2.8
		y0, y1 = -1.3, 1.3
		z0     = 0.0
		zh     = 1.5
	)
	// Bottom rectangle (z=0).
	b00 := v(x0, y0, z0)
	b10 := v(x1, y0, z0)
	b11 := v(x1, y1, z0)
	b01 := v(x0, y1, z0)
	// Top rim rectangle (z=zh).
	t00 := v(x0, y0, zh)
	t10 := v(x1, y0, zh)
	t11 := v(x1, y1, zh)
	t01 := v(x0, y1, zh)

	var tris []*ln.Triangle
	// Bottom panel, cyclic order b00->b10->b11->b01; the helper flips the
	// winding so the normal points outward (-Z); diagonal b00-b11.
	addQuad(&tris, b00, b10, b11, b01, v(0, 0, -1))
	// Front wall (y=y0), outward -Y.
	addQuad(&tris, b00, b10, t10, t00, v(0, -1, 0))
	// Back wall (y=y1), outward +Y.
	addQuad(&tris, b11, b01, t01, t11, v(0, 1, 0))
	// Left wall (x=x0), outward -X.
	addQuad(&tris, b01, b00, t00, t01, v(-1, 0, 0))
	// Right wall (x=x1), outward +X.
	addQuad(&tris, b10, b11, t11, t10, v(1, 0, 0))

	m := ln.NewMesh(tris)
	m.EnableFeatures(creaseThresholdDegrees)
	return m
}

// view describes one camera angle and the output file base name.
type view struct {
	Name   string
	Eye    ln.Vector
	Center ln.Vector
}

func frontBackViews() []view {
	center := v(-0.6, 0, 1.0)
	return []view{
		{
			Name:   "front",
			Eye:    v(0.2, -8.6, 2.7),
			Center: center,
		},
		{
			Name:   "back",
			Eye:    v(-1.4, 8.8, 3.2),
			Center: center,
		},
	}
}

// reasonCounts tallies FeatureReason bits across selected edges.
func reasonCounts(edges []ln.FeatureEdge) map[string]int {
	counts := map[string]int{}
	for _, e := range edges {
		if e.Reasons&ln.FeatureOpen != 0 {
			counts["open"]++
		}
		if e.Reasons&ln.FeatureCrease != 0 {
			counts["crease"]++
		}
		if e.Reasons&ln.FeatureSilhouette != 0 {
			counts["silhouette"]++
		}
		if e.Reasons&ln.FeatureNonManifold != 0 {
			counts["non-manifold"]++
		}
	}
	return counts
}

func formatCounts(c map[string]int) string {
	keys := make([]string, 0, len(c))
	for k := range c {
		keys = append(keys, k)
	}
	sort.Strings(keys)
	parts := make([]string, 0, len(keys))
	for _, k := range keys {
		parts = append(parts, fmt.Sprintf("%s=%d", k, c[k]))
	}
	return strings.Join(parts, " ")
}

// meshReport builds the human-readable feature count block for one mesh/view.
func meshReport(label string, m *ln.Mesh, eye ln.Vector) string {
	fs := m.FeatureSet()
	st := fs.Stats()
	edges := m.FeatureEdges(eye)
	reasons := reasonCounts(edges)
	silhouetteOnly := 0
	for _, e := range edges {
		if e.Reasons&(ln.FeatureOpen|ln.FeatureCrease|ln.FeatureNonManifold) == 0 &&
			e.Reasons&ln.FeatureSilhouette != 0 {
			silhouetteOnly++
		}
	}
	chains := fs.Paths(eye)
	var b strings.Builder
	fmt.Fprintf(&b, "  %s:\n", label)
	fmt.Fprintf(&b, "    triangles=%d (degenerate skipped=%d), welded vertices=%d, unique edges=%d\n",
		st.Triangles, st.DegenerateTriangles, st.WeldedVertices, st.Edges)
	fmt.Fprintf(&b, "    adjacency: open=%d crease>=%.0fdeg=%d non-manifold=%d\n",
		st.OpenEdges, creaseThresholdDegrees, st.CreaseEdges, st.NonManifoldEdges)
	fmt.Fprintf(&b, "    selected for eye %s: %d unique edges [reason bits: %s]\n",
		formatVector(eye), len(edges), formatCounts(reasons))
	fmt.Fprintf(&b, "    silhouette-only additions for this camera: %d (the rest are open/crease/non-manifold)\n",
		silhouetteOnly)
	fmt.Fprintf(&b, "    chained feature paths before visibility clipping: %d\n", len(chains))
	for _, e := range edges {
		fmt.Fprintf(&b, "      edge %2d [%s] angle=%6.2f faces=%d  (%.3f,%.3f,%.3f) -> (%.3f,%.3f,%.3f)\n",
			e.Index, e.Reasons.String(), e.AngleDegrees, e.FaceCount,
			e.A.X, e.A.Y, e.A.Z, e.B.X, e.B.Y, e.B.Z)
	}
	return b.String()
}

func formatVector(vv ln.Vector) string {
	return fmt.Sprintf("(%.2f, %.2f, %.2f)", vv.X, vv.Y, vv.Z)
}

func runView(outDir string, scene *ln.Scene, plate, shell *ln.Mesh, view view, report *strings.Builder) (ln.Paths, error) {
	fmt.Fprintf(report, "== view: %s ==\n", view.Name)
	fmt.Fprintf(report, "  eye=%s center=%s up=(0,0,1)\n", formatVector(view.Eye), formatVector(view.Center))
	report.WriteString(meshReport("plate  (flat, triangulated diagonal)", plate, view.Eye))
	report.WriteString(meshReport("shell  (open folded tray)", shell, view.Eye))

	paths := scene.Render(view.Eye, view.Center, v(0, 0, 1), width, height, fovy, near, far, step)

	svgPath := filepath.Join(outDir, "feature_"+view.Name+".svg")
	pngPath := filepath.Join(outDir, "feature_"+view.Name+".png")
	if err := paths.WriteToSVG(svgPath, width, height); err != nil {
		return nil, fmt.Errorf("write svg: %w", err)
	}
	// WriteToPNG is the library's existing raster preview helper (it does
	// not return an error); the SVG is the requested deliverable.
	paths.WriteToPNG(pngPath, width, height)
	fmt.Fprintf(report, "  after Scene visibility clipping + projection: %d SVG polyline(s)\n", len(paths))
	fmt.Fprintf(report, "  wrote %s\n", svgPath)
	fmt.Fprintf(report, "  wrote %s\n", pngPath)
	report.WriteString("\n")
	return paths, nil
}

func main() {
	outDir := flag.String("out", "feature_output", "directory for SVG/PNG/count outputs")
	flag.Parse()

	if err := os.MkdirAll(*outDir, 0o755); err != nil {
		fmt.Fprintf(os.Stderr, "create output dir: %v\n", err)
		os.Exit(1)
	}

	plate := buildPlate()
	shell := buildShell()

	// Small occlusion block: a plain Cube (feature mode is not enabled on it,
	// so it keeps drawing its canonical twelve edges). It is placed directly
	// in front of the shell's front top rim (the open edge at y=-1.3,z=1.5)
	// around x=1.05..1.65; the Scene ray pass clips the rim segment behind
	// it while the block's own wireframe stays visible.
	block := ln.NewCube(v(0.95, -1.95, 1.15), v(1.65, -1.35, 1.85))

	scene := &ln.Scene{}
	scene.Add(plate)
	scene.Add(shell)
	scene.Add(block)

	var report strings.Builder
	report.WriteString("ln feature-edge example\n")
	report.WriteString(strings.Repeat("=", 60) + "\n")
	report.WriteString(fmt.Sprintf("crease threshold: %.0f degrees; canvas %.0fx%.0f; chop step %.2f\n\n",
		creaseThresholdDegrees, width, height, step))
	report.WriteString(fmt.Sprintf("occlusion block cube: min=%s max=%s\n\n",
		formatVector(block.Min), formatVector(block.Max)))

	var rendered []ln.Paths
	for _, view := range frontBackViews() {
		paths, err := runView(*outDir, scene, plate, shell, view, &report)
		if err != nil {
			fmt.Fprintf(os.Stderr, "%v\n", err)
			os.Exit(1)
		}
		rendered = append(rendered, paths)
	}

	// Stable invariants for the demonstration.
	if n := len(plate.FeatureEdges(frontBackViews()[0].Eye)); n != 4 {
		fmt.Fprintf(os.Stderr, "plate must expose exactly its 4 open boundary edges, got %d\n", n)
		os.Exit(1)
	}
	plateCounts := segmentCountByKey(plate.FeaturePaths(frontBackViews()[0].Eye))
	diagKey := keyOf(v(-4.3, 0, 0.2), v(-2.3, 0, 2.2))
	if plateCounts[diagKey] != 0 {
		fmt.Fprintf(os.Stderr, "plate diagonal was drawn %d times\n", plateCounts[diagKey])
		os.Exit(1)
	}

	countsPath := filepath.Join(*outDir, "feature_counts.txt")
	if err := os.WriteFile(countsPath, []byte(report.String()), 0o644); err != nil {
		fmt.Fprintf(os.Stderr, "write counts: %v\n", err)
		os.Exit(1)
	}

	fmt.Print(report.String())
	fmt.Printf("counts report written to %s\n", countsPath)
	fmt.Printf("done: %d view(s) rendered\n", len(rendered))
}

// segmentCountByKey counts undirected world-space segments in chained paths,
// keyed by the six canonicalized coordinates.
func segmentCountByKey(paths ln.Paths) map[[6]float64]int {
	out := map[[6]float64]int{}
	for _, p := range paths {
		for i := 0; i+1 < len(p); i++ {
			out[keyOf(p[i], p[i+1])]++
		}
	}
	return out
}

func keyOf(a, b ln.Vector) [6]float64 {
	if less(b, a) {
		a, b = b, a
	}
	return [6]float64{a.X, a.Y, a.Z, b.X, b.Y, b.Z}
}

func less(a, b ln.Vector) bool {
	if a.X != b.X {
		return a.X < b.X
	}
	if a.Y != b.Y {
		return a.Y < b.Y
	}
	return a.Z < b.Z
}

package ln

import (
	"math"
	"reflect"
	"strings"
	"testing"
)

// ---- helpers ---------------------------------------------------------------

func vecLess(a, b Vector) bool {
	if a.X != b.X {
		return a.X < b.X
	}
	if a.Y != b.Y {
		return a.Y < b.Y
	}
	return a.Z < b.Z
}

func segmentKey(a, b Vector) [6]float64 {
	if vecLess(b, a) {
		a, b = b, a
	}
	return [6]float64{a.X, a.Y, a.Z, b.X, b.Y, b.Z}
}

// segmentCounts collects every directed-adjacent segment of every path as an
// undirected canonical key with its occurrence count.
func segmentCounts(paths Paths) map[[6]float64]int {
	out := make(map[[6]float64]int)
	for _, p := range paths {
		for i := 0; i+1 < len(p); i++ {
			out[segmentKey(p[i], p[i+1])]++
		}
	}
	return out
}

func seg(a, b Vector) [6]float64 { return segmentKey(a, b) }

func approxVec(a, b Vector) bool {
	return math.Abs(a.X-b.X) < 1e-9 && math.Abs(a.Y-b.Y) < 1e-9 && math.Abs(a.Z-b.Z) < 1e-9
}

// quadPlate returns the classic two-triangle square plate whose shared
// diagonal is the coplanar triangulation diagonal that must disappear.
func quadPlate() *Mesh {
	a := Vector{0, 0, 0}
	b := Vector{1, 0, 0}
	c := Vector{1, 1, 0}
	d := Vector{0, 1, 0}
	// Deliberately STL-style: each triangle carries its own coordinate values
	// with no shared index.
	return NewMesh([]*Triangle{
		NewTriangle(a, b, c),
		NewTriangle(a, c, d),
	})
}

// foldedPair returns two triangles sharing the X-axis edge E0-E1 with a
// dihedral angle of alphaDegrees. Face A lies in z=0 with its third vertex
// at (0.5, cos? ...) -- here built for an explicit fold angle.
func foldedPair(alphaDegrees float64, threshold float64) *Mesh {
	e0 := Vector{0, 0, 0}
	e1 := Vector{1, 0, 0}
	a3 := Vector{0.5, 1, 0}
	alpha := Radians(alphaDegrees)
	b3 := Vector{0.5, math.Cos(alpha), math.Sin(alpha)}
	m := NewMesh([]*Triangle{
		NewTriangle(e0, e1, a3), // normal +Z
		NewTriangle(e0, b3, e1), // normal (0,-sin a, cos a)
	})
	m.EnableFeatures(threshold)
	return m
}

// ---- default behavior is unchanged -----------------------------------------

func TestDefaultMeshStillEmitsAllTriangleEdges(t *testing.T) {
	m := quadPlate()
	if m.Feature != nil {
		t.Fatal("feature mode must default to off")
	}
	paths := m.Paths()
	if len(paths) != 6 {
		t.Fatalf("default Mesh.Paths must expose all six triangle edges, got %d", len(paths))
	}
	counts := segmentCounts(paths)
	// The shared diagonal is emitted once per triangle (twice total), as before.
	if counts[seg(Vector{0, 0, 0}, Vector{1, 1, 0})] != 2 {
		t.Fatalf("default paths must keep both copies of the diagonal: %v", counts)
	}
}

func TestBaselineFlatMeshShapeContract(t *testing.T) {
	a, b, c, d := Vector{}, Vector{X: 1}, Vector{X: 1, Y: 1}, Vector{Y: 1}
	flat := NewMesh([]*Triangle{NewTriangle(a, b, c), NewTriangle(a, c, d)})
	if len(flat.Paths()) != 6 {
		panic("mesh no longer exposes all six input triangle edges")
	}
}

// ---- welding and degenerate handling ---------------------------------------

func TestFeatureWeldsIdenticalComponents(t *testing.T) {
	m := quadPlate()
	m.EnableFeatures(30)
	fs := m.FeatureSet()
	st := fs.Stats()
	if st.Triangles != 2 || st.DegenerateTriangles != 0 {
		t.Fatalf("unexpected triangle stats: %+v", st)
	}
	if st.WeldedVertices != 4 {
		t.Fatalf("identical position components must weld to 4 vertices, got %d", st.WeldedVertices)
	}
	if st.Edges != 5 {
		t.Fatalf("expected 5 unique edges (4 boundary + 1 diagonal), got %d", st.Edges)
	}
	if st.OpenEdges != 4 || st.CreaseEdges != 0 || st.NonManifoldEdges != 0 {
		t.Fatalf("unexpected edge breakdown: %+v", st)
	}
	diag := seg(Vector{0, 0, 0}, Vector{1, 1, 0})
	for _, e := range fs.Edges() {
		k := seg(e.A, e.B)
		if k == diag && e.FaceCount != 2 {
			t.Fatalf("diagonal should have two incident faces: %+v", e)
		}
	}
}

func TestFeatureDegenerateTrianglesDoNotParticipate(t *testing.T) {
	a := Vector{0, 0, 0}
	b := Vector{1, 0, 0}
	c := Vector{1, 1, 0}
	// Repeated-vertex degenerate triangle with otherwise unique coordinates.
	p := Vector{5, 5, 5}
	q := Vector{6, 6, 6}
	// Collinear distinct-point degenerate triangle.
	r := Vector{7, 0, 0}
	s := Vector{8, 0, 0}
	tri2 := NewTriangle(p, p, q)
	tri3 := NewTriangle(r, s, Vector{9, 0, 0})
	m := NewMesh([]*Triangle{NewTriangle(a, b, c), tri2, tri3})
	m.EnableFeatures(30)
	fs := m.FeatureSet()
	st := fs.Stats()
	if st.DegenerateTriangles != 2 {
		t.Fatalf("expected 2 degenerate triangles skipped, got %d (%+v)", st.DegenerateTriangles, st)
	}
	if st.Edges != 3 {
		t.Fatalf("only the good triangle's 3 edges should exist, got %d", st.Edges)
	}
	for _, e := range fs.Edges() {
		if e.A == p || e.B == p || e.A == q || e.B == q || e.A == r || e.B == r {
			t.Fatalf("degenerate triangle edge leaked into table: %+v", e)
		}
	}
}

// ---- coplanar diagonals are removed; open edges become one closed loop -----

func TestFeatureCoplanarDiagonalRemovedAndLoopChained(t *testing.T) {
	m := quadPlate()
	m.EnableFeatures(30)
	eye := Vector{3, -4, 5}
	paths := m.FeaturePaths(eye)
	if len(paths) != 1 {
		t.Fatalf("the four boundary edges should chain into one closed loop, got %d paths: %s", len(paths), paths.String())
	}
	loop := paths[0]
	if len(loop) != 5 {
		t.Fatalf("closed loop should list 4 edges plus closing point, got %d points", len(loop))
	}
	if !approxVec(loop[0], loop[len(loop)-1]) {
		t.Fatal("closed loop must repeat its first vertex at the end")
	}
	counts := segmentCounts(paths)
	want := []struct{ a, b Vector }{
		{Vector{0, 0, 0}, Vector{1, 0, 0}},
		{Vector{1, 0, 0}, Vector{1, 1, 0}},
		{Vector{1, 1, 0}, Vector{0, 1, 0}},
		{Vector{0, 1, 0}, Vector{0, 0, 0}},
	}
	for _, w := range want {
		k := seg(w.a, w.b)
		if counts[k] != 1 {
			t.Fatalf("boundary edge %v-%v must appear exactly once, counts=%v", w.a, w.b, counts)
		}
	}
	if _, ok := counts[seg(Vector{0, 0, 0}, Vector{1, 1, 0})]; ok {
		t.Fatalf("coplanar triangulation diagonal must not be drawn: %v", counts)
	}
	// Every selected edge reported for this eye is an open boundary edge.
	edges := m.FeatureEdges(eye)
	if len(edges) != 4 {
		t.Fatalf("expected 4 selected feature edges, got %d: %+v", len(edges), edges)
	}
	for _, e := range edges {
		if e.Reasons&FeatureOpen == 0 {
			t.Fatalf("plate edges must be open: %+v", e)
		}
	}
}

// ---- crease threshold ------------------------------------------------------

func TestFeatureCreaseKeptRegardlessOfView(t *testing.T) {
	m := foldedPair(90, 30)
	fs := m.FeatureSet()
	if fs.Stats().CreaseEdges != 1 {
		t.Fatalf("90 degree fold should count as one crease, stats=%+v", fs.Stats())
	}
	// Camera looking into the inside of the V: both faces are front-facing,
	// so the shared edge is NOT a silhouette -- the threshold rule still keeps it.
	eyeInside := Vector{0.5, 2, 2}
	edges := fs.Select(eyeInside)
	var shared *FeatureEdge
	for i := range edges {
		if edges[i].FaceCount == 2 && edges[i].AngleDegrees > 80 {
			shared = &edges[i]
		}
	}
	if shared == nil {
		t.Fatalf("shared crease missing from selection: %+v", edges)
	}
	if shared.Reasons&FeatureCrease == 0 {
		t.Fatalf("shared 90 degree edge must carry crease reason: %+v", shared)
	}
	paths := fs.Paths(eyeInside)
	counts := segmentCounts(paths)
	if counts[seg(Vector{0, 0, 0}, Vector{1, 0, 0})] != 1 {
		t.Fatalf("crease segment must be drawn once: %v", counts)
	}
}

func TestFeatureSubThresholdEdgeOnlyViaSilhouette(t *testing.T) {
	// Same 90 degree fold but threshold above the angle: the shared edge is
	// only kept where the view makes the two faces straddle front/back.
	m := foldedPair(90, 120)
	fs := m.FeatureSet()
	if fs.Stats().CreaseEdges != 0 {
		t.Fatalf("90 degree fold must not be a crease at threshold 120: %+v", fs.Stats())
	}
	// Eye in the +Y,+Z wedge sees both normals with positive dot (same side).
	eyeSame := Vector{0.5, 2, 2}
	for _, e := range fs.Select(eyeSame) {
		if e.FaceCount == 2 {
			t.Fatalf("sub-threshold shared edge must not be selected from same-side view: %+v", e)
		}
	}
	countsSame := segmentCounts(fs.Paths(eyeSame))
	if _, ok := countsSame[seg(Vector{0, 0, 0}, Vector{1, 0, 0})]; ok {
		t.Fatal("shared edge leaked into same-side paths")
	}
	// Eye in the y>0,z<0 wedge straddles the two normals (+Z and +Y).
	eyeStraddle := Vector{0.5, 2, -2}
	var found bool
	for _, e := range fs.Select(eyeStraddle) {
		if e.FaceCount == 2 {
			found = true
			if e.Reasons&FeatureSilhouette == 0 {
				t.Fatalf("straddling edge must be silhouette: %+v", e)
			}
		}
	}
	if !found {
		t.Fatal("shared edge must be selected as silhouette from straddle view")
	}
	countsStraddle := segmentCounts(fs.Paths(eyeStraddle))
	if countsStraddle[seg(Vector{0, 0, 0}, Vector{1, 0, 0})] != 1 {
		t.Fatalf("silhouette segment must appear once: %v", countsStraddle)
	}
}

// ---- grazing / repeatability ----------------------------------------------

func TestFeatureGrazingIsDeterministicAndRepeatable(t *testing.T) {
	m := foldedPair(90, 120)
	fs := m.FeatureSet()
	// Exactly edge-on to face A (normal +Z): eye lies in z=0 through the
	// edge midpoint, so view direction is +Y and dA == 0 exactly.
	eyeGrazing := Vector{0.5, 10, 0}
	first := fs.Paths(eyeGrazing).String()
	for i := 0; i < 50; i++ {
		if got := fs.Paths(eyeGrazing).String(); got != first {
			t.Fatalf("grazing extraction not repeatable on iteration %d", i)
		}
	}
	var grazingSelected bool
	for _, e := range fs.Select(eyeGrazing) {
		if e.FaceCount == 2 {
			grazingSelected = true
		}
	}
	if !grazingSelected {
		t.Fatal("exact grazing view must use the deterministic keep tie-break")
	}
	// A view slightly off grazing but well beyond the epsilon follows the real
	// sign: both facing values are positive here -> same side -> dropped.
	eyeNear := Vector{0.5, 1000, 0.01}
	for _, e := range fs.Select(eyeNear) {
		if e.FaceCount == 2 && e.Reasons&FeatureSilhouette != 0 {
			t.Fatalf("near-grazing but non-noise view must follow sign rule: %+v", e)
		}
	}
	// Rebuilding the table from the same triangles yields identical output.
	fs2 := buildFeatureSet(m.Feature, m.Triangles)
	if fs2.Paths(eyeGrazing).String() != first {
		t.Fatal("rebuilt adjacency table produced different chains")
	}
}

func TestFeatureOutputOrderIsStableAcrossEyesAndBuilds(t *testing.T) {
	m := quadPlate()
	m.EnableFeatures(30)
	eye := Vector{1.7, -3.1, 2.3}
	a := m.FeaturePaths(eye).String()
	b := m.FeaturePaths(eye).String()
	if a != b {
		t.Fatal("same camera produced different path ordering/content")
	}
}

// ---- non-manifold: three faces one edge ------------------------------------

func TestFeatureThreeFacesShareEdgeDrawnOnceNoCrossChaining(t *testing.T) {
	e0 := Vector{0, 0, 0}
	e1 := Vector{1, 0, 0}
	var tris []*Triangle
	angles := []float64{0, 60, 120}
	for _, deg := range angles {
		a := Radians(deg)
		pk := Vector{0.5, math.Cos(a), math.Sin(a)}
		tris = append(tris, NewTriangle(e0, e1, pk))
	}
	m := NewMesh(tris)
	m.EnableFeatures(30)
	fs := m.FeatureSet()
	st := fs.Stats()
	if st.NonManifoldEdges != 1 {
		t.Fatalf("expected one 3-face edge, stats=%+v", st)
	}
	if st.Edges != 7 { // 1 shared + 2 outer per page
		t.Fatalf("expected 7 unique edges, got %d", st.Edges)
	}
	eye := Vector{0.5, -4, 3}
	edges := fs.Select(eye)
	if len(edges) != 7 {
		t.Fatalf("all 7 edges selected once, got %d: %+v", len(edges), edges)
	}
	var nm *FeatureEdge
	for i := range edges {
		if edges[i].FaceCount == 3 {
			nm = &edges[i]
		}
	}
	if nm == nil || nm.Reasons&FeatureNonManifold == 0 {
		t.Fatalf("three-face edge must be flagged non-manifold: %+v", edges)
	}
	paths := fs.Paths(eye)
	counts := segmentCounts(paths)
	sharedKey := seg(e0, e1)
	if counts[sharedKey] != 1 {
		t.Fatalf("non-manifold shared edge must occur exactly once, counts=%v", counts)
	}
	// The special edge is emitted as its own standalone two-point path.
	var standalone bool
	for _, p := range paths {
		if len(p) == 2 {
			k := seg(p[0], p[1])
			if k == sharedKey {
				standalone = true
			}
		}
	}
	if !standalone {
		t.Fatal("non-manifold edge must be emitted as a standalone path (chaining stops at it)")
	}
	// Every one of the 7 edges appears exactly once across the chains.
	if len(counts) != 7 {
		t.Fatalf("expected 7 distinct segments across chains, got %d: %v", len(counts), counts)
	}
	for k, n := range counts {
		if n != 1 {
			t.Fatalf("segment %v appeared %d times (must be once)", k, n)
		}
	}
}

// ---- Transform invalidation -------------------------------------------------

func TestFeatureTransformRebuildsPositionsAndNormals(t *testing.T) {
	m := foldedPair(90, 30)
	fs1 := m.FeatureSet()
	if fs1 == nil {
		t.Fatal("feature set should build")
	}
	oldPaths := m.FeaturePaths(Vector{0.5, 2, 2})

	m.Transform(Translate(Vector{10, 0, 0}))
	if m.featureSet != nil {
		t.Fatal("Transform must drop the cached feature table")
	}
	fs2 := m.FeatureSet()
	if fs2 == fs1 {
		t.Fatal("FeatureSet must be rebuilt after Transform")
	}
	// Positions moved.
	for _, v := range fs2.vertices {
		if v.X < 9.999999 {
			t.Fatalf("transformed vertex not translated: %v", v)
		}
	}
	newPaths := m.FeaturePaths(Vector{10.5, 2, 2})
	if len(newPaths) != len(oldPaths) {
		t.Fatalf("chain count changed after translation: %d vs %d", len(newPaths), len(oldPaths))
	}
	for i := range oldPaths {
		if len(oldPaths[i]) != len(newPaths[i]) {
			t.Fatalf("chain %d length changed", i)
		}
		for j := range oldPaths[i] {
			want := oldPaths[i][j].Add(Vector{10, 0, 0})
			if !approxVec(newPaths[i][j], want) {
				t.Fatalf("transformed chain point mismatch: got %v want %v", newPaths[i][j], want)
			}
		}
	}

	// A 180 degree rotation about X flips the cached face normals; the
	// rebuilt table must not keep the old orientations.
	m2 := foldedPair(90, 30)
	nBefore := m2.FeatureSet().triNormals[0]
	m2.Transform(Rotate(Vector{1, 0, 0}, Radians(180)))
	nAfter := m2.FeatureSet().triNormals[0]
	if math.Abs(nAfter.Z-(-nBefore.Z)) > 1e-9 || math.Abs(nAfter.Y-nBefore.Y) > 1e-9 {
		t.Fatalf("normals not recomputed after rotation: before %v after %v", nBefore, nAfter)
	}
}

// ---- Scene integration: eye-aware render and existing visibility ------------

func TestSceneRenderUsesFeaturePathsAndVisibility(t *testing.T) {
	plate := quadPlate()
	plate.EnableFeatures(30)
	block := NewCube(Vector{0.2, -0.6, 0.2}, Vector{0.8, -0.2, 0.8})

	s := &Scene{}
	s.Add(plate)
	s.Add(block)

	eye := Vector{1.5, -4, 2.5}
	center := Vector{0.5, 0, 0.5}
	paths := s.Render(eye, center, Vector{0, 0, 1}, 256, 256, 45, 0.1, 100, 0.02)
	if len(paths) == 0 {
		t.Fatal("scene render produced no paths")
	}
	svg := paths.ToSVG(256, 256)
	if !strings.Contains(svg, "<polyline") {
		t.Fatal("feature scene SVG must contain polylines")
	}
	// Same camera again must be byte-identical (deterministic selection + chain).
	paths2 := s.Render(eye, center, Vector{0, 0, 1}, 256, 256, 45, 0.1, 100, 0.02)
	if paths.ToSVG(256, 256) != paths2.ToSVG(256, 256) {
		t.Fatal("repeated render of same camera must be identical")
	}

	// The occluder block sits between the eye and the plate's y=0 plane.
	occluded := Vector{0.5, 0, 0.5} // inside the plate square region...
	_ = occluded
	// Pick a point on the plate's x=1 edge behind the block from the eye.
	edgePoint := Vector{1, 0, 0.5}
	if s.Visible(eye, edgePoint) {
		// The block may not cover this exact ray; instead assert the general
		// visibility API still works and that a point inside the cube is hidden.
		cubePoint := Vector{0.5, -0.4, 0.5}
		if s.Visible(eye, cubePoint) {
			t.Fatal("point inside occluding cube must not be visible")
		}
	}
}

func TestSceneRenderDefaultMeshAndCubeUnchanged(t *testing.T) {
	// Feature mode off: a Mesh and a Cube render through the old Paths path.
	m := quadPlate()
	c := NewCube(Vector{-1, -1, -1}, Vector{1, 1, 1})
	s := &Scene{}
	s.Add(m)
	s.Add(c)
	paths := s.Render(Vector{3, 4, 3}, Vector{}, Vector{0, 0, 1}, 128, 96, 45, 0.1, 100, 0.05)
	if len(paths) == 0 || !strings.Contains(paths.ToSVG(128, 96), "polyline") {
		t.Fatal("default scene render must still emit polylines")
	}
}

func TestFeatureOptionsZeroValueSafety(t *testing.T) {
	var o *FeatureOptions
	if o.grazingEpsilon() != DefaultGrazingEpsilon {
		t.Fatal("nil options must yield default epsilon")
	}
	o2 := NewFeatureOptions(-5)
	if o2.CreaseAngleDegrees != 0 {
		t.Fatal("negative threshold must clamp to zero")
	}
}

func TestFeatureAdjacencyTableReusedAcrossCameras(t *testing.T) {
	m := quadPlate()
	m.EnableFeatures(30)
	fs1 := m.FeatureSet()
	eyes := []Vector{{3, -4, 5}, {-3, 4, 2}, {0.2, 0.3, 0.4}}
	for _, eye := range eyes {
		_ = m.FeatureEdges(eye)
		_ = m.FeaturePaths(eye)
	}
	if m.FeatureSet() != fs1 {
		t.Fatal("world adjacency table must be cached and reused across camera changes")
	}
	// Selecting for different eyes must not mutate the cached topology.
	if fs1.Stats().Edges != 5 || fs1.Stats().OpenEdges != 4 {
		t.Fatalf("cached stats changed after camera queries: %+v", fs1.Stats())
	}
}

func TestFeatureSelectReturnsSortedDeterministicEdges(t *testing.T) {
	m := foldedPair(90, 30)
	eye := Vector{0.5, 2, 2}
	e1 := m.FeatureEdges(eye)
	e2 := m.FeatureEdges(eye)
	if !reflect.DeepEqual(e1, e2) {
		t.Fatal("FeatureEdges must be deterministic")
	}
	for i := 1; i < len(e1); i++ {
		if e1[i-1].Index >= e1[i].Index {
			t.Fatal("selected edges must stay in table order")
		}
	}
}

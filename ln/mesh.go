package ln

import "math"

type Mesh struct {
	Box       Box
	Triangles []*Triangle
	Tree      *Tree

	// Feature optionally enables feature-edge extraction instead of drawing
	// every triangle edge. nil (the default) preserves the historical
	// behavior exactly. Attach options with EnableFeatures or by assigning
	// a *FeatureOptions value.
	Feature *FeatureOptions

	// featureSet is the cached world adjacency table; it is rebuilt lazily
	// and invalidated by Transform.
	featureSet *FeatureSet
}

func NewMesh(triangles []*Triangle) *Mesh {
	box := BoxForTriangles(triangles)
	return &Mesh{
		Box:       box,
		Triangles: triangles,
	}
}

// EnableFeatures turns on the optional feature-line representation with the
// given crease threshold in degrees and returns the options so callers can
// tune the grazing tolerance. The cached adjacency table (if any) is dropped.
func (m *Mesh) EnableFeatures(creaseAngleDegrees float64) *FeatureOptions {
	m.Feature = NewFeatureOptions(creaseAngleDegrees)
	m.featureSet = nil
	return m.Feature
}

// DisableFeatures restores the classic "all triangle edges" drawing and drops
// the cached feature adjacency table.
func (m *Mesh) DisableFeatures() {
	m.Feature = nil
	m.featureSet = nil
}

// FeatureSet returns the cached world-space feature adjacency table, building
// it from the current triangles on first use (or after Transform). It returns
// nil when feature mode is not enabled.
func (m *Mesh) FeatureSet() *FeatureSet {
	if m.Feature == nil {
		return nil
	}
	if m.featureSet == nil {
		m.featureSet = buildFeatureSet(m.Feature, m.Triangles)
	}
	return m.featureSet
}

// InvalidateFeatureSet drops the cached adjacency table so the next FeatureSet
// call rebuilds it from the current triangle positions and normals.
func (m *Mesh) InvalidateFeatureSet() {
	m.featureSet = nil
}

// FeatureEdges returns the selected feature edges for the given camera eye.
// It returns nil when feature mode is disabled.
func (m *Mesh) FeatureEdges(eye Vector) []FeatureEdge {
	fs := m.FeatureSet()
	if fs == nil {
		return nil
	}
	return fs.Select(eye)
}

// FeaturePaths returns the chained feature lines for the given camera eye.
// With feature mode disabled it falls back to the classic all-edge Paths.
func (m *Mesh) FeaturePaths(eye Vector) Paths {
	fs := m.FeatureSet()
	if fs == nil {
		return m.Paths()
	}
	return fs.Paths(eye)
}

// PathsForEye is the camera-aware line provider picked up by Scene.Render via
// the EyePathShape interface. When feature mode is off it is identical to
// Paths, so ordinary Meshes keep their original drawing.
func (m *Mesh) PathsForEye(eye Vector) Paths {
	if m.Feature == nil {
		return m.Paths()
	}
	return m.FeatureSet().Paths(eye)
}

func (m *Mesh) Compile() {
	if m.Tree == nil {
		shapes := make([]Shape, len(m.Triangles))
		for i, triangle := range m.Triangles {
			shapes[i] = triangle
		}
		m.Tree = NewTree(shapes)
	}
}

func (m *Mesh) BoundingBox() Box {
	return m.Box
}

func (m *Mesh) Contains(v Vector, f float64) bool {
	return false
}

func (m *Mesh) Intersect(r Ray) Hit {
	return m.Tree.Intersect(r)
}

func (m *Mesh) Paths() Paths {
	if m.Feature != nil {
		// No camera is available through the Shape interface: emit the
		// viewpoint-independent feature lines (open edges + creases).
		// Scene.Render uses PathsForEye to add per-camera silhouettes.
		return m.FeatureSet().BasePaths()
	}
	var result Paths
	for _, t := range m.Triangles {
		result = append(result, t.Paths()...)
	}
	return result
}

func (m *Mesh) UpdateBoundingBox() {
	m.Box = BoxForTriangles(m.Triangles)
}

func (m *Mesh) UnitCube() {
	m.FitInside(Box{Vector{}, Vector{1, 1, 1}}, Vector{})
	m.MoveTo(Vector{}, Vector{0.5, 0.5, 0.5})
}

func (m *Mesh) MoveTo(position, anchor Vector) {
	matrix := Translate(position.Sub(m.Box.Anchor(anchor)))
	m.Transform(matrix)
}

func (m *Mesh) FitInside(box Box, anchor Vector) {
	scale := box.Size().Div(m.BoundingBox().Size()).MinComponent()
	extra := box.Size().Sub(m.BoundingBox().Size().MulScalar(scale))
	matrix := Identity()
	matrix = matrix.Translate(m.BoundingBox().Min.MulScalar(-1))
	matrix = matrix.Scale(Vector{scale, scale, scale})
	matrix = matrix.Translate(box.Min.Add(extra.Mul(anchor)))
	m.Transform(matrix)
}

func (m *Mesh) Transform(matrix Matrix) {
	for _, t := range m.Triangles {
		t.V1 = matrix.MulPosition(t.V1)
		t.V2 = matrix.MulPosition(t.V2)
		t.V3 = matrix.MulPosition(t.V3)
		t.UpdateBoundingBox()
	}
	m.UpdateBoundingBox()
	m.Tree = nil // dirty
	// The welded adjacency table stores world positions and face normals;
	// it must not survive a transform. It is rebuilt on the next use.
	m.featureSet = nil
}

func (m *Mesh) SaveBinarySTL(path string) error {
	return SaveBinarySTL(path, m)
}

func (m *Mesh) Voxelize(size float64) []*Cube {
	z1 := m.Box.Min.Z
	z2 := m.Box.Max.Z
	set := make(map[Vector]bool)
	for z := z1; z <= z2; z += size {
		plane := Plane{Vector{0, 0, z}, Vector{0, 0, 1}}
		paths := plane.IntersectMesh(m)
		for _, path := range paths {
			for _, v := range path {
				x := math.Floor(v.X/size+0.5) * size
				y := math.Floor(v.Y/size+0.5) * size
				z := math.Floor(v.Z/size+0.5) * size
				set[Vector{x, y, z}] = true
			}
		}
	}
	var result []*Cube
	for v, _ := range set {
		cube := NewCube(v.SubScalar(size/2), v.AddScalar(size/2))
		result = append(result, cube)
	}
	return result
}

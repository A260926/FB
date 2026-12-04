package ln

import (
	"fmt"
	"math"
)

// FieldPoint identifies a position on a FieldSurface by source face and
// barycentric coordinates (b0,b1,b2) with respect to the face's three
// vertices.
type FieldPoint struct {
	Face int
	Bary [3]float64
}

// FieldSegment is one accepted piece of a traced stroke. It lies entirely in
// one source face; From and To are barycentric coordinates in that face and
// Length is the integrated world-space arc length.
type FieldSegment struct {
	Face   int
	From   [3]float64
	To     [3]float64
	Length float64
}

// TraceOptions controls a stroke integration.
type TraceOptions struct {
	Length       float64
	Tolerance    float64
	MaxStep      float64
	MinMagnitude float64
	MaxSteps     int
}

// FieldTrace is the result of tracing one stroke. Path contains the world
// endpoints of every accepted segment (each crossing point is stored once).
// Segments retains the per-face barycentric identity of those pieces.
// Distance is the sum of the segment arc lengths; Stop is one of
// "complete", "boundary", "singular", "ambiguous" or "budget".
type FieldTrace struct {
	Path     Path
	Segments []FieldSegment
	Distance float64
	Stop     string
}

// fieldFace stores the immutable snapshot of one source triangle together
// with its frame, field coefficients and welded-edge adjacency.
type fieldFace struct {
	vert   [3]int
	normal Vector
	first  Vector
	second Vector
	coef   [3]complex128

	// World-space basis used to convert a tangent direction to barycentric
	// derivatives.
	e1, e2        Vector
	g11, g12, g22 float64
	det           float64

	// For local edge k (the edge opposite corner k, traversed
	// (k+1)%3 -> (k+2)%3), neighbor is the adjoining face index or -1.
	neighbor     [3]int
	neighborEdge [3]int
	edgeVerts    [3][2]int
}

// FieldSurface is an immutable snapshot of a consistently oriented two
// manifold triangle mesh together with a per-face four-direction field.
type FieldSurface struct {
	verts []Vector
	faces []fieldFace
	box   Box

	// mesh is a private copy of the input geometry used for occlusion by
	// Shape. It is never modified by subsequent user changes to the input.
	mesh *Mesh
}

type fieldEdgeUse struct {
	face int
	edge int
	from int
	to   int
}

func finiteFloat(f float64) bool {
	return !math.IsNaN(f) && !math.IsInf(f, 0)
}

func finiteVector(v Vector) bool {
	return finiteFloat(v.X) && finiteFloat(v.Y) && finiteFloat(v.Z)
}

// NewFieldSurface validates and snapshots a triangle soup. frames[f] is the
// unit first tangent axis of face f (the second axis is faceNormal.Cross(first))
// and corners[f][k] is the complex coefficient at corner k of face f.
func NewFieldSurface(mesh *Mesh, frames []Vector, corners [][3]complex128) (*FieldSurface, error) {
	if mesh == nil {
		return nil, fmt.Errorf("field surface: nil mesh")
	}
	if len(mesh.Triangles) != len(frames) {
		return nil, fmt.Errorf("field surface: %d frames for %d triangles", len(frames), len(mesh.Triangles))
	}
	if len(mesh.Triangles) != len(corners) {
		return nil, fmt.Errorf("field surface: %d coefficient triples for %d triangles", len(corners), len(mesh.Triangles))
	}

	s := &FieldSurface{}
	// Weld by exact coordinate equality. No spatial/tolerance matching.
	weld := make(map[Vector]int)
	vertexID := func(v Vector) int {
		if id, ok := weld[v]; ok {
			return id
		}
		id := len(s.verts)
		s.verts = append(s.verts, v)
		weld[v] = id
		return id
	}

	triangles := mesh.Triangles
	s.faces = make([]fieldFace, len(triangles))
	for f, tri := range triangles {
		if tri == nil {
			return nil, fmt.Errorf("field surface: nil triangle at face %d", f)
		}
		vs := [3]Vector{tri.V1, tri.V2, tri.V3}
		for k := 0; k < 3; k++ {
			if !finiteVector(vs[k]) {
				return nil, fmt.Errorf("field surface: non-finite vertex in face %d", f)
			}
			s.faces[f].vert[k] = vertexID(vs[k])
		}
		e1 := vs[1].Sub(vs[0])
		e2 := vs[2].Sub(vs[0])
		cross := e1.Cross(e2)
		scale := math.Max(e1.LengthSquared(), math.Max(e2.LengthSquared(), vs[2].Sub(vs[1]).LengthSquared()))
		if scale == 0 {
			return nil, fmt.Errorf("field surface: degenerate face %d", f)
		}
		cl := cross.Length()
		if cl == 0 || cl <= 1e-13*scale || !finiteFloat(cl) {
			return nil, fmt.Errorf("field surface: degenerate face %d", f)
		}
		face := &s.faces[f]
		face.normal = cross.DivScalar(cl)
		face.e1 = e1
		face.e2 = e2
		face.g11 = e1.Dot(e1)
		face.g12 = e1.Dot(e2)
		face.g22 = e2.Dot(e2)
		face.det = face.g11*face.g22 - face.g12*face.g12
		if face.det <= 0 || !finiteFloat(face.det) {
			return nil, fmt.Errorf("field surface: degenerate face %d", f)
		}

		first := frames[f]
		if !finiteVector(first) {
			return nil, fmt.Errorf("field surface: non-finite frame for face %d", f)
		}
		n := first.Length()
		if math.Abs(n-1) > 1e-9 {
			return nil, fmt.Errorf("field surface: frame %d is not unit length", f)
		}
		if math.Abs(first.Dot(face.normal)) > 1e-9 {
			return nil, fmt.Errorf("field surface: frame %d is not in the face plane", f)
		}
		face.first = first
		face.second = face.normal.Cross(first)

		for k := 0; k < 3; k++ {
			c := corners[f][k]
			re, im := real(c), imag(c)
			if !finiteFloat(re) || !finiteFloat(im) {
				return nil, fmt.Errorf("field surface: non-finite coefficient in face %d", f)
			}
			face.coef[k] = c
		}
		for k := 0; k < 3; k++ {
			face.neighbor[k] = -1
			face.neighborEdge[k] = -1
		}
	}

	// Build undirected edge uses. Each face contributes its three directed
	// edges (k+1 -> k+2 in source winding order).
	edges := make(map[[2]int][]fieldEdgeUse)
	for f := range s.faces {
		face := &s.faces[f]
		for k := 0; k < 3; k++ {
			a := face.vert[(k+1)%3]
			b := face.vert[(k+2)%3]
			key := [2]int{a, b}
			if a > b {
				key = [2]int{b, a}
			}
			face.edgeVerts[k] = [2]int{a, b}
			edges[key] = append(edges[key], fieldEdgeUse{face: f, edge: k, from: a, to: b})
		}
	}
	for _, uses := range edges {
		if len(uses) > 2 {
			return nil, fmt.Errorf("field surface: non-manifold edge shared by %d faces", len(uses))
		}
		if len(uses) == 2 {
			u, v := uses[0], uses[1]
			if u.from == v.from && u.to == v.to {
				return nil, fmt.Errorf("field surface: inconsistent orientation across an edge")
			}
			s.faces[u.face].neighbor[u.edge] = v.face
			s.faces[u.face].neighborEdge[u.edge] = v.edge
			s.faces[v.face].neighbor[v.edge] = u.face
			s.faces[v.face].neighborEdge[v.edge] = u.edge
		}
	}

	// Every welded vertex must have a single connected fan of incident
	// faces. Two sheets that only touch at a point are rejected.
	incident := make(map[int][]int)
	for f := range s.faces {
		for _, id := range s.faces[f].vert {
			incident[id] = append(incident[id], f)
		}
	}
	faceAdj := make(map[int][]int)
	for _, uses := range edges {
		if len(uses) == 2 {
			u, v := uses[0], uses[1]
			faceAdj[u.face] = append(faceAdj[u.face], v.face)
			faceAdj[v.face] = append(faceAdj[v.face], u.face)
		}
	}
	for _, fs := range incident {
		if len(fs) <= 1 {
			continue
		}
		seen := make(map[int]bool, len(fs))
		stack := []int{fs[0]}
		seen[fs[0]] = true
		for len(stack) > 0 {
			cur := stack[len(stack)-1]
			stack = stack[:len(stack)-1]
			for _, nb := range faceAdj[cur] {
				if seen[nb] {
					continue
				}
				for _, other := range fs {
					if other == nb {
						seen[nb] = true
						stack = append(stack, nb)
						break
					}
				}
			}
		}
		if len(seen) != len(fs) {
			return nil, fmt.Errorf("field surface: disconnected face fan at a welded vertex")
		}
	}

	// Private copy of the geometry for Shape's occlusion queries.
	snap := make([]*Triangle, len(s.faces))
	for f := range s.faces {
		face := &s.faces[f]
		snap[f] = NewTriangle(s.verts[face.vert[0]], s.verts[face.vert[1]], s.verts[face.vert[2]])
	}
	s.mesh = NewMesh(snap)
	s.box = s.mesh.Box
	return s, nil
}

// worldPoint evaluates a barycentric position in world space.
func (s *FieldSurface) worldPoint(f int, b [3]float64) Vector {
	face := &s.faces[f]
	v0 := s.verts[face.vert[0]]
	v1 := s.verts[face.vert[1]]
	v2 := s.verts[face.vert[2]]
	return Vector{
		v0.X*b[0] + v1.X*b[1] + v2.X*b[2],
		v0.Y*b[0] + v1.Y*b[1] + v2.Y*b[2],
		v0.Z*b[0] + v1.Z*b[1] + v2.Z*b[2],
	}
}

func (s *FieldSurface) fieldValue(f int, b [3]float64) complex128 {
	c := s.faces[f].coef
	return c[0]*complex(b[0], 0) + c[1]*complex(b[1], 0) + c[2]*complex(b[2], 0)
}

// solveBaryDerivative converts a world tangent direction in face f's plane to
// derivatives of (b1,b2) with respect to world arc length.
func (s *FieldSurface) solveBaryDerivative(f int, d Vector) (float64, float64) {
	face := &s.faces[f]
	r1 := d.Dot(face.e1)
	r2 := d.Dot(face.e2)
	db1 := (face.g22*r1 - face.g12*r2) / face.det
	db2 := (face.g11*r2 - face.g12*r1) / face.det
	return db1, db2
}

// fieldFrameDirection returns the unit world direction for the given
// (unwrapped) root angle rho in face f.
func (s *FieldSurface) fieldFrameDirection(f int, rho float64) Vector {
	face := &s.faces[f]
	return face.first.MulScalar(math.Cos(rho)).Add(face.second.MulScalar(math.Sin(rho)))
}

// fieldShape is the Shape view of a set of traces. It uses the snapshot mesh
// for occlusion and the trace paths for line geometry.
type fieldShape struct {
	mesh  *Mesh
	paths Paths
}

func (s *FieldSurface) Shape(traces []FieldTrace) Shape {
	var paths Paths
	for _, tr := range traces {
		if len(tr.Path) < 2 {
			continue
		}
		p := make(Path, len(tr.Path))
		copy(p, tr.Path)
		paths = append(paths, p)
	}
	return &fieldShape{mesh: s.mesh, paths: paths}
}

func (f *fieldShape) Compile() {
	f.mesh.Compile()
}

func (f *fieldShape) BoundingBox() Box {
	return f.mesh.BoundingBox()
}

func (f *fieldShape) Contains(v Vector, tol float64) bool {
	return false
}

func (f *fieldShape) Intersect(r Ray) Hit {
	f.mesh.Compile()
	return f.mesh.Intersect(r)
}

func (f *fieldShape) Paths() Paths {
	return f.paths
}

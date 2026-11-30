package ln

import (
	"errors"
	"math"
)

// Stop reasons returned by FieldSurface.Trace.
const (
	FieldStopComplete  = "complete"
	FieldStopBoundary  = "boundary"
	FieldStopSingular  = "singular"
	FieldStopAmbiguous = "ambiguous"
	FieldStopBudget    = "budget"
)

// FieldPoint identifies a point on a source triangle by its face index and
// barycentric coordinates with respect to that triangle's three vertices.
type FieldPoint struct {
	Face int
	Bary [3]float64
}

// FieldSegment is one accepted integration segment. Face is the source
// triangle index, From and To are barycentric endpoints on that triangle and
// Length is the world-space arc length of the segment.
type FieldSegment struct {
	Face   int
	From   [3]float64
	To     [3]float64
	Length float64
}

// TraceOptions controls a single field trace.
type TraceOptions struct {
	Length       float64
	Tolerance    float64
	MaxStep      float64
	MinMagnitude float64
	MaxSteps     int
}

// FieldTrace is the result of tracing one stroke along the field.
type FieldTrace struct {
	Path     Path
	Segments []FieldSegment
	Distance float64
	Stop     string
}

// fieldFace stores the immutable per-face snapshot of the surface. pos holds
// the three vertices in local order, vid their welded vertex indices and
// first/second the orthonormal tangent frame implied by the input first axis.
type fieldFace struct {
	vid    [3]int
	pos    [3]Vector
	normal Vector
	first  Vector
	second Vector
	coeff  [3]complex128

	e1, e2              Vector
	g11, g12, g22, gdet float64

	edgeKey [3][2]int // undirected welded vertex pair for local edge i (i -> i+1)
}

type fieldEdge struct {
	verts [2]int // sorted welded vertex ids
	faces [2]int // -1 when absent
	count int
}

// FieldSurface is an immutable snapshot of a consistently oriented triangle
// mesh together with a per-face four-direction field. It is safe to retain
// after the source Mesh and coefficient arrays have been modified.
type FieldSurface struct {
	verts []Vector
	faces []fieldFace
	edges map[[2]int]*fieldEdge
	box   Box
	tris  []*Triangle // snapshot used for occlusion
	tree  *Tree
}

func fieldFinite(v float64) bool {
	return !math.IsNaN(v) && !math.IsInf(v, 0)
}

func fieldFiniteVector(v Vector) bool {
	return fieldFinite(v.X) && fieldFinite(v.Y) && fieldFinite(v.Z)
}

func fieldFiniteComplex(z complex128) bool {
	return fieldFinite(real(z)) && fieldFinite(imag(z))
}

func fieldSortedEdge(a, b int) [2]int {
	if a <= b {
		return [2]int{a, b}
	}
	return [2]int{b, a}
}

// NewFieldSurface validates and snapshots mesh, frames and corners.
func NewFieldSurface(mesh *Mesh, frames []Vector, corners [][3]complex128) (*FieldSurface, error) {
	if mesh == nil || len(mesh.Triangles) == 0 {
		return nil, errors.New("field surface: empty mesh")
	}
	n := len(mesh.Triangles)
	if len(frames) != n {
		return nil, errors.New("field surface: frames count does not match triangles")
	}
	if len(corners) != n {
		return nil, errors.New("field surface: corners count does not match triangles")
	}

	s := &FieldSurface{
		edges: make(map[[2]int]*fieldEdge),
	}
	vidmap := make(map[Vector]int)
	getVid := func(v Vector) (int, error) {
		if !fieldFiniteVector(v) {
			return 0, errors.New("field surface: non-finite vertex")
		}
		if id, ok := vidmap[v]; ok {
			return id, nil
		}
		id := len(s.verts)
		s.verts = append(s.verts, v)
		vidmap[v] = id
		return id, nil
	}

	directed := make(map[[2]int]int)
	s.faces = make([]fieldFace, n)
	for f := 0; f < n; f++ {
		t := mesh.Triangles[f]
		if t == nil {
			return nil, errors.New("field surface: nil triangle")
		}
		vs := [3]Vector{t.V1, t.V2, t.V3}
		var ids [3]int
		for k := 0; k < 3; k++ {
			id, err := getVid(vs[k])
			if err != nil {
				return nil, err
			}
			ids[k] = id
		}
		e1 := vs[1].Sub(vs[0])
		e2 := vs[2].Sub(vs[0])
		cr := e1.Cross(e2)
		cl := cr.Length()
		maxEdgeSq := math.Max(e1.LengthSquared(), math.Max(e2.LengthSquared(), vs[2].Sub(vs[1]).LengthSquared()))
		if !fieldFinite(cl) || cl <= 1e-12*maxEdgeSq || cl == 0 {
			return nil, errors.New("field surface: degenerate triangle")
		}
		ff := &s.faces[f]
		ff.vid = ids
		ff.pos = vs
		ff.normal = cr.MulScalar(1 / cl)
		ff.e1 = e1
		ff.e2 = e2
		ff.g11 = e1.Dot(e1)
		ff.g12 = e1.Dot(e2)
		ff.g22 = e2.Dot(e2)
		ff.gdet = ff.g11*ff.g22 - ff.g12*ff.g12
		if !(ff.gdet > 0) || !fieldFinite(ff.gdet) {
			return nil, errors.New("field surface: degenerate triangle metric")
		}

		for le := 0; le < 3; le++ {
			a := ids[le]
			b := ids[(le+1)%3]
			if a == b {
				return nil, errors.New("field surface: degenerate triangle")
			}
			dir := [2]int{a, b}
			if _, ok := directed[dir]; ok {
				return nil, errors.New("field surface: inconsistent winding on shared edge")
			}
			directed[dir] = f
			key := fieldSortedEdge(a, b)
			ff.edgeKey[le] = key
			if e, ok := s.edges[key]; ok {
				if e.count >= 2 {
					return nil, errors.New("field surface: non-manifold edge")
				}
				e.faces[1] = f
				e.count = 2
			} else {
				s.edges[key] = &fieldEdge{
					verts: key,
					faces: [2]int{f, -1},
					count: 1,
				}
			}
		}
	}

	// A welded vertex may only have a single connected fan of incident faces.
	if err := s.validateVertexFans(); err != nil {
		return nil, err
	}

	for f := 0; f < n; f++ {
		ff := &s.faces[f]
		fr := frames[f]
		if !fieldFiniteVector(fr) {
			return nil, errors.New("field surface: non-finite frame")
		}
		l := fr.Length()
		if math.Abs(l-1) > 1e-6 {
			return nil, errors.New("field surface: frame is not unit length")
		}
		if math.Abs(fr.Dot(ff.normal)) > 1e-6 {
			return nil, errors.New("field surface: frame is not tangent to face")
		}
		first := fr.MulScalar(1 / l)
		ff.first = first
		ff.second = ff.normal.Cross(first)
		ff.coeff = corners[f]
		for k := 0; k < 3; k++ {
			if !fieldFiniteComplex(ff.coeff[k]) {
				return nil, errors.New("field surface: non-finite coefficient")
			}
		}
	}

	// Snapshot triangles for occlusion queries; never share memory with mesh.
	s.tris = make([]*Triangle, n)
	shapes := make([]Shape, n)
	for f := 0; f < n; f++ {
		s.tris[f] = NewTriangle(s.faces[f].pos[0], s.faces[f].pos[1], s.faces[f].pos[2])
		shapes[f] = s.tris[f]
	}
	s.box = BoxForTriangles(s.tris)
	s.tree = NewTree(shapes)
	return s, nil
}

func (s *FieldSurface) validateVertexFans() error {
	nverts := len(s.verts)
	incident := make([][]int, nverts)
	for f := range s.faces {
		for j := 0; j < 3; j++ {
			v := s.faces[f].vid[j]
			incident[v] = append(incident[v], f)
		}
	}
	adj := make([]map[int][]int, nverts)
	for _, e := range s.edges {
		if e.count != 2 {
			continue
		}
		f, g := e.faces[0], e.faces[1]
		for _, v := range e.verts {
			if adj[v] == nil {
				adj[v] = make(map[int][]int)
			}
			adj[v][f] = append(adj[v][f], g)
			adj[v][g] = append(adj[v][g], f)
		}
	}
	for v := 0; v < nverts; v++ {
		list := incident[v]
		if len(list) <= 1 {
			continue
		}
		seen := make(map[int]bool, len(list))
		queue := []int{list[0]}
		seen[list[0]] = true
		for len(queue) > 0 {
			cur := queue[len(queue)-1]
			queue = queue[:len(queue)-1]
			for _, nb := range adj[v][cur] {
				if !seen[nb] {
					seen[nb] = true
					queue = append(queue, nb)
				}
			}
		}
		if len(seen) != len(list) {
			return errors.New("field surface: disconnected face fan at welded vertex")
		}
	}
	return nil
}

func (s *FieldSurface) polyPosition(face int, b [3]float64) Vector {
	f := &s.faces[face]
	return f.pos[0].MulScalar(b[0]).Add(f.pos[1].MulScalar(b[1])).Add(f.pos[2].MulScalar(b[2]))
}

func (s *FieldSurface) zAt(face int, b [3]float64) complex128 {
	c := &s.faces[face].coeff
	return c[0]*complex(b[0], 0) + c[1]*complex(b[1], 0) + c[2]*complex(b[2], 0)
}

// liftTheta selects the branch of the four field directions whose angle in
// the face frame is closest to ref. This is the continuous branch lift; using
// the principal fourth root at every evaluation would jump by 90 degrees
// whenever arg(z) crosses +-pi. The reference may lie outside (-pi, pi], so
// the candidate angles are reduced only for the comparison.
func (s *FieldSurface) liftTheta(face int, z complex128, ref float64) float64 {
	base := math.Atan2(imag(z), real(z))
	// Candidates are base/4 + k*pi/2, pairwise pi/2 apart; pick the one whose
	// angle is closest to the continuous reference (ties to the smaller k).
	best := base / 4
	bestDist := math.Inf(1)
	for k := 0; k < 4; k++ {
		th := (base + 2*math.Pi*float64(k)) / 4
		d := math.Abs(math.Remainder(th-ref, 2*math.Pi))
		if d < bestDist {
			bestDist = d
			best = th
		}
	}
	// Keep theta near ref by adding whole branch spacings; the direction is
	// unchanged and the lift stays bounded even after many turns.
	best += math.Round((ref-best)/(math.Pi/2)) * (math.Pi / 2)
	return best
}

func (s *FieldSurface) branchDir(face int, theta float64) Vector {
	f := &s.faces[face]
	return f.first.MulScalar(math.Cos(theta)).Add(f.second.MulScalar(math.Sin(theta)))
}

// branchClosestWorld picks the branch closest to target in world space.
// Ties are reported when tie is true; selection still prefers the smaller k.
func (s *FieldSurface) branchClosestWorld(face int, z complex128, target Vector) (theta float64, u Vector, tie bool) {
	base := math.Atan2(imag(z), real(z))
	tl := target.Length()
	if tl == 0 {
		return base / 4, s.branchDir(face, base/4), false
	}
	tn := target.MulScalar(1 / tl)
	var dist [4]float64
	var dirs [4]Vector
	for k := 0; k < 4; k++ {
		th := (base + 2*math.Pi*float64(k)) / 4
		dirs[k] = s.branchDir(face, th)
		d := dirs[k].Dot(tn)
		if d > 1 {
			d = 1
		} else if d < -1 {
			d = -1
		}
		dist[k] = math.Acos(d)
	}
	best := 0
	for k := 1; k < 4; k++ {
		if dist[k] < dist[best] {
			best = k
		}
	}
	for k := 0; k < 4; k++ {
		if k != best && math.Abs(dist[k]-dist[best]) <= 1e-12 {
			tie = true
		}
	}
	theta = (base + 2*math.Pi*float64(best)) / 4
	return theta, dirs[best], tie
}

// rhs evaluates the barycentric velocity corresponding to the selected field
// branch. The returned db sums to zero and |dP/ds| is one. A zero field has no
// direction; the reference branch is carried through unchanged so a trial can
// still step across the singular point (the event is detected separately).
func (s *FieldSurface) rhs(face int, b [3]float64, ref float64) (db [3]float64, z complex128, theta float64, u Vector, ok bool) {
	f := &s.faces[face]
	z = s.zAt(face, b)
	if z == 0 {
		theta = ref
	} else {
		theta = s.liftTheta(face, z, ref)
	}
	u = s.branchDir(face, theta)
	a := u.Dot(f.e1)
	c := u.Dot(f.e2)
	db2 := (f.g22*a - f.g12*c) / f.gdet
	db3 := (-f.g12*a + f.g11*c) / f.gdet
	db = [3]float64{-db2 - db3, db2, db3}
	return db, z, theta, u, true
}

func fieldAddScaled(b [3]float64, db [3]float64, h float64) [3]float64 {
	return [3]float64{
		b[0] + h*db[0],
		b[1] + h*db[1],
		b[2] + h*db[2],
	}
}

// rk4Step performs one classical fourth-order Runge-Kutta step of world
// length h, threading the continuous branch through the stages.
func (s *FieldSurface) rk4Step(face int, b [3]float64, theta, h float64) (bOut [3]float64, thetaOut float64, ok bool) {
	k1, _, th1, _, ok1 := s.rhs(face, b, theta)
	if !ok1 {
		return b, theta, false
	}
	k2, _, th2, _, ok2 := s.rhs(face, fieldAddScaled(b, k1, h/2), th1)
	if !ok2 {
		return b, theta, false
	}
	k3, _, th3, _, ok3 := s.rhs(face, fieldAddScaled(b, k2, h/2), th2)
	if !ok3 {
		return b, theta, false
	}
	k4, _, th4, _, ok4 := s.rhs(face, fieldAddScaled(b, k3, h), th3)
	if !ok4 {
		return b, theta, false
	}
	for i := 0; i < 3; i++ {
		bOut[i] = b[i] + h/6*(k1[i]+2*k2[i]+2*k3[i]+k4[i])
	}
	thetaOut = s.liftTheta(face, s.zAt(face, bOut), th4)
	return bOut, thetaOut, true
}

// tryStep advances by h using a full step and two half steps; the difference
// between the two world endpoints estimates the local error.
func (s *FieldSurface) tryStep(face int, b [3]float64, theta, h float64) (bOut [3]float64, thetaOut, errEst float64, ok bool) {
	full, _, okFull := s.rk4Step(face, b, theta, h)
	mid, thMid, okMid := s.rk4Step(face, b, theta, h/2)
	half, thHalf, okHalf := s.rk4Step(face, mid, thMid, h/2)
	if !okFull || !okMid || !okHalf {
		return b, theta, 0, false
	}
	errEst = s.polyPosition(face, full).Sub(s.polyPosition(face, half)).Length()
	return half, thHalf, errEst, true
}

func cmplxAbs(z complex128) float64 {
	return math.Hypot(real(z), imag(z))
}

// transportAcrossEdge unfolds the two faces about their shared edge and
// returns the incoming world direction re-expressed in the neighbour's plane.
// It applies the rotation about the edge that carries the first face normal
// onto the second, so the direction stays continuous through a fold and does
// not depend on a world-plane projection.
func (s *FieldSurface) transportAcrossEdge(face, other int, edgeDir, u Vector) Vector {
	nA := s.faces[face].normal
	nB := s.faces[other].normal
	c := nA.Dot(nB)
	if c > 1 {
		c = 1
	} else if c < -1 {
		c = -1
	}
	w := edgeDir.Cross(nA)
	sn := nB.Dot(w)
	exu := edgeDir.Cross(u)
	eDotU := edgeDir.Dot(u)
	out := u.MulScalar(c).Add(exu.MulScalar(sn)).Add(edgeDir.MulScalar(eDotU * (1 - c)))
	l := out.Length()
	if l == 0 {
		return out
	}
	return out.MulScalar(1 / l)
}

// continueAcross transports the incoming direction through a folded shared
// edge and selects the neighbouring face's outgoing branch. It reports a
// stop reason when the crossing cannot continue unambiguously.
func (s *FieldSurface) continueAcross(face int, b [3]float64, coord int, theta float64, pos Vector, opts TraceOptions) (int, [3]float64, float64, string, bool) {
	f := &s.faces[face]
	// coord is the barycentric coordinate that vanished at the crossed edge;
	// it is opposite that edge, and local edge i runs from vertex i to i+1.
	edgeLocal := (coord + 1) % 3
	e := s.edges[f.edgeKey[edgeLocal]]
	if e == nil || e.count < 2 {
		return 0, b, theta, FieldStopBoundary, false
	}
	g := e.faces[0]
	if g == face {
		g = e.faces[1]
	}
	aa, bb := e.verts[0], e.verts[1]
	va, vb := s.verts[aa], s.verts[bb]
	ev := vb.Sub(va)
	evLen := ev.Length()
	if evLen == 0 {
		return 0, b, theta, FieldStopAmbiguous, false
	}
	edgeDir := ev.MulScalar(1 / evLen)
	u := s.branchDir(face, theta)
	if math.Abs(u.Dot(edgeDir)) >= 1-1e-9 {
		return 0, b, theta, FieldStopAmbiguous, false
	}
	transported := s.transportAcrossEdge(face, g, edgeDir, u)
	if transported.LengthSquared() == 0 {
		return 0, b, theta, FieldStopAmbiguous, false
	}

	var ia, ib, ic = -1, -1, -1
	for j := 0; j < 3; j++ {
		switch s.faces[g].vid[j] {
		case aa:
			ia = j
		case bb:
			ib = j
		}
	}
	for j := 0; j < 3; j++ {
		if j != ia && j != ib {
			ic = j
		}
	}
	if ia < 0 || ib < 0 {
		return 0, b, theta, FieldStopAmbiguous, false
	}
	tt := pos.Sub(va).Dot(ev) / (evLen * evLen)
	if tt < 0 {
		tt = 0
	} else if tt > 1 {
		tt = 1
	}
	var nb [3]float64
	nb[ic] = 0
	nb[ia] = 1 - tt
	nb[ib] = tt

	zg := s.zAt(g, nb)
	if cmplxAbs(zg) <= opts.MinMagnitude {
		return 0, nb, 0, FieldStopSingular, false
	}
	thetaOut, _, tie := s.branchClosestWorld(g, zg, transported)
	if tie {
		return 0, nb, 0, FieldStopAmbiguous, false
	}
	return g, nb, thetaOut, "", true
}

// Shape returns a renderable shape whose paths are the trace strokes and
// whose occlusion geometry is the constructor-time mesh snapshot.
func (s *FieldSurface) Shape(traces []FieldTrace) Shape {
	cp := make([]FieldTrace, len(traces))
	for i := range traces {
		cp[i] = cloneFieldTrace(traces[i])
	}
	return &fieldShape{surface: s, traces: cp}
}

type fieldShape struct {
	surface *FieldSurface
	traces  []FieldTrace
}

func cloneFieldTrace(t FieldTrace) FieldTrace {
	r := FieldTrace{Distance: t.Distance, Stop: t.Stop}
	if t.Path != nil {
		r.Path = append(Path(nil), t.Path...)
	}
	if t.Segments != nil {
		r.Segments = append([]FieldSegment(nil), t.Segments...)
	}
	return r
}

func (sh *fieldShape) Compile() {}

func (sh *fieldShape) BoundingBox() Box {
	return sh.surface.box
}

func (sh *fieldShape) Contains(v Vector, f float64) bool {
	return false
}

func (sh *fieldShape) Intersect(r Ray) Hit {
	return sh.surface.tree.Intersect(r)
}

func (sh *fieldShape) Paths() Paths {
	var result Paths
	for _, t := range sh.traces {
		if len(t.Path) >= 2 {
			result = append(result, append(Path(nil), t.Path...))
		}
	}
	return result
}

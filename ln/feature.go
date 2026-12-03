package ln

import (
	"math"
	"sort"
	"strings"
)

// FeatureOptions opts the optional feature-line representation of a Mesh in.
//
// A Mesh renders every input triangle edge by default (the historical ln
// behavior, which paints the triangulation diagonals of planar panels). When
// a *FeatureOptions is attached to a Mesh (see Mesh.EnableFeatures), Mesh
// paths are instead derived from a welded world-space edge adjacency table:
//
//   - Open edges (shared by exactly one non-degenerate triangle) are always
//     kept: they are the outer contour of an open surface.
//   - A shared edge whose two adjacent faces face opposite sides of the
//     observation point is kept as a view-dependent silhouette/contour edge.
//   - A shared edge whose dihedral angle reaches CreaseAngleDegrees is kept
//     as a true crease, independent of the camera.
//   - Coplanar triangulation diagonals (dihedral angle zero) are never kept.
//   - An edge shared by three or more faces is drawn exactly once and is
//     never used to chain lines across the branching topology.
//
// The adjacency table is built once in world space and reused by every camera
// (only the silhouette selection is camera dependent). Mesh.Transform drops
// the cached table so the next render rebuilds it from the transformed
// positions and face normals.
type FeatureOptions struct {
	// CreaseAngleDegrees is the dihedral-angle threshold in degrees. A shared
	// edge between two non-coplanar faces whose normal angle is at least this
	// value is a crease and is drawn from every viewpoint.
	CreaseAngleDegrees float64

	// GrazingEpsilon is the tolerance in normalized dot-product units used
	// when a face is classified as exactly edge-on to the camera. Values
	// with |normal . viewDirection| <= GrazingEpsilon are treated as grazing.
	// A non-positive value selects DefaultGrazingEpsilon.
	GrazingEpsilon float64
}

// DefaultGrazingEpsilon is the numerical tolerance for near edge-on facing
// tests. Unit normals and view directions make the dot product dimensionless.
const DefaultGrazingEpsilon = 1e-10

// featureCoplanarDot is the normal dot-product threshold at or above which
// two adjacent faces are considered coplanar (same winding) and their shared
// edge is treated as a triangulation diagonal rather than a crease.
const featureCoplanarDot = 1.0 - 1e-12

// featureDegenerateRatio is the maximum doubled-area length relative to the
// longest edge for a triangle to be considered degenerate (collinear or with
// repeated welded vertices).
const featureDegenerateRatio = 1e-12

// NewFeatureOptions creates feature options with the given crease threshold
// in degrees and the default grazing tolerance.
func NewFeatureOptions(creaseAngleDegrees float64) *FeatureOptions {
	if creaseAngleDegrees < 0 {
		creaseAngleDegrees = 0
	}
	return &FeatureOptions{
		CreaseAngleDegrees: creaseAngleDegrees,
		GrazingEpsilon:     DefaultGrazingEpsilon,
	}
}

func (o *FeatureOptions) grazingEpsilon() float64 {
	if o == nil || o.GrazingEpsilon <= 0 {
		return DefaultGrazingEpsilon
	}
	return o.GrazingEpsilon
}

// FeatureReason identifies why a feature edge was selected.
type FeatureReason uint8

const (
	// FeatureOpen marks an edge incident to exactly one non-degenerate face.
	FeatureOpen FeatureReason = 1 << iota
	// FeatureCrease marks a shared edge whose dihedral angle meets the threshold.
	FeatureCrease
	// FeatureSilhouette marks a shared edge whose adjacent faces straddle the view.
	FeatureSilhouette
	// FeatureNonManifold marks an edge shared by three or more faces.
	FeatureNonManifold
)

// String returns a deterministic, human-readable description of the reasons.
func (r FeatureReason) String() string {
	var parts []string
	if r&FeatureOpen != 0 {
		parts = append(parts, "open")
	}
	if r&FeatureCrease != 0 {
		parts = append(parts, "crease")
	}
	if r&FeatureSilhouette != 0 {
		parts = append(parts, "silhouette")
	}
	if r&FeatureNonManifold != 0 {
		parts = append(parts, "non-manifold")
	}
	if len(parts) == 0 {
		return "none"
	}
	return strings.Join(parts, "+")
}

// FeatureEdge is one selected feature edge in world space.
type FeatureEdge struct {
	// Index is the edge index inside the owning FeatureSet.
	Index int
	// A and B are the world-space endpoints in canonical (sorted vertex) order.
	A, B Vector
	// VertexA and VertexB are the welded vertex ids.
	VertexA, VertexB int
	// FaceCount is the number of non-degenerate triangles sharing the edge.
	FaceCount int
	// AngleDegrees is the dihedral angle between the two incident face
	// normals for two-face edges (zero for coplanar diagonals).
	AngleDegrees float64
	// Reasons is the bitmask of selection reasons for the queried camera.
	Reasons FeatureReason
}

// FeatureStats summarizes the welded world adjacency table.
type FeatureStats struct {
	Triangles           int
	DegenerateTriangles int
	WeldedVertices      int
	Edges               int
	OpenEdges           int
	CreaseEdges         int
	NonManifoldEdges    int
}

// FeatureSet is the cached, camera-independent world adjacency table of a
// Mesh with feature extraction enabled.
//
// It is safe to call Select and Paths repeatedly with different eyes: the
// topology, welded positions, face normals and dihedral angles are computed
// once and reused.
type FeatureSet struct {
	opts       *FeatureOptions
	vertices   []Vector
	edges      []*featureEdge
	triNormals []Vector // triNormals[i] is the unit geometric normal of triangle i (zero if degenerate)
	stats      FeatureStats
}

type featureEdge struct {
	a, b     int // welded vertex ids with a < b
	pA, pB   Vector
	faces    []int // indices into Mesh.Triangles of incident non-degenerate triangles
	angle    float64
	coplanar bool
}

// Stats returns the adjacency-table statistics.
func (fs *FeatureSet) Stats() FeatureStats {
	return fs.stats
}

// Edges returns all edges in the adjacency table in deterministic order.
func (fs *FeatureSet) Edges() []FeatureEdge {
	out := make([]FeatureEdge, len(fs.edges))
	for i, e := range fs.edges {
		out[i] = FeatureEdge{
			Index:        i,
			A:            e.pA,
			B:            e.pB,
			VertexA:      e.a,
			VertexB:      e.b,
			FaceCount:    len(e.faces),
			AngleDegrees: e.angle,
		}
	}
	return out
}

// buildFeatureSet welds identical position components into shared vertices
// and builds the undirected edge-to-faces adjacency table.
func buildFeatureSet(opts *FeatureOptions, triangles []*Triangle) *FeatureSet {
	fs := &FeatureSet{opts: opts}
	fs.triNormals = make([]Vector, len(triangles))

	positionID := make(map[Vector]int)
	vertex := func(v Vector) int {
		if id, ok := positionID[v]; ok {
			return id
		}
		id := len(fs.vertices)
		positionID[v] = id
		fs.vertices = append(fs.vertices, v)
		return id
	}

	edgeID := make(map[[2]int]int)
	var edges []*featureEdge

	for ti, t := range triangles {
		if t == nil {
			fs.stats.DegenerateTriangles++
			continue
		}
		va := vertex(t.V1)
		vb := vertex(t.V2)
		vc := vertex(t.V3)

		e1 := t.V2.Sub(t.V1)
		e2 := t.V3.Sub(t.V1)
		e3 := t.V3.Sub(t.V2)
		normal := e1.Cross(e2)
		longestEdge := math.Max(math.Max(e1.Length(), e2.Length()), e3.Length())

		degenerate := va == vb || vb == vc || vc == va
		if !degenerate {
			// Collinear or near-zero-area triangles do not participate.
			if normal.Length() <= featureDegenerateRatio*longestEdge {
				degenerate = true
			}
		}
		if degenerate {
			fs.stats.DegenerateTriangles++
			continue
		}
		fs.triNormals[ti] = normal.MulScalar(1 / normal.Length())

		corners := []struct {
			id int
			v  Vector
		}{{va, t.V1}, {vb, t.V2}, {vc, t.V3}}
		for k := 0; k < 3; k++ {
			c0 := corners[k]
			c1 := corners[(k+1)%3]
			a, b := c0.id, c1.id
			pa, pb := c0.v, c1.v
			key := [2]int{a, b}
			if a > b {
				key = [2]int{b, a}
				a, b = b, a
				pa, pb = pb, pa
			}
			eid, ok := edgeID[key]
			if !ok {
				eid = len(edges)
				edgeID[key] = eid
				edges = append(edges, &featureEdge{
					a:  key[0],
					b:  key[1],
					pA: fs.vertices[key[0]],
					pB: fs.vertices[key[1]],
				})
			}
			edges[eid].faces = append(edges[eid].faces, ti)
		}
	}

	// Classify each edge geometrically. Ordering is fixed here so all later
	// selection and chaining is independent of Go map iteration.
	for _, e := range edges {
		switch len(e.faces) {
		case 1:
			fs.stats.OpenEdges++
		default:
			if len(e.faces) >= 3 {
				fs.stats.NonManifoldEdges++
			}
			if len(e.faces) == 2 {
				n1 := fs.triNormals[e.faces[0]]
				n2 := fs.triNormals[e.faces[1]]
				d := clampFloat(n1.Dot(n2), -1, 1)
				e.angle = math.Acos(d) * 180 / math.Pi
				e.coplanar = d >= featureCoplanarDot
				if e.coplanar {
					e.angle = 0
				} else if e.angle >= opts.CreaseAngleDegrees {
					fs.stats.CreaseEdges++
				}
			}
		}
	}

	sort.Slice(edges, func(i, j int) bool {
		if edges[i].a != edges[j].a {
			return edges[i].a < edges[j].a
		}
		return edges[i].b < edges[j].b
	})
	fs.edges = edges
	fs.stats.Edges = len(edges)
	fs.stats.WeldedVertices = len(fs.vertices)
	fs.stats.Triangles = len(triangles)
	return fs
}

func clampFloat(x, lo, hi float64) float64 {
	if x < lo {
		return lo
	}
	if x > hi {
		return hi
	}
	return x
}

// facingClass classifies a normalized face-normal/view-direction dot product
// as front (+1, the face normal points toward the eye), back (-1) or grazing
// (0, effectively edge-on within the tolerance).
func facingClass(dot, eps float64) int {
	switch {
	case dot > eps:
		return 1
	case dot < -eps:
		return -1
	default:
		return 0
	}
}

// isSilhouette reports whether a two-face shared edge is a contour edge for
// the given eye. The rule is a pure function of the cached normals and the
// eye position, so near-side-on cameras are handled deterministically.
func (fs *FeatureSet) isSilhouette(e *featureEdge, eye Vector) bool {
	eps := fs.opts.grazingEpsilon()
	mid := e.pA.Add(e.pB).MulScalar(0.5)
	view := eye.Sub(mid)
	if view.LengthSquared() < 1e-24 {
		// Camera sits on the edge itself: keep the candidate rather than
		// picking an arbitrary view direction.
		return true
	}
	view = view.Normalize()

	d1 := fs.triNormals[e.faces[0]].Dot(view)
	d2 := fs.triNormals[e.faces[1]].Dot(view)
	s1 := facingClass(d1, eps)
	s2 := facingClass(d2, eps)
	if s1 == 0 || s2 == 0 {
		// Deterministic grazing tie-break: a view within epsilon of being
		// exactly edge-on to either incident face is treated as a contour
		// crossing. Over-selected pieces are still removed by the Scene's
		// ray-based visibility clipping.
		return true
	}
	return s1 != s2
}

// Select returns the feature edges selected for the given camera eye, in
// deterministic edge-table order. The returned FeatureEdge.Reasons records
// why each edge was kept.
func (fs *FeatureSet) Select(eye Vector) []FeatureEdge {
	selected := make([]FeatureEdge, 0, len(fs.edges))
	for eid, e := range fs.edges {
		fe := FeatureEdge{
			Index:        eid,
			A:            e.pA,
			B:            e.pB,
			VertexA:      e.a,
			VertexB:      e.b,
			FaceCount:    len(e.faces),
			AngleDegrees: e.angle,
		}
		keep := false
		switch {
		case len(e.faces) == 1:
			// Open boundary edge: always part of the outer contour.
			fe.Reasons |= FeatureOpen
			keep = true
		case len(e.faces) >= 3:
			// Non-manifold edge: draw once; chaining treats it as a barrier.
			fe.Reasons |= FeatureNonManifold
			keep = true
		default:
			// Exactly two incident faces.
			if !e.coplanar && e.angle >= fs.opts.CreaseAngleDegrees {
				fe.Reasons |= FeatureCrease
				keep = true
			}
			if fs.isSilhouette(e, eye) {
				fe.Reasons |= FeatureSilhouette
				keep = true
			}
		}
		if keep {
			selected = append(selected, fe)
		}
	}
	return selected
}

// BasePaths returns the camera-independent feature lines: open edges,
// threshold creases and non-manifold edges, chained into continuous polylines
// where the selected line graph does not branch.
func (fs *FeatureSet) BasePaths() Paths {
	selected := make([]bool, len(fs.edges))
	for eid, e := range fs.edges {
		switch {
		case len(e.faces) == 1:
			selected[eid] = true
		case len(e.faces) >= 3:
			selected[eid] = true
		case !e.coplanar && e.angle >= fs.opts.CreaseAngleDegrees:
			selected[eid] = true
		}
	}
	return fs.chain(selected)
}

// Paths returns the chained feature lines for the given camera eye, adding
// the view-dependent silhouette edges on top of the camera-independent set.
func (fs *FeatureSet) Paths(eye Vector) Paths {
	selected := make([]bool, len(fs.edges))
	for _, fe := range fs.Select(eye) {
		selected[fe.Index] = true
	}
	return fs.chain(selected)
}

// chain joins selected edges into as few continuous polylines as the line
// topology allows.
//
//   - Edges shared by three or more faces are emitted as standalone
//     two-point paths and are excluded from the chaining graph: the special
//     edge is drawn once and the walker never crosses the branching edge.
//   - At a welded vertex where exactly two chainable selected edges meet the
//     edges are forced into one polyline. Vertices with one incident edge are
//     chain ends; vertices with three or more are junctions where chains end.
//   - Components whose vertices all have degree two are closed loops; every
//     edge in such a loop appears exactly once (the first vertex is repeated
//     only as the final closing point).
//
// Walk order is driven by the sorted edge table, so output is repeatable.
func (fs *FeatureSet) chain(selected []bool) Paths {
	edgeCount := len(fs.edges)
	used := make([]bool, edgeCount)
	var paths Paths

	// Chaining adjacency only contains ordinary (1- or 2-face) selected edges.
	chainAdj := make([][]int, len(fs.vertices))
	var standalone []int
	for eid, e := range fs.edges {
		if !selected[eid] {
			continue
		}
		if len(e.faces) >= 3 {
			standalone = append(standalone, eid)
			continue
		}
		chainAdj[e.a] = append(chainAdj[e.a], eid)
		chainAdj[e.b] = append(chainAdj[e.b], eid)
	}
	for v := range chainAdj {
		sort.Ints(chainAdj[v])
	}

	// Non-manifold edges first, one path each, in table order.
	for _, eid := range standalone {
		e := fs.edges[eid]
		paths = append(paths, Path{e.pA, e.pB})
	}

	otherEndpoint := func(eid, v int) int {
		e := fs.edges[eid]
		if e.a == v {
			return e.b
		}
		return e.a
	}

	// extend walks away from the already-consumed edge `came` arriving at
	// vertex `cur`, consuming forced degree-two connections until a chain
	// end, a junction or an already-used (loop-closing) edge is reached.
	extend := func(cur, came int) []int {
		var out []int
		for {
			adj := chainAdj[cur]
			if len(adj) != 2 {
				return out
			}
			next := -1
			for _, eid := range adj {
				if eid != came {
					next = eid
					break
				}
			}
			if next < 0 || used[next] {
				return out
			}
			used[next] = true
			w := otherEndpoint(next, cur)
			out = append(out, w)
			came = next
			cur = w
		}
	}

	for seed := 0; seed < edgeCount; seed++ {
		e := fs.edges[seed]
		if !selected[seed] || len(e.faces) >= 3 || used[seed] {
			continue
		}
		used[seed] = true
		u, v := e.a, e.b

		// Grow the chain on both sides of the seed edge.
		seq := []int{u, v}
		right := extend(v, seed)
		seq = append(seq, right...)
		left := extend(u, seed)
		reversedLeft := make([]int, len(left))
		for i, vid := range left {
			reversedLeft[len(left)-1-i] = vid
		}
		seq = append(reversedLeft, seq...)

		path := make(Path, len(seq))
		for i, vid := range seq {
			path[i] = fs.vertices[vid]
		}
		paths = append(paths, path)
	}
	return paths
}

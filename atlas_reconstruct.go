package fauxgl

import (
	"fmt"
	"math"
	"sort"
)

// atlasPrior is the fixed zero-prior regularization added to every covered
// texel. It makes unobserved islands and unsupported seam components
// uniquely determined without pinning an arbitrary reference point.
const atlasPrior = 1e-4

// AtlasOptions configures ReconstructAtlas.
type AtlasOptions struct {
	Width, Height int
	SeamWeight    float64
	Tolerance     float64
	MaxIterations int
}

// AtlasResult is the reconstructed atlas.
type AtlasResult struct {
	Width, Height    int
	RGB              []Color
	Covered          []bool
	RelativeResidual float64
	Iterations       int
	Nonzeros         int
}

// atlasEdgeKey identifies an undirected geometric edge by position index.
type atlasEdgeKey struct {
	a, b int32
}

func makeAtlasEdgeKey(i, j int) atlasEdgeKey {
	if i < j {
		return atlasEdgeKey{int32(i), int32(j)}
	}
	return atlasEdgeKey{int32(j), int32(i)}
}

type atlasEdgeUse struct {
	face int32
	uvA  Vector // UV at the smaller position index
	uvB  Vector // UV at the larger position index
}

type atlasUnionFind struct {
	parent []int32
	rank   []int32
}

func newAtlasUnionFind(n int) *atlasUnionFind {
	u := &atlasUnionFind{parent: make([]int32, n), rank: make([]int32, n)}
	for i := range u.parent {
		u.parent[i] = int32(i)
	}
	return u
}

func (u *atlasUnionFind) find(x int32) int32 {
	for u.parent[x] != x {
		u.parent[x] = u.parent[u.parent[x]]
		x = u.parent[x]
	}
	return x
}

func (u *atlasUnionFind) union(a, b int32) {
	ra, rb := u.find(a), u.find(b)
	if ra == rb {
		return
	}
	if u.rank[ra] < u.rank[rb] {
		ra, rb = rb, ra
	}
	u.parent[rb] = ra
	if u.rank[ra] == u.rank[rb] {
		u.rank[ra]++
	}
}

// validateAtlasTopology checks for duplicate faces and non-manifold geometric
// edges, and gathers the (at most two) uses of every edge.
func validateAtlasTopology(mesh AtlasMesh) (map[atlasEdgeKey][]atlasEdgeUse, error) {
	seenFaces := make(map[[3]int]bool)
	edges := make(map[atlasEdgeKey][]atlasEdgeUse)
	for fi, f := range mesh.Faces {
		key := [3]int{f.Position[0], f.Position[1], f.Position[2]}
		sort.Ints(key[:])
		if seenFaces[key] {
			return nil, fmt.Errorf("atlas: duplicate face %d", fi)
		}
		seenFaces[key] = true

		for c := 0; c < 3; c++ {
			i := f.Position[c]
			j := f.Position[(c+1)%3]
			k := makeAtlasEdgeKey(i, j)
			use := atlasEdgeUse{face: int32(fi)}
			if i < j {
				use.uvA = f.UV[c]
				use.uvB = f.UV[(c+1)%3]
			} else {
				use.uvA = f.UV[(c+1)%3]
				use.uvB = f.UV[c]
			}
			if len(edges[k]) >= 2 {
				return nil, fmt.Errorf("atlas: non-manifold geometric edge %d-%d", k.a, k.b)
			}
			edges[k] = append(edges[k], use)
		}
	}
	return edges, nil
}

// buildAtlasCharts unions faces that share a geometric edge with exactly
// matching UVs at both endpoints. It returns a chart id per face and a lookup
// from face to chart.
func buildAtlasCharts(mesh AtlasMesh, edges map[atlasEdgeKey][]atlasEdgeUse) ([]int32, map[int32]int32) {
	uf := newAtlasUnionFind(len(mesh.Faces))
	for _, uses := range edges {
		if len(uses) != 2 {
			continue
		}
		a, b := uses[0], uses[1]
		if a.uvA == b.uvA && a.uvB == b.uvB {
			uf.union(a.face, b.face)
		}
	}
	roots := make(map[int32]int32)
	chartOfFace := make([]int32, len(mesh.Faces))
	for i := range chartOfFace {
		root := uf.find(int32(i))
		if _, ok := roots[root]; !ok {
			roots[root] = int32(len(roots))
		}
		chartOfFace[i] = roots[root]
	}
	faceChart := make(map[int32]int32, len(mesh.Faces))
	for i, c := range chartOfFace {
		faceChart[int32(i)] = c
	}
	return chartOfFace, faceChart
}

// atlasEdge2 evaluates the edge function (b-a)x(p-a).
func atlasEdge2(ax, ay, bx, by, px, py float64) float64 {
	return (bx-ax)*(py-ay) - (by-ay)*(px-ax)
}

// atlasTopLeftEdge reports whether a directed edge is a top-left edge under
// the y-down top-left half-open convention: horizontal to the right, or
// non-horizontal and pointing up.
func atlasTopLeftEdge(ax, ay, bx, by float64) bool {
	dy := by - ay
	dx := bx - ax
	if dy == 0 {
		return dx > 0
	}
	return dy < 0
}

// atlasBary2 computes affine barycentric coordinates of p in triangle abc.
func atlasBary2(ax, ay, bx, by, cx, cy, px, py float64) (b0, b1, b2 float64, ok bool) {
	v0x, v0y := bx-ax, by-ay
	v1x, v1y := cx-ax, cy-ay
	v2x, v2y := px-ax, py-ay
	d00 := v0x*v0x + v0y*v0y
	d01 := v0x*v1x + v0y*v1y
	d11 := v1x*v1x + v1y*v1y
	d20 := v2x*v0x + v2y*v0y
	d21 := v2x*v1x + v2y*v1y
	d := d00*d11 - d01*d01
	if d == 0 || math.IsNaN(d) {
		return 0, 0, 0, false
	}
	b1 = (d11*d20 - d01*d21) / d
	b2 = (d00*d21 - d01*d20) / d
	return 1 - b1 - b2, b1, b2, true
}

type atlasProjected struct {
	sx, sy [3]float64
	ndz    [3]float64
	area   float64
	valid  bool
}

func projectAtlasFace(pos [3]Vector, m Matrix, width, height int) atlasProjected {
	var p atlasProjected
	var clip [3]VectorW
	for c := 0; c < 3; c++ {
		clip[c] = m.MulPositionW(pos[c])
		if !(clip[c].W > 0) || math.IsNaN(clip[c].W) || math.IsInf(clip[c].W, 0) {
			return p
		}
	}
	for c := 0; c < 3; c++ {
		ndx := clip[c].X / clip[c].W
		ndy := clip[c].Y / clip[c].W
		ndz := clip[c].Z / clip[c].W
		if math.IsNaN(ndx) || math.IsNaN(ndy) || math.IsNaN(ndz) {
			return p
		}
		p.sx[c] = (ndx + 1) * float64(width) / 2
		p.sy[c] = (1 - ndy) * float64(height) / 2
		p.ndz[c] = ndz
	}
	p.area = atlasEdge2(p.sx[0], p.sy[0], p.sx[1], p.sy[1], p.sx[2], p.sy[2])
	p.valid = true
	return p
}

type atlasTexel struct {
	face  int32
	world Vector
}

type faceTexelTmp struct {
	idx   int32
	face  int32
	world Vector
}

// atlasCoverage is the resolved UV ownership of the atlas grid plus the
// per-source observations gathered for every covered texel.
type atlasCoverage struct {
	width, height int
	covered       []bool
	id            []int32
	texels        []atlasTexel
	charts        []int32
	faceChart     map[int32]int32
	sources       []*AtlasSource
	obsW          [][]float64
	obsC          [][]Color
}

// buildAtlasCoverage rasterizes UV ownership, assigns compact unknown ids and
// gathers per-source observations.
func buildAtlasCoverage(mesh AtlasMesh, sources []*AtlasSource, width, height int) (*atlasCoverage, error) {
	edges, err := validateAtlasTopology(mesh)
	if err != nil {
		return nil, err
	}
	faceChartIDs, faceChart := buildAtlasCharts(mesh, edges)

	cov := &atlasCoverage{
		width:     width,
		height:    height,
		covered:   make([]bool, width*height),
		id:        make([]int32, width*height),
		faceChart: faceChart,
	}
	for i := range cov.id {
		cov.id[i] = -1
	}

	var tmps []faceTexelTmp
	for fi, f := range mesh.Faces {
		uv := f.UV
		px := [3]float64{uv[0].X * float64(width), uv[1].X * float64(width), uv[2].X * float64(width)}
		py := [3]float64{uv[0].Y * float64(height), uv[1].Y * float64(height), uv[2].Y * float64(height)}

		area := atlasEdge2(px[0], py[0], px[1], py[1], px[2], py[2])
		if area == 0 {
			continue // zero UV area face owns nothing
		}
		corners := [3]int{0, 1, 2}
		if area < 0 {
			px[1], px[2] = px[2], px[1]
			py[1], py[2] = py[2], py[1]
			corners[1], corners[2] = corners[2], corners[1]
		}

		minx := math.Min(px[0], math.Min(px[1], px[2]))
		maxx := math.Max(px[0], math.Max(px[1], px[2]))
		miny := math.Min(py[0], math.Min(py[1], py[2]))
		maxy := math.Max(py[0], math.Max(py[1], py[2]))
		x0 := int(math.Floor(minx - 0.5))
		x1 := int(math.Ceil(maxx - 0.5))
		y0 := int(math.Floor(miny - 0.5))
		y1 := int(math.Ceil(maxy - 0.5))
		if x0 < 0 {
			x0 = 0
		}
		if y0 < 0 {
			y0 = 0
		}
		if x1 >= width {
			x1 = width - 1
		}
		if y1 >= height {
			y1 = height - 1
		}

		e0TL := atlasTopLeftEdge(px[1], py[1], px[2], py[2])
		e1TL := atlasTopLeftEdge(px[2], py[2], px[0], py[0])
		e2TL := atlasTopLeftEdge(px[0], py[0], px[1], py[1])
		a0x, a0y, b0x, b0y := px[1], py[1], px[2], py[2]
		a1x, a1y, b1x, b1y := px[2], py[2], px[0], py[0]
		a2x, a2y, b2x, b2y := px[0], py[0], px[1], py[1]

		for y := y0; y <= y1; y++ {
			cy := float64(y) + 0.5
			for x := x0; x <= x1; x++ {
				cx := float64(x) + 0.5
				e0 := atlasEdge2(a0x, a0y, b0x, b0y, cx, cy)
				e1 := atlasEdge2(a1x, a1y, b1x, b1y, cx, cy)
				e2 := atlasEdge2(a2x, a2y, b2x, b2y, cx, cy)
				if e0 < 0 || e1 < 0 || e2 < 0 {
					continue
				}
				if e0 == 0 && !e0TL {
					continue
				}
				if e1 == 0 && !e1TL {
					continue
				}
				if e2 == 0 && !e2TL {
					continue
				}
				idx := y*width + x
				if cov.covered[idx] {
					return nil, fmt.Errorf("atlas: overlapping UV faces at texel (%d,%d)", x, y)
				}
				b0, b1, b2, ok := atlasBary2(px[0], py[0], px[1], py[1], px[2], py[2], cx, cy)
				if !ok {
					continue
				}
				w0 := mesh.Positions[f.Position[corners[0]]]
				w1 := mesh.Positions[f.Position[corners[1]]]
				w2 := mesh.Positions[f.Position[corners[2]]]
				world := w0.MulScalar(b0).Add(w1.MulScalar(b1)).Add(w2.MulScalar(b2))
				cov.covered[idx] = true
				tmps = append(tmps, faceTexelTmp{int32(idx), int32(fi), world})
			}
		}
	}

	sort.Slice(tmps, func(i, j int) bool { return tmps[i].idx < tmps[j].idx })
	cov.texels = make([]atlasTexel, len(tmps))
	cov.charts = make([]int32, len(tmps))
	for i, t := range tmps {
		cov.id[t.idx] = int32(i)
		cov.texels[i] = atlasTexel{face: t.face, world: t.world}
		cov.charts[i] = faceChartIDs[t.face]
	}

	n := len(cov.texels)
	s := len(sources)
	cov.sources = sources
	cov.obsW = make([][]float64, s)
	cov.obsC = make([][]Color, s)
	for si, src := range sources {
		cov.obsW[si] = make([]float64, n)
		cov.obsC[si] = make([]Color, n)
		projCache := make([]*atlasProjected, len(mesh.Faces))
		for ti := 0; ti < n; ti++ {
			face := cov.texels[ti].face
			proj := projCache[face]
			if proj == nil {
				var fp [3]Vector
				fp[0] = mesh.Positions[mesh.Faces[face].Position[0]]
				fp[1] = mesh.Positions[mesh.Faces[face].Position[1]]
				fp[2] = mesh.Positions[mesh.Faces[face].Position[2]]
				pp := projectAtlasFace(fp, src.matrix, src.width, src.height)
				proj = &pp
				projCache[face] = proj
			}
			w, c := atlasObserve(src, proj, cov.texels[ti].world)
			cov.obsW[si][ti] = w
			cov.obsC[si][ti] = c
		}
	}
	return cov, nil
}

// atlasObserve evaluates one covered texel in one source: project the world
// point, do a four-tap bilinear read, and accept each tap whose receiving
// surface depth is no deeper than the captured depth.
func atlasObserve(src *AtlasSource, proj *atlasProjected, p Vector) (float64, Color) {
	if !proj.valid || proj.area == 0 {
		return 0, Color{}
	}
	clip := src.matrix.MulPositionW(p)
	if !(clip.W > 0) || math.IsNaN(clip.W) || math.IsInf(clip.W, 0) {
		return 0, Color{}
	}
	if math.Abs(clip.X) > clip.W || math.Abs(clip.Y) > clip.W || math.Abs(clip.Z) > clip.W {
		return 0, Color{}
	}
	ndx := clip.X / clip.W
	ndy := clip.Y / clip.W
	sx := (ndx + 1) * float64(src.width) / 2
	sy := (1 - ndy) * float64(src.height) / 2

	fx := sx - 0.5
	fy := sy - 0.5
	i0 := int(math.Floor(fx))
	j0 := int(math.Floor(fy))
	wx := fx - float64(i0)
	wy := fy - float64(j0)

	var sumW float64
	var sumC Color
	for dj := 0; dj < 2; dj++ {
		for di := 0; di < 2; di++ {
			wi := wx
			if di == 0 {
				wi = 1 - wx
			}
			wj := wy
			if dj == 0 {
				wj = 1 - wy
			}
			tw := wi * wj
			if tw == 0 {
				continue
			}
			i := i0 + di
			j := j0 + dj
			if i < 0 || i >= src.width || j < 0 || j >= src.height {
				continue
			}
			depth := src.depth[j*src.width+i]
			if depth == math.MaxFloat64 || math.IsNaN(depth) {
				continue
			}
			// Each tap's depth comes from the receiving surface's projected
			// plane; ndc z is affine in screen barycentrics.
			b0, b1, b2, ok := atlasBary2(
				proj.sx[0], proj.sy[0],
				proj.sx[1], proj.sy[1],
				proj.sx[2], proj.sy[2],
				float64(i)+0.5, float64(j)+0.5)
			if !ok {
				continue
			}
			ndz := b0*proj.ndz[0] + b1*proj.ndz[1] + b2*proj.ndz[2]
			tapDepth := (ndz + 1) / 2
			if tapDepth > depth+1e-8 {
				continue
			}
			sumW += tw
			sumC = sumC.Add(src.rgb[j*src.width+i].MulScalar(tw))
		}
	}
	if sumW == 0 {
		return 0, Color{}
	}
	return sumW, sumC.DivScalar(sumW)
}

// atlasAssembler accumulates the sparse normal equations H and f.
type atlasAssembler struct {
	n    int
	keys []int64
	vals []float64
	fR   []float64
	fG   []float64
	fB   []float64
}

func newAtlasAssembler(n int) *atlasAssembler {
	return &atlasAssembler{
		n:  n,
		fR: make([]float64, n),
		fG: make([]float64, n),
		fB: make([]float64, n),
	}
}

type atlasTerm struct {
	i int32
	c float64
}

// addRow adds weight * |A x - rhs|^2 where A has the given (index, coef)
// entries. Repeated unknowns within the row are merged first.
func (a *atlasAssembler) addRow(indices []int32, coefs []float64, weight float64, rhs Color) {
	if weight == 0 || math.IsNaN(weight) || math.IsInf(weight, 0) {
		return
	}
	terms := make([]atlasTerm, 0, len(indices))
	for k, idx := range indices {
		merged := false
		for t := range terms {
			if terms[t].i == idx {
				terms[t].c += coefs[k]
				merged = true
				break
			}
		}
		if !merged {
			terms = append(terms, atlasTerm{idx, coefs[k]})
		}
	}
	kept := terms[:0]
	for _, t := range terms {
		if t.c != 0 {
			kept = append(kept, t)
		}
	}
	terms = kept
	if len(terms) == 0 {
		return
	}
	for _, t := range terms {
		a.fR[t.i] += weight * t.c * rhs.R
		a.fG[t.i] += weight * t.c * rhs.G
		a.fB[t.i] += weight * t.c * rhs.B
	}
	for x := 0; x < len(terms); x++ {
		for y := x; y < len(terms); y++ {
			i := terms[x].i
			j := terms[y].i
			if i > j {
				i, j = j, i
			}
			v := weight * terms[x].c * terms[y].c
			if v == 0 {
				continue
			}
			a.keys = append(a.keys, int64(i)*int64(a.n)+int64(j))
			a.vals = append(a.vals, v)
		}
	}
}

// atlasCSR is a symmetric sparse matrix stored as its lower triangle in
// compressed rows. mul performs the symmetric product.
type atlasCSR struct {
	n        int
	row      []int32
	col      []int32
	val      []float64
	diag     []float64
	nonzeros int
}

func (a *atlasAssembler) matrix() *atlasCSR {
	m := &atlasCSR{n: a.n}
	order := make([]int, len(a.keys))
	for i := range order {
		order[i] = i
	}
	sort.Slice(order, func(x, y int) bool { return a.keys[order[x]] < a.keys[order[y]] })

	m.row = make([]int32, a.n+1)
	m.diag = make([]float64, a.n)
	entriesCol := make([]int32, 0, len(a.keys))
	entriesVal := make([]float64, 0, len(a.keys))
	var prev int64 = -1
	for _, oi := range order {
		key := a.keys[oi]
		if key == prev {
			entriesVal[len(entriesVal)-1] += a.vals[oi]
			continue
		}
		prev = key
		i := int32(key / int64(a.n))
		j := int32(key % int64(a.n))
		entriesCol = append(entriesCol, j)
		entriesVal = append(entriesVal, a.vals[oi])
		m.row[i+1]++
	}
	var total int32
	for i := 0; i < a.n; i++ {
		c := m.row[i+1]
		m.row[i] = total
		total += c
	}
	m.row[a.n] = total
	m.col = make([]int32, len(entriesCol))
	m.val = make([]float64, len(entriesVal))
	copy(m.col, entriesCol)
	copy(m.val, entriesVal)
	for i := 0; i < a.n; i++ {
		for k := m.row[i]; k < m.row[i+1]; k++ {
			if int(m.col[k]) == i {
				m.diag[i] = m.val[k]
			}
		}
	}
	// Nonzeros counts the full normal matrix, including both halves of every
	// symmetric off-diagonal entry.
	m.nonzeros = 0
	for i := 0; i < a.n; i++ {
		for k := m.row[i]; k < m.row[i+1]; k++ {
			if m.val[k] == 0 {
				continue
			}
			if int(m.col[k]) == i {
				m.nonzeros++
			} else {
				m.nonzeros += 2
			}
		}
	}
	return m
}

// mul computes y = H x, using symmetry for entries (i,j), i != j.
func (m *atlasCSR) mul(x []float64, y []float64) {
	for i := range y {
		y[i] = 0
	}
	for i := 0; i < m.n; i++ {
		for k := m.row[i]; k < m.row[i+1]; k++ {
			j := m.col[k]
			v := m.val[k]
			if int(j) == i {
				y[i] += v * x[i]
			} else {
				y[i] += v * x[j]
				y[j] += v * x[i]
			}
		}
	}
}

func dotAtlas(a, b []float64) float64 {
	var s float64
	for i := range a {
		s += a[i] * b[i]
	}
	return s
}

// atlasCG solves H x_c = f_c for all three colour channels simultaneously with
// Jacobi-preconditioned conjugate gradients. It accepts only when the combined
// true residual norm sqrt(sum_c ||H x_c - f_c||^2) is within tolAbs.
func atlasCG(m *atlasCSR, f [3][]float64, tolAbs float64, maxIter int) ([3][]float64, int, bool) {
	var x [3][]float64
	if m.n == 0 {
		for c := range x {
			x[c] = []float64{}
		}
		return x, 0, true
	}
	var r [3][]float64
	for c := 0; c < 3; c++ {
		x[c] = make([]float64, m.n)
		r[c] = make([]float64, m.n)
		copy(r[c], f[c])
	}
	if combinedResidualAtlas(m, f, x) <= tolAbs {
		return x, 0, true
	}
	var z [3][]float64
	var p [3][]float64
	rz := 0.0
	for c := 0; c < 3; c++ {
		z[c] = make([]float64, m.n)
		p[c] = make([]float64, m.n)
		for i := 0; i < m.n; i++ {
			d := m.diag[i]
			if d == 0 {
				d = 1
			}
			z[c][i] = r[c][i] / d
			p[c][i] = z[c][i]
		}
		rz += dotAtlas(r[c], z[c])
	}
	var hp [3][]float64
	for c := range hp {
		hp[c] = make([]float64, m.n)
	}
	checkEvery := 8
	if m.n > 20000 {
		checkEvery = 32
	}
	for it := 1; it <= maxIter; it++ {
		php := 0.0
		for c := 0; c < 3; c++ {
			m.mul(p[c], hp[c])
			php += dotAtlas(p[c], hp[c])
		}
		if php <= 0 || math.IsNaN(php) || math.IsInf(php, 0) {
			return x, it, false
		}
		alpha := rz / php
		for c := 0; c < 3; c++ {
			for i := 0; i < m.n; i++ {
				x[c][i] += alpha * p[c][i]
				r[c][i] -= alpha * hp[c][i]
			}
		}
		if it%checkEvery == 0 || it == maxIter {
			if combinedResidualAtlas(m, f, x) <= tolAbs {
				return x, it, true
			}
		}
		rzNew := 0.0
		for c := 0; c < 3; c++ {
			for i := 0; i < m.n; i++ {
				d := m.diag[i]
				if d == 0 {
					d = 1
				}
				z[c][i] = r[c][i] / d
			}
			rzNew += dotAtlas(r[c], z[c])
		}
		beta := rzNew / rz
		for c := 0; c < 3; c++ {
			for i := 0; i < m.n; i++ {
				p[c][i] = z[c][i] + beta*p[c][i]
			}
		}
		rz = rzNew
	}
	if combinedResidualAtlas(m, f, x) <= tolAbs {
		return x, maxIter, true
	}
	return x, maxIter, false
}

// combinedResidualAtlas returns sqrt(sum_c ||H x_c - f_c||^2).
func combinedResidualAtlas(m *atlasCSR, f [3][]float64, x [3][]float64) float64 {
	y := make([]float64, m.n)
	var s float64
	for c := 0; c < 3; c++ {
		m.mul(x[c], y)
		for i := range y {
			r := y[i] - f[c][i]
			s += r * r
		}
	}
	return math.Sqrt(s)
}

// atlasInteriorEdges returns same-chart covered four-neighbor pairs, each
// undirected pair once.
func atlasInteriorEdges(cov *atlasCoverage) [][2]int32 {
	var result [][2]int32
	for y := 0; y < cov.height; y++ {
		for x := 0; x < cov.width; x++ {
			id := cov.id[y*cov.width+x]
			if id < 0 {
				continue
			}
			if x+1 < cov.width {
				q := cov.id[y*cov.width+x+1]
				if q >= 0 && cov.charts[id] == cov.charts[q] {
					result = append(result, [2]int32{id, q})
				}
			}
			if y+1 < cov.height {
				q := cov.id[(y+1)*cov.width+x]
				if q >= 0 && cov.charts[id] == cov.charts[q] {
					result = append(result, [2]int32{id, q})
				}
			}
		}
	}
	return result
}

// atlasBilinearRow builds a normalized bilinear row over texels at continuous
// texel-center coordinates (x,y), keeping only in-image taps covered by the
// given chart.
func atlasBilinearRow(cov *atlasCoverage, chart int32, cx, cy float64) ([]int32, []float64) {
	i0 := int(math.Floor(cx))
	j0 := int(math.Floor(cy))
	wx := cx - float64(i0)
	wy := cy - float64(j0)
	var indices []int32
	var weights []float64
	for dj := 0; dj < 2; dj++ {
		for di := 0; di < 2; di++ {
			wi := wx
			if di == 0 {
				wi = 1 - wx
			}
			wj := wy
			if dj == 0 {
				wj = 1 - wy
			}
			w := wi * wj
			if w == 0 {
				continue
			}
			i := i0 + di
			j := j0 + dj
			if i < 0 || i >= cov.width || j < 0 || j >= cov.height {
				continue
			}
			id := cov.id[j*cov.width+i]
			if id < 0 || cov.charts[id] != chart {
				continue
			}
			indices = append(indices, id)
			weights = append(weights, w)
		}
	}
	var sum float64
	for _, w := range weights {
		sum += w
	}
	if sum == 0 {
		return nil, nil
	}
	for k := range weights {
		weights[k] /= sum
	}
	return indices, weights
}

func addAtlasSeamRows(asm *atlasAssembler, cov *atlasCoverage, mesh AtlasMesh, seamWeight float64) {
	edges, err := validateAtlasTopology(mesh)
	if err != nil {
		return // already validated earlier
	}
	// Iterate in a fixed order so floating-point accumulation is reproducible.
	keys := make([]atlasEdgeKey, 0, len(edges))
	for k := range edges {
		keys = append(keys, k)
	}
	sort.Slice(keys, func(i, j int) bool {
		if keys[i].a != keys[j].a {
			return keys[i].a < keys[j].a
		}
		return keys[i].b < keys[j].b
	})
	for _, k := range keys {
		uses := edges[k]
		if len(uses) != 2 {
			continue
		}
		a, b := uses[0], uses[1]
		if a.uvA == b.uvA && a.uvB == b.uvB {
			continue // same chart; not a seam
		}
		// UV edge length in texel coordinates on both sides.
		la := math.Hypot((a.uvB.X-a.uvA.X)*float64(cov.width), (a.uvB.Y-a.uvA.Y)*float64(cov.height))
		lb := math.Hypot((b.uvB.X-b.uvA.X)*float64(cov.width), (b.uvB.Y-b.uvA.Y)*float64(cov.height))
		n := int(math.Ceil(math.Max(la, lb)))
		if n < 1 {
			n = 1
		}
		chartA := cov.faceChart[a.face]
		chartB := cov.faceChart[b.face]
		for k := 0; k < n; k++ {
			t := (float64(k) + 0.5) / float64(n)
			uva := a.uvA.Lerp(a.uvB, t)
			uvb := b.uvA.Lerp(b.uvB, t)
			rowA, wA := atlasBilinearRow(cov, chartA, uva.X*float64(cov.width)-0.5, uva.Y*float64(cov.height)-0.5)
			rowB, wB := atlasBilinearRow(cov, chartB, uvb.X*float64(cov.width)-0.5, uvb.Y*float64(cov.height)-0.5)
			if len(rowA) == 0 || len(rowB) == 0 {
				continue
			}
			idx := make([]int32, 0, len(rowA)+len(rowB))
			coef := make([]float64, 0, len(rowA)+len(rowB))
			for m := range rowA {
				idx = append(idx, rowA[m])
				coef = append(coef, wA[m])
			}
			for m := range rowB {
				idx = append(idx, rowB[m])
				coef = append(coef, -wB[m])
			}
			asm.addRow(idx, coef, seamWeight/float64(n), Color{})
		}
	}
}

// atlasSourceMatchesMesh verifies the reconstruction mesh equals the captured
// geometry and UVs value for value.
func atlasSourceMatchesMesh(mesh AtlasMesh, src *AtlasSource) error {
	if len(mesh.Positions) != len(src.positions) || len(mesh.Faces) != len(src.faces) {
		return fmt.Errorf("atlas: mesh does not match captured source")
	}
	for i := range mesh.Positions {
		if mesh.Positions[i] != src.positions[i] {
			return fmt.Errorf("atlas: position %d does not match captured source", i)
		}
	}
	for i := range mesh.Faces {
		if mesh.Faces[i] != src.faces[i] {
			return fmt.Errorf("atlas: face %d does not match captured source", i)
		}
	}
	return nil
}

// ReconstructAtlas reconstructs a global atlas from captured sources.
func ReconstructAtlas(mesh AtlasMesh, sources []*AtlasSource, options AtlasOptions) (*AtlasResult, error) {
	if options.Width <= 0 || options.Height <= 0 {
		return nil, fmt.Errorf("atlas: atlas size must be positive")
	}
	if !(options.SeamWeight > 0) || math.IsNaN(options.SeamWeight) || math.IsInf(options.SeamWeight, 0) {
		return nil, fmt.Errorf("atlas: SeamWeight must be finite and positive")
	}
	if !(options.Tolerance > 0 && options.Tolerance < 1) {
		return nil, fmt.Errorf("atlas: Tolerance must be in (0,1)")
	}
	if options.MaxIterations <= 0 {
		return nil, fmt.Errorf("atlas: MaxIterations must be positive")
	}
	if err := validateAtlasMesh(mesh); err != nil {
		return nil, err
	}
	for _, src := range sources {
		if src == nil {
			return nil, fmt.Errorf("atlas: nil source")
		}
		if err := atlasSourceMatchesMesh(mesh, src); err != nil {
			return nil, err
		}
	}

	width, height := options.Width, options.Height
	cov, err := buildAtlasCoverage(mesh, sources, width, height)
	if err != nil {
		return nil, err
	}

	n := len(cov.texels)
	if n == 0 {
		return &AtlasResult{
			Width:   width,
			Height:  height,
			RGB:     make([]Color, width*height),
			Covered: make([]bool, width*height),
		}, nil
	}

	asm := newAtlasAssembler(n)

	// Data rows.
	for si := range sources {
		for p := 0; p < n; p++ {
			if w := cov.obsW[si][p]; w > 0 {
				asm.addRow([]int32{int32(p)}, []float64{1}, w, cov.obsC[si][p])
			}
		}
	}
	// Same-chart four-neighbor gradient rows, each undirected edge once.
	for _, e := range atlasInteriorEdges(cov) {
		p, q := e[0], e[1]
		for si := range sources {
			wp := cov.obsW[si][p]
			wq := cov.obsW[si][q]
			if wp <= 0 || wq <= 0 {
				continue
			}
			rhs := cov.obsC[si][p].Sub(cov.obsC[si][q])
			asm.addRow([]int32{p, q}, []float64{1, -1}, math.Min(wp, wq), rhs)
		}
	}
	// Seam rows.
	addAtlasSeamRows(asm, cov, mesh, options.SeamWeight)
	// Fixed zero-prior regularizer.
	for p := 0; p < n; p++ {
		asm.addRow([]int32{int32(p)}, []float64{1}, atlasPrior, Color{})
	}

	H := asm.matrix()

	fs := [3][]float64{asm.fR, asm.fG, asm.fB}
	fn := math.Sqrt(dotAtlas(asm.fR, asm.fR) + dotAtlas(asm.fG, asm.fG) + dotAtlas(asm.fB, asm.fB))

	res := &AtlasResult{Width: width, Height: height, Nonzeros: H.nonzeros}
	xs, iters, ok := atlasCG(H, fs, options.Tolerance*math.Max(1, fn), options.MaxIterations)
	if !ok {
		return nil, fmt.Errorf("atlas: solver did not converge within %d iterations", options.MaxIterations)
	}
	res.Iterations = iters

	// Final relative residual from the converged solution, all channels.
	var rsum, fsum float64
	y := make([]float64, H.n)
	for c := 0; c < 3; c++ {
		H.mul(xs[c], y)
		for i := range y {
			r := y[i] - fs[c][i]
			rsum += r * r
		}
		fsum += dotAtlas(fs[c], fs[c])
	}
	res.RelativeResidual = math.Sqrt(rsum) / math.Max(1, math.Sqrt(fsum))
	if res.RelativeResidual > options.Tolerance {
		return nil, fmt.Errorf("atlas: residual %.3g exceeds tolerance %.3g", res.RelativeResidual, options.Tolerance)
	}

	res.RGB = make([]Color, width*height)
	res.Covered = make([]bool, width*height)
	for idx := 0; idx < width*height; idx++ {
		id := cov.id[idx]
		if id < 0 {
			continue
		}
		res.Covered[idx] = true
		res.RGB[idx] = Color{R: xs[0][id], G: xs[1][id], B: xs[2][id], A: 1}
	}
	return res, nil
}

package fauxgl

import (
	"fmt"
	"math"
	"sort"
)

const (
	atlasBaryEps  = 1e-9
	atlasDepthEps = 1e-8
	atlasRegCoef  = 1e-4
)

func atlasCross2(a, b Vector) float64 {
	return a.X*b.Y - a.Y*b.X
}

// atlasBarycentric returns the three barycentric weights of q in the 2D
// triangle s0,s1,s2. The weights are returned in vertex order without any
// winding correction.
func atlasBarycentric(s0, s1, s2, q Vector) (Vector, bool) {
	area := atlasCross2(s1.Sub(s0), s2.Sub(s0))
	if area == 0 || !atlasFinite(area) {
		return Vector{}, false
	}
	b0 := atlasCross2(s1.Sub(q), s2.Sub(q)) / area
	b1 := atlasCross2(s2.Sub(q), s0.Sub(q)) / area
	b2 := atlasCross2(s0.Sub(q), s1.Sub(q)) / area
	return Vector{b0, b1, b2}, true
}

// atlasEdgeTopLeft reports whether the directed edge a->b is inclusive under
// the top-left rule with screen y pointing down: horizontal edges going right
// and non-horizontal edges going up are inclusive.
func atlasEdgeTopLeft(a, b Vector) bool {
	dy := b.Y - a.Y
	if dy < 0 {
		return true
	}
	if dy > 0 {
		return false
	}
	return b.X > a.X
}

// atlasTexelInside applies the top-left half-open rule to canonical barycentric
// weights (the triangle has positive 2D area and s is in that orientation).
func atlasTexelInside(s [3]Vector, b Vector) bool {
	weights := [3]float64{b.X, b.Y, b.Z}
	for k := 0; k < 3; k++ {
		if weights[k] < -atlasBaryEps {
			return false
		}
	}
	for k := 0; k < 3; k++ {
		if math.Abs(weights[k]) > atlasBaryEps {
			continue
		}
		a := s[(k+1)%3]
		c := s[(k+2)%3]
		if !atlasEdgeTopLeft(a, c) {
			return false
		}
	}
	return true
}

type atlasTexel struct {
	x, y  int
	face  int
	chart int
	bary  Vector
}

type atlasProjFace struct {
	s     [3]Vector
	depth [3]float64
	area  float64
	valid bool
}

type atlasSample struct {
	w float64
	c [3]float64
}

type atlasRow struct {
	idx  []int32
	coef []float64
	b    [3]float64
}

// atlasEdgeKey identifies a directed UV edge on a shared position edge.
type atlasEdgeKey struct {
	a, b int
	ua   Vector
	ub   Vector
}

type atlasEdgeUse struct {
	face int
	e    int
}

type atlasRecon struct {
	mesh    AtlasMesh
	sources []*AtlasSource
	width   int
	height  int
	faces   int
	charts  []int
	texels  []atlasTexel
	cover   []int
	proj    []atlasProjFace
	obs     []atlasSample
	rows    []atlasRow
	reg     float64
}

func atlasFind(parent []int, x int) int {
	for parent[x] != x {
		parent[x] = parent[parent[x]]
		x = parent[x]
	}
	return x
}

func atlasUnion(parent []int, a, b int) {
	ra := atlasFind(parent, a)
	rb := atlasFind(parent, b)
	if ra == rb {
		return
	}
	if ra < rb {
		parent[rb] = ra
	} else {
		parent[ra] = rb
	}
}

func validateAtlasSources(mesh AtlasMesh, sources []*AtlasSource) error {
	for si, src := range sources {
		if src == nil {
			return fmt.Errorf("atlas source %d is nil", si)
		}
		if len(src.positions) != len(mesh.Positions) || len(src.faces) != len(mesh.Faces) {
			return fmt.Errorf("atlas source %d geometry does not match mesh", si)
		}
		for i := range mesh.Positions {
			if src.positions[i] != mesh.Positions[i] {
				return fmt.Errorf("atlas source %d position %d does not match mesh", si, i)
			}
		}
		for i := range mesh.Faces {
			if src.faces[i] != mesh.Faces[i] {
				return fmt.Errorf("atlas source %d face %d does not match mesh", si, i)
			}
		}
		if src.width <= 0 || src.height <= 0 || len(src.rgb) != src.width*src.height || len(src.depth) != src.width*src.height {
			return fmt.Errorf("atlas source %d has an invalid snapshot", si)
		}
		for _, c := range src.rgb {
			if !atlasFiniteColorRGB(c) {
				return fmt.Errorf("atlas source %d has a non-finite pixel", si)
			}
		}
	}
	return nil
}

// AverageAtlasObservations returns the per-texel weighted average of the
// accepted source observations, with no gradient or seam coupling. It shares
// the visibility and bilinear-tap logic of ReconstructAtlas and exists so
// callers can compare a local average against the global solve. Unobserved
// texels are transparent, matching AtlasResult.RGB.
func AverageAtlasObservations(mesh AtlasMesh, sources []*AtlasSource, options AtlasOptions) (*AtlasResult, error) {
	if err := validateAtlasGeometry(mesh); err != nil {
		return nil, err
	}
	if err := validateAtlasSources(mesh, sources); err != nil {
		return nil, err
	}
	if options.Width <= 0 || options.Height <= 0 {
		return nil, fmt.Errorf("atlas size must be positive")
	}
	r := &atlasRecon{
		mesh:    mesh,
		sources: sources,
		width:   options.Width,
		height:  options.Height,
		faces:   len(mesh.Faces),
		reg:     atlasRegCoef,
	}
	result := &AtlasResult{
		Width:   options.Width,
		Height:  options.Height,
		RGB:     make([]Color, options.Width*options.Height),
		Covered: make([]bool, options.Width*options.Height),
	}
	if err := r.buildCoverage(1); err != nil {
		return nil, err
	}
	if len(r.texels) == 0 {
		return result, nil
	}
	r.buildProjections()
	r.buildObservations()
	for i := range r.texels {
		t := &r.texels[i]
		k := t.y*r.width + t.x
		result.Covered[k] = true
		var sum float64
		var c [3]float64
		for si := range r.sources {
			a := r.obs[si*len(r.texels)+i]
			if a.w <= 0 {
				continue
			}
			sum += a.w
			for ch := 0; ch < 3; ch++ {
				c[ch] += a.w * a.c[ch]
			}
		}
		if sum > 0 {
			result.RGB[k] = Color{c[0] / sum, c[1] / sum, c[2] / sum, 1}
		}
	}
	return result, nil
}

// ReconstructAtlas solves the global atlas system described by the contract.
func ReconstructAtlas(mesh AtlasMesh, sources []*AtlasSource, options AtlasOptions) (*AtlasResult, error) {
	if options.Width <= 0 || options.Height <= 0 {
		return nil, fmt.Errorf("atlas size must be positive")
	}
	if !(options.SeamWeight > 0) || math.IsInf(options.SeamWeight, 0) || math.IsNaN(options.SeamWeight) {
		return nil, fmt.Errorf("atlas seam weight must be a finite positive number")
	}
	if !(options.Tolerance > 0) || !(options.Tolerance < 1) || math.IsNaN(options.Tolerance) {
		return nil, fmt.Errorf("atlas tolerance must be in (0,1)")
	}
	if options.MaxIterations <= 0 {
		return nil, fmt.Errorf("atlas max iterations must be positive")
	}
	if err := validateAtlasGeometry(mesh); err != nil {
		return nil, err
	}
	if err := validateAtlasSources(mesh, sources); err != nil {
		return nil, err
	}

	r := &atlasRecon{
		mesh:    mesh,
		sources: sources,
		width:   options.Width,
		height:  options.Height,
		faces:   len(mesh.Faces),
		reg:     atlasRegCoef,
	}

	result := &AtlasResult{
		Width:   options.Width,
		Height:  options.Height,
		RGB:     make([]Color, options.Width*options.Height),
		Covered: make([]bool, options.Width*options.Height),
	}

	if err := r.buildCoverage(options.SeamWeight); err != nil {
		return nil, err
	}
	if len(r.texels) == 0 {
		return result, nil
	}

	r.buildProjections()
	r.buildObservations()
	r.buildRows()

	x, iterations, residual, err := r.solve(options.MaxIterations, options.Tolerance)
	if err != nil {
		return nil, err
	}

	n := len(r.texels)
	for i := range r.texels {
		t := &r.texels[i]
		k := t.y*r.width + t.x
		result.Covered[k] = true
		result.RGB[k] = Color{x[0*n+i], x[1*n+i], x[2*n+i], 1}
	}
	result.Iterations = iterations
	result.RelativeResidual = residual
	result.Nonzeros = r.countNonzeros()
	return result, nil
}

func (r *atlasRecon) addRow(rb *atlasRowBuilder) {
	idx, coef := mergeAtlasRow(rb.idx, rb.coef)
	if len(idx) == 0 {
		return
	}
	r.rows = append(r.rows, atlasRow{idx: idx, coef: coef, b: rb.b})
}

type atlasRowBuilder struct {
	idx  []int32
	coef []float64
	b    [3]float64
}

func (rb *atlasRowBuilder) reset() {
	rb.idx = rb.idx[:0]
	rb.coef = rb.coef[:0]
	rb.b = [3]float64{}
}

func (rb *atlasRowBuilder) add(idx int, coef float64) {
	if coef == 0 {
		return
	}
	for k, v := range rb.idx {
		if int(v) == idx {
			rb.coef[k] += coef
			return
		}
	}
	rb.idx = append(rb.idx, int32(idx))
	rb.coef = append(rb.coef, coef)
}

func (rb *atlasRowBuilder) scale(s float64) {
	for i := range rb.coef {
		rb.coef[i] *= s
	}
}

func mergeAtlasRow(idx []int32, coef []float64) ([]int32, []float64) {
	outIdx := make([]int32, 0, len(idx))
	outCoef := make([]float64, 0, len(coef))
	for i, ix := range idx {
		found := false
		for j, oi := range outIdx {
			if oi == ix {
				outCoef[j] += coef[i]
				found = true
				break
			}
		}
		if !found {
			outIdx = append(outIdx, ix)
			outCoef = append(outCoef, coef[i])
		}
	}
	// drop entries that cancelled completely
	n := 0
	for i := range outIdx {
		if outCoef[i] != 0 {
			outIdx[n] = outIdx[i]
			outCoef[n] = outCoef[i]
			n++
		}
	}
	return outIdx[:n], outCoef[:n]
}

func (r *atlasRecon) buildCoverage(seamWeight float64) error {
	w, h := r.width, r.height
	parent := make([]int, r.faces)
	for i := range parent {
		parent[i] = i
	}

	edgeFaces := make(map[atlasEdgeKey]int)
	edgeUses := make(map[[2]int][]atlasEdgeUse)
	seenFaces := make(map[[3]int]bool)
	for fi, f := range r.mesh.Faces {
		tri := [3]int{f.Position[0], f.Position[1], f.Position[2]}
		sort.Ints(tri[:])
		if seenFaces[tri] {
			return fmt.Errorf("atlas mesh has duplicate faces")
		}
		seenFaces[tri] = true
		for e := 0; e < 3; e++ {
			ia := f.Position[e]
			ib := f.Position[(e+1)%3]
			key := atlasEdgeKey{ia, ib, f.UV[e], f.UV[(e+1)%3]}
			rev := atlasEdgeKey{ib, ia, key.ub, key.ua}
			// An edge is shared geometry when both faces use the same pair of
			// position indexes, whichever direction each face traverses it in.
			if other, ok := edgeFaces[rev]; ok {
				atlasUnion(parent, fi, other)
			} else if other, ok := edgeFaces[key]; ok && other != fi {
				atlasUnion(parent, fi, other)
			}
			edgeFaces[key] = fi
			lo, hi := ia, ib
			if lo > hi {
				lo, hi = hi, lo
			}
			gk := [2]int{lo, hi}
			edgeUses[gk] = append(edgeUses[gk], atlasEdgeUse{fi, e})
		}
	}
	for _, uses := range edgeUses {
		if len(uses) > 2 {
			return fmt.Errorf("atlas mesh has a non-manifold edge")
		}
		if len(uses) == 2 && uses[0].face == uses[1].face {
			return fmt.Errorf("atlas mesh has duplicate faces")
		}
	}

	r.charts = make([]int, r.faces)
	for i := range r.charts {
		r.charts[i] = atlasFind(parent, i)
	}

	r.cover = make([]int, w*h)
	for i := range r.cover {
		r.cover[i] = -1
	}

	for fi, f := range r.mesh.Faces {
		s := [3]Vector{
			{f.UV[0].X * float64(w), f.UV[0].Y * float64(h), 0},
			{f.UV[1].X * float64(w), f.UV[1].Y * float64(h), 0},
			{f.UV[2].X * float64(w), f.UV[2].Y * float64(h), 0},
		}
		area := atlasCross2(s[1].Sub(s[0]), s[2].Sub(s[0]))
		if math.Abs(area) <= 1e-12 {
			continue
		}
		minx := int(math.Floor(math.Min(s[0].X, math.Min(s[1].X, s[2].X))))
		maxx := int(math.Ceil(math.Max(s[0].X, math.Max(s[1].X, s[2].X))))
		miny := int(math.Floor(math.Min(s[0].Y, math.Min(s[1].Y, s[2].Y))))
		maxy := int(math.Ceil(math.Max(s[0].Y, math.Max(s[1].Y, s[2].Y))))
		if minx < 0 {
			minx = 0
		}
		if miny < 0 {
			miny = 0
		}
		if maxx > w-1 {
			maxx = w - 1
		}
		if maxy > h-1 {
			maxy = h - 1
		}
		for y := miny; y <= maxy; y++ {
			for x := minx; x <= maxx; x++ {
				q := Vector{float64(x) + 0.5, float64(y) + 0.5, 0}
				b, ok := atlasBarycentric(s[0], s[1], s[2], q)
				if !ok {
					continue
				}
				cs := s
				cb := b
				if area < 0 {
					cs[1], cs[2] = cs[2], cs[1]
					cb.Y, cb.Z = cb.Z, cb.Y
				}
				if !atlasTexelInside(cs, cb) {
					continue
				}
				k := y*w + x
				if r.cover[k] >= 0 {
					return fmt.Errorf("atlas UV triangles with positive area overlap")
				}
				r.cover[k] = len(r.texels)
				r.texels = append(r.texels, atlasTexel{
					x: x, y: y, face: fi, chart: r.charts[fi], bary: b,
				})
			}
		}
	}

	r.buildSeams(edgeUses, seamWeight)
	return nil
}

func (r *atlasRecon) buildProjections() {
	r.proj = make([]atlasProjFace, len(r.sources)*r.faces)
	for si, src := range r.sources {
		for fi, f := range r.mesh.Faces {
			pf := atlasProjFace{}
			valid := true
			for k := 0; k < 3; k++ {
				p := r.mesh.Positions[f.Position[k]]
				out := src.matrix.MulPositionW(p)
				if !atlasFinite(out.X) || !atlasFinite(out.Y) || !atlasFinite(out.Z) || !atlasFinite(out.W) || out.W <= 0 {
					valid = false
					break
				}
				pf.s[k] = Vector{
					(out.X/out.W + 1) * float64(src.width) / 2,
					(1 - out.Y/out.W) * float64(src.height) / 2,
					0,
				}
				pf.depth[k] = (out.Z/out.W + 1) / 2
			}
			if valid {
				pf.area = atlasCross2(pf.s[1].Sub(pf.s[0]), pf.s[2].Sub(pf.s[0]))
				valid = pf.area != 0 && atlasFinite(pf.area)
			}
			pf.valid = valid
			r.proj[si*r.faces+fi] = pf
		}
	}
}

func (r *atlasRecon) buildObservations() {
	if len(r.sources) == 0 {
		return
	}
	T := len(r.texels)
	r.obs = make([]atlasSample, len(r.sources)*T)
	for ti := range r.texels {
		t := &r.texels[ti]
		f := r.mesh.Faces[t.face]
		p0 := r.mesh.Positions[f.Position[0]]
		p1 := r.mesh.Positions[f.Position[1]]
		p2 := r.mesh.Positions[f.Position[2]]
		P := p0.MulScalar(t.bary.X).Add(p1.MulScalar(t.bary.Y)).Add(p2.MulScalar(t.bary.Z))
		for si, src := range r.sources {
			r.obs[si*T+ti] = r.observeTexel(src, si, t.face, P)
		}
	}
}

func (r *atlasRecon) observeTexel(src *AtlasSource, si, face int, P Vector) atlasSample {
	pf := r.proj[si*r.faces+face]
	if !pf.valid {
		return atlasSample{}
	}
	out := src.matrix.MulPositionW(P)
	if !atlasFinite(out.X) || !atlasFinite(out.Y) || !atlasFinite(out.Z) || !atlasFinite(out.W) || out.W <= 0 {
		return atlasSample{}
	}
	if out.Outside() {
		// w > 0 here, so this is exactly the six-face frustum test.
		return atlasSample{}
	}
	sx := (out.X/out.W + 1) * float64(src.width) / 2
	sy := (1 - out.Y/out.W) * float64(src.height) / 2
	locX := sx - 0.5
	locY := sy - 0.5
	x0 := int(math.Floor(locX))
	y0 := int(math.Floor(locY))
	fx := locX - float64(x0)
	fy := locY - float64(y0)

	sample := atlasSample{}
	for jj := 0; jj < 2; jj++ {
		for ii := 0; ii < 2; ii++ {
			wx := 1 - fx
			wy := 1 - fy
			if ii == 1 {
				wx = fx
			}
			if jj == 1 {
				wy = fy
			}
			wt := wx * wy
			if wt == 0 {
				continue
			}
			i := x0 + ii
			j := y0 + jj
			if i < 0 || i >= src.width || j < 0 || j >= src.height {
				continue
			}
			captured := src.depth[j*src.width+i]
			if captured == math.MaxFloat64 {
				continue
			}
			q := Vector{float64(i) + 0.5, float64(j) + 0.5, 0}
			b, ok := atlasBarycentric(pf.s[0], pf.s[1], pf.s[2], q)
			if !ok {
				continue
			}
			depth := b.X*pf.depth[0] + b.Y*pf.depth[1] + b.Z*pf.depth[2]
			if depth > captured+atlasDepthEps {
				continue
			}
			c := src.rgb[j*src.width+i]
			sample.w += wt
			sample.c[0] += wt * c.R
			sample.c[1] += wt * c.G
			sample.c[2] += wt * c.B
		}
	}
	if sample.w > 0 {
		sample.c[0] /= sample.w
		sample.c[1] /= sample.w
		sample.c[2] /= sample.w
	}
	return sample
}

func (r *atlasRecon) buildRows() {
	T := len(r.texels)
	rb := &atlasRowBuilder{}

	// Data rows: sum over sources of w_sp * |x_p - c_sp|^2, stored as
	// sqrt(w_sp) * x_p = sqrt(w_sp) * c_sp.
	for ti := 0; ti < T; ti++ {
		for si := range r.sources {
			a := r.obs[si*T+ti]
			if a.w <= 0 {
				continue
			}
			s := math.Sqrt(a.w)
			rb.reset()
			rb.add(ti, s)
			rb.b = [3]float64{s * a.c[0], s * a.c[1], s * a.c[2]}
			r.addRow(rb)
		}
	}

	// Gradient rows across 4-adjacent covered texels that share a chart.
	for ti := 0; ti < T; ti++ {
		t := &r.texels[ti]
		neighbors := [2][2]int{{t.x + 1, t.y}, {t.x, t.y + 1}}
		for _, n := range neighbors {
			if n[0] < 0 || n[0] >= r.width || n[1] < 0 || n[1] >= r.height {
				continue
			}
			tj := r.cover[n[1]*r.width+n[0]]
			if tj < 0 {
				continue
			}
			if r.texels[tj].chart != t.chart {
				continue
			}
			for si := range r.sources {
				a := r.obs[si*T+ti]
				b := r.obs[si*T+tj]
				if a.w <= 0 || b.w <= 0 {
					continue
				}
				m := math.Min(a.w, b.w)
				s := math.Sqrt(m)
				rb.reset()
				rb.add(ti, s)
				rb.add(tj, -s)
				rb.b = [3]float64{
					s * (a.c[0] - b.c[0]),
					s * (a.c[1] - b.c[1]),
					s * (a.c[2] - b.c[2]),
				}
				r.addRow(rb)
			}
		}
	}
}

// atlasBilinearRow fills normalized bilinear weights for a location given in
// texel-index space (x = u*W - 0.5) using only covered texels of the chart.
func (r *atlasRecon) atlasBilinearRow(locX, locY float64, chart int, rb *atlasRowBuilder) {
	rb.reset()
	x0 := int(math.Floor(locX))
	y0 := int(math.Floor(locY))
	fx := locX - float64(x0)
	fy := locY - float64(y0)
	var sum float64
	for jj := 0; jj < 2; jj++ {
		for ii := 0; ii < 2; ii++ {
			wx := 1 - fx
			wy := 1 - fy
			if ii == 1 {
				wx = fx
			}
			if jj == 1 {
				wy = fy
			}
			wt := wx * wy
			if wt == 0 {
				continue
			}
			x := x0 + ii
			y := y0 + jj
			if x < 0 || x >= r.width || y < 0 || y >= r.height {
				continue
			}
			t := r.cover[y*r.width+x]
			if t < 0 || r.texels[t].chart != chart {
				continue
			}
			rb.add(t, wt)
			sum += wt
		}
	}
	if sum == 0 {
		rb.idx = rb.idx[:0]
		rb.coef = rb.coef[:0]
		return
	}
	for i := range rb.coef {
		rb.coef[i] /= sum
	}
}

func atlasUVAt(f AtlasFace, e int, pos int) Vector {
	if f.Position[e] == pos {
		return f.UV[e]
	}
	return f.UV[(e+1)%3]
}

func (r *atlasRecon) buildSeams(edgeUses map[[2]int][]atlasEdgeUse, seamWeight float64) {
	w, h := r.width, r.height
	keys := make([][2]int, 0, len(edgeUses))
	for k := range edgeUses {
		keys = append(keys, k)
	}
	sort.Slice(keys, func(i, j int) bool {
		if keys[i][0] != keys[j][0] {
			return keys[i][0] < keys[j][0]
		}
		return keys[i][1] < keys[j][1]
	})

	left := &atlasRowBuilder{}
	right := &atlasRowBuilder{}
	row := &atlasRowBuilder{}

	for _, gk := range keys {
		uses := edgeUses[gk]
		if len(uses) != 2 {
			continue
		}
		u0, u1 := uses[0], uses[1]
		f0 := r.mesh.Faces[u0.face]
		f1 := r.mesh.Faces[u1.face]
		posA, posB := gk[0], gk[1]
		a0 := atlasUVAt(f0, u0.e, posA)
		b0 := atlasUVAt(f0, u0.e, posB)
		a1 := atlasUVAt(f1, u1.e, posA)
		b1 := atlasUVAt(f1, u1.e, posB)
		// The shared edge is not a seam when its UV endpoints correspond on
		// both faces, whether the faces traverse it in the same or the
		// opposite direction.
		if (a0 == a1 && b0 == b1) || (a0 == b1 && b0 == a1) {
			continue
		}
		len0 := Vector{(b0.X - a0.X) * float64(w), (b0.Y - a0.Y) * float64(h), 0}.Length()
		len1 := Vector{(b1.X - a1.X) * float64(w), (b1.Y - a1.Y) * float64(h), 0}.Length()
		maxLen := math.Max(len0, len1)
		n := int(math.Ceil(maxLen))
		if n < 1 {
			n = 1
		}
		chart0 := r.charts[u0.face]
		chart1 := r.charts[u1.face]
		scale := math.Sqrt(seamWeight / float64(n))
		for k := 0; k < n; k++ {
			t := (float64(k) + 0.5) / float64(n)
			uv0 := a0.Add(b0.Sub(a0).MulScalar(t))
			uv1 := a1.Add(b1.Sub(a1).MulScalar(t))
			r.atlasBilinearRow(uv0.X*float64(w)-0.5, uv0.Y*float64(h)-0.5, chart0, left)
			if len(left.idx) == 0 {
				continue
			}
			r.atlasBilinearRow(uv1.X*float64(w)-0.5, uv1.Y*float64(h)-0.5, chart1, right)
			if len(right.idx) == 0 {
				continue
			}
			row.reset()
			for i := range left.idx {
				row.add(int(left.idx[i]), left.coef[i])
			}
			for i := range right.idx {
				row.add(int(right.idx[i]), -right.coef[i])
			}
			if len(row.idx) == 0 {
				continue
			}
			row.scale(scale)
			r.addRow(row)
		}
	}
}

func (r *atlasRecon) applyH(x []float64, out []float64) {
	for i := range out {
		out[i] = 0
	}
	for _, row := range r.rows {
		var d float64
		for k, ix := range row.idx {
			d += row.coef[k] * x[ix]
		}
		for k, ix := range row.idx {
			out[ix] += row.coef[k] * d
		}
	}
	for i := range out {
		out[i] += r.reg * x[i]
	}
}

func atlasDot(a, b []float64) float64 {
	var s float64
	for i := range a {
		s += a[i] * b[i]
	}
	return s
}

func atlasNorm(a []float64) float64 {
	return math.Sqrt(atlasDot(a, a))
}

// atlasPCG solves (A^T A + reg I) x = f with Jacobi preconditioned conjugate
// gradients, starting from x. It returns the number of iterations used and
// whether the residual target was met.
func (r *atlasRecon) atlasPCG(f, diag, x []float64, maxIter int, target float64) (int, bool) {
	n := len(f)
	rr := make([]float64, n)
	r.applyH(x, rr)
	for i := range rr {
		rr[i] = f[i] - rr[i]
	}
	resNorm := atlasNorm(rr)
	if resNorm <= target {
		return 0, true
	}
	z := make([]float64, n)
	p := make([]float64, n)
	ap := make([]float64, n)
	for i := range z {
		if diag[i] > 0 {
			z[i] = rr[i] / diag[i]
		} else {
			z[i] = rr[i]
		}
	}
	copy(p, z)
	rz := atlasDot(rr, z)
	iters := 0
	for it := 1; it <= maxIter; it++ {
		iters = it
		r.applyH(p, ap)
		denom := atlasDot(p, ap)
		if denom <= 0 || !atlasFinite(denom) {
			break
		}
		alpha := rz / denom
		for i := range x {
			x[i] += alpha * p[i]
			rr[i] -= alpha * ap[i]
		}
		resNorm = atlasNorm(rr)
		if resNorm <= target {
			return iters, true
		}
		for i := range z {
			if diag[i] > 0 {
				z[i] = rr[i] / diag[i]
			} else {
				z[i] = rr[i]
			}
		}
		rzNew := atlasDot(rr, z)
		if rz == 0 || !atlasFinite(rzNew) {
			break
		}
		beta := rzNew / rz
		for i := range p {
			p[i] = z[i] + beta*p[i]
		}
		rz = rzNew
	}
	return iters, resNorm <= target
}

// solve runs a preconditioned CG solve for each color channel and verifies the
// result against a freshly recomputed normal-equation residual.
func (r *atlasRecon) solve(maxIter int, tolerance float64) ([]float64, int, float64, error) {
	n := len(r.texels)
	diag := make([]float64, n)
	for _, row := range r.rows {
		for k, ix := range row.idx {
			diag[ix] += row.coef[k] * row.coef[k]
		}
	}
	for i := range diag {
		diag[i] += r.reg
	}

	f := make([][]float64, 3)
	for ch := 0; ch < 3; ch++ {
		f[ch] = make([]float64, n)
	}
	for _, row := range r.rows {
		for k, ix := range row.idx {
			for ch := 0; ch < 3; ch++ {
				f[ch][ix] += row.coef[k] * row.b[ch]
			}
		}
	}

	var fNormSq float64
	for ch := 0; ch < 3; ch++ {
		fNormSq += atlasDot(f[ch], f[ch])
	}
	den := math.Max(1, math.Sqrt(fNormSq))
	target := tolerance * den / math.Sqrt(3)
	// Ask CG for a slightly tighter residual so the verified residual, which
	// is recomputed independently, also lands under the tolerance.
	solveTarget := target * 0.5

	x := make([]float64, 3*n)
	maxIters := 0
	for ch := 0; ch < 3; ch++ {
		sol := x[ch*n : (ch+1)*n]
		iters, ok := r.atlasPCG(f[ch], diag, sol, maxIter, solveTarget)
		if iters > maxIters {
			maxIters = iters
		}
		if !ok {
			return nil, 0, 0, fmt.Errorf("atlas solver did not converge within %d iterations", maxIter)
		}
	}

	// Recompute the normal-equation residual from the final solution, using a
	// single three-channel residual norm over max(1, ||f||_2).
	var resSq float64
	tmp := make([]float64, n)
	out := make([]float64, n)
	for ch := 0; ch < 3; ch++ {
		copy(tmp, x[ch*n:(ch+1)*n])
		r.applyH(tmp, out)
		for i := range out {
			d := out[i] - f[ch][i]
			resSq += d * d
		}
	}
	residual := math.Sqrt(resSq) / den
	if residual > tolerance {
		return nil, 0, 0, fmt.Errorf("atlas solver residual %g exceeds tolerance %g", residual, tolerance)
	}
	return x, maxIters, residual, nil
}
func (r *atlasRecon) countNonzeros() int {
	n := len(r.texels)
	// diagonal from A^T A plus the zero-prior regularization
	diag := make([]float64, n)
	for _, row := range r.rows {
		for k, ix := range row.idx {
			diag[ix] += row.coef[k] * row.coef[k]
		}
	}
	type pair struct{ a, b int32 }
	off := make(map[pair]float64)
	for _, row := range r.rows {
		for i := 0; i < len(row.idx); i++ {
			for j := i + 1; j < len(row.idx); j++ {
				a, b := row.idx[i], row.idx[j]
				if a > b {
					a, b = b, a
				}
				off[pair{a, b}] += row.coef[i] * row.coef[j]
			}
		}
	}
	count := 0
	for _, d := range diag {
		if d+r.reg != 0 {
			count++
		}
	}
	for _, v := range off {
		if v != 0 {
			count += 2
		}
	}
	return count
}

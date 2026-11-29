package fauxgl

// Independent, small-scale dense reference used by the atlas tests. It builds
// its own constraint system directly from the contract description instead of
// reusing the production row construction, so the two can be compared.

import (
	"math"
	"sort"
)

type refEdge struct {
	a, b int
}

type refSystem struct {
	w, h    int
	texels  []int // atlas texel index -> matrix column, -1 when uncovered
	columns []int // matrix column -> atlas texel index
	charts  []int // matrix column -> chart id
	rows    []refRow
}

type refRow struct {
	terms []refTerm
	b     [3]float64
}

type refTerm struct {
	col int
	c   float64
}

func refCross(a, b Vector) float64 { return a.X*b.Y - a.Y*b.X }

// refBary returns barycentric coordinates without winding correction.
func refBary(s0, s1, s2, q Vector) (Vector, bool) {
	area := refCross(s1.Sub(s0), s2.Sub(s0))
	if area == 0 {
		return Vector{}, false
	}
	b0 := refCross(s1.Sub(q), s2.Sub(q)) / area
	b1 := refCross(s2.Sub(q), s0.Sub(q)) / area
	b2 := refCross(s0.Sub(q), s1.Sub(q)) / area
	return Vector{b0, b1, b2}, true
}

// BuildReferenceSystem duplicates the contract's groups as a dense system.
func BuildReferenceSystem(mesh AtlasMesh, sources []*AtlasSource, options AtlasOptions) *refSystem {
	w, h := options.Width, options.Height
	sys := &refSystem{w: w, h: h, texels: make([]int, w*h)}
	for i := range sys.texels {
		sys.texels[i] = -1
	}

	// UV coverage. Face ownership is tracked separately to detect overlaps.
	faceOf := make([]int, w*h)
	for i := range faceOf {
		faceOf[i] = -1
	}
	chartOf := refCharts(mesh)
	faceTexel := make([][]int, len(mesh.Faces))
	for fi, f := range mesh.Faces {
		s := [3]Vector{
			{f.UV[0].X * float64(w), f.UV[0].Y * float64(h), 0},
			{f.UV[1].X * float64(w), f.UV[1].Y * float64(h), 0},
			{f.UV[2].X * float64(w), f.UV[2].Y * float64(h), 0},
		}
		area := refCross(s[1].Sub(s[0]), s[2].Sub(s[0]))
		if math.Abs(area) <= 1e-12 {
			continue
		}
		for y := 0; y < h; y++ {
			for x := 0; x < w; x++ {
				q := Vector{float64(x) + 0.5, float64(y) + 0.5, 0}
				b, ok := refBary(s[0], s[1], s[2], q)
				if !ok {
					continue
				}
				bb := b
				ss := s
				if area < 0 {
					ss[1], ss[2] = ss[2], ss[1]
					bb.Y, bb.Z = bb.Z, bb.Y
				}
				if !refInside(ss, bb) {
					continue
				}
				k := y*w + x
				sys.texels[k] = len(sys.columns)
				faceOf[k] = fi
				faceTexel[fi] = append(faceTexel[fi], k)
				sys.columns = append(sys.columns, k)
			}
		}
	}
	if len(sys.columns) == 0 {
		return sys
	}

	// Per-texel world position and face.
	worldPos := make([]Vector, len(sys.columns))
	texelFace := make([]int, len(sys.columns))
	texelBary := make([]Vector, len(sys.columns))
	sys.charts = make([]int, len(sys.columns))
	for t, k := range sys.columns {
		fi := faceOf[k]
		texelFace[t] = fi
		sys.charts[t] = chartOf[fi]
		f := mesh.Faces[fi]
		s := [3]Vector{
			{f.UV[0].X * float64(w), f.UV[0].Y * float64(h), 0},
			{f.UV[1].X * float64(w), f.UV[1].Y * float64(h), 0},
			{f.UV[2].X * float64(w), f.UV[2].Y * float64(h), 0},
		}
		b, _ := refBary(s[0], s[1], s[2], Vector{float64(k%w) + 0.5, float64(k/w) + 0.5, 0})
		texelBary[t] = b
		p0 := mesh.Positions[f.Position[0]]
		p1 := mesh.Positions[f.Position[1]]
		p2 := mesh.Positions[f.Position[2]]
		worldPos[t] = p0.MulScalar(b.X).Add(p1.MulScalar(b.Y)).Add(p2.MulScalar(b.Z))
	}

	obs := make([]atlasSample, len(sources)*len(sys.columns))
	for si, src := range sources {
		for t := range sys.columns {
			obs[si*len(sys.columns)+t] = refObserve(src, mesh, worldPos[t], texelFace[t])
		}
	}

	for t := range sys.columns {
		for si := range sources {
			a := obs[si*len(sys.columns)+t]
			if a.w <= 0 {
				continue
			}
			sq := math.Sqrt(a.w)
			sys.rows = append(sys.rows, refRow{
				terms: []refTerm{{t, sq}},
				b:     [3]float64{sq * a.c[0], sq * a.c[1], sq * a.c[2]},
			})
		}
	}

	// Gradients between 4-adjacent covered texels of the same chart.
	for t, k := range sys.columns {
		x, y := k%w, k/w
		if x+1 < w && sys.texels[k+1] >= 0 && chartOf[faceOf[k+1]] == chartOf[texelFace[t]] {
			t2 := sys.texels[k+1]
			for si := range sources {
				a := obs[si*len(sys.columns)+t]
				bb := obs[si*len(sys.columns)+t2]
				if a.w <= 0 || bb.w <= 0 {
					continue
				}
				sq := math.Sqrt(math.Min(a.w, bb.w))
				sys.rows = append(sys.rows, refRow{
					terms: []refTerm{{t, sq}, {t2, -sq}},
					b:     [3]float64{sq * (a.c[0] - bb.c[0]), sq * (a.c[1] - bb.c[1]), sq * (a.c[2] - bb.c[2])},
				})
			}
		}
		if y+1 < h && sys.texels[k+w] >= 0 && chartOf[faceOf[k+w]] == chartOf[texelFace[t]] {
			t2 := sys.texels[k+w]
			for si := range sources {
				a := obs[si*len(sys.columns)+t]
				bb := obs[si*len(sys.columns)+t2]
				if a.w <= 0 || bb.w <= 0 {
					continue
				}
				sq := math.Sqrt(math.Min(a.w, bb.w))
				sys.rows = append(sys.rows, refRow{
					terms: []refTerm{{t, sq}, {t2, -sq}},
					b:     [3]float64{sq * (a.c[0] - bb.c[0]), sq * (a.c[1] - bb.c[1]), sq * (a.c[2] - bb.c[2])},
				})
			}
		}
	}

	// Seams.
	seams := refSeams(mesh)
	for _, seam := range seams {
		uvA0, uvB0 := seam.uv0a, seam.uv0b
		uvA1, uvB1 := seam.uv1a, seam.uv1b
		if (uvA0 == uvB0 && uvA1 == uvB1) || (uvA0 == uvB1 && uvA1 == uvB0) {
			continue
		}
		len0 := Vector{(uvA1.X - uvA0.X) * float64(w), (uvA1.Y - uvA0.Y) * float64(h), 0}.Length()
		len1 := Vector{(uvB1.X - uvB0.X) * float64(w), (uvB1.Y - uvB0.Y) * float64(h), 0}.Length()
		n := int(math.Ceil(math.Max(len0, len1)))
		if n < 1 {
			n = 1
		}
		chartA := chartOf[seam.faceA]
		chartB := chartOf[seam.faceB]
		scale := math.Sqrt(options.SeamWeight / float64(n))
		for k := 0; k < n; k++ {
			tt := (float64(k) + 0.5) / float64(n)
			la := uvA0.Add(uvA1.Sub(uvA0).MulScalar(tt))
			lb := uvB0.Add(uvB1.Sub(uvB0).MulScalar(tt))
			lrow := refBilinear(sys, la, chartA)
			if len(lrow) == 0 {
				continue
			}
			rrow := refBilinear(sys, lb, chartB)
			if len(rrow) == 0 {
				continue
			}
			terms := append([]refTerm{}, lrow...)
			for _, term := range rrow {
				terms = append(terms, refTerm{term.col, -term.c})
			}
			for i := range terms {
				terms[i].c *= scale
			}
			sys.rows = append(sys.rows, refRow{terms: terms})
		}
	}

	return sys
}

type refSeam struct {
	faceA, faceB int
	a, b         int
	uv0a, uv1a   Vector
	uv0b, uv1b   Vector
}

func refUVAt(f AtlasFace, e, pos int) Vector {
	if f.Position[e] == pos {
		return f.UV[e]
	}
	return f.UV[(e+1)%3]
}

func refSeams(mesh AtlasMesh) []refSeam {
	type key struct{ a, b int }
	uses := map[key][]atlasEdgeUse{}
	for fi, f := range mesh.Faces {
		for e := 0; e < 3; e++ {
			a, b := f.Position[e], f.Position[(e+1)%3]
			if a > b {
				a, b = b, a
			}
			uses[key{a, b}] = append(uses[key{a, b}], atlasEdgeUse{fi, e})
		}
	}
	keys := make([]key, 0, len(uses))
	for k := range uses {
		keys = append(keys, k)
	}
	sort.Slice(keys, func(i, j int) bool {
		if keys[i].a != keys[j].a {
			return keys[i].a < keys[j].a
		}
		return keys[i].b < keys[j].b
	})
	var seams []refSeam
	for _, k := range keys {
		u := uses[k]
		if len(u) != 2 {
			continue
		}
		f0 := mesh.Faces[u[0].face]
		f1 := mesh.Faces[u[1].face]
		seams = append(seams, refSeam{
			faceA: u[0].face, faceB: u[1].face, a: k.a, b: k.b,
			uv0a: refUVAt(f0, u[0].e, k.a), uv1a: refUVAt(f0, u[0].e, k.b),
			uv0b: refUVAt(f1, u[1].e, k.a), uv1b: refUVAt(f1, u[1].e, k.b),
		})
	}
	return seams
}

func refBilinear(sys *refSystem, uv Vector, chart int) []refTerm {
	w, h := sys.w, sys.h
	x := uv.X*float64(w) - 0.5
	y := uv.Y*float64(h) - 0.5
	x0 := int(math.Floor(x))
	y0 := int(math.Floor(y))
	fx := x - float64(x0)
	fy := y - float64(y0)
	var terms []refTerm
	var sum float64
	add := func(t int, wt float64) {
		if wt == 0 {
			return
		}
		for i := range terms {
			if terms[i].col == t {
				terms[i].c += wt
				return
			}
		}
		terms = append(terms, refTerm{t, wt})
	}
	for jj := 0; jj < 2; jj++ {
		for ii := 0; ii < 2; ii++ {
			wx, wy := 1-fx, 1-fy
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
			tx, ty := x0+ii, y0+jj
			if tx < 0 || tx >= w || ty < 0 || ty >= h {
				continue
			}
			col := sys.texels[ty*w+tx]
			if col < 0 {
				continue
			}
			if sys.charts[col] != chart {
				continue
			}
			add(col, wt)
			sum += wt
		}
	}
	if sum == 0 {
		return nil
	}
	for i := range terms {
		terms[i].c /= sum
	}
	return terms
}

func refObserve(src *AtlasSource, mesh AtlasMesh, P Vector, face int) atlasSample {
	f := mesh.Faces[face]
	s := [3]Vector{}
	depth := [3]float64{}
	for k := 0; k < 3; k++ {
		out := src.matrix.MulPositionW(mesh.Positions[f.Position[k]])
		if out.W <= 0 {
			return atlasSample{}
		}
		s[k] = Vector{(out.X/out.W + 1) * float64(src.width) / 2, (1 - out.Y/out.W) * float64(src.height) / 2, 0}
		depth[k] = (out.Z/out.W + 1) / 2
	}
	if refCross(s[1].Sub(s[0]), s[2].Sub(s[0])) == 0 {
		return atlasSample{}
	}
	out := src.matrix.MulPositionW(P)
	if out.W <= 0 || out.X < -out.W || out.X > out.W || out.Y < -out.W || out.Y > out.W || out.Z < -out.W || out.Z > out.W {
		return atlasSample{}
	}
	sx := (out.X/out.W + 1) * float64(src.width) / 2
	sy := (1 - out.Y/out.W) * float64(src.height) / 2
	lx, ly := sx-0.5, sy-0.5
	x0 := int(math.Floor(lx))
	y0 := int(math.Floor(ly))
	fx, fy := lx-float64(x0), ly-float64(y0)
	var sample atlasSample
	for jj := 0; jj < 2; jj++ {
		for ii := 0; ii < 2; ii++ {
			wx, wy := 1-fx, 1-fy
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
			i, j := x0+ii, y0+jj
			if i < 0 || i >= src.width || j < 0 || j >= src.height {
				continue
			}
			cap := src.depth[j*src.width+i]
			if cap == math.MaxFloat64 {
				continue
			}
			b, ok := refBary(s[0], s[1], s[2], Vector{float64(i) + 0.5, float64(j) + 0.5, 0})
			if !ok {
				continue
			}
			d := b.X*depth[0] + b.Y*depth[1] + b.Z*depth[2]
			if d > cap+1e-8 {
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
		for k := 0; k < 3; k++ {
			sample.c[k] /= sample.w
		}
	}
	return sample
}

func refCharts(mesh AtlasMesh) []int {
	parent := make([]int, len(mesh.Faces))
	for i := range parent {
		parent[i] = i
	}
	var find func(int) int
	find = func(x int) int {
		for parent[x] != x {
			parent[x] = parent[parent[x]]
			x = parent[x]
		}
		return x
	}
	type ekey struct {
		a, b int
		ua   Vector
		ub   Vector
	}
	fwd := map[ekey]int{}
	for fi, f := range mesh.Faces {
		for e := 0; e < 3; e++ {
			a, b := f.Position[e], f.Position[(e+1)%3]
			key := ekey{a, b, f.UV[e], f.UV[(e+1)%3]}
			rev := ekey{b, a, key.ub, key.ua}
			if o, ok := fwd[rev]; ok {
				ra, rb := find(fi), find(o)
				if ra < rb {
					parent[rb] = ra
				} else {
					parent[ra] = rb
				}
			}
			fwd[key] = fi
		}
	}
	charts := make([]int, len(mesh.Faces))
	for i := range charts {
		charts[i] = find(i)
	}
	return charts
}

func refInside(s [3]Vector, b Vector) bool {
	wt := [3]float64{b.X, b.Y, b.Z}
	for k := 0; k < 3; k++ {
		if wt[k] < -1e-9 {
			return false
		}
	}
	for k := 0; k < 3; k++ {
		if math.Abs(wt[k]) > 1e-9 {
			continue
		}
		a := s[(k+1)%3]
		c := s[(k+2)%3]
		dy := c.Y - a.Y
		inc := dy < 0 || (dy == 0 && c.X > a.X)
		if !inc {
			return false
		}
	}
	return true
}

// SolveDense solves the reference system with a direct dense Cholesky solve
// and returns the texel colors (row-major atlas order, uncovered = zero).
func (sys *refSystem) SolveDense() ([]Color, float64) {
	n := len(sys.columns)
	out := make([]Color, sys.w*sys.h)
	if n == 0 {
		return out, 0
	}
	H := make([][]float64, n)
	F := make([][3]float64, n)
	for i := range H {
		H[i] = make([]float64, n)
	}
	for _, row := range sys.rows {
		for _, a := range row.terms {
			for _, b := range row.terms {
				H[a.col][b.col] += a.c * b.c
			}
			for ch := 0; ch < 3; ch++ {
				F[a.col][ch] += a.c * row.b[ch]
			}
		}
	}
	for i := 0; i < n; i++ {
		H[i][i] += 1e-4
	}
	// Cholesky decomposition H = L L^T.
	L := make([][]float64, n)
	for i := range L {
		L[i] = make([]float64, n)
	}
	for i := 0; i < n; i++ {
		for j := 0; j <= i; j++ {
			var sum float64
			for k := 0; k < j; k++ {
				sum += L[i][k] * L[j][k]
			}
			if i == j {
				L[i][j] = math.Sqrt(H[i][i] - sum)
			} else {
				L[i][j] = (H[i][j] - sum) / L[j][j]
			}
		}
	}
	x := make([][3]float64, n)
	for ch := 0; ch < 3; ch++ {
		y := make([]float64, n)
		for i := 0; i < n; i++ {
			var sum float64
			for k := 0; k < i; k++ {
				sum += L[i][k] * y[k]
			}
			y[i] = (F[i][ch] - sum) / L[i][i]
		}
		for i := n - 1; i >= 0; i-- {
			var sum float64
			for k := i + 1; k < n; k++ {
				sum += L[k][i] * x[k][ch]
			}
			x[i][ch] = (y[i] - sum) / L[i][i]
		}
	}
	var resSq, fSq float64
	for i := 0; i < n; i++ {
		for ch := 0; ch < 3; ch++ {
			var hx float64
			for j := 0; j < n; j++ {
				hx += H[i][j] * x[j][ch]
			}
			d := hx - F[i][ch]
			resSq += d * d
			fSq += F[i][ch] * F[i][ch]
		}
	}
	residual := math.Sqrt(resSq) / math.Max(1, math.Sqrt(fSq))
	for t, k := range sys.columns {
		out[k] = Color{x[t][0], x[t][1], x[t][2], 1}
	}
	return out, residual
}

// Nonzeros counts distinct entries of H with the off-diagonal stored twice.
func (sys *refSystem) Nonzeros() int {
	n := len(sys.columns)
	type pair struct{ a, b int }
	off := map[pair]float64{}
	for _, row := range sys.rows {
		for i := 0; i < len(row.terms); i++ {
			for j := i + 1; j < len(row.terms); j++ {
				a, b := row.terms[i].col, row.terms[j].col
				if a > b {
					a, b = b, a
				}
				off[pair{a, b}] += row.terms[i].c * row.terms[j].c
			}
		}
	}
	count := n
	for _, v := range off {
		if v != 0 {
			count += 2
		}
	}
	return count
}

// SparseResidual recomputes ||H*x - f|| / max(1, ||f||) from the reference
// rows without constructing a dense matrix.
func (sys *refSystem) SparseResidual(rgb []Color) float64 {
	n := len(sys.columns)
	x := make([][3]float64, n)
	for t, k := range sys.columns {
		x[t] = [3]float64{rgb[k].R, rgb[k].G, rgb[k].B}
	}
	hx := make([][3]float64, n)
	f := make([][3]float64, n)
	for _, row := range sys.rows {
		var d [3]float64
		for _, term := range row.terms {
			for ch := 0; ch < 3; ch++ {
				d[ch] += term.c * x[term.col][ch]
			}
		}
		for _, term := range row.terms {
			for ch := 0; ch < 3; ch++ {
				hx[term.col][ch] += term.c * d[ch]
				f[term.col][ch] += term.c * row.b[ch]
			}
		}
	}
	var resSq, fSq float64
	for i := 0; i < n; i++ {
		for ch := 0; ch < 3; ch++ {
			hx[i][ch] += 1e-4 * x[i][ch]
			d := hx[i][ch] - f[i][ch]
			resSq += d * d
			fSq += f[i][ch] * f[i][ch]
		}
	}
	return math.Sqrt(resSq) / math.Max(1, math.Sqrt(fSq))
}

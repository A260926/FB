package fauxgl

import (
	"fmt"
	"math"
	"testing"

	"github.com/fogleman/fauxgl/task_support/taskcheck"
)

// ---------------------------------------------------------------------------
// Small reference dense linear algebra, independent of the production solver.
// ---------------------------------------------------------------------------

// refDense is a dense symmetric matrix with a right hand side, used as an
// independent reference for the sparse reconstruction.
type refDense struct {
	n   int
	h   [][]float64
	f   [][]float64 // per channel R,G,B
	nnz int
}

func newRefDense(n int) *refDense {
	d := &refDense{n: n}
	d.h = make([][]float64, n)
	for i := range d.h {
		d.h[i] = make([]float64, n)
	}
	d.f = make([][]float64, 3)
	for c := 0; c < 3; c++ {
		d.f[c] = make([]float64, n)
	}
	return d
}

// addRow adds weight*|A x - rhs|^2 to the normal equations.
func (d *refDense) addRow(indices []int, coefs []float64, weight float64, rhs Color) {
	// merge repeated unknowns
	terms := map[int]float64{}
	for k, idx := range indices {
		terms[idx] += coefs[k]
	}
	cols := make([]int, 0, len(terms))
	vals := make([]float64, 0, len(terms))
	for c, v := range terms {
		if v != 0 {
			cols = append(cols, c)
			vals = append(vals, v)
		}
	}
	for k, c := range cols {
		d.f[0][c] += weight * vals[k] * rhs.R
		d.f[1][c] += weight * vals[k] * rhs.G
		d.f[2][c] += weight * vals[k] * rhs.B
		for m := 0; m < len(cols); m++ {
			d.h[cols[k]][cols[m]] += weight * vals[k] * vals[m]
		}
	}
}

// countNonzeros counts full-matrix nonzeros (both halves of symmetric pairs).
func (d *refDense) countNonzeros() int {
	n := 0
	for i := 0; i < d.n; i++ {
		for j := 0; j < d.n; j++ {
			if d.h[i][j] != 0 {
				n++
			}
		}
	}
	return n
}

// solve solves H x = f for each channel with Gaussian elimination and returns
// the per-texel colour plus the combined relative residual.
func (d *refDense) solve() ([3][]float64, float64) {
	var out [3][]float64
	var rsum, fsum float64
	for c := 0; c < 3; c++ {
		x := d.solveChannel(d.f[c])
		out[c] = x
		for i := 0; i < d.n; i++ {
			r := 0.0
			for j := 0; j < d.n; j++ {
				r += d.h[i][j] * x[j]
			}
			r -= d.f[c][i]
			rsum += r * r
			fsum += d.f[c][i] * d.f[c][i]
		}
	}
	return out, math.Sqrt(rsum) / math.Max(1, math.Sqrt(fsum))
}

func (d *refDense) solveChannel(f []float64) []float64 {
	n := d.n
	a := make([][]float64, n)
	b := make([]float64, n)
	for i := 0; i < n; i++ {
		a[i] = make([]float64, n+1)
		copy(a[i], d.h[i])
		a[i][n] = f[i]
		b[i] = f[i]
	}
	for col := 0; col < n; col++ {
		piv := col
		for r := col + 1; r < n; r++ {
			if math.Abs(a[r][col]) > math.Abs(a[piv][col]) {
				piv = r
			}
		}
		a[col], a[piv] = a[piv], a[col]
		if math.Abs(a[col][col]) < 1e-18 {
			continue
		}
		for r := col + 1; r < n; r++ {
			factor := a[r][col] / a[col][col]
			if factor == 0 {
				continue
			}
			for k := col; k <= n; k++ {
				a[r][k] -= factor * a[col][k]
			}
		}
	}
	x := make([]float64, n)
	for i := n - 1; i >= 0; i-- {
		s := a[i][n]
		for j := i + 1; j < n; j++ {
			s -= a[i][j] * x[j]
		}
		if math.Abs(a[i][i]) > 1e-18 {
			x[i] = s / a[i][i]
		}
	}
	return x
}

// ---------------------------------------------------------------------------
// Independent reference reconstruction. It mirrors the wording of the contract
// but is written separately so it can catch divergences in the production
// system.
// ---------------------------------------------------------------------------

type refCovered struct {
	idx   int
	face  int
	world Vector
	chart int
}

type refSystem struct {
	dense  *refDense
	texels []refCovered
	id     []int // -1 uncovered
	charts []int
	width  int
	height int
}

type refSourceView struct {
	matrix Matrix
	width  int
	height int
	rgb    []Color
	depth  []float64
}

// buildRefSystem constructs the same global normal equations from scratch.
func buildRefSystem(mesh AtlasMesh, sources []*AtlasSource, width, height int, seamWeight float64, includeSeams bool) (*refSystem, error) {
	// topology: edges by position index, charts via equal UV endpoints
	faceChart := make([]int, len(mesh.Faces))
	edges := map[atlasEdgeKey][]atlasEdgeUse{}
	for fi, f := range mesh.Faces {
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
			edges[k] = append(edges[k], use)
		}
	}
	uf := newAtlasUnionFind(len(mesh.Faces))
	for _, uses := range edges {
		if len(uses) == 2 && uses[0].uvA == uses[1].uvA && uses[0].uvB == uses[1].uvB {
			uf.union(uses[0].face, uses[1].face)
		}
	}
	for fi := range mesh.Faces {
		faceChart[fi] = int(uf.find(int32(fi)))
	}

	rs := &refSystem{width: width, height: height}
	rs.id = make([]int, width*height)
	for i := range rs.id {
		rs.id[i] = -1
	}
	// UV raster with top-left rule, first face wins; overlap is an error.
	set := map[int]int{}
	for fi, f := range mesh.Faces {
		uv := f.UV
		gx := [3]float64{uv[0].X * float64(width), uv[1].X * float64(width), uv[2].X * float64(width)}
		gy := [3]float64{uv[0].Y * float64(height), uv[1].Y * float64(height), uv[2].Y * float64(height)}
		area := refEdge(gx[0], gy[0], gx[1], gy[1], gx[2], gy[2])
		if area == 0 {
			continue
		}
		ord := [3]int{0, 1, 2}
		if area < 0 {
			gx[1], gx[2] = gx[2], gx[1]
			gy[1], gy[2] = gy[2], gy[1]
			ord[1], ord[2] = 2, 1
		}
		minx := math.Floor(math.Min(gx[0], math.Min(gx[1], gx[2])) - 0.5)
		maxx := math.Ceil(math.Max(gx[0], math.Max(gx[1], gx[2])) - 0.5)
		miny := math.Floor(math.Min(gy[0], math.Min(gy[1], gy[2])) - 0.5)
		maxy := math.Ceil(math.Max(gy[0], math.Max(gy[1], gy[2])) - 0.5)
		for y := int(miny); y <= int(maxy); y++ {
			for x := int(minx); x <= int(maxx); x++ {
				if x < 0 || y < 0 || x >= width || y >= height {
					continue
				}
				cx := float64(x) + 0.5
				cy := float64(y) + 0.5
				if !refInside(gx, gy, cx, cy) {
					continue
				}
				if _, ok := set[y*width+x]; ok {
					return nil, fmt.Errorf("reference overlap")
				}
				b0, b1, b2, ok := refBary(gx, gy, cx, cy)
				if !ok {
					continue
				}
				world := mesh.Positions[f.Position[ord[0]]].MulScalar(b0).
					Add(mesh.Positions[f.Position[ord[1]]].MulScalar(b1)).
					Add(mesh.Positions[f.Position[ord[2]]].MulScalar(b2))
				set[y*width+x] = len(rs.texels)
				rs.texels = append(rs.texels, refCovered{idx: y*width + x, face: fi, world: world, chart: faceChart[fi]})
			}
		}
	}
	rs.dense = newRefDense(len(rs.texels))
	rs.charts = make([]int, len(rs.texels))
	for i := range rs.texels {
		rs.id[rs.texels[i].idx] = i
		rs.charts[i] = rs.texels[i].chart
	}

	// observations
	obsW := make([][]float64, len(sources))
	obsC := make([][]Color, len(sources))
	for si, src := range sources {
		obsW[si] = make([]float64, len(rs.texels))
		obsC[si] = make([]Color, len(rs.texels))
		for ti, t := range rs.texels {
			f := mesh.Faces[t.face]
			proj := refProject(mesh, f, src)
			obsW[si][ti], obsC[si][ti] = refObserve(src, proj, t.world)
		}
	}

	// data rows
	for si := range sources {
		for p := 0; p < len(rs.texels); p++ {
			if w := obsW[si][p]; w > 0 {
				rs.dense.addRow([]int{p}, []float64{1}, w, obsC[si][p])
			}
		}
	}
	// gradient rows, four-neighbour same chart
	for y := 0; y < height; y++ {
		for x := 0; x < width; x++ {
			p := rs.id[y*width+x]
			if p < 0 {
				continue
			}
			for _, nb := range [][2]int{{x + 1, y}, {x, y + 1}} {
				if nb[0] < 0 || nb[1] < 0 || nb[0] >= width || nb[1] >= height {
					continue
				}
				q := rs.id[nb[1]*width+nb[0]]
				if q < 0 || rs.charts[p] != rs.charts[q] {
					continue
				}
				for si := range sources {
					wp := obsW[si][p]
					wq := obsW[si][q]
					if wp <= 0 || wq <= 0 {
						continue
					}
					rs.dense.addRow([]int{p, q}, []float64{1, -1}, math.Min(wp, wq), obsC[si][p].Sub(obsC[si][q]))
				}
			}
		}
	}
	// seam rows
	if includeSeams {
		refSeamRows(rs, mesh, edges, faceChart, seamWeight)
	}
	// prior
	for p := 0; p < len(rs.texels); p++ {
		rs.dense.addRow([]int{p}, []float64{1}, 1e-4, Color{})
	}
	return rs, nil
}

func refSeamRows(rs *refSystem, mesh AtlasMesh, edges map[atlasEdgeKey][]atlasEdgeUse, faceChart []int, seamWeight float64) {
	for _, uses := range edges {
		if len(uses) != 2 {
			continue
		}
		a, b := uses[0], uses[1]
		if a.uvA == b.uvA && a.uvB == b.uvB {
			continue
		}
		la := math.Hypot((a.uvB.X-a.uvA.X)*float64(rs.width), (a.uvB.Y-a.uvA.Y)*float64(rs.height))
		lb := math.Hypot((b.uvB.X-b.uvA.X)*float64(rs.width), (b.uvB.Y-b.uvA.Y)*float64(rs.height))
		n := int(math.Ceil(math.Max(la, lb)))
		if n < 1 {
			n = 1
		}
		for k := 0; k < n; k++ {
			t := (float64(k) + 0.5) / float64(n)
			uva := a.uvA.Lerp(a.uvB, t)
			uvb := b.uvA.Lerp(b.uvB, t)
			ia, wa := refBilinearRow(rs, faceChart[int(a.face)], uva.X*float64(rs.width)-0.5, uva.Y*float64(rs.height)-0.5)
			ib, wb := refBilinearRow(rs, faceChart[int(b.face)], uvb.X*float64(rs.width)-0.5, uvb.Y*float64(rs.height)-0.5)
			if len(ia) == 0 || len(ib) == 0 {
				continue
			}
			idx := append(append([]int{}, ia...), ib...)
			coef := append(append([]float64{}, wa...), negateFloats(wb)...)
			rs.dense.addRow(idx, coef, seamWeight/float64(n), Color{})
		}
	}
}

func negateFloats(a []float64) []float64 {
	r := make([]float64, len(a))
	for i := range a {
		r[i] = -a[i]
	}
	return r
}

func refBilinearRow(rs *refSystem, chart int, cx, cy float64) ([]int, []float64) {
	i0 := int(math.Floor(cx))
	j0 := int(math.Floor(cy))
	wx := cx - float64(i0)
	wy := cy - float64(j0)
	var idx []int
	var w []float64
	for dj := 0; dj < 2; dj++ {
		for di := 0; di < 2; di++ {
			wi, wj := wx, wy
			if di == 0 {
				wi = 1 - wx
			}
			if dj == 0 {
				wj = 1 - wy
			}
			tw := wi * wj
			if tw == 0 {
				continue
			}
			x, y := i0+di, j0+dj
			if x < 0 || y < 0 || x >= rs.width || y >= rs.height {
				continue
			}
			p := rs.id[y*rs.width+x]
			if p < 0 || rs.charts[p] != chart {
				continue
			}
			idx = append(idx, p)
			w = append(w, tw)
		}
	}
	sum := 0.0
	for _, v := range w {
		sum += v
	}
	if sum == 0 {
		return nil, nil
	}
	for i := range w {
		w[i] /= sum
	}
	return idx, w
}

type refProj struct {
	sx    [3]float64
	sy    [3]float64
	ndz   [3]float64
	area  float64
	valid bool
}

func refProject(mesh AtlasMesh, f AtlasFace, src *AtlasSource) refProj {
	var p refProj
	for c := 0; c < 3; c++ {
		w := src.matrix.MulPositionW(mesh.Positions[f.Position[c]])
		if w.W <= 0 {
			return p
		}
		p.sx[c] = (w.X/w.W + 1) * float64(src.width) / 2
		p.sy[c] = (1 - w.Y/w.W) * float64(src.height) / 2
		p.ndz[c] = w.Z / w.W
	}
	p.area = refEdge(p.sx[0], p.sy[0], p.sx[1], p.sy[1], p.sx[2], p.sy[2])
	p.valid = true
	return p
}

func refObserve(src *AtlasSource, proj refProj, world Vector) (float64, Color) {
	if !proj.valid || proj.area == 0 {
		return 0, Color{}
	}
	c := src.matrix.MulPositionW(world)
	if c.W <= 0 || math.Abs(c.X) > c.W || math.Abs(c.Y) > c.W || math.Abs(c.Z) > c.W {
		return 0, Color{}
	}
	sx := (c.X/c.W + 1) * float64(src.width) / 2
	sy := (1 - c.Y/c.W) * float64(src.height) / 2
	fx, fy := sx-0.5, sy-0.5
	i0, j0 := int(math.Floor(fx)), int(math.Floor(fy))
	wx, wy := fx-float64(i0), fy-float64(j0)
	var sw float64
	var sc Color
	for dj := 0; dj < 2; dj++ {
		for di := 0; di < 2; di++ {
			wi, wj := wx, wy
			if di == 0 {
				wi = 1 - wx
			}
			if dj == 0 {
				wj = 1 - wy
			}
			tw := wi * wj
			if tw == 0 {
				continue
			}
			i, j := i0+di, j0+dj
			if i < 0 || j < 0 || i >= src.width || j >= src.height {
				continue
			}
			d := src.depth[j*src.width+i]
			if d == math.MaxFloat64 {
				continue
			}
			b0, b1, b2, ok := refBary(proj.sx, proj.sy, float64(i)+0.5, float64(j)+0.5)
			if !ok {
				continue
			}
			ndz := b0*proj.ndz[0] + b1*proj.ndz[1] + b2*proj.ndz[2]
			if (ndz+1)/2 > d+1e-8 {
				continue
			}
			sw += tw
			sc = sc.Add(src.rgb[j*src.width+i].MulScalar(tw))
		}
	}
	if sw == 0 {
		return 0, Color{}
	}
	return sw, sc.DivScalar(sw)
}

func refEdge(ax, ay, bx, by, px, py float64) float64 {
	return (bx-ax)*(py-ay) - (by-ay)*(px-ax)
}

func refInside(gx, gy [3]float64, cx, cy float64) bool {
	ax, ay := gx[1], gy[1]
	bx, by := gx[2], gy[2]
	e0 := refEdge(ax, ay, bx, by, cx, cy)
	ax, ay, bx, by = gx[2], gy[2], gx[0], gy[0]
	e1 := refEdge(ax, ay, bx, by, cx, cy)
	ax, ay, bx, by = gx[0], gy[0], gx[1], gy[1]
	e2 := refEdge(ax, ay, bx, by, cx, cy)
	if e0 < 0 || e1 < 0 || e2 < 0 {
		return false
	}
	if e0 == 0 && !refTopLeft(gx[1], gy[1], gx[2], gy[2]) {
		return false
	}
	if e1 == 0 && !refTopLeft(gx[2], gy[2], gx[0], gy[0]) {
		return false
	}
	if e2 == 0 && !refTopLeft(gx[0], gy[0], gx[1], gy[1]) {
		return false
	}
	return true
}

func refTopLeft(ax, ay, bx, by float64) bool {
	if by-ay == 0 {
		return bx-ax > 0
	}
	return by-ay < 0
}

func refBary(gx, gy [3]float64, px, py float64) (float64, float64, float64, bool) {
	v0x, v0y := gx[1]-gx[0], gy[1]-gy[0]
	v1x, v1y := gx[2]-gx[0], gy[2]-gy[0]
	v2x, v2y := px-gx[0], py-gy[0]
	d00 := v0x*v0x + v0y*v0y
	d01 := v0x*v1x + v0y*v1y
	d11 := v1x*v1x + v1y*v1y
	d20 := v2x*v0x + v2y*v0y
	d21 := v2x*v1x + v2y*v1y
	den := d00*d11 - d01*d01
	if den == 0 {
		return 0, 0, 0, false
	}
	b1 := (d11*d20 - d01*d21) / den
	b2 := (d00*d21 - d01*d20) / den
	return 1 - b1 - b2, b1, b2, true
}

// ---------------------------------------------------------------------------
// Helpers for tests
// ---------------------------------------------------------------------------

// flatSourceRGB builds a uniform linear RGB image.
func flatSourceRGB(w, h int, c Color) []Color {
	rgb := make([]Color, w*h)
	for i := range rgb {
		rgb[i] = c
	}
	return rgb
}

func atlasTwoQuad() AtlasMesh {
	// unit square split into two triangles, one chart, UVs cover the full
	// atlas in normal orientation.
	return AtlasMesh{
		Positions: []Vector{{X: -0.8, Y: -0.8, Z: 0}, {X: 0.8, Y: -0.8, Z: 0}, {X: 0.8, Y: 0.8, Z: 0}, {X: -0.8, Y: 0.8, Z: 0}},
		Faces: []AtlasFace{
			{Position: [3]int{0, 1, 2}, UV: [3]Vector{{}, {X: 1}, {X: 1, Y: 1}}},
			{Position: [3]int{0, 2, 3}, UV: [3]Vector{{}, {X: 1, Y: 1}, {Y: 1}}},
		},
	}
}

func maxChannelDiff(a, b Color) float64 {
	return math.Max(math.Abs(a.R-b.R), math.Max(math.Abs(a.G-b.G), math.Abs(a.B-b.B)))
}

// compareToReference solves the independent dense system and checks the
// production result matches it texel for texel and in residual.
func compareToReference(t *testing.T, c *taskcheck.C, label string, mesh AtlasMesh, sources []*AtlasSource, opts AtlasOptions, includeSeams bool) *AtlasResult {
	t.Helper()
	res, err := ReconstructAtlas(mesh, sources, opts)
	c.Check(err == nil, "%s: ReconstructAtlas error: %v", label, err)
	if err != nil {
		return nil
	}
	ref, err := buildRefSystem(mesh, sources, opts.Width, opts.Height, opts.SeamWeight, includeSeams)
	c.Check(err == nil, "%s: reference build error: %v", label, err)
	if err != nil {
		return nil
	}
	c.Check(coveredCount(res) == len(ref.texels), "%s: reference/production covered count got=%d want=%d", label, coveredCount(res), len(ref.texels))
	xr, residual := ref.dense.solve()
	c.Check(len(xr[0]) == 0 || true, "%s: reference solved", label)
	// compare covered texels
	for ti, rc := range ref.texels {
		c.Check(res.Covered[rc.idx], "%s: texel %d should be covered", label, rc.idx)
		got := res.RGB[rc.idx]
		exp := Color{R: xr[0][ti], G: xr[1][ti], B: xr[2][ti]}
		scale := 1.0 + math.Max(math.Abs(exp.R), math.Max(math.Abs(exp.G), math.Abs(exp.B)))
		c.Check(maxChannelDiff(got, exp) <= 2e-6*scale, "%s: texel %d colour mismatch got=%v exp=%v", label, rc.idx, got, exp)
	}
	c.Check(res.Nonzeros == ref.dense.countNonzeros(), "%s: Nonzeros got=%d want=%d", label, res.Nonzeros, ref.dense.countNonzeros())
	c.Check(res.RelativeResidual <= opts.Tolerance, "%s: residual %.3g above tolerance", label, res.RelativeResidual)
	c.Check(math.Abs(res.RelativeResidual-residual) <= 1e-6*math.Max(1, residual), "%s: residual vs reference got=%.6g want=%.6g", label, res.RelativeResidual, residual)
	return res
}

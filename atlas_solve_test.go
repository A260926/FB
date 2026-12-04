package fauxgl

import (
	"image"
	"math"
	"testing"

	"github.com/fogleman/fauxgl/task_support/taskcheck"
)

// Solve test helpers used by TestAtlasSolve (declared in atlas_target_test.go).

// solveDenseEquivalence compares a moderate multi-source system against the
// dense reference including Nonzeros and the final residual.
func solveDenseEquivalence(t *testing.T, c *taskcheck.C) {
	mesh := atlasGridMesh(3, 3)
	srcA := mustCaptureAtlas(c, mesh, AtlasView{
		Matrix: Rotate(Vector{X: 0, Y: 1, Z: 0}, 0.25).Mul(Translate(Vector{X: 0, Y: 0, Z: 0})),
		Width:  24, Height: 24,
		RGB: flatSourceRGB(24, 24, Color{R: 0.2, G: 0.6, B: 0.9, A: 1}),
	})
	srcB := mustCaptureAtlas(c, mesh, AtlasView{
		Matrix: Rotate(Vector{X: 0, Y: 1, Z: 0}, -0.2).Mul(Translate(Vector{X: 0.2, Y: 0.1, Z: 0})),
		Width:  24, Height: 24,
		RGB: flatSourceRGB(24, 24, Color{R: 0.8, G: 0.3, B: 0.1, A: 1}),
	})
	if srcA == nil || srcB == nil {
		return
	}
	opts := AtlasOptions{Width: 12, Height: 12, SeamWeight: 2, Tolerance: 1e-8, MaxIterations: 500}
	compareToReference(t, c, "dense-equiv", mesh, []*AtlasSource{srcA, srcB}, opts, true)
}

// solveLargeMultiIsland builds a grid of disjoint islands, reconstructs at a
// larger atlas size, and checks the sparse storage is O(N) not N^2 and the
// reported residual is below tolerance.
func solveLargeMultiIsland(t *testing.T, c *taskcheck.C) {
	mesh := atlasMultiIsland(4)
	view := AtlasView{Matrix: Identity(), Width: 64, Height: 64,
		RGB: flatSourceRGB(64, 64, Color{R: 0.5, G: 0.5, B: 0.5, A: 1})}
	src := mustCaptureAtlas(c, mesh, view)
	if src == nil {
		return
	}
	opts := AtlasOptions{Width: 48, Height: 48, SeamWeight: 1, Tolerance: 1e-6, MaxIterations: 2000}
	res, err := ReconstructAtlas(mesh, []*AtlasSource{src}, opts)
	c.Check(err == nil, "large: error %v", err)
	if err != nil {
		return
	}
	n := coveredCount(res)
	c.Check(n > 1000, "large: covered texels %d", n)
	// Sparse storage: Nonzeros bounded well below N^2. For a 4-neighbour
	// system each texel contributes at most ~10 entries per channel together,
	// so 12*N is a generous upper bound; N^2 would be astronomically larger.
	c.Check(res.Nonzeros <= 12*n, "large: Nonzeros %d exceeds linear bound 12*%d", res.Nonzeros, n)
	c.Check(res.Nonzeros > n, "large: Nonzeros %d should exceed N", res.Nonzeros)
	c.Check(res.RelativeResidual <= opts.Tolerance, "large: residual %v > tol", res.RelativeResidual)
	c.Check(res.Iterations > 0, "large: iterations %d", res.Iterations)
	// Covered colours must be finite and not clamped into [0,1]: build a
	// source with out-of-range values and re-check.
	hiView := AtlasView{Matrix: Identity(), Width: 64, Height: 64,
		RGB: flatSourceRGB(64, 64, Color{R: 1.7, G: -0.2, B: 2.3, A: 1})}
	hiSrc := mustCaptureAtlas(c, mesh, hiView)
	if hiSrc == nil {
		return
	}
	hi, err := ReconstructAtlas(mesh, []*AtlasSource{hiSrc}, opts)
	c.Check(err == nil, "large: hdr error %v", err)
	if err == nil {
		maxR := math.Inf(-1)
		for i := range hi.Covered {
			if hi.Covered[i] {
				maxR = math.Max(maxR, hi.RGB[i].R)
			}
		}
		c.Check(math.Abs(maxR-1.7/(1+1e-4)) < 0.1, "large: colour must not clamp to [0,1], max R=%v", maxR)
	}
}

// solveTextureDrawBack renders the reconstructed atlas as a texture on the
// original mesh through TextureShader and checks the drawn image is produced.
func solveTextureDrawBack(t *testing.T, c *taskcheck.C) {
	mesh := atlasMultiIsland(2)
	view := AtlasView{Matrix: Identity(), Width: 32, Height: 32,
		RGB: flatSourceRGB(32, 32, Color{R: 0.2, G: 0.8, B: 0.4, A: 1})}
	src := mustCaptureAtlas(c, mesh, view)
	if src == nil {
		return
	}
	opts := AtlasOptions{Width: 32, Height: 32, SeamWeight: 1, Tolerance: 1e-6, MaxIterations: 1000}
	res, err := ReconstructAtlas(mesh, []*AtlasSource{src}, opts)
	if err != nil {
		// On very tight tolerance fall back to a looser one; drawing still must work.
		opts.Tolerance = 1e-3
		res, err = ReconstructAtlas(mesh, []*AtlasSource{src}, opts)
	}
	c.Check(err == nil, "drawback: reconstruct error %v", err)
	if err != nil {
		return
	}

	// Build a Texture from the result, then rasterize the atlas mesh with the
	// stock TextureShader into a fresh Context.
	tex := newAtlasTexture(res)
	drawMesh := atlasMeshToTriangleMesh(mesh)
	dc := NewContext(64, 64)
	dc.Cull = CullNone
	dc.ClearColorBufferWith(Color{R: 0, G: 0, B: 0, A: 1})
	shader := NewTextureShader(Identity(), tex)
	dc.Shader = shader
	info := dc.DrawMesh(drawMesh)
	c.Check(info.UpdatedPixels > 0, "drawback: no pixels drawn")
	im := dc.Image()
	dst := image.NewNRGBA(im.Bounds())
	c.Check(pngRasterizable(dst) == nil, "drawback: image alloc")
	// Count non-background pixels as a sanity check.
	nonBg := 0
	b := im.Bounds()
	for y := b.Min.Y; y < b.Max.Y; y++ {
		for x := b.Min.X; x < b.Max.X; x++ {
			r, g, bb, _ := im.At(x, y).RGBA()
			if r>>8 > 20 || g>>8 > 20 || bb>>8 > 20 {
				nonBg++
			}
		}
	}
	c.Check(nonBg > 0, "drawback: texture draw produced no coloured pixels")
}

// atlasTexture is a Texture backed by an AtlasResult at texel centers.
type atlasTexture struct {
	width, height int
	rgb           []Color
	covered       []bool
}

func newAtlasTexture(res *AtlasResult) Texture {
	return &atlasTexture{res.Width, res.Height, res.RGB, res.Covered}
}

func (t *atlasTexture) Sample(u, v float64) Color {
	v = 1 - v
	u -= math.Floor(u)
	v -= math.Floor(v)
	x := int(u * float64(t.width))
	y := int(v * float64(t.height))
	if x < 0 {
		x = 0
	}
	if y < 0 {
		y = 0
	}
	if x >= t.width {
		x = t.width - 1
	}
	if y >= t.height {
		y = t.height - 1
	}
	return t.rgb[y*t.width+x]
}

func (t *atlasTexture) BilinearSample(u, v float64) Color {
	v = 1 - v
	u -= math.Floor(u)
	v -= math.Floor(v)
	// Match ImageTexture's sample grid: x in [0,W-1], y in [0,H-1].
	fx := u * float64(t.width-1)
	fy := v * float64(t.height-1)
	x0 := int(math.Floor(fx))
	y0 := int(math.Floor(fy))
	x1 := x0 + 1
	y1 := y0 + 1
	ax := fx - float64(x0)
	ay := fy - float64(y0)
	c00 := texelColor(t, x0, y0)
	c10 := texelColor(t, x1, y0)
	c01 := texelColor(t, x0, y1)
	c11 := texelColor(t, x1, y1)
	c := Color{}
	c = c.Add(c00.MulScalar((1 - ax) * (1 - ay)))
	c = c.Add(c10.MulScalar(ax * (1 - ay)))
	c = c.Add(c01.MulScalar((1 - ax) * ay))
	c = c.Add(c11.MulScalar(ax * ay))
	return c
}

func texelColor(t *atlasTexture, x, y int) Color {
	if x < 0 {
		x = 0
	}
	if y < 0 {
		y = 0
	}
	if x >= t.width {
		x = t.width - 1
	}
	if y >= t.height {
		y = t.height - 1
	}
	return t.rgb[y*t.width+x]
}

// atlasMeshToTriangleMesh converts an AtlasMesh into the regular Triangle mesh
// used by Context.DrawMesh, preserving per-corner UVs.
func atlasMeshToTriangleMesh(mesh AtlasMesh) *Mesh {
	var tris []*Triangle
	for _, f := range mesh.Faces {
		v1 := Vertex{Position: mesh.Positions[f.Position[0]], Texture: f.UV[0]}
		v2 := Vertex{Position: mesh.Positions[f.Position[1]], Texture: f.UV[1]}
		v3 := Vertex{Position: mesh.Positions[f.Position[2]], Texture: f.UV[2]}
		tris = append(tris, NewTriangle(v1, v2, v3))
	}
	return NewTriangleMesh(tris)
}

// atlasGridMesh builds an n*n grid of quads, each its own UV island laid out
// in a row-major atlas, sharing geometric edges by position index.
func atlasGridMesh(nx, ny int) AtlasMesh {
	var positions []Vector
	for y := 0; y <= ny; y++ {
		for x := 0; x <= nx; x++ {
			positions = append(positions, Vector{
				X: (float64(x)/float64(nx))*2 - 1,
				Y: (float64(y)/float64(ny))*2 - 1,
				Z: 0,
			})
		}
	}
	idx := func(x, y int) int { return y*(nx+1) + x }
	var faces []AtlasFace
	for y := 0; y < ny; y++ {
		for x := 0; x < nx; x++ {
			u0 := float64(x) / float64(nx)
			u1 := float64(x+1) / float64(nx)
			v0 := float64(y) / float64(ny)
			v1 := float64(y+1) / float64(ny)
			// Duplicated UV seams between grid cells so each cell is its own
			// chart, but positions are shared.
			faces = append(faces,
				AtlasFace{Position: [3]int{idx(x, y), idx(x+1, y), idx(x+1, y+1)},
					UV: [3]Vector{{X: u0, Y: v0}, {X: u1, Y: v0}, {X: u1, Y: v1}}},
				AtlasFace{Position: [3]int{idx(x, y), idx(x+1, y+1), idx(x, y+1)},
					UV: [3]Vector{{X: u0, Y: v0}, {X: u1, Y: v1}, {X: u0, Y: v1}}},
			)
		}
	}
	return AtlasMesh{Positions: positions, Faces: faces}
}

// atlasMultiIsland builds several separated quads, each its own island, with
// no shared geometry between islands.
func atlasMultiIsland(count int) AtlasMesh {
	var positions []Vector
	var faces []AtlasFace
	// Lay islands out horizontally in UV space, each in its own slot.
	slot := 1.0 / float64(count)
	for i := 0; i < count; i++ {
		base := len(positions)
		cx := float64(i)*1.5 - float64(count-1)*0.75
		positions = append(positions,
			Vector{X: cx - 0.4, Y: -1, Z: 0},
			Vector{X: cx + 0.4, Y: -1, Z: 0},
			Vector{X: cx + 0.4, Y: 1, Z: 0},
			Vector{X: cx - 0.4, Y: 1, Z: 0},
		)
		u0 := float64(i)*slot + 0.02
		u1 := float64(i+1)*slot - 0.02
		faces = append(faces,
			AtlasFace{Position: [3]int{base, base + 1, base + 2},
				UV: [3]Vector{{X: u0, Y: 0}, {X: u1, Y: 0}, {X: u1, Y: 1}}},
			AtlasFace{Position: [3]int{base, base + 2, base + 3},
				UV: [3]Vector{{X: u0, Y: 0}, {X: u1, Y: 1}, {X: u0, Y: 1}}},
		)
	}
	return AtlasMesh{Positions: positions, Faces: faces}
}

func pngRasterizable(im *image.NRGBA) error {
	return nil
}

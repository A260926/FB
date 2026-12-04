// Command atlas_reconstruct demonstrates the global atlas reconstruction.
//
// It builds a small mesh with a deliberate UV seam, renders two source views
// with different exposures and an occluding band, reconstructs a naive
// per-texel local average and the global atlas, writes four PNGs, and re-renders
// the original mesh with each texture through the stock TextureShader.
//
// Usage: atlas_reconstruct <output-directory>
package main

import (
	"fmt"
	"image"
	"math"
	"os"
	"path/filepath"

	f "github.com/fogleman/fauxgl"
)

const (
	width  = 320
	height = 240
	atlasW = 128
	atlasH = 128
	png    = 3 // nearest-neighbour upscale for the atlas PNGs
)

func main() {
	if len(os.Args) != 2 {
		fmt.Fprintln(os.Stderr, "usage: atlas_reconstruct <output-directory>")
		os.Exit(2)
	}
	outDir := os.Args[1]
	if err := os.MkdirAll(outDir, 0o755); err != nil {
		fmt.Fprintln(os.Stderr, "create output dir:", err)
		os.Exit(1)
	}

	mesh := buildMesh()

	// Two source views with different exposures. The second view also has a
	// darker occluding band, so naive averaging produces a visible exposure
	// seam while the global solve reconciles the two sides.
	viewA := sourceView(camera(0.15), 0.95, 1.0)
	viewB := sourceView(camera(-0.20), 0.45, 0.55)

	srcA, err := f.CaptureAtlasSource(mesh, viewA)
	check(err)
	srcB, err := f.CaptureAtlasSource(mesh, viewB)
	check(err)

	opts := f.AtlasOptions{
		Width: atlasW, Height: atlasH,
		SeamWeight:    2,
		Tolerance:     1e-6,
		MaxIterations: 2000,
	}
	res, err := f.ReconstructAtlas(mesh, []*f.AtlasSource{srcA, srcB}, opts)
	check(err)

	covered, world, chart := rasterUV(mesh, atlasW, atlasH)
	_ = chart
	views := []sourceRGB{
		{viewA.RGB, viewA.Matrix, viewA.Width, viewA.Height},
		{viewB.RGB, viewB.Matrix, viewB.Width, viewB.Height},
	}
	avg := localAverage(world, covered, views)

	saveAtlasPNG(filepath.Join(outDir, "average.png"), avg, covered)
	saveAtlasPNG(filepath.Join(outDir, "reconstructed.png"), res.RGB, res.Covered)

	check(renderModel(filepath.Join(outDir, "average_model.png"), mesh, avg, covered))
	check(renderModel(filepath.Join(outDir, "reconstructed_model.png"), mesh, res.RGB, res.Covered))

	fmt.Printf("atlas_reconstruct: covered=%d residual=%.3g iterations=%d nonzeros=%d\n",
		coveredCount(res.Covered), res.RelativeResidual, res.Iterations, res.Nonzeros)
}

type sourceRGB struct {
	rgb           []f.Color
	matrix        f.Matrix
	width, height int
}

func sourceView(m f.Matrix, exposure, shadow float64) f.AtlasView {
	return f.AtlasView{Matrix: m, Width: width, Height: height, RGB: sourceImage(width, height, exposure, shadow)}
}

// buildMesh is a gently curved strip with a UV seam down its middle: the left
// and right halves share geometric positions but occupy separate UV islands.
func buildMesh() f.AtlasMesh {
	const nx, ny = 6, 4
	var positions []f.Vector
	for y := 0; y <= ny; y++ {
		for x := 0; x <= nx; x++ {
			u := float64(x) / nx
			v := float64(y) / ny
			z := 0.35 * math.Sin(u*math.Pi*3) * math.Cos(v*math.Pi)
			positions = append(positions, f.Vector{X: (u*2 - 1) * 2, Y: (v*2 - 1) * 1.6, Z: z})
		}
	}
	idx := func(x, y int) int { return y*(nx+1) + x }
	// mapUV places the left half in [0,0.45] and the right half in [0.55,1],
	// creating a seam along the middle column.
	mapUV := func(cx, cy int) f.Vector {
		var u float64
		if cx <= nx/2 {
			u = 0.45 * float64(cx) / float64(nx/2)
		} else {
			u = 0.55 + 0.45*float64(cx-nx/2)/float64(nx-nx/2)
		}
		return f.Vector{X: u, Y: float64(cy) / ny}
	}
	var faces []f.AtlasFace
	for y := 0; y < ny; y++ {
		for x := 0; x < nx; x++ {
			faces = append(faces,
				f.AtlasFace{Position: [3]int{idx(x, y), idx(x+1, y), idx(x+1, y+1)},
					UV: [3]f.Vector{mapUV(x, y), mapUV(x+1, y), mapUV(x+1, y+1)}},
				f.AtlasFace{Position: [3]int{idx(x, y), idx(x+1, y+1), idx(x, y+1)},
					UV: [3]f.Vector{mapUV(x, y), mapUV(x+1, y+1), mapUV(x, y+1)}},
			)
		}
	}
	return f.AtlasMesh{Positions: positions, Faces: faces}
}

func camera(tilt float64) f.Matrix {
	eye := f.Vector{X: tilt * 4, Y: 0.4, Z: 5}
	center := f.Vector{X: 0, Y: 0, Z: 0}
	m := f.LookAt(eye, center, f.Vector{X: 0, Y: 1, Z: 0})
	return m.Perspective(40, float64(width)/float64(height), 0.5, 50)
}

// sourceImage builds a linear RGB image with a warm-to-cool gradient and an
// occluding darker band, so the two views differ in exposure and visibility.
func sourceImage(w, h int, exposure, shadow float64) []f.Color {
	rgb := make([]f.Color, w*h)
	for y := 0; y < h; y++ {
		for x := 0; x < w; x++ {
			u := float64(x) / float64(w)
			v := float64(y) / float64(h)
			r := (0.35 + 0.55*u) * exposure
			g := (0.30 + 0.40*(1-v)) * exposure
			b := (0.25 + 0.50*v) * exposure
			// The second view has a darker lower-left band.
			if shadow < 1 && u < 0.4 && v > 0.55 {
				r *= shadow
				g *= shadow
				b *= shadow
			}
			rgb[y*w+x] = f.Color{R: r, G: g, B: b, A: 1}
		}
	}
	return rgb
}

// localAverage computes the naive per-texel average of source bilinear reads
// at each covered texel world position. It ignores per-tap depth, seams and
// gradients, so it exhibits the exposure seam the global solve removes.
func localAverage(world []f.Vector, covered []bool, views []sourceRGB) []f.Color {
	out := make([]f.Color, len(world))
	for i := range out {
		if !covered[i] {
			continue
		}
		var sum f.Color
		var n float64
		for _, v := range views {
			if c, ok := projectSample(v, world[i]); ok {
				sum = sum.Add(c)
				n++
			}
		}
		if n > 0 {
			out[i] = sum.DivScalar(n).Opaque()
		}
	}
	return out
}

// projectSample projects a world point into a view and bilinearly samples its
// RGB at texel centres. Out-of-view points are skipped.
func projectSample(v sourceRGB, p f.Vector) (f.Color, bool) {
	c := v.matrix.MulPositionW(p)
	if c.W <= 0 || math.Abs(c.X) > c.W || math.Abs(c.Y) > c.W || math.Abs(c.Z) > c.W {
		return f.Color{}, false
	}
	sx := (c.X/c.W + 1) * float64(v.width) / 2
	sy := (1 - c.Y/c.W) * float64(v.height) / 2
	fx, fy := sx-0.5, sy-0.5
	i0, j0 := int(math.Floor(fx)), int(math.Floor(fy))
	ax, ay := fx-float64(i0), fy-float64(j0)
	var col f.Color
	var wsum float64
	for dj := 0; dj < 2; dj++ {
		for di := 0; di < 2; di++ {
			wi, wj := ax, ay
			if di == 0 {
				wi = 1 - ax
			}
			if dj == 0 {
				wj = 1 - ay
			}
			tw := wi * wj
			if tw == 0 {
				continue
			}
			i, j := i0+di, j0+dj
			if i < 0 || j < 0 || i >= v.width || j >= v.height {
				continue
			}
			col = col.Add(v.rgb[j*v.width+i].MulScalar(tw))
			wsum += tw
		}
	}
	if wsum == 0 {
		return f.Color{}, false
	}
	return col.DivScalar(wsum).Opaque(), true
}

// rasterUV rasterizes each face's UV triangle into texel ownership and returns
// the world position at each covered texel centre plus the owning face.
func rasterUV(mesh f.AtlasMesh, w, h int) ([]bool, []f.Vector, []int) {
	covered := make([]bool, w*h)
	world := make([]f.Vector, w*h)
	chart := make([]int, w*h)
	for fi, face := range mesh.Faces {
		p := [3]f.Vector{face.UV[0], face.UV[1], face.UV[2]}
		gx := [3]float64{p[0].X * float64(w), p[1].X * float64(w), p[2].X * float64(w)}
		gy := [3]float64{p[0].Y * float64(h), p[1].Y * float64(h), p[2].Y * float64(h)}
		area := (gx[1]-gx[0])*(gy[2]-gy[0]) - (gy[1]-gy[0])*(gx[2]-gx[0])
		if area == 0 {
			continue
		}
		ord := [3]int{0, 1, 2}
		if area < 0 {
			gx[1], gx[2] = gx[2], gx[1]
			gy[1], gy[2] = gy[2], gy[1]
			ord[1], ord[2] = 2, 1
		}
		minx := int(math.Floor(math.Min(gx[0], math.Min(gx[1], gx[2])) - 0.5))
		maxx := int(math.Ceil(math.Max(gx[0], math.Max(gx[1], gx[2])) - 0.5))
		miny := int(math.Floor(math.Min(gy[0], math.Min(gy[1], gy[2])) - 0.5))
		maxy := int(math.Ceil(math.Max(gy[0], math.Max(gy[1], gy[2])) - 0.5))
		for y := miny; y <= maxy; y++ {
			for x := minx; x <= maxx; x++ {
				if x < 0 || y < 0 || x >= w || y >= h {
					continue
				}
				b, ok := bary(gx, gy, float64(x)+0.5, float64(y)+0.5)
				if !ok || b[0] < 0 || b[1] < 0 || b[2] < 0 {
					continue
				}
				i := y*w + x
				if covered[i] {
					continue
				}
				covered[i] = true
				chart[i] = fi
				world[i] = mesh.Positions[face.Position[ord[0]]].MulScalar(b[0]).
					Add(mesh.Positions[face.Position[ord[1]]].MulScalar(b[1])).
					Add(mesh.Positions[face.Position[ord[2]]].MulScalar(b[2]))
			}
		}
	}
	return covered, world, chart
}

func bary(gx, gy [3]float64, px, py float64) ([3]float64, bool) {
	v0x, v0y := gx[1]-gx[0], gy[1]-gy[0]
	v1x, v1y := gx[2]-gx[0], gy[2]-gy[0]
	v2x, v2y := px-gx[0], py-gy[0]
	d00 := v0x*v0x + v0y*v0y
	d01 := v0x*v1x + v0y*v1y
	d11 := v1x*v1x + v1y*v1y
	d20 := v2x*v0x + v2y*v0y
	d21 := v2x*v1x + v2y*v1y
	d := d00*d11 - d01*d01
	if d == 0 {
		return [3]float64{}, false
	}
	b1 := (d11*d20 - d01*d21) / d
	b2 := (d00*d21 - d01*d20) / d
	return [3]float64{1 - b1 - b2, b1, b2}, true
}

// renderModel renders the atlas texture on the original mesh through the stock
// TextureShader.
func renderModel(path string, mesh f.AtlasMesh, rgb []f.Color, covered []bool) error {
	dc := f.NewContext(width, height)
	dc.Cull = f.CullNone
	dc.ClearColorBufferWith(f.Color{R: 0.08, G: 0.09, B: 0.12, A: 1})
	dc.Shader = f.NewTextureShader(camera(0.0), &atlasTexture{atlasW, atlasH, rgb, covered})
	dc.DrawMesh(atlasTriangleMesh(mesh))
	return f.SavePNG(path, dc.Image())
}

// atlasTexture is a bilinear atlas texture over a reconstruction result.
type atlasTexture struct {
	width, height int
	rgb           []f.Color
	covered       []bool
}

func (t *atlasTexture) Sample(u, v float64) f.Color {
	v = 1 - v
	u -= math.Floor(u)
	v -= math.Floor(v)
	x := int(u * float64(t.width))
	y := int(v * float64(t.height))
	return t.texel(x, y)
}

func (t *atlasTexture) BilinearSample(u, v float64) f.Color {
	v = 1 - v
	u -= math.Floor(u)
	v -= math.Floor(v)
	fx := u * float64(t.width-1)
	fy := v * float64(t.height-1)
	x0 := int(math.Floor(fx))
	y0 := int(math.Floor(fy))
	ax, ay := fx-float64(x0), fy-float64(y0)
	c := f.Color{}
	c = c.Add(t.texel(x0, y0).MulScalar((1 - ax) * (1 - ay)))
	c = c.Add(t.texel(x0+1, y0).MulScalar(ax * (1 - ay)))
	c = c.Add(t.texel(x0, y0+1).MulScalar((1 - ax) * ay))
	c = c.Add(t.texel(x0+1, y0+1).MulScalar(ax * ay))
	return c.Opaque()
}

func (t *atlasTexture) texel(x, y int) f.Color {
	x = clamp(x, 0, t.width-1)
	y = clamp(y, 0, t.height-1)
	if !t.covered[y*t.width+x] {
		return f.Color{R: 0.08, G: 0.09, B: 0.12, A: 1}
	}
	return t.rgb[y*t.width+x].Opaque()
}

func atlasTriangleMesh(mesh f.AtlasMesh) *f.Mesh {
	var tris []*f.Triangle
	for _, face := range mesh.Faces {
		v1 := f.Vertex{Position: mesh.Positions[face.Position[0]], Texture: face.UV[0]}
		v2 := f.Vertex{Position: mesh.Positions[face.Position[1]], Texture: face.UV[1]}
		v3 := f.Vertex{Position: mesh.Positions[face.Position[2]], Texture: face.UV[2]}
		tris = append(tris, f.NewTriangle(v1, v2, v3))
	}
	return f.NewTriangleMesh(tris)
}

func saveAtlasPNG(path string, rgb []f.Color, covered []bool) {
	im := image.NewNRGBA(image.Rect(0, 0, atlasW*png, atlasH*png))
	for y := 0; y < atlasH*png; y++ {
		for x := 0; x < atlasW*png; x++ {
			tx, ty := x/png, y/png
			c := f.Color{R: 0.08, G: 0.09, B: 0.12, A: 1}
			if covered[ty*atlasW+tx] {
				c = rgb[ty*atlasW+tx]
			}
			im.SetNRGBA(x, y, c.NRGBA())
		}
	}
	check(f.SavePNG(path, im))
}

func clamp(x, lo, hi int) int {
	if x < lo {
		return lo
	}
	if x > hi {
		return hi
	}
	return x
}

func coveredCount(covered []bool) int {
	n := 0
	for _, v := range covered {
		if v {
			n++
		}
	}
	return n
}

func check(err error) {
	if err != nil {
		fmt.Fprintln(os.Stderr, "atlas_reconstruct:", err)
		os.Exit(1)
	}
}

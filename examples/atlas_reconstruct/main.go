// Command atlas_reconstruct demonstrates global atlas reconstruction.
//
// It generates a seamed mesh, two source views with different exposures and an
// occluding slab, then writes:
//
//	average.png          per-texel average of the accepted source observations
//	reconstructed.png    the globally reconstructed atlas
//	average_model.png    the average atlas painted back onto the mesh
//	reconstructed_model.png the reconstructed atlas painted back onto the mesh
//
// The two model images are rendered through the regular TextureShader.
package main

import (
	"fmt"
	"image"
	"image/color"
	"image/png"
	"math"
	"os"
	"path/filepath"

	"github.com/fogleman/fauxgl"
)

const (
	width  = 512
	height = 512
	atlas  = 128
)

func main() {
	if len(os.Args) != 2 {
		fmt.Fprintln(os.Stderr, "usage: atlas_reconstruct OUTPUT_DIR")
		os.Exit(2)
	}
	dir := os.Args[1]
	if err := os.MkdirAll(dir, 0o755); err != nil {
		fmt.Fprintln(os.Stderr, "create output dir:", err)
		os.Exit(1)
	}
	if err := run(dir); err != nil {
		fmt.Fprintln(os.Stderr, "atlas_reconstruct:", err)
		os.Exit(1)
	}
}

func run(dir string) error {
	mesh := buildMesh()

	// Two views from slightly different angles with different exposures, plus
	// a nearer occluding slab included in the same mesh so depth capture hides
	// part of the surface.
	views := []fauxgl.AtlasView{
		renderView(mesh, camera(0.35), 0.7),
		renderView(mesh, camera(-0.15), 1.0),
	}
	fmt.Printf("rendered %d source views\n", len(views))

	sources := make([]*fauxgl.AtlasSource, len(views))
	for i, view := range views {
		src, err := fauxgl.CaptureAtlasSource(mesh, view)
		if err != nil {
			return fmt.Errorf("capture view %d: %w", i, err)
		}
		sources[i] = src
	}

	result, err := fauxgl.ReconstructAtlas(mesh, sources, fauxgl.AtlasOptions{
		Width:         atlas,
		Height:        atlas,
		SeamWeight:    8,
		Tolerance:     1e-7,
		MaxIterations: 4000,
	})
	if err != nil {
		return fmt.Errorf("reconstruct: %w", err)
	}
	fmt.Printf("reconstructed %dx%d atlas, residual %.3g, iterations %d, nonzeros %d\n",
		result.Width, result.Height, result.RelativeResidual, result.Iterations, result.Nonzeros)

	average := averageAtlas(mesh, sources, atlas, atlas)
	if err := saveAtlas(filepath.Join(dir, "average.png"), average); err != nil {
		return err
	}
	if err := saveAtlas(filepath.Join(dir, "reconstructed.png"), result); err != nil {
		return err
	}
	var diff, count int
	for i := range result.Covered {
		if result.Covered[i] && average.Covered[i] {
			diff += int(math.Abs(result.RGB[i].R-average.RGB[i].R) * 255)
			count++
		}
	}
	if count > 0 {
		fmt.Printf("global solve differs from local average by %.2f/255 on average across %d texels\n", float64(diff)/float64(count), count)
	}
	if err := saveModel(filepath.Join(dir, "average_model.png"), mesh, average); err != nil {
		return err
	}
	if err := saveModel(filepath.Join(dir, "reconstructed_model.png"), mesh, result); err != nil {
		return err
	}
	fmt.Println("wrote average.png, reconstructed.png, average_model.png, reconstructed_model.png")
	return nil
}

// buildMesh creates two slanted panels that share the geometric edge 1-2 but
// place it in separate UV islands, making that edge a seam. A nearer slab
// covers part of the right panel in the source views.
func buildMesh() fauxgl.AtlasMesh {
	positions := []fauxgl.Vector{
		// left panel: 0, 1, 2, 3
		{X: -1.0, Y: -1.0, Z: 0.0},
		{X: 0.0, Y: -1.0, Z: 0.2},
		{X: 0.0, Y: 1.0, Z: 0.2},
		{X: -1.0, Y: 1.0, Z: 0.0},
		// right panel shares positions 1 and 2
		{X: 1.0, Y: -1.0, Z: -0.2},
		{X: 1.0, Y: 1.0, Z: -0.2},
		// occluding slab in front of the right panel
		{X: 0.3, Y: -0.6, Z: 0.9},
		{X: 1.0, Y: -0.6, Z: 0.9},
		{X: 1.0, Y: 0.6, Z: 0.9},
		{X: 0.3, Y: 0.6, Z: 0.9},
	}
	faces := []fauxgl.AtlasFace{
		// left island, upper atlas rectangle
		{Position: [3]int{0, 1, 3}, UV: [3]fauxgl.Vector{{X: 0.02, Y: 0.30}, {X: 0.46, Y: 0.30}, {X: 0.02, Y: 0.98}}},
		{Position: [3]int{1, 2, 3}, UV: [3]fauxgl.Vector{{X: 0.46, Y: 0.30}, {X: 0.46, Y: 0.98}, {X: 0.02, Y: 0.98}}},
		// right island, upper atlas rectangle. Edge 1-2 has different UVs.
		{Position: [3]int{1, 4, 5}, UV: [3]fauxgl.Vector{{X: 0.54, Y: 0.30}, {X: 0.98, Y: 0.30}, {X: 0.98, Y: 0.98}}},
		{Position: [3]int{1, 5, 2}, UV: [3]fauxgl.Vector{{X: 0.54, Y: 0.30}, {X: 0.98, Y: 0.98}, {X: 0.54, Y: 0.98}}},
		// slab island, lower-left atlas corner
		{Position: [3]int{6, 7, 8}, UV: [3]fauxgl.Vector{{X: 0.05, Y: 0.02}, {X: 0.35, Y: 0.02}, {X: 0.35, Y: 0.22}}},
		{Position: [3]int{6, 8, 9}, UV: [3]fauxgl.Vector{{X: 0.05, Y: 0.02}, {X: 0.35, Y: 0.22}, {X: 0.05, Y: 0.22}}},
	}
	return fauxgl.AtlasMesh{Positions: positions, Faces: faces}
}

func camera(shift float64) fauxgl.Matrix {
	eye := fauxgl.Vector{X: 4 * math.Sin(shift), Y: 0.4, Z: 4 * math.Cos(shift)}
	center := fauxgl.Vector{X: 0, Y: 0, Z: 0.2}
	return fauxgl.LookAt(eye, center, fauxgl.Vector{X: 0, Y: 1, Z: 0}).Perspective(34, 1, 1, 12)
}

// textureShader colors triangles by a smooth function of world position so
// both exposures agree up to a scalar factor.
type textureShader struct {
	matrix   fauxgl.Matrix
	exposure float64
}

func (s textureShader) Vertex(v fauxgl.Vertex) fauxgl.Vertex {
	v.Output = s.matrix.MulPositionW(v.Position)
	return v
}

func (s textureShader) Fragment(v fauxgl.Vertex) fauxgl.Color {
	r := 0.15 + 0.45*(v.Position.X+1)/2 + 0.15*(v.Position.Y+1)/2
	g := 0.10 + 0.30*(v.Position.X+1)/2 + 0.20*(v.Position.Y+1)/2
	b := 0.25 + 0.20*(v.Position.Y+1)/2
	c := fauxgl.Color{R: r, G: g, B: b, A: 1}
	return c.MulScalar(s.exposure)
}

func renderView(mesh fauxgl.AtlasMesh, matrix fauxgl.Matrix, exposure float64) fauxgl.AtlasView {
	ctx := fauxgl.NewContext(width, height)
	ctx.Cull = fauxgl.CullNone
	ctx.AlphaBlend = false
	ctx.ClearColorBufferWith(fauxgl.Color{})
	ctx.Shader = textureShader{matrix: matrix, exposure: exposure}
	ctx.DrawMesh(toMesh(mesh))

	rgb := make([]fauxgl.Color, width*height)
	for y := 0; y < height; y++ {
		for x := 0; x < width; x++ {
			c := ctx.ColorBuffer.NRGBAAt(x, y)
			rgb[y*width+x] = fauxgl.Color{
				R: float64(c.R) / 255,
				G: float64(c.G) / 255,
				B: float64(c.B) / 255,
				A: 1,
			}
		}
	}
	return fauxgl.AtlasView{Matrix: matrix, Width: width, Height: height, RGB: rgb}
}

// toMesh converts an indexed atlas mesh into a fauxgl mesh with per-corner UVs.
func toMesh(mesh fauxgl.AtlasMesh) *fauxgl.Mesh {
	triangles := make([]*fauxgl.Triangle, len(mesh.Faces))
	for i, f := range mesh.Faces {
		v1 := fauxgl.Vertex{Position: mesh.Positions[f.Position[0]], Texture: f.UV[0]}
		v2 := fauxgl.Vertex{Position: mesh.Positions[f.Position[1]], Texture: f.UV[1]}
		v3 := fauxgl.Vertex{Position: mesh.Positions[f.Position[2]], Texture: f.UV[2]}
		triangles[i] = fauxgl.NewTriangle(v1, v2, v3)
	}
	return fauxgl.NewTriangleMesh(triangles)
}

// averageAtlas is a naive per-texel average of the accepted observations. It
// exists only for comparison with the global solve; it ignores gradients and
// seams and is not a substitute for ReconstructAtlas.
func averageAtlas(mesh fauxgl.AtlasMesh, sources []*fauxgl.AtlasSource, w, h int) *fauxgl.AtlasResult {
	avg, err := fauxgl.AverageAtlasObservations(mesh, sources, fauxgl.AtlasOptions{Width: w, Height: h})
	if err != nil {
		return &fauxgl.AtlasResult{Width: w, Height: h, RGB: make([]fauxgl.Color, w*h), Covered: make([]bool, w*h)}
	}
	return avg
}

func saveAtlas(path string, result *fauxgl.AtlasResult) error {
	im := image.NewNRGBA(image.Rect(0, 0, result.Width, result.Height))
	for y := 0; y < result.Height; y++ {
		for x := 0; x < result.Width; x++ {
			k := y*result.Width + x
			im.SetNRGBA(x, y, color.NRGBA{
				R: toByte(result.RGB[k].R),
				G: toByte(result.RGB[k].G),
				B: toByte(result.RGB[k].B),
				A: 255,
			})
		}
	}
	return writePNG(path, im)
}

func saveModel(path string, mesh fauxgl.AtlasMesh, result *fauxgl.AtlasResult) error {
	ctx := fauxgl.NewContext(width, height)
	ctx.Cull = fauxgl.CullNone
	ctx.AlphaBlend = false
	ctx.ClearColorBufferWith(fauxgl.Color{R: 0.08, G: 0.09, B: 0.11, A: 1})
	ctx.Shader = fauxgl.NewTextureShader(camera(0.2), fauxgl.NewAtlasTexture(result))
	ctx.DrawMesh(toMesh(mesh))
	return writePNG(path, ctx.Image())
}

func writePNG(path string, im image.Image) error {
	file, err := os.Create(path)
	if err != nil {
		return err
	}
	defer file.Close()
	return png.Encode(file, im)
}

func toByte(x float64) uint8 {
	v := x * 255
	if v < 0 {
		v = 0
	}
	if v > 255 {
		v = 255
	}
	return uint8(math.Round(v))
}

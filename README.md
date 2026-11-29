# FauxGL

3D software rendering in pure Go. No OpenGL, no C extensions, no nothin'.

<br>

![Dragon](http://i.imgur.com/uwehodr.png)

### About

It's like OpenGL, but it's not. It's FauxGL.

It doesn't use your graphics card, only your CPU. So it's slow and unsuitable for realtime rendering. But it's still pretty fast. It works the same way OpenGL works - rasterizing.

### Features

- STL, OBJ, PLY, 3DS file formats
- triangle rasterization
- vertex and fragment "shaders"
- view volume clipping
- face culling
- alpha blending
- textures
- triangle & line meshes
- depth biasing
- wireframe rendering
- built-in shapes (plane, sphere, cube, cylinder, cone)
- anti-aliasing (via supersampling)
- voxel rendering
- parallel processing

### Performance

FauxGL uses all of your CPU cores. But none of your GPU.

Rendering the Stanford Dragon shown above (871306 triangles) at 1920x1080px takes about 150 milliseconds on my machine. With 4x4=16x supersampling, it takes about 950 milliseconds. This is the time to render a frame and does not include loading the mesh from disk.

### Atlas Reconstruction

FauxGL can rebuild a texture atlas from several captured views of a shared,
position-indexed mesh. Each view contributes the colors its depth buffer can
actually see; a global sparse least-squares solve then fits per-texel colors so
that local color variation is preserved and the two sides of a seam (a shared
geometric edge whose UVs land in different islands) are tied together.

```go
type AtlasFace struct { Position [3]int; UV [3]Vector }
type AtlasMesh struct { Positions []Vector; Faces []AtlasFace }
type AtlasView struct { Matrix Matrix; Width, Height int; RGB []Color }
type AtlasOptions struct {
	Width, Height int
	SeamWeight    float64
	Tolerance     float64
	MaxIterations int
}
type AtlasResult struct {
	Width, Height int
	RGB           []Color
	Covered       []bool
	RelativeResidual float64
	Iterations    int
	Nonzeros      int
}
func CaptureAtlasSource(mesh AtlasMesh, view AtlasView) (*AtlasSource, error)
func ReconstructAtlas(mesh AtlasMesh, sources []*AtlasSource, options AtlasOptions) (*AtlasResult, error)
```

- `CaptureAtlasSource` takes an owned snapshot of the geometry, camera and
  pixels and captures double-sided depth through the regular `Context`
  clipping and triangle rasterization path. Editing the arrays you passed in
  afterwards does not affect the snapshot. All original vertices must project
  to a clip `w >= 0.1`, but triangles may cross the near plane.
- `ReconstructAtlas` requires the mesh to match the captured geometry and UVs
  exactly. It builds a sparse system (data terms from visible source
  observations, gradient terms between 4-adjacent texels of a chart, seam terms
  between the two sides of a shared edge, and a fixed `1e-4` zero-prior
  regularizer) and solves it iteratively, without forming a dense `N x N`
  matrix. It returns an error if `Tolerance` cannot be met within
  `MaxIterations`.
- `RelativeResidual` is recomputed from the final solution against the normal
  equations. Colors are not clamped to `[0,1]`.
- `NewAtlasTexture(result)` adapts a result so it can be drawn through the
  existing `TextureShader`.
- `AverageAtlasObservations` exposes the naive per-texel local average (no
  gradient or seam coupling) for comparison; it is not a substitute for the
  global solve.

Run the demo, which renders a seamed mesh with two exposures and an occluder
and writes average and globally reconstructed atlases plus both painted back
onto the mesh through `TextureShader`:

    go run ./examples/atlas_reconstruct /tmp/atlas-out

Run the atlas test groups and the raster baseline:

    bash task_support/run.sh target

### Go Get

    go get -u github.com/fogleman/fauxgl

### Go Run

    cd go/src/github.com/fogleman/fauxgl
    go run examples/hello.go

### Go Doc

https://godoc.org/github.com/fogleman/fauxgl

### Complete Example

```go
package main

import (
	. "github.com/fogleman/fauxgl"
	"github.com/nfnt/resize"
)

const (
	scale  = 1    // optional supersampling
	width  = 1920 // output width in pixels
	height = 1080 // output height in pixels
	fovy   = 30   // vertical field of view in degrees
	near   = 1    // near clipping plane
	far    = 10   // far clipping plane
)

var (
	eye    = V(-3, 1, -0.75)               // camera position
	center = V(0, -0.07, 0)                // view center position
	up     = V(0, 1, 0)                    // up vector
	light  = V(-0.75, 1, 0.25).Normalize() // light direction
	color  = HexColor("#468966")           // object color
)

func main() {
	// load a mesh
	mesh, err := LoadOBJ("examples/dragon.obj")
	if err != nil {
		panic(err)
	}

	// fit mesh in a bi-unit cube centered at the origin
	mesh.BiUnitCube()

	// smooth the normals
	mesh.SmoothNormalsThreshold(Radians(30))

	// create a rendering context
	context := NewContext(width*scale, height*scale)
	context.ClearColorBufferWith(HexColor("#FFF8E3"))

	// create transformation matrix and light direction
	aspect := float64(width) / float64(height)
	matrix := LookAt(eye, center, up).Perspective(fovy, aspect, near, far)

	// use builtin phong shader
	shader := NewPhongShader(matrix, light, eye)
	shader.ObjectColor = color
	context.Shader = shader

	// render
	context.DrawMesh(mesh)

	// downsample image for antialiasing
	image := context.Image()
	image = resize.Resize(width, height, image, resize.Bilinear)

	// save image
	SavePNG("out.png", image)
}
```

![Teapot](http://i.imgur.com/DaqbkLR.png)

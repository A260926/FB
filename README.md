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

### Go Get

    go get -u github.com/fogleman/fauxgl

### Go Run

    cd go/src/github.com/fogleman/fauxgl
    go run examples/hello.go

### Go Doc

https://godoc.org/github.com/fogleman/fauxgl

### Global Atlas Reconstruction

FauxGL can reconstruct a texture atlas from several captured views. Each view
is captured with the regular rasterizer, so depth comes from the same clipping
and triangle raster path used for drawing (no ray casting). Colour is treated
as linear floating point RGB; the alpha channel is ignored.

- `AtlasFace`, `AtlasMesh` — position-indexed geometry with per-corner UVs,
  so a shared geometric edge may land on two separate UV islands.
- `AtlasView` — a view matrix, viewport size and RGB image.
- `CaptureAtlasSource(mesh, view)` — copies the geometry, matrix and image and
  rasterizes double-sided depth through `Context.DrawTriangles`. The returned
  `*AtlasSource` is an owned snapshot: later edits to the caller's arrays do
  not affect it. Original vertices must project with `w >= 0.1`, but triangles
  may cross the near plane (clipping handles that).
- `ReconstructAtlas(mesh, sources, options)` — builds and solves one global
  sparse normal-equation system over all covered texels. Per covered texel a
  four-tap bilinear read is accepted only when the receiving surface's projected
  depth at *each* tap is no deeper than the captured depth. Same-chart
  four-neighbour texels get a gradient-detail term; edges shared by two charts
  become seam rows that tie the two islands through a common 3D edge parameter.
  A fixed `1e-4` zero prior makes unobserved islands and unsupported seam
  components unique (they solve to zero). The result reports the final
  normal-equation residual recomputed from the converged solution.

`AtlasResult.RelativeResidual` is `||H*x-f|| / max(1,||f||)` over all three
channels and is guaranteed within `AtlasOptions.Tolerance`. `Iterations` is the
actual solver iteration count and `Nonzeros` counts the full symmetric normal
matrix.

Run the reconstruction example, which writes `average.png`,
`reconstructed.png`, `average_model.png` and `reconstructed_model.png` (the
last two are drawn back onto the mesh through the stock `TextureShader`):

    go run ./examples/atlas_reconstruct /tmp/atlas-out

Run the atlas tests, the example, the API probe and the raster baseline with:

    bash task_support/run.sh target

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

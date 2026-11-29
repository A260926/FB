# CPU Software Rasterizer

A software-rasterizer in C++, that I wrote to get a basic understanding of the OpenGL graphics pipeline.

![alt](img/banner.png)
l.t.r. ["Sad toaster"](https://skfb.ly/on9Dn) by tasha.lime, ["Coatlicue"](https://sketchfab.com/3d-models/coatlicue-dd61c5e8c8734d9399d57c2ad04ec226) by aptass, ["Gameboy Cartridge"](https://sketchfab.com/3d-models/gameboy-cartridge-7c0160c8097a43e0a5e146bf4d7e01a1) by Karolina D, ["Demon Skull"](https://sketchfab.com/3d-models/demon-skull-0cb0efd8bd8a405f89ce5f757ecf6e8d) by Auxiar Molkhun

## Features

- C++ implementation
  - [x] generic vertex and fragment attributes
  - [x] programmable vertex and fragment shader (functors)
  - [x] generic framebuffer targets (for "offscreen" rendering) 
  - [x] small math library (2D, 3D, 4D vectors and 2x2, 3x3, 4x4 matrices)
  - [x] .obj and .mat loading
  - [x] GLFW/OpenGL viewer (uploads framebuffer each frame)
- Rasterizer
  - [x] perspective-correct attribute interpolation
  - [x] z-buffering
  - [x] texture sampler filter (nearest, linear)
  - [x] texture sampler wrapping (repeat, edge) 
  - [x] face culling
  - [x] custom framebuffer
  - [x] line rendering (wireframe rendering)
  - [x] mip map generation
  - [ ] mip map level computation
  - [ ] anisotropic filtering
  - [ ] cubemap
- Examples
  - [x] minimal examples
    - [x] colored triangle
    - [x] index buffer
    - [x] texture and sampler
    - [x] custom framebuffer
    - [x] glfw/gl viewer
    - [x] model loading
  - [x] Blinn-Phong illumination
  - [x] Cel Shading with depth buffer edge detection
  - [x] Normal Mapping
  - [x] Shadow Mapping
  - [X] Screen Space Ambient Occlusion
  - [X] Physically-based rendering + offline pre-integration    

## Examples

### Minimal setup (colored triangle)

Similar to traditional Graphic APIs we define the input and output of the shader stages, i.e. the data passing through the rasterization pipeline.

All members from `Varying` contained in the `VARYING(...)` macro are interpolated per fragment by the rasterizer.
Note, that it is mandatory to have a `Vec4 position` interpolated attribute.
```cpp
/* vertex data -> input to draw call (via Buffer) */
struct Vertex
{
    Vec3 pos;
    Vec3 color;
};

/*
 * Output of vertex stage, Input to fragment stage
 * -> position is mandatory
 * -> members to interpolate are declared by VARYING macro (member need scalar multiplication, and addition)
*/
struct Varying
{
    Vec4 position;
    Vec3 color;

    VARYING(position, color);
};

/* uniform struct accessable from both "shaders" */
struct Uniforms {};
```
Vertex and fragment shaders are written as function objects which need to be set accordingly with `onVertex` and `onFragment` (currently no default shader).
```cpp
Program<Vertex, Varying, Uniforms> program;
program.onVertex([](const Uniforms& uniform, const Vertex& in, Varying& out)
{
    out.position = Vec4(in.pos, 1.0f);
    out.color = in.color;
});

program.onFragment([](const Uniforms& uniform, const Varying& in, Vec4& out)
{
    out = Vec4(in.color, 1.0f);
});
```

Mesh data is provided to the renderer with a `Buffer` object.

```cpp
Buffer<Vertex> buffer;
buffer.primitive = ePrimitive::TRIANGLES;
buffer.vertices = { { {-0.5, -0.5, 0.5}, {1.0, 0.0, 0.0} },
                    { { 0.5, -0.5, 0.5}, {0.0, 1.0, 0.0} },
                    { { 0.0,  0.5, 0.5}, {0.0, 0.0, 1.0} } };

```
An instance of `Renderer` contains a default framebuffer with a color and depth target.

After clearing the framebuffer, a draw call can be submitted with the previously defined shader program and vertex buffer.

<img src="img/00_triangle.png" align="right" height=250px>

```cpp
/* rasterizer with framebuffer size */
Renderer rasterizer(480, 480);

/* clear framebuffer */
rasterizer.framebuffer().clear(Vec4(0, 0, 0, 1));

/* submit draw call */
rasterizer.draw(program, buffer);

/* save framebuffer as .png */
rasterizer.framebuffer().color().save("00_triangle.png");

```
## Results

Model Loading and Texture Mapping ("Sad toaster" [Link](https://skfb.ly/on9Dn) by tasha.lime.)
![alt](img/example_model.jpg)

Blinn-Phong Illumination with diffuse, normal and ambient occlusion map ("Demon Skull" [Link](https://sketchfab.com/3d-models/demon-skull-0cb0efd8bd8a405f89ce5f757ecf6e8d) by Auxiar Molkhun)
![alt](img/example_ao_map.png)

Physically-based rendering with pre-integrated irradiance and radiance maps ("Bilora Bella 46 Camera" [Link](https://sketchfab.com/3d-models/dae-bilora-bella-46-camera-game-ready-asset-eeb9d9f0627f4783b5d16a8732f0d1a4) by [Martijn Vaes](https://sketchfab.com/MartijnVaes) licensed under [CC-BY-4.0](http://creativecommons.org/licenses/by/4.0/))
![alt](img/example_pbr.png)

Cel-Shading with post-process edge detection on the depth buffer ("Bird" [Link](https://sketchfab.com/3d-models/bird-e63479b07d8c4ae6a69b34247d572299)
 by [Václav Pleticha](https://sketchfab.com/klidas8) licensed under [CC-BY-4.0](http://creativecommons.org/licenses/by/4.0/))
![alt](img/example_cel_shading.png)

Shadow Mapping (based on "low poly house" [Link](https://sketchfab.com/3d-models/low-poly-house-02635c7c191848699e88085c2ab27538) by [cofitelle](https://sketchfab.com/cofitelle) licensed under CC-BY-4.0 [CC-BY-4.0](http://creativecommons.org/licenses/by/4.0/))
![alt](img/example_shadow_mapping.png)

Screen-space ambient occlussion ("Pokemon FireRed - Player's Room" [Link](https://sketchfab.com/3d-models/pokemon-firered-players-room-b23b6b253207463c97db2a7092adff74) by [Wesai](https://sketchfab.com/Wesai) licensed under [CC-BY-4.0](http://creativecommons.org/licenses/by/4.0/))
![alt](img/example_ssao.png)

## Surface Line Integral Convolution (`surface_lic`)

`rasterizer/surface_lic.{h,cpp}` adds a camera-independent grayscale material
that convolves a scalar noise field along the streamlines of a tangent line
field directly on an oriented triangle surface. There is no UV atlas, no
texture unfolding, and no screen-space 2D convolution: the same surface point
produces the same convolution value from any viewing camera.

### Input model and topology

The `surface_lic::Mesh` holds shared `positions`, indexed oriented
`triangles`, and per-corner world-space `directions` and `noise` values
(`noise` is finite and in `[0,1]`). `SurfaceLIC` owns an independent copy, so
the input mesh can be destroyed after construction. The constructor rejects
non-finite data, out-of-range indices, degenerate or duplicate faces, edges
shared by more than two triangles, and shared edges traversed in the same
direction by both incident faces. Boundary edges and disconnected components
are allowed.

### Line field and the cross-edge sign convention

Each corner direction is a **line field**, i.e. an unoriented tangent where
`d` and `-d` describe the same field. Inside a face the direction is
barycentrically interpolated, projected onto the face tangent plane, and
normalized. Two sign rules keep the streamline unambiguous:

- the initial tangent of every walk is given a deterministic, world-space
  canonical orientation (the largest-magnitude component points along its
  positive world axis), so globally reversing all input directions never
  changes any result;
- after that, each step flips the local sign whenever it points opposite the
  incoming tangent, making the integrated curve continuous.

When a streamline reaches a shared edge it is located **exactly on the edge**
(the point is never allowed to cross and then get clamped back). The incoming
tangent is rotated about the oriented common edge into the neighbor's tangent
plane (the unfolding rotation), and the neighbor's line-field sign is chosen
from that rotated tangent. The edge point is recorded once per incident face
with both face identities, the same physical position, and a continuous arc
length. Across a fold the walk therefore advances by physical surface arc
length, and a folded pair of faces gives the same intrinsic trace and
convolution as the unfolded plane.

A tangent running parallel to an edge keeps advancing on the current face
instead of jumping to the third face. Vertex events, boundary edges, and a
projected field shorter than `1e-12` terminate that walk direction.

### Transport and error control

The streamline is the unit-arc-length ODE `dp/ds = t(p)` integrated on the
surface. Within a face it uses adaptive RK4 with step doubling: one full step
is compared against two half steps and the local error estimate
`|p_full - p_two_half| / 15` is driven below the requested `tolerance` per unit
arc; the step is halved on failure and grown conservatively on success, so the
trace and the quadrature both converge as `tolerance` is tightened rather than
using a fixed step count. The integrator stops precisely at the next edge
event or requested arc target — step accumulation is never reset on a face
change.

`trace(face, bary, signed_length, tolerance)` returns ordered records carrying
the face, the original face barycentric coordinates, and a non-negative
accumulated arc length `s`. A zero-length trace returns the query point alone
with `s = 0`.

### Convolution

`evaluate(face, bary, half_length, tolerance)` walks up to `L = half_length`
to both sides of the query, samples noise barycentrically (linearly) along the
actually traversed arcs, and computes

```
value  = ∫ w(s) noise(s) ds / ∫ w(s) ds,   w(s) = 1 - |s| / L
support_weight = ∫ w(s) ds
```

over the union of the two walks. A walk that ends early at a boundary, vertex,
or zero-field region simply truncates its interval; the denominator
(`support_weight`) is computed over the same truncated interval, so the result
is always renormalized. When `L = 0`, or both directions stop immediately, the
local noise is returned with `support_weight = 0`.

### Rendering

`SurfaceLIC::draw(renderer, world_to_clip, half_length, tolerance, light)`
submits the whole mesh as a single indexed `BufferIndexed` through the
existing `Renderer`/`Program`. Each original triangle is clipped against the
six homogeneous clip planes **before** the perspective divide; the clipped fan
vertices keep the original face id and original face barycentric coordinates
(with perspective-correct `a/w` interpolation at clip intersections), and
duplicate boundary samples are not submitted twice. The rasterizer's built-in
depth rules, perspective-correct varying interpolation, `Buffer`/
`BufferIndexed` usage, and custom framebuffer attachments are all reused
unchanged. Fragments query the LIC at their perspective-correct original
barycentric point and are shaded

```
gray = value * (0.1 + 0.9 * max(0, dot(unit_face_normal, unit_light_direction)))
```

With face culling disabled, reversing triangle winding leaves the coverage
mask identical. The headless example `examples/surface_lic.cpp` procedurally
builds a folded band, renders it offscreen, and writes a binary P6 PPM without
opening a window.

## :books: Useful Resources
[Tiny Renderer](https://github.com/ssloy/tinyrenderer/wiki/Lesson-0:-getting-started)   
[Scratchpixel Lesson](https://www.scratchapixel.com/lessons/3d-basic-rendering/rasterization-practical-implementation/overview-rasterization-algorithm.html)
[Rasterator](https://github.com/diharaw/Rasterator)   
[SRPBR](https://github.com/niepp/srpbr)   
[Stack Overflow Perspective Interpolation](https://stackoverflow.com/questions/24441631/how-exactly-does-opengl-do-perspectively-correct-linear-interpolation)   
[learnopengl Tutorials](https://learnopengl.com/PBR/Lighting)   
[IBL Blogpost by Bruno Opsenica](https://bruop.github.io/ibl/)
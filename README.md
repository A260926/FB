# MyTinyGL

A lightweight software OpenGL 1.x renderer. No GPU required.

![Suzanne rendered with MyTinyGL](example.png)

## About the Development

I want to be transparent: this project was developed with the assistance of Claude (Anthropic's AI). I'm sorry if this wasn't clear from the start.

**What I'm doing about it:**
- I'm reviewing every single line of code myself
- The entire codebase passes a comprehensive test suite
- I'm committed to understanding every algorithm and design decision
- I will deliver a good and trustable contribution to the community

AI helped accelerate development, but the responsibility for this code is mine. I'm actively working to ensure this project meets the standards the community deserves.

## What is it?

MyTinyGL is a complete software implementation of the OpenGL 1.x fixed-function pipeline. It renders 3D graphics entirely on the CPU, producing pixel-perfect output without any GPU or hardware acceleration.

**~8,000 lines of clean C99. No dependencies.**

## Size Comparison

| Implementation | Lines of Code | Notes |
|----------------|---------------|-------|
| **MyTinyGL** | ~8,000 | Complete OpenGL 1.5 API |
| TinyGL | ~20,000 | Subset only, buggy, abandoned |
| Mesa (software) | 500,000+ | Full OpenGL, massive |

## Features

- Full OpenGL 1.5 immediate mode API
- Texturing with filtering and mipmaps
- Lighting (8 lights, Gouraud and Phong shading)
- Fog, blending, alpha test, depth test, stencil test
- Display lists, VBOs, vertex arrays
- Frustum clipping, perspective-correct interpolation
- Complete state query API (glGet*)
- Irregular (sample-based) shadow channel for off-screen material preview

## Irregular shadow channel

`src/irregular_shadow.h` adds a batch rendering entry point,
`mtgl_render_irregular_shadow()`, aimed at off-screen material previews
where hard shadows from thin occluders must stay crisp — no
fixed-resolution shadow map, no edge quantization. The pipeline:

1. **Camera pass** — the batch triangles (object space, opaque) go
   through the regular vertex transform, homogeneous clipping
   (`clip_triangle`), coverage and `GL_LESS` depth competition. The
   pre-existing framebuffer depth participates. For each pixel the batch
   finally wins, a receiver sample stores the eye-space position,
   eye-space normal, UV and source triangle identity, all interpolated
   with screen barycentrics weighted by `1/w` and renormalized (never
   recovered from quantized colors).
2. **Light pass** — winning receivers are projected by the caller's
   eye→light-clip matrix and inserted with their *continuous* x/y into a
   2D quadtree (leaf capacity 8, depth cap 24; overflow leaves only for
   exactly coincident coordinates or the cap). The same batch triangles
   — including ones outside the camera view — are transformed into light
   clip space, clipped against the six light planes with
   `clip_triangle`, and rasterized hierarchically against the tree:
   conservative screen rectangles and edge half-spaces reject nodes,
   only candidate leaves test receiver points (closed-triangle coverage,
   planar barycentric light depth, occluded iff
   `z_occluder + bias < z_receiver` on the normalized `(z+1)/2` scale;
   equal depths never occlude). Receivers outside the light clip volume
   stay visible.
3. **Lighting pass** — only the selected light's direct diffuse and
   specular terms are multiplied by the per-sample visibility; emission,
   global ambient and the other lights are kept. Terms are summed
   unclamped and clamped once at the end (the same clamp as
   `compute_lighting`), then texture environment, fog and the
   color/depth output run as usual; alpha follows the material rules.

### Supported state

The call fails (returns 0, framebuffer and GL state untouched) unless:

- shade model `GL_PHONG`, polygon mode `GL_FILL` (front and back)
- `GL_DEPTH_TEST` enabled, depth func `GL_LESS`, depth mask `GL_TRUE`
- `GL_LIGHTING` enabled
- `GL_BLEND`, `GL_ALPHA_TEST`, `GL_STENCIL_TEST`, `GL_CULL_FACE` and
  `GL_SCISSOR_TEST` all disabled
- the selected light (`GL_LIGHT0`..`GL_LIGHT7`) is enabled and
  directional (position `w == 0`)
- not inside `glBegin`/`glEnd` and not compiling a display list

`triangle_count == 0` is a successful no-op and zeroes the statistics.

### Light matrix convention

`light_clip_from_eye` is a column-major affine matrix (last row
`0,0,0,1`) mapping eye space to an orthographic light clip volume
`[-1,1]^3`. The caller guarantees that increasing light depth points
*away* from the selected directional light. Depths are compared on the
normalized `(z_clip + 1) / 2` scale; `bias` is a non-negative constant
on that same scale.

### Statistics

Each call reports the number of final visible receiver samples
(`camera_samples`), occluded samples (`shadowed_samples`), quadtree
nodes (`hierarchy_nodes`) and the real leaf point-triangle tests
(`sample_triangle_tests`). Node rejection is conservative — it never
trades missed shadows for a lower count.

See `examples/irregular_shadow.c` (writes a PPM and prints the real
statistics) and `tests/irregular_shadow.c`.

## Building

```bash
make
```

That's it. Pure C99, no dependencies.

For the testbed examples (optional):
```bash
sudo apt install libsdl2-dev
cd testbed && make
```

## Usage

```c
#include <mytinygl/sdl.h>

int main() {
    mtgl_init("My App", 800, 600);

    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glEnable(GL_DEPTH_TEST);

    while (running) {
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        // Draw your scene...
        mtgl_swap();
    }

    mtgl_destroy();
    return 0;
}
```

Link with: `-lMyTinyGL -lSDL2 -lm`

## License

MIT

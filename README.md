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

## Irregular hard-shadow batch pass

`src/irregular_shadow.h` adds `mtgl_render_irregular_shadow()`, a windowless
three-stage software pass driven by the camera-visible samples rather than a
fixed-resolution shadow map:

1. **Camera pass** — the opaque input triangles are transformed with the
   current model-view/projection matrices, clipped with the same homogeneous
   `clip_triangle`, coverage-tested with the edge function and depth-competed
   with strict `GL_LESS` exactly like the production rasterizer.  Only the
   final winning fragments are kept, each storing its perspective-correct
   eye-space position, normal, UV and originating triangle.
2. **Irregular shadow pass** — winning receiver points are projected at their
   *continuous* light-space x/y (never rounded to texels) into a 2D quadtree
   (leaf capacity 8, max depth 24, overflow leaves for coincident points).
   Every input triangle, including ones the camera frustum discards, is
   clipped to the light volume and hierarchically rasterized onto the
   samples using a conservative rectangle plus directed edge half-space
   rejection.  A fragment is shadowed only when
   `z_occluder + bias < z_receiver` on the normalized `(z_clip+1)/2` scale,
   so equal depths never self-shadow.
3. **Lighting/output pass** — only the selected light's direct diffuse and
   specular terms are scaled by visibility; emission, global/light ambient,
   other lights, the texture environment, fog and the single final
   `color_clamp` are unchanged.  Only the batch's winning color/depth pixels
   are written.

### Supported configuration

The call returns `0` and changes neither framebuffer nor GL state unless all
of the following hold: `GL_PHONG` shading, front and back polygon modes are
`GL_FILL`, depth test enabled with `GL_LESS` and depth write enabled, and
blend, alpha test, stencil test, cull face and scissor test are all disabled.
The selected light must be an enabled directional (`w == 0`) source, the bias
must be finite and non-negative, and the call may not occur inside
`glBegin/glEnd` or display-list compilation.  Inputs must be finite with
non-degenerate normals.  `triangle_count == 0` is a successful no-op that
zeroes the stats.

### Light matrix convention

`light_clip_from_eye` is a column-major, non-singular affine matrix whose last
row is `(0, 0, 0, 1)`, mapping eye space to an orthographic clip cube with
x, y and z each in `[-1, 1]`.  The caller guarantees that increasing light
depth points *away* from the selected light.  Receiver samples that project
outside the clip cube are never tested and therefore stay lit.

The example `examples/irregular_shadow.c` renders a receiver with several
thin occluders, prints the sample/node/test statistics (showing the
hierarchy's sub-linear test count) and writes a PPM image.  The independent
shadow reference and all edge cases live in `tests/irregular_shadow.c`,
registered via `task_support/check.h` in the `capture`, `visibility`,
`lighting` and `hierarchy` groups.

## License

MIT

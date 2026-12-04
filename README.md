# SoftGLRender (task export)

CPU software renderer (see `UPSTREAM.md` for provenance): point/line/triangle
pipeline with a software fragment-shader interface, plus a trimmed rational
bicubic Bezier patch entry for curved-surface preview.

## Build and run

```sh
bash task_support/run.sh baseline   # original 4-sample draw/depth check
bash task_support/run.sh target     # + trimmed-patch module, API probe and checks
```

`target` compiles `src/Render/Software/TrimmedPatchSoft.cpp`, the fixed API
consumer (`task_support/api_consumer.cpp`) and the check groups in
`checks/patch_target.cpp` (roots / trim_visibility / pipeline / failure), runs
them, then runs the original baseline. C++17 + standard library only; no
window system or external assets are needed.

## Trimmed patch drawing (minimal usage)

```cpp
#include "Render/Software/RendererSoft.h"
#include "Render/Software/TrimmedPatchSoft.h"
using namespace SoftGL;

RendererSoft renderer;
// single-sample offscreen color(RGBA8)+depth(FLOAT32) framebuffer
auto color = renderer.createTexture(colorDesc);  color->initImageData();
auto depth = renderer.createTexture(depthDesc);  depth->initImageData();
auto fbo = renderer.createFrameBuffer(true);
fbo->setColorAttachment(color, 0);
fbo->setDepthAttachment(depth);
// program: any vertex shader (unused here) + a fragment shader that may read
// gl->PatchCoord / gl->PatchNormal / gl->PatchId and write FragColor/discard
renderer.beginRenderPass(fbo, clear);
renderer.setViewPort(0, 0, W, H);
renderer.setShaderProgram(program);
renderer.setPipelineStates(pipeline);   // depth/blend/cullFace are honored

TrimmedPatchSoft patch;
patch.id = 1;
for (int j = 0; j < 4; ++j)
  for (int i = 0; i < 4; ++i)
    patch.control[4 * j + i] = {{x_ij, y_ij, z_ij}, 1.0};  // world space, weight
// optional: patch.trims = closed cubic Bezier UV loops (outer + holes)

PatchDrawStatsSoft stats =
    renderer.drawTrimmedPatches({patch}, worldToClip /* glm::dmat4 */);
// stats.boxes / roots / trimTests / shadedRoots report real work done
```

Per pixel center the entry solves `clip.xy/clip.w = ndc` for **all** parameter
roots of the rational bicubic (Bernstein subdivision + Krawczyk-certified
Newton), keeps roots with `clip.z/clip.w` in `[0,1]`, filters them by the
oriented winding numbers of the exact cubic trim loops (points within
`uvTolerance` of the exact boundary are included), then shades the survivors
in increasing depth: face culling and the depth test run before the fragment
shader, a `discard` commits nothing and reveals the next root, and only the
first accepted root is blended/written. The fragment shader receives
`PatchCoord` (u,v), `PatchNormal` (world-space, from the rational partials),
`PatchId`, and the usual `FragCoord`/`FrontFacing`.

Invalid targets/state/options/patch data raise `std::invalid_argument`;
roots or trim decisions that cannot be resolved within
`PatchOptionsSoft::maxBoxes` raise `std::runtime_error`. Both are raised
before any attachment write. See `task_support/patch_contract.md` for the full
interface and coordinate conventions.

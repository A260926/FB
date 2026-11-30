# SoftGLRender (software renderer task export)

CPU software renderer (see `UPSTREAM.md` for provenance). This export adds
trimmed rational bicubic Bezier patch drawing to the software backend.

## Trimmed patch drawing

`RendererSoft::drawTrimmedPatches` renders world-space positive-weight
rational bicubic Bezier patches, trimmed by closed cubic Bezier loops in the
patch's UV domain, into the currently bound single-sample offscreen
color+depth framebuffer. It uses the bound software fragment shader, depth
test and blend state; the vertex shader is not executed. The fragment shader
receives the new builtins `PatchCoord` (uv), `PatchNormal` (world space) and
`PatchId` plus the ordinary `FragCoord`/`FrontFacing`, and writes
`FragColor`/`discard` as usual. See `task_support/patch_contract.md` for the
full interface contract.

```cpp
#include "Render/Software/RendererSoft.h"
#include "Render/Software/ShaderProgramSoft.h"
using namespace SoftGL;

// 1. single-sample offscreen target + bound program/pipeline (as usual)
RendererSoft renderer;
TextureDesc cd;  cd.width = 16; cd.height = 16;
cd.format = TextureFormat_RGBA8;   cd.usage = TextureUsage_AttachmentColor;
auto color = renderer.createTexture(cd);  color->initImageData();
TextureDesc dd = cd; dd.format = TextureFormat_FLOAT32; dd.usage = TextureUsage_AttachmentDepth;
auto depth = renderer.createTexture(dd);  depth->initImageData();
auto fbo = renderer.createFrameBuffer(true);
fbo->setColorAttachment(color, 0);
fbo->setDepthAttachment(depth);

auto program = renderer.createShaderProgram();
dynamic_cast<ShaderProgramSoft *>(program.get())
    ->SetShaders(std::make_shared<MyVertexShader>(), std::make_shared<MyPatchShader>());
RenderStates rs;  rs.depthTest = true;  rs.depthFunc = DepthFunc_LESS;
auto pipeline = renderer.createPipelineStates(rs);
ClearStates clear;  clear.colorFlag = true;  clear.depthFlag = true;
renderer.beginRenderPass(fbo, clear);
renderer.setViewPort(0, 0, 16, 16);
renderer.setShaderProgram(program);
renderer.setPipelineStates(pipeline);

// 2. a bicubic patch: control[4*j+i], i = U index, world space, weight > 0
TrimmedPatchSoft patch;
patch.id = 1;
for (int j = 0; j < 4; j++)
  for (int i = 0; i < 4; i++)
    patch.control[4 * j + i] = {{-1.0 + 2.0 * i / 3.0, -1.0 + 2.0 * j / 3.0, 0.25}, 1.0};

// optional UV trim loops (outer + holes, opposite orientations); none here.

// 3. draw; every pixel center is intersected with the exact rational surface
PatchDrawStatsSoft stats =
    renderer.drawTrimmedPatches({patch}, glm::dmat4(1.0), PatchOptionsSoft{});
renderer.endRenderPass();
```

A patch fragment shader reads the new builtins:

```cpp
class MyPatchShader : public ShaderSoft {
 public:
  void shaderMain() override {
    // gl->PatchCoord  : glm::vec2 (u, v) of the surface root
    // gl->PatchNormal : glm::vec3 normalized dSu x dSv in world space
    // gl->PatchId     : uint64_t patch id
    gl->FragColor = {gl->PatchCoord.x, gl->PatchCoord.y, 0.f, 1.f};
  }
  // ... remaining ShaderSoft overrides ...
};
```

Errors: invalid target/program/pipeline/options/patch input throws
`std::invalid_argument` before any write; roots or trim decisions that cannot
be resolved within `PatchOptionsSoft::maxBoxes` throw `std::runtime_error`
before any write, leaving the attachments unchanged.

## Build and checks

```sh
bash task_support/run.sh target    # patch implementation + roots/trim_visibility/pipeline/failure checks
bash task_support/run.sh baseline  # original four-sample draw/depth baseline
```

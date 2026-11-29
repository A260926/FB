# SoftGLRender

[![CMake MacOS](https://github.com/keith2018/SoftGLRender/actions/workflows/cmake_macos.yml/badge.svg)](https://github.com/keith2018/SoftGLRender/actions/workflows/cmake_macos.yml)
[![CMake Windows](https://github.com/keith2018/SoftGLRender/actions/workflows/cmake_windows.yml/badge.svg)](https://github.com/keith2018/SoftGLRender/actions/workflows/cmake_windows.yml)
[![CMake Linux](https://github.com/keith2018/SoftGLRender/actions/workflows/cmake_linux.yml/badge.svg)](https://github.com/keith2018/SoftGLRender/actions/workflows/cmake_linux.yml)

Tiny C++ software renderer/rasterizer that implements the main steps of the GPU rendering pipeline, including point,
line and polygon rasterization, texture mapping, depth testing, color blending, etc., and emulates vertex shaders and
fragment shaders using C++, 3D models (GLTF) are loaded
by [Assimp](https://github.com/assimp/assimp), and using [GLM](https://github.com/g-truc/glm) as math library. The
project also adds OpenGL and Vulkan renderers implementation, you can switch between them (Software/OpenGL/Vulkan) in
real time while running.

The purpose of this project is to provide a starting point for developers who want to learn about modern graphics
programming.

## Examples

|                               |                                |
|-------------------------------|--------------------------------|
| ![](screenshot/boombox.png)   | ![](screenshot/robot.png)      |
| ![](screenshot/helmet.png)    | ![](screenshot/glasstable.png) |
| ![](screenshot/brickwall.png) | ![](screenshot/cube.png)       |

## Features

### Software Renderer

#### Pipeline

- Vertex shading
- View Frustum culling (line & triangle)
- Perspective Correct Interpolation
- Back-Front face culling
- Point/Line/Triangle rasterization
- Fragment Shading
- Shader derivative `dFdx` `dFdy`
- Depth test & Alpha blending
- Early Z test & Reversed Z
- MSAA 4x

#### Texture Mapping

- Mipmaps generation and sampling
- Sample parameters: `Lod`, `Bias`, `Offset`
- All kinds of texture filtering & wrapping mode
- Image storage tiling and swizzling
    - Linear: pixel values are stored line by line, commonly used as image RGBA buffer
    - Tiled: block base storage, inside the block pixels are stored as `Linear`
    - Morton: block base storage, inside the block pixels are stored as morton pattern (similar to zigzag)

#### Optimization

- Multi-Threading: rasterization is block based with multi-threading support
- SIMD: barycentric coordinate calculation, shader's varying interpolation, etc.

#### Layered thin-sheet distortion (software backend)

The software backend can approximate double-sided thin sheets that both
transmit and reflect across screen-space offsets.  This is intended for thin
layered materials (glass, film, layered foliage); there is no attempt to trace
the refracted path inside the material.  It is only available when drawing
triangles in `PolygonMode_FILL`; the GPU backends are unchanged.

**Lifecycle.** `RendererSoft::beginDistortionCapture()` is called inside an
existing render pass.  It freezes every 1x or 4x sample of the color and depth
attachments at that moment.  The frozen color is the opaque background; the
frozen depth is the opaque occluder used to decide which thin sheets are
visible.  Subsequent `draw()` calls run the normal vertex shader, homogeneous
clipping, fragment shader and coverage path, but only fragments that are
strictly in front of the frozen opaque depth are collected.  Capture never
writes the attachments and thin sheets never occlude one another during
capture, so every layer is recorded.  `endDistortionCapture()` returns a
`std::shared_ptr<const DistortionCaptureSoft>` that owns its background,
opaque depth and fragment records; destroying the source framebuffer, clearing
or starting another capture does not affect it.  The capture is rejected
(null) when a fragment reports illegal weights or when a non-triangle
primitive is drawn while capturing; rejection leaves the attachments
untouched.

Fragment shaders describe a sheet through the fields added to
`ShaderBuiltin` (all reset before every fragment: `discard` false, offsets and
weights zero):

| field | meaning |
|---|---|
| `TransmissionOffset`, `ReflectionOffset` | tap displacement in pixels |
| `TransmissionWeight`, `ReflectionWeight` | per-channel `[0, 0.95]` mix weights |
| `FragColor.rgb` | local color, `[0, 1]` |
| `RenderStates.distortionSurfaceId` | surface identity, shared by clipped fans |

The two weights must be non-negative and sum to at most `0.95` per channel;
offsets must be finite.  One surface contributes at most one layer per pixel
sample; different surfaces may share a depth, in which case the smaller
`distortionSurfaceId` is in front.  Clipped fan triangles keep the same id, so
target samples on shared interior edges are recorded only once.

**Sampling.** `resolveDistortion(capture)` returns a `DistortionImageSoft` with
`width`, `height` and row-major linear `glm::vec3` `pixels`; it does not mutate
the capture.  For each fragment, each branch adds its own offset to the
fragment's pixel center, then performs the bilinear rule: subtract `0.5`,
`floor`, and take the four neighbouring texels.  Out-of-bounds taps are not
renormalized.  With 4x MSAA each tap only reads the same sample index.  The
transmission branch independently selects the nearest strictly deeper sheet,
and the reflection branch independently selects the nearest strictly nearer
one; equal depths are not connected.  Both branches only accept sheets in
front of that tap's opaque surface.  When a tap has no sheet successor, it
returns the frozen background color if the tap's opaque depth lies in the
branch direction, otherwise black; out-of-bounds taps are black.  This is a
discrete screen-space approximation; geometry outside the frame is not
chased.

**Solving.** Per channel a fragment color satisfies
`C = (1 - T - R) * local + T * bilinearTransmission + R * bilinearReflection`.
Near-to-far transmission and far-to-near reflection create cycles.  The
resolver first fixes a sparse dependency graph (every per-pixel layer list is
indexed once and successor taps are located by binary search), then solves the
unique steady state with Gauss-Seidel relaxation.  Because every row sum is at
most `0.95`, the iteration is a contraction; the returned `residual` is the
actual infinity-norm residual `max|A x - b|` and `errorBound` is
`residual / (1 - maxRowSum)`, certifying the per-channel absolute error is
below `1e-6` (in the pre-quantization linear color).  `iterations`,
`recordCount`, `successorQueries` and `matrixNonZeros` are reported.  On
failure nothing is published (`pixels` empty, `errorBound` infinite).
Finally each pixel sample takes its frontmost layer (or the untouched
background) and the samples are averaged; all loop and layer math is floating
point.

The result is independent of submission order and of Early-Z.  With `R = 0`
the sheet degrades to one-way transmission.  See
`examples/layered_distortion.cpp` for a three-sheet example that writes a P6
PPM.

### Viewer

- Config panel based on `imgui`
- Orbit camera controller
- Blinn-Phong shading
- PBR & IBL shading
- Skybox cubeMap & equirectangular
- Shadow mapping
- FXAA anti-aliasing
- RenderDoc in-application frame capture

## Renderer abstraction

All renderers (Software/OpenGL/Vulkan) are implemented based on this abstract renderer class:

```cpp
class Renderer {
 public:
  // framebuffer
  std::shared_ptr<FrameBuffer> createFrameBuffer(bool offscreen);

  // texture
  std::shared_ptr<Texture> createTexture(const TextureDesc &desc);

  // vertex
  std::shared_ptr<VertexArrayObject> createVertexArrayObject(const VertexArray &vertexArray);

  // shader program
  std::shared_ptr<ShaderProgram> createShaderProgram();

  // pipeline states
  std::shared_ptr<PipelineStates> createPipelineStates(const RenderStates &renderStates);

  // uniform
  std::shared_ptr<UniformBlock> createUniformBlock(const std::string &name, int size);
  std::shared_ptr<UniformSampler> createUniformSampler(const std::string &name, const TextureDesc &desc);

  // pipeline
  void beginRenderPass(std::shared_ptr<FrameBuffer> &frameBuffer, const ClearStates &states);
  void setViewPort(int x, int y, int width, int height);
  void setVertexArrayObject(std::shared_ptr<VertexArrayObject> &vao);
  void setShaderProgram(std::shared_ptr<ShaderProgram> &program);
  void setShaderResources(std::shared_ptr<ShaderResources> &uniforms);
  void setPipelineStates(std::shared_ptr<PipelineStates> &states);
  void draw();
  void endRenderPass();
};
```

## Getting Started

### Prerequisites

To build the project, you must first install the following tools:

- CMake 3.10 or higher
- Compiler environment with C++11 support

If you want to run the vulkan renderer, you need to install vulkan library as follows:

1. Download the Vulkan SDK from the official website: https://vulkan.lunarg.com/sdk/home
2. Install the SDK on your system. The installation process may vary depending on your operating system.
3. Set the environment variable VULKAN_SDK/VK_ICD_FILENAMES/VK_LAYER_PATH to the path where you installed the SDK.

### Getting the Code

To get the code for this library, you can clone the GitHub repository using the following command:

```bash
git clone https://github.com/keith2018/SoftGLRender.git
```

Alternatively, you can download the source code as a ZIP file from the GitHub repository.

### Building the Project

To build the project, navigate to the root directory of the repository and run the following commands:

```bash
mkdir build
cmake -B ./build -DCMAKE_BUILD_TYPE=Release
cmake --build ./build --config Release
```

This will generate the executable file and copy assets to directory `bin`, which you can run by executing the following
command:

```bash
cd bin/Release
./SoftGLRender
```

## Directory structure

- `assets`: GLTF models and skybox textures, `assets.json` is the index of all model & skybox materials
- `src`: Main source code directory
    - `Base`: Basic utility classes like file, hash, timer, etc.
    - `Render`: Renderer abstraction, include vertex, texture, uniform, framebuffer, etc.
        - `Software`: Software renderer implementation
        - `OpenGL`: OpenGL renderer implementation
        - `Vulkan`: Vulkan renderer implementation
    - `Viewer`: GLTF loading (based on Assimp), camera & controller, config panel, and render pass management
        - `Shader/GLSL`: GLSL shader code, for OpenGL & Vulkan renderer
        - `Shader/Software`: C++ simulation of vertex shaders and fragment shaders
- `third_party`: External libraries and assets

## Third Party Libraries

- `assimp` [https://github.com/assimp/assimp](https://github.com/assimp/assimp)
- `glfw` [https://github.com/glfw/glfw](https://github.com/glfw/glfw)
- `glm` [https://github.com/g-truc/glm](https://github.com/g-truc/glm)
- `glslang` [https://github.com/KhronosGroup/glslang](https://github.com/KhronosGroup/glslang)
- `imgui` [https://github.com/ocornut/imgui](https://github.com/ocornut/imgui)
- `json11` [https://github.com/dropbox/json11](https://github.com/dropbox/json11)
- `stb_image` [https://github.com/nothings/stb](https://github.com/nothings/stb)
- `vma` [https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator](https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator)

## Contributing

If you would like to contribute to the project, you are welcome to submit pull requests with bug fixes, new features, or
other improvements. Please ensure that your code is well-documented and adheres to the project's coding standards.

## License

This code is licensed under the MIT License (see [LICENSE](LICENSE)).

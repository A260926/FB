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
- Opt-in linear-light color chain: Legacy / Linear / SRGB for 2D RGBA8 color textures and 1x/4x color targets (see the “Linear Light Color Chain” section below)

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

## 线性光色彩链（Legacy / Linear / SRGB Color Chain）

软件渲染器（`RendererSoft`）在默认旧字节链路之外，新增了一条**可以显式开启**的线性光色彩链。
新模式的枚举与既有公共纹理类型声明放在一起，位于 `src/Render/Texture.h`：

```cpp
namespace SoftGL {

enum ColorSpaceMode {
  ColorSpace_Legacy = 0,  // 默认：旧字节采样/绘制路径，数值与历史版本逐值一致
  ColorSpace_Linear = 1,  // RGBA8 字节即线性值：采样 RGB 只做 c/255
  ColorSpace_SRGB   = 2,  // RGBA8 字节按 sRGB 编码存储：采样先解码到线性，输出再编码
};

}  // namespace SoftGL
```

### 设置接口（颜色纹理与颜色附件分别选择）

采样侧（颜色纹理）与目标侧（颜色附件）是**两个相互独立的模式槽位**，一个程序可以混用不同模式的
颜色纹理，并连续绘制到不同模式的目标：

```cpp
#include "Render/Software/RendererSoft.h"
using namespace SoftGL;

RendererSoft renderer;

// 1) 颜色纹理：决定该纹理被采样时的色彩解释（在下次 UniformSampler::setTexture 真实绑定时生效）
TextureDesc texDesc;
texDesc.width = 256; texDesc.height = 256;
texDesc.format = TextureFormat_RGBA8;
texDesc.usage = TextureUsage_Sampler;
std::shared_ptr<Texture> colorTex = renderer.createTexture(texDesc);
colorTex->setColorSpaceMode(ColorSpace_SRGB);   // 或 ColorSpace_Linear / ColorSpace_Legacy
colorTex->initImageData();                      // 之后上传/填充 RGBA8 像素

// 2) 颜色附件（绘制目标）：决定 clear / 混合 / 写入 / MSAA resolve 的色彩空间
TextureDesc fbDesc;
fbDesc.width = 256; fbDesc.height = 256;
fbDesc.format = TextureFormat_RGBA8;
fbDesc.usage = TextureUsage_AttachmentColor;
fbDesc.multiSample = false;                    // true => 已有 4x MSAA 颜色目标
std::shared_ptr<Texture> colorTarget = renderer.createTexture(fbDesc);
colorTarget->initImageData();

std::shared_ptr<FrameBuffer> fbo = renderer.createFrameBuffer(true);
fbo->setColorAttachment(colorTarget, 0);
fbo->setColorAttachmentColorSpace(ColorSpace_SRGB);  // 目标模式，默认 Legacy
```

- `Texture::setColorSpaceMode(ColorSpaceMode)` / `Texture::getColorSpaceMode()`：颜色纹理采样模式。
- `FrameBuffer::setColorAttachmentColorSpace(ColorSpaceMode)` /
  `FrameBuffer::getColorAttachmentColorSpace()`（模式保存在 `FrameBufferAttachment::colorSpace`）：
  颜色附件目标模式；每次 `beginRenderPass` 与 `draw` 都从当前附件重新读取，切换目标或模式后立即生效。
- 模式不缓存在线程 Shader 副本或 `UniformSampler` 中：每线程的 Shader 副本只共享采样器原始指针，
  采样器在每次 `setTexture` 时从当前纹理刷新模式；隐式 LOD 只沿用原有导数/层级规则，不携带模式。

### 支持范围与明确拒绝

新链路只扩展 **2D `TextureFormat_RGBA8` 颜色纹理**与 **1x / 已有 4x 颜色附件**。对
`TextureFormat_FLOAT32`、`TextureType_CUBE`、深度附件（FLOAT32 + `TextureUsage_AttachmentDepth`）
以及未扩展的 GPU 后端资源设置 `ColorSpace_Linear`/`ColorSpace_SRGB` 会**明确抛出
`std::runtime_error`**（FrameBuffer 在未附加颜色纹理、或附加了非 2D RGBA8 纹理时同样拒绝）；
被拒绝后资源模式仍为 `ColorSpace_Legacy`，已有像素与资源不被改变。`ColorSpace_Legacy` 始终可设，
且所有默认值都是 Legacy。

### 各处颜色含义与公式

| 阶段 | Legacy（旧路径，不变） | Linear | SRGB |
|---|---|---|---|
| 纹理输入 | RGBA8 字节经既有字节过滤后 `/255` | 每纹素 `c/255`（RGB 与 alpha 都是字节归一化线性值） | RGB 逐纹素先解码：`c=byte/255`；`c≤0.04045 ⇒ c/12.92`，否则 `((c+0.055)/1.055)^2.4`；alpha 只 `/255` |
| 过滤 | 六种 FilterMode 全部照旧（字节级混合/截断量化） | 解码到**真正的浮点 RGBA** 后再做双线性/层间混合，中间不落回字节 | 同左：解码发生在双线性、offset、wrap、border、mip 层间混合之前，全程浮点 |
| 取样位置/权重 | 原规则 | 完全相同的 UV→纹素坐标、权重、显式/隐式 LOD 选择、offset、wrap 与 border | 同左 |
| Border | 既有 `Border_BLACK/WHITE` 字节枚举 | 边界枚举先得到线性浮点 RGBA（黑=(0,0,0,0)，白=(1,1,1,1)）再参与过滤 | 同左 |
| 自动 mip | 既有空间过滤权重在字节缓冲上生成 | 按既有过滤权重先得到线性浮点值，再按 Linear 编码为本层 RGBA8（`*255` 截断） | 先线性浮点过滤，再按 sRGB 编码为本层 RGBA8；逐层解码-过滤-编码，不用最终截图校色 |
| Shader 结果 | 旧约定（0..1 字节归一化值） | `textureColor()` 返回线性浮点 RGBA，`FragColor` 处于线性空间 | 同左 |
| Clear / 混合 | `clearColor*255` 直接量化；目的色 `字节/255` 后按原 `BlendParameters` 混合 | `clearColor`、`FragColor`、`BlendParameters` 均按线性值解释；读目的色时 Linear 只归一化 | 读目的色时先对目的 RGB 做 sRGB 解码（alpha 始终 `/255`），再在线性域沿用原深度/discard/混合因子与通道规则 |
| 写入 | 原 `u8vec4(float*255)` 截断量化 | RGB/alpha 夹到 `[0,1]` 后按原字节截断规则写入（`floor(v*255)`） | RGB 先编码：`l≤0.0031308 ⇒ 12.92·l`，否则 `1.055·l^(1/2.4)-0.055`；alpha 不编码；再截断量化 |
| 4x resolve | 四个细样本字节直接求均值后截断 | 每个细样本按目标模式解码到线性，线性域求均值，再按目标模式编码量化到结果图 | 同左（不能平均 sRGB 字节；读样本、存样本、resolve 不重复/遗漏转换） |

量化沿用引擎既有的 `glm::u8vec4(float * 255)` `static_cast<uint8_t>` 截断规则
（例如线性 0.5 经 sRGB 编码为约 0.7354，`*255≈187.5` 截断为 **187**，四舍五入约为 188；
而 2 黑 2 白的 4x 样本直接字节平均为 127.5，旧 resolve 截断为 **127**）。

Shader 中可使用新的线性采样入口（`src/Render/Software/ShaderSoft.h`）：

```cpp
glm::vec4 color = ShaderSoft::textureColor(u_sampler, uv);        // 自动按纹理模式返回线性 RGBA
glm::vec4 lod   = ShaderSoft::textureColorLod(u_sampler, uv, lod);
glm::vec4 off   = ShaderSoft::textureColorLodOffset(u_sampler, uv, lod, glm::ivec2(1, 0));
```

旧的 `ShaderSoft::texture(...)` 与 Legacy 绘制路径保持不动，旧截图数值不变
（`task_support/baseline.cpp` 的三角形基线仍输出 `rgba=191,63,127,255`、覆盖 1352 像素）。

### 检查与示例

- `checks/color_target.cpp`：不定义 `main`，包含 `task_support/check.h`，注册
  `filtering` / `framebuffer` / `resolve` 三组共 11 个具名案例、224 个运行时内容断言
  （独立公式核对、六种 Legacy 过滤、wrap/border/offset/显式与隐式 LOD、非方形 mip 与 alpha、
  连续换纹理/换目标、拒绝路径、真实 Shader 绘制 1x/4x 的清除/非对称混合/遮挡/discard/模式切换/多线程、
  4x 黑白样本 sRGB resolve≈187/188 与字节平均 127 的对照及真实样本核对）。
- `examples/linear_material.cpp`：接收输出 PPM 路径，用 `RendererSoft` 的贴图三角形与重叠透明材质
  绘制 Legacy / Linear / SRGB 三个并排面板并写出 P6 PPM：

  ```bash
  bash task_support/run.sh target
  # 或单独运行示例：
  bash task_support/build.sh examples/linear_material.cpp -o .build/example
  .build/example .build/linear.ppm
  ```

`bash task_support/run.sh target` 会重编译实际软件生产文件、新检查与示例，先跑旧三角形基线，
再运行检查（输出 `TARGET_OK cases=11 assertions=224`）并生成、校验 PPM；全程不开窗口、不下载资源。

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

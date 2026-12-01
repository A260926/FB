/*
 * examples/linear_material.cpp
 *
 * SoftGLRender 线性光色彩链示例。
 *
 * 用法:
 *   .build/example <output.ppm>
 *
 * 不打开窗口、不下载资源：使用 RendererSoft 的离屏 2D RGBA8 目标，
 * 用“带贴图的三角形 + 一块重叠的半透明材质”绘制三个并排面板：
 *   左：Legacy 旧字节链（默认行为，完全保持原值）
 *   中：Linear  线性光链（纹理字节即线性值，目标按线性值量化）
 *   右：SRGB    sRGB 链（采样先解码到线性，线性域混合，输出再编码回 sRGB）
 * 最后直接写 P6 PPM（RGB888）。三个面板使用相同的程序化纹理与几何，
 * 重叠透明区域的颜色差异即色彩链差异。
 *
 * 仅使用 C++17 标准库与随附源码。
 */

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "Render/Renderer.h"
#include "Render/Texture.h"
#include "Render/Framebuffer.h"
#include "Render/PipelineStates.h"
#include "Render/Software/RendererSoft.h"
#include "Render/Software/UniformSoft.h"
#include "Render/Software/SamplerSoft.h"
#include "Render/Software/FramebufferSoft.h"
#include "Render/Software/TextureSoft.h"
#include "Render/Software/ShaderSoft.h"

using namespace SoftGL;

namespace example {

struct ShaderDefines {};
struct Vertex {
  glm::vec3 position;
  glm::vec2 texCoord;
};
struct ShaderAttributes {
  glm::vec3 a_position;
  glm::vec2 a_texCoord;
};
struct ShaderVaryings {
  glm::vec2 v_uv;
};
struct ShaderUniforms {
  glm::mat4 u_mvp;
  glm::vec4 u_tint;
  Sampler2DSoft<RGBA> *u_tex;
};

class ExampleShader : public ShaderSoft {
 public:
  ShaderDefines *def = nullptr;
  ShaderAttributes *a = nullptr;
  ShaderUniforms *u = nullptr;
  ShaderVaryings *v = nullptr;

  void bindDefines(void *) override {}
  void bindBuiltin(void *ptr) override { gl = static_cast<ShaderBuiltin *>(ptr); }
  void bindShaderAttributes(void *ptr) override { a = static_cast<ShaderAttributes *>(ptr); }
  void bindShaderUniforms(void *ptr) override { u = static_cast<ShaderUniforms *>(ptr); }
  void bindShaderVaryings(void *ptr) override { v = static_cast<ShaderVaryings *>(ptr); }
  size_t getShaderUniformsSize() override { return sizeof(ShaderUniforms); }
  size_t getShaderVaryingsSize() override { return sizeof(ShaderVaryings); }

  std::vector<std::string> &getDefines() override {
    static std::vector<std::string> defines;
    return defines;
  }
  std::vector<UniformDesc> &getUniformsDesc() override {
    static std::vector<UniformDesc> desc = {
        {"Uniforms", offsetof(ShaderUniforms, u_mvp)},
        {"u_tex", offsetof(ShaderUniforms, u_tex)},
    };
    return desc;
  }
};

class ExampleVS : public ExampleShader {
 public:
  std::shared_ptr<ShaderSoft> clone() override {
    return std::make_shared<ExampleVS>(*this);
  }
  void shaderMain() override {
    gl->Position = u->u_mvp * glm::vec4(a->a_position, 1.0f);
    v->v_uv = a->a_texCoord;
  }
};

// 新色彩链入口 textureColor 会按采样器绑定纹理的模式返回线性浮点 RGBA：
// Legacy 下与旧 texture()/255 数值一致；Linear/SRGB 在过滤前完成解码。
class ExampleFS : public ExampleShader {
 public:
  std::shared_ptr<ShaderSoft> clone() override {
    return std::make_shared<ExampleFS>(*this);
  }
  void shaderMain() override {
    gl->discard = false;
    glm::vec4 texColor = ShaderSoft::textureColor(u->u_tex, v->v_uv);
    gl->FragColor = texColor * u->u_tint;
  }
};

static std::shared_ptr<Texture> createPanelTexture(RendererSoft &renderer, int size,
                                                 ColorSpaceMode mode) {
  TextureDesc desc;
  desc.width = size;
  desc.height = size;
  desc.type = TextureType_2D;
  desc.format = TextureFormat_RGBA8;
  desc.usage = TextureUsage_Sampler;
  auto tex = renderer.createTexture(desc);
  tex->setColorSpaceMode(mode);

  SamplerDesc sampler;
  sampler.filterMin = Filter_LINEAR;
  sampler.filterMag = Filter_LINEAR;
  sampler.wrapS = Wrap_CLAMP_TO_EDGE;
  sampler.wrapT = Wrap_CLAMP_TO_EDGE;
  sampler.borderColor = Border_BLACK;
  tex->setSamplerDesc(sampler);
  tex->initImageData();

  // 程序化“材质”纹理：左→右灰度梯度（含 0/128/255 关键 tap），
  // 上下分别为冷色/暖色条纹，便于观察过滤与色彩空间。
  auto soft = std::dynamic_pointer_cast<TextureSoft<RGBA>>(tex);
  auto buffer = soft->getImage(0).getBuffer(0)->buffer;
  for (int y = 0; y < size; y++) {
    for (int x = 0; x < size; x++) {
      float fx = static_cast<float>(x) / static_cast<float>(size - 1);
      uint8_t gray = static_cast<uint8_t>(std::lround(fx * 255.0f));
      uint8_t r = static_cast<uint8_t>(gray * (y < size / 2 ? 1.0f : 0.85f));
      uint8_t g = static_cast<uint8_t>(gray * (y < size / 2 ? 0.9f : 0.7f));
      uint8_t b = static_cast<uint8_t>(gray * (y < size / 2 ? 0.7f : 1.0f));
      buffer->set(x, y, RGBA(r, g, b, 255));
    }
  }
  return tex;
}

static std::shared_ptr<Texture> createWhiteTexture(RendererSoft &renderer) {
  TextureDesc desc;
  desc.width = 1;
  desc.height = 1;
  desc.type = TextureType_2D;
  desc.format = TextureFormat_RGBA8;
  desc.usage = TextureUsage_Sampler;
  auto tex = renderer.createTexture(desc);
  SamplerDesc sampler;
  sampler.filterMin = Filter_NEAREST;
  sampler.filterMag = Filter_NEAREST;
  tex->setSamplerDesc(sampler);
  tex->initImageData();
  auto soft = std::dynamic_pointer_cast<TextureSoft<RGBA>>(tex);
  soft->getImage(0).getBuffer(0)->buffer->set(0, 0, RGBA(255, 255, 255, 255));
  return tex;
}

static std::shared_ptr<FrameBuffer> createPanelTarget(RendererSoft &renderer, int w, int h,
                                                     ColorSpaceMode mode) {
  TextureDesc desc;
  desc.width = w;
  desc.height = h;
  desc.type = TextureType_2D;
  desc.format = TextureFormat_RGBA8;
  desc.usage = TextureUsage_AttachmentColor;
  auto color = renderer.createTexture(desc);
  color->initImageData();

  auto fbo = renderer.createFrameBuffer(true);
  fbo->setColorAttachment(color, 0);
  fbo->setColorAttachmentColorSpace(mode);
  return fbo;
}

static std::shared_ptr<VertexArrayObject> createVao(RendererSoft &renderer,
                                                    const std::vector<Vertex> &vertices,
                                                    const std::vector<int32_t> &indices) {
  VertexArray va{};
  va.vertexSize = sizeof(Vertex);
  va.vertexesDesc = {{3, sizeof(Vertex), 0}};
  va.vertexesBuffer = reinterpret_cast<uint8_t *>(const_cast<Vertex *>(vertices.data()));
  va.vertexesBufferLength = vertices.size() * sizeof(Vertex);
  va.indexBuffer = const_cast<int32_t *>(indices.data());
  va.indexBufferLength = indices.size() * sizeof(int32_t);
  return renderer.createVertexArrayObject(va);
}

struct DrawArgs {
  int width;
  int height;
  std::shared_ptr<FrameBuffer> fbo;
  std::shared_ptr<Texture> texture;
  glm::vec4 tint;
  bool blend;
  BlendParameters blendParams;
  ClearStates clear;
  std::vector<Vertex> vertices;
  std::vector<int32_t> indices;
};

static void drawMaterial(RendererSoft &renderer, DrawArgs args) {
  auto vao = createVao(renderer, args.vertices, args.indices);

  auto program = renderer.createShaderProgram();
  std::dynamic_pointer_cast<ShaderProgramSoft>(program)
      ->SetShaders(std::make_shared<ExampleVS>(), std::make_shared<ExampleFS>());

  ShaderUniforms uniforms{};
  uniforms.u_mvp = glm::mat4(1.0f);
  uniforms.u_tint = args.tint;
  auto block = renderer.createUniformBlock("Uniforms", sizeof(uniforms));
  block->setData(&uniforms, sizeof(uniforms));

  TextureDesc samplerDesc;
  samplerDesc.type = TextureType_2D;
  samplerDesc.format = TextureFormat_RGBA8;
  auto sampler = renderer.createUniformSampler("u_tex", samplerDesc);
  sampler->setTexture(args.texture);

  auto resources = std::make_shared<ShaderResources>();
  resources->blocks[0] = block;
  resources->samplers[0] = sampler;

  RenderStates states;
  states.depthTest = false;
  states.blend = args.blend;
  states.blendParams = args.blendParams;
  auto pipeline = renderer.createPipelineStates(states);

  renderer.beginRenderPass(args.fbo, args.clear);
  renderer.setViewPort(0, 0, args.width, args.height);
  renderer.setVertexArrayObject(vao);
  renderer.setShaderProgram(program);
  renderer.setShaderResources(resources);
  renderer.setPipelineStates(pipeline);
  renderer.draw();
  renderer.endRenderPass();
}

static void writePpm(const std::string &path, int width, int height,
                    const std::vector<uint8_t> &rgb) {
  std::ofstream out(path, std::ios::out | std::ios::binary | std::ios::trunc);
  if (!out.is_open()) {
    std::fprintf(stderr, "failed to open output: %s\n", path.c_str());
    std::exit(2);
  }
  out << "P6\n" << width << ' ' << height << "\n255\n";
  out.write(reinterpret_cast<const char *>(rgb.data()),
            static_cast<std::streamsize>(rgb.size()));
  out.close();
}

}  // namespace example

int main(int argc, char **argv) {
  using namespace example;

  if (argc < 2) {
    std::fprintf(stderr, "usage: %s <output.ppm>\n", argv[0]);
    return 2;
  }
  const std::string outputPath = argv[1];

  constexpr int kPanel = 200;
  constexpr int kGap = 6;
  constexpr int kPanels = 3;
  const int width = kPanels * kPanel + (kPanels - 1) * kGap;
  const int height = kPanel;

  RendererSoft renderer;
  auto whiteTex = createWhiteTexture(renderer);

  // 三个面板对应的模式：Legacy（旧链）、Linear（线性光）、SRGB（sRGB 色彩链）
  const ColorSpaceMode modes[kPanels] = {ColorSpace_Legacy, ColorSpace_Linear, ColorSpace_SRGB};
  const char *labels[kPanels] = {"Legacy", "Linear", "SRGB"};

  std::vector<uint8_t> ppm(static_cast<size_t>(width) * height * 3, 0);

  for (int p = 0; p < kPanels; p++) {
    ColorSpaceMode mode = modes[p];
    auto texture = createPanelTexture(renderer, 64, mode);
    auto fbo = createPanelTarget(renderer, kPanel, kPanel, mode);

    // 1) 贴图三角形（全屏四边形的两个三角形，不透明）
    std::vector<Vertex> baseVerts = {
        {{-1.f, -1.f, 0.f}, {0.f, 0.f}},
        {{1.f, -1.f, 0.f}, {1.f, 0.f}},
        {{1.f, 1.f, 0.f}, {1.f, 1.f}},
        {{-1.f, 1.f, 0.f}, {0.f, 1.f}},
    };
    std::vector<int32_t> baseIdx = {0, 1, 2, 0, 2, 3};

    ClearStates clear;
    clear.colorFlag = true;
    // 清除色按目标模式的线性含义解释（这里用极暗背景）
    clear.clearColor = glm::vec4(0.02f, 0.02f, 0.03f, 1.0f);

    DrawArgs baseArgs;
    baseArgs.width = kPanel;
    baseArgs.height = kPanel;
    baseArgs.fbo = fbo;
    baseArgs.texture = texture;
    baseArgs.tint = glm::vec4(1.f, 1.f, 1.f, 1.f);
    baseArgs.blend = false;
    baseArgs.clear = clear;
    baseArgs.vertices = baseVerts;
    baseArgs.indices = baseIdx;
    drawMaterial(renderer, baseArgs);

    // 2) 重叠的半透明红色材质三角形（白色 1x1 纹理 * 红色 tint，alpha=0.55）。
    //    非对称常用的 SRC_ALPHA / ONE_MINUS_SRC_ALPHA，混合在目标色彩空间内完成：
    //    Legacy 在字节归一化域；Linear/SRGB 在线性域（SRGB 目的色先解码）。
    std::vector<Vertex> overVerts = {
        {{-0.55f, -0.45f, 0.f}, {0.f, 0.f}},
        {{0.65f, -0.35f, 0.f}, {1.f, 0.f}},
        {{-0.15f, 0.70f, 0.f}, {0.5f, 1.f}},
    };
    std::vector<int32_t> overIdx = {0, 1, 2};

    BlendParameters blend;
    blend.SetBlendFactor(BlendFactor_SRC_ALPHA, BlendFactor_ONE_MINUS_SRC_ALPHA);

    DrawArgs overArgs;
    overArgs.width = kPanel;
    overArgs.height = kPanel;
    overArgs.fbo = fbo;
    overArgs.texture = whiteTex;
    overArgs.tint = glm::vec4(1.0f, 0.12f, 0.08f, 0.55f);  // 线性值
    overArgs.blend = true;
    overArgs.blendParams = blend;
    overArgs.clear = ClearStates{};  // 不再清除
    overArgs.vertices = overVerts;
    overArgs.indices = overIdx;
    drawMaterial(renderer, overArgs);

    renderer.waitIdle();

    // 回读 1x 颜色目标并拼进 PPM（面板之间留深灰间隔）
    auto fbSoft = std::dynamic_pointer_cast<FrameBufferSoft>(fbo);
    auto colorBuffer = fbSoft->getColorBuffer()->buffer;
    int x0 = p * (kPanel + kGap);
    for (int y = 0; y < kPanel; y++) {
      for (int x = 0; x < kPanel; x++) {
        RGBA c = *colorBuffer->get(x, y);
        int ox = x0 + x;
        size_t o = (static_cast<size_t>(y) * width + ox) * 3;
        ppm[o + 0] = c.r;
        ppm[o + 1] = c.g;
        ppm[o + 2] = c.b;
      }
    }
    // 间隔列
    if (p < kPanels - 1) {
      for (int y = 0; y < kPanel; y++) {
        for (int gx = 0; gx < kGap; gx++) {
          int ox = x0 + kPanel + gx;
          size_t o = (static_cast<size_t>(y) * width + ox) * 3;
          ppm[o + 0] = 36;
          ppm[o + 1] = 36;
          ppm[o + 2] = 44;
        }
      }
    }

    // 打印重叠区一个已知像素的数值，便于在日志中核对三种链的差异
    RGBA probe = *colorBuffer->get(kPanel / 2, kPanel / 2);
    std::printf("linear_material panel=%-6s mode=%d overlapCenterRGBA=(%u,%u,%u,%u)\n",
                labels[p], static_cast<int>(mode),
                static_cast<unsigned>(probe.r), static_cast<unsigned>(probe.g),
                static_cast<unsigned>(probe.b), static_cast<unsigned>(probe.a));
  }

  writePpm(outputPath, width, height, ppm);
  std::printf("LINEAR_MATERIAL_OK wrote %s P6 %dx%d bytes=%zu\n",
              outputPath.c_str(), width, height, ppm.size());
  return 0;
}

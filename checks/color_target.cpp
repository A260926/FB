/*
 * checks/color_target.cpp
 *
 * SoftGLRender 线性光色彩链（Legacy / Linear / SRGB）内容检查。
 * 不定义 main；由 task_support/runner.cpp 驱动，注册 filtering / framebuffer / resolve 三组用例。
 */

#include "check.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <stdexcept>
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

namespace ccc {

// ---------------------------------------------------------------------------
// 独立参考公式（与生产实现同公式，但在测试内单独书写，用于核对）
// ---------------------------------------------------------------------------

static double refSrgbDecode(double c) {
  if (c <= 0.04045) {
    return c / 12.92;
  }
  return std::pow((c + 0.055) / 1.055, 2.4);
}

static double refSrgbEncode(double l) {
  if (l <= 0.0031308) {
    return 12.92 * l;
  }
  return 1.055 * std::pow(l, 1.0 / 2.4) - 0.055;
}

// 参考字节量化：与旧 u8vec4(float*255) 的截断规则一致
static uint8_t refByte(double v01, ColorSpaceMode mode) {
  double v = std::clamp(v01, 0.0, 1.0);
  if (mode == ColorSpace_SRGB) {
    v = std::clamp(refSrgbEncode(v), 0.0, 1.0);
  }
  return static_cast<uint8_t>(std::floor(v * 255.0 + 1e-9));
}

static glm::vec4 refDecode(const RGBA &c, ColorSpaceMode mode) {
  double r = static_cast<double>(c.r) / 255.0;
  double g = static_cast<double>(c.g) / 255.0;
  double b = static_cast<double>(c.b) / 255.0;
  double a = static_cast<double>(c.a) / 255.0;
  if (mode == ColorSpace_SRGB) {
    r = refSrgbDecode(r);
    g = refSrgbDecode(g);
    b = refSrgbDecode(b);
  }
  return glm::vec4(static_cast<float>(r), static_cast<float>(g),
                   static_cast<float>(b), static_cast<float>(a));
}

static bool nearly(float a, float b, float eps = 1e-4f) {
  return std::fabs(a - b) <= eps;
}

template <class F>
static bool throwsStd(F &&f) {
  try {
    f();
  } catch (const std::exception &) {
    return true;
  } catch (...) {
    return true;
  }
  return false;
}

// ---------------------------------------------------------------------------
// 测试用 Shader（C++ 模拟顶点/片段着色器，使用新的 textureColor 线性采样入口）
// ---------------------------------------------------------------------------

struct CcDefines {};
struct CcVertex {
  glm::vec3 pos;
  glm::vec2 uv;
};
struct CcAttributes {
  glm::vec3 a_position;
  glm::vec2 a_texCoord;
};
struct CcVaryings {
  glm::vec2 v_uv;
};

struct CcFlatUniforms {
  glm::mat4 u_mvp;
  glm::vec4 u_color;
  float u_discardX = 0.f;
  float u_pad[3] = {0.f, 0.f, 0.f};
};

// 显式实现 ShaderSoft 的绑定接口（不使用硬编码类型名的 CREATE_SHADER_OVERRIDE 宏）
class CcFlatShader : public ShaderSoft {
 public:
  CcDefines *def = nullptr;
  CcAttributes *a = nullptr;
  CcFlatUniforms *u = nullptr;
  CcVaryings *v = nullptr;

  void bindDefines(void *) override {}
  void bindBuiltin(void *ptr) override { gl = static_cast<ShaderBuiltin *>(ptr); }
  void bindShaderAttributes(void *ptr) override { a = static_cast<CcAttributes *>(ptr); }
  void bindShaderUniforms(void *ptr) override { u = static_cast<CcFlatUniforms *>(ptr); }
  void bindShaderVaryings(void *ptr) override { v = static_cast<CcVaryings *>(ptr); }
  size_t getShaderUniformsSize() override { return sizeof(CcFlatUniforms); }
  size_t getShaderVaryingsSize() override { return sizeof(CcVaryings); }

  std::vector<std::string> &getDefines() override {
    static std::vector<std::string> defines;
    return defines;
  }
  std::vector<UniformDesc> &getUniformsDesc() override {
    static std::vector<UniformDesc> desc = {
        {"Uniforms", offsetof(CcFlatUniforms, u_mvp)},
    };
    return desc;
  }
};

class CcFlatVS : public CcFlatShader {
 public:
  CREATE_SHADER_CLONE(CcFlatVS)
  void shaderMain() override {
    gl->Position = u->u_mvp * glm::vec4(a->a_position, 1.0f);
  }
};

class CcFlatFS : public CcFlatShader {
 public:
  CREATE_SHADER_CLONE(CcFlatFS)
  void shaderMain() override {
    gl->discard = false;
    if (u->u_discardX > 0.f && gl->FragCoord.x < u->u_discardX) {
      gl->discard = true;
      return;
    }
    gl->FragColor = u->u_color;
  }
};

struct CcTexUniforms {
  glm::mat4 u_mvp;
  glm::vec4 u_tint;
  Sampler2DSoft<RGBA> *u_texA = nullptr;
  Sampler2DSoft<RGBA> *u_texB = nullptr;
};

class CcTexShader : public ShaderSoft {
 public:
  CcDefines *def = nullptr;
  CcAttributes *a = nullptr;
  CcTexUniforms *u = nullptr;
  CcVaryings *v = nullptr;

  void bindDefines(void *) override {}
  void bindBuiltin(void *ptr) override { gl = static_cast<ShaderBuiltin *>(ptr); }
  void bindShaderAttributes(void *ptr) override { a = static_cast<CcAttributes *>(ptr); }
  void bindShaderUniforms(void *ptr) override { u = static_cast<CcTexUniforms *>(ptr); }
  void bindShaderVaryings(void *ptr) override { v = static_cast<CcVaryings *>(ptr); }
  size_t getShaderUniformsSize() override { return sizeof(CcTexUniforms); }
  size_t getShaderVaryingsSize() override { return sizeof(CcVaryings); }

  std::vector<std::string> &getDefines() override {
    static std::vector<std::string> defines;
    return defines;
  }
  std::vector<UniformDesc> &getUniformsDesc() override {
    static std::vector<UniformDesc> desc = {
        {"Uniforms", offsetof(CcTexUniforms, u_mvp)},
        {"u_texA", offsetof(CcTexUniforms, u_texA)},
        {"u_texB", offsetof(CcTexUniforms, u_texB)},
    };
    return desc;
  }
  size_t getSamplerDerivativeOffset(BaseSampler<RGBA> *) const override {
    return offsetof(CcVaryings, v_uv) / sizeof(float);
  }
};

class CcTexVS : public CcTexShader {
 public:
  CREATE_SHADER_CLONE(CcTexVS)
  void shaderMain() override {
    gl->Position = u->u_mvp * glm::vec4(a->a_position, 1.0f);
    v->v_uv = a->a_texCoord;
  }
};

// 两个不同模式纹理在同一程序中混合，结果处于线性空间
class CcMixFS : public CcTexShader {
 public:
  CREATE_SHADER_CLONE(CcMixFS)
  void shaderMain() override {
    gl->discard = false;
    glm::vec2 uv = v->v_uv;
    glm::vec4 ca = ShaderSoft::textureColor(u->u_texA, uv);
    glm::vec4 cb = ShaderSoft::textureColor(u->u_texB, uv);
    gl->FragColor = (ca + cb) * 0.5f * u->u_tint;
  }
};

// 用于隐式 LOD 导数公式核对的最小 Shader
class CcLodShader : public ShaderSoft {
 public:
  void bindDefines(void *) override {}
  void bindBuiltin(void *ptr) override { gl = static_cast<ShaderBuiltin *>(ptr); }
  void bindShaderAttributes(void *) override {}
  void bindShaderUniforms(void *) override {}
  void bindShaderVaryings(void *) override {}
  size_t getShaderUniformsSize() override { return 0; }
  size_t getShaderVaryingsSize() override { return 0; }
  std::vector<std::string> &getDefines() override {
    static std::vector<std::string> defines;
    return defines;
  }
  std::vector<UniformDesc> &getUniformsDesc() override {
    static std::vector<UniformDesc> desc;
    return desc;
  }
  size_t getSamplerDerivativeOffset(BaseSampler<RGBA> *) const override {
    return 0;
  }
  void shaderMain() override {}
  std::shared_ptr<ShaderSoft> clone() override {
    return nullptr;  // 该 Shader 只用于直接核对 LOD 公式，不进入渲染管线克隆
  }
};

// ---------------------------------------------------------------------------
// 资源 / 绘制辅助
// ---------------------------------------------------------------------------

static std::shared_ptr<Texture> makeSamplerTexture(RendererSoft &r, int w, int h,
                                                  ColorSpaceMode mode,
                                                  FilterMode filterMin = Filter_NEAREST,
                                                  WrapMode wrapS = Wrap_CLAMP_TO_EDGE,
                                                  BorderColor border = Border_BLACK,
                                                  bool useMipmaps = false) {
  TextureDesc td;
  td.width = w;
  td.height = h;
  td.type = TextureType_2D;
  td.format = TextureFormat_RGBA8;
  td.usage = TextureUsage_Sampler;
  td.useMipmaps = useMipmaps;
  auto tex = r.createTexture(td);
  tex->setColorSpaceMode(mode);
  SamplerDesc sd;
  sd.filterMin = filterMin;
  sd.filterMag = Filter_LINEAR;
  sd.wrapS = wrapS;
  sd.wrapT = wrapS;
  sd.wrapR = wrapS;
  sd.borderColor = border;
  tex->setSamplerDesc(sd);
  tex->initImageData();
  return tex;
}

static TextureSoft<RGBA> *rgbaSoft(const std::shared_ptr<Texture> &tex) {
  return dynamic_cast<TextureSoft<RGBA> *>(tex.get());
}

static void setPixel(const std::shared_ptr<Texture> &tex, int x, int y, RGBA c, uint32_t level = 0) {
  rgbaSoft(tex)->getImage(0).getBuffer(level)->buffer->set(x, y, c);
}

static std::shared_ptr<FrameBuffer> makeColorFbo(RendererSoft &r, int w, int h,
                                                 ColorSpaceMode mode, bool msaa4x,
                                                 bool withDepth = false, bool depthMsaa = false) {
  TextureDesc cd;
  cd.width = w;
  cd.height = h;
  cd.type = TextureType_2D;
  cd.format = TextureFormat_RGBA8;
  cd.usage = TextureUsage_AttachmentColor;
  cd.multiSample = msaa4x;
  auto color = r.createTexture(cd);
  color->initImageData();

  auto fbo = r.createFrameBuffer(true);
  fbo->setColorAttachment(color, 0);

  if (withDepth) {
    TextureDesc dd;
    dd.width = w;
    dd.height = h;
    dd.type = TextureType_2D;
    dd.format = TextureFormat_FLOAT32;
    dd.usage = TextureUsage_AttachmentDepth;
    dd.multiSample = depthMsaa && msaa4x;
    auto depth = r.createTexture(dd);
    depth->initImageData();
    fbo->setDepthAttachment(depth);
  }

  fbo->setColorAttachmentColorSpace(mode);
  return fbo;
}

static FrameBufferSoft *fboSoft(const std::shared_ptr<FrameBuffer> &fbo) {
  return dynamic_cast<FrameBufferSoft *>(fbo.get());
}

static RGBA resolvedPixel(const std::shared_ptr<FrameBuffer> &fbo, int x, int y) {
  auto buf = fboSoft(fbo)->getColorBuffer();
  return *buf->buffer->get(x, y);
}

static RGBA msaaSample(const std::shared_ptr<FrameBuffer> &fbo, int x, int y, int sample) {
  auto group = fboSoft(fbo)->getColorBuffer()->bufferMs4x->get(x, y);
  return (*group)[sample];
}

static float depthPixel(const std::shared_ptr<FrameBuffer> &fbo, int x, int y) {
  return *fboSoft(fbo)->getDepthBuffer()->buffer->get(x, y);
}

static std::vector<CcVertex> fullscreenVerts() {
  return {
      {glm::vec3(-1.f, -1.f, 0.f), glm::vec2(0.f, 0.f)},
      {glm::vec3(1.f, -1.f, 0.f), glm::vec2(1.f, 0.f)},
      {glm::vec3(1.f, 1.f, 0.f), glm::vec2(1.f, 1.f)},
      {glm::vec3(-1.f, 1.f, 0.f), glm::vec2(0.f, 1.f)},
  };
}

static std::vector<int32_t> fullscreenIdx() {
  return {0, 1, 2, 0, 2, 3};
}

// 半屏三角形：NDC (-1,-1),(1,-1),(-1,1)，在 16x16 上像素 (8,7) 恰有 2/4 细样本覆盖
static std::vector<CcVertex> halfTriangleVerts() {
  return {
      {glm::vec3(-1.f, -1.f, 0.f), glm::vec2(0.f, 0.f)},
      {glm::vec3(1.f, -1.f, 0.f), glm::vec2(1.f, 0.f)},
      {glm::vec3(-1.f, 1.f, 0.f), glm::vec2(0.f, 1.f)},
  };
}

static std::vector<int32_t> halfTriangleIdx() {
  return {0, 1, 2};
}

static std::shared_ptr<VertexArrayObject> makeVao(RendererSoft &r,
                                                 const std::vector<CcVertex> &verts,
                                                 const std::vector<int32_t> &idx) {
  VertexArray va{};
  va.vertexSize = sizeof(CcVertex);
  va.vertexesDesc = {{3, sizeof(CcVertex), 0}};
  va.vertexesBuffer = reinterpret_cast<uint8_t *>(const_cast<CcVertex *>(verts.data()));
  va.vertexesBufferLength = verts.size() * sizeof(CcVertex);
  va.indexBuffer = const_cast<int32_t *>(idx.data());
  va.indexBufferLength = idx.size() * sizeof(int32_t);
  return r.createVertexArrayObject(va);
}

struct FlatDrawConfig {
  int width = 16;
  int height = 16;
  glm::vec4 color = glm::vec4(1.f, 1.f, 1.f, 1.f);
  float discardX = 0.f;
  float vertexZ = 0.f;
  bool depthTest = false;
  bool blend = false;
  BlendParameters blendParams;
  bool useHalfTriangle = false;
};

static void drawFlat(RendererSoft &r, std::shared_ptr<FrameBuffer> fbo,
                     const FlatDrawConfig &cfg, const ClearStates &clear) {
  std::vector<CcVertex> verts = cfg.useHalfTriangle ? halfTriangleVerts() : fullscreenVerts();
  std::vector<int32_t> idx = cfg.useHalfTriangle ? halfTriangleIdx() : fullscreenIdx();
  for (auto &v : verts) {
    v.pos.z = cfg.vertexZ;
  }
  auto vao = makeVao(r, verts, idx);

  auto prog = r.createShaderProgram();
  std::dynamic_pointer_cast<ShaderProgramSoft>(prog)
      ->SetShaders(std::make_shared<CcFlatVS>(), std::make_shared<CcFlatFS>());

  CcFlatUniforms u{};
  u.u_mvp = glm::mat4(1.f);
  u.u_color = cfg.color;
  u.u_discardX = cfg.discardX;
  auto block = r.createUniformBlock("Uniforms", sizeof(u));
  block->setData(&u, sizeof(u));

  auto resources = std::make_shared<ShaderResources>();
  resources->blocks[0] = block;

  RenderStates rs;
  rs.depthTest = cfg.depthTest;
  rs.blend = cfg.blend;
  rs.blendParams = cfg.blendParams;
  auto states = r.createPipelineStates(rs);

  r.beginRenderPass(fbo, clear);
  r.setViewPort(0, 0, cfg.width, cfg.height);
  r.setVertexArrayObject(vao);
  r.setShaderProgram(prog);
  r.setShaderResources(resources);
  r.setPipelineStates(states);
  r.draw();
  r.endRenderPass();
}

static void drawMixTextures(RendererSoft &r, std::shared_ptr<FrameBuffer> fbo,
                            int width, int height,
                            const std::shared_ptr<UniformSampler> &samplerA,
                            const std::shared_ptr<UniformSampler> &samplerB,
                            const glm::vec4 &tint, const ClearStates &clear) {
  auto verts = fullscreenVerts();
  auto idx = fullscreenIdx();
  auto vao = makeVao(r, verts, idx);

  auto prog = r.createShaderProgram();
  std::dynamic_pointer_cast<ShaderProgramSoft>(prog)
      ->SetShaders(std::make_shared<CcTexVS>(), std::make_shared<CcMixFS>());

  CcTexUniforms u{};
  u.u_mvp = glm::mat4(1.f);
  u.u_tint = tint;
  auto block = r.createUniformBlock("Uniforms", sizeof(u));
  block->setData(&u, sizeof(u));

  auto resources = std::make_shared<ShaderResources>();
  resources->blocks[0] = block;
  resources->samplers[0] = samplerA;
  resources->samplers[1] = samplerB;

  RenderStates rs;
  rs.depthTest = false;
  auto states = r.createPipelineStates(rs);

  r.beginRenderPass(fbo, clear);
  r.setViewPort(0, 0, width, height);
  r.setVertexArrayObject(vao);
  r.setShaderProgram(prog);
  r.setShaderResources(resources);
  r.setPipelineStates(states);
  r.draw();
  r.endRenderPass();
}

static std::shared_ptr<UniformSampler> bindSampler(RendererSoft &r, const std::string &name,
                                                   const std::shared_ptr<Texture> &tex) {
  TextureDesc sd;
  sd.type = TextureType_2D;
  sd.format = TextureFormat_RGBA8;
  auto sampler = r.createUniformSampler(name, sd);
  sampler->setTexture(tex);
  return sampler;
}

// 在 16x16 半屏三角形上找出“恰好两个细样本为白”的像素，返回第一个坐标
static bool findTwoWhiteSamples(const std::shared_ptr<FrameBuffer> &fbo, int w, int h,
                               int &outX, int &outY) {
  for (int y = 0; y < h; y++) {
    for (int x = 0; x < w; x++) {
      int white = 0;
      for (int i = 0; i < 4; i++) {
        if (msaaSample(fbo, x, y, i).r >= 250) {
          white++;
        }
      }
      if (white == 2) {
        outX = x;
        outY = y;
        return true;
      }
    }
  }
  return false;
}

}  // namespace ccc

// ===========================================================================
// filtering 组
// ===========================================================================

static int case_filter_formula_modes() {
  using namespace ccc;

  // 端点公式
  TASK_CHECK(nearly((float)refSrgbDecode(0.0), 0.f, 1e-6f));
  TASK_CHECK(nearly((float)refSrgbDecode(1.0), 1.f, 1e-6f));
  TASK_CHECK(nearly((float)refSrgbEncode(0.0), 0.f, 1e-6f));
  TASK_CHECK(nearly((float)refSrgbEncode(1.0), 1.f, 1e-6f));

  RendererSoft r;

  // 字节 128 的灰 tap：Linear 只除 255 ≈ 0.502；SRGB 先解码 ≈ 0.216（题目所称约 0.214）
  auto texS = makeSamplerTexture(r, 1, 1, ColorSpace_SRGB, Filter_NEAREST);
  setPixel(texS, 0, 0, RGBA(128, 128, 128, 255));
  auto sampS = std::make_shared<Sampler2DSoft<RGBA>>();
  sampS->setTexture(texS);
  glm::vec4 tapS = sampS->textureColor2D(glm::vec2(0.5f, 0.5f));
  TASK_CHECK(nearly(tapS.r, (float)refSrgbDecode(128.0 / 255.0), 2e-4f));
  TASK_CHECK(tapS.r > 0.210f && tapS.r < 0.222f);

  auto texL = makeSamplerTexture(r, 1, 1, ColorSpace_Linear, Filter_NEAREST);
  setPixel(texL, 0, 0, RGBA(128, 128, 128, 255));
  auto sampL = std::make_shared<Sampler2DSoft<RGBA>>();
  sampL->setTexture(texL);
  glm::vec4 tapL = sampL->textureColor2D(glm::vec2(0.5f, 0.5f));
  TASK_CHECK(nearly(tapL.r, 128.f / 255.f, 1e-6f));
  // 线性 0.5 量级与 sRGB 后置/前置解码 ~0.214 的显著差别
  TASK_CHECK(std::fabs(tapL.r - tapS.r) > 0.28f);
  TASK_CHECK(tapL.r > 0.49f && tapS.r < 0.23f);

  // alpha 始终是字节归一化线性值，不做 gamma
  auto texA = makeSamplerTexture(r, 1, 1, ColorSpace_SRGB, Filter_NEAREST);
  setPixel(texA, 0, 0, RGBA(10, 20, 30, 64));
  auto sampA = std::make_shared<Sampler2DSoft<RGBA>>();
  sampA->setTexture(texA);
  glm::vec4 tapA = sampA->textureColor2D(glm::vec2(0.5f, 0.5f));
  TASK_CHECK(nearly(tapA.a, 64.f / 255.f, 1e-6f));
  TASK_CHECK(!nearly(tapA.a, (float)refSrgbDecode(64.0 / 255.0), 1e-3f));
  TASK_CHECK(nearly(tapA.r, (float)refSrgbDecode(10.0 / 255.0), 2e-4f));
  TASK_CHECK(nearly(tapA.b, (float)refSrgbDecode(30.0 / 255.0), 2e-4f));

  // 编码端点与 0.5 的量化
  RGBA whiteS = colorEncodeBytes(glm::vec4(1.f), ColorSpace_SRGB);
  RGBA blackS = colorEncodeBytes(glm::vec4(0.f), ColorSpace_SRGB);
  TASK_CHECK(whiteS.r == 255 && whiteS.g == 255 && whiteS.b == 255 && whiteS.a == 255);
  TASK_CHECK(blackS.r == 0 && blackS.a == 0);
  RGBA midS = colorEncodeBytes(glm::vec4(0.5f), ColorSpace_SRGB);
  TASK_CHECK(midS.r == refByte(0.5, ColorSpace_SRGB) && midS.r >= 186 && midS.r <= 188);
  RGBA midL = colorEncodeBytes(glm::vec4(0.5f), ColorSpace_Linear);
  TASK_CHECK(midL.r == 127);

  // 公共公式函数与测试内独立参考一致
  TASK_CHECK(nearly((float)colorSrgbDecode(128.0 / 255.0), (float)refSrgbDecode(128.0 / 255.0), 1e-12f));
  TASK_CHECK(nearly((float)colorSrgbEncode(0.5), (float)refSrgbEncode(0.5), 1e-12f));
  return 0;
}

static int case_filter_bilinear_mip_float() {
  using namespace ccc;

  RendererSoft r;

  // 黑白两个纹素在权重 0.5 处双线性：SRGB 先解码后混合 => 恰好线性 0.5
  auto tBW = makeSamplerTexture(r, 2, 1, ColorSpace_SRGB, Filter_LINEAR);
  setPixel(tBW, 0, 0, RGBA(0, 0, 0, 255));
  setPixel(tBW, 1, 0, RGBA(255, 255, 255, 255));
  auto sBW = std::make_shared<Sampler2DSoft<RGBA>>();
  sBW->setTexture(tBW);
  glm::vec4 mid = sBW->textureColor2D(glm::vec2(0.5f, 0.5f));
  TASK_CHECK(nearly(mid.r, 0.5f, 1e-5f));
  TASK_CHECK(nearly(mid.a, 1.f, 1e-6f));

  // 直接核对双线性权重：2x2 已知纹素，像素坐标 uv=(0.75,1.25)
  // => x=floor(0.25)=0 fx=0.25；y=floor(0.75)=0 fy=0.75，四个 tap 全部在界内
  auto t4 = makeSamplerTexture(r, 2, 2, ColorSpace_Linear, Filter_LINEAR);
  setPixel(t4, 0, 0, RGBA(0, 0, 0, 255));    // s1 (x0,y0)
  setPixel(t4, 1, 0, RGBA(255, 0, 0, 255));  // s2 (x1,y0)
  setPixel(t4, 0, 1, RGBA(0, 255, 0, 128));   // s3 (x0,y1)
  setPixel(t4, 1, 1, RGBA(0, 0, 255, 64));    // s4 (x1,y1)
  {
    auto *buf = rgbaSoft(t4)->getImage(0).getBuffer(0)->buffer.get();
    glm::vec4 border(0.f);
    glm::vec4 got = BaseSampler<RGBA>::colorSamplePixelBilinear(
        buf, glm::vec2(0.75f, 1.25f), Wrap_CLAMP_TO_EDGE, border, ColorSpace_Linear);
    glm::vec4 s1 = colorDecodeBytes(RGBA(0, 0, 0, 255), ColorSpace_Linear);
    glm::vec4 s2 = colorDecodeBytes(RGBA(255, 0, 0, 255), ColorSpace_Linear);
    glm::vec4 s3 = colorDecodeBytes(RGBA(0, 255, 0, 128), ColorSpace_Linear);
    glm::vec4 s4 = colorDecodeBytes(RGBA(0, 0, 255, 64), ColorSpace_Linear);
    float fx = 0.25f, fy = 0.75f;
    glm::vec4 expect = glm::mix(glm::mix(s1, s2, fx), glm::mix(s3, s4, fx), fy);
    TASK_CHECK(nearly(got.r, expect.r, 1e-5f));
    TASK_CHECK(nearly(got.g, expect.g, 1e-5f));
    TASK_CHECK(nearly(got.b, expect.b, 1e-5f));
    TASK_CHECK(nearly(got.a, expect.a, 1e-5f));
  }

  // 非整数层间：2x2(level0 黑白) + 1x1(level1=128)，lod=0.5 层间权重 0.5，全程浮点不提前量化
  {
    TextureDesc td;
    td.width = 2;
    td.height = 2;
    td.format = TextureFormat_RGBA8;
    td.useMipmaps = true;
    auto tm = r.createTexture(td);
    tm->setColorSpaceMode(ColorSpace_SRGB);
    SamplerDesc sd;
    sd.filterMin = Filter_LINEAR_MIPMAP_LINEAR;
    sd.filterMag = Filter_LINEAR;
    tm->setSamplerDesc(sd);
    tm->initImageData();  // 只分配 mip 层级
    auto ts = rgbaSoft(tm);
    auto b0 = ts->getImage(0).getBuffer(0)->buffer;
    for (int y = 0; y < 2; y++) {
      b0->set(0, y, RGBA(0, 0, 0, 255));
      b0->set(1, y, RGBA(255, 255, 255, 255));
    }
    ts->getImage(0).getBuffer(1)->buffer->set(0, 0, RGBA(128, 128, 128, 255));

    auto sm = std::make_shared<Sampler2DSoft<RGBA>>();
    sm->setTexture(tm);
    glm::vec4 got = sm->textureColor2DLod(glm::vec2(0.5f, 0.5f), 0.5f);
    float level0 = 0.5f;  // 0/255 解码后双线性 0.5
    float level1 = (float)refSrgbDecode(128.0 / 255.0);
    float expect = 0.5f * level0 + 0.5f * level1;
    TASK_CHECK(nearly(got.r, expect, 2e-4f));
    // 旧字节路径会在每层/混合阶段落回字节：127 -> /255 ≈ 0.498，与浮点结果明显不同
    RGBA legacy = sm->texture2DLod(glm::vec2(0.5f, 0.5f), 0.5f);
    TASK_CHECK(legacy.r == 127);
    TASK_CHECK(std::fabs(got.r - legacy.r / 255.f) > 0.01f);
  }

  // 非方形 mip + alpha：4x2 纹理走“自动生成 mip”的 setImageData 路径（新模式）
  {
    const int W = 4, H = 2;
    auto srcBuf = Buffer<RGBA>::makeDefault(W, H);
    for (int y = 0; y < H; y++) {
      for (int x = 0; x < W; x++) {
        // 每列灰度递增；alpha 行内交替 0/255 以核对 alpha 线性过滤
        uint8_t v = static_cast<uint8_t>((x * 255) / (W - 1));
        uint8_t a = (y == 0) ? 0 : 255;
        srcBuf->set(x, y, RGBA(v, v, v, a));
      }
    }
    TextureDesc td;
    td.width = W;
    td.height = H;
    td.format = TextureFormat_RGBA8;
    td.useMipmaps = true;
    auto tm = r.createTexture(td);
    tm->setColorSpaceMode(ColorSpace_Linear);
    SamplerDesc sd;
    sd.filterMin = Filter_LINEAR_MIPMAP_LINEAR;
    tm->setSamplerDesc(sd);
    std::vector<std::shared_ptr<Buffer<RGBA>>> buffers{srcBuf};
    tm->setImageData(buffers);  // 触发新模式 mip 生成

    auto ts = rgbaSoft(tm);
    TASK_CHECK(ts->getImage(0).getBuffer(0)->width == 4);
    TASK_CHECK(ts->getImage(0).getBuffer(1)->width == 2);
    TASK_CHECK(ts->getImage(0).getBuffer(1)->height == 1);
    TASK_CHECK(ts->getImage(0).getBuffer(2)->width == 1);
    TASK_CHECK(ts->getImage(0).getBuffer(2)->height == 1);

    // 独立按既有空间权重核算 level1(2x1) 的 (0,0)：
    // ratio=(4/2=2, 2/1=2)，uv=(0*2+0.5*2, 0*2+0.5*2)=(1,1)（输入像素坐标）
    // bilinear 在 4x2 源上：x=floor(1-0.5)=0 fx=0.5；y=floor(1-0.5)=0 fy=0.5
    // tap 坐标 (0,0)=rgba(0,0,0,0) (1,0)=rgba(85,85,85,0) (0,1)=rgba(0,0,0,255) (1,1)=rgba(85,85,85,255)
    // Linear 解码即 /255；权重 0.5 双线性
    glm::vec4 s00 = colorDecodeBytes(RGBA(0, 0, 0, 0), ColorSpace_Linear);
    glm::vec4 s10 = colorDecodeBytes(RGBA(85, 85, 85, 0), ColorSpace_Linear);
    glm::vec4 s01 = colorDecodeBytes(RGBA(0, 0, 0, 255), ColorSpace_Linear);
    glm::vec4 s11 = colorDecodeBytes(RGBA(85, 85, 85, 255), ColorSpace_Linear);
    glm::vec4 expectL1 = glm::mix(glm::mix(s00, s10, 0.5f), glm::mix(s01, s11, 0.5f), 0.5f);
    RGBA gotL1 = ts->getImage(0).getBuffer(1)->buffer->get(0, 0) ? *ts->getImage(0).getBuffer(1)->buffer->get(0, 0) : RGBA();
    RGBA expBytes = colorEncodeBytes(expectL1, ColorSpace_Linear);
    TASK_CHECK(std::abs(int(gotL1.r) - int(expBytes.r)) <= 1);
    TASK_CHECK(std::abs(int(gotL1.a) - int(expBytes.a)) <= 1);
    // alpha 过滤结果约 0.5 线性 => 字节约 127/128，不能被当成 sRGB 编码或提前量化成 0/255
    TASK_CHECK(gotL1.a >= 126 && gotL1.a <= 128);
  }
  return 0;
}

static int case_filter_wrap_border_lod_legacy() {
  using namespace ccc;

  RendererSoft r;

  // border：CLAMP_TO_BORDER 越界 tap 先把边界枚举色解码为线性浮点再参与过滤
  {
    auto tB = makeSamplerTexture(r, 2, 2, ColorSpace_SRGB, Filter_NEAREST,
                                Wrap_CLAMP_TO_BORDER, Border_WHITE);
    for (int y = 0; y < 2; y++)
      for (int x = 0; x < 2; x++) setPixel(tB, x, y, RGBA(100, 100, 100, 255));
    auto sB = std::make_shared<Sampler2DSoft<RGBA>>();
    sB->setTexture(tB);
    glm::vec4 outside = sB->textureColor2D(glm::vec2(-0.5f, 0.5f));
    TASK_CHECK(nearly(outside.r, 1.f, 1e-5f) && nearly(outside.a, 1.f, 1e-5f));

    auto tK = makeSamplerTexture(r, 2, 2, ColorSpace_Linear, Filter_NEAREST,
                                Wrap_CLAMP_TO_BORDER, Border_BLACK);
    for (int y = 0; y < 2; y++)
      for (int x = 0; x < 2; x++) setPixel(tK, x, y, RGBA(200, 200, 200, 255));
    auto sK = std::make_shared<Sampler2DSoft<RGBA>>();
    sK->setTexture(tK);
    glm::vec4 outK = sK->textureColor2D(glm::vec2(0.5f, 2.0f));
    TASK_CHECK(nearly(outK.r, 0.f, 1e-6f) && nearly(outK.a, 0.f, 1e-6f));

    // border 参与双线性：直接调用颜色双线性，一个 tap 为白边界
    auto *buf = rgbaSoft(tB)->getImage(0).getBuffer(0)->buffer.get();
    glm::vec4 whiteBorder(1.f, 1.f, 1.f, 1.f);
    // 像素坐标 uv=(-0.5,0.5): x=floor(-1.0)=-1 fx=fract(-1)=0 -> 第一列 tap 全是 border
    glm::vec4 g = BaseSampler<RGBA>::colorSamplePixelBilinear(
        buf, glm::vec2(-0.5f, 0.5f), Wrap_CLAMP_TO_BORDER, whiteBorder, ColorSpace_SRGB);
    TASK_CHECK(nearly(g.r, 1.f, 1e-5f));
  }

  // wrap 三种模式 + offset：用 Linear 模式（数值=字节/255，便于独立核对）
  {
    auto tW = makeSamplerTexture(r, 2, 1, ColorSpace_Linear, Filter_NEAREST, Wrap_REPEAT);
    setPixel(tW, 0, 0, RGBA(0, 0, 0, 255));
    setPixel(tW, 1, 0, RGBA(255, 255, 255, 255));
    auto sW = std::make_shared<Sampler2DSoft<RGBA>>();
    sW->setTexture(tW);
    // uv u=1.25 -> 像素 x=floor(2.5)=2 -> REPEAT 2%2=0 => 黑
    TASK_CHECK(nearly(sW->textureColor2D(glm::vec2(1.25f, 0.5f)).r, 0.f, 1e-6f));
    // uv u=0.75 -> 像素 x=floor(1.5)=1 => 白
    TASK_CHECK(nearly(sW->textureColor2D(glm::vec2(0.75f, 0.5f)).r, 1.f, 1e-6f));

    auto tM = makeSamplerTexture(r, 2, 1, ColorSpace_Linear, Filter_NEAREST, Wrap_MIRRORED_REPEAT);
    setPixel(tM, 0, 0, RGBA(0, 0, 0, 255));
    setPixel(tM, 1, 0, RGBA(255, 255, 255, 255));
    auto sM = std::make_shared<Sampler2DSoft<RGBA>>();
    sM->setTexture(tM);
    // 像素 x=2（uv=1.25*2）经镜像规则映射到 x=1 => 白
    TASK_CHECK(nearly(sM->textureColor2D(glm::vec2(1.25f, 0.5f)).r, 1.f, 1e-6f));

    // offset：uv 命中 x=0 黑 texel，加 offset.x=1 后取 x=1 白
    auto tO = makeSamplerTexture(r, 2, 1, ColorSpace_Linear, Filter_NEAREST, Wrap_CLAMP_TO_EDGE);
    setPixel(tO, 0, 0, RGBA(0, 0, 0, 255));
    setPixel(tO, 1, 0, RGBA(255, 255, 255, 255));
    auto sO = std::make_shared<Sampler2DSoft<RGBA>>();
    sO->setTexture(tO);
    glm::vec4 noOff = sO->textureColor2DLodOffset(glm::vec2(0.25f, 0.5f), 0.f, glm::ivec2(0));
    glm::vec4 off1 = sO->textureColor2DLodOffset(glm::vec2(0.25f, 0.5f), 0.f, glm::ivec2(1));
    TASK_CHECK(nearly(noOff.r, 0.f, 1e-6f));
    TASK_CHECK(nearly(off1.r, 1.f, 1e-6f));
  }

  // 显式 LOD：手工填充 4x4 / 2x2 / 1x1 三个层级为不同常量
  {
    TextureDesc td;
    td.width = 4;
    td.height = 4;
    td.format = TextureFormat_RGBA8;
    td.useMipmaps = true;
    auto tm = r.createTexture(td);
    tm->setColorSpaceMode(ColorSpace_Linear);
    SamplerDesc sd;
    sd.filterMin = Filter_LINEAR_MIPMAP_NEAREST;
    tm->setSamplerDesc(sd);
    tm->initImageData();
    auto ts = rgbaSoft(tm);
    auto fillLevel = [&](uint32_t lv, RGBA c) {
      auto buf = ts->getImage(0).getBuffer(lv)->buffer;
      for (int y = 0; y < (int)buf->getHeight(); y++)
        for (int x = 0; x < (int)buf->getWidth(); x++) buf->set(x, y, c);
    };
    fillLevel(0, RGBA(10, 10, 10, 255));
    fillLevel(1, RGBA(100, 100, 100, 255));
    fillLevel(2, RGBA(200, 200, 200, 255));
    auto sm = std::make_shared<Sampler2DSoft<RGBA>>();
    sm->setTexture(tm);
    glm::vec4 lod0 = sm->textureColor2DLod(glm::vec2(0.5f, 0.5f), 0.f);
    glm::vec4 lod1 = sm->textureColor2DLod(glm::vec2(0.5f, 0.5f), 1.f);
    glm::vec4 lod2 = sm->textureColor2DLod(glm::vec2(0.5f, 0.5f), 2.f);
    TASK_CHECK(nearly(lod0.r, 10.f / 255.f, 1e-6f));
    TASK_CHECK(nearly(lod1.r, 100.f / 255.f, 1e-6f));
    TASK_CHECK(nearly(lod2.r, 200.f / 255.f, 1e-6f));
  }

  // 隐式 LOD：用导数上下文核对 getSampler2DLod 公式，并经 lodFunc 接入取样层级
  {
    TextureDesc td;
    td.width = 4;
    td.height = 4;
    td.format = TextureFormat_RGBA8;
    td.useMipmaps = true;
    auto tm = r.createTexture(td);
    tm->setColorSpaceMode(ColorSpace_Linear);
    SamplerDesc sd;
    sd.filterMin = Filter_LINEAR_MIPMAP_LINEAR;
    tm->setSamplerDesc(sd);
    tm->initImageData();
    auto ts = rgbaSoft(tm);
    for (uint32_t lv = 0; lv < ts->getImage(0).levels.size(); lv++) {
      auto buf = ts->getImage(0).getBuffer(lv)->buffer;
      RGBA c(static_cast<uint8_t>(20 + lv * 80), 0, 0, 255);
      for (int y = 0; y < (int)buf->getHeight(); y++)
        for (int x = 0; x < (int)buf->getWidth(); x++) buf->set(x, y, c);
    }

    BaseSampler2D<RGBA> bs;
    bs.setFilterMode(Filter_LINEAR_MIPMAP_LINEAR);
    bs.setWrapMode(Wrap_CLAMP_TO_EDGE);
    bs.setColorSpaceMode(ColorSpace_Linear);
    bs.borderColor() = RGBA(0, 0, 0, 0);
    bs.setImage(&ts->getImage(0));

    CcLodShader lodFs;
    lodFs.prepareExecMain();
    ShaderBuiltin builtin;
    glm::vec2 q0(0.5f, 0.5f), q1(1.0f, 0.5f), q2(0.5f, 1.0f), q3(1.0f, 1.0f);
    builtin.dfCtx.p0 = &q0.x;
    builtin.dfCtx.p1 = &q1.x;
    builtin.dfCtx.p2 = &q2.x;
    builtin.dfCtx.p3 = &q3.x;
    lodFs.gl = &builtin;
    float lod = lodFs.getSampler2DLod(&bs);
    // uv 导数 0.5 * 纹理尺寸 4 = 2 texel -> d=4 -> 0.5*log2(4)=1
    TASK_CHECK(nearly(lod, 1.0f, 1e-4f));

    bs.setLodFunc(&lodFs.texLodFunc);
    glm::vec2 uv(0.5f, 0.5f);
    glm::vec4 implicitLod = bs.textureColor2DImpl(uv, 0.f);
    glm::vec4 explicitLod1 = bs.textureColor2DLodImpl(uv, 1.0f);
    TASK_CHECK(nearly(implicitLod.r, explicitLod1.r, 1e-5f));
    TASK_CHECK(nearly(implicitLod.r, 100.f / 255.f, 2e-3f));  // level1 常量 100
  }

  // Legacy 六种过滤方式仍走旧字节实现，结果保持既有截断/量化行为
  {
    auto tL = makeSamplerTexture(r, 2, 1, ColorSpace_Legacy, Filter_NEAREST);
    setPixel(tL, 0, 0, RGBA(0, 0, 0, 255));
    setPixel(tL, 1, 0, RGBA(255, 255, 255, 255));
    auto sL = std::make_shared<Sampler2DSoft<RGBA>>();
    sL->setTexture(tL);
    TASK_CHECK(sL->texture2D(glm::vec2(0.25f, 0.5f)).r == 0);   // NEAREST 取 x=0
    TASK_CHECK(sL->texture2D(glm::vec2(0.75f, 0.5f)).r == 255);  // NEAREST 取 x=1

    SamplerDesc sd;
    sd.filterMin = Filter_LINEAR;
    tL->setSamplerDesc(sd);
    sL->setTexture(tL);
    RGBA lin = sL->texture2D(glm::vec2(0.5f, 0.5f));
    TASK_CHECK(lin.r == 127);  // 旧字节双线性逐级混合 + 截断

    const FilterMode six[6] = {Filter_NEAREST, Filter_LINEAR, Filter_NEAREST_MIPMAP_NEAREST,
                               Filter_LINEAR_MIPMAP_NEAREST, Filter_NEAREST_MIPMAP_LINEAR,
                               Filter_LINEAR_MIPMAP_LINEAR};
    for (FilterMode fm : six) {
      auto t = makeSamplerTexture(r, 4, 4, ColorSpace_Legacy, fm, Wrap_CLAMP_TO_EDGE,
                                  Border_BLACK, fm > Filter_LINEAR);
      auto ts = rgbaSoft(t);
      for (uint32_t lv = 0; lv < ts->getImage(0).levels.size(); lv++) {
        auto buf = ts->getImage(0).getBuffer(lv)->buffer;
        for (int y = 0; y < (int)buf->getHeight(); y++)
          for (int x = 0; x < (int)buf->getWidth(); x++)
            buf->set(x, y, RGBA(128, 128, 128, 255));
      }
      auto sm = std::make_shared<Sampler2DSoft<RGBA>>();
      sm->setTexture(t);
      RGBA out = sm->texture2DLod(glm::vec2(0.5f, 0.5f), 0.f);
      // 全 128 常量纹理在任何过滤方式下都应保持字节 128（旧路径不做色彩转换）
      TASK_CHECK(out.r == 128 && out.g == 128 && out.b == 128 && out.a == 255);
    }
  }
  return 0;
}

static int case_filter_binding_switch_reject() {
  using namespace ccc;

  RendererSoft r;

  // 同一个 UniformSampler 底层 Sampler2D 连续换绑不同模式纹理，模式必须随真实绑定刷新
  auto texS = makeSamplerTexture(r, 1, 1, ColorSpace_SRGB, Filter_NEAREST);
  setPixel(texS, 0, 0, RGBA(128, 128, 128, 255));
  auto texL = makeSamplerTexture(r, 1, 1, ColorSpace_Linear, Filter_NEAREST);
  setPixel(texL, 0, 0, RGBA(128, 128, 128, 255));
  auto texLegacy = makeSamplerTexture(r, 1, 1, ColorSpace_Legacy, Filter_NEAREST);
  setPixel(texLegacy, 0, 0, RGBA(128, 128, 128, 255));

  auto shared = std::make_shared<Sampler2DSoft<RGBA>>();
  shared->setTexture(texS);
  TASK_CHECK(nearly(shared->textureColor2D(glm::vec2(0.5f, 0.5f)).r, 0.215861f, 2e-4f));
  shared->setTexture(texL);
  TASK_CHECK(nearly(shared->textureColor2D(glm::vec2(0.5f, 0.5f)).r, 0.501961f, 1e-5f));
  shared->setTexture(texLegacy);
  TASK_CHECK(nearly(shared->textureColor2D(glm::vec2(0.5f, 0.5f)).r, 128.f / 255.f, 1e-6f));
  shared->setTexture(texS);
  TASK_CHECK(nearly(shared->textureColor2D(glm::vec2(0.5f, 0.5f)).r, 0.215861f, 2e-4f));

  // 一个程序混用不同模式纹理：两个独立采样器各取 128 tap，线性混合结果可独立核算
  auto mixS = std::make_shared<Sampler2DSoft<RGBA>>();
  mixS->setTexture(texS);
  auto mixL = std::make_shared<Sampler2DSoft<RGBA>>();
  mixL->setTexture(texL);
  glm::vec4 a = mixS->textureColor2D(glm::vec2(0.5f, 0.5f));
  glm::vec4 b = mixL->textureColor2D(glm::vec2(0.5f, 0.5f));
  float mixed = 0.5f * (a.r + b.r);
  float expectMixed = 0.5f * ((float)refSrgbDecode(128.0 / 255.0) + 128.f / 255.f);
  TASK_CHECK(nearly(mixed, expectMixed, 2e-4f));
  TASK_CHECK(mixed > 0.35f && mixed < 0.37f);

  // 不支持的资源设置新模式必须明确拒绝，且资源模式/像素不被改变
  {
    TextureDesc fd;
    fd.width = 4;
    fd.height = 4;
    fd.format = TextureFormat_FLOAT32;
    fd.usage = TextureUsage_AttachmentDepth;
    auto f32 = r.createTexture(fd);
    f32->initImageData();
    TASK_CHECK(f32->getColorSpaceMode() == ColorSpace_Legacy);
    TASK_CHECK(throwsStd([&] { f32->setColorSpaceMode(ColorSpace_SRGB); }));
    TASK_CHECK(throwsStd([&] { f32->setColorSpaceMode(ColorSpace_Linear); }));
    TASK_CHECK(f32->getColorSpaceMode() == ColorSpace_Legacy);
  }
  {
    TextureDesc cd;
    cd.width = 4;
    cd.height = 4;
    cd.type = TextureType_CUBE;
    cd.format = TextureFormat_RGBA8;
    auto cube = r.createTexture(cd);
    cube->initImageData();
    TASK_CHECK(throwsStd([&] { cube->setColorSpaceMode(ColorSpace_SRGB); }));
    TASK_CHECK(cube->getColorSpaceMode() == ColorSpace_Legacy);
  }
  {
    // 未附加颜色纹理的 FBO 设置目标模式要拒绝
    auto fbo = r.createFrameBuffer(true);
    TASK_CHECK(throwsStd([&] { fbo->setColorAttachmentColorSpace(ColorSpace_Linear); }));
  }
  {
    // FLOAT32 颜色附件作为目标也要拒绝
    TextureDesc fd;
    fd.width = 8;
    fd.height = 8;
    fd.format = TextureFormat_FLOAT32;
    fd.usage = TextureUsage_AttachmentColor;
    auto ftex = r.createTexture(fd);
    ftex->initImageData();
    auto fbo = r.createFrameBuffer(true);
    fbo->setColorAttachment(ftex, 0);
    TASK_CHECK(throwsStd([&] { fbo->setColorAttachmentColorSpace(ColorSpace_SRGB); }));
    TASK_CHECK(fbo->getColorAttachmentColorSpace() == ColorSpace_Legacy);
  }
  {
    // Cube 颜色附件作为目标也要拒绝
    TextureDesc cd;
    cd.width = 8;
    cd.height = 8;
    cd.type = TextureType_CUBE;
    cd.format = TextureFormat_RGBA8;
    auto ctex = r.createTexture(cd);
    ctex->initImageData();
    auto fbo = r.createFrameBuffer(true);
    std::shared_ptr<Texture> ct = ctex;
    fbo->setColorAttachment(ct, TEXTURE_CUBE_MAP_POSITIVE_X, 0);
    TASK_CHECK(throwsStd([&] { fbo->setColorAttachmentColorSpace(ColorSpace_Linear); }));
  }
  // Legacy 永远可设，默认值正确
  TASK_CHECK(texS->getColorSpaceMode() == ColorSpace_SRGB);
  TASK_CHECK(r.createFrameBuffer(true)->getColorAttachmentColorSpace() == ColorSpace_Legacy);
  return 0;
}

// ===========================================================================
// framebuffer 组（真实 Shader 绘制）
// ===========================================================================

static int case_frame_clear_and_mode_switch() {
  using namespace ccc;

  RendererSoft r;
  const int W = 16, H = 16;
  const glm::vec4 clearLinear(0.5f, 0.25f, 0.1f, 1.0f);
  const glm::vec4 drawLinear(0.2f, 0.8f, 0.4f, 1.0f);

  // 同一 1x FBO 连续切换三种目标模式：清除值按各模式解释，随后整屏常量绘制
  auto fbo = makeColorFbo(r, W, H, ColorSpace_Legacy, false);

  struct ModeExpect {
    ColorSpaceMode mode;
    uint8_t clearR;
    uint8_t drawR;
    uint8_t drawG;
    uint8_t drawB;
  };
  ModeExpect seq[3] = {
      {ColorSpace_Legacy, refByte(clearLinear.r, ColorSpace_Legacy),
       refByte(drawLinear.r, ColorSpace_Legacy), refByte(drawLinear.g, ColorSpace_Legacy),
       refByte(drawLinear.b, ColorSpace_Legacy)},
      {ColorSpace_Linear, refByte(clearLinear.r, ColorSpace_Linear),
       refByte(drawLinear.r, ColorSpace_Linear), refByte(drawLinear.g, ColorSpace_Linear),
       refByte(drawLinear.b, ColorSpace_Linear)},
      {ColorSpace_SRGB, refByte(clearLinear.r, ColorSpace_SRGB),
       refByte(drawLinear.r, ColorSpace_SRGB), refByte(drawLinear.g, ColorSpace_SRGB),
       refByte(drawLinear.b, ColorSpace_SRGB)},
  };

  for (int mi = 0; mi < 3; mi++) {
    ColorSpaceMode m = seq[mi].mode;
    fbo->setColorAttachmentColorSpace(m);
    TASK_CHECK(fbo->getColorAttachmentColorSpace() == m);

    ClearStates cl;
    cl.colorFlag = true;
    cl.clearColor = clearLinear;

    // 只做 clear（beginRenderPass 内完成），先核对清除字节
    {
      FlatDrawConfig cfg;
      cfg.width = W;
      cfg.height = H;
      cfg.color = drawLinear;
      // 用一次真实绘制驱动 begin；清除结果在绘制前已写入，这里改为单独 begin 读取不可行，
      // 因此通过“绘制颜色与清除不同 + 角落像素未被三角形覆盖”的方式核对清除：
      // 全屏三角形覆盖所有像素，故清除核对放在 blend 用例；此处核对绘制结果。
      drawFlat(r, fbo, cfg, cl);
    }

    RGBA center = resolvedPixel(fbo, W / 2, H / 2);
    RGBA corner = resolvedPixel(fbo, 1, 1);
    TASK_CHECK(std::abs(int(center.r) - int(seq[mi].drawR)) <= 1);
    TASK_CHECK(std::abs(int(center.g) - int(seq[mi].drawG)) <= 1);
    TASK_CHECK(std::abs(int(center.b) - int(seq[mi].drawB)) <= 1);
    TASK_CHECK(center.a == 255);
    TASK_CHECK(std::abs(int(corner.r) - int(seq[mi].drawR)) <= 1);

    if (m == ColorSpace_SRGB) {
      // 线性 0.2/0.8/0.4 经 sRGB 编码后应明显比 Legacy 直接量化更亮/不同
      TASK_CHECK(center.r > seq[0].drawR + 20);
      TASK_CHECK(center.g > 200);
    }
    if (m == ColorSpace_Legacy) {
      // 旧路径常量色 0.2/0.8/0.4 -> 截断字节 51/204/102
      TASK_CHECK(center.r == 51 && center.g == 204 && center.b == 102);
    }
  }

  // 切回 SRGB 再画一次，确认没有沿用上一轮 Legacy/Linear 目标模式
  fbo->setColorAttachmentColorSpace(ColorSpace_SRGB);
  ClearStates cl;
  cl.colorFlag = true;
  cl.clearColor = glm::vec4(0.f, 0.f, 0.f, 1.f);
  FlatDrawConfig cfg;
  cfg.color = glm::vec4(0.5f, 0.5f, 0.5f, 1.f);
  drawFlat(r, fbo, cfg, cl);
  RGBA gray = resolvedPixel(fbo, 8, 8);
  TASK_CHECK(gray.r >= 186 && gray.r <= 188);  // encode(0.5) 截断 187
  TASK_CHECK(gray.r != 127);                    // 不是 Legacy/Linear 的 127
  return 0;
}

static int case_frame_asymmetric_blend() {
  using namespace ccc;

  RendererSoft r;
  const int W = 16, H = 16;
  const glm::vec4 clearLin(0.5f, 0.25f, 0.1f, 1.0f);
  const glm::vec4 src(0.2f, 0.8f, 0.4f, 0.6f);

  BlendParameters bp;
  bp.blendFuncRgb = BlendFunc_ADD;
  bp.blendSrcRgb = BlendFactor_SRC_ALPHA;
  bp.blendDstRgb = BlendFactor_ONE_MINUS_DST_COLOR;
  bp.blendFuncAlpha = BlendFunc_ADD;
  bp.blendSrcAlpha = BlendFactor_SRC_ALPHA;
  bp.blendDstAlpha = BlendFactor_ONE_MINUS_SRC_ALPHA;

  ColorSpaceMode modes[3] = {ColorSpace_Legacy, ColorSpace_Linear, ColorSpace_SRGB};
  for (ColorSpaceMode m : modes) {
    auto fbo = makeColorFbo(r, W, H, m, false);

    ClearStates cl;
    cl.colorFlag = true;
    cl.clearColor = clearLin;

    FlatDrawConfig cfg;
    cfg.width = W;
    cfg.height = H;
    cfg.color = src;
    cfg.blend = true;
    cfg.blendParams = bp;
    drawFlat(r, fbo, cfg, cl);

    // 取明确位于单个全屏三角形内部的像素 (4,12)（全屏四边形两个三角形仅共享对角线 y=x，
    // 不能取对角线上的点，否则开启混合时会被两个三角形各混合一次）
    RGBA px = resolvedPixel(fbo, 4, 12);

    // 独立参考：清除字节 -> 按目标模式解码目的色 -> 同一非对称因子在线性域混合 -> 按模式编码
    RGBA clearBytes = colorEncodeBytes(clearLin, m);
    glm::vec4 dst = refDecode(clearBytes, m);
    double sr = src.r, sg = src.g, sb = src.b, sa = src.a;
    double dr = dst.r, dg = dst.g, db = dst.b, da = dst.a;
    double outR = sr * sa + dr * (1.0 - dr);
    double outG = sg * sa + dg * (1.0 - dg);
    double outB = sb * sa + db * (1.0 - db);
    double outA = sa * sa + da * (1.0 - sa);
    uint8_t er = refByte((float)outR, m);
    uint8_t eg = refByte((float)outG, m);
    uint8_t eb = refByte((float)outB, m);
    // alpha 始终不做 sRGB 编码，只做字节归一化量化
    uint8_t ea = refByte((float)outA, ColorSpace_Legacy);
    (void)ea;

    TASK_CHECK(std::abs(int(px.r) - int(er)) <= 2);
    TASK_CHECK(std::abs(int(px.g) - int(eg)) <= 2);
    TASK_CHECK(std::abs(int(px.b) - int(eb)) <= 2);
    TASK_CHECK(std::abs(int(px.a) - int(ea)) <= 2);

    if (m == ColorSpace_SRGB) {
      // 线性域混合后的结果经 sRGB 编码：R 约 163、G 约 213、B 约 155，明显不同于 Legacy 字节域
      TASK_CHECK(px.r >= 158 && px.r <= 168);
      TASK_CHECK(px.g >= 205 && px.g <= 220);
      TASK_CHECK(px.b >= 148 && px.b <= 162);
      TASK_CHECK(px.a >= 190 && px.a <= 196);
    } else {
      // Legacy/Linear 该场景数值一致（目的字节归一化即线性），R≈94 G≈169 B≈83 A≈193
      TASK_CHECK(px.r >= 90 && px.r <= 98);
      TASK_CHECK(px.g >= 165 && px.g <= 173);
      TASK_CHECK(px.b >= 79 && px.b <= 87);
      TASK_CHECK(px.a >= 190 && px.a <= 196);
    }
  }
  return 0;
}

static int case_frame_occlusion_discard_threads() {
  using namespace ccc;

  RendererSoft r;
  const int W = 16, H = 16;

  // ---- 遮挡：先画远的绿色全屏 (z=0.8)，再画近的红色中心三角 (z=0.2)，深度 LESS ----
  {
    auto fbo = makeColorFbo(r, W, H, ColorSpace_SRGB, false, true, false);
    ClearStates cl;
    cl.colorFlag = true;
    cl.depthFlag = true;
    cl.clearColor = glm::vec4(0.05f, 0.05f, 0.2f, 1.f);
    cl.clearDepth = 1.f;

    FlatDrawConfig farCfg;
    farCfg.color = glm::vec4(0.1f, 0.8f, 0.1f, 1.f);
    farCfg.depthTest = true;
    farCfg.vertexZ = 0.8f;  // 远：写入深度 0.8
    drawFlat(r, fbo, farCfg, cl);

    // 近的红色半屏三角 z=0.2，深度 LESS 通过 0.8 并更新深度；覆盖区域应为红色
    FlatDrawConfig nearCfg;
    nearCfg.color = glm::vec4(0.9f, 0.1f, 0.1f, 1.f);
    nearCfg.depthTest = true;
    nearCfg.vertexZ = 0.2f;
    nearCfg.useHalfTriangle = true;
    ClearStates cl2;  // 不清屏、不清深度
    drawFlat(r, fbo, nearCfg, cl2);

    // 半屏三角覆盖 x+y<=16（NDC 三角映射），取 (4,4) 应在近三角内 => 红
    RGBA nearPx = resolvedPixel(fbo, 4, 4);
    TASK_CHECK(nearPx.r > 200 && nearPx.g < 130 && nearPx.b < 130);
    TASK_CHECK(std::abs(depthPixel(fbo, 4, 4) - 0.2f) < 1e-4f);
    // (14,14) 在半屏三角外 => 保留远的绿色
    RGBA farPx = resolvedPixel(fbo, 14, 14);
    TASK_CHECK(farPx.g > 200 && farPx.r < 130 && farPx.b < 130);
    TASK_CHECK(std::abs(depthPixel(fbo, 14, 14) - 0.8f) < 1e-4f);
  }

  // ---- discard：SRGB 目标，左 8 列被片段 discard，保留清除色；右侧为绘制色 ----
  {
    auto fbo = makeColorFbo(r, W, H, ColorSpace_SRGB, false);
    ClearStates cl;
    cl.colorFlag = true;
    cl.clearColor = glm::vec4(0.1f, 0.2f, 0.3f, 1.f);
    FlatDrawConfig cfg;
    cfg.color = glm::vec4(0.9f, 0.9f, 0.9f, 1.f);
    cfg.discardX = 8.0f;
    drawFlat(r, fbo, cfg, cl);

    RGBA left = resolvedPixel(fbo, 2, 8);
    RGBA leftExp = colorEncodeBytes(glm::vec4(0.1f, 0.2f, 0.3f, 1.f), ColorSpace_SRGB);
    TASK_CHECK(std::abs(int(left.r) - int(leftExp.r)) <= 1);
    TASK_CHECK(std::abs(int(left.g) - int(leftExp.g)) <= 1);
    TASK_CHECK(std::abs(int(left.b) - int(leftExp.b)) <= 1);
    RGBA right = resolvedPixel(fbo, 12, 8);
    RGBA rightExp = colorEncodeBytes(glm::vec4(0.9f), ColorSpace_SRGB);
    TASK_CHECK(std::abs(int(right.r) - int(rightExp.r)) <= 1);
    TASK_CHECK(right.r > 230);
  }

  // ---- 多线程：128x128 4x SRGB 大三角/全屏绘制产生多个 block 并行任务 ----
  {
    const int BW = 128, BH = 128;
    auto fbo = makeColorFbo(r, BW, BH, ColorSpace_SRGB, true);
    ClearStates cl;
    cl.colorFlag = true;
    cl.clearColor = glm::vec4(0.f, 0.f, 0.f, 1.f);
    glm::vec4 bigColor(0.5f, 0.25f, 0.75f, 1.f);
    FlatDrawConfig cfg;
    cfg.width = BW;
    cfg.height = BH;
    cfg.color = bigColor;
    drawFlat(r, fbo, cfg, cl);

    RGBA exp = colorEncodeBytes(bigColor, ColorSpace_SRGB);
    int checkPoints[][2] = {{64, 64}, {10, 10}, {120, 120}, {40, 90}};
    for (auto &p : checkPoints) {
      RGBA dst = resolvedPixel(fbo, p[0], p[1]);
      TASK_CHECK(std::abs(int(dst.r) - int(exp.r)) <= 1);
      TASK_CHECK(std::abs(int(dst.g) - int(exp.g)) <= 1);
      TASK_CHECK(std::abs(int(dst.b) - int(exp.b)) <= 1);
      RGBA s0 = msaaSample(fbo, p[0], p[1], 0);
      TASK_CHECK(std::abs(int(s0.r) - int(exp.r)) <= 1);
    }
  }

  // ---- 连续多轮、1x/4x 与模式交替，重建设备线程 Shader 副本，结果稳定 ----
  {
    auto fbo1 = makeColorFbo(r, 32, 32, ColorSpace_Legacy, false);
    auto fbo4 = makeColorFbo(r, 32, 32, ColorSpace_SRGB, true);
    for (int iter = 0; iter < 8; iter++) {
      glm::vec4 c((iter & 1) ? 0.8f : 0.2f, 0.5f, (iter & 2) ? 0.9f : 0.1f, 1.f);
      ClearStates cl;
      cl.colorFlag = true;
      cl.clearColor = glm::vec4(0.f, 0.f, 0.f, 1.f);
      FlatDrawConfig cfg1;
      cfg1.width = 32;
      cfg1.height = 32;
      cfg1.color = c;
      drawFlat(r, fbo1, cfg1, cl);
      RGBA lpx = resolvedPixel(fbo1, 16, 16);
      RGBA lexp = colorEncodeBytes(c, ColorSpace_Legacy);
      TASK_CHECK(std::abs(int(lpx.r) - int(lexp.r)) <= 1);

      FlatDrawConfig cfg4;
      cfg4.width = 32;
      cfg4.height = 32;
      cfg4.color = c;
      drawFlat(r, fbo4, cfg4, cl);
      RGBA spx = resolvedPixel(fbo4, 16, 16);
      RGBA sexp = colorEncodeBytes(c, ColorSpace_SRGB);
      TASK_CHECK(std::abs(int(spx.r) - int(sexp.r)) <= 1);
    }
  }
  return 0;
}

static int case_frame_mixed_textures_continuous_targets() {
  using namespace ccc;

  RendererSoft r;
  const int W = 16, H = 16;

  // 两张 1x1 纹理同字节 128，分别为 SRGB / Linear 采样模式
  auto texS = makeSamplerTexture(r, 1, 1, ColorSpace_SRGB, Filter_NEAREST);
  setPixel(texS, 0, 0, RGBA(128, 128, 128, 255));
  auto texL = makeSamplerTexture(r, 1, 1, ColorSpace_Linear, Filter_NEAREST);
  setPixel(texL, 0, 0, RGBA(128, 128, 128, 255));
  auto saS = bindSampler(r, "u_texA", texS);
  auto saL = bindSampler(r, "u_texB", texL);

  const float mixLinear = 0.5f * ((float)refSrgbDecode(128.0 / 255.0) + 128.f / 255.f);

  // 同一程序（两个不同模式纹理）连续绘制到三种模式目标
  ColorSpaceMode modes[3] = {ColorSpace_SRGB, ColorSpace_Linear, ColorSpace_Legacy};
  for (ColorSpaceMode m : modes) {
    auto fbo = makeColorFbo(r, W, H, m, false);
    ClearStates cl;
    cl.colorFlag = true;
    cl.clearColor = glm::vec4(0.f, 0.f, 0.f, 1.f);
    drawMixTextures(r, fbo, W, H, saS, saL, glm::vec4(1.f), cl);
    RGBA px = resolvedPixel(fbo, 8, 8);
    RGBA exp = colorEncodeBytes(glm::vec4(mixLinear, mixLinear, mixLinear, 1.f), m);
    TASK_CHECK(std::abs(int(px.r) - int(exp.r)) <= 1);
    TASK_CHECK(std::abs(int(px.g) - int(exp.g)) <= 1);
    TASK_CHECK(std::abs(int(px.b) - int(exp.b)) <= 1);
    TASK_CHECK(px.a == 255);
    if (m == ColorSpace_SRGB) {
      // 混合线性值 ~0.359 编码后约 159；与任一单模式结果都不同
      TASK_CHECK(px.r >= 155 && px.r <= 163);
    }
    if (m == ColorSpace_Legacy) {
      // Legacy 目标走原字节写入：线性混合值直接 *255 截断 ≈ 91
      TASK_CHECK(px.r >= 90 && px.r <= 92);
    }
  }

  // 真实绘制中连续换纹理：同一采样器对象先绑 SRGB 再绑 Linear，配合单纹理绘制程序
  // （复用 mix 程序但把两个采样器都指向当前纹理），验证下一次真实绑定生效
  {
    auto fbo = makeColorFbo(r, W, H, ColorSpace_SRGB, false);
    ClearStates cl;
    cl.colorFlag = true;
    cl.clearColor = glm::vec4(0.f, 0.f, 0.f, 1.f);

    auto saCur = bindSampler(r, "u_texA", texS);
    auto saDummy = bindSampler(r, "u_texB", texS);
    drawMixTextures(r, fbo, W, H, saCur, saDummy, glm::vec4(1.f), cl);
    RGBA srgbOnly = resolvedPixel(fbo, 8, 8);
    RGBA sExp = colorEncodeBytes(glm::vec4((float)refSrgbDecode(128.0 / 255.0)), ColorSpace_SRGB);
    TASK_CHECK(std::abs(int(srgbOnly.r) - int(sExp.r)) <= 1);

    // 重新绑定为 Linear 纹理（同一个 UniformSamplerSoft / 内部 Sampler2DSoft）
    saCur->setTexture(texL);
    saDummy->setTexture(texL);
    ClearStates cl2;
    cl2.colorFlag = true;
    cl2.clearColor = glm::vec4(0.f, 0.f, 0.f, 1.f);
    drawMixTextures(r, fbo, W, H, saCur, saDummy, glm::vec4(1.f), cl2);
    RGBA linearOnly = resolvedPixel(fbo, 8, 8);
    RGBA lExp = colorEncodeBytes(glm::vec4(128.f / 255.f), ColorSpace_SRGB);
    TASK_CHECK(std::abs(int(linearOnly.r) - int(lExp.r)) <= 1);
    TASK_CHECK(linearOnly.r != srgbOnly.r);
  }
  return 0;
}

// ===========================================================================
// resolve 组（4x MSAA）
// ===========================================================================

static int case_resolve_blackwhite_srgb_vs_average() {
  using namespace ccc;

  RendererSoft r;
  const int W = 16, H = 16;

  // SRGB 4x：半屏三角形产生 2 黑 2 白细样本
  auto fboS = makeColorFbo(r, W, H, ColorSpace_SRGB, true);
  ClearStates clS;
  clS.colorFlag = true;
  clS.clearColor = glm::vec4(0.f, 0.f, 0.f, 1.f);
  FlatDrawConfig cfg;
  cfg.width = W;
  cfg.height = H;
  cfg.color = glm::vec4(1.f, 1.f, 1.f, 1.f);
  cfg.useHalfTriangle = true;
  drawFlat(r, fboS, cfg, clS);

  int sx = -1, sy = -1;
  TASK_CHECK(findTwoWhiteSamples(fboS, W, H, sx, sy));
  TASK_CHECK(sx >= 0 && sy >= 0);

  // 核对真实目标细样本（bufferMs4x）：两个 0 两个 255（顺序随样本位置）；
  // 清除色 alpha=1、绘制色 alpha=1，故四个细样本 alpha 均为 255
  int blackCnt = 0, whiteCnt = 0;
  for (int i = 0; i < 4; i++) {
    RGBA s = msaaSample(fboS, sx, sy, i);
    if (s.r == 0 && s.g == 0 && s.b == 0) blackCnt++;
    if (s.r == 255 && s.g == 255 && s.b == 255) whiteCnt++;
    TASK_CHECK(s.a == 255);
  }
  TASK_CHECK(blackCnt == 2 && whiteCnt == 2);

  // 最终 resolve 像素：先解码各样本 -> 线性均值 0.5 -> sRGB 编码量化
  RGBA resolvedS = resolvedPixel(fboS, sx, sy);
  uint8_t expectedS = refByte(0.5, ColorSpace_SRGB);  // 公式值 187（截断；四舍五入为 188）
  TASK_CHECK(resolvedS.r == expectedS);
  TASK_CHECK(resolvedS.r >= 185 && resolvedS.r <= 190);
  TASK_CHECK(std::abs(int(resolvedS.g) - int(resolvedS.r)) <= 1);
  TASK_CHECK(std::abs(int(resolvedS.b) - int(resolvedS.r)) <= 1);

  // 同几何的 Legacy 4x：直接字节平均 (255+255+0+0)/4 = 127.5 -> 旧截断量化 127
  auto fboL = makeColorFbo(r, W, H, ColorSpace_Legacy, true);
  ClearStates clL;
  clL.colorFlag = true;
  clL.clearColor = glm::vec4(0.f, 0.f, 0.f, 1.f);
  drawFlat(r, fboL, cfg, clL);
  int lx = -1, ly = -1;
  TASK_CHECK(findTwoWhiteSamples(fboL, W, H, lx, ly));
  RGBA resolvedL = resolvedPixel(fboL, lx, ly);
  TASK_CHECK(resolvedL.r == 127);
  TASK_CHECK(resolvedL.g == 127 && resolvedL.b == 127);

  // 关键对照：sRGB 线性 resolve ~187/188，直接字节平均 ~127，二者绝不能相同
  TASK_CHECK(resolvedS.r - resolvedL.r >= 55);
  // 直接字节平均的独立算式
  float byteAvg = (255.f + 255.f + 0.f + 0.f) / 4.f;
  TASK_CHECK(static_cast<uint8_t>(byteAvg) == 127);
  // 线性域均值再编码的独立算式
  double linearAvg = (refSrgbDecode(255.0 / 255.0) + refSrgbDecode(255.0 / 255.0) +
                      refSrgbDecode(0.0) + refSrgbDecode(0.0)) /
                     4.0;
  TASK_CHECK(std::abs(linearAvg - 0.5) < 1e-6);
  TASK_CHECK(refByte(linearAvg, ColorSpace_SRGB) == resolvedS.r);
  return 0;
}

static int case_resolve_linear_and_uniform_roundtrip() {
  using namespace ccc;

  RendererSoft r;
  const int W = 16, H = 16;

  // Linear 4x 同样的黑白样本：解码仅 /255，线性均值 0.5，Linear 编码只归一化 -> 127
  {
    auto fbo = makeColorFbo(r, W, H, ColorSpace_Linear, true);
    ClearStates cl;
    cl.colorFlag = true;
    cl.clearColor = glm::vec4(0.f, 0.f, 0.f, 1.f);
    FlatDrawConfig cfg;
    cfg.width = W;
    cfg.height = H;
    cfg.color = glm::vec4(1.f, 1.f, 1.f, 1.f);
    cfg.useHalfTriangle = true;
    drawFlat(r, fbo, cfg, cl);
    int x, y;
    TASK_CHECK(findTwoWhiteSamples(fbo, W, H, x, y));
    RGBA dst = resolvedPixel(fbo, x, y);
    TASK_CHECK(dst.r == refByte(0.5, ColorSpace_Linear));
    TASK_CHECK(dst.r == 127);
  }

  // 全像素全覆盖常量线性色 0.5 的 SRGB 4x：4 个细样本应全部为同一编码字节，
  // resolve 走 decode -> 均值 -> encode，结果等于一次往返，不能平均 sRGB 字节或重复转换
  {
    auto fbo = makeColorFbo(r, W, H, ColorSpace_SRGB, true);
    ClearStates cl;
    cl.colorFlag = true;
    cl.clearColor = glm::vec4(0.f, 0.f, 0.f, 1.f);
    FlatDrawConfig cfg;
    cfg.width = W;
    cfg.height = H;
    cfg.color = glm::vec4(0.5f, 0.5f, 0.5f, 1.f);  // 线性 0.5 -> 样本字节 187
    drawFlat(r, fbo, cfg, cl);

    for (int p = 0; p < 4; p++) {
      RGBA s = msaaSample(fbo, 8, 8, p);
      TASK_CHECK(s.r == 187 && s.g == 187 && s.b == 187 && s.a == 255);
    }
    RGBA dst = resolvedPixel(fbo, 8, 8);
    glm::vec4 decoded = colorDecodeBytes(RGBA(187, 187, 187, 255), ColorSpace_SRGB);
    RGBA roundTrip = colorEncodeBytes(decoded, ColorSpace_SRGB);
    TASK_CHECK(dst.r == roundTrip.r);
    TASK_CHECK(std::abs(int(dst.r) - 187) <= 1);
    // 若错误地直接平均字节再当 sRGB 输出会得到 187（相同输入），这里改用 128 常量样本核对往返
  }

  // 常量线性色选成编码后恰好 128 附近：FragColor 取 encode 逆关系不便，
  // 直接让着色器输出线性值 128/255（Linear 语义）在 SRGB 目标上 => 样本是 sRGB 编码该值
  {
    auto fbo = makeColorFbo(r, W, H, ColorSpace_SRGB, true);
    ClearStates cl;
    cl.colorFlag = true;
    cl.clearColor = glm::vec4(0.f, 0.f, 0.f, 1.f);
    float lin = 128.f / 255.f;
    FlatDrawConfig cfg;
    cfg.width = W;
    cfg.height = H;
    cfg.color = glm::vec4(lin, lin, lin, 1.f);
    drawFlat(r, fbo, cfg, cl);
    RGBA s0 = msaaSample(fbo, 4, 4, 0);
    RGBA expSample = colorEncodeBytes(glm::vec4(lin), ColorSpace_SRGB);
    TASK_CHECK(std::abs(int(s0.r) - int(expSample.r)) <= 1);
    RGBA dst = resolvedPixel(fbo, 4, 4);
    // resolve 对四个相同样本做 decode->mean->encode，必须与单样本往返一致
    RGBA rt = colorEncodeBytes(colorDecodeBytes(s0, ColorSpace_SRGB), ColorSpace_SRGB);
    TASK_CHECK(std::abs(int(dst.r) - int(rt.r)) <= 1);
    TASK_CHECK(dst.r != 127 || s0.r != 127);  // 不是简单字节均值 127
  }
  return 0;
}

static int case_resolve_mode_switch_sequence() {
  using namespace ccc;

  RendererSoft r;
  const int W = 16, H = 16;

  // 同一个 4x FBO/颜色纹理依次切换 SRGB -> Legacy -> Linear -> SRGB，
  // 每次重新清除并绘制同一半屏黑白三角形，resolve 必须随当前目标模式变化且无模式残留
  auto fbo = makeColorFbo(r, W, H, ColorSpace_SRGB, true);
  FlatDrawConfig cfg;
  cfg.width = W;
  cfg.height = H;
  cfg.color = glm::vec4(1.f, 1.f, 1.f, 1.f);
  cfg.useHalfTriangle = true;

  auto drawOnce = [&](ColorSpaceMode m, uint8_t expectResolveR) {
    fbo->setColorAttachmentColorSpace(m);
    ClearStates cl;
    cl.colorFlag = true;
    cl.clearColor = glm::vec4(0.f, 0.f, 0.f, 1.f);
    drawFlat(r, fbo, cfg, cl);
    int x, y;
    bool found = findTwoWhiteSamples(fbo, W, H, x, y);
    TASK_CHECK(found);
    RGBA dst = resolvedPixel(fbo, x, y);
    TASK_CHECK(std::abs(int(dst.r) - int(expectResolveR)) <= 1);
    // 样本缓冲确实被重新清除/写入：该像素恰有两个 0 两个 255/255 附近
    int hi = 0, lo = 0;
    for (int i = 0; i < 4; i++) {
      uint8_t v = msaaSample(fbo, x, y, i).r;
      if (v >= 250) hi++;
      if (v <= 5) lo++;
    }
    TASK_CHECK(hi == 2 && lo == 2);
  };

  drawOnce(ColorSpace_SRGB, refByte(0.5, ColorSpace_SRGB));  // 187
  drawOnce(ColorSpace_Legacy, 127);
  drawOnce(ColorSpace_Linear, 127);
  drawOnce(ColorSpace_SRGB, refByte(0.5, ColorSpace_SRGB));   // 回到 187
  return 0;
}

// ---------------------------------------------------------------------------
// 注册：三组，每组至少两个具名案例；runner 校验组名与数量
// ---------------------------------------------------------------------------

TaskCase task_cases[] = {
    {"filtering", "formula_modes_alpha", case_filter_formula_modes},
    {"filtering", "bilinear_mip_float_chain", case_filter_bilinear_mip_float},
    {"filtering", "wrap_border_lod_legacy_filters", case_filter_wrap_border_lod_legacy},
    {"filtering", "binding_switch_and_reject", case_filter_binding_switch_reject},

    {"framebuffer", "clear_and_target_mode_switch_1x", case_frame_clear_and_mode_switch},
    {"framebuffer", "asymmetric_destination_blend", case_frame_asymmetric_blend},
    {"framebuffer", "occlusion_discard_and_multithread", case_frame_occlusion_discard_threads},
    {"framebuffer", "mixed_textures_and_continuous_targets", case_frame_mixed_textures_continuous_targets},

    {"resolve", "msaa_blackwhite_srgb_vs_byte_average", case_resolve_blackwhite_srgb_vs_average},
    {"resolve", "linear_resolve_and_uniform_roundtrip", case_resolve_linear_and_uniform_roundtrip},
    {"resolve", "resolve_target_mode_switch_sequence", case_resolve_mode_switch_sequence},
};

size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

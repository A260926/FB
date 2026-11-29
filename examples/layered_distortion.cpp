/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 * Layered thin-sheet distortion example.
 *
 * Draws an opaque background with the real software Renderer, then submits at
 * least three thin sheets that transmit to one another and reflect back, and
 * writes the resolved image as a binary P6 PPM.
 */

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "Base/ImageUtils.h"
#include "Render/Software/DistortionSoft.h"
#include "Render/Software/FramebufferSoft.h"
#include "Render/Software/RendererSoft.h"
#include "Render/Software/ShaderProgramSoft.h"
#include "Render/Software/TextureSoft.h"

using namespace SoftGL;

namespace {

constexpr int kW = 320;
constexpr int kH = 240;

struct ShaderDefines {};
struct ShaderUniforms {
  float unused = 0.f;
};

struct ShaderAttributes {
  glm::vec4 p;
  glm::vec3 local;
  glm::vec3 transmission;
  glm::vec3 reflection;
  glm::vec2 transmissionOffset;
  glm::vec2 reflectionOffset;
};

struct ShaderVaryings {
  glm::vec3 local;
  glm::vec3 transmission;
  glm::vec3 reflection;
  glm::vec2 transmissionOffset;
  glm::vec2 reflectionOffset;
};

class ExampleShader : public ShaderSoft {
 public:
  CREATE_SHADER_OVERRIDE
  std::vector<std::string> &getDefines() override {
    static std::vector<std::string> x;
    return x;
  }
  std::vector<UniformDesc> &getUniformsDesc() override {
    static std::vector<UniformDesc> x;
    return x;
  }
};

class VS : public ExampleShader {
 public:
  CREATE_SHADER_CLONE(VS)
  void shaderMain() override {
    gl->Position = a->p;
    gl->PointSize = 1.f;
    v->local = a->local;
    v->transmission = a->transmission;
    v->reflection = a->reflection;
    v->transmissionOffset = a->transmissionOffset;
    v->reflectionOffset = a->reflectionOffset;
  }
};

class FS : public ExampleShader {
 public:
  CREATE_SHADER_CLONE(FS)
  void shaderMain() override {
    gl->FragColor = glm::vec4(v->local, 1.f);
    gl->TransmissionWeight = v->transmission;
    gl->ReflectionWeight = v->reflection;
    gl->TransmissionOffset = v->transmissionOffset;
    gl->ReflectionOffset = v->reflectionOffset;
  }
};

struct Setups {
  RendererSoft renderer;
  std::shared_ptr<Texture> color;
  std::shared_ptr<Texture> depth;
  std::shared_ptr<FrameBuffer> fbo;
  std::shared_ptr<PipelineStates> states;
  std::shared_ptr<ShaderProgram> program;
};

bool init(Setups &s) {
  TextureDesc desc;
  desc.width = kW;
  desc.height = kH;
  desc.format = TextureFormat_RGBA8;
  desc.usage = TextureUsage_AttachmentColor;
  s.color = s.renderer.createTexture(desc);
  s.color->initImageData();

  desc.format = TextureFormat_FLOAT32;
  desc.usage = TextureUsage_AttachmentDepth;
  s.depth = s.renderer.createTexture(desc);
  s.depth->initImageData();

  s.fbo = s.renderer.createFrameBuffer(true);
  s.fbo->setColorAttachment(s.color, 0);
  s.fbo->setDepthAttachment(s.depth);

  std::shared_ptr<ShaderProgram> program = std::make_shared<ShaderProgramSoft>();
  std::static_pointer_cast<ShaderProgramSoft>(program)->SetShaders(std::make_shared<VS>(), std::make_shared<FS>());
  s.program = program;
  s.renderer.setShaderProgram(s.program);

  RenderStates rs;
  rs.depthTest = true;
  rs.depthMask = true;
  s.states = s.renderer.createPipelineStates(rs);
  s.renderer.setPipelineStates(s.states);

  ClearStates clear;
  clear.colorFlag = true;
  clear.depthFlag = true;
  clear.clearColor = {0.05f, 0.08f, 0.14f, 1.f};
  s.renderer.beginRenderPass(s.fbo, clear);
  s.renderer.setViewPort(0, 0, kW, kH);
  return true;
}

void submit(Setups &s, const std::vector<ShaderAttributes> &verts) {
  std::vector<int32_t> indices(verts.size());
  for (size_t i = 0; i < verts.size(); i++) {
    indices[i] = (int32_t) i;
  }
  VertexArray va;
  va.vertexesDesc = {{sizeof(ShaderAttributes), sizeof(ShaderAttributes), 0}};
  va.vertexesBuffer = const_cast<uint8_t *>(reinterpret_cast<const uint8_t *>(verts.data()));
  va.vertexesBufferLength = verts.size() * sizeof(ShaderAttributes);
  va.indexBuffer = indices.data();
  va.indexBufferLength = indices.size() * sizeof(int32_t);
  auto vao = s.renderer.createVertexArrayObject(va);
  s.renderer.setVertexArrayObject(vao);
  s.renderer.draw();
}

// A quad at a fixed depth, with per-vertex colors/weights/offsets.
void addQuad(std::vector<ShaderAttributes> &verts, float x0, float y0, float x1, float y1, float z,
             glm::vec3 local, glm::vec3 transmission, glm::vec3 reflection, glm::vec2 toff, glm::vec2 roff) {
  ShaderAttributes a{{x0, y0, z, 1.f}, local, transmission, reflection, toff, roff};
  ShaderAttributes b{{x1, y0, z, 1.f}, local, transmission, reflection, toff, roff};
  ShaderAttributes c{{x1, y1, z, 1.f}, local, transmission, reflection, toff, roff};
  ShaderAttributes d{{x0, y1, z, 1.f}, local, transmission, reflection, toff, roff};
  verts.insert(verts.end(), {a, b, c, a, c, d});
}

glm::vec3 backgroundLinear(int x, int y) {
  float u = (float) x / (float) (kW - 1);
  float v = (float) y / (float) (kH - 1);
  return glm::vec3(0.10f + 0.35f * u, 0.15f + 0.45f * v, 0.55f - 0.25f * u * v);
}

} // namespace

int main(int argc, char **argv) {
  if (argc != 2) {
    std::fprintf(stderr, "usage: %s <out.ppm>\n", argv[0]);
    return 1;
  }
  const char *path = argv[1];

  Setups s;

  // ---- 1. Opaque background through the real renderer -------------------
  std::vector<ShaderAttributes> bg;
  ShaderAttributes b0{{-1.f, -1.f, 0.9f, 1.f}, backgroundLinear(0, 0), {0, 0, 0}, {0, 0, 0}, {0, 0}, {0, 0}};
  ShaderAttributes b1{{1.f, -1.f, 0.9f, 1.f}, backgroundLinear(kW - 1, 0), {0, 0, 0}, {0, 0, 0}, {0, 0}, {0, 0}};
  ShaderAttributes b2{{1.f, 1.f, 0.9f, 1.f}, backgroundLinear(kW - 1, kH - 1), {0, 0, 0}, {0, 0, 0}, {0, 0}, {0, 0}};
  ShaderAttributes b3{{-1.f, 1.f, 0.9f, 1.f}, backgroundLinear(0, kH - 1), {0, 0, 0}, {0, 0, 0}, {0, 0}, {0, 0}};
  bg.insert(bg.end(), {b0, b1, b2, b0, b2, b3});
  if (!init(s)) {
    return 2;
  }
  submit(s, bg);

  // ---- 2. Layered thin sheets with feedback ------------------------------
  s.renderer.beginDistortionCapture();

  // Three interleaved sheets, each transmitting to a deeper sheet and
  // reflecting back to a nearer one, with offset taps that cross layers.
  std::vector<ShaderAttributes> sheets;

  // Sheet 0 (front): warm tint, transmits +3px, reflects -4px.
  addQuad(sheets, -0.85f, -0.6f, 0.2f, 0.7f, 0.35f, glm::vec3(0.95f, 0.55f, 0.35f),
          glm::vec3(0.45f, 0.35f, 0.2f), glm::vec3(0.30f, 0.20f, 0.25f), glm::vec2(3.f, 2.f), glm::vec2(-4.f, -3.f));

  // Sheet 1 (middle): green, transmits +2px, reflects -3px.
  addQuad(sheets, -0.15f, -0.75f, 0.75f, 0.55f, 0.55f, glm::vec3(0.35f, 0.9f, 0.55f),
          glm::vec3(0.30f, 0.35f, 0.20f), glm::vec3(0.20f, 0.35f, 0.25f), glm::vec2(2.f, -3.f), glm::vec2(-3.f, 3.f));

  // Sheet 2 (back): blue, transmits +1px, reflects -2px.
  addQuad(sheets, -0.6f, -0.1f, 0.55f, 0.82f, 0.72f, glm::vec3(0.3f, 0.45f, 0.95f),
          glm::vec3(0.25f, 0.2f, 0.4f), glm::vec3(0.15f, 0.2f, 0.35f), glm::vec2(1.f, 2.f), glm::vec2(-2.f, -1.f));

  submit(s, sheets);

  auto capture = s.renderer.endDistortionCapture();
  if (!capture) {
    std::fprintf(stderr, "distortion capture rejected\n");
    return 3;
  }

  DistortionImageSoft image = resolveDistortion(*capture);
  if (!image.valid()) {
    std::fprintf(stderr, "distortion resolve failed\n");
    return 4;
  }
  std::fprintf(stdout, "layers=%zu residual=%.3g errorBound=%.3g iterations=%d\n", image.recordCount, image.residual,
               image.errorBound, image.iterations);

  // ---- 3. Write P6 PPM ---------------------------------------------------
  std::FILE *fp = std::fopen(path, "wb");
  if (!fp) {
    std::fprintf(stderr, "cannot open %s\n", path);
    return 5;
  }
  std::fprintf(fp, "P6\n%d %d\n255\n", image.width, image.height);
  std::vector<unsigned char> rgb((size_t) image.width * image.height * 3);
  for (size_t i = 0; i < image.pixels.size(); i++) {
    glm::vec3 c = glm::clamp(image.pixels[i], 0.f, 1.f);
    rgb[i * 3 + 0] = (unsigned char) std::lround(c.r * 255.f);
    rgb[i * 3 + 1] = (unsigned char) std::lround(c.g * 255.f);
    rgb[i * 3 + 2] = (unsigned char) std::lround(c.b * 255.f);
  }
  std::fwrite(rgb.data(), 1, rgb.size(), fp);
  std::fclose(fp);
  std::fprintf(stdout, "wrote %s (%dx%d)\n", path, image.width, image.height);
  return 0;
}

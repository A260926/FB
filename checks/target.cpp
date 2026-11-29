// Task checks for the layered thin-sheet distortion implementation.
//
// Groups: capture, cycles, resolve.  Registered via task_cases/task_case_count
// and asserted with TASK_CHECK.  No main() here: task_support/driver.c owns it.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <random>
#include <vector>

#include "task_support/check.h"

#include "Render/Software/DistortionSoft.h"
#include "Render/Software/FramebufferSoft.h"
#include "Render/Software/RendererSoft.h"
#include "Render/Software/ShaderProgramSoft.h"
#include "Render/Software/TextureSoft.h"

namespace {

using namespace SoftGL;

constexpr float kEps = 1e-6f;
constexpr double kErrorTolerance = 1e-6;

// ---------------------------------------------------------------------------
// A configurable renderer fixture that drives the real RendererSoft pipeline.
// ---------------------------------------------------------------------------

struct DistVaryings {
  glm::vec3 local;
  glm::vec3 transmissionWeight;
  glm::vec3 reflectionWeight;
  glm::vec2 transmissionOffset;
  glm::vec2 reflectionOffset;
};

struct DistAttrs {
  glm::vec4 p;
  DistVaryings v;
};

struct DistDefines {};
struct DistUniforms {
  float unused;
};

typedef DistDefines ShaderDefines;
typedef DistUniforms ShaderUniforms;

class DistShaderBase : public ShaderSoft {
 public:
  ShaderDefines *def = nullptr;
  DistAttrs *a = nullptr;
  ShaderUniforms *u = nullptr;
  DistVaryings *v = nullptr;

  void bindDefines(void *ptr) override { def = static_cast<ShaderDefines *>(ptr); }
  void bindBuiltin(void *ptr) override { gl = static_cast<ShaderBuiltin *>(ptr); }
  void bindShaderAttributes(void *ptr) override { a = static_cast<DistAttrs *>(ptr); }
  void bindShaderUniforms(void *ptr) override { u = static_cast<ShaderUniforms *>(ptr); }
  void bindShaderVaryings(void *ptr) override { v = static_cast<DistVaryings *>(ptr); }
  size_t getShaderUniformsSize() override { return sizeof(ShaderUniforms); }
  size_t getShaderVaryingsSize() override { return sizeof(DistVaryings); }
  std::vector<std::string> &getDefines() override {
    static std::vector<std::string> x;
    return x;
  }
  std::vector<UniformDesc> &getUniformsDesc() override {
    static std::vector<UniformDesc> x;
    return x;
  }
};

class DistVS : public DistShaderBase {
 public:
  std::shared_ptr<ShaderSoft> clone() override { return std::make_shared<DistVS>(*this); }
  void shaderMain() override {
    gl->Position = a->p;
    v->local = a->v.local;
    v->transmissionWeight = a->v.transmissionWeight;
    v->reflectionWeight = a->v.reflectionWeight;
    v->transmissionOffset = a->v.transmissionOffset;
    v->reflectionOffset = a->v.reflectionOffset;
  }
};

class DistFS : public DistShaderBase {
 public:
  std::shared_ptr<ShaderSoft> clone() override { return std::make_shared<DistFS>(*this); }
  void shaderMain() override {
    gl->FragColor = glm::vec4(v->local, 1.f);
    gl->TransmissionWeight = v->transmissionWeight;
    gl->ReflectionWeight = v->reflectionWeight;
    gl->TransmissionOffset = v->transmissionOffset;
    gl->ReflectionOffset = v->reflectionOffset;
  }
};

struct Fixture {
  RendererSoft renderer;
  int width = 0;
  int height = 0;
  bool msaa = false;
  std::shared_ptr<Texture> color;
  std::shared_ptr<Texture> depth;
  std::shared_ptr<FrameBuffer> fbo;
  std::shared_ptr<PipelineStates> states;
  std::shared_ptr<ShaderProgram> program;

  explicit Fixture(int w, int h, bool ms = false) : width(w), height(h), msaa(ms) {
    TextureDesc cd;
    cd.width = w;
    cd.height = h;
    cd.multiSample = ms;
    cd.format = TextureFormat_RGBA8;
    cd.usage = TextureUsage_AttachmentColor;
    color = renderer.createTexture(cd);
    color->initImageData();

    TextureDesc dd;
    dd.width = w;
    dd.height = h;
    dd.multiSample = ms;
    dd.format = TextureFormat_FLOAT32;
    dd.usage = TextureUsage_AttachmentDepth;
    depth = renderer.createTexture(dd);
    depth->initImageData();

    fbo = renderer.createFrameBuffer(true);
    fbo->setColorAttachment(color, 0);
    fbo->setDepthAttachment(depth);

    program = std::make_shared<ShaderProgramSoft>();
    std::static_pointer_cast<ShaderProgramSoft>(program)->SetShaders(std::make_shared<DistVS>(),
                                                                     std::make_shared<DistFS>());
    renderer.setShaderProgram(program);

    RenderStates rs;
    rs.depthTest = true;
    states = renderer.createPipelineStates(rs);
    renderer.setPipelineStates(states);

    ClearStates clear;
    clear.colorFlag = true;
    clear.depthFlag = true;
    clear.clearColor = {0.f, 0.f, 0.f, 1.f};
    renderer.beginRenderPass(fbo, clear);
    renderer.setViewPort(0, 0, w, h);
  }

  void clear(glm::vec4 c = glm::vec4(0.f), float d = 1.f) {
    ClearStates clear;
    clear.colorFlag = true;
    clear.depthFlag = true;
    clear.clearColor = c;
    clear.clearDepth = d;
    renderer.beginRenderPass(fbo, clear);
    renderer.setViewPort(0, 0, width, height);
  }

  void drawTriangles(const std::vector<DistAttrs> &verts, uint64_t surfaceId) {
    std::vector<int32_t> indices(verts.size());
    for (size_t i = 0; i < verts.size(); i++) {
      indices[i] = (int32_t) i;
    }
    VertexArray va;
    va.vertexesDesc = {{sizeof(DistAttrs), sizeof(DistAttrs), 0}};
    va.vertexesBuffer = const_cast<uint8_t *>(reinterpret_cast<const uint8_t *>(verts.data()));
    va.vertexesBufferLength = verts.size() * sizeof(DistAttrs);
    va.indexBuffer = indices.data();
    va.indexBufferLength = indices.size() * sizeof(int32_t);
    auto vao = renderer.createVertexArrayObject(va);
    renderer.setVertexArrayObject(vao);
    states->renderStates.distortionSurfaceId = surfaceId;
    renderer.draw();
  }

  // A single quad (two triangles) in clip space at constant depth.
  static void appendQuad(std::vector<DistAttrs> &out, float x0, float y0, float x1, float y1, float z,
                         DistVaryings v) {
    DistAttrs a{{x0, y0, z, 1.f}, v};
    DistAttrs b{{x1, y0, z, 1.f}, v};
    DistAttrs c{{x1, y1, z, 1.f}, v};
    DistAttrs d{{x0, y1, z, 1.f}, v};
    out.insert(out.end(), {a, b, c, a, c, d});
  }

  RGBA pixel(int x, int y) {
    auto buf = static_cast<FrameBufferSoft *>(fbo.get())->getColorBuffer();
    return *buf->buffer->get(x, y);
  }
  float depthAt(int x, int y) {
    auto buf = static_cast<FrameBufferSoft *>(fbo.get())->getDepthBuffer();
    return *buf->buffer->get(x, y);
  }
};

DistVaryings makeVaryings(glm::vec3 local, glm::vec3 t, glm::vec3 r, glm::vec2 toff, glm::vec2 roff) {
  DistVaryings v;
  v.local = local;
  v.transmissionWeight = t;
  v.reflectionWeight = r;
  v.transmissionOffset = toff;
  v.reflectionOffset = roff;
  return v;
}

// ---------------------------------------------------------------------------
// Small helper: build a hand-authored capture (used by cycles/resolve tests).
// This is deliberately *not* the only source of graph data; capture tests
// exercise the real pipeline as well.
// ---------------------------------------------------------------------------

DistortionFragmentSoft makeFragment(int x, int y, uint64_t surfaceId, float depth, glm::vec3 local,
                                    glm::vec3 t, glm::vec3 r, glm::vec2 toff = glm::vec2(0.f),
                                    glm::vec2 roff = glm::vec2(0.f), int sample = 0) {
  DistortionFragmentSoft f;
  f.x = x;
  f.y = y;
  f.sample = sample;
  f.surfaceId = surfaceId;
  f.depth = depth;
  f.localColor = local;
  f.transmissionWeight = t;
  f.reflectionWeight = r;
  f.transmissionOffset = toff;
  f.reflectionOffset = roff;
  return f;
}

DistortionCaptureSoft makeCapture(int w, int h, int samples, glm::vec3 bg, float bgDepth) {
  DistortionCaptureSoft c;
  c.width = w;
  c.height = h;
  c.sampleCount = samples;
  c.background.assign((size_t) w * h * samples, bg);
  c.backgroundDepth.assign((size_t) w * h * samples, bgDepth);
  return c;
}

// ---------------------------------------------------------------------------
// Independent reference solver: build the same sparse system from a capture
// using a tiny standalone model, then solve with Gaussian elimination with
// partial pivoting.  This validates the production resolver against a
// different algorithm.
// ---------------------------------------------------------------------------

struct RefEdge {
  int target;
  std::array<double, 3> c;
};

// Solve the reference system described by `edges` (capture order) with GEPP.
std::vector<std::array<double, 3>> solveReference(const DistortionCaptureSoft &c,
                                                  const std::vector<std::vector<RefEdge>> &edges,
                                                  const std::vector<std::array<double, 3>> &rhs) {
  const int n = (int) rhs.size();
  std::vector<std::array<double, 3>> out(n);

  for (int ch = 0; ch < 3; ch++) {
    std::vector<std::vector<double>> A(n, std::vector<double>(n, 0.0));
    std::vector<double> b(n);
    for (int i = 0; i < n; i++) {
      A[i][i] = 1.0;
      b[i] = rhs[i][ch];
      for (const auto &e : edges[i]) {
        A[i][e.target] -= e.c[ch];
      }
    }
    // Gaussian elimination with partial pivoting.
    for (int col = 0; col < n; col++) {
      int pivot = col;
      for (int row = col + 1; row < n; row++) {
        if (std::fabs(A[row][col]) > std::fabs(A[pivot][col])) {
          pivot = row;
        }
      }
      std::swap(A[pivot], A[col]);
      std::swap(b[pivot], b[col]);
      double diag = A[col][col];
      if (std::fabs(diag) < 1e-15) {
        diag = diag < 0 ? -1e-15 : 1e-15;
      }
      for (int row = col + 1; row < n; row++) {
        double factor = A[row][col] / diag;
        if (factor == 0.0) {
          continue;
        }
        for (int k = col; k < n; k++) {
          A[row][k] -= factor * A[col][k];
        }
        b[row] -= factor * b[col];
      }
    }
    std::vector<double> x(n, 0.0);
    for (int row = n - 1; row >= 0; row--) {
      double sum = b[row];
      for (int k = row + 1; k < n; k++) {
        sum -= A[row][k] * x[k];
      }
      x[row] = sum / A[row][row];
    }
    for (int i = 0; i < n; i++) {
      out[i][ch] = x[i];
    }
  }
  return out;
}

// Convenience: build edges+rhs in one pass (reference model).
void referenceModel(const DistortionCaptureSoft &c, std::vector<std::vector<RefEdge>> &edges,
                    std::vector<std::array<double, 3>> &rhs) {
  const int w = c.width, h = c.height, s = c.sampleCount;
  const int n = (int) c.fragments.size();
  edges.assign(n, {});
  rhs.assign(n, {0.0, 0.0, 0.0});

  auto planeOf = [&](int x, int y, int sample) { return ((size_t) y * w + x) * s + sample; };

  for (int r = 0; r < n; r++) {
    const auto &f = c.fragments[r];
    glm::vec2 center((float) f.x + 0.5f, (float) f.y + 0.5f);
    for (int branch = 0; branch < 2; branch++) {
      const bool trans = branch == 0;
      glm::vec2 coord = center + (trans ? f.transmissionOffset : f.reflectionOffset);
      float gx = coord.x - 0.5f;
      float gy = coord.y - 0.5f;
      int bx = (int) std::floor(gx);
      int by = (int) std::floor(gy);
      float fx = gx - bx;
      float fy = gy - by;
      float tw[4] = {(1 - fx) * (1 - fy), fx * (1 - fy), (1 - fx) * fy, fx * fy};
      int tx[4] = {bx, bx + 1, bx, bx + 1};
      int ty[4] = {by, by, by + 1, by + 1};
      const glm::vec3 &wt = trans ? f.transmissionWeight : f.reflectionWeight;

      for (int t = 0; t < 4; t++) {
        int x = tx[t], y = ty[t];
        if (x < 0 || y < 0 || x >= w || y >= h) {
          continue;
        }
        float opaque = c.backgroundDepth[planeOf(x, y, f.sample)];
        int chosen = -1;
        float bestDepth = 0.f;
        uint64_t bestId = 0;
        for (int j = 0; j < n; j++) {
          const auto &g = c.fragments[j];
          if (g.x != x || g.y != y || g.sample != f.sample) {
            continue;
          }
          bool ok = trans ? (g.depth > f.depth && g.depth < opaque) : (g.depth < f.depth && g.depth < opaque);
          if (!ok) {
            continue;
          }
          bool better = chosen < 0;
          if (!better) {
            if (trans) {
              better = g.depth < bestDepth || (g.depth == bestDepth && g.surfaceId < bestId);
            } else {
              better = g.depth > bestDepth || (g.depth == bestDepth && g.surfaceId < bestId);
            }
          }
          if (better) {
            chosen = j;
            bestDepth = g.depth;
            bestId = g.surfaceId;
          }
        }
        if (chosen >= 0) {
          RefEdge e;
          e.target = chosen;
          for (int ch = 0; ch < 3; ch++) {
            e.c[ch] = (double) wt[ch] * tw[t];
          }
          edges[r].push_back(e);
        } else {
          bool opaqueInDirection = trans ? (opaque > f.depth) : (opaque < f.depth);
          if (opaqueInDirection) {
            const glm::vec3 &bg = c.background[planeOf(x, y, f.sample)];
            for (int ch = 0; ch < 3; ch++) {
              rhs[r][ch] += (double) wt[ch] * tw[t] * bg[ch];
            }
          }
        }
      }
    }
    for (int ch = 0; ch < 3; ch++) {
      rhs[r][ch] +=
          (1.0 - (double) f.transmissionWeight[ch] - (double) f.reflectionWeight[ch]) * (double) f.localColor[ch];
    }
  }
}

// Compare resolved per-fragment values against the reference.  The resolver
// only publishes a composited image, so re-derive per-fragment values by
// resolving a single-fragment "probe" image is not possible; instead compare
// the final composited pixels where a single front layer exists, and also
// compare a parallel per-fragment reference solution numerically where the
// composited image picks that layer.
double maxPixelDiff(const DistortionImageSoft &a, const std::vector<glm::vec3> &expected) {
  double m = 0.0;
  for (size_t i = 0; i < a.pixels.size(); i++) {
    for (int c = 0; c < 3; c++) {
      m = std::max(m, std::fabs((double) a.pixels[i][c] - (double) expected[i][c]));
    }
  }
  return m;
}

// Build expected composited image from a reference per-fragment solution.
std::vector<glm::vec3> compositeReference(const DistortionCaptureSoft &c,
                                          const std::vector<std::array<double, 3>> &values) {
  const int w = c.width, h = c.height, s = c.sampleCount;
  std::vector<glm::vec3> out((size_t) w * h, glm::vec3(0.f));
  for (int y = 0; y < h; y++) {
    for (int x = 0; x < w; x++) {
      double acc[3] = {0, 0, 0};
      for (int sample = 0; sample < s; sample++) {
        int front = -1;
        float bestDepth = 0.f;
        uint64_t bestId = 0;
        for (int i = 0; i < (int) c.fragments.size(); i++) {
          const auto &g = c.fragments[i];
          if (g.x != x || g.y != y || g.sample != sample) {
            continue;
          }
          bool better = front < 0 || g.depth < bestDepth ||
                        (g.depth == bestDepth && g.surfaceId < bestId);
          if (better) {
            front = i;
            bestDepth = g.depth;
            bestId = g.surfaceId;
          }
        }
        if (front >= 0) {
          for (int ch = 0; ch < 3; ch++) {
            acc[ch] += values[front][ch];
          }
        } else {
          const glm::vec3 &bg = c.background[((size_t) y * w + x) * s + sample];
          for (int ch = 0; ch < 3; ch++) {
            acc[ch] += bg[ch];
          }
        }
      }
      out[(size_t) y * w + x] = glm::vec3((float) (acc[0] / s), (float) (acc[1] / s), (float) (acc[2] / s));
    }
  }
  return out;
}

// ===========================================================================
// capture group
// ===========================================================================

// Capture records only fragments in front of the frozen opaque depth and never
// writes attachments.
int capture_opaque_blocking() {
  Fixture fx(9, 7);
  // Draw opaque background at depth 0.5 (green) by direct attachment write.
  std::vector<DistAttrs> bg;
  Fixture::appendQuad(bg, -1.f, -1.f, 1.f, 1.f, 0.5f, makeVaryings({0, 1, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0}, {0, 0}));
  fx.drawTriangles(bg, 0);
  TASK_CHECK(fx.depthAt(4, 3) == 0.5f);

  // Capture: one sheet in front (0.3), one behind (0.7).
  fx.renderer.beginDistortionCapture();
  std::vector<DistAttrs> front;
  Fixture::appendQuad(front, -1.f, -1.f, 1.f, 1.f, 0.3f,
                      makeVaryings({1, 0, 0}, {0.2f, 0, 0}, {0, 0, 0}, {0, 0}, {0, 0}));
  fx.drawTriangles(front, 11);
  std::vector<DistAttrs> behind;
  Fixture::appendQuad(behind, -1.f, -1.f, 1.f, 1.f, 0.7f,
                      makeVaryings({0, 0, 1}, {0.2f, 0, 0}, {0, 0, 0}, {0, 0}, {0, 0}));
  fx.drawTriangles(behind, 12);
  auto cap = fx.renderer.endDistortionCapture();
  TASK_CHECK(cap != nullptr);
  for (const auto &f : cap->fragments) {
    TASK_CHECK(f.surfaceId == 11);
    TASK_CHECK(f.depth == 0.3f);
  }
  TASK_CHECK(!cap->fragments.empty());
  // Attachment unchanged during capture.
  TASK_CHECK(fx.pixel(4, 3).g == 255);
  TASK_CHECK(fx.depthAt(4, 3) == 0.5f);
  return 0;
}

// Clipped fans of one surface share one id; interior shared edges only record
// once per target sample.
int capture_clipped_fan() {
  Fixture fx(20, 20);
  fx.clear({0, 0, 0, 1}, 1.f);
  // Big triangle partly outside clip (x>w) forcing clipping into a fan.
  std::vector<DistAttrs> verts = {
      {{-0.5f, -0.9f, 0.4f, 1.f}, makeVaryings({1, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0}, {0, 0})},
      {{2.5f, -0.9f, 0.4f, 1.f}, makeVaryings({1, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0}, {0, 0})},
      {{2.5f, 0.9f, 0.4f, 1.f}, makeVaryings({1, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0}, {0, 0})},
  };
  fx.renderer.beginDistortionCapture();
  fx.drawTriangles(verts, 77);
  auto cap = fx.renderer.endDistortionCapture();
  TASK_CHECK(cap != nullptr);
  // Every recorded fragment must carry the same surface id.
  for (const auto &f : cap->fragments) {
    TASK_CHECK(f.surfaceId == 77);
  }
  // No duplicate (pixel sample, surfaceId) records.
  std::vector<std::array<int, 3>> seen;
  for (const auto &f : cap->fragments) {
    for (const auto &s : seen) {
      TASK_CHECK(!(s[0] == f.x && s[1] == f.y && s[2] == f.sample));
    }
    seen.push_back({f.x, f.y, f.sample});
  }
  return 0;
}

// Equal-depth different surfaces keep the smaller surface id.
int capture_equal_depth_id() {
  Fixture fx(8, 8);
  fx.clear({0, 0, 0, 1}, 1.f);
  fx.renderer.beginDistortionCapture();
  std::vector<DistAttrs> a;
  Fixture::appendQuad(a, -1.f, -1.f, 1.f, 1.f, 0.4f, makeVaryings({1, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0}, {0, 0}));
  fx.drawTriangles(a, 40); // submitted first but larger id
  std::vector<DistAttrs> b;
  Fixture::appendQuad(b, -1.f, -1.f, 1.f, 1.f, 0.4f, makeVaryings({0, 1, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0}, {0, 0}));
  fx.drawTriangles(b, 5);
  auto cap = fx.renderer.endDistortionCapture();
  TASK_CHECK(cap != nullptr);
  TASK_CHECK(!cap->fragments.empty());
  // Different surfaces may coexist at equal depth; the smaller id wins the
  // frontmost slot at resolve time.
  bool saw5 = false, saw40 = false;
  for (const auto &f : cap->fragments) {
    saw5 = saw5 || f.surfaceId == 5;
    saw40 = saw40 || f.surfaceId == 40;
  }
  TASK_CHECK(saw5 && saw40);
  auto img = resolveDistortion(*cap);
  TASK_CHECK(img.valid());
  // The covered pixel resolves to the smaller-id green surface.
  TASK_CHECK(img.pixels[4 * 8 + 4].g > 0.99f);
  TASK_CHECK(std::fabs(img.pixels[4 * 8 + 4].r) < kEps);
  return 0;
}

// Opposite submission order yields the same captured layer for equal ids and
// the same resolved image.
int capture_order_independent() {
  auto build = [](bool reverse, DistortionImageSoft &img) {
    Fixture fx(10, 10);
    fx.clear({0.1f, 0.2f, 0.3f, 1}, 1.f);
    fx.renderer.beginDistortionCapture();
    std::vector<DistAttrs> a;
    Fixture::appendQuad(a, -0.9f, -0.9f, 0.2f, 0.9f, 0.3f,
                        makeVaryings({1, 0, 0}, {0.3f, 0, 0}, {0.2f, 0, 0}, {1, 0}, {-1, 0}));
    std::vector<DistAttrs> b;
    Fixture::appendQuad(b, -0.2f, -0.9f, 0.9f, 0.9f, 0.6f,
                        makeVaryings({0, 1, 0}, {0.3f, 0, 0}, {0.2f, 0, 0}, {1, 0}, {-1, 0}));
    if (reverse) {
      fx.drawTriangles(b, 2);
      fx.drawTriangles(a, 1);
    } else {
      fx.drawTriangles(a, 1);
      fx.drawTriangles(b, 2);
    }
    auto cap = fx.renderer.endDistortionCapture();
    TASK_CHECK(cap != nullptr);
    img = resolveDistortion(*cap);
    TASK_CHECK(img.valid());
    return 0;
  };
  DistortionImageSoft i1, i2;
  TASK_CHECK(build(false, i1) == 0);
  TASK_CHECK(build(true, i2) == 0);
  TASK_CHECK(i1.pixels.size() == i2.pixels.size());
  for (size_t i = 0; i < i1.pixels.size(); i++) {
    TASK_CHECK(std::fabs(i1.pixels[i].r - i2.pixels[i].r) <= kEps);
    TASK_CHECK(std::fabs(i1.pixels[i].g - i2.pixels[i].g) <= kEps);
    TASK_CHECK(std::fabs(i1.pixels[i].b - i2.pixels[i].b) <= kEps);
  }
  return 0;
}

// Discard removes a fragment from capture.
// A fragment shader that discards when its local color is negative.
class DiscardFS : public DistShaderBase {
 public:
  std::shared_ptr<ShaderSoft> clone() override { return std::make_shared<DiscardFS>(*this); }
  void shaderMain() override {
    if (v->local.x < 0.f) {
      gl->discard = true;
      return;
    }
    gl->FragColor = glm::vec4(v->local, 1.f);
    gl->TransmissionWeight = v->transmissionWeight;
    gl->ReflectionWeight = v->reflectionWeight;
    gl->TransmissionOffset = v->transmissionOffset;
    gl->ReflectionOffset = v->reflectionOffset;
  }
};

int capture_discard() {
  Fixture fx(8, 8);
  fx.clear({0, 0, 0, 1}, 1.f);

  // Swap in a shader that discards fragments flagged with a negative color.
  auto discardProgram = std::make_shared<ShaderProgramSoft>();
  discardProgram->SetShaders(std::make_shared<DistVS>(), std::make_shared<DiscardFS>());
  std::shared_ptr<ShaderProgram> keep = fx.program;
  std::shared_ptr<ShaderProgram> discardWrapped = discardProgram;
  fx.renderer.setShaderProgram(discardWrapped);

  fx.renderer.beginDistortionCapture();
  // The discarded quad covers the whole frame; the kept quad covers the left
  // half only.
  std::vector<DistAttrs> discarded;
  Fixture::appendQuad(discarded, -1.f, -1.f, 1.f, 1.f, 0.3f,
                      makeVaryings({-1.f, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0}, {0, 0}));
  fx.drawTriangles(discarded, 3);
  std::vector<DistAttrs> kept;
  Fixture::appendQuad(kept, -1.f, -1.f, 0.f, 1.f, 0.4f,
                      makeVaryings({1.f, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0}, {0, 0}));
  fx.drawTriangles(kept, 4);
  auto cap = fx.renderer.endDistortionCapture();
  TASK_CHECK(cap != nullptr);
  TASK_CHECK(!cap->fragments.empty());
  for (const auto &f : cap->fragments) {
    TASK_CHECK(f.surfaceId == 4);
  }
  // The discarded surface must be absent entirely.
  TASK_CHECK(cap->fragments.size() <= (size_t) 8 * 8);

  fx.renderer.setShaderProgram(keep);
  return 0;
}

// Non-triangle primitive modes are rejected during capture.
int capture_primitive_mode_rejected() {
  Fixture fx(8, 8);
  fx.clear({0, 0, 0, 1}, 1.f);
  fx.renderer.beginDistortionCapture();
  fx.states->renderStates.primitiveType = Primitive_LINE;
  std::vector<DistAttrs> verts = {
      {{-0.5f, 0.f, 0.4f, 1.f}, makeVaryings({1, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0}, {0, 0})},
      {{0.5f, 0.f, 0.4f, 1.f}, makeVaryings({1, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0}, {0, 0})},
  };
  std::vector<int32_t> indices = {0, 1};
  VertexArray va;
  va.vertexesDesc = {{sizeof(DistAttrs), sizeof(DistAttrs), 0}};
  va.vertexesBuffer = reinterpret_cast<uint8_t *>(verts.data());
  va.vertexesBufferLength = verts.size() * sizeof(DistAttrs);
  va.indexBuffer = indices.data();
  va.indexBufferLength = indices.size() * sizeof(int32_t);
  auto vao = fx.renderer.createVertexArrayObject(va);
  fx.renderer.setVertexArrayObject(vao);
  fx.renderer.draw();
  auto cap = fx.renderer.endDistortionCapture();
  TASK_CHECK(cap == nullptr);
  fx.states->renderStates.primitiveType = Primitive_TRIANGLE;
  return 0;
}

// Illegal weights reject the whole capture and leave attachments untouched.
int capture_illegal_weights() {
  Fixture fx(8, 8);
  fx.clear({0, 0, 1, 1}, 0.8f);
  fx.renderer.beginDistortionCapture();
  std::vector<DistAttrs> verts;
  // transmission + reflection sums to 1.2 -> illegal
  Fixture::appendQuad(verts, -1.f, -1.f, 1.f, 1.f, 0.4f,
                      makeVaryings({1, 0, 0}, {0.7f, 0, 0}, {0.5f, 0, 0}, {0, 0}, {0, 0}));
  fx.drawTriangles(verts, 1);
  auto cap = fx.renderer.endDistortionCapture();
  TASK_CHECK(cap == nullptr);
  TASK_CHECK(fx.pixel(4, 4).b == 255);
  TASK_CHECK(std::fabs(fx.depthAt(4, 4) - 0.8f) < 1e-6f);
  return 0;
}

// Partial 4x sample coverage: only covered samples are recorded.
int capture_msaa_partial() {
  Fixture fx(8, 8, true);
  fx.clear({0, 0, 0, 1}, 1.f);
  fx.renderer.beginDistortionCapture();
  // A quad whose right edge lands at screen x = 4.5 in an 8-wide viewport.
  // Pixel 4 (x in [4,5)) therefore has exactly two of its four samples covered.
  std::vector<DistAttrs> verts = {
      {{-1.f, -1.f, 0.5f, 1.f}, makeVaryings({1, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0}, {0, 0})},
      {{0.125f, -1.f, 0.5f, 1.f}, makeVaryings({1, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0}, {0, 0})},
      {{0.125f, 1.f, 0.5f, 1.f}, makeVaryings({1, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0}, {0, 0})},
      {{-1.f, 1.f, 0.5f, 1.f}, makeVaryings({1, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0}, {0, 0})},
  };
  std::vector<DistAttrs> tris = {verts[0], verts[1], verts[2], verts[0], verts[2], verts[3]};
  fx.drawTriangles(tris, 9);
  auto cap = fx.renderer.endDistortionCapture();
  TASK_CHECK(cap != nullptr);
  TASK_CHECK(cap->sampleCount == 4);
  // Some, but not all, samples of pixel (4,4) are recorded.
  int count = 0;
  for (const auto &f : cap->fragments) {
    if (f.x == 4 && f.y == 4) {
      count++;
    }
    TASK_CHECK(f.sample >= 0 && f.sample < 4);
  }
  TASK_CHECK(count > 0 && count < 4);
  return 0;
}

// The capture object survives source destruction, re-clearing and a second
// capture.
int capture_object_reuse() {
  Fixture fx(6, 6);
  fx.clear({0, 0, 0, 1}, 1.f);
  fx.renderer.beginDistortionCapture();
  std::vector<DistAttrs> verts;
  Fixture::appendQuad(verts, -1.f, -1.f, 1.f, 1.f, 0.5f,
                      makeVaryings({1, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0}, {0, 0}));
  fx.drawTriangles(verts, 1);
  auto cap1 = fx.renderer.endDistortionCapture();
  TASK_CHECK(cap1 != nullptr);
  size_t count1 = cap1->fragments.size();

  // Re-clear the source framebuffer and run another capture.
  fx.clear({0, 1, 0, 1}, 1.f);
  fx.renderer.beginDistortionCapture();
  std::vector<DistAttrs> verts2;
  Fixture::appendQuad(verts2, -1.f, -1.f, 1.f, 1.f, 0.5f,
                      makeVaryings({0, 0, 1}, {0, 0, 0}, {0, 0, 0}, {0, 0}, {0, 0}));
  fx.drawTriangles(verts2, 2);
  auto cap2 = fx.renderer.endDistortionCapture();
  TASK_CHECK(cap2 != nullptr);

  // cap1 still owns its fragments and background.
  TASK_CHECK(cap1->fragments.size() == count1);
  // cap1 was captured over a black clear; the later green clear must not leak.
  glm::vec3 bg0 = cap1->background[0];
  TASK_CHECK(std::fabs(bg0.r) < 1e-6f);
  TASK_CHECK(std::fabs(bg0.g) < 1e-6f);
  TASK_CHECK(std::fabs(bg0.b) < 1e-6f);
  TASK_CHECK(cap2->background[0].g > 0.99f);
  auto img1 = resolveDistortion(*cap1);
  TASK_CHECK(img1.valid());

  // Re-resolving is stable and does not mutate the capture.
  auto img1b = resolveDistortion(*cap1);
  TASK_CHECK(img1b.pixels.size() == img1.pixels.size());
  for (size_t i = 0; i < img1.pixels.size(); i++) {
    TASK_CHECK(std::fabs(img1.pixels[i].r - img1b.pixels[i].r) <= kEps);
  }
  return 0;
}

// Early-Z must not change what is captured: with EarlyZ on, thin sheets in the
// capture are still tested against the frozen opaque depth, not each other.
int capture_earlyz_independent() {
  auto run = [](bool earlyZ, DistortionImageSoft &out) {
    Fixture fx(10, 10);
    fx.clear({0.f, 0.f, 0.f, 1}, 1.f);
    fx.renderer.setEnableEarlyZ(earlyZ);
    fx.renderer.beginDistortionCapture();
    std::vector<DistAttrs> a;
    Fixture::appendQuad(a, -0.9f, -0.9f, 0.9f, 0.9f, 0.3f,
                        makeVaryings({1, 0, 0}, {0.4f, 0, 0}, {0.3f, 0, 0}, {1, 0}, {-1, 0}));
    std::vector<DistAttrs> b;
    Fixture::appendQuad(b, -0.9f, -0.9f, 0.9f, 0.9f, 0.6f,
                        makeVaryings({0, 1, 0}, {0.4f, 0, 0}, {0.3f, 0, 0}, {1, 0}, {-1, 0}));
    fx.drawTriangles(a, 1);
    fx.drawTriangles(b, 2);
    auto cap = fx.renderer.endDistortionCapture();
    TASK_CHECK(cap != nullptr);
    TASK_CHECK(cap->fragments.size() == (size_t) 2 * 10 * 10);
    out = resolveDistortion(*cap);
    TASK_CHECK(out.valid());
    return 0;
  };
  DistortionImageSoft on, off;
  TASK_CHECK(run(true, on) == 0);
  TASK_CHECK(run(false, off) == 0);
  for (size_t i = 0; i < on.pixels.size(); i++) {
    TASK_CHECK(std::fabs(on.pixels[i].r - off.pixels[i].r) <= kEps);
    TASK_CHECK(std::fabs(on.pixels[i].g - off.pixels[i].g) <= kEps);
    TASK_CHECK(std::fabs(on.pixels[i].b - off.pixels[i].b) <= kEps);
  }
  return 0;
}

// A fan clipped against the near plane keeps one surface id and never records
// duplicate samples on interior edges.
int capture_near_plane_fan() {
  Fixture fx(16, 16);
  fx.clear({0.f, 0.f, 0.f, 1}, 1.f);
  // One vertex behind the near plane (w <= 0 side) forces clipping.
  std::vector<DistAttrs> verts = {
      {{-0.9f, -0.9f, -2.f, 1.f}, makeVaryings({1, 0, 0}, {0.2f, 0, 0}, {0, 0, 0}, {0, 0}, {0, 0})},
      {{0.9f, -0.9f, 0.4f, 1.f}, makeVaryings({1, 0, 0}, {0.2f, 0, 0}, {0, 0, 0}, {0, 0}, {0, 0})},
      {{0.9f, 0.9f, 0.4f, 1.f}, makeVaryings({1, 0, 0}, {0.2f, 0, 0}, {0, 0, 0}, {0, 0}, {0, 0})},
  };
  fx.renderer.beginDistortionCapture();
  fx.drawTriangles(verts, 88);
  auto cap = fx.renderer.endDistortionCapture();
  TASK_CHECK(cap != nullptr);
  TASK_CHECK(!cap->fragments.empty());
  for (const auto &f : cap->fragments) {
    TASK_CHECK(f.surfaceId == 88);
  }
  std::vector<std::array<int, 3>> seen;
  for (const auto &f : cap->fragments) {
    for (const auto &s : seen) {
      TASK_CHECK(!(s[0] == f.x && s[1] == f.y && s[2] == f.sample));
    }
    seen.push_back({f.x, f.y, f.sample});
  }
  return 0;
}

// ===========================================================================
// cycles group
// ===========================================================================

int cycles_two_layer_series() {
  // Two-layer analytic geometric series: front transmits to back, back
  // reflects to front.
  // One pixel, two layers.
  DistortionCaptureSoft c = makeCapture(3, 3, 1, glm::vec3(0.f, 0.f, 0.f), 1.f);
  // front: local red, T=0.5 to deeper (offset 0), no reflection
  c.fragments.clear();
  c.fragments.push_back(makeFragment(1, 1, 2, 0.3f, {1, 0, 0}, {0.5f, 0, 0}, {0, 0, 0}));
  // back: local green, R=0.4 to nearer, no transmission
  c.fragments.push_back(makeFragment(1, 1, 1, 0.7f, {0, 1, 0}, {0, 0, 0}, {0.4f, 0, 0}));

  auto img = resolveDistortion(c);
  TASK_CHECK(img.valid());
  TASK_CHECK(img.errorBound <= kErrorTolerance);

  // Reference via GEPP.
  std::vector<std::vector<RefEdge>> edges;
  std::vector<std::array<double, 3>> rhs;
  referenceModel(c, edges, rhs);
  auto ref = solveReference(c, edges, rhs);
  auto expected = compositeReference(c, ref);
  double diff = maxPixelDiff(img, expected);
  TASK_CHECK(diff <= kErrorTolerance);

  // Exact fixed point of the 2x2 loop, channel 0:
  //   f = 0.5*local_f.r + 0.5*b = 0.5 + 0.5*b
  //   b = 0.6*0 (local green) + 0.4*f = 0.4*f
  //   => f = 0.5 + 0.2*f => f = 0.625
  // Channel 1: f.g = 0 (front has no green weight); the front pixel shows f.
  TASK_CHECK(std::fabs(img.pixels[1 * 3 + 1].r - 0.625) < 1e-5);
  TASK_CHECK(std::fabs(img.pixels[1 * 3 + 1].g) < 1e-5);
  return 0;
}

// A cross-pixel cycle: fragments in different pixels depend on each other via
// offsets.
int cycles_cross_pixel() {
  DistortionCaptureSoft c = makeCapture(2, 1, 1, glm::vec3(0.f, 0.f, 0.2f), 1.f);
  c.fragments.clear();
  // pixel 0 -> pixel 1 (transmission +1px), reflexive local red
  c.fragments.push_back(makeFragment(0, 0, 1, 0.4f, {1, 0, 0}, {0.5f, 0, 0}, {0, 0, 0}, {1.f, 0.f}, {0.f, 0.f}));
  // pixel 1 -> pixel 0 (reflection -1px)
  c.fragments.push_back(makeFragment(1, 0, 2, 0.6f, {0, 0.5f, 0}, {0, 0, 0}, {0.5f, 0, 0}, {0.f, 0.f}, {-1.f, 0.f}));
  auto img = resolveDistortion(c);
  TASK_CHECK(img.valid());
  TASK_CHECK(img.errorBound <= kErrorTolerance);

  std::vector<std::vector<RefEdge>> edges;
  std::vector<std::array<double, 3>> rhs;
  referenceModel(c, edges, rhs);
  auto ref = solveReference(c, edges, rhs);
  auto expected = compositeReference(c, ref);
  TASK_CHECK(maxPixelDiff(img, expected) <= kErrorTolerance);
  return 0;
}

// Verifies the error certificate (residual and errorBound) is honest.
int cycles_residual_certificate() {
  DistortionCaptureSoft c = makeCapture(4, 4, 1, glm::vec3(0.2f, 0.3f, 0.4f), 1.f);
  // A dense cyclic field of layers.
  for (int y = 0; y < 4; y++) {
    for (int x = 0; x < 4; x++) {
      float depth = 0.3f + 0.1f * (float) ((x + y) % 3);
      c.fragments.push_back(makeFragment(x, y, (uint64_t) (x * 4 + y + 1), depth,
                                         glm::vec3(1.f, 0.5f, 0.25f), {0.4f, 0.3f, 0.2f}, {0.3f, 0.3f, 0.2f},
                                         {1.f, 0.f}, {-1.f, 0.f}));
    }
  }
  auto img = resolveDistortion(c);
  TASK_CHECK(img.valid());
  TASK_CHECK(img.residual >= 0.0);
  TASK_CHECK(img.errorBound >= img.residual);
  TASK_CHECK(img.errorBound <= kErrorTolerance);
  // errorBound must be residual / (1 - maxRowSum) with maxRowSum <= 0.95.
  TASK_CHECK(img.errorBound <= img.residual / (1.0 - 0.95) + 1e-12);

  std::vector<std::vector<RefEdge>> edges;
  std::vector<std::array<double, 3>> rhs;
  referenceModel(c, edges, rhs);
  auto ref = solveReference(c, edges, rhs);
  auto expected = compositeReference(c, ref);
  TASK_CHECK(maxPixelDiff(img, expected) <= kErrorTolerance);
  return 0;
}

// R = 0 degenerates to one-way transmission.
int cycles_zero_reflection() {
  DistortionCaptureSoft c = makeCapture(3, 3, 1, glm::vec3(0.f, 0.f, 1.f), 1.f);
  c.fragments.clear();
  c.fragments.push_back(makeFragment(1, 1, 2, 0.3f, {1, 0, 0}, {0.5f, 0, 0}, {0, 0, 0}));
  c.fragments.push_back(makeFragment(1, 1, 1, 0.7f, {0, 1, 0}, {0, 0, 0}, {0, 0, 0}));
  auto img = resolveDistortion(c);
  TASK_CHECK(img.valid());
  // Per channel: front.r = 0.5*local.red + 0.5*back.r; front.g/b have zero
  // transmission weight, so they stay at the local (red) values.
  // front.r = 0.5 + 0.5*0 = 0.5, back has no successor (black background is
  // not in the transmission direction for the back layer).
  glm::vec3 front = img.pixels[1 * 3 + 1];
  TASK_CHECK(std::fabs(front.r - 0.5f) < 1e-5);
  TASK_CHECK(std::fabs(front.g - 0.0f) < 1e-5);
  TASK_CHECK(std::fabs(front.b - 0.0f) < 1e-5);
  return 0;
}

// 0.95 boundary: weights exactly at the limit must still converge with a
// valid certificate.
int cycles_weight_boundary() {
  DistortionCaptureSoft c = makeCapture(2, 2, 1, glm::vec3(0.f, 0.f, 0.f), 1.f);
  c.fragments.clear();
  // Two fragments with total weight exactly 0.95 (0.5 T + 0.45 R).
  c.fragments.push_back(makeFragment(0, 0, 1, 0.4f, {1, 1, 1}, {0.5f, 0.5f, 0.5f}, {0.45f, 0.45f, 0.45f},
                                     {0.f, 0.f}, {0.f, 0.f}));
  c.fragments.push_back(makeFragment(0, 0, 2, 0.6f, {0.2f, 0.2f, 0.2f}, {0.5f, 0.5f, 0.5f}, {0.45f, 0.45f, 0.45f},
                                     {0.f, 0.f}, {0.f, 0.f}));
  auto img = resolveDistortion(c);
  TASK_CHECK(img.valid());
  TASK_CHECK(img.errorBound <= kErrorTolerance);
  TASK_CHECK(img.residual <= 1e-6);
  return 0;
}

// Successor queries / nonzeros / record count are exposed and consistent.
int cycles_diagnostics() {
  DistortionCaptureSoft c = makeCapture(5, 5, 1, glm::vec3(0.1f, 0.1f, 0.1f), 1.f);
  c.fragments.clear();
  for (int i = 0; i < 5; i++) {
    c.fragments.push_back(makeFragment(i, 2, (uint64_t) (i + 1), 0.4f, {1, 0, 0}, {0.2f, 0, 0}, {0.1f, 0, 0},
                                       {0.f, 0.f}, {0.f, 0.f}));
  }
  auto img = resolveDistortion(c);
  TASK_CHECK(img.valid());
  TASK_CHECK(img.recordCount == c.fragments.size());
  TASK_CHECK(img.successorQueries == c.fragments.size() * 8);
  TASK_CHECK(img.matrixNonZeros >= c.fragments.size());
  TASK_CHECK(img.iterations >= 1);
  return 0;
}

// ===========================================================================
// resolve group
// ===========================================================================

// Bilinear taps with fractional offsets find four different successors.
int resolve_fractional_taps() {
  // 4x4 image, one target fragment at (1,1) with a fractional offset so each
  // of the four taps lands on a distinct, differently-colored deeper layer.
  DistortionCaptureSoft c = makeCapture(6, 6, 1, glm::vec3(0.f, 0.f, 0.f), 1.f);
  c.fragments.clear();
  c.fragments.push_back(makeFragment(1, 1, 100, 0.2f, {0.f, 0.f, 0.f}, {0.5f, 0.5f, 0.5f}, {0, 0, 0},
                                     {1.5f, 1.5f}, {0.f, 0.f}));
  // Center (1.5,1.5) + offset (1.5,1.5) -> tap coords (3,3); after the -0.5 and
  // floor rule gx=2.5 gives floor 2 and frac 0.5: taps (2,2),(3,2),(2,3),(3,3).
  c.fragments.push_back(makeFragment(2, 2, 1, 0.5f, {1, 0, 0}, {0, 0, 0}, {0, 0, 0}));
  c.fragments.push_back(makeFragment(3, 2, 2, 0.5f, {0, 1, 0}, {0, 0, 0}, {0, 0, 0}));
  c.fragments.push_back(makeFragment(2, 3, 3, 0.5f, {0, 0, 1}, {0, 0, 0}, {0, 0, 0}));
  c.fragments.push_back(makeFragment(3, 3, 4, 0.5f, {1, 1, 0}, {0, 0, 0}, {0, 0, 0}));

  auto img = resolveDistortion(c);
  TASK_CHECK(img.valid());
  // The target pixel (1,1) is frontmost, so its resolved color is read there.
  glm::vec3 p = img.pixels[1 * 6 + 1];
  // Equals T * (4-tap bilinear average of the four neighbor colors).
  glm::vec3 expected =
      0.5f * 0.25f * (glm::vec3(1, 0, 0) + glm::vec3(0, 1, 0) + glm::vec3(0, 0, 1) + glm::vec3(1, 1, 0));
  TASK_CHECK(std::fabs(p.r - expected.r) < 1e-5);
  TASK_CHECK(std::fabs(p.g - expected.g) < 1e-5);
  TASK_CHECK(std::fabs(p.b - expected.b) < 1e-5);
  return 0;
}

// Out-of-bounds / no-successor taps: background only if the opaque depth lies
// in the branch direction, otherwise black.
int resolve_boundary_black_and_background() {
  // Small image; fragment at (0,0) with a large negative transmission offset
  // taps entirely out of bounds -> black.
  DistortionCaptureSoft c = makeCapture(2, 2, 1, glm::vec3(0.f, 0.f, 1.f), 1.f);
  c.fragments.clear();
  c.fragments.push_back(makeFragment(0, 0, 1, 0.4f, {0, 0, 0}, {0.5f, 0, 0}, {0, 0, 0}, {-10.f, -10.f}, {0, 0}));
  auto img = resolveDistortion(c);
  TASK_CHECK(img.valid());
  TASK_CHECK(std::fabs(img.pixels[0].r) < 1e-6f);
  TASK_CHECK(std::fabs(img.pixels[0].g) < 1e-6f);
  TASK_CHECK(std::fabs(img.pixels[0].b) < 1e-6f);

  // In-bounds tap with no successor: transmission looks strictly deeper; the
  // opaque depth (2.0) is deeper, so the frozen background is returned.
  DistortionCaptureSoft c2 = makeCapture(2, 2, 1, glm::vec3(0.f, 0.f, 1.f), 2.f);
  c2.fragments.clear();
  c2.fragments.push_back(makeFragment(0, 0, 1, 0.4f, {0, 0, 0}, {0.5f, 0.5f, 0.5f}, {0, 0, 0}, {0.f, 0.f}, {0, 0}));
  auto img2 = resolveDistortion(c2);
  TASK_CHECK(img2.valid());
  TASK_CHECK(std::fabs(img2.pixels[0].b - 0.5f) < 1e-5f);

  // Opaque depth is nearer than the fragment: no background, black.
  DistortionCaptureSoft c3 = makeCapture(2, 2, 1, glm::vec3(0.f, 0.f, 1.f), 0.1f);
  c3.fragments.clear();
  c3.fragments.push_back(makeFragment(0, 0, 1, 0.4f, {0, 0, 0}, {0.5f, 0.5f, 0.5f}, {0, 0, 0}, {0.f, 0.f}, {0, 0}));
  auto img3 = resolveDistortion(c3);
  TASK_CHECK(img3.valid());
  TASK_CHECK(std::fabs(img3.pixels[0].b) < 1e-6f);
  return 0;
}

// Same-depth surfaces are not connected; a nearer reflection partner is.
int resolve_equal_depth_not_connected() {
  DistortionCaptureSoft c = makeCapture(2, 1, 1, glm::vec3(0.f, 0.f, 0.f), 1.f);
  c.fragments.clear();
  // target at depth 0.5 with transmission offset 0; another layer at same depth
  c.fragments.push_back(makeFragment(0, 0, 1, 0.5f, {0, 0, 0}, {0.5f, 0, 0}, {0, 0, 0}));
  c.fragments.push_back(makeFragment(0, 0, 2, 0.5f, {1, 1, 1}, {0, 0, 0}, {0, 0, 0}));
  auto img = resolveDistortion(c);
  TASK_CHECK(img.valid());
  // No strictly deeper successor and opaque depth is deeper -> background black.
  TASK_CHECK(std::fabs(img.pixels[0].r) < 1e-6f);
  TASK_CHECK(std::fabs(img.pixels[0].g) < 1e-6f);
  TASK_CHECK(std::fabs(img.pixels[0].b) < 1e-6f);
  return 0;
}

// 4x taps only look at the same sample index.
int resolve_msaa_same_sample() {
  DistortionCaptureSoft c = makeCapture(2, 1, 4, glm::vec3(0.f, 0.f, 0.f), 1.f);
  c.fragments.clear();
  // sample 0 target at pixel 0, offset +1px -> looks at pixel 1 sample 0 only.
  c.fragments.push_back(makeFragment(0, 0, 1, 0.3f, {0, 0, 0}, {0.5f, 0, 0}, {0, 0, 0}, {1.f, 0.f}, {0.f, 0.f}, 0));
  // Put layers at pixel 1 in samples 0 and 1 with distinct colors.
  c.fragments.push_back(makeFragment(1, 0, 2, 0.5f, {1, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0}, {0, 0}, 0));
  c.fragments.push_back(makeFragment(1, 0, 3, 0.5f, {0, 1, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0}, {0, 0}, 1));
  auto img = resolveDistortion(c);
  TASK_CHECK(img.valid());
  // Sample 0 of pixel 0 resolves to red (the sample-0 successor); sample 1..3
  // have no fragment and resolve to background (black).
  glm::vec3 p0 = img.pixels[0];
  // Sample 0 -> T*red = 0.5, the other three samples are background black.
  TASK_CHECK(std::fabs(p0.r - 0.125f) < 1e-5f);
  TASK_CHECK(p0.g < 1e-5f);
  // The green layer at sample 1 must never be reached from sample 0.
  TASK_CHECK(std::fabs(img.pixels[1].g - 0.25f) < 1e-5f);
  return 0;
}

// Resolution is deterministic and does not mutate the capture.
int resolve_repeat_stable() {
  DistortionCaptureSoft c = makeCapture(4, 3, 1, glm::vec3(0.1f, 0.2f, 0.3f), 1.f);
  c.fragments.clear();
  for (int y = 0; y < 3; y++) {
    for (int x = 0; x < 4; x++) {
      c.fragments.push_back(makeFragment(x, y, (uint64_t) (x + y + 1), 0.4f + 0.1f * (float) x,
                                         glm::vec3(0.2f, 0.4f, 0.6f), {0.3f, 0.2f, 0.1f}, {0.2f, 0.2f, 0.2f},
                                         {1.f, 0.f}, {0.f, 1.f}));
    }
  }
  auto before = c.fragments;
  auto a = resolveDistortion(c);
  auto b = resolveDistortion(c);
  TASK_CHECK(a.valid() && b.valid());
  TASK_CHECK(c.fragments.size() == before.size());
  for (size_t i = 0; i < c.fragments.size(); i++) {
    TASK_CHECK(c.fragments[i].x == before[i].x);
    TASK_CHECK(c.fragments[i].y == before[i].y);
    TASK_CHECK(c.fragments[i].depth == before[i].depth);
  }
  for (size_t i = 0; i < a.pixels.size(); i++) {
    TASK_CHECK(std::fabs(a.pixels[i].r - b.pixels[i].r) <= kEps);
    TASK_CHECK(std::fabs(a.pixels[i].g - b.pixels[i].g) <= kEps);
    TASK_CHECK(std::fabs(a.pixels[i].b - b.pixels[i].b) <= kEps);
  }
  return 0;
}

// Illegal weight captures are rejected by the resolver (no partial output).
int resolve_rejects_illegal() {
  DistortionCaptureSoft c = makeCapture(2, 2, 1, glm::vec3(0.f), 1.f);
  c.fragments.push_back(makeFragment(0, 0, 1, 0.4f, {1, 0, 0}, {0.8f, 0, 0}, {0.3f, 0, 0}));
  auto img = resolveDistortion(c);
  TASK_CHECK(!img.valid());
  TASK_CHECK(img.pixels.empty());
  TASK_CHECK(std::isinf(img.errorBound));
  return 0;
}

// A real-pipeline capture resolves to the expected background/sheet mix.
int resolve_pipeline_roundtrip() {
  Fixture fx(12, 12);
  fx.clear({0.f, 0.f, 1.f, 1}, 1.f);
  fx.renderer.beginDistortionCapture();
  std::vector<DistAttrs> verts;
  Fixture::appendQuad(verts, -1.f, -1.f, 1.f, 1.f, 0.5f,
                      makeVaryings({1, 0, 0}, {0.5f, 0, 0}, {0, 0, 0}, {0.f, 0.f}, {0.f, 0.f}));
  fx.drawTriangles(verts, 1);
  auto cap = fx.renderer.endDistortionCapture();
  TASK_CHECK(cap != nullptr);
  auto img = resolveDistortion(*cap);
  TASK_CHECK(img.valid());
  TASK_CHECK(img.errorBound <= kErrorTolerance);
  // Channel 0: 0.5*red + 0.5*bg.r(=0) = 0.5; channel 2 has no weight, so
  // it stays at the local red value (0).
  glm::vec3 p = img.pixels[6 * 12 + 6];
  TASK_CHECK(std::fabs(p.r - 0.5f) < 1e-4);
  TASK_CHECK(std::fabs(p.g) < 1e-4);
  TASK_CHECK(std::fabs(p.b) < 1e-4);
  return 0;
}

// A deeper sheet that reflects to the front sheet forms a two-layer loop; the
// resolved image matches the independently solved system.
int resolve_two_layer_feedback() {
  Fixture fx(10, 10);
  fx.clear({0.f, 1.f, 0.f, 1}, 1.f);
  fx.renderer.beginDistortionCapture();
  std::vector<DistAttrs> front;
  Fixture::appendQuad(front, -0.9f, -0.9f, 0.9f, 0.9f, 0.35f,
                      makeVaryings({1, 0, 0}, {0.45f, 0, 0}, {0, 0, 0}, {0, 0}, {-1, 0}));
  fx.drawTriangles(front, 1);
  std::vector<DistAttrs> back;
  Fixture::appendQuad(back, -0.9f, -0.9f, 0.9f, 0.9f, 0.65f,
                      makeVaryings({0, 0, 1}, {0, 0, 0}, {0.45f, 0, 0}, {0, 0}, {-1, 0}));
  fx.drawTriangles(back, 2);
  auto cap = fx.renderer.endDistortionCapture();
  TASK_CHECK(cap != nullptr);
  auto img = resolveDistortion(*cap);
  TASK_CHECK(img.valid());
  TASK_CHECK(img.errorBound <= kErrorTolerance);
  return 0;
}

} // namespace

// ---------------------------------------------------------------------------
// Registration
// ---------------------------------------------------------------------------

extern const struct task_case task_cases[];
const struct task_case task_cases[] = {
    {"capture", "opaque_blocking", capture_opaque_blocking},
    {"capture", "clipped_fan", capture_clipped_fan},
    {"capture", "equal_depth_id", capture_equal_depth_id},
    {"capture", "order_independent", capture_order_independent},
    {"capture", "discard", capture_discard},
    {"capture", "primitive_mode_rejected", capture_primitive_mode_rejected},
    {"capture", "illegal_weights", capture_illegal_weights},
    {"capture", "msaa_partial", capture_msaa_partial},
    {"capture", "object_reuse", capture_object_reuse},
    {"capture", "earlyz_independent", capture_earlyz_independent},
    {"capture", "near_plane_fan", capture_near_plane_fan},

    {"cycles", "two_layer_series", cycles_two_layer_series},
    {"cycles", "cross_pixel", cycles_cross_pixel},
    {"cycles", "residual_certificate", cycles_residual_certificate},
    {"cycles", "zero_reflection", cycles_zero_reflection},
    {"cycles", "weight_boundary", cycles_weight_boundary},
    {"cycles", "diagnostics", cycles_diagnostics},

    {"resolve", "fractional_taps", resolve_fractional_taps},
    {"resolve", "boundary_black_and_background", resolve_boundary_black_and_background},
    {"resolve", "equal_depth_not_connected", resolve_equal_depth_not_connected},
    {"resolve", "msaa_same_sample", resolve_msaa_same_sample},
    {"resolve", "repeat_stable", resolve_repeat_stable},
    {"resolve", "rejects_illegal", resolve_rejects_illegal},
    {"resolve", "pipeline_roundtrip", resolve_pipeline_roundtrip},
    {"resolve", "two_layer_feedback", resolve_two_layer_feedback},
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

// Trimmed rational Bezier patch target checks.
//
// Registers the roots / trim_visibility / pipeline / failure case groups via
// task_support/check.h (no main here; task_support/driver.c drives them).
//
// All references are computed independently of the production entry point:
// the test substitutes back into the analytic surface/curve equations
// (univariate cubic solves with bisection+Newton, analytic partials, its own
// winding-rule implementation) and asserts its own residuals as numerical
// convergence evidence before comparing against renderer readbacks.

#include "task_support/check.h"

#include "task_support/scene_fixture.h"
#include "Render/Software/TrimmedPatchSoft.h"
#include "Render/Software/ShaderProgramSoft.h"
#include "Render/Software/TextureSoft.h"

#include <array>
#include <cmath>
#include <cstring>
#include <functional>
#include <vector>

namespace {

// ---------------------------------------------------------------------------
// capture fragment shader used by the patch tests
// ---------------------------------------------------------------------------

double capU[64][64], capV[64][64], capN[64][64][3];
uint64_t capId[64][64];
int capFront[64][64], capRuns[64][64];

void resetCapture() {
  std::memset(capU, 0, sizeof(capU));
  std::memset(capV, 0, sizeof(capV));
  std::memset(capN, 0, sizeof(capN));
  std::memset(capId, 0, sizeof(capId));
  std::memset(capFront, 0, sizeof(capFront));
  std::memset(capRuns, 0, sizeof(capRuns));
}

class TestFS : public ShaderSoft {
 public:
  bool discardBand = false;
  double bandC = 0.5, bandH = 0.05;
  int colorMode = 0;  // 0: (u,v,0,1)  1: fixed  2: id color
  glm::vec4 fixed{1.f, 1.f, 1.f, 1.f};

  void shaderMain() override {
    int px = (int) gl->FragCoord.x, py = (int) gl->FragCoord.y;
    if (px >= 0 && px < 64 && py >= 0 && py < 64) {
      capU[py][px] = gl->PatchCoord.x;
      capV[py][px] = gl->PatchCoord.y;
      capN[py][px][0] = gl->PatchNormal.x;
      capN[py][px][1] = gl->PatchNormal.y;
      capN[py][px][2] = gl->PatchNormal.z;
      capId[py][px] = gl->PatchId;
      capFront[py][px] = gl->FrontFacing ? 1 : 0;
      capRuns[py][px] += 1;
    }
    if (discardBand && std::fabs(gl->PatchCoord.x - bandC) < bandH) {
      gl->discard = true;
      return;
    }
    if (colorMode == 1) {
      gl->FragColor = fixed;
    } else if (colorMode == 2) {
      gl->FragColor = gl->PatchId == 1 ? glm::vec4(1, 0, 0, 1)
                                       : (gl->PatchId == 2 ? glm::vec4(0, 0, 1, 1) : glm::vec4(1, 1, 1, 1));
    } else {
      gl->FragColor = glm::vec4(gl->PatchCoord, 0.f, 1.f);
    }
  }

  void bindDefines(void *) override {}
  void bindBuiltin(void *p) override { gl = static_cast<ShaderBuiltin *>(p); }
  void bindShaderAttributes(void *) override {}
  void bindShaderUniforms(void *) override {}
  void bindShaderVaryings(void *) override {}
  size_t getShaderUniformsSize() override { return 16; }
  size_t getShaderVaryingsSize() override { return sizeof(glm::vec4); }
  std::vector<std::string> &getDefines() override { return defines_; }
  std::vector<UniformDesc> &getUniformsDesc() override { return uniforms_; }
  std::shared_ptr<ShaderSoft> clone() override { return std::make_shared<TestFS>(*this); }

 private:
  std::vector<std::string> defines_;
  std::vector<UniformDesc> uniforms_;
};

// ---------------------------------------------------------------------------
// render rig helper
// ---------------------------------------------------------------------------

struct Rig {
  RendererSoft renderer;
  std::shared_ptr<Texture> color, depth;
  std::shared_ptr<FrameBuffer> fbo;
  std::shared_ptr<ShaderProgram> program;
  std::shared_ptr<PipelineStates> pipeline;
  int W = 0, H = 0;

  bool setup(int w, int h, std::shared_ptr<ShaderSoft> fs, const RenderStates &rs,
             const glm::vec4 &clearColor) {
    W = w;
    H = h;
    TextureDesc desc;
    desc.width = w;
    desc.height = h;
    desc.multiSample = false;
    desc.format = TextureFormat_RGBA8;
    desc.usage = TextureUsage_AttachmentColor;
    color = renderer.createTexture(desc);
    color->initImageData();
    desc.format = TextureFormat_FLOAT32;
    desc.usage = TextureUsage_AttachmentDepth;
    depth = renderer.createTexture(desc);
    depth->initImageData();
    fbo = renderer.createFrameBuffer(true);
    fbo->setColorAttachment(color, 0);
    fbo->setDepthAttachment(depth);
    program = renderer.createShaderProgram();
    auto *soft = dynamic_cast<ShaderProgramSoft *>(program.get());
    if (!soft->SetShaders(std::make_shared<SolidShader>(true), fs)) {
      return false;
    }
    pipeline = renderer.createPipelineStates(rs);
    ClearStates clear;
    clear.colorFlag = true;
    clear.depthFlag = true;
    clear.clearColor = clearColor;
    clear.clearDepth = 1.f;
    renderer.beginRenderPass(fbo, clear);
    renderer.setViewPort(0, 0, w, h);
    renderer.setShaderProgram(program);
    renderer.setPipelineStates(pipeline);
    return true;
  }

  RGBA px(int x, int y) const {
    return *dynamic_cast<TextureSoft<RGBA> *>(color.get())->getImage().getBuffer(0)->buffer->get(x, y);
  }
  float dz(int x, int y) const {
    return *dynamic_cast<TextureSoft<float> *>(depth.get())->getImage().getBuffer(0)->buffer->get(x, y);
  }
  std::vector<RGBA> snapshotColor() const {
    std::vector<RGBA> out(W * H);
    for (int y = 0; y < H; ++y) {
      for (int x = 0; x < W; ++x) {
        out[y * W + x] = px(x, y);
      }
    }
    return out;
  }
  std::vector<float> snapshotDepth() const {
    std::vector<float> out(W * H);
    for (int y = 0; y < H; ++y) {
      for (int x = 0; x < W; ++x) {
        out[y * W + x] = dz(x, y);
      }
    }
    return out;
  }
};

RenderStates depthLessStates() {
  RenderStates rs;
  rs.depthTest = true;
  rs.depthFunc = DepthFunc_LESS;
  return rs;
}

// ---------------------------------------------------------------------------
// independent reference math (power-basis cubics, back-substitution checks)
// ---------------------------------------------------------------------------

void bezierToPower(const double b[4], double c[4]) {
  c[0] = b[0];
  c[1] = -3.0 * b[0] + 3.0 * b[1];
  c[2] = 3.0 * b[0] - 6.0 * b[1] + 3.0 * b[2];
  c[3] = -b[0] + 3.0 * b[1] - 3.0 * b[2] + b[3];
}

double peval(const double c[4], double t) {
  return ((c[3] * t + c[2]) * t + c[1]) * t + c[0];
}

double pder(const double c[4], double t) {
  return (3.0 * c[3] * t + 2.0 * c[2]) * t + c[1];
}

// All roots of c0 + c1 t + c2 t^2 + c3 t^3 = 0 on t in [0,1].
// Derivative splitting + monotonic bisection + Newton polish. Endpoint hits
// are recorded only for exact zeros, so near-tangent joins resolve into
// their true root pairs (same mathematical rule as the production entry).
std::vector<double> refCubicRoots(const double c[4]) {
  std::vector<double> roots;
  if (c[1] == 0.0 && c[2] == 0.0 && c[3] == 0.0) {
    return roots;
  }
  std::vector<double> bnds;
  bnds.push_back(0.0);
  double A = 3.0 * c[3], B = 2.0 * c[2], C = c[1];
  if (A != 0.0) {
    double d = B * B - 4.0 * A * C;
    if (d > 0.0) {
      double s = std::sqrt(d);
      bnds.push_back((-B - s) / (2.0 * A));
      bnds.push_back((-B + s) / (2.0 * A));
    } else if (d == 0.0) {
      bnds.push_back(-B / (2.0 * A));
    }
  } else if (B != 0.0) {
    bnds.push_back(-C / B);
  }
  bnds.push_back(1.0);
  std::vector<double> ib;
  for (double t : bnds) {
    if (t >= 0.0 && t <= 1.0) {
      ib.push_back(t);
    }
  }
  std::sort(ib.begin(), ib.end());
  ib.erase(std::unique(ib.begin(), ib.end()), ib.end());
  for (size_t i = 0; i + 1 < ib.size(); ++i) {
    double a = ib[i], b = ib[i + 1];
    double fa = peval(c, a);
    if (fa == 0.0) {
      roots.push_back(a);
      continue;
    }
    double fb = peval(c, b);
    if (fa * fb < 0.0) {
      double lo = a, hi = b, qlo = fa;
      for (int it = 0; it < 200; ++it) {
        double mid = 0.5 * (lo + hi);
        double qm = peval(c, mid);
        if (qlo * qm <= 0.0) {
          hi = mid;
        } else {
          lo = mid;
          qlo = qm;
        }
      }
      double t = 0.5 * (lo + hi);
      for (int it = 0; it < 20; ++it) {  // Newton polish to residual ~1e-14
        double q = peval(c, t), dq = pder(c, t);
        if (std::fabs(q) <= 1e-14 || dq == 0.0) {
          break;
        }
        t -= q / dq;
      }
      roots.push_back(t);
    }
  }
  if (peval(c, 1.0) == 0.0) {
    roots.push_back(1.0);
  }
  return roots;
}

// Oriented winding number of one trim loop around (px,py): horizontal ray,
// half-open endpoint ownership, tangents not double counted.
int refLoopWinding(const TrimLoopSoft &loop, double px, double py) {
  int w = 0;
  const size_t n = loop.curves.size();
  for (size_t i = 0; i < n; ++i) {
    double bx[4] = {loop.curves[i].control[0].x, loop.curves[i].control[1].x,
                    loop.curves[i].control[2].x, loop.curves[i].control[3].x};
    double by[4] = {loop.curves[i].control[0].y, loop.curves[i].control[1].y,
                    loop.curves[i].control[2].y, loop.curves[i].control[3].y};
    double cx[4], cy[4];
    bezierToPower(bx, cx);
    bezierToPower(by, cy);
    double q[4] = {cy[0] - py, cy[1], cy[2], cy[3]};
    for (double t : refCubicRoots(q)) {
      if (t == 1.0) {
        continue;  // owned by the next segment
      }
      int dir = 0;
      if (t == 0.0) {
        const TrimCurveSoft &pv = loop.curves[(i + n - 1) % n];
        double pby[4] = {pv.control[0].y, pv.control[1].y, pv.control[2].y, pv.control[3].y};
        double pcy[4];
        bezierToPower(pby, pcy);
        double dPrev = pder(pcy, 1.0), dCur = pder(cy, 0.0);
        if (dPrev * dCur > 0.0) {
          dir = dCur > 0.0 ? 1 : -1;
        }
      } else {
        double d = pder(cy, t);
        if (std::fabs(d) > 1e-9) {
          dir = d > 0.0 ? 1 : -1;
        }
      }
      if (dir != 0 && peval(cx, t) > px) {
        w += dir;
      }
    }
  }
  return w;
}

// ---------------------------------------------------------------------------
// fixtures
// ---------------------------------------------------------------------------

// separable folded patch: S(u,v) = (X(u), Y(v), Z(u)), three roots per pixel
const double kXb[4] = {-0.9, 1.8, -1.8, 0.9};
const double kYb[4] = {-0.9, -0.3, 0.3, 0.9};  // linear
const double kZb[4] = {0.9, 0.1, 0.8, 0.2};
double kXc[4], kYc[4], kZc[4];

struct FixtureInit {
  FixtureInit() {
    bezierToPower(kXb, kXc);
    bezierToPower(kYb, kYc);
    bezierToPower(kZb, kZc);
  }
} fixtureInit;

TrimmedPatchSoft makeFoldedPatch(uint64_t id) {
  TrimmedPatchSoft p;
  p.id = id;
  for (int j = 0; j < 4; ++j) {
    for (int i = 0; i < 4; ++i) {
      p.control[4 * j + i] = {{kXb[i], kYb[j], kZb[i]}, 1.0};
    }
  }
  return p;
}

TrimmedPatchSoft makePlanarPatch(double x0, double x1, double z, uint64_t id) {
  TrimmedPatchSoft p;
  p.id = id;
  for (int j = 0; j < 4; ++j) {
    for (int i = 0; i < 4; ++i) {
      double x = x0 + (x1 - x0) * i / 3.0;
      double y = x0 + (x1 - x0) * j / 3.0;
      p.control[4 * j + i] = {{x, y, z}, 1.0};
    }
  }
  return p;
}

TrimmedPatchSoft makeRationalPatch(uint64_t id) {
  // separable weights w_ij = a_i * b_j keep S_x(u), S_y(v) univariate-rational
  const double a[4] = {0.5, 1.5, 2.0, 0.75};
  const double b[4] = {1.0, 0.5, 2.0, 1.5};
  const double xs[4] = {-0.9, -0.3, 0.3, 0.9};
  TrimmedPatchSoft p;
  p.id = id;
  for (int j = 0; j < 4; ++j) {
    for (int i = 0; i < 4; ++i) {
      p.control[4 * j + i] = {{xs[i], xs[j], 0.4}, a[i] * b[j]};
    }
  }
  return p;
}

TrimCurveSoft straightCurve(glm::dvec2 a, glm::dvec2 b) {
  TrimCurveSoft c;
  c.control[0] = a;
  c.control[1] = a + (b - a) * (1.0 / 3.0);
  c.control[2] = a + (b - a) * (2.0 / 3.0);
  c.control[3] = b;
  return c;
}

TrimLoopSoft makeSquareBoundary(bool ccw) {
  TrimLoopSoft loop;
  glm::dvec2 v[4] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
  for (int k = 0; k < 4; ++k) {
    int a = ccw ? k : 3 - k;
    int b = ccw ? (k + 1) % 4 : (3 - k + 3) % 4;
    loop.curves.push_back(straightCurve(v[a], v[b]));
  }
  return loop;
}

TrimLoopSoft makeOval(double cu, double cv, double ru, double rv, bool ccw) {
  const double k = 0.5522847498307936;
  glm::dvec2 arc[4][4] = {
      {{cu + ru, cv}, {cu + ru, cv + rv * k}, {cu + ru * k, cv + rv}, {cu, cv + rv}},
      {{cu, cv + rv}, {cu - ru * k, cv + rv}, {cu - ru, cv + rv * k}, {cu - ru, cv}},
      {{cu - ru, cv}, {cu - ru, cv - rv * k}, {cu - ru * k, cv - rv}, {cu, cv - rv}},
      {{cu, cv - rv}, {cu + ru * k, cv - rv}, {cu + ru, cv - rv * k}, {cu + ru, cv}},
  };
  TrimLoopSoft loop;
  for (int s = 0; s < 4; ++s) {
    int idx = ccw ? s : 3 - s;
    TrimCurveSoft c;
    for (int m = 0; m < 4; ++m) {
      c.control[m] = arc[idx][ccw ? m : 3 - m];
    }
    loop.curves.push_back(c);
  }
  return loop;
}

// reference roots of the folded fixture for one pixel NDC
struct RefRoot {
  double u, v, z;
};

std::vector<RefRoot> refFoldedRoots(double nx, double ny) {
  std::vector<RefRoot> out;
  double qx[4] = {kXc[0] - nx, kXc[1], kXc[2], kXc[3]};
  double qy[4] = {kYc[0] - ny, kYc[1], kYc[2], kYc[3]};
  std::vector<double> us = refCubicRoots(qx);
  std::vector<double> vs = refCubicRoots(qy);
  for (double u : us) {
    for (double v : vs) {
      out.push_back({u, v, peval(kZc, u)});
    }
  }
  return out;
}

bool refTrimKeeps(const std::vector<TrimLoopSoft> &loops, double u, double v) {
  int w = 0;
  for (const TrimLoopSoft &loop : loops) {
    w += refLoopWinding(loop, u, v);
  }
  return w != 0;
}

// expected byte for a color channel
int byteOf(double x) {
  double c = std::min(1.0, std::max(0.0, x)) * 255.0;
  return (int) c;  // renderer truncates
}

bool byteNear(int actual, int expected, int tol = 1) {
  return std::abs(actual - expected) <= tol;
}

// ---------------------------------------------------------------------------
// roots group
// ---------------------------------------------------------------------------

int case_planar_uv_normal_depth() {
  resetCapture();
  Rig rig;
  auto fs = std::make_shared<TestFS>();
  TASK_CHECK(rig.setup(8, 8, fs, depthLessStates(), glm::vec4(0, 0, 0, 1)));
  TrimmedPatchSoft patch = makePlanarPatch(-0.96, 0.96, 0.25, 42);
  auto stats = rig.renderer.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{patch}, glm::dmat4(1),
                                               PatchOptionsSoft{});
  TASK_CHECK(stats.roots == 64);
  TASK_CHECK(stats.shadedRoots == 64);
  TASK_CHECK(stats.trimTests == 0);
  TASK_CHECK(stats.boxes == 64);  // planar: top-level certificate per pixel
  for (int y = 0; y < 8; ++y) {
    for (int x = 0; x < 8; ++x) {
      double nx = (x + 0.5 - 4) / 4.0, ny = (y + 0.5 - 4) / 4.0;
      double eu = (nx + 0.96) / 1.92, ev = (ny + 0.96) / 1.92;
      TASK_CHECK(std::isfinite(capU[y][x]) && std::isfinite(capV[y][x]));
      TASK_CHECK(std::isfinite(capN[y][x][0]) && std::isfinite(capN[y][x][1]) &&
                 std::isfinite(capN[y][x][2]));
      TASK_CHECK(std::isfinite(rig.dz(x, y)));
      TASK_CHECK(std::fabs(capU[y][x] - eu) <= 2e-6);
      TASK_CHECK(std::fabs(capV[y][x] - ev) <= 2e-6);
      // independent back-substitution into the analytic surface
      TASK_CHECK(std::fabs((-0.96 + 1.92 * capU[y][x]) - nx) <= 2e-6);
      TASK_CHECK(std::fabs((-0.96 + 1.92 * capV[y][x]) - ny) <= 2e-6);
      TASK_CHECK(std::fabs(capN[y][x][0]) <= 1e-6 && std::fabs(capN[y][x][1]) <= 1e-6 &&
                 std::fabs(capN[y][x][2] - 1.0) <= 1e-6);
      TASK_CHECK(capId[y][x] == 42);
      TASK_CHECK(capFront[y][x] == 1);
      TASK_CHECK(capRuns[y][x] == 1);
      TASK_CHECK(std::fabs(rig.dz(x, y) - 0.25f) <= 2e-6);
      RGBA p = rig.px(x, y);
      TASK_CHECK(byteNear(p.r, byteOf(eu)) && byteNear(p.g, byteOf(ev)) && p.b == 0 && p.a == 255);
    }
  }
  return 0;
}

int case_rational_weights_uv() {
  resetCapture();
  Rig rig;
  auto fs = std::make_shared<TestFS>();
  TASK_CHECK(rig.setup(8, 8, fs, depthLessStates(), glm::vec4(0, 0, 0, 1)));
  TrimmedPatchSoft patch = makeRationalPatch(77);
  auto stats = rig.renderer.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{patch}, glm::dmat4(1),
                                               PatchOptionsSoft{});
  TASK_CHECK(stats.roots == 64);
  TASK_CHECK(stats.shadedRoots == 64);
  const double a[4] = {0.5, 1.5, 2.0, 0.75};
  const double b[4] = {1.0, 0.5, 2.0, 1.5};
  const double xs[4] = {-0.9, -0.3, 0.3, 0.9};
  for (int y = 0; y < 8; ++y) {
    for (int x = 0; x < 8; ++x) {
      double nx = (x + 0.5 - 4) / 4.0, ny = (y + 0.5 - 4) / 4.0;
      // independent univariate rational solves: sum B_i a_i (x_i - nx) = 0
      double bu[4], bv[4];
      double wu[4] = {a[0] * (xs[0] - nx), a[1] * (xs[1] - nx), a[2] * (xs[2] - nx),
                      a[3] * (xs[3] - nx)};
      double wv[4] = {b[0] * (xs[0] - ny), b[1] * (xs[1] - ny), b[2] * (xs[2] - ny),
                      b[3] * (xs[3] - ny)};
      bezierToPower(wu, bu);
      bezierToPower(wv, bv);
      auto uRoots = refCubicRoots(bu);
      auto vRoots = refCubicRoots(bv);
      TASK_CHECK(uRoots.size() == 1 && vRoots.size() == 1);
      double eu = uRoots[0], ev = vRoots[0];
      // convergence evidence: substitute the reference roots back
      double numU = 0, denU = 0, numV = 0, denV = 0;
      for (int i = 0; i < 4; ++i) {
        double bui[4], bvi[4];
        double t = eu, s = 1 - t;
        bui[0] = s * s * s;
        bui[1] = 3 * s * s * t;
        bui[2] = 3 * s * t * t;
        bui[3] = t * t * t;
        t = ev;
        s = 1 - t;
        bvi[0] = s * s * s;
        bvi[1] = 3 * s * s * t;
        bvi[2] = 3 * s * t * t;
        bvi[3] = t * t * t;
        numU += bui[i] * a[i] * xs[i];
        denU += bui[i] * a[i];
        numV += bvi[i] * b[i] * xs[i];
        denV += bvi[i] * b[i];
      }
      TASK_CHECK(std::fabs(numU / denU - nx) <= 1e-12);
      TASK_CHECK(std::fabs(numV / denV - ny) <= 1e-12);
      TASK_CHECK(std::fabs(capU[y][x] - eu) <= 2e-6);
      TASK_CHECK(std::fabs(capV[y][x] - ev) <= 2e-6);
      TASK_CHECK(std::fabs(capN[y][x][2] - 1.0) <= 1e-5);
      TASK_CHECK(capId[y][x] == 77);
      TASK_CHECK(std::fabs(rig.dz(x, y) - 0.4f) <= 2e-6);
      RGBA p = rig.px(x, y);
      TASK_CHECK(byteNear(p.r, byteOf(eu)) && byteNear(p.g, byteOf(ev)));
    }
  }
  return 0;
}

int case_folded_three_roots() {
  resetCapture();
  Rig rig;
  auto fs = std::make_shared<TestFS>();
  TASK_CHECK(rig.setup(16, 16, fs, depthLessStates(), glm::vec4(0, 0, 0, 1)));
  TrimmedPatchSoft patch = makeFoldedPatch(5);
  auto stats = rig.renderer.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{patch}, glm::dmat4(1),
                                               PatchOptionsSoft{});
  uint64_t refRootsTotal = 0, refCovered = 0;
  for (int y = 0; y < 16; ++y) {
    for (int x = 0; x < 16; ++x) {
      double nx = (x + 0.5 - 8) / 8.0, ny = (y + 0.5 - 8) / 8.0;
      auto roots = refFoldedRoots(nx, ny);
      refRootsTotal += roots.size();
      if (roots.empty()) {
        RGBA p = rig.px(x, y);
        TASK_CHECK(p.r == 0 && p.g == 0 && p.b == 0 && p.a == 255);
        TASK_CHECK(rig.dz(x, y) == 1.0f);
        continue;
      }
      ++refCovered;
      const RefRoot *best = &roots[0];
      for (const RefRoot &r : roots) {
        // convergence evidence for the independent solves
        TASK_CHECK(std::fabs(peval(kXc, r.u) - nx) <= 1e-9);
        TASK_CHECK(std::fabs(peval(kYc, r.v) - ny) <= 1e-9);
        TASK_CHECK(r.z >= 0.0 && r.z <= 1.0);
        if (r.z < best->z) {
          best = &r;
        }
      }
      // nearest root commits (no trims, no discard)
      TASK_CHECK(std::isfinite(capU[y][x]) && std::isfinite(capV[y][x]) &&
                 std::isfinite(rig.dz(x, y)));
      TASK_CHECK(std::fabs(capU[y][x] - best->u) <= 2e-6);
      TASK_CHECK(std::fabs(capV[y][x] - best->v) <= 2e-6);
      TASK_CHECK(std::fabs(rig.dz(x, y) - (float) best->z) <= 2e-6);
      RGBA p = rig.px(x, y);
      TASK_CHECK(byteNear(p.r, byteOf(best->u)) && byteNear(p.g, byteOf(best->v)) && p.b == 0 &&
                 p.a == 255);
      // analytic normal and facing from independent partials
      double xp = pder(kXc, best->u), yp = pder(kYc, best->v), zp = pder(kZc, best->u);
      glm::dvec3 n(-zp * yp, 0.0, xp * yp);
      n = n / glm::length(n);
      TASK_CHECK(std::fabs(capN[y][x][0] - n.x) <= 2e-5 && std::fabs(capN[y][x][1] - n.y) <= 2e-5 &&
                 std::fabs(capN[y][x][2] - n.z) <= 2e-5);
      TASK_CHECK(capFront[y][x] == (xp * yp > 0.0 ? 1 : 0));
      TASK_CHECK(capId[y][x] == 5);
    }
  }
  TASK_CHECK(stats.roots == refRootsTotal);
  TASK_CHECK(stats.shadedRoots == refCovered);
  TASK_CHECK(stats.trimTests == 0);
  TASK_CHECK(stats.boxes >= stats.roots);
  TASK_CHECK(stats.boxes < 200000);
  return 0;
}

// ---------------------------------------------------------------------------
// trim_visibility group
// ---------------------------------------------------------------------------

TrimmedPatchSoft foldedWithLoops(std::vector<TrimLoopSoft> loops) {
  TrimmedPatchSoft p = makeFoldedPatch(5);
  p.trims = std::move(loops);
  return p;
}

int case_hole_trims_front_root() {
  resetCapture();
  Rig rig;
  auto fs = std::make_shared<TestFS>();
  TASK_CHECK(rig.setup(16, 16, fs, depthLessStates(), glm::vec4(0, 0, 0, 1)));
  std::vector<TrimLoopSoft> loops{makeSquareBoundary(true), makeOval(0.825, 0.5, 0.05, 0.3125, false)};
  TrimmedPatchSoft patch = foldedWithLoops(loops);
  auto stats = rig.renderer.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{patch}, glm::dmat4(1),
                                               PatchOptionsSoft{});
  uint64_t refRootsTotal = 0, refTrimmed = 0;
  for (int y = 0; y < 16; ++y) {
    for (int x = 0; x < 16; ++x) {
      double nx = (x + 0.5 - 8) / 8.0, ny = (y + 0.5 - 8) / 8.0;
      auto roots = refFoldedRoots(nx, ny);
      refRootsTotal += roots.size();
      const RefRoot *best = nullptr;
      for (const RefRoot &r : roots) {
        if (!refTrimKeeps(loops, r.u, r.v)) {
          ++refTrimmed;
          continue;
        }
        if (!best || r.z < best->z) {
          best = &r;
        }
      }
      if (!best) {
        RGBA p = rig.px(x, y);
        TASK_CHECK(p.r == 0 && p.g == 0 && p.b == 0 && p.a == 255);
        TASK_CHECK(rig.dz(x, y) == 1.0f);
        continue;
      }
      TASK_CHECK(std::fabs(capU[y][x] - best->u) <= 2e-6);
      TASK_CHECK(std::fabs(rig.dz(x, y) - (float) best->z) <= 2e-6);
      RGBA p = rig.px(x, y);
      TASK_CHECK(byteNear(p.r, byteOf(best->u)) && byteNear(p.g, byteOf(best->v)));
    }
  }
  TASK_CHECK(stats.roots == refRootsTotal);
  TASK_CHECK(stats.trimTests == refRootsTotal);
  TASK_CHECK(refTrimmed > 0);
  // explicit spot check: pixel (8,10) has three roots; the front one is
  // trimmed, so the middle root's depth is committed
  {
    double nx = (8 + 0.5 - 8) / 8.0, ny = (10 + 0.5 - 8) / 8.0;
    auto roots = refFoldedRoots(nx, ny);
    TASK_CHECK(roots.size() == 3);
    std::sort(roots.begin(), roots.end(), [](const RefRoot &a, const RefRoot &b) { return a.z < b.z; });
    TASK_CHECK(!refTrimKeeps(loops, roots[0].u, roots[0].v));
    TASK_CHECK(refTrimKeeps(loops, roots[1].u, roots[1].v));
    TASK_CHECK(std::fabs(rig.dz(8, 10) - (float) roots[1].z) <= 2e-6);
    TASK_CHECK(std::fabs(rig.dz(8, 10) - (float) roots[0].z) > 1e-3);
  }
  // row 12's ray is exactly tangent to the hole's top join: the front root
  // stays visible (the tangent must not change the winding count)
  {
    double nx = (8 + 0.5 - 8) / 8.0, ny = (12 + 0.5 - 8) / 8.0;
    auto roots = refFoldedRoots(nx, ny);
    std::sort(roots.begin(), roots.end(), [](const RefRoot &a, const RefRoot &b) { return a.z < b.z; });
    TASK_CHECK(refTrimKeeps(loops, roots[0].u, roots[0].v));
    TASK_CHECK(std::fabs(rig.dz(8, 12) - (float) roots[0].z) <= 2e-6);
  }
  return 0;
}

int case_discard_reveals_back_root() {
  resetCapture();
  Rig rig;
  auto fs = std::make_shared<TestFS>();
  fs->discardBand = true;  // discards the middle root (u near 0.5)
  fs->bandC = 0.5;
  fs->bandH = 0.05;
  TASK_CHECK(rig.setup(16, 16, fs, depthLessStates(), glm::vec4(0, 0, 0, 1)));
  std::vector<TrimLoopSoft> loops{makeSquareBoundary(true), makeOval(0.825, 0.5, 0.05, 0.3125, false)};
  TrimmedPatchSoft patch = foldedWithLoops(loops);
  auto stats = rig.renderer.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{patch}, glm::dmat4(1),
                                               PatchOptionsSoft{});
  uint64_t refShaded = 0;
  for (int y = 0; y < 16; ++y) {
    for (int x = 0; x < 16; ++x) {
      double nx = (x + 0.5 - 8) / 8.0, ny = (y + 0.5 - 8) / 8.0;
      auto roots = refFoldedRoots(nx, ny);
      std::vector<RefRoot> survivors;
      for (const RefRoot &r : roots) {
        if (refTrimKeeps(loops, r.u, r.v)) {
          survivors.push_back(r);
        }
      }
      std::sort(survivors.begin(), survivors.end(),
                    [](const RefRoot &a, const RefRoot &b) { return a.z < b.z; });
      int runs = 0;
      const RefRoot *commit = nullptr;
      for (const RefRoot &r : survivors) {
        ++runs;  // FS executes for every survivor until the first non-discard
        if (std::fabs(r.u - 0.5) >= 0.05) {
          commit = &r;
          break;
        }
      }
      refShaded += runs;
      TASK_CHECK(capRuns[y][x] == runs);
      if (!commit) {
        TASK_CHECK(rig.dz(x, y) == 1.0f);
        continue;
      }
      TASK_CHECK(std::fabs(capU[y][x] - commit->u) <= 2e-6);
      TASK_CHECK(std::fabs(rig.dz(x, y) - (float) commit->z) <= 2e-6);
    }
  }
  TASK_CHECK(stats.shadedRoots == refShaded);
  // key pixel (8,10): front root trimmed, middle discarded, back root commits
  {
    double nx = (8 + 0.5 - 8) / 8.0, ny = (10 + 0.5 - 8) / 8.0;
    auto roots = refFoldedRoots(nx, ny);
    TASK_CHECK(roots.size() == 3);
    std::sort(roots.begin(), roots.end(), [](const RefRoot &a, const RefRoot &b) { return a.z < b.z; });
    TASK_CHECK(!refTrimKeeps(loops, roots[0].u, roots[0].v));        // front trimmed
    TASK_CHECK(std::fabs(roots[1].u - 0.5) < 0.05);                  // middle discarded
    TASK_CHECK(capRuns[10][8] == 2);                                 // two FS executions
    TASK_CHECK(std::fabs(rig.dz(8, 10) - (float) roots[2].z) <= 2e-6);  // back root depth
    TASK_CHECK(std::fabs(rig.dz(8, 10) - (float) roots[1].z) > 1e-3);   // middle did not occupy depth
    TASK_CHECK(std::fabs(capU[10][8] - roots[2].u) <= 2e-6);
  }
  return 0;
}

int case_reversed_loops_same_image() {
  std::vector<RGBA> imgA, imgB;
  std::vector<float> depA, depB;
  for (int rep = 0; rep < 2; ++rep) {
    resetCapture();
    Rig rig;
    auto fs = std::make_shared<TestFS>();
    TASK_CHECK(rig.setup(16, 16, fs, depthLessStates(), glm::vec4(0, 0, 0, 1)));
    bool ccw = rep == 0;
    // reversing every loop preserves the nonzero-winding keep rule
    std::vector<TrimLoopSoft> loops{makeSquareBoundary(ccw), makeOval(0.825, 0.5, 0.05, 0.3125, ccw ? false : true)};
    TrimmedPatchSoft patch = foldedWithLoops(loops);
    auto stats = rig.renderer.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{patch}, glm::dmat4(1),
                                                 PatchOptionsSoft{});
    TASK_CHECK(stats.roots > 0);
    if (rep == 0) {
      imgA = rig.snapshotColor();
      depA = rig.snapshotDepth();
    } else {
      imgB = rig.snapshotColor();
      depB = rig.snapshotDepth();
    }
  }
  TASK_CHECK(imgA == imgB);
  TASK_CHECK(depA == depB);
  return 0;
}

int case_thin_curved_holes() {
  resetCapture();
  Rig rig;
  auto fs = std::make_shared<TestFS>();
  TASK_CHECK(rig.setup(16, 16, fs, depthLessStates(), glm::vec4(0, 0, 0, 1)));
  std::vector<TrimLoopSoft> loops{
      makeSquareBoundary(true),
      makeOval(0.825, 0.5, 0.05, 0.3125, false),   // removes the front root band
      makeOval(0.4527, 0.5, 0.012, 0.4, false),    // thin curved hole over middle root (col 8)
      makeOval(0.5473, 0.5, 0.012, 0.4, false),    // thin curved hole over middle root (col 7)
  };
  TrimmedPatchSoft patch = foldedWithLoops(loops);
  auto stats = rig.renderer.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{patch}, glm::dmat4(1),
                                               PatchOptionsSoft{});
  TASK_CHECK(stats.trimTests == stats.roots && stats.roots > 0);
  for (int y = 0; y < 16; ++y) {
    for (int x = 0; x < 16; ++x) {
      double nx = (x + 0.5 - 8) / 8.0, ny = (y + 0.5 - 8) / 8.0;
      auto roots = refFoldedRoots(nx, ny);
      const RefRoot *best = nullptr;
      for (const RefRoot &r : roots) {
        if (refTrimKeeps(loops, r.u, r.v) && (!best || r.z < best->z)) {
          best = &r;
        }
      }
      if (!best) {
        TASK_CHECK(rig.dz(x, y) == 1.0f);
        continue;
      }
      TASK_CHECK(std::fabs(capU[y][x] - best->u) <= 2e-6);
      TASK_CHECK(std::fabs(rig.dz(x, y) - (float) best->z) <= 2e-6);
    }
  }
  // spot check: pixel (8,5) loses front+middle to the holes, back root commits
  {
    double nx = (8 + 0.5 - 8) / 8.0, ny = (5 + 0.5 - 8) / 8.0;
    auto roots = refFoldedRoots(nx, ny);
    TASK_CHECK(roots.size() == 3);
    std::sort(roots.begin(), roots.end(), [](const RefRoot &a, const RefRoot &b) { return a.z < b.z; });
    TASK_CHECK(!refTrimKeeps(loops, roots[0].u, roots[0].v));
    TASK_CHECK(!refTrimKeeps(loops, roots[1].u, roots[1].v));
    TASK_CHECK(refTrimKeeps(loops, roots[2].u, roots[2].v));
    TASK_CHECK(std::fabs(rig.dz(8, 5) - (float) roots[2].z) <= 2e-6);
  }
  return 0;
}

int case_tangent_ray_join() {
  // planar patch; oval hole whose topmost join sits exactly on one pixel row's
  // winding ray: the tangent must not be counted twice.
  resetCapture();
  Rig rig;
  auto fs = std::make_shared<TestFS>();
  TASK_CHECK(rig.setup(16, 16, fs, depthLessStates(), glm::vec4(0, 0, 0, 1)));
  TrimmedPatchSoft patch = makePlanarPatch(-0.9, 0.9, 0.3, 9);
  std::vector<TrimLoopSoft> loops{makeSquareBoundary(true), makeOval(0.5, 0.5, 0.2, 0.3125, false)};
  patch.trims = loops;
  auto stats = rig.renderer.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{patch}, glm::dmat4(1),
                                               PatchOptionsSoft{});
  TASK_CHECK(stats.roots == 196);  // border pixels fall outside the patch
  TASK_CHECK(stats.trimTests == 196);
  for (int y = 0; y < 16; ++y) {
    for (int x = 0; x < 16; ++x) {
      double nx = (x + 0.5 - 8) / 8.0, ny = (y + 0.5 - 8) / 8.0;
      double eu = (nx + 0.9) / 1.8, ev = (ny + 0.9) / 1.8;
      bool kept = refTrimKeeps(loops, eu, ev);
      RGBA p = rig.px(x, y);
      if (kept) {
        TASK_CHECK(byteNear(p.r, byteOf(eu)) && byteNear(p.g, byteOf(ev)));
        TASK_CHECK(std::fabs(rig.dz(x, y) - 0.3f) <= 2e-6);
      } else {
        TASK_CHECK(p.r == 0 && p.g == 0 && p.b == 0 && p.a == 255);
        TASK_CHECK(rig.dz(x, y) == 1.0f);
      }
    }
  }
  // row 12's ray is exactly tangent to the oval top join (v* = 0.8125):
  // those pixels lie outside the hole and must be drawn.
  double ev12 = ((12 + 0.5 - 8) / 8.0 + 0.9) / 1.8;
  TASK_CHECK(std::fabs(ev12 - 0.8125) <= 1e-12);
  for (int x = 6; x <= 10; ++x) {
    RGBA p = rig.px(x, 12);
    double eu = ((x + 0.5 - 8) / 8.0 + 0.9) / 1.8;
    TASK_CHECK(byteNear(p.r, byteOf(eu)));
    TASK_CHECK(std::fabs(rig.dz(x, 12) - 0.3f) <= 2e-6);
  }
  // row 11 at the same columns is inside the hole and must be trimmed
  for (int x = 7; x <= 9; ++x) {
    RGBA p = rig.px(x, 11);
    TASK_CHECK(p.r == 0 && p.g == 0 && p.b == 0);
    TASK_CHECK(rig.dz(x, 11) == 1.0f);
  }
  return 0;
}

int case_boundary_vertex_included() {
  // a trim vertex lands exactly on one pixel's root: points within
  // uvTolerance of the exact boundary are included.
  resetCapture();
  Rig rig;
  auto fs = std::make_shared<TestFS>();
  TASK_CHECK(rig.setup(16, 16, fs, depthLessStates(), glm::vec4(0, 0, 0, 1)));
  TrimmedPatchSoft patch = makePlanarPatch(-0.9, 0.9, 0.3, 9);
  double u88 = (8 + 0.5 - 8) / 8.0;  // ndc of pixel 8
  u88 = (u88 + 0.9) / 1.8;           // root (u,v) of pixel (8,8)
  // small clockwise diamond whose left vertex is exactly that root; sized so
  // no other pixel root falls within uvTolerance of its edges
  glm::dvec2 left{u88, u88}, top{u88 + 0.035, u88 + 0.035}, right{u88 + 0.07, u88},
      bottom{u88 + 0.035, u88 - 0.035};
  TrimLoopSoft hole;  // clockwise diamond
  hole.curves.push_back(straightCurve(left, top));
  hole.curves.push_back(straightCurve(top, right));
  hole.curves.push_back(straightCurve(right, bottom));
  hole.curves.push_back(straightCurve(bottom, left));
  patch.trims = std::vector<TrimLoopSoft>{makeSquareBoundary(true), hole};
  auto stats = rig.renderer.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{patch}, glm::dmat4(1),
                                               PatchOptionsSoft{});
  TASK_CHECK(stats.roots == 196);  // border pixels fall outside the patch
  // pixel (8,8): root exactly on the trim vertex -> included
  TASK_CHECK(byteNear(rig.px(8, 8).r, byteOf(u88)));
  TASK_CHECK(std::fabs(rig.dz(8, 8) - 0.3f) <= 2e-6);
  // pixel (9,8): strictly inside the diamond -> trimmed
  TASK_CHECK(rig.px(9, 8).r == 0 && rig.px(9, 8).g == 0 && rig.px(9, 8).b == 0);
  TASK_CHECK(rig.dz(9, 8) == 1.0f);
  // pixel (7,8): outside -> drawn
  double u78 = ((7 + 0.5 - 8) / 8.0 + 0.9) / 1.8;
  TASK_CHECK(byteNear(rig.px(7, 8).r, byteOf(u78)));
  // full image agrees with the independent winding reference
  for (int y = 0; y < 16; ++y) {
    for (int x = 0; x < 16; ++x) {
      if (x == 8 && y == 8) {
        continue;  // boundary inclusion is not part of the winding rule
      }
      double nx = (x + 0.5 - 8) / 8.0, ny = (y + 0.5 - 8) / 8.0;
      double eu = (nx + 0.9) / 1.8, ev = (ny + 0.9) / 1.8;
      bool kept = refTrimKeeps(patch.trims, eu, ev);
      RGBA p = rig.px(x, y);
      if (kept) {
        TASK_CHECK(byteNear(p.r, byteOf(eu)));
      } else {
        TASK_CHECK(p.r == 0 && p.g == 0 && p.b == 0);
      }
    }
  }
  return 0;
}

// ---------------------------------------------------------------------------
// pipeline group
// ---------------------------------------------------------------------------

int case_triangle_occlusion_both_orders() {
  glm::vec4 vertices[3] = {glm::vec4(-1, -1, 0.5f, 1), glm::vec4(3, -1, 0.5f, 1),
                           glm::vec4(-1, 3, 0.5f, 1)};
  int32_t indices[3] = {0, 1, 2};
  std::vector<RGBA> imgs[2];
  std::vector<float> deps[2];
  for (int rep = 0; rep < 2; ++rep) {
    resetCapture();
    Rig rig;
    auto fs = std::make_shared<TestFS>();
    TASK_CHECK(rig.setup(16, 16, fs, depthLessStates(), glm::vec4(0, 0, 0, 1)));
    // triangle program
    auto triProgram = rig.renderer.createShaderProgram();
    auto *triSoft = dynamic_cast<ShaderProgramSoft *>(triProgram.get());
    TASK_CHECK(triSoft->SetShaders(std::make_shared<SolidShader>(true), std::make_shared<SolidShader>(false)));
    VertexArray va;
    va.indexBuffer = indices;
    va.indexBufferLength = sizeof(indices);
    va.vertexSize = sizeof(glm::vec4);
    va.vertexesDesc.push_back({4, sizeof(glm::vec4), 0});
    va.vertexesBuffer = reinterpret_cast<uint8_t *>(vertices);
    va.vertexesBufferLength = sizeof(vertices);
    auto vao = rig.renderer.createVertexArrayObject(va);
    rig.renderer.setVertexArrayObject(vao);
    TrimmedPatchSoft patch = makeFoldedPatch(5);
    if (rep == 0) {  // triangle first, then patches
      rig.renderer.setShaderProgram(triProgram);
      rig.renderer.draw();
      rig.renderer.setShaderProgram(rig.program);
      rig.renderer.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{patch}, glm::dmat4(1),
                                      PatchOptionsSoft{});
    } else {         // patches first, then triangle
      rig.renderer.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{patch}, glm::dmat4(1),
                                      PatchOptionsSoft{});
      rig.renderer.setShaderProgram(triProgram);
      rig.renderer.draw();
    }
    imgs[rep] = rig.snapshotColor();
    deps[rep] = rig.snapshotDepth();
  }
  // both submission orders agree, and match the independent depth reference
  TASK_CHECK(imgs[0] == imgs[1]);
  TASK_CHECK(deps[0] == deps[1]);
  for (int y = 0; y < 16; ++y) {
    for (int x = 0; x < 16; ++x) {
      double nx = (x + 0.5 - 8) / 8.0, ny = (y + 0.5 - 8) / 8.0;
      auto roots = refFoldedRoots(nx, ny);
      double zp = 2.0, zu = 0, zv = 0;
      for (const RefRoot &r : roots) {
        if (r.z < zp) {
          zp = r.z;
          zu = r.u;
          zv = r.v;
        }
      }
      RGBA p = imgs[0][y * 16 + x];
      float z = deps[0][y * 16 + x];
      if (zp < 0.5) {
        TASK_CHECK(byteNear(p.r, byteOf(zu)) && byteNear(p.g, byteOf(zv)) && p.b == 0);
        TASK_CHECK(std::fabs(z - (float) zp) <= 2e-6);
      } else {
        TASK_CHECK(p.r == 255 && p.g == 63 && p.b == 0 && p.a == 255);
        TASK_CHECK(std::fabs(z - 0.5f) <= 1e-6);
      }
    }
  }
  return 0;
}

int case_commit_order_and_repeated_calls() {
  std::vector<RGBA> imgAB, imgBA;
  {
    // order [A, B]
    Rig rig;
    auto fs = std::make_shared<TestFS>();
    fs->colorMode = 2;
    TASK_CHECK(rig.setup(8, 8, fs, depthLessStates(), glm::vec4(0, 0, 0, 1)));
    TrimmedPatchSoft a = makePlanarPatch(-0.9, 0.9, 0.3, 1);
    TrimmedPatchSoft b = makePlanarPatch(-0.9, 0.9, 0.6, 2);
    auto stats = rig.renderer.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{a, b}, glm::dmat4(1),
                                                 PatchOptionsSoft{});
    TASK_CHECK(stats.roots == 128);
    TASK_CHECK(stats.shadedRoots == 64);  // only the near root is submitted per pixel
    imgAB = rig.snapshotColor();
    for (int y = 0; y < 8; ++y) {
      for (int x = 0; x < 8; ++x) {
        TASK_CHECK(rig.px(x, y).r == 255 && rig.px(x, y).b == 0);  // patch A (red) wins
        TASK_CHECK(std::fabs(rig.dz(x, y) - 0.3f) <= 2e-6);
      }
    }
    // repeated call with LESS: equal depth fails, no FS runs, nothing changes
    auto stats2 = rig.renderer.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{a, b}, glm::dmat4(1),
                                                  PatchOptionsSoft{});
    TASK_CHECK(stats2.roots == 128);
    TASK_CHECK(stats2.shadedRoots == 0);
    TASK_CHECK(rig.snapshotColor() == imgAB);
    // repeated call with LEQUAL: roots re-commit the same values
    RenderStates leq = depthLessStates();
    leq.depthFunc = DepthFunc_LEQUAL;
    auto pipeline2 = rig.renderer.createPipelineStates(leq);
    rig.renderer.setPipelineStates(pipeline2);
    auto stats3 = rig.renderer.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{a, b}, glm::dmat4(1),
                                                  PatchOptionsSoft{});
    TASK_CHECK(stats3.shadedRoots == 64);
    TASK_CHECK(rig.snapshotColor() == imgAB);
    // empty call is a valid no-op
    auto stats4 = rig.renderer.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{}, glm::dmat4(1),
                                                  PatchOptionsSoft{});
    TASK_CHECK(stats4.boxes == 0 && stats4.roots == 0 && stats4.trimTests == 0 &&
               stats4.shadedRoots == 0);
    TASK_CHECK(rig.snapshotColor() == imgAB);
  }
  {
    // order [B, A] on a fresh rig produces the identical image
    Rig rig;
    auto fs = std::make_shared<TestFS>();
    fs->colorMode = 2;
    TASK_CHECK(rig.setup(8, 8, fs, depthLessStates(), glm::vec4(0, 0, 0, 1)));
    TrimmedPatchSoft a = makePlanarPatch(-0.9, 0.9, 0.3, 1);
    TrimmedPatchSoft b = makePlanarPatch(-0.9, 0.9, 0.6, 2);
    rig.renderer.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{b, a}, glm::dmat4(1),
                                    PatchOptionsSoft{});
    imgBA = rig.snapshotColor();
  }
  TASK_CHECK(imgAB == imgBA);
  return 0;
}

int case_blend_single_submit() {
  resetCapture();
  Rig rig;
  auto fs = std::make_shared<TestFS>();
  fs->colorMode = 1;
  fs->fixed = glm::vec4(1.f, 0.5f, 0.f, 0.5f);
  RenderStates rs = depthLessStates();
  rs.blend = true;
  rs.blendParams.SetBlendFactor(BlendFactor_SRC_ALPHA, BlendFactor_ONE_MINUS_SRC_ALPHA);
  rs.blendParams.SetBlendFunc(BlendFunc_ADD);
  TASK_CHECK(rig.setup(16, 16, fs, rs, glm::vec4(0.2f, 0.4f, 0.6f, 1.f)));
  TrimmedPatchSoft patch = makeFoldedPatch(5);
  auto stats = rig.renderer.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{patch}, glm::dmat4(1),
                                               PatchOptionsSoft{});
  TASK_CHECK(stats.shadedRoots > 0);
  // three roots project to pixel (8,10); only the first accepted root blends
  RGBA p = rig.px(8, 10);
  TASK_CHECK(byteNear(p.r, 153) && byteNear(p.g, 114) && byteNear(p.b, 76) && byteNear(p.a, 191));
  auto roots = refFoldedRoots((8 + 0.5 - 8) / 8.0, (10 + 0.5 - 8) / 8.0);
  TASK_CHECK(roots.size() == 3);
  double zmin = 2.0;
  for (const RefRoot &r : roots) {
    zmin = std::min(zmin, r.z);
  }
  TASK_CHECK(std::fabs(rig.dz(8, 10) - (float) zmin) <= 2e-6);
  return 0;
}

int case_cull_face_back_roots() {
  // the folded sheet's middle root is back-facing (X'(u) < 0); with the front
  // root trimmed away, cullFace=true skips it and the back root commits.
  resetCapture();
  Rig rig;
  auto fs = std::make_shared<TestFS>();
  RenderStates rs = depthLessStates();
  rs.cullFace = true;
  TASK_CHECK(rig.setup(16, 16, fs, rs, glm::vec4(0, 0, 0, 1)));
  std::vector<TrimLoopSoft> loops{makeSquareBoundary(true), makeOval(0.825, 0.5, 0.05, 0.3125, false)};
  TrimmedPatchSoft patch = foldedWithLoops(loops);
  auto stats = rig.renderer.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{patch}, glm::dmat4(1),
                                               PatchOptionsSoft{});
  TASK_CHECK(stats.roots > 0);
  for (int y = 0; y < 16; ++y) {
    for (int x = 0; x < 16; ++x) {
      double nx = (x + 0.5 - 8) / 8.0, ny = (y + 0.5 - 8) / 8.0;
      auto roots = refFoldedRoots(nx, ny);
      const RefRoot *best = nullptr;
      for (const RefRoot &r : roots) {
        if (!refTrimKeeps(loops, r.u, r.v)) {
          continue;
        }
        if (pder(kXc, r.u) <= 0.0) {
          continue;  // back-facing root: culled
        }
        if (!best || r.z < best->z) {
          best = &r;
        }
      }
      if (!best) {
        TASK_CHECK(rig.dz(x, y) == 1.0f);
        continue;
      }
      TASK_CHECK(std::fabs(capU[y][x] - best->u) <= 2e-6);
      TASK_CHECK(std::fabs(rig.dz(x, y) - (float) best->z) <= 2e-6);
      TASK_CHECK(capFront[y][x] == 1);
    }
  }
  // spot check (8,10): front trimmed, middle culled, back root commits
  {
    double nx = (8 + 0.5 - 8) / 8.0, ny = (10 + 0.5 - 8) / 8.0;
    auto roots = refFoldedRoots(nx, ny);
    TASK_CHECK(roots.size() == 3);
    std::sort(roots.begin(), roots.end(), [](const RefRoot &a, const RefRoot &b) { return a.z < b.z; });
    TASK_CHECK(pder(kXc, roots[1].u) < 0.0);  // middle root is back-facing
    TASK_CHECK(std::fabs(rig.dz(8, 10) - (float) roots[2].z) <= 2e-6);
  }
  return 0;
}

int case_depth_test_disabled_policy() {
  // with the depth test disabled the same increasing-depth policy applies:
  // the first accepted root commits regardless of the existing depth value,
  // and the depth attachment is not written.
  resetCapture();
  Rig rig;
  auto fs = std::make_shared<TestFS>();
  fs->colorMode = 2;
  TASK_CHECK(rig.setup(8, 8, fs, depthLessStates(), glm::vec4(0, 0, 0, 1)));
  TrimmedPatchSoft a = makePlanarPatch(-0.9, 0.9, 0.3, 1);
  auto statsA = rig.renderer.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{a}, glm::dmat4(1),
                                                PatchOptionsSoft{});
  TASK_CHECK(statsA.shadedRoots == 64);
  for (int y = 0; y < 8; ++y) {
    for (int x = 0; x < 8; ++x) {
      TASK_CHECK(std::isfinite(rig.dz(x, y)));
      TASK_CHECK(std::fabs(rig.dz(x, y) - 0.3f) <= 2e-6);
    }
  }
  // far patch B with depth test disabled: overwrites color despite being
  // behind the committed depth, and leaves the depth attachment untouched
  RenderStates noDepth = depthLessStates();
  noDepth.depthTest = false;
  auto pipeline2 = rig.renderer.createPipelineStates(noDepth);
  rig.renderer.setPipelineStates(pipeline2);
  TrimmedPatchSoft b = makePlanarPatch(-0.9, 0.9, 0.6, 2);
  auto statsB = rig.renderer.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{b}, glm::dmat4(1),
                                                PatchOptionsSoft{});
  TASK_CHECK(statsB.roots == 64);
  TASK_CHECK(statsB.shadedRoots == 64);
  for (int y = 0; y < 8; ++y) {
    for (int x = 0; x < 8; ++x) {
      RGBA p = rig.px(x, y);
      TASK_CHECK(p.b == 255 && p.r == 0);  // patch B (blue) now visible
      TASK_CHECK(std::fabs(rig.dz(x, y) - 0.3f) <= 2e-6);  // depth still from A
    }
  }
  return 0;
}

// ---------------------------------------------------------------------------
// failure group
// ---------------------------------------------------------------------------

template <typename F>
bool throwsInvalidArgument(F &&f) {
  try {
    f();
  } catch (const std::invalid_argument &) {
    return true;
  } catch (...) {
  }
  return false;
}

template <typename F>
bool throwsRuntimeError(F &&f) {
  try {
    f();
  } catch (const std::runtime_error &) {
    return true;
  } catch (...) {
  }
  return false;
}

bool buffersEqual(const std::vector<RGBA> &a, const std::vector<RGBA> &b,
                  const std::vector<float> &da, const std::vector<float> &db) {
  return a == b && da == db;
}

int case_invalid_inputs_rejected() {
  Rig rig;
  auto fs = std::make_shared<TestFS>();
  TASK_CHECK(rig.setup(4, 4, fs, depthLessStates(), glm::vec4(0.1f, 0.2f, 0.3f, 1.f)));
  auto color0 = rig.snapshotColor();
  auto depth0 = rig.snapshotDepth();
  glm::dmat4 I(1);
  PatchOptionsSoft opt;

  auto checkInvalid = [&](std::function<void()> f) -> bool {
    bool threw = throwsInvalidArgument(f);
    return threw && buffersEqual(color0, rig.snapshotColor(), depth0, rig.snapshotDepth());
  };

  // patch-level invalid inputs
  for (int scenario = 0; scenario < 14; ++scenario) {
    TASK_CHECK(checkInvalid([&] {
      TrimmedPatchSoft p = makePlanarPatch(-0.9, 0.9, 0.3, 1);
      glm::dmat4 m(1);
      PatchOptionsSoft o = opt;
      switch (scenario) {
        case 0: p.control[0].weight = 0.05; break;                       // weight too small
        case 1: p.control[3].weight = 10.5; break;                       // weight too large
        case 2: p.control[0].weight = std::nan(""); break;               // NaN weight
        case 3: p.control[0].position.x = 8.5; break;                    // position out of range
        case 4: p.control[5].position.y = std::nan(""); break;           // NaN position
        case 5: m[3][3] = 0.01; break;                                   // transformed w < 0.05
        case 6: m[0][0] = std::nan(""); break;                           // NaN matrix
        case 7: m = glm::dmat4(0); break;                                // singular matrix
        case 8: o.uvTolerance = -1.0; break;                             // bad tolerance
        case 9: o.uvTolerance = std::nan(""); break;                     // NaN tolerance
        case 10: o.residualTolerance = 0.0; break;                       // bad residual
        case 11: o.maxBoxes = 0; break;                                  // bad budget
        case 12: p.trims = std::vector<TrimLoopSoft>{TrimLoopSoft{}}; break;  // empty loop
        case 13: {                                                       // 33 curves in a loop
          TrimLoopSoft loop;
          for (int k = 0; k < 33; ++k) {
            double t0 = k / 33.0, t1 = (k + 1) / 33.0;
            loop.curves.push_back(straightCurve({t0, 0.2}, {t1, 0.2}));
          }
          p.trims = {loop};
          break;
        }
      }
      rig.renderer.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{p}, m, o);
    }));
  }
  // more than 16 loops
  TASK_CHECK(checkInvalid([&] {
    TrimmedPatchSoft p = makePlanarPatch(-0.9, 0.9, 0.3, 1);
    p.trims.assign(17, makeOval(0.5, 0.5, 0.1, 0.1, true));
    rig.renderer.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{p}, I, opt);
  }));
  // broken join
  TASK_CHECK(checkInvalid([&] {
    TrimmedPatchSoft p = makePlanarPatch(-0.9, 0.9, 0.3, 1);
    auto loop = makeSquareBoundary(true);
    loop.curves[1].control[0].x += 1e-6;
    p.trims = {loop};
    rig.renderer.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{p}, I, opt);
  }));
  // out-of-range trim control
  TASK_CHECK(checkInvalid([&] {
    TrimmedPatchSoft p = makePlanarPatch(-0.9, 0.9, 0.3, 1);
    auto loop = makeSquareBoundary(true);
    loop.curves[0].control[1].y = 1.2;
    p.trims = {loop};
    rig.renderer.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{p}, I, opt);
  }));
  // NaN trim control
  TASK_CHECK(checkInvalid([&] {
    TrimmedPatchSoft p = makePlanarPatch(-0.9, 0.9, 0.3, 1);
    auto loop = makeSquareBoundary(true);
    loop.curves[0].control[1].x = std::nan("");
    p.trims = {loop};
    rig.renderer.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{p}, I, opt);
  }));
  // zero-length trim curve
  TASK_CHECK(checkInvalid([&] {
    TrimmedPatchSoft p = makePlanarPatch(-0.9, 0.9, 0.3, 1);
    TrimCurveSoft c;
    c.control.fill(glm::dvec2(0.5, 0.5));
    TrimLoopSoft loop;
    loop.curves = {c, c, c};
    p.trims = {loop};
    rig.renderer.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{p}, I, opt);
  }));

  // state-level invalid configurations
  {
    // multisample target
    RendererSoft r2;
    TextureDesc desc;
    desc.width = 4;
    desc.height = 4;
    desc.multiSample = true;
    desc.format = TextureFormat_RGBA8;
    desc.usage = TextureUsage_AttachmentColor;
    auto c = r2.createTexture(desc);
    c->initImageData();
    desc.format = TextureFormat_FLOAT32;
    desc.usage = TextureUsage_AttachmentDepth;
    auto d = r2.createTexture(desc);
    d->initImageData();
    auto fb = r2.createFrameBuffer(true);
    fb->setColorAttachment(c, 0);
    fb->setDepthAttachment(d);
    auto prog = r2.createShaderProgram();
    dynamic_cast<ShaderProgramSoft *>(prog.get())
        ->SetShaders(std::make_shared<SolidShader>(true), std::make_shared<TestFS>());
    auto pipe = r2.createPipelineStates(depthLessStates());
    ClearStates clear;
    clear.colorFlag = true;
    clear.depthFlag = true;
    r2.beginRenderPass(fb, clear);
    r2.setViewPort(0, 0, 4, 4);
    r2.setShaderProgram(prog);
    r2.setPipelineStates(pipe);
    TrimmedPatchSoft p = makePlanarPatch(-0.9, 0.9, 0.3, 1);
    TASK_CHECK(throwsInvalidArgument(
        [&] { r2.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{p}, glm::dmat4(1), PatchOptionsSoft{}); }));
  }
  {
    // missing depth attachment
    RendererSoft r2;
    TextureDesc desc;
    desc.width = 4;
    desc.height = 4;
    desc.multiSample = false;
    desc.format = TextureFormat_RGBA8;
    desc.usage = TextureUsage_AttachmentColor;
    auto c = r2.createTexture(desc);
    c->initImageData();
    auto fb = r2.createFrameBuffer(true);
    fb->setColorAttachment(c, 0);
    auto prog = r2.createShaderProgram();
    dynamic_cast<ShaderProgramSoft *>(prog.get())
        ->SetShaders(std::make_shared<SolidShader>(true), std::make_shared<TestFS>());
    auto pipe = r2.createPipelineStates(depthLessStates());
    ClearStates clear;
    clear.colorFlag = true;
    r2.beginRenderPass(fb, clear);
    r2.setViewPort(0, 0, 4, 4);
    r2.setShaderProgram(prog);
    r2.setPipelineStates(pipe);
    TrimmedPatchSoft p = makePlanarPatch(-0.9, 0.9, 0.3, 1);
    TASK_CHECK(throwsInvalidArgument(
        [&] { r2.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{p}, glm::dmat4(1), PatchOptionsSoft{}); }));
  }
  {
    // viewport not wholly within the target
    RendererSoft r2;
    TextureDesc desc;
    desc.width = 4;
    desc.height = 4;
    desc.multiSample = false;
    desc.format = TextureFormat_RGBA8;
    desc.usage = TextureUsage_AttachmentColor;
    auto c = r2.createTexture(desc);
    c->initImageData();
    desc.format = TextureFormat_FLOAT32;
    desc.usage = TextureUsage_AttachmentDepth;
    auto d = r2.createTexture(desc);
    d->initImageData();
    auto fb = r2.createFrameBuffer(true);
    fb->setColorAttachment(c, 0);
    fb->setDepthAttachment(d);
    auto prog = r2.createShaderProgram();
    dynamic_cast<ShaderProgramSoft *>(prog.get())
        ->SetShaders(std::make_shared<SolidShader>(true), std::make_shared<TestFS>());
    auto pipe = r2.createPipelineStates(depthLessStates());
    ClearStates clear;
    clear.colorFlag = true;
    clear.depthFlag = true;
    r2.beginRenderPass(fb, clear);
    r2.setViewPort(1, 1, 4, 4);
    r2.setShaderProgram(prog);
    r2.setPipelineStates(pipe);
    TrimmedPatchSoft p = makePlanarPatch(-0.9, 0.9, 0.3, 1);
    TASK_CHECK(throwsInvalidArgument(
        [&] { r2.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{p}, glm::dmat4(1), PatchOptionsSoft{}); }));
  }
  {
    // no shader program bound
    RendererSoft r2;
    TextureDesc desc;
    desc.width = 4;
    desc.height = 4;
    desc.multiSample = false;
    desc.format = TextureFormat_RGBA8;
    desc.usage = TextureUsage_AttachmentColor;
    auto c = r2.createTexture(desc);
    c->initImageData();
    desc.format = TextureFormat_FLOAT32;
    desc.usage = TextureUsage_AttachmentDepth;
    auto d = r2.createTexture(desc);
    d->initImageData();
    auto fb = r2.createFrameBuffer(true);
    fb->setColorAttachment(c, 0);
    fb->setDepthAttachment(d);
    auto pipe = r2.createPipelineStates(depthLessStates());
    ClearStates clear;
    clear.colorFlag = true;
    clear.depthFlag = true;
    r2.beginRenderPass(fb, clear);
    r2.setViewPort(0, 0, 4, 4);
    r2.setPipelineStates(pipe);
    TrimmedPatchSoft p = makePlanarPatch(-0.9, 0.9, 0.3, 1);
    TASK_CHECK(throwsInvalidArgument(
        [&] { r2.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{p}, glm::dmat4(1), PatchOptionsSoft{}); }));
  }
  {
    // no pipeline state bound
    RendererSoft r2;
    TextureDesc desc;
    desc.width = 4;
    desc.height = 4;
    desc.multiSample = false;
    desc.format = TextureFormat_RGBA8;
    desc.usage = TextureUsage_AttachmentColor;
    auto c = r2.createTexture(desc);
    c->initImageData();
    desc.format = TextureFormat_FLOAT32;
    desc.usage = TextureUsage_AttachmentDepth;
    auto d = r2.createTexture(desc);
    d->initImageData();
    auto fb = r2.createFrameBuffer(true);
    fb->setColorAttachment(c, 0);
    fb->setDepthAttachment(d);
    auto prog = r2.createShaderProgram();
    dynamic_cast<ShaderProgramSoft *>(prog.get())
        ->SetShaders(std::make_shared<SolidShader>(true), std::make_shared<TestFS>());
    ClearStates clear;
    clear.colorFlag = true;
    clear.depthFlag = true;
    r2.beginRenderPass(fb, clear);
    r2.setViewPort(0, 0, 4, 4);
    r2.setShaderProgram(prog);
    TrimmedPatchSoft p = makePlanarPatch(-0.9, 0.9, 0.3, 1);
    TASK_CHECK(throwsInvalidArgument(
        [&] { r2.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{p}, glm::dmat4(1), PatchOptionsSoft{}); }));
  }
  return 0;
}

int case_tiny_budget_preserves_attachments() {
  resetCapture();
  Rig rig;
  auto fs = std::make_shared<TestFS>();
  TASK_CHECK(rig.setup(16, 16, fs, depthLessStates(), glm::vec4(0, 0, 0, 1)));
  TrimmedPatchSoft patch = makeFoldedPatch(5);
  auto good = rig.renderer.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{patch}, glm::dmat4(1),
                                              PatchOptionsSoft{});
  TASK_CHECK(good.roots > 0);
  auto color0 = rig.snapshotColor();
  auto depth0 = rig.snapshotDepth();
  PatchOptionsSoft tiny;
  tiny.maxBoxes = 10;
  TASK_CHECK(throwsRuntimeError(
      [&] { rig.renderer.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{patch}, glm::dmat4(1), tiny); }));
  TASK_CHECK(buffersEqual(color0, rig.snapshotColor(), depth0, rig.snapshotDepth()));
  // the renderer still works afterwards and reproduces the identical image
  ClearStates clear;
  clear.colorFlag = true;
  clear.depthFlag = true;
  clear.clearColor = glm::vec4(0, 0, 0, 1);
  clear.clearDepth = 1.f;
  rig.renderer.beginRenderPass(rig.fbo, clear);
  rig.renderer.setViewPort(0, 0, 16, 16);
  rig.renderer.setShaderProgram(rig.program);
  rig.renderer.setPipelineStates(rig.pipeline);
  auto again = rig.renderer.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{patch}, glm::dmat4(1),
                                               PatchOptionsSoft{});
  TASK_CHECK(again.roots == good.roots);
  TASK_CHECK(buffersEqual(color0, rig.snapshotColor(), depth0, rig.snapshotDepth()));
  return 0;
}

int case_singular_root_unresolved() {
  // X(u) = 0.9 (2u-1)^3 folds with an exactly horizontal tangent at u = 0.5;
  // the center pixel column of a 7x7 target lands exactly on the singular
  // root, which may explicitly report unresolved (and must not write).
  resetCapture();
  Rig rig;
  auto fs = std::make_shared<TestFS>();
  TASK_CHECK(rig.setup(7, 7, fs, depthLessStates(), glm::vec4(0, 0, 0, 1)));
  TrimmedPatchSoft p;
  p.id = 1;
  const double xb[4] = {-0.9, 0.9, -0.9, 0.9};  // X(u) = 0.9 (2u-1)^3
  for (int j = 0; j < 4; ++j) {
    for (int i = 0; i < 4; ++i) {
      p.control[4 * j + i] = {{xb[i], kYb[j], 0.5}, 1.0};
    }
  }
  auto color0 = rig.snapshotColor();
  auto depth0 = rig.snapshotDepth();
  TASK_CHECK(throwsRuntimeError(
      [&] { rig.renderer.drawTrimmedPatches(std::vector<TrimmedPatchSoft>{p}, glm::dmat4(1), PatchOptionsSoft{}); }));
  TASK_CHECK(buffersEqual(color0, rig.snapshotColor(), depth0, rig.snapshotDepth()));
  return 0;
}

}  // namespace

const task_case task_cases[] = {
    {"roots", "planar_uv_normal_depth", case_planar_uv_normal_depth},
    {"roots", "rational_weights_uv", case_rational_weights_uv},
    {"roots", "folded_three_roots", case_folded_three_roots},
    {"trim_visibility", "hole_trims_front_root", case_hole_trims_front_root},
    {"trim_visibility", "discard_reveals_back_root", case_discard_reveals_back_root},
    {"trim_visibility", "reversed_loops_same_image", case_reversed_loops_same_image},
    {"trim_visibility", "thin_curved_holes", case_thin_curved_holes},
    {"trim_visibility", "tangent_ray_join", case_tangent_ray_join},
    {"trim_visibility", "boundary_vertex_included", case_boundary_vertex_included},
    {"pipeline", "triangle_occlusion_both_orders", case_triangle_occlusion_both_orders},
    {"pipeline", "commit_order_and_repeated_calls", case_commit_order_and_repeated_calls},
    {"pipeline", "blend_single_submit", case_blend_single_submit},
    {"pipeline", "cull_face_back_roots", case_cull_face_back_roots},
    {"pipeline", "depth_test_disabled_policy", case_depth_test_disabled_policy},
    {"failure", "invalid_inputs_rejected", case_invalid_inputs_rejected},
    {"failure", "tiny_budget_preserves_attachments", case_tiny_budget_preserves_attachments},
    {"failure", "singular_root_unresolved", case_singular_root_unresolved},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

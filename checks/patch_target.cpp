/*
 * Trimmed rational Bezier patch target tests.
 *
 * Groups: roots, trim_visibility, pipeline, failure.
 * All expectations are computed by an independent reference implementation that
 * evaluates the contract's surface/curve formulas directly (see refSurface /
 * refSolve1D / refCurveDist); nothing below calls into the production solver.
 * Numerical convergence evidence (back-substitution residuals <= 1e-9, root
 * separation >= 1e-4, projected Jacobian |det| >= 1e-6) is asserted inside
 * solveSheets() and surfaced through TASK_CHECK at the call sites.
 */

#include "task_support/check.h"
#include "task_support/scene_fixture.h"
#include "Render/Software/TrimmedPatchSoft.h"
#include "Render/Software/TextureSoft.h"
#include "Render/Software/ShaderProgramSoft.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <vector>

using namespace SoftGL;

namespace {

// ---------------------------------------------------------------------------
// helpers
// ---------------------------------------------------------------------------
int expectByte(float c) {
  c = glm::clamp(c, 0.f, 1.f);
  return (int) (c * 255.f);  // truncating conversion, same as the renderer
}

template <typename E, typename F>
bool throwsAs(F &&f) {
  try {
    f();
  } catch (const E &) {
    return true;
  } catch (...) {
  }
  return false;
}

// ndc coordinate of a pixel center under a square viewport of the given size
double ndcOf(int p, int vpSize) {
  return ((double) p + 0.5 - vpSize * 0.5) / (vpSize * 0.5);
}

// ---------------------------------------------------------------------------
// renderer harness
// ---------------------------------------------------------------------------
struct Target {
  RendererSoft renderer;
  std::shared_ptr<Texture> colorTex;
  std::shared_ptr<Texture> depthTex;
  std::shared_ptr<FrameBuffer> fbo;
  int w, h;

  Target(int w_, int h_, bool ms = false, bool withColor = true, bool withDepth = true)
      : w(w_), h(h_) {
    if (withColor) {
      TextureDesc d;
      d.width = w;
      d.height = h;
      d.multiSample = ms;
      d.format = TextureFormat_RGBA8;
      d.usage = TextureUsage_AttachmentColor;
      colorTex = renderer.createTexture(d);
      colorTex->initImageData();
    }
    if (withDepth) {
      TextureDesc d;
      d.width = w;
      d.height = h;
      d.multiSample = ms;
      d.format = TextureFormat_FLOAT32;
      d.usage = TextureUsage_AttachmentDepth;
      depthTex = renderer.createTexture(d);
      depthTex->initImageData();
    }
    fbo = renderer.createFrameBuffer(true);
    if (colorTex) fbo->setColorAttachment(colorTex, 0);
    if (depthTex) fbo->setDepthAttachment(depthTex);
  }

  void begin(const glm::vec4 &clearColor = glm::vec4(0, 0, 0, 1), float clearDepth = 1.0f) {
    ClearStates c;
    c.colorFlag = true;
    c.depthFlag = true;
    c.clearColor = clearColor;
    c.clearDepth = clearDepth;
    renderer.beginRenderPass(fbo, c);
  }

  void bind(std::shared_ptr<ShaderProgram> &prog, std::shared_ptr<PipelineStates> &pipe,
            int x, int y, int vw, int vh) {
    renderer.setViewPort(x, y, vw, vh);
    renderer.setShaderProgram(prog);
    renderer.setPipelineStates(pipe);
  }

  RGBA pixel(int x, int y) const {
    return *dynamic_cast<TextureSoft<RGBA> *>(colorTex.get())->getImage().getBuffer(0)->buffer->get(x, y);
  }

  float depthAt(int x, int y) const {
    return *dynamic_cast<TextureSoft<float> *>(depthTex.get())->getImage().getBuffer(0)->buffer->get(x, y);
  }

  std::vector<RGBA> snapshotColor() const {
    std::vector<RGBA> out((size_t) w * h);
    for (int y = 0; y < h; y++) {
      for (int x = 0; x < w; x++) out[(size_t) y * w + x] = pixel(x, y);
    }
    return out;
  }

  std::vector<float> snapshotDepth() const {
    std::vector<float> out((size_t) w * h);
    for (int y = 0; y < h; y++) {
      for (int x = 0; x < w; x++) out[(size_t) y * w + x] = depthAt(x, y);
    }
    return out;
  }
};

std::shared_ptr<PipelineStates> makePipeline(RendererSoft &r, bool depthTest = true,
                                             DepthFunction func = DepthFunc_LESS,
                                             bool cullFace = false, bool blend = false,
                                             bool depthMask = true) {
  RenderStates rs;
  rs.depthTest = depthTest;
  rs.depthFunc = func;
  rs.cullFace = cullFace;
  rs.blend = blend;
  rs.depthMask = depthMask;
  if (blend) {
    rs.blendParams.SetBlendFactor(BlendFactor_SRC_ALPHA, BlendFactor_ONE_MINUS_SRC_ALPHA);
  }
  return r.createPipelineStates(rs);
}

// fragment shader used by the patch tests; reads only the patch builtins
class TestFS : public ShaderSoft {
 public:
  enum Mode { UV = 0, NORMAL = 1, ID = 2, FACING = 3, FIXED = 4 };

  Mode mode = UV;
  double discardBelowU = -1.0;  // discard roots with PatchCoord.u below this (<0: disabled)
  glm::vec4 fixed = glm::vec4(1.f);

  explicit TestFS(Mode m = UV) : mode(m) {}

  void shaderMain() override {
    if (discardBelowU >= 0.0 && gl->PatchCoord.x < (float) discardBelowU) {
      gl->discard = true;
      return;
    }
    switch (mode) {
      case UV:
        gl->FragColor = glm::vec4(gl->PatchCoord.x, gl->PatchCoord.y, 0.f, 1.f);
        break;
      case NORMAL: {
        glm::vec3 n = gl->PatchNormal * 0.5f + 0.5f;
        gl->FragColor = glm::vec4(n, 1.f);
        break;
      }
      case ID:
        gl->FragColor = glm::vec4((float) (gl->PatchId & 0xff) / 255.f, 0.f, 0.f, 1.f);
        break;
      case FACING:
        gl->FragColor = gl->FrontFacing ? glm::vec4(1, 0, 0, 1) : glm::vec4(0, 0, 1, 1);
        break;
      case FIXED:
        gl->FragColor = fixed;
        break;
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

std::shared_ptr<ShaderProgram> makeProgram(RendererSoft &r, const std::shared_ptr<ShaderSoft> &fs) {
  auto prog = r.createShaderProgram();
  auto *soft = dynamic_cast<ShaderProgramSoft *>(prog.get());
  if (!soft->SetShaders(std::make_shared<SolidShader>(true), fs)) return nullptr;
  return prog;
}

// ---------------------------------------------------------------------------
// independent reference math (contract formulas evaluated directly)
// ---------------------------------------------------------------------------
void refBasis(double t, double b[4]) {
  double s = 1.0 - t;
  b[0] = s * s * s;
  b[1] = 3.0 * t * s * s;
  b[2] = 3.0 * t * t * s;
  b[3] = t * t * t;
}

void refBasisDeriv(double t, double d[4]) {
  double s = 1.0 - t;
  d[0] = -3.0 * s * s;
  d[1] = 3.0 * s * s - 6.0 * t * s;
  d[2] = 6.0 * t * s - 3.0 * t * t;
  d[3] = 3.0 * t * t;
}

// S(u,v) = sum B_i^3(u) B_j^3(v) w_ij P_ij / sum B_i^3(u) B_j^3(v) w_ij
glm::dvec3 refSurface(const TrimmedPatchSoft &p, double u, double v,
                      glm::dvec3 *su, glm::dvec3 *sv) {
  double bu[4], bv[4], dbu[4], dbv[4];
  refBasis(u, bu);
  refBasis(v, bv);
  refBasisDeriv(u, dbu);
  refBasisDeriv(v, dbv);
  glm::dvec3 P(0.0), Pu(0.0), Pv(0.0);
  double W = 0.0, Wu = 0.0, Wv = 0.0;
  for (int j = 0; j < 4; j++) {
    for (int i = 0; i < 4; i++) {
      const PatchControlSoft &c = p.control[4 * j + i];
      double b = bu[i] * bv[j] * c.weight;
      P += b * c.position;
      W += b;
      double du = dbu[i] * bv[j] * c.weight;
      Pu += du * c.position;
      Wu += du;
      double dv = bu[i] * dbv[j] * c.weight;
      Pv += dv * c.position;
      Wv += dv;
    }
  }
  if (su) *su = (Pu * W - P * Wu) / (W * W);
  if (sv) *sv = (Pv * W - P * Wv) / (W * W);
  return P / W;
}

// all roots of sum B_i^3(t) w_i (vals_i - target) = 0 on [0,1]; dense
// bracketing + bisection + Newton polish; ok=false on any convergence problem
std::vector<double> refSolve1D(const double w[4], const double vals[4], double target, bool &ok) {
  double c[4];
  for (int i = 0; i < 4; i++) c[i] = w[i] * (vals[i] - target);
  auto f = [&](double t) {
    double b[4];
    refBasis(t, b);
    return b[0] * c[0] + b[1] * c[1] + b[2] * c[2] + b[3] * c[3];
  };
  std::vector<double> roots;
  const int N = 16384;
  double pt = 0.0, pf = f(0.0);
  for (int k = 1; k <= N; k++) {
    double t = (double) k / N;
    double ft = f(t);
    if ((pf < 0.0) != (ft < 0.0)) {
      double a = pt, b = t, fa = pf;
      for (int it = 0; it < 200; it++) {
        double m = 0.5 * (a + b);
        double fm = f(m);
        if ((fm < 0.0) == (fa < 0.0)) {
          a = m;
          fa = fm;
        } else {
          b = m;
        }
      }
      roots.push_back(0.5 * (a + b));
    }
    pt = t;
    pf = ft;
  }
  std::vector<double> good;
  for (double t : roots) {
    for (int it = 0; it < 30; it++) {
      double b[4], d[4];
      refBasis(t, b);
      refBasisDeriv(t, d);
      double fv = b[0] * c[0] + b[1] * c[1] + b[2] * c[2] + b[3] * c[3];
      double df = d[0] * c[0] + d[1] * c[1] + d[2] * c[2] + d[3] * c[3];
      if (df == 0.0) break;
      t -= fv / df;
    }
    double b[4];
    refBasis(t, b);
    double res = b[0] * c[0] + b[1] * c[1] + b[2] * c[2] + b[3] * c[3];
    if (std::fabs(res) > 1e-10 || t < -1e-12 || t > 1.0 + 1e-12) {
      ok = false;
      continue;
    }
    if (t < 0.0) t = 0.0;
    if (t > 1.0) t = 1.0;
    bool dup = false;
    for (double g : good) {
      if (std::fabs(g - t) <= 1e-9) {
        dup = true;
        break;
      }
    }
    if (!dup) good.push_back(t);
  }
  std::sort(good.begin(), good.end());
  return good;
}

glm::dvec2 refCurvePoint(const TrimCurveSoft &cv, double t) {
  double b[4];
  refBasis(t, b);
  glm::dvec2 p(0.0);
  for (int i = 0; i < 4; i++) p += b[i] * cv.control[i];
  return p;
}

// independent point-to-trim-curve distance (dense scan + golden section)
double refCurveDist(const TrimLoopSoft &loop, const glm::dvec2 &p) {
  double best = 1e300;
  for (const auto &cv : loop.curves) {
    const int N = 4096;
    double bestT = 0.0, bestD = 1e300;
    for (int k = 0; k <= N; k++) {
      double t = (double) k / N;
      double d = glm::length(refCurvePoint(cv, t) - p);
      if (d < bestD) {
        bestD = d;
        bestT = t;
      }
    }
    double a = std::max(0.0, bestT - 1.0 / N);
    double b = std::min(1.0, bestT + 1.0 / N);
    for (int it = 0; it < 200; it++) {
      double m1 = a + 0.3819660112501051 * (b - a);
      double m2 = a + 0.6180339887498949 * (b - a);
      double d1 = glm::length(refCurvePoint(cv, m1) - p);
      double d2 = glm::length(refCurvePoint(cv, m2) - p);
      if (d1 < d2) b = m2;
      else a = m1;
    }
    best = std::min(best, glm::length(refCurvePoint(cv, 0.5 * (a + b)) - p));
  }
  return best;
}

// ---------------------------------------------------------------------------
// fixtures
// ---------------------------------------------------------------------------
namespace foldcfg {
const double xa[4] = {-0.9, 2.7, -2.7, 0.9};
const double ya[4] = {-0.9, -0.3, 0.3, 0.9};
const double za[4] = {0.2, 0.4, 0.6, 0.8};
const double wa[4] = {1, 2, 2, 1};
const double wb[4] = {1, 0.5, 2, 1};
}  // namespace foldcfg

// separable folded patch: control[4j+i] = (x_i, y_j, z_i), weight = a_i*b_j;
// x(u) folds back so a range of ndc X targets has three u roots
TrimmedPatchSoft makeFoldPatch(uint64_t id) {
  TrimmedPatchSoft p;
  p.id = id;
  for (int j = 0; j < 4; j++) {
    for (int i = 0; i < 4; i++) {
      p.control[4 * j + i] = {{foldcfg::xa[i], foldcfg::ya[j], foldcfg::za[i]},
                              foldcfg::wa[i] * foldcfg::wb[j]};
    }
  }
  return p;
}

struct PlaneCfg {
  double x0 = -0.95, x1 = 0.95;
  double y0 = -0.95, y1 = 0.95;
  double z0 = 0.25, z1 = 0.55;  // z varies linearly with the x control row
  bool rational = true;
};

TrimmedPatchSoft makePlane(uint64_t id, const PlaneCfg &cfg) {
  TrimmedPatchSoft p;
  p.id = id;
  for (int j = 0; j < 4; j++) {
    for (int i = 0; i < 4; i++) {
      double fx = i / 3.0, fy = j / 3.0;
      double x = cfg.x0 + (cfg.x1 - cfg.x0) * fx;
      double y = cfg.y0 + (cfg.y1 - cfg.y0) * fy;
      double z = cfg.z0 + (cfg.z1 - cfg.z0) * fx;
      double w = cfg.rational ? foldcfg::wa[i] * foldcfg::wb[j] : 1.0;
      p.control[4 * j + i] = {{x, y, z}, w};
    }
  }
  return p;
}

TrimCurveSoft makeSeg(const glm::dvec2 &p0, const glm::dvec2 &p1,
                      const glm::dvec2 &p2, const glm::dvec2 &p3) {
  TrimCurveSoft c;
  c.control = {p0, p1, p2, p3};
  return c;
}

// 4-segment cubic Bezier approximation of an axis aligned ellipse
TrimLoopSoft makeEllipseLoop(double cu, double cv, double ru, double rv, bool ccw) {
  const double k = 0.5522847498307936;
  double ku = k * ru, kv = k * rv;
  TrimLoopSoft loop;
  loop.curves.push_back(makeSeg({cu + ru, cv}, {cu + ru, cv + kv}, {cu + ku, cv + rv}, {cu, cv + rv}));
  loop.curves.push_back(makeSeg({cu, cv + rv}, {cu - ku, cv + rv}, {cu - ru, cv + kv}, {cu - ru, cv}));
  loop.curves.push_back(makeSeg({cu - ru, cv}, {cu - ru, cv - kv}, {cu - ku, cv - rv}, {cu, cv - rv}));
  loop.curves.push_back(makeSeg({cu, cv - rv}, {cu + ku, cv - rv}, {cu + ru, cv - kv}, {cu + ru, cv}));
  if (!ccw) {
    for (auto &c : loop.curves) std::reverse(c.control.begin(), c.control.end());
    std::reverse(loop.curves.begin(), loop.curves.end());
  }
  return loop;
}

// unit square loop, straight edges as cubic Beziers
TrimLoopSoft makeSquareLoop(double lo, double hi, bool ccw) {
  auto edge = [](const glm::dvec2 &a, const glm::dvec2 &b) {
    return makeSeg(a, a + (b - a) / 3.0, a + 2.0 * (b - a) / 3.0, b);
  };
  TrimLoopSoft loop;
  loop.curves.push_back(edge({lo, lo}, {hi, lo}));
  loop.curves.push_back(edge({hi, lo}, {hi, hi}));
  loop.curves.push_back(edge({hi, hi}, {lo, hi}));
  loop.curves.push_back(edge({lo, hi}, {lo, lo}));
  if (!ccw) {
    for (auto &c : loop.curves) std::reverse(c.control.begin(), c.control.end());
    std::reverse(loop.curves.begin(), loop.curves.end());
  }
  return loop;
}

double ellipseImplicit(double u, double v, double cu, double cv, double ru, double rv) {
  double du = (u - cu) / ru;
  double dv = (v - cv) / rv;
  return du * du + dv * dv;
}

// ---------------------------------------------------------------------------
// separable fixture reference solver
// ---------------------------------------------------------------------------
struct Sheet {
  double u, v, z;
  bool front;
  glm::dvec3 normal;
};

// Solves one pixel of a separable fixture (x depends on i, y on j, z on i,
// weight rank-1). Returns false on any convergence/structure problem; this is
// the numerical evidence that the fixture satisfies the contract's regular
// root guarantees (separation >= 1e-4, projected Jacobian bounded away from 0,
// back-substitution residual <= 1e-9).
bool solveSheets(const TrimmedPatchSoft &p, double X, double Y,
                 std::vector<Sheet> &sheets) {
  sheets.clear();
  double w00 = p.control[0].weight;
  if (!(w00 > 0.0)) return false;
  double aw[4], bw[4], xs[4], ys[4], zs[4];
  for (int i = 0; i < 4; i++) {
    aw[i] = p.control[i].weight / w00;
    bw[i] = p.control[4 * i].weight / w00;
    xs[i] = p.control[i].position.x;
    ys[i] = p.control[4 * i].position.y;
    zs[i] = p.control[i].position.z;
  }
  for (int j = 0; j < 4; j++) {
    for (int i = 0; i < 4; i++) {
      const PatchControlSoft &c = p.control[4 * j + i];
      if (c.position.x != xs[i] || c.position.y != ys[j] || c.position.z != zs[i]) return false;
      if (std::fabs(c.weight - aw[i] * bw[j] * w00) > 1e-12 * w00) return false;
    }
  }
  bool ok = true;
  std::vector<double> us = refSolve1D(aw, xs, X, ok);
  std::vector<double> vs = refSolve1D(bw, ys, Y, ok);
  if (!ok) return false;
  if (vs.size() > 1) return false;  // fixtures are monotone in v
  if (vs.empty()) return true;
  double v = vs[0];
  for (double u : us) {
    glm::dvec3 su, sv;
    glm::dvec3 s = refSurface(p, u, v, &su, &sv);
    // independent back-substitution evidence
    if (std::fabs(s.x - X) > 1e-9 || std::fabs(s.y - Y) > 1e-9) return false;
    glm::dvec3 n = glm::cross(su, sv);
    double nl = glm::length(n);
    if (!(nl > 0.0)) return false;
    n /= nl;
    double det = su.x * sv.y - su.y * sv.x;  // projected screen Jacobian (identity transform)
    if (std::fabs(det) < 1e-6) return false;  // conditioning evidence
    if (s.z < 0.0 || s.z > 1.0) continue;     // z clip, mirrors the renderer
    sheets.push_back({u, v, s.z, det > 0.0, n});
  }
  std::sort(sheets.begin(), sheets.end(), [](const Sheet &a, const Sheet &b) { return a.z < b.z; });
  for (size_t k = 1; k < sheets.size(); k++) {
    if (std::fabs(sheets[k].u - sheets[k - 1].u) < 1e-4) return false;  // separation evidence
  }
  return true;
}

// expected per-pixel outcome under: trim removal, then depth order, optional
// back-face cull, shader discard of u < discardBelowU, first survivor commits
struct Expected {
  bool hasCommit = false;
  Sheet committed{};
  uint64_t roots = 0;
  uint64_t shaded = 0;
};

Expected simulate(const std::vector<Sheet> &sheets, const std::vector<bool> &trimmed,
                  double discardBelowU, bool cullBack) {
  Expected e;
  e.roots = sheets.size();
  for (size_t k = 0; k < sheets.size(); k++) {
    if (trimmed[k]) continue;
    if (cullBack && !sheets[k].front) continue;
    e.shaded++;
    if (discardBelowU < 0.0 || sheets[k].u >= discardBelowU) {
      e.hasCommit = true;
      e.committed = sheets[k];
      break;
    }
  }
  return e;
}

bool checkCommitted(const Target &t, int px, int py, const Sheet &s) {
  RGBA got = t.pixel(px, py);
  if (std::abs(got.r - expectByte((float) s.u)) > 1) return false;
  if (std::abs(got.g - expectByte((float) s.v)) > 1) return false;
  if (got.b != 0 || got.a != 255) return false;
  float z = t.depthAt(px, py);
  if (!std::isfinite(z)) return false;  // test finite values before comparing
  if (std::fabs(z - (float) s.z) > 2e-6) return false;
  return true;
}

bool checkCleared(const Target &t, int px, int py) {
  RGBA got = t.pixel(px, py);
  return got.r == 0 && got.g == 0 && got.b == 0 && got.a == 255 && t.depthAt(px, py) == 1.0f;
}

// ---------------------------------------------------------------------------
// roots group
// ---------------------------------------------------------------------------
int roots_planar_analytic() {
  Target t(8, 8);
  TrimmedPatchSoft patch = makePlane(202, PlaneCfg{});
  glm::dmat4 M(1.0);

  // UV + depth render
  t.begin();
  auto progUV = makeProgram(t.renderer, std::make_shared<TestFS>(TestFS::UV));
  auto pipe = makePipeline(t.renderer);
  t.bind(progUV, pipe, 0, 0, 8, 8);
  PatchDrawStatsSoft stats = t.renderer.drawTrimmedPatches({patch}, M, {});
  TASK_CHECK(stats.roots == 64);
  TASK_CHECK(stats.trimTests == 0);
  TASK_CHECK(stats.shadedRoots == 64);
  TASK_CHECK(stats.boxes > 0 && stats.boxes <= 200000);
  for (int py = 0; py < 8; py++) {
    for (int px = 0; px < 8; px++) {
      double X = ndcOf(px, 8), Y = ndcOf(py, 8);
      std::vector<Sheet> sheets;
      TASK_CHECK(solveSheets(patch, X, Y, sheets));
      TASK_CHECK(sheets.size() == 1);
      const Sheet &s = sheets[0];
      TASK_CHECK(checkCommitted(t, px, py, s));
      // analytic plane: z = 0.25 + (0.3/1.9) * (x + 0.95)
      double zAnalytic = 0.25 + (0.3 / 1.9) * (X + 0.95);
      TASK_CHECK(std::fabs(s.z - zAnalytic) <= 1e-9);
    }
  }

  // normal render; analytic plane normal is constant
  glm::dvec3 nAnalytic = glm::normalize(glm::dvec3(-0.3 / 1.9, 0.0, 1.0));
  t.begin();
  auto progN = makeProgram(t.renderer, std::make_shared<TestFS>(TestFS::NORMAL));
  t.bind(progN, pipe, 0, 0, 8, 8);
  t.renderer.drawTrimmedPatches({patch}, M, {});
  for (int py = 0; py < 8; py++) {
    for (int px = 0; px < 8; px++) {
      std::vector<Sheet> sheets;
      TASK_CHECK(solveSheets(patch, ndcOf(px, 8), ndcOf(py, 8), sheets));
      TASK_CHECK(sheets.size() == 1);
      // reference normal agrees with the analytic plane normal
      TASK_CHECK(glm::length(sheets[0].normal - nAnalytic) <= 1e-9);
      RGBA got = t.pixel(px, py);
      TASK_CHECK(std::abs(got.r - expectByte((float) (nAnalytic.x * 0.5 + 0.5))) <= 1);
      TASK_CHECK(std::abs(got.g - expectByte((float) (nAnalytic.y * 0.5 + 0.5))) <= 1);
      TASK_CHECK(std::abs(got.b - expectByte((float) (nAnalytic.z * 0.5 + 0.5))) <= 1);
      TASK_CHECK(got.a == 255);
    }
  }

  // id render
  t.begin();
  auto progId = makeProgram(t.renderer, std::make_shared<TestFS>(TestFS::ID));
  t.bind(progId, pipe, 0, 0, 8, 8);
  t.renderer.drawTrimmedPatches({patch}, M, {});
  int idByte = expectByte((float) (202 & 0xff) / 255.f);
  for (int py = 0; py < 8; py++) {
    for (int px = 0; px < 8; px++) {
      RGBA got = t.pixel(px, py);
      TASK_CHECK(got.r == idByte && got.g == 0 && got.b == 0 && got.a == 255);
    }
  }

  // facing render: the plane is front facing everywhere
  t.begin();
  auto progF = makeProgram(t.renderer, std::make_shared<TestFS>(TestFS::FACING));
  t.bind(progF, pipe, 0, 0, 8, 8);
  t.renderer.drawTrimmedPatches({patch}, M, {});
  for (int py = 0; py < 8; py++) {
    for (int px = 0; px < 8; px++) {
      RGBA got = t.pixel(px, py);
      TASK_CHECK(got.r == 255 && got.g == 0 && got.b == 0 && got.a == 255);
    }
  }
  return 0;
}

int roots_fold_three_roots() {
  Target t(16, 16);
  TrimmedPatchSoft patch = makeFoldPatch(7);
  glm::dmat4 M(1.0);
  t.begin();
  auto prog = makeProgram(t.renderer, std::make_shared<TestFS>(TestFS::UV));
  auto pipe = makePipeline(t.renderer);
  t.bind(prog, pipe, 0, 0, 16, 16);
  PatchDrawStatsSoft stats = t.renderer.drawTrimmedPatches({patch}, M, {});

  uint64_t refRoots = 0, refPixels = 0;
  for (int py = 0; py < 16; py++) {
    for (int px = 0; px < 16; px++) {
      std::vector<Sheet> sheets;
      TASK_CHECK(solveSheets(patch, ndcOf(px, 16), ndcOf(py, 16), sheets));
      refRoots += sheets.size();
      if (sheets.empty()) {
        TASK_CHECK(checkCleared(t, px, py));
        continue;
      }
      refPixels++;
      const Sheet &s = sheets[0];  // nearest sheet commits
      TASK_CHECK(s.front);         // nearest fold sheet is front facing
      TASK_CHECK(checkCommitted(t, px, py, s));
    }
  }
  TASK_CHECK(stats.roots == refRoots);
  TASK_CHECK(stats.trimTests == 0);
  TASK_CHECK(stats.shadedRoots == refPixels);  // nearest root commits immediately
  TASK_CHECK(stats.boxes > 0 && stats.boxes <= 200000);
  return 0;
}

int roots_fold_discard_reveals() {
  Target t(16, 16);
  TrimmedPatchSoft patch = makeFoldPatch(7);
  glm::dmat4 M(1.0);
  t.begin();
  auto fs = std::make_shared<TestFS>(TestFS::UV);
  fs->discardBelowU = 0.7;
  auto prog = makeProgram(t.renderer, fs);
  auto pipe = makePipeline(t.renderer);
  t.bind(prog, pipe, 0, 0, 16, 16);
  PatchDrawStatsSoft stats = t.renderer.drawTrimmedPatches({patch}, M, {});

  uint64_t refRoots = 0, refShaded = 0;
  for (int py = 0; py < 16; py++) {
    for (int px = 0; px < 16; px++) {
      std::vector<Sheet> sheets;
      TASK_CHECK(solveSheets(patch, ndcOf(px, 16), ndcOf(py, 16), sheets));
      Expected e = simulate(sheets, std::vector<bool>(sheets.size(), false), 0.7, false);
      refRoots += e.roots;
      refShaded += e.shaded;
      if (!e.hasCommit) {
        TASK_CHECK(checkCleared(t, px, py));
      } else {
        TASK_CHECK(checkCommitted(t, px, py, e.committed));
        TASK_CHECK(e.committed.u >= 0.7);  // a nearer root was discarded first
      }
    }
  }
  TASK_CHECK(stats.roots == refRoots);
  TASK_CHECK(stats.shadedRoots == refShaded);
  return 0;
}

// ---------------------------------------------------------------------------
// trim_visibility group
// ---------------------------------------------------------------------------
int trim_hole_discard_third_root() {
  Target t(16, 16);
  TrimmedPatchSoft patch = makeFoldPatch(7);
  patch.trims.push_back(makeSquareLoop(0.0, 1.0, true));            // outer, CCW
  patch.trims.push_back(makeEllipseLoop(0.05, 0.45, 0.05, 0.25, false));  // hole, CW
  glm::dmat4 M(1.0);
  t.begin();
  auto fs = std::make_shared<TestFS>(TestFS::UV);
  fs->discardBelowU = 0.7;
  auto prog = makeProgram(t.renderer, fs);
  auto pipe = makePipeline(t.renderer);
  t.bind(prog, pipe, 0, 0, 16, 16);
  PatchDrawStatsSoft stats = t.renderer.drawTrimmedPatches({patch}, M, {});

  uint64_t refRoots = 0, refShaded = 0;
  for (int py = 0; py < 16; py++) {
    for (int px = 0; px < 16; px++) {
      std::vector<Sheet> sheets;
      TASK_CHECK(solveSheets(patch, ndcOf(px, 16), ndcOf(py, 16), sheets));
      std::vector<bool> trimmed(sheets.size(), false);
      for (size_t k = 0; k < sheets.size(); k++) {
        double imp = ellipseImplicit(sheets[k].u, sheets[k].v, 0.05, 0.45, 0.05, 0.25);
        TASK_CHECK(std::fabs(imp - 1.0) >= 0.01);  // decisive margin vs the approximating curve
        trimmed[k] = imp < 1.0;
      }
      // the scenario: for the central band the front sheet sits inside the curved hole
      if (px >= 4 && px <= 9 && py >= 5 && py <= 10) {
        TASK_CHECK(sheets.size() == 3);
        TASK_CHECK(trimmed[0]);        // front root inside the hole
        TASK_CHECK(!trimmed[1] && !trimmed[2]);
      }
      Expected e = simulate(sheets, trimmed, 0.7, false);
      refRoots += e.roots;
      refShaded += e.shaded;
      if (!e.hasCommit) {
        TASK_CHECK(checkCleared(t, px, py));
      } else {
        TASK_CHECK(checkCommitted(t, px, py, e.committed));
      }
    }
  }
  TASK_CHECK(stats.roots == refRoots);
  TASK_CHECK(stats.trimTests == refRoots);
  TASK_CHECK(stats.shadedRoots == refShaded);
  TASK_CHECK(stats.boxes > 0 && stats.boxes <= 200000);
  return 0;
}

int trim_reversed_loops_identical() {
  glm::dmat4 M(1.0);
  std::vector<RGBA> img[2];
  std::vector<float> dep[2];
  PatchDrawStatsSoft stats[2];
  for (int rep = 0; rep < 2; rep++) {
    Target t(16, 16);
    TrimmedPatchSoft patch = makeFoldPatch(7);
    // rep == 0: outer CCW + hole CW; rep == 1: all loops reversed
    patch.trims.push_back(makeSquareLoop(0.0, 1.0, rep != 0));
    patch.trims.push_back(makeEllipseLoop(0.05, 0.45, 0.05, 0.25, rep == 0));
    t.begin();
    auto fs = std::make_shared<TestFS>(TestFS::UV);
    fs->discardBelowU = 0.7;
    auto prog = makeProgram(t.renderer, fs);
    auto pipe = makePipeline(t.renderer);
    t.bind(prog, pipe, 0, 0, 16, 16);
    stats[rep] = t.renderer.drawTrimmedPatches({patch}, M, {});
    img[rep] = t.snapshotColor();
    dep[rep] = t.snapshotDepth();
  }
  // winding sums only change sign when every loop is reversed
  TASK_CHECK(img[0] == img[1]);
  TASK_CHECK(dep[0] == dep[1]);
  TASK_CHECK(stats[0].roots == stats[1].roots);
  TASK_CHECK(stats[0].trimTests == stats[1].trimTests);
  TASK_CHECK(stats[0].shadedRoots == stats[1].shadedRoots);
  TASK_CHECK(stats[0].roots > 0 && stats[0].trimTests == stats[0].roots);
  return 0;
}

int trim_thin_hole() {
  Target t(16, 16);
  TrimmedPatchSoft patch = makeFoldPatch(7);
  patch.trims.push_back(makeSquareLoop(0.0, 1.0, true));
  patch.trims.push_back(makeEllipseLoop(0.05, 0.45, 0.05, 0.25, false));  // big hole
  patch.trims.push_back(makeEllipseLoop(0.94, 0.45, 0.06, 0.02, false));   // thin curved hole
  glm::dmat4 M(1.0);
  t.begin();
  auto fs = std::make_shared<TestFS>(TestFS::UV);
  fs->discardBelowU = 0.7;
  auto prog = makeProgram(t.renderer, fs);
  auto pipe = makePipeline(t.renderer);
  t.bind(prog, pipe, 0, 0, 16, 16);
  PatchDrawStatsSoft stats = t.renderer.drawTrimmedPatches({patch}, M, {});

  uint64_t refRoots = 0, refShaded = 0;
  bool sawThinPunch = false;
  for (int py = 0; py < 16; py++) {
    for (int px = 0; px < 16; px++) {
      std::vector<Sheet> sheets;
      TASK_CHECK(solveSheets(patch, ndcOf(px, 16), ndcOf(py, 16), sheets));
      std::vector<bool> trimmed(sheets.size(), false);
      for (size_t k = 0; k < sheets.size(); k++) {
        double impA = ellipseImplicit(sheets[k].u, sheets[k].v, 0.05, 0.45, 0.05, 0.25);
        double impB = ellipseImplicit(sheets[k].u, sheets[k].v, 0.94, 0.45, 0.06, 0.02);
        TASK_CHECK(std::fabs(impA - 1.0) >= 0.01 && std::fabs(impB - 1.0) >= 0.01);
        trimmed[k] = impA < 1.0 || impB < 1.0;
      }
      Expected e = simulate(sheets, trimmed, 0.7, false);
      refRoots += e.roots;
      refShaded += e.shaded;
      if (!e.hasCommit) {
        TASK_CHECK(checkCleared(t, px, py));
        if (sheets.size() == 3 && trimmed[2]) sawThinPunch = true;  // thin hole removed the last sheet
      } else {
        TASK_CHECK(checkCommitted(t, px, py, e.committed));
      }
    }
  }
  TASK_CHECK(sawThinPunch);  // the thin hole really punched the third sheet somewhere
  TASK_CHECK(stats.roots == refRoots);
  TASK_CHECK(stats.trimTests == refRoots);
  TASK_CHECK(stats.shadedRoots == refShaded);
  return 0;
}

int trim_tangent_winding() {
  Target t(5, 5);
  TrimmedPatchSoft patch = makePlane(1, PlaneCfg{-0.9, 0.9, -0.9, 0.9, 0.5, 0.5, false});
  patch.trims.push_back(makeSquareLoop(0.0, 1.0, true));
  patch.trims.push_back(makeEllipseLoop(0.35, 0.5, 0.12, 0.2, false));   // hole 1
  patch.trims.push_back(makeEllipseLoop(0.7, 0.25, 0.08, 0.25, false));  // hole 2, top junction at v=0.5
  glm::dmat4 M(1.0);
  t.begin();
  auto prog = makeProgram(t.renderer, std::make_shared<TestFS>(TestFS::UV));
  auto pipe = makePipeline(t.renderer);
  t.bind(prog, pipe, 0, 0, 5, 5);
  PatchDrawStatsSoft stats = t.renderer.drawTrimmedPatches({patch}, M, {});

  uint64_t refShaded = 0;
  for (int py = 0; py < 5; py++) {
    for (int px = 0; px < 5; px++) {
      std::vector<Sheet> sheets;
      TASK_CHECK(solveSheets(patch, ndcOf(px, 5), ndcOf(py, 5), sheets));
      TASK_CHECK(sheets.size() == 1);
      double u = sheets[0].u, v = sheets[0].v;
      double imp1 = ellipseImplicit(u, v, 0.35, 0.5, 0.12, 0.2);
      double imp2 = ellipseImplicit(u, v, 0.7, 0.25, 0.08, 0.25);
      TASK_CHECK(std::fabs(imp1 - 1.0) >= 0.05 && std::fabs(imp2 - 1.0) >= 0.05);
      bool expectKeep = imp1 >= 1.0 && imp2 >= 1.0;
      // pixel row py==2 has v == 0.5 exactly: its +u ray is tangent to hole 2's
      // top junction; a tangent must not be counted (once or twice)
      if (py == 2) {
        TASK_CHECK(std::fabs(v - 0.5) <= 1e-9);
        if (px == 1) TASK_CHECK(!expectKeep);  // inside hole 1, tangent must not rescue it
        else TASK_CHECK(expectKeep);           // tangent ray must not reject these
      }
      if (expectKeep) {
        refShaded++;
        TASK_CHECK(checkCommitted(t, px, py, sheets[0]));
      } else {
        TASK_CHECK(checkCleared(t, px, py));
      }
    }
  }
  TASK_CHECK(stats.roots == 25);
  TASK_CHECK(stats.trimTests == 25);
  TASK_CHECK(stats.shadedRoots == refShaded);
  return 0;
}

int trim_boundary_root_included() {
  Target t(5, 5);
  TrimmedPatchSoft patch = makePlane(1, PlaneCfg{-0.9, 0.9, -0.9, 0.9, 0.5, 0.5, false});
  TrimLoopSoft hole = makeEllipseLoop(0.75, 0.5, 0.25, 0.25, false);  // passes through (0.5, 0.5)
  patch.trims.push_back(makeSquareLoop(0.0, 1.0, true));
  patch.trims.push_back(hole);
  glm::dmat4 M(1.0);
  t.begin();
  auto prog = makeProgram(t.renderer, std::make_shared<TestFS>(TestFS::UV));
  auto pipe = makePipeline(t.renderer);
  t.bind(prog, pipe, 0, 0, 5, 5);
  PatchDrawStatsSoft stats = t.renderer.drawTrimmedPatches({patch}, M, {});

  bool sawBoundary = false;
  for (int py = 0; py < 5; py++) {
    for (int px = 0; px < 5; px++) {
      std::vector<Sheet> sheets;
      TASK_CHECK(solveSheets(patch, ndcOf(px, 5), ndcOf(py, 5), sheets));
      TASK_CHECK(sheets.size() == 1);
      glm::dvec2 uv(sheets[0].u, sheets[0].v);
      double dist = refCurveDist(hole, uv);  // independent distance to the exact curve
      bool onBoundary = dist <= 1e-6;
      if (onBoundary) sawBoundary = true;
      else TASK_CHECK(dist >= 1e-3);  // every other root is decisively off the boundary
      bool inHole = ellipseImplicit(uv.x, uv.y, 0.75, 0.5, 0.25, 0.25) < 1.0;
      bool expectKeep = onBoundary || !inHole;  // boundary points are included
      if (expectKeep) {
        TASK_CHECK(checkCommitted(t, px, py, sheets[0]));
      } else {
        TASK_CHECK(checkCleared(t, px, py));
      }
    }
  }
  TASK_CHECK(sawBoundary);
  TASK_CHECK(stats.roots == 25);
  TASK_CHECK(stats.trimTests == 25);
  return 0;
}

// ---------------------------------------------------------------------------
// pipeline group
// ---------------------------------------------------------------------------
int pipeline_triangle_occlusion() {
  // ordinary opaque triangle depth must participate with patch roots both ways
  for (int scenario = 0; scenario < 3; scenario++) {
    Target t(8, 8);
    t.begin();
    RenderStates rs;
    rs.depthTest = true;
    rs.depthFunc = DepthFunc_LESS;
    auto pipe = t.renderer.createPipelineStates(rs);

    auto progTri = t.renderer.createShaderProgram();
    auto *soft = dynamic_cast<ShaderProgramSoft *>(progTri.get());
    TASK_CHECK(soft->SetShaders(std::make_shared<SolidShader>(true),
                                std::make_shared<SolidShader>(false)));
    auto progPatch = makeProgram(t.renderer, std::make_shared<TestFS>(TestFS::FIXED));
    std::shared_ptr<TestFS> fixed = std::make_shared<TestFS>(TestFS::FIXED);
    fixed->fixed = glm::vec4(0, 0, 1, 1);
    progPatch = makeProgram(t.renderer, fixed);

    float triZ = scenario == 0 ? 0.3f : (scenario == 1 ? 0.15f : 0.2f);
    glm::vec4 vertices[] = {glm::vec4(-1, -1, triZ, 1), glm::vec4(-1, 1, triZ, 1),
                            glm::vec4(1, 1, triZ, 1)};
    int32_t indices[] = {0, 1, 2};
    VertexArray va;
    va.indexBuffer = indices;
    va.indexBufferLength = sizeof(indices);
    va.vertexSize = sizeof(glm::vec4);
    va.vertexesDesc.push_back({4, sizeof(glm::vec4), 0});
    va.vertexesBuffer = reinterpret_cast<uint8_t *>(vertices);
    va.vertexesBufferLength = sizeof(vertices);
    auto vao = t.renderer.createVertexArrayObject(va);

    TrimmedPatchSoft patch = makePlane(1, PlaneCfg{-0.95, 0.95, -0.95, 0.95, 0.25, 0.25, false});
    glm::dmat4 M(1.0);

    t.renderer.setViewPort(0, 0, 8, 8);
    t.renderer.setPipelineStates(pipe);
    t.renderer.setVertexArrayObject(vao);
    if (scenario < 2) {
      // triangle first, then patches
      t.renderer.setShaderProgram(progTri);
      t.renderer.draw();
      t.renderer.setShaderProgram(progPatch);
      t.renderer.drawTrimmedPatches({patch}, M, {});
    } else {
      // patches first, then triangle
      t.renderer.setShaderProgram(progPatch);
      t.renderer.drawTrimmedPatches({patch}, M, {});
      t.renderer.setShaderProgram(progTri);
      t.renderer.draw();
    }

    // probe pixels away from the diagonal edge: (1,6)/(2,5) inside, (6,1)/(5,2) outside
    const int inside[2][2] = {{1, 6}, {2, 5}};
    const int outside[2][2] = {{6, 1}, {5, 2}};
    for (auto &p : inside) {
      RGBA got = t.pixel(p[0], p[1]);
      float z = t.depthAt(p[0], p[1]);
      bool triWins = scenario == 1 || scenario == 2;  // 0.15/0.2 in front of 0.25
      if (triWins) {
        TASK_CHECK(got.r == 255 && got.g == 63 && got.b == 0 && got.a == 255);
        TASK_CHECK(std::fabs(z - triZ) <= 1e-6);
      } else {
        TASK_CHECK(got.r == 0 && got.g == 0 && got.b == 255 && got.a == 255);
        TASK_CHECK(std::fabs(z - 0.25f) <= 2e-6);
      }
    }
    for (auto &p : outside) {
      RGBA got = t.pixel(p[0], p[1]);
      float z = t.depthAt(p[0], p[1]);
      TASK_CHECK(got.r == 0 && got.g == 0 && got.b == 255 && got.a == 255);
      TASK_CHECK(std::fabs(z - 0.25f) <= 2e-6);
    }
  }
  return 0;
}

int pipeline_two_patches_order() {
  glm::dmat4 M(1.0);
  std::vector<RGBA> img[2];
  std::vector<float> dep[2];
  PatchDrawStatsSoft stats[2];
  for (int rep = 0; rep < 2; rep++) {
    Target t(4, 4);
    TrimmedPatchSoft nearP = makePlane(100, PlaneCfg{-0.95, 0.95, -0.95, 0.95, 0.3, 0.3, false});
    TrimmedPatchSoft farP = makePlane(200, PlaneCfg{-0.95, 0.95, -0.95, 0.95, 0.6, 0.6, false});
    t.begin();
    auto prog = makeProgram(t.renderer, std::make_shared<TestFS>(TestFS::ID));
    auto pipe = makePipeline(t.renderer);
    t.bind(prog, pipe, 0, 0, 4, 4);
    if (rep == 0) {
      stats[rep] = t.renderer.drawTrimmedPatches({nearP, farP}, M, {});
    } else {
      stats[rep] = t.renderer.drawTrimmedPatches({farP, nearP}, M, {});
    }
    img[rep] = t.snapshotColor();
    dep[rep] = t.snapshotDepth();
  }
  // depth sorting, not submission order, decides the visible sheet
  TASK_CHECK(img[0] == img[1]);
  TASK_CHECK(dep[0] == dep[1]);
  int idByte = expectByte((float) (100 & 0xff) / 255.f);
  for (size_t k = 0; k < img[0].size(); k++) {
    TASK_CHECK(img[0][k].r == idByte && img[0][k].a == 255);
    TASK_CHECK(std::fabs(dep[0][k] - 0.3f) <= 2e-6);
  }
  TASK_CHECK(stats[0].roots == 32 && stats[1].roots == 32);
  TASK_CHECK(stats[0].shadedRoots == 16 && stats[1].shadedRoots == 16);
  return 0;
}

int pipeline_blend_and_depth_mask() {
  glm::dmat4 M(1.0);
  // blend: alpha-blended patch over a green clear color
  {
    Target t(4, 4);
    TrimmedPatchSoft patch = makePlane(1, PlaneCfg{-0.95, 0.95, -0.95, 0.95, 0.5, 0.5, false});
    t.begin(glm::vec4(0, 1, 0, 1));
    auto fs = std::make_shared<TestFS>(TestFS::FIXED);
    fs->fixed = glm::vec4(1, 0, 0, 0.5f);
    auto prog = makeProgram(t.renderer, fs);
    auto pipe = makePipeline(t.renderer, true, DepthFunc_LESS, false, true);
    t.bind(prog, pipe, 0, 0, 4, 4);
    t.renderer.drawTrimmedPatches({patch}, M, {});
    // src (1,0,0,0.5) over dst (0,1,0,1) with SRC_ALPHA / ONE_MINUS_SRC_ALPHA
    float a = 0.5f;
    int er = expectByte(1.f * a + 0.f * (1.f - a));
    int eg = expectByte(0.f * a + 1.f * (1.f - a));
    int ea = expectByte(0.5f * a + 1.f * (1.f - a));
    for (int py = 0; py < 4; py++) {
      for (int px = 0; px < 4; px++) {
        RGBA got = t.pixel(px, py);
        TASK_CHECK(got.r == er && got.g == eg && got.b == 0 && got.a == ea);
        TASK_CHECK(std::fabs(t.depthAt(px, py) - 0.5f) <= 2e-6);
      }
    }
  }
  // depthMask = false: color commits, depth stays; a later patch still passes
  {
    Target t(4, 4);
    TrimmedPatchSoft p1 = makePlane(1, PlaneCfg{-0.95, 0.95, -0.95, 0.95, 0.25, 0.25, false});
    TrimmedPatchSoft p2 = makePlane(2, PlaneCfg{-0.95, 0.95, -0.95, 0.95, 0.5, 0.5, false});
    t.begin();
    auto fs1 = std::make_shared<TestFS>(TestFS::FIXED);
    fs1->fixed = glm::vec4(1, 0, 0, 1);
    auto prog1 = makeProgram(t.renderer, fs1);
    auto pipeNoMask = makePipeline(t.renderer, true, DepthFunc_LESS, false, false, false);
    t.bind(prog1, pipeNoMask, 0, 0, 4, 4);
    t.renderer.drawTrimmedPatches({p1}, M, {});
    for (int px = 0; px < 4; px++) {
      TASK_CHECK(t.pixel(px, 0).r == 255);            // color committed
      TASK_CHECK(t.depthAt(px, 0) == 1.0f);           // depth untouched
    }
    auto fs2 = std::make_shared<TestFS>(TestFS::FIXED);
    fs2->fixed = glm::vec4(0, 1, 0, 1);
    auto prog2 = makeProgram(t.renderer, fs2);
    auto pipeMask = makePipeline(t.renderer);
    t.bind(prog2, pipeMask, 0, 0, 4, 4);
    t.renderer.drawTrimmedPatches({p2}, M, {});
    for (int px = 0; px < 4; px++) {
      TASK_CHECK(t.pixel(px, 0).g == 255);            // second patch wins: depth was never written
      TASK_CHECK(std::fabs(t.depthAt(px, 0) - 0.5f) <= 2e-6);
    }
  }
  return 0;
}

int pipeline_cullface_backface() {
  glm::dmat4 M(1.0);
  // fold fixture: the middle sheet is back facing; discard kills the front sheet
  for (int rep = 0; rep < 2; rep++) {
    Target t(16, 16);
    TrimmedPatchSoft patch = makeFoldPatch(7);
    t.begin();
    auto fs = std::make_shared<TestFS>(TestFS::FACING);
    fs->discardBelowU = 0.2;  // removes the front (nearest) sheet
    auto prog = makeProgram(t.renderer, fs);
    auto pipe = makePipeline(t.renderer, true, DepthFunc_LESS, rep == 1);
    t.bind(prog, pipe, 0, 0, 16, 16);
    t.renderer.drawTrimmedPatches({patch}, M, {});
    for (int py = 0; py < 16; py++) {
      for (int px = 0; px < 16; px++) {
        std::vector<Sheet> sheets;
        TASK_CHECK(solveSheets(patch, ndcOf(px, 16), ndcOf(py, 16), sheets));
        Expected e = simulate(sheets, std::vector<bool>(sheets.size(), false), 0.2, rep == 1);
        RGBA got = t.pixel(px, py);
        if (!e.hasCommit) {
          TASK_CHECK(got.r == 0 && got.g == 0 && got.b == 0 && got.a == 255);
        } else if (e.committed.front) {
          TASK_CHECK(got.r == 255 && got.b == 0);
        } else {
          TASK_CHECK(got.b == 255 && got.r == 0);
        }
        if (!sheets.empty() && sheets.size() == 3) {
          // without culling the back-facing middle sheet commits; with culling the
          // front-facing third sheet commits instead
          if (rep == 0) TASK_CHECK(e.hasCommit && !e.committed.front);
          else TASK_CHECK(e.hasCommit && e.committed.front);
        }
      }
    }
  }
  return 0;
}

int pipeline_depth_disabled() {
  // depth test disabled: the same increasing-depth policy applies, discarded
  // roots still reveal later roots, and the depth buffer is never written
  Target t(16, 16);
  TrimmedPatchSoft patch = makeFoldPatch(7);
  glm::dmat4 M(1.0);
  t.begin();
  auto fs = std::make_shared<TestFS>(TestFS::UV);
  fs->discardBelowU = 0.2;  // discards the nearest sheet
  auto prog = makeProgram(t.renderer, fs);
  auto pipe = makePipeline(t.renderer, false);  // depthTest = false
  t.bind(prog, pipe, 0, 0, 16, 16);
  PatchDrawStatsSoft stats = t.renderer.drawTrimmedPatches({patch}, M, {});
  uint64_t refRoots = 0, refShaded = 0;
  for (int py = 0; py < 16; py++) {
    for (int px = 0; px < 16; px++) {
      std::vector<Sheet> sheets;
      TASK_CHECK(solveSheets(patch, ndcOf(px, 16), ndcOf(py, 16), sheets));
      Expected e = simulate(sheets, std::vector<bool>(sheets.size(), false), 0.2, false);
      refRoots += e.roots;
      refShaded += e.shaded;
      if (!e.hasCommit) {
        TASK_CHECK(checkCleared(t, px, py));
      } else {
        RGBA got = t.pixel(px, py);
        TASK_CHECK(std::abs(got.r - expectByte((float) e.committed.u)) <= 1);
        TASK_CHECK(std::abs(got.g - expectByte((float) e.committed.v)) <= 1);
        TASK_CHECK(t.depthAt(px, py) == 1.0f);  // depth never written
      }
    }
  }
  TASK_CHECK(stats.roots == refRoots);
  TASK_CHECK(stats.shadedRoots == refShaded);
  return 0;
}

int pipeline_repeated_calls_noop() {
  Target t(4, 4);
  TrimmedPatchSoft patch = makePlane(1, PlaneCfg{-0.95, 0.95, -0.95, 0.95, 0.25, 0.25, false});
  glm::dmat4 M(1.0);
  t.begin();
  auto prog = makeProgram(t.renderer, std::make_shared<TestFS>(TestFS::UV));
  auto pipe = makePipeline(t.renderer);
  t.bind(prog, pipe, 0, 0, 4, 4);

  PatchDrawStatsSoft s1 = t.renderer.drawTrimmedPatches({patch}, M, {});
  TASK_CHECK(s1.roots == 16 && s1.shadedRoots == 16);
  std::vector<RGBA> img = t.snapshotColor();
  std::vector<float> dep = t.snapshotDepth();

  // second identical call: same roots, but equal depth fails LESS -> nothing shaded
  PatchDrawStatsSoft s2 = t.renderer.drawTrimmedPatches({patch}, M, {});
  TASK_CHECK(s2.roots == 16 && s2.shadedRoots == 0);
  TASK_CHECK(t.snapshotColor() == img);
  TASK_CHECK(t.snapshotDepth() == dep);

  // empty patch array is a valid no-op
  PatchDrawStatsSoft s3 = t.renderer.drawTrimmedPatches({}, M, {});
  TASK_CHECK(s3.roots == 0 && s3.trimTests == 0 && s3.shadedRoots == 0 && s3.boxes == 0);
  TASK_CHECK(t.snapshotColor() == img);
  TASK_CHECK(t.snapshotDepth() == dep);
  return 0;
}

// ---------------------------------------------------------------------------
// failure group
// ---------------------------------------------------------------------------
int failure_invalid_arguments() {
  Target t(4, 4);
  t.begin(glm::vec4(0.1f, 0.2f, 0.3f, 1.0f), 0.75f);
  auto prog = makeProgram(t.renderer, std::make_shared<TestFS>(TestFS::UV));
  auto pipe = makePipeline(t.renderer);
  t.bind(prog, pipe, 0, 0, 4, 4);
  std::vector<RGBA> img0 = t.snapshotColor();
  std::vector<float> dep0 = t.snapshotDepth();

  TrimmedPatchSoft good = makePlane(1, PlaneCfg{-0.95, 0.95, -0.95, 0.95, 0.25, 0.25, false});
  glm::dmat4 M(1.0);
  PatchOptionsSoft opt{};

  // multisample target
  {
    Target ms(4, 4, true);
    ms.begin();
    ms.bind(prog, pipe, 0, 0, 4, 4);
    TASK_CHECK(throwsAs<std::invalid_argument>([&] { ms.renderer.drawTrimmedPatches({good}, M, opt); }));
  }
  // color-only / depth-only framebuffers
  {
    Target c(4, 4, false, true, false);
    c.begin();
    c.bind(prog, pipe, 0, 0, 4, 4);
    TASK_CHECK(throwsAs<std::invalid_argument>([&] { c.renderer.drawTrimmedPatches({good}, M, opt); }));
    Target d(4, 4, false, false, true);
    d.fbo->setDepthAttachment(d.depthTex);
    d.begin();
    d.bind(prog, pipe, 0, 0, 4, 4);
    TASK_CHECK(throwsAs<std::invalid_argument>([&] { d.renderer.drawTrimmedPatches({good}, M, opt); }));
  }
  // no render pass begun
  {
    RendererSoft r2;
    auto p2 = r2.createShaderProgram();
    dynamic_cast<ShaderProgramSoft *>(p2.get())->SetShaders(std::make_shared<SolidShader>(true),
                                                           std::make_shared<TestFS>(TestFS::UV));
    auto pl2 = makePipeline(r2);
    r2.setShaderProgram(p2);
    r2.setPipelineStates(pl2);
    r2.setViewPort(0, 0, 4, 4);
    TASK_CHECK(throwsAs<std::invalid_argument>([&] { r2.drawTrimmedPatches({good}, M, opt); }));
  }
  // viewport outside the target
  TASK_CHECK(throwsAs<std::invalid_argument>([&] {
    t.renderer.setViewPort(0, 0, 8, 8);
    t.renderer.drawTrimmedPatches({good}, M, opt);
  }));
  t.renderer.setViewPort(0, 0, 4, 4);
  // no program bound
  {
    Target c(4, 4);
    c.begin();
    c.renderer.setViewPort(0, 0, 4, 4);
    c.renderer.setPipelineStates(pipe);
    TASK_CHECK(throwsAs<std::invalid_argument>([&] { c.renderer.drawTrimmedPatches({good}, M, opt); }));
  }
  // no pipeline bound
  {
    Target c(4, 4);
    c.begin();
    c.renderer.setViewPort(0, 0, 4, 4);
    c.renderer.setShaderProgram(prog);
    TASK_CHECK(throwsAs<std::invalid_argument>([&] { c.renderer.drawTrimmedPatches({good}, M, opt); }));
  }
  // invalid options
  {
    PatchOptionsSoft bad;
    bad.uvTolerance = 0.0;
    TASK_CHECK(throwsAs<std::invalid_argument>([&] { t.renderer.drawTrimmedPatches({good}, M, bad); }));
    bad.uvTolerance = -1.0;
    TASK_CHECK(throwsAs<std::invalid_argument>([&] { t.renderer.drawTrimmedPatches({good}, M, bad); }));
    bad.uvTolerance = 1e-7;
    bad.residualTolerance = 0.0;
    TASK_CHECK(throwsAs<std::invalid_argument>([&] { t.renderer.drawTrimmedPatches({good}, M, bad); }));
    bad = PatchOptionsSoft{};
    bad.uvTolerance = std::nan("");
    TASK_CHECK(throwsAs<std::invalid_argument>([&] { t.renderer.drawTrimmedPatches({good}, M, bad); }));
    bad = PatchOptionsSoft{};
    bad.maxBoxes = 0;
    TASK_CHECK(throwsAs<std::invalid_argument>([&] { t.renderer.drawTrimmedPatches({good}, M, bad); }));
  }
  // invalid transforms
  TASK_CHECK(throwsAs<std::invalid_argument>([&] { t.renderer.drawTrimmedPatches({good}, glm::dmat4(0.0), opt); }));
  {
    glm::dmat4 ill(1.0);
    ill[0][0] = 1e8;  // condition number 1e8 > 1e6
    TASK_CHECK(throwsAs<std::invalid_argument>([&] { t.renderer.drawTrimmedPatches({good}, ill, opt); }));
    glm::dmat4 nanM(1.0);
    nanM[0][0] = std::nan("");
    TASK_CHECK(throwsAs<std::invalid_argument>([&] { t.renderer.drawTrimmedPatches({good}, nanM, opt); }));
    glm::dmat4 tinyW(0.01);  // transformed homogeneous w = 0.01 < 0.05
    TASK_CHECK(throwsAs<std::invalid_argument>([&] { t.renderer.drawTrimmedPatches({good}, tinyW, opt); }));
  }
  // invalid patch controls
  {
    TrimmedPatchSoft bad = good;
    bad.control[0].position.x = std::nan("");
    TASK_CHECK(throwsAs<std::invalid_argument>([&] { t.renderer.drawTrimmedPatches({bad}, M, opt); }));
    bad = good;
    bad.control[0].position.y = 8.5;
    TASK_CHECK(throwsAs<std::invalid_argument>([&] { t.renderer.drawTrimmedPatches({bad}, M, opt); }));
    bad = good;
    bad.control[0].weight = 0.05;
    TASK_CHECK(throwsAs<std::invalid_argument>([&] { t.renderer.drawTrimmedPatches({bad}, M, opt); }));
    bad = good;
    bad.control[0].weight = 20.0;
    TASK_CHECK(throwsAs<std::invalid_argument>([&] { t.renderer.drawTrimmedPatches({bad}, M, opt); }));
  }
  // invalid trim loops
  {
    TrimmedPatchSoft bad = good;
    bad.trims.push_back(TrimLoopSoft{});  // empty loop
    TASK_CHECK(throwsAs<std::invalid_argument>([&] { t.renderer.drawTrimmedPatches({bad}, M, opt); }));

    bad = good;
    {
      TrimLoopSoft loop;
      loop.curves.push_back(makeSeg({0.1, 0.1}, {0.3, 0.1}, {0.4, 0.1}, {0.5, 0.1}));
      loop.curves.push_back(makeSeg({0.5, 0.1 + 1e-6}, {0.3, 0.1}, {0.2, 0.1}, {0.1, 0.1}));  // broken join
      bad.trims.push_back(loop);
    }
    TASK_CHECK(throwsAs<std::invalid_argument>([&] { t.renderer.drawTrimmedPatches({bad}, M, opt); }));

    bad = good;
    {
      TrimLoopSoft loop = makeEllipseLoop(0.5, 0.5, 0.2, 0.2, true);
      loop.curves[0].control[1].x = 1.5;  // out of [0,1]
      bad.trims.push_back(loop);
    }
    TASK_CHECK(throwsAs<std::invalid_argument>([&] { t.renderer.drawTrimmedPatches({bad}, M, opt); }));

    bad = good;
    {
      TrimLoopSoft loop = makeEllipseLoop(0.5, 0.5, 0.2, 0.2, true);
      loop.curves[0].control[1].y = std::nan("");
      bad.trims.push_back(loop);
    }
    TASK_CHECK(throwsAs<std::invalid_argument>([&] { t.renderer.drawTrimmedPatches({bad}, M, opt); }));

    bad = good;
    {
      TrimLoopSoft loop;
      loop.curves.push_back(makeSeg({0.5, 0.5}, {0.5, 0.5}, {0.5, 0.5}, {0.5, 0.5}));  // zero length
      bad.trims.push_back(loop);
    }
    TASK_CHECK(throwsAs<std::invalid_argument>([&] { t.renderer.drawTrimmedPatches({bad}, M, opt); }));

    bad = good;
    {
      TrimLoopSoft loop;  // 33 joined curves: above the 32 curve limit
      for (int k = 0; k < 33; k++) {
        double a0 = 2.0 * 3.14159265358979323846 * k / 33.0;
        double a1 = 2.0 * 3.14159265358979323846 * (k + 1) / 33.0;
        glm::dvec2 p0(0.5 + 0.2 * std::cos(a0), 0.5 + 0.2 * std::sin(a0));
        glm::dvec2 p1(0.5 + 0.2 * std::cos(a1), 0.5 + 0.2 * std::sin(a1));
        loop.curves.push_back(makeSeg(p0, p0 + (p1 - p0) / 3.0, p0 + 2.0 * (p1 - p0) / 3.0, p1));
      }
      bad.trims.push_back(loop);
    }
    TASK_CHECK(throwsAs<std::invalid_argument>([&] { t.renderer.drawTrimmedPatches({bad}, M, opt); }));

    bad = good;
    for (int k = 0; k < 17; k++) bad.trims.push_back(makeEllipseLoop(0.5, 0.5, 0.2, 0.2, true));
    TASK_CHECK(throwsAs<std::invalid_argument>([&] { t.renderer.drawTrimmedPatches({bad}, M, opt); }));
  }

  // every failed call left the attachments exactly as they were
  TASK_CHECK(t.snapshotColor() == img0);
  TASK_CHECK(t.snapshotDepth() == dep0);

  // and a valid call still works afterwards
  PatchDrawStatsSoft ok = t.renderer.drawTrimmedPatches({good}, M, opt);
  TASK_CHECK(ok.roots == 16 && ok.shadedRoots == 16);
  return 0;
}

int failure_budget_exceeded() {
  Target t(16, 16);
  TrimmedPatchSoft patch = makeFoldPatch(7);
  glm::dmat4 M(1.0);
  t.begin(glm::vec4(0.1f, 0.2f, 0.3f, 1.0f), 0.75f);
  auto prog = makeProgram(t.renderer, std::make_shared<TestFS>(TestFS::UV));
  auto pipe = makePipeline(t.renderer);
  t.bind(prog, pipe, 0, 0, 16, 16);
  std::vector<RGBA> img0 = t.snapshotColor();
  std::vector<float> dep0 = t.snapshotDepth();

  PatchOptionsSoft tiny{};
  tiny.maxBoxes = 4;
  TASK_CHECK(throwsAs<std::runtime_error>([&] { t.renderer.drawTrimmedPatches({patch}, M, tiny); }));
  // attachments preserved exactly, nothing was blanked or partially written
  TASK_CHECK(t.snapshotColor() == img0);
  TASK_CHECK(t.snapshotDepth() == dep0);

  // the same call with the default budget succeeds
  PatchDrawStatsSoft ok = t.renderer.drawTrimmedPatches({patch}, M, {});
  TASK_CHECK(ok.roots > 0 && ok.shadedRoots > 0);
  return 0;
}

int failure_singular_root_unresolved() {
  Target t(4, 4);
  // x is constant 0.25, so for the pixel column with ndc X = 0.25 the
  // projected system has a whole line of (non isolated) roots
  TrimmedPatchSoft patch = makePlane(1, PlaneCfg{0.25, 0.25, -0.95, 0.95, 0.5, 0.5, false});
  glm::dmat4 M(1.0);
  t.begin(glm::vec4(0.1f, 0.2f, 0.3f, 1.0f), 0.75f);
  auto prog = makeProgram(t.renderer, std::make_shared<TestFS>(TestFS::UV));
  auto pipe = makePipeline(t.renderer);
  t.bind(prog, pipe, 0, 0, 4, 4);
  std::vector<RGBA> img0 = t.snapshotColor();
  std::vector<float> dep0 = t.snapshotDepth();

  TASK_CHECK(throwsAs<std::runtime_error>([&] { t.renderer.drawTrimmedPatches({patch}, M, {}); }));
  TASK_CHECK(t.snapshotColor() == img0);
  TASK_CHECK(t.snapshotDepth() == dep0);
  return 0;
}

}  // namespace

const struct task_case task_cases[] = {
    {"roots", "planar_analytic", &roots_planar_analytic},
    {"roots", "fold_three_roots", &roots_fold_three_roots},
    {"roots", "fold_discard_reveals", &roots_fold_discard_reveals},
    {"trim_visibility", "hole_discard_third_root", &trim_hole_discard_third_root},
    {"trim_visibility", "reversed_loops_identical", &trim_reversed_loops_identical},
    {"trim_visibility", "thin_hole", &trim_thin_hole},
    {"trim_visibility", "tangent_winding", &trim_tangent_winding},
    {"trim_visibility", "boundary_root_included", &trim_boundary_root_included},
    {"pipeline", "triangle_occlusion", &pipeline_triangle_occlusion},
    {"pipeline", "two_patches_order", &pipeline_two_patches_order},
    {"pipeline", "blend_and_depth_mask", &pipeline_blend_and_depth_mask},
    {"pipeline", "cullface_backface", &pipeline_cullface_backface},
    {"pipeline", "depth_disabled", &pipeline_depth_disabled},
    {"pipeline", "repeated_calls_noop", &pipeline_repeated_calls_noop},
    {"failure", "invalid_arguments", &failure_invalid_arguments},
    {"failure", "budget_exceeded", &failure_budget_exceeded},
    {"failure", "singular_root_unresolved", &failure_singular_root_unresolved},
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

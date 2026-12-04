/*
 * SoftGLRender
 * Trimmed rational bicubic Bezier patch drawing (software backend).
 *
 * Pipeline summary (see task_support/patch_contract.md):
 *  - The whole call is validated up front (std::invalid_argument, no writes).
 *  - Phase 1 (no shader calls, no attachment writes): for every patch and every
 *    covered pixel center, all isolated regular parameter roots of
 *    clip.xy/clip.w = ndc are found with conservative Bernstein subdivision
 *    plus Krawczyk-certified Newton refinement. Roots are deduplicated,
 *    depth-filtered, classified against the trim loops (oriented winding
 *    numbers from exact cubic/ray crossings, exact boundary inclusion band),
 *    and annotated with world-space rational partial-derivative normals and
 *    the projected-Jacobian facing. Any region that can neither be excluded
 *    nor resolved inside the box budget raises std::runtime_error before any
 *    attachment write.
 *  - Phase 2: per pixel, surviving roots are processed in increasing depth
 *    (ties: patch input order, then (u,v)). Face culling and the depth test
 *    run before the fragment shader; a discarded fragment commits nothing and
 *    the next root is tried; the first non-discarded root passing depth is
 *    committed with the existing clamp/blend/byte and depth-mask semantics.
 */

#include "TrimmedPatchSoft.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "BlendSoft.h"
#include "DepthSoft.h"
#include "FramebufferSoft.h"
#include "RendererSoft.h"
#include "ShaderProgramSoft.h"
#include "TextureSoft.h"

namespace SoftGL {

namespace {

// ---------------------------------------------------------------------------
// Bicubic Bernstein grid (tensor product, degree 3 x 3)
// ---------------------------------------------------------------------------

struct Grid44 {
  double a[4][4];  // a[i][j]: Bernstein coefficient, i = U index, j = V index
};

inline void bernstein3(double t, double b[4]) {
  double s = 1.0 - t;
  b[0] = s * s * s;
  b[1] = 3.0 * s * s * t;
  b[2] = 3.0 * s * t * t;
  b[3] = t * t * t;
}

inline void bernstein2(double t, double b[3]) {
  double s = 1.0 - t;
  b[0] = s * s;
  b[1] = 2.0 * s * t;
  b[2] = t * t;
}

double evalGrid(const Grid44 &g, double u, double v) {
  double bu[4], bv[4];
  bernstein3(u, bu);
  bernstein3(v, bv);
  double r = 0.0;
  for (int i = 0; i < 4; ++i) {
    for (int j = 0; j < 4; ++j) {
      r += bu[i] * bv[j] * g.a[i][j];
    }
  }
  return r;
}

// partial derivative w.r.t. U (grid coordinates)
double evalGridDerU(const Grid44 &g, double u, double v) {
  double bu[3], bv[4];
  bernstein2(u, bu);
  bernstein3(v, bv);
  double r = 0.0;
  for (int i = 0; i < 3; ++i) {
    for (int j = 0; j < 4; ++j) {
      r += 3.0 * (g.a[i + 1][j] - g.a[i][j]) * bu[i] * bv[j];
    }
  }
  return r;
}

// partial derivative w.r.t. V (grid coordinates)
double evalGridDerV(const Grid44 &g, double u, double v) {
  double bu[4], bv[3];
  bernstein3(u, bu);
  bernstein2(v, bv);
  double r = 0.0;
  for (int i = 0; i < 4; ++i) {
    for (int j = 0; j < 3; ++j) {
      r += 3.0 * (g.a[i][j + 1] - g.a[i][j]) * bu[i] * bv[j];
    }
  }
  return r;
}

void gridRange(const Grid44 &g, double &lo, double &hi) {
  lo = g.a[0][0];
  hi = g.a[0][0];
  for (int i = 0; i < 4; ++i) {
    for (int j = 0; j < 4; ++j) {
      lo = std::min(lo, g.a[i][j]);
      hi = std::max(hi, g.a[i][j]);
    }
  }
}

// de Casteljau split of the tensor grid in U at the local midpoint
void splitGridU(const Grid44 &g, Grid44 &lo, Grid44 &hi) {
  for (int j = 0; j < 4; ++j) {
    double c0 = g.a[0][j], c1 = g.a[1][j], c2 = g.a[2][j], c3 = g.a[3][j];
    double d0 = 0.5 * (c0 + c1), d1 = 0.5 * (c1 + c2), d2 = 0.5 * (c2 + c3);
    double e0 = 0.5 * (d0 + d1), e1 = 0.5 * (d1 + d2);
    double f0 = 0.5 * (e0 + e1);
    lo.a[0][j] = c0;
    lo.a[1][j] = d0;
    lo.a[2][j] = e0;
    lo.a[3][j] = f0;
    hi.a[0][j] = f0;
    hi.a[1][j] = e1;
    hi.a[2][j] = d2;
    hi.a[3][j] = c3;
  }
}

// de Casteljau split of the tensor grid in V at the local midpoint
void splitGridV(const Grid44 &g, Grid44 &lo, Grid44 &hi) {
  for (int i = 0; i < 4; ++i) {
    double c0 = g.a[i][0], c1 = g.a[i][1], c2 = g.a[i][2], c3 = g.a[i][3];
    double d0 = 0.5 * (c0 + c1), d1 = 0.5 * (c1 + c2), d2 = 0.5 * (c2 + c3);
    double e0 = 0.5 * (d0 + d1), e1 = 0.5 * (d1 + d2);
    double f0 = 0.5 * (e0 + e1);
    lo.a[i][0] = c0;
    lo.a[i][1] = d0;
    lo.a[i][2] = e0;
    lo.a[i][3] = f0;
    hi.a[i][0] = f0;
    hi.a[i][1] = e1;
    hi.a[i][2] = d2;
    hi.a[i][3] = c3;
  }
}

// ---------------------------------------------------------------------------
// Per-pixel 2D root solver: conservative Bernstein exclusion + Krawczyk
// certified Newton refinement over parameter boxes.
// ---------------------------------------------------------------------------

struct Interval {
  double lo, hi;
};

inline Interval intervalAdd(const Interval &a, const Interval &b) {
  return {a.lo + b.lo, a.hi + b.hi};
}

inline Interval intervalNeg(const Interval &a) {
  return {-a.hi, -a.lo};
}

inline Interval intervalScale(double s, const Interval &a) {
  return s >= 0.0 ? Interval{s * a.lo, s * a.hi} : Interval{s * a.hi, s * a.lo};
}

inline double intervalMag(const Interval &a) {
  return std::max(std::fabs(a.lo), std::fabs(a.hi));
}

struct PatchBox {
  double u0, u1, v0, v1;
  Grid44 fx, fy;  // Bernstein coefficients of the residual system over this box
};

struct PixelSolver {
  const Grid44 *FX;  // residual grids over [0,1]^2 (clip.x - ndcX * clip.w)
  const Grid44 *FY;  //                    (clip.y - ndcY * clip.w)
  const Grid44 *FW;  // clip.w grid
  double uvTol;
  double resTol;
  double topScale;  // max |coefficient| of the top-level residual grids
  uint64_t maxBoxes;
  uint64_t *boxes;  // shared call-wide box counter
  std::vector<std::pair<double, double>> roots;
};

// Newton refinement on the top-level polynomial system (global coordinates).
bool newtonRefine(const PixelSolver &ctx, double &u, double &v) {
  double lastDu = 1e300, lastDv = 1e300;
  for (int it = 0; it < 80; ++it) {
    double fx = evalGrid(*ctx.FX, u, v);
    double fy = evalGrid(*ctx.FY, u, v);
    double w = evalGrid(*ctx.FW, u, v);
    if (!std::isfinite(fx) || !std::isfinite(fy) || !std::isfinite(w) || std::fabs(w) < 1e-12) {
      return false;
    }
    double r0 = fx / w, r1 = fy / w;  // NDC-space residual
    if (std::fabs(r0) <= ctx.resTol && std::fabs(r1) <= ctx.resTol && lastDu <= 0.1 * ctx.uvTol &&
        lastDv <= 0.1 * ctx.uvTol) {
      return true;
    }
    double j00 = evalGridDerU(*ctx.FX, u, v), j01 = evalGridDerV(*ctx.FX, u, v);
    double j10 = evalGridDerU(*ctx.FY, u, v), j11 = evalGridDerV(*ctx.FY, u, v);
    double det = j00 * j11 - j01 * j10;
    if (!std::isfinite(det) || std::fabs(det) < 1e-290) {
      return false;
    }
    double du = (j11 * fx - j01 * fy) / det;
    double dv = (-j10 * fx + j00 * fy) / det;
    u -= du;
    v -= dv;
    lastDu = std::fabs(du);
    lastDv = std::fabs(dv);
    if (!std::isfinite(u) || !std::isfinite(v) || lastDu > 1.0 || lastDv > 1.0) {
      return false;
    }
  }
  return false;
}

// Krawczyk interval-Newton test on one box.
// Returns 2 = unique root certified and recorded, 1 = box proven root-free,
// 0 = inconclusive (caller must subdivide).
int krawczykTest(PixelSolver &ctx, const PatchBox &b) {
  const double hu = 0.5 * (b.u1 - b.u0), hv = 0.5 * (b.v1 - b.v0);
  const double mu = b.u0 + hu, mv = b.v0 + hv;
  const double iu = 1.0 / (b.u1 - b.u0), iv = 1.0 / (b.v1 - b.v0);

  // residual and Jacobian at the box center (global parameter coordinates)
  double fm0 = evalGrid(b.fx, 0.5, 0.5);
  double fm1 = evalGrid(b.fy, 0.5, 0.5);
  double j00 = evalGridDerU(b.fx, 0.5, 0.5) * iu, j01 = evalGridDerV(b.fx, 0.5, 0.5) * iv;
  double j10 = evalGridDerU(b.fy, 0.5, 0.5) * iu, j11 = evalGridDerV(b.fy, 0.5, 0.5) * iv;
  double det = j00 * j11 - j01 * j10;
  if (!std::isfinite(det) || std::fabs(det) < 1e-290) {
    return 0;
  }
  double y00 = j11 / det, y01 = -j01 / det, y10 = -j10 / det, y11 = j00 / det;
  if (!std::isfinite(y00) || !std::isfinite(y01) || !std::isfinite(y10) || !std::isfinite(y11)) {
    return 0;
  }

  // interval Jacobian over the whole box from Bernstein derivative hulls
  Interval ij[2][2];
  const Grid44 *grids[2] = {&b.fx, &b.fy};
  for (int row = 0; row < 2; ++row) {
    double lo, hi;
    // d/du
    lo = hi = 3.0 * ((*grids[row]).a[1][0] - (*grids[row]).a[0][0]);
    for (int i = 0; i < 3; ++i) {
      for (int j = 0; j < 4; ++j) {
        double c = 3.0 * ((*grids[row]).a[i + 1][j] - (*grids[row]).a[i][j]);
        lo = std::min(lo, c);
        hi = std::max(hi, c);
      }
    }
    double eps = 1e-12 * (1.0 + std::max(std::fabs(lo), std::fabs(hi)));
    ij[row][0] = {(lo - eps) * iu, (hi + eps) * iu};
    // d/dv
    lo = hi = 3.0 * ((*grids[row]).a[0][1] - (*grids[row]).a[0][0]);
    for (int i = 0; i < 4; ++i) {
      for (int j = 0; j < 3; ++j) {
        double c = 3.0 * ((*grids[row]).a[i][j + 1] - (*grids[row]).a[i][j]);
        lo = std::min(lo, c);
        hi = std::max(hi, c);
      }
    }
    eps = 1e-12 * (1.0 + std::max(std::fabs(lo), std::fabs(hi)));
    ij[row][1] = {(lo - eps) * iv, (hi + eps) * iv};
  }

  // R = I - Y * J(X)
  Interval r00 = intervalAdd({1.0, 1.0},
                             intervalNeg(intervalAdd(intervalScale(y00, ij[0][0]), intervalScale(y01, ij[1][0]))));
  Interval r01 = intervalNeg(intervalAdd(intervalScale(y00, ij[0][1]), intervalScale(y01, ij[1][1])));
  Interval r10 = intervalNeg(intervalAdd(intervalScale(y10, ij[0][0]), intervalScale(y11, ij[1][0])));
  Interval r11 = intervalAdd({1.0, 1.0},
                             intervalNeg(intervalAdd(intervalScale(y10, ij[0][1]), intervalScale(y11, ij[1][1]))));

  double row0 = intervalMag(r00) + intervalMag(r01);
  double row1 = intervalMag(r10) + intervalMag(r11);
  double contraction = std::max(row0, row1);

  // K = m - Y f(m) + R (X - m), X - m symmetric
  double km0 = mu - (y00 * fm0 + y01 * fm1);
  double km1 = mv - (y10 * fm0 + y11 * fm1);
  Interval k0 = {km0 - (intervalMag(r00) * hu + intervalMag(r01) * hv),
                 km0 + (intervalMag(r00) * hu + intervalMag(r01) * hv)};
  Interval k1 = {km1 - (intervalMag(r10) * hu + intervalMag(r11) * hv),
                 km1 + (intervalMag(r10) * hu + intervalMag(r11) * hv)};

  // root-free certificate
  if (k0.hi < b.u0 || k0.lo > b.u1 || k1.hi < b.v0 || k1.lo > b.v1) {
    return 1;
  }

  // existence (K inside X) + uniqueness (contraction) certificate
  double eps = 1e-12 * (1.0 + std::fabs(mu) + std::fabs(mv));
  if (contraction < 0.9 && k0.lo >= b.u0 - eps && k0.hi <= b.u1 + eps && k1.lo >= b.v0 - eps &&
      k1.hi <= b.v1 + eps) {
    double ru = mu, rv = mv;
    double mU = 0.01 * (b.u1 - b.u0) + 1e-13;
    double mV = 0.01 * (b.v1 - b.v0) + 1e-13;
    if (newtonRefine(ctx, ru, rv) && ru >= b.u0 - mU && ru <= b.u1 + mU && rv >= b.v0 - mV &&
        rv <= b.v1 + mV) {
      ctx.roots.emplace_back(std::min(1.0, std::max(0.0, ru)), std::min(1.0, std::max(0.0, rv)));
      return 2;
    }
    return 0;  // Newton escaped/failed: fall back to subdivision
  }
  return 0;
}

bool gridContainsZero(const Grid44 &g, double topScale) {
  double lo, hi;
  gridRange(g, lo, hi);
  double eps = 1e-13 * topScale;
  return lo <= eps && hi >= -eps;
}

void solvePixelRoots(PixelSolver &ctx) {
  std::vector<PatchBox> stack;
  stack.push_back(PatchBox{0.0, 1.0, 0.0, 1.0, *ctx.FX, *ctx.FY});
  while (!stack.empty()) {
    PatchBox b = stack.back();
    stack.pop_back();
    if (++(*ctx.boxes) > ctx.maxBoxes) {
      throw std::runtime_error("drawTrimmedPatches: parameter box budget exhausted");
    }
    if (!gridContainsZero(b.fx, ctx.topScale) || !gridContainsZero(b.fy, ctx.topScale)) {
      continue;
    }
    int kr = krawczykTest(ctx, b);
    if (kr != 0) {
      continue;
    }
    if (b.u1 - b.u0 <= ctx.uvTol && b.v1 - b.v0 <= ctx.uvTol) {
      throw std::runtime_error("drawTrimmedPatches: unresolved root region within tolerance");
    }
    // quadtree subdivision at the box midpoint (deterministic order)
    Grid44 fxU0, fxU1, fyU0, fyU1;
    splitGridU(b.fx, fxU0, fxU1);
    splitGridU(b.fy, fyU0, fyU1);
    PatchBox children[4];
    double um = 0.5 * (b.u0 + b.u1), vm = 0.5 * (b.v0 + b.v1);
    children[0].u0 = b.u0;
    children[0].u1 = um;
    children[1].u0 = b.u0;
    children[1].u1 = um;
    children[2].u0 = um;
    children[2].u1 = b.u1;
    children[3].u0 = um;
    children[3].u1 = b.u1;
    children[0].v0 = b.v0;
    children[0].v1 = vm;
    children[1].v0 = vm;
    children[1].v1 = b.v1;
    children[2].v0 = b.v0;
    children[2].v1 = vm;
    children[3].v0 = vm;
    children[3].v1 = b.v1;
    splitGridV(fxU0, children[0].fx, children[1].fx);
    splitGridV(fxU1, children[2].fx, children[3].fx);
    splitGridV(fyU0, children[0].fy, children[1].fy);
    splitGridV(fyU1, children[2].fy, children[3].fy);
    for (int c = 3; c >= 0; --c) {
      stack.push_back(children[c]);
    }
  }
}

// ---------------------------------------------------------------------------
// Trim curves: exact cubic Bezier machinery in UV (power basis per segment)
// ---------------------------------------------------------------------------

struct TrimCurvePrep {
  double ax[4];  // x(t) = ax[0] + ax[1] t + ax[2] t^2 + ax[3] t^3
  double ay[4];
};

inline double cubicEval(const double c[4], double t) {
  return ((c[3] * t + c[2]) * t + c[1]) * t + c[0];
}

inline double cubicDer(const double c[4], double t) {
  return (3.0 * c[3] * t + 2.0 * c[2]) * t + c[1];
}

struct Crossing {
  double t;
  bool tangent;
};

// All roots of c(t) = level on t in [0,1], classified as transversal/tangent.
// Uses exact derivative splitting (quadratic) + monotonic-interval bisection;
// no polyline flattening is involved anywhere. Endpoint hits are recorded only
// for exact zeros so that near-tangent joins resolve into their true root
// pairs instead of being swallowed by an epsilon band.
std::vector<Crossing> cubicLevelRoots(const double c[4], double level) {
  std::vector<Crossing> out;
  double q[4] = {c[0] - level, c[1], c[2], c[3]};
  if (q[1] == 0.0 && q[2] == 0.0 && q[3] == 0.0) {
    return out;  // curve identically at the ray level: degenerate, contributes nothing
  }
  // monotonicity split points: roots of q'(t) = 3 q3 t^2 + 2 q2 t + q1
  std::vector<double> bounds;
  bounds.push_back(0.0);
  {
    double A = 3.0 * q[3], B = 2.0 * q[2], C = q[1];
    std::vector<double> crit;
    if (A != 0.0) {
      double disc = B * B - 4.0 * A * C;
      if (disc > 0.0) {
        double sq = std::sqrt(disc);
        crit.push_back((-B - sq) / (2.0 * A));
        crit.push_back((-B + sq) / (2.0 * A));
      } else if (disc == 0.0) {
        crit.push_back(-B / (2.0 * A));
      }
    } else if (B != 0.0) {
      crit.push_back(-C / B);
    }
    for (double r : crit) {
      if (r > 0.0 && r < 1.0) {
        bounds.push_back(r);
      }
    }
  }
  bounds.push_back(1.0);
  std::sort(bounds.begin(), bounds.end());
  bounds.erase(std::unique(bounds.begin(), bounds.end()), bounds.end());

  const double kDerEps = 1e-9;  // tangent classification band
  for (size_t i = 0; i + 1 < bounds.size(); ++i) {
    double a = bounds[i], bnd = bounds[i + 1];
    double qa = cubicEval(q, a);
    if (qa == 0.0) {
      out.push_back({a, cubicDer(q, a) == 0.0});
      continue;  // monotonic interval: no further interior root possible
    }
    double qb = cubicEval(q, bnd);
    if (qa * qb < 0.0) {
      double lo = a, hi = bnd, qlo = qa;
      for (int it = 0; it < 120; ++it) {
        double mid = 0.5 * (lo + hi);
        double qm = cubicEval(q, mid);
        if (qlo * qm <= 0.0) {
          hi = mid;
        } else {
          lo = mid;
          qlo = qm;
        }
      }
      double t = 0.5 * (lo + hi);
      out.push_back({t, std::fabs(cubicDer(q, t)) <= kDerEps});
    }
  }
  if (cubicEval(q, 1.0) == 0.0) {
    out.push_back({1.0, cubicDer(q, 1.0) == 0.0});
  }
  return out;
}

// Exact squared distance |C(t)-p|^2 as a degree-6 Bernstein polynomial;
// subdivision decides "min distance <= tol" with certified bounds.
bool curveWithinTolerance(const TrimCurvePrep &cv, double px, double py, double tol, uint64_t &boxes,
                          uint64_t maxBoxes) {
  // Bernstein coefficients of dx(t), dy(t) (degree 3)
  double bx[4], by[4];
  // recover Bezier control points from power basis
  // c0 = a0, c1 = a0 + a1/3, c2 = a0 + 2a1/3 + a2/3, c3 = a0 + a1 + a2 + a3
  bx[0] = cv.ax[0] - px;
  bx[1] = cv.ax[0] + cv.ax[1] / 3.0 - px;
  bx[2] = cv.ax[0] + 2.0 * cv.ax[1] / 3.0 + cv.ax[2] / 3.0 - px;
  bx[3] = cv.ax[0] + cv.ax[1] + cv.ax[2] + cv.ax[3] - px;
  by[0] = cv.ay[0] - py;
  by[1] = cv.ay[0] + cv.ay[1] / 3.0 - py;
  by[2] = cv.ay[0] + 2.0 * cv.ay[1] / 3.0 + cv.ay[2] / 3.0 - py;
  by[3] = cv.ay[0] + cv.ay[1] + cv.ay[2] + cv.ay[3] - py;
  // product of two cubics in Bernstein form -> degree 6:
  // (f*g)_k = sum_{i+j=k} C(3,i)C(3,j)/C(6,k) f_i g_j
  static const double c3[4] = {1.0, 3.0, 3.0, 1.0};
  static const double c6[7] = {1.0, 6.0, 15.0, 20.0, 15.0, 6.0, 1.0};
  struct DBox {
    double t0, t1;
    double c[7];
  };
  DBox root;
  root.t0 = 0.0;
  root.t1 = 1.0;
  for (int k = 0; k < 7; ++k) {
    double s = 0.0;
    for (int i = 0; i < 4; ++i) {
      int j = k - i;
      if (j < 0 || j > 3) {
        continue;
      }
      double w = c3[i] * c3[j] / c6[k];
      s += w * (bx[i] * bx[j] + by[i] * by[j]);
    }
    root.c[k] = s;
  }
  const double tol2 = tol * tol;
  std::vector<DBox> stack;
  stack.push_back(root);
  while (!stack.empty()) {
    DBox b = stack.back();
    stack.pop_back();
    if (++boxes > maxBoxes) {
      throw std::runtime_error("drawTrimmedPatches: parameter box budget exhausted (trim distance)");
    }
    double mn = b.c[0];
    for (int k = 1; k < 7; ++k) {
      mn = std::min(mn, b.c[k]);
    }
    if (mn > tol2) {
      continue;  // certified outside the tolerance band
    }
    double tm = 0.5 * (b.t0 + b.t1);
    double dx = cubicEval(cv.ax, tm) - px;
    double dy = cubicEval(cv.ay, tm) - py;
    if (dx * dx + dy * dy <= tol2) {
      return true;  // certified inside the tolerance band
    }
    if (b.t1 - b.t0 <= 1e-9) {
      continue;  // band boundary sharper than 1e-9 in t: treat as outside
    }
    // bisect the degree-6 Bernstein coefficients (de Casteljau at 0.5)
    DBox lo, hi;
    lo.t0 = b.t0;
    lo.t1 = tm;
    hi.t0 = tm;
    hi.t1 = b.t1;
    double work[7][7];
    for (int k = 0; k < 7; ++k) {
      work[0][k] = b.c[k];
    }
    for (int r = 1; r < 7; ++r) {
      for (int k = 0; k < 7 - r; ++k) {
        work[r][k] = 0.5 * (work[r - 1][k] + work[r - 1][k + 1]);
      }
    }
    for (int k = 0; k < 7; ++k) {
      lo.c[k] = work[k][0];
      hi.c[k] = work[6 - k][k];
    }
    stack.push_back(hi);
    stack.push_back(lo);
  }
  return false;
}

// Oriented winding number of one closed loop around p, from exact
// cubic/horizontal-ray crossings with half-open endpoint ownership.
int loopWinding(const std::vector<TrimCurvePrep> &loop,
                const std::vector<std::vector<Crossing>> &crossings, double px) {
  int winding = 0;
  const size_t n = loop.size();
  for (size_t i = 0; i < n; ++i) {
    const TrimCurvePrep &cv = loop[i];
    for (const Crossing &cr : crossings[i]) {
      double t = cr.t;
      if (t == 1.0) {
        continue;  // half-open ownership: t==1 belongs to the next segment
      }
      int dir = 0;
      if (t == 0.0) {
        // join exactly on the ray: count once, only if both sides cross alike
        const TrimCurvePrep &pv = loop[(i + n - 1) % n];
        double dPrev = cubicDer(pv.ay, 1.0);
        double dCur = cubicDer(cv.ay, 0.0);
        if (dPrev * dCur > 0.0) {
          dir = dCur > 0.0 ? 1 : -1;
        }
      } else if (!cr.tangent) {
        double d = cubicDer(cv.ay, t);
        dir = d > 0.0 ? 1 : (d < 0.0 ? -1 : 0);
      }
      if (dir == 0) {
        continue;
      }
      double x = cubicEval(cv.ax, t);
      if (x > px) {
        winding += dir;
      }
    }
  }
  return winding;
}

// Root-in-trim classification: keep when the summed oriented winding numbers
// are nonzero; points within uvTolerance of the exact boundary are included.
bool trimKeepsRoot(const std::vector<std::vector<TrimCurvePrep>> &loops, double u, double v,
                   double uvTol, uint64_t &boxes, uint64_t maxBoxes) {
  const double trigger = 4.0 * uvTol;
  std::vector<std::vector<std::vector<Crossing>>> allCrossings;
  allCrossings.reserve(loops.size());
  bool nearBoundary = false;
  for (const auto &loop : loops) {
    std::vector<std::vector<Crossing>> loopCross;
    loopCross.reserve(loop.size());
    for (const TrimCurvePrep &cv : loop) {
      std::vector<Crossing> yc = cubicLevelRoots(cv.ay, v);
      for (const Crossing &cr : yc) {
        if (std::fabs(cubicEval(cv.ax, cr.t) - u) <= trigger) {
          nearBoundary = true;
        }
      }
      // vertical ray crossings only feed the boundary proximity test
      std::vector<Crossing> xc = cubicLevelRoots(cv.ax, u);
      for (const Crossing &cr : xc) {
        if (std::fabs(cubicEval(cv.ay, cr.t) - v) <= trigger) {
          nearBoundary = true;
        }
      }
      loopCross.push_back(std::move(yc));
    }
    allCrossings.push_back(std::move(loopCross));
  }
  if (nearBoundary) {
    // exact boundary band: certified distance against the true curves
    for (const auto &loop : loops) {
      for (const TrimCurvePrep &cv : loop) {
        if (curveWithinTolerance(cv, u, v, uvTol, boxes, maxBoxes)) {
          return true;
        }
      }
    }
  }
  int total = 0;
  for (size_t li = 0; li < loops.size(); ++li) {
    total += loopWinding(loops[li], allCrossings[li], u);
  }
  return total != 0;
}

// ---------------------------------------------------------------------------
// Patch preparation (validation + derived grids)
// ---------------------------------------------------------------------------

struct PreparedPatch {
  const TrimmedPatchSoft *src = nullptr;
  size_t index = 0;
  Grid44 h[4];   // transformed weighted homogeneous controls (x, y, z, w)
  Grid44 wp[3];  // world-space weighted positions (w*P)
  Grid44 ww;     // world-space weights
  double ndcX0, ndcX1, ndcY0, ndcY1;  // conservative projected screen bounds
  std::vector<std::vector<TrimCurvePrep>> loops;
};

[[noreturn]] void invalidPatch(const char *what) {
  throw std::invalid_argument(std::string("drawTrimmedPatches: ") + what);
}

PreparedPatch preparePatch(const TrimmedPatchSoft &patch, const glm::dmat4 &m, size_t index) {
  PreparedPatch pp;
  pp.src = &patch;
  pp.index = index;

  pp.ndcX0 = pp.ndcY0 = std::numeric_limits<double>::max();
  pp.ndcX1 = pp.ndcY1 = -std::numeric_limits<double>::max();

  for (int j = 0; j < 4; ++j) {
    for (int i = 0; i < 4; ++i) {
      const PatchControlSoft &c = patch.control[4 * j + i];
      if (!std::isfinite(c.position.x) || !std::isfinite(c.position.y) || !std::isfinite(c.position.z) ||
          std::fabs(c.position.x) > 8.0 || std::fabs(c.position.y) > 8.0 || std::fabs(c.position.z) > 8.0) {
        invalidPatch("control position not finite or outside [-8,8]");
      }
      if (!std::isfinite(c.weight) || c.weight < 0.1 || c.weight > 10.0) {
        invalidPatch("control weight outside [0.1,10]");
      }
      glm::dvec4 weighted(c.position.x * c.weight, c.position.y * c.weight, c.position.z * c.weight,
                          c.weight);
      glm::dvec4 h = m * weighted;
      if (!std::isfinite(h.x) || !std::isfinite(h.y) || !std::isfinite(h.z) || !std::isfinite(h.w) ||
          h.w < 0.05) {
        invalidPatch("transformed weighted homogeneous control with w < 0.05");
      }
      pp.h[0].a[i][j] = h.x;
      pp.h[1].a[i][j] = h.y;
      pp.h[2].a[i][j] = h.z;
      pp.h[3].a[i][j] = h.w;
      pp.wp[0].a[i][j] = weighted.x;
      pp.wp[1].a[i][j] = weighted.y;
      pp.wp[2].a[i][j] = weighted.z;
      pp.ww.a[i][j] = c.weight;

      // conservative NDC bounds from the projected unweighted controls
      glm::dvec4 q = m * glm::dvec4(c.position, 1.0);  // q.w > 0 follows from h.w >= 0.05
      double nx = q.x / q.w, ny = q.y / q.w;
      pp.ndcX0 = std::min(pp.ndcX0, nx);
      pp.ndcX1 = std::max(pp.ndcX1, nx);
      pp.ndcY0 = std::min(pp.ndcY0, ny);
      pp.ndcY1 = std::max(pp.ndcY1, ny);
    }
  }

  if (patch.trims.size() > 16) {
    invalidPatch("more than 16 trim loops");
  }
  for (const TrimLoopSoft &loop : patch.trims) {
    if (loop.curves.empty() || loop.curves.size() > 32) {
      invalidPatch("trim loop curve count outside [1,32]");
    }
    std::vector<TrimCurvePrep> prepared;
    prepared.reserve(loop.curves.size());
    for (size_t ci = 0; ci < loop.curves.size(); ++ci) {
      const TrimCurveSoft &curve = loop.curves[ci];
      for (const glm::dvec2 &c : curve.control) {
        if (!std::isfinite(c.x) || !std::isfinite(c.y) || c.x < 0.0 || c.x > 1.0 || c.y < 0.0 ||
            c.y > 1.0) {
          invalidPatch("trim control not finite or outside [0,1]^2");
        }
      }
      bool zeroLength = true;
      for (int k = 1; k < 4; ++k) {
        if (curve.control[k] != curve.control[0]) {
          zeroLength = false;
        }
      }
      if (zeroLength) {
        invalidPatch("zero-length trim curve");
      }
      const TrimCurveSoft &next = loop.curves[(ci + 1) % loop.curves.size()];
      if (std::fabs(curve.control[3].x - next.control[0].x) > 1e-10 ||
          std::fabs(curve.control[3].y - next.control[0].y) > 1e-10) {
        invalidPatch("broken trim loop join");
      }
      TrimCurvePrep cv;
      for (int axis = 0; axis < 2; ++axis) {
        const double b0 = curve.control[0][axis], b1 = curve.control[1][axis];
        const double b2 = curve.control[2][axis], b3 = curve.control[3][axis];
        double *dst = axis == 0 ? cv.ax : cv.ay;
        dst[0] = b0;
        dst[1] = -3.0 * b0 + 3.0 * b1;
        dst[2] = 3.0 * b0 - 6.0 * b1 + 3.0 * b2;
        dst[3] = -b0 + 3.0 * b1 - 3.0 * b2 + b3;
      }
      prepared.push_back(cv);
    }
    pp.loops.push_back(std::move(prepared));
  }
  return pp;
}

struct PatchRootHit {
  double depth;
  double u, v;
  float fragW;
  glm::vec3 normal;
  bool frontFacing;
  uint32_t patchIndex;
  uint64_t patchId;
};

}  // namespace

// ---------------------------------------------------------------------------
// RendererSoft::drawTrimmedPatches
// ---------------------------------------------------------------------------

PatchDrawStatsSoft RendererSoft::drawTrimmedPatches(const std::vector<TrimmedPatchSoft> &patches,
                                                    const glm::dmat4 &worldToClip,
                                                    const PatchOptionsSoft &options) {
  PatchDrawStatsSoft stats{};

  // ---- entire-call state validation (before any work or writes) ----
  if (!fbo_ || !fbo_->isColorReady() || !fbo_->isDepthReady()) {
    invalidPatch("need a framebuffer with color and depth attachments");
  }
  auto colorBuf = fbo_->getColorBuffer();
  auto depthBuf = fbo_->getDepthBuffer();
  if (!colorBuf || !colorBuf->buffer || colorBuf->multiSample || !depthBuf || !depthBuf->buffer ||
      depthBuf->multiSample) {
    invalidPatch("need a valid single-sample color+depth target");
  }
  const int targetW = colorBuf->width;
  const int targetH = colorBuf->height;
  if (targetW <= 0 || targetH <= 0 || depthBuf->width != targetW || depthBuf->height != targetH) {
    invalidPatch("color/depth attachment size mismatch");
  }
  if (!shaderProgram_) {
    invalidPatch("no shader program bound");
  }
  if (!renderState_) {
    invalidPatch("no pipeline state bound");
  }
  if (!(viewport_.width > 0.f) || !(viewport_.height > 0.f) || viewport_.x < 0.f || viewport_.y < 0.f ||
      viewport_.x + viewport_.width > (float) targetW ||
      viewport_.y + viewport_.height > (float) targetH) {
    invalidPatch("viewport not wholly within the target");
  }
  if (!std::isfinite(options.uvTolerance) || options.uvTolerance <= 0.0) {
    invalidPatch("invalid uvTolerance");
  }
  if (!std::isfinite(options.residualTolerance) || options.residualTolerance <= 0.0) {
    invalidPatch("invalid residualTolerance");
  }
  if (options.maxBoxes < 1) {
    invalidPatch("invalid maxBoxes");
  }
  if (patches.empty()) {
    return stats;  // valid no-op
  }
  for (int c = 0; c < 4; ++c) {
    for (int r = 0; r < 4; ++r) {
      if (!std::isfinite(worldToClip[c][r])) {
        invalidPatch("worldToClip not finite");
      }
    }
  }
  {
    double det = glm::determinant(worldToClip);
    if (!std::isfinite(det) || det == 0.0) {
      invalidPatch("worldToClip not invertible");
    }
  }

  std::vector<PreparedPatch> prepared;
  prepared.reserve(patches.size());
  for (size_t i = 0; i < patches.size(); ++i) {
    prepared.push_back(preparePatch(patches[i], worldToClip, i));
  }

  fboColor_ = colorBuf;
  fboDepth_ = depthBuf;

  // ---- phase 1: all root and trim decisions, before any shader call/write ----
  uint64_t boxes = 0;
  const int px0 = std::max(0, (int) std::ceil((double) viewport_.x - 0.5));
  const int py0 = std::max(0, (int) std::ceil((double) viewport_.y - 0.5));
  const int px1 = std::min(targetW - 1, (int) std::floor((double) viewport_.x + viewport_.width - 0.5));
  const int py1 = std::min(targetH - 1, (int) std::floor((double) viewport_.y + viewport_.height - 0.5));

  std::vector<std::vector<PatchRootHit>> hits((size_t) targetW * (size_t) targetH);

  for (const PreparedPatch &pp : prepared) {
    // conservative pixel range from the projected-control NDC bounds
    double sx0 = pp.ndcX0 * viewport_.innerP.x + viewport_.innerO.x;
    double sx1 = pp.ndcX1 * viewport_.innerP.x + viewport_.innerO.x;
    double sy0 = pp.ndcY0 * viewport_.innerP.y + viewport_.innerO.y;
    double sy1 = pp.ndcY1 * viewport_.innerP.y + viewport_.innerO.y;
    int x0 = std::max(px0, (int) std::ceil(sx0 - 0.5 - 1e-7));
    int x1 = std::min(px1, (int) std::floor(sx1 - 0.5 + 1e-7));
    int y0 = std::max(py0, (int) std::ceil(sy0 - 0.5 - 1e-7));
    int y1 = std::min(py1, (int) std::floor(sy1 - 0.5 + 1e-7));
    if (x0 > x1 || y0 > y1) {
      continue;
    }
    for (int y = y0; y <= y1; ++y) {
      for (int x = x0; x <= x1; ++x) {
        double ndcX = ((x + 0.5) - viewport_.innerO.x) / viewport_.innerP.x;
        double ndcY = ((y + 0.5) - viewport_.innerO.y) / viewport_.innerP.y;
        Grid44 fx, fy;
        double topScale = 1.0;
        for (int i = 0; i < 4; ++i) {
          for (int j = 0; j < 4; ++j) {
            fx.a[i][j] = pp.h[0].a[i][j] - ndcX * pp.h[3].a[i][j];
            fy.a[i][j] = pp.h[1].a[i][j] - ndcY * pp.h[3].a[i][j];
            topScale = std::max(topScale, std::fabs(fx.a[i][j]));
            topScale = std::max(topScale, std::fabs(fy.a[i][j]));
          }
        }
        PixelSolver solver{&fx, &fy, &pp.h[3], options.uvTolerance, options.residualTolerance,
                           topScale, options.maxBoxes, &boxes, {}};
        solvePixelRoots(solver);

        // deduplicate the same parameter root found by adjacent boxes
        auto &found = solver.roots;
        std::sort(found.begin(), found.end());
        std::vector<std::pair<double, double>> roots;
        for (const auto &r : found) {
          if (!roots.empty() && std::fabs(r.first - roots.back().first) <= 1e-6 &&
              std::fabs(r.second - roots.back().second) <= 1e-6) {
            continue;
          }
          roots.push_back(r);
        }
        stats.roots += roots.size();

        for (const auto &r : roots) {
          double u = r.first, v = r.second;
          double w = evalGrid(pp.h[3], u, v);
          double zNdc = evalGrid(pp.h[2], u, v) / w;
          if (!(zNdc >= -1e-12 && zNdc <= 1.0 + 1e-12)) {
            continue;  // near/far clipping per actual root
          }
          if (!pp.loops.empty()) {
            ++stats.trimTests;
            if (!trimKeepsRoot(pp.loops, u, v, options.uvTolerance, boxes, options.maxBoxes)) {
              continue;
            }
          }
          // facing from the sign of the projected screen Jacobian
          double j00 = evalGridDerU(fx, u, v), j01 = evalGridDerV(fx, u, v);
          double j10 = evalGridDerU(fy, u, v), j11 = evalGridDerV(fy, u, v);
          double detJ = j00 * j11 - j01 * j10;
          // world-space normal from the rational surface partials
          double P[3], Pu[3], Pv[3];
          for (int k = 0; k < 3; ++k) {
            P[k] = evalGrid(pp.wp[k], u, v);
            Pu[k] = evalGridDerU(pp.wp[k], u, v);
            Pv[k] = evalGridDerV(pp.wp[k], u, v);
          }
          double w0 = evalGrid(pp.ww, u, v);
          double wu = evalGridDerU(pp.ww, u, v);
          double wv = evalGridDerV(pp.ww, u, v);
          double iw2 = 1.0 / (w0 * w0);
          glm::dvec3 su((Pu[0] * w0 - P[0] * wu) * iw2, (Pu[1] * w0 - P[1] * wu) * iw2,
                        (Pu[2] * w0 - P[2] * wu) * iw2);
          glm::dvec3 sv((Pv[0] * w0 - P[0] * wv) * iw2, (Pv[1] * w0 - P[1] * wv) * iw2,
                        (Pv[2] * w0 - P[2] * wv) * iw2);
          glm::dvec3 n = glm::cross(su, sv);
          double nLen = glm::length(n);
          if (!(nLen > 0.0) || !std::isfinite(nLen)) {
            throw std::runtime_error("drawTrimmedPatches: singular surface normal at root");
          }
          n /= nLen;

          PatchRootHit hit;
          hit.depth = zNdc * viewport_.innerP.z + viewport_.innerO.z;
          hit.u = u;
          hit.v = v;
          hit.fragW = (float) (1.0 / w);
          hit.normal = glm::vec3((float) n.x, (float) n.y, (float) n.z);
          hit.frontFacing = detJ > 0.0;
          hit.patchIndex = (uint32_t) pp.index;
          hit.patchId = pp.src->id;
          hits[(size_t) y * targetW + x].push_back(hit);
        }
      }
    }
  }
  stats.boxes = boxes;

  // ---- phase 2: ordered shading against the live attachments ----
  size_t varyingsCnt = shaderProgram_->getShaderVaryingsSize() / sizeof(float);
  size_t varyingsAligned = MemoryUtils::alignedSize(varyingsCnt * sizeof(float)) / sizeof(float);
  size_t varyingsBufCnt = varyingsAligned > 0 ? varyingsAligned : 4;
  auto varyingsZero = MemoryUtils::makeAlignedBuffer<float>(varyingsBufCnt);
  for (size_t i = 0; i < varyingsBufCnt; ++i) {
    varyingsZero.get()[i] = 0.f;
  }
  shaderProgram_->prepareFragmentShader();
  shaderProgram_->bindFragmentShaderVaryings(varyingsZero.get());
  ShaderBuiltin &builtin = shaderProgram_->getShaderBuiltin();
  builtin.dfCtx.p0 = varyingsZero.get();
  builtin.dfCtx.p1 = varyingsZero.get();
  builtin.dfCtx.p2 = varyingsZero.get();
  builtin.dfCtx.p3 = varyingsZero.get();

  for (int y = py0; y <= py1; ++y) {
    for (int x = px0; x <= px1; ++x) {
      auto &list = hits[(size_t) y * targetW + x];
      if (list.empty()) {
        continue;
      }
      std::sort(list.begin(), list.end(), [](const PatchRootHit &a, const PatchRootHit &b) {
        if (a.depth != b.depth) {
          return a.depth < b.depth;
        }
        if (a.patchIndex != b.patchIndex) {
          return a.patchIndex < b.patchIndex;
        }
        if (a.u != b.u) {
          return a.u < b.u;
        }
        return a.v < b.v;
      });
      for (const PatchRootHit &hit : list) {
        if (renderState_->cullFace && !hit.frontFacing) {
          continue;  // existing face-cull state
        }
        float zc = glm::clamp((float) hit.depth, viewport_.absMinDepth, viewport_.absMaxDepth);
        if (renderState_->depthTest && fboDepth_) {
          float *zPtr = getFrameDepth(x, y, 0);
          if (!(zPtr && DepthTest(zc, *zPtr, renderState_->depthFunc))) {
            continue;  // depth failed: fragment shader is not executed
          }
        }
        builtin.discard = false;
        builtin.FragCoord = glm::vec4((float) x + 0.5f, (float) y + 0.5f, zc, hit.fragW);
        builtin.FrontFacing = hit.frontFacing;
        builtin.PatchCoord = glm::vec2((float) hit.u, (float) hit.v);
        builtin.PatchNormal = hit.normal;
        builtin.PatchId = hit.patchId;
        ++stats.shadedRoots;
        shaderProgram_->execFragmentShader();
        if (builtin.discard) {
          continue;  // nothing committed; later roots remain visible
        }
        if (renderState_->depthTest && fboDepth_ && renderState_->depthMask) {
          float *zPtr = getFrameDepth(x, y, 0);
          if (zPtr) {
            *zPtr = zc;
          }
        }
        glm::vec4 color = glm::clamp(builtin.FragColor, 0.f, 1.f);
        if (renderState_->blend) {
          glm::vec4 dst(0.f);
          auto *ptr = getFrameColor(x, y, 0);
          if (ptr) {
            dst = glm::vec4(*ptr) / 255.f;
          }
          color = calcBlendColor(color, dst, renderState_->blendParams);
        }
        setFrameColor(x, y, RGBA(color * 255.f), 0);
        break;  // only the first accepted root is submitted
      }
    }
  }
  return stats;
}

}  // namespace SoftGL

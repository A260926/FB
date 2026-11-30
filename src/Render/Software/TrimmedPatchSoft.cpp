/*
 * SoftGLRender
 * @author 	: keith@robot9.me
 *
 * Trimmed rational bicubic Bezier patch drawing.
 *
 * For each covered pixel center the projected patch equations
 *   F1(u,v) = clip.x - ndcX * clip.w = 0
 *   F2(u,v) = clip.y - ndcY * clip.w = 0
 * are bi-cubic polynomials in Bernstein form (clip = worldToClip * H, with H the
 * homogeneous rational control points). All isolated regular roots in [0,1]^2 are
 * isolated with conservative Bernstein subdivision and certified with an
 * interval (Krawczyk) Newton step, then refined by Newton iteration. Roots are
 * filtered by exact cubic-Bezier trim loop winding numbers (horizontal ray,
 * half-open endpoint ownership, tangents never double counted) and processed
 * front-to-back through the bound software fragment shader, depth test and
 * blending. All root/trim decisions complete before any shader invocation or
 * attachment write; unresolvable configurations raise std::runtime_error and
 * invalid input raises std::invalid_argument, both before any write.
 */

#include "Render/Software/RendererSoft.h"
#include "Render/Software/ShaderProgramSoft.h"
#include "Render/Software/FramebufferSoft.h"
#include "Render/Software/TextureSoft.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace SoftGL {

// defined in RendererSoft.cpp (DepthSoft.h / BlendSoft.h are not inline-safe
// across translation units); reused so patches share the exact depth compare
// and blend behavior of the existing pipeline
bool DepthTest(float &a, float &b, DepthFunction func);
glm::vec4 calcBlendColor(glm::vec4 &src, glm::vec4 &dst, const BlendParameters &params);

namespace {

constexpr double kMinBoxWidth = 1e-11;   // terminal box width for "unresolved"
constexpr double kRootDedupEps = 1e-5;   // merge duplicates from sibling boxes
constexpr double kJoinEps = 1e-10;       // trim loop join tolerance (contract)
constexpr double kSnapEps = 1e-9;        // curve parameter endpoint snap
constexpr double kKrawczykInflate = 1e-9;

// ---------------------------------------------------------------------------
// scalar interval (roundoff-padded, used only to certify well separated roots)
// ---------------------------------------------------------------------------
struct Ival {
  double lo, hi;
};

inline Ival iAdd(Ival a, Ival b) { return {a.lo + b.lo, a.hi + b.hi}; }

inline Ival iScale(Ival a, double s) {
  if (s >= 0) return {a.lo * s, a.hi * s};
  return {a.hi * s, a.lo * s};
}

inline Ival iMul(Ival a, Ival b) {
  double p0 = a.lo * b.lo, p1 = a.lo * b.hi, p2 = a.hi * b.lo, p3 = a.hi * b.hi;
  double lo = std::min(std::min(p0, p1), std::min(p2, p3));
  double hi = std::max(std::max(p0, p1), std::max(p2, p3));
  return {lo, hi};
}

inline void iPad(Ival &a) {
  double c = std::max(std::fabs(a.lo), std::fabs(a.hi));
  double e = 1e-12 * (1.0 + c);
  a.lo -= e;
  a.hi += e;
}

// ---------------------------------------------------------------------------
// Bernstein basis evaluation (de Casteljau)
// ---------------------------------------------------------------------------
inline double bernEval(const double *c, int n, double t) {
  double tmp[8];
  for (int i = 0; i < n; i++) tmp[i] = c[i];
  double s = 1.0 - t;
  for (int r = n - 1; r > 0; --r) {
    for (int i = 0; i < r; i++) tmp[i] = s * tmp[i] + t * tmp[i + 1];
  }
  return tmp[0];
}

// tensor-product bi-cubic Bernstein polynomial on [0,1]^2, c[i][j], i = u index
struct Poly44 {
  double c[4][4];
};

inline double eval44(const Poly44 &p, double u, double v) {
  double rows[4];
  for (int j = 0; j < 4; j++) {
    double col[4] = {p.c[0][j], p.c[1][j], p.c[2][j], p.c[3][j]};
    rows[j] = bernEval(col, 4, u);
  }
  return bernEval(rows, 4, v);
}

inline double eval44du(const Poly44 &p, double u, double v) {
  double rows[4];
  for (int j = 0; j < 4; j++) {
    double d[3] = {3.0 * (p.c[1][j] - p.c[0][j]),
                   3.0 * (p.c[2][j] - p.c[1][j]),
                   3.0 * (p.c[3][j] - p.c[2][j])};
    rows[j] = bernEval(d, 3, u);
  }
  return bernEval(rows, 4, v);
}

inline double eval44dv(const Poly44 &p, double u, double v) {
  double rows[4];
  for (int j = 0; j < 3; j++) {
    double col[4] = {3.0 * (p.c[0][j + 1] - p.c[0][j]),
                     3.0 * (p.c[1][j + 1] - p.c[1][j]),
                     3.0 * (p.c[2][j + 1] - p.c[2][j]),
                     3.0 * (p.c[3][j + 1] - p.c[3][j])};
    rows[j] = bernEval(col, 4, u);
  }
  return bernEval(rows, 3, v);
}

inline bool hullExcludesZero(const Poly44 &p) {
  double lo = p.c[0][0], hi = p.c[0][0];
  for (const auto &row : p.c) {
    for (double v : row) {
      lo = std::min(lo, v);
      hi = std::max(hi, v);
    }
  }
  return lo > 0.0 || hi < 0.0;
}

inline void splitU(const Poly44 &in, Poly44 &lo, Poly44 &hi) {
  for (int j = 0; j < 4; j++) {
    double c0 = in.c[0][j], c1 = in.c[1][j], c2 = in.c[2][j], c3 = in.c[3][j];
    double c01 = 0.5 * (c0 + c1), c12 = 0.5 * (c1 + c2), c23 = 0.5 * (c2 + c3);
    double c012 = 0.5 * (c01 + c12), c123 = 0.5 * (c12 + c23);
    double c0123 = 0.5 * (c012 + c123);
    lo.c[0][j] = c0;    lo.c[1][j] = c01;   lo.c[2][j] = c012;  lo.c[3][j] = c0123;
    hi.c[0][j] = c0123; hi.c[1][j] = c123;  hi.c[2][j] = c23;   hi.c[3][j] = c3;
  }
}

inline void splitV(const Poly44 &in, Poly44 &lo, Poly44 &hi) {
  for (int i = 0; i < 4; i++) {
    double c0 = in.c[i][0], c1 = in.c[i][1], c2 = in.c[i][2], c3 = in.c[i][3];
    double c01 = 0.5 * (c0 + c1), c12 = 0.5 * (c1 + c2), c23 = 0.5 * (c2 + c3);
    double c012 = 0.5 * (c01 + c12), c123 = 0.5 * (c12 + c23);
    double c0123 = 0.5 * (c012 + c123);
    lo.c[i][0] = c0;    lo.c[i][1] = c01;   lo.c[i][2] = c012;  lo.c[i][3] = c0123;
    hi.c[i][0] = c0123; hi.c[i][1] = c123;  hi.c[i][2] = c23;   hi.c[i][3] = c3;
  }
}

// ---------------------------------------------------------------------------
// generic univariate Bernstein root isolation (used for trim distance quintic
// and as certified fallback for the trim crossing cubic)
// ---------------------------------------------------------------------------
void isolateBernsteinRoots(const double *coeffs, int n, // degree n-1
                           std::vector<double> &out,
                           uint64_t &boxes, uint64_t maxBoxes) {
  struct Node {
    double c[8];
    double lo, hi;
    int n;
  };
  std::vector<Node> stack;
  Node root{};
  root.lo = 0.0;
  root.hi = 1.0;
  root.n = n;
  for (int i = 0; i < n; i++) root.c[i] = coeffs[i];
  stack.push_back(root);

  while (!stack.empty()) {
    Node nd = stack.back();
    stack.pop_back();
    if (++boxes > maxBoxes) {
      throw std::runtime_error("drawTrimmedPatches: box budget exceeded in trim isolation");
    }
    double mn = nd.c[0], mx = nd.c[0];
    for (int i = 1; i < nd.n; i++) {
      mn = std::min(mn, nd.c[i]);
      mx = std::max(mx, nd.c[i]);
    }
    if (mn > 0.0 || mx < 0.0) continue;
    if (nd.hi - nd.lo <= 1e-9) {
      out.push_back(0.5 * (nd.lo + nd.hi));
      continue;
    }
    // de Casteljau split at midpoint
    Node left{}, right{};
    left.n = right.n = nd.n;
    double tmp[8][8];
    for (int i = 0; i < nd.n; i++) tmp[0][i] = nd.c[i];
    for (int r = 1; r < nd.n; r++) {
      for (int i = 0; i + r < nd.n; i++) {
        tmp[r][i] = 0.5 * (tmp[r - 1][i] + tmp[r - 1][i + 1]);
      }
    }
    for (int i = 0; i < nd.n; i++) {
      left.c[i] = tmp[i][0];
      right.c[i] = tmp[nd.n - 1 - i][i];
    }
    double mid = 0.5 * (nd.lo + nd.hi);
    left.lo = nd.lo;
    left.hi = mid;
    right.lo = mid;
    right.hi = nd.hi;
    stack.push_back(left);
    stack.push_back(right);
  }

  // merge duplicates found on shared box boundaries
  std::sort(out.begin(), out.end());
  size_t w = 0;
  for (size_t i = 0; i < out.size(); i++) {
    if (w > 0 && out[i] - out[w - 1] <= 2e-9) continue;
    out[w++] = out[i];
  }
  out.resize(w);
}

// real roots of c3 x^3 + c2 x^2 + c1 x + c0 = 0 (closed form)
std::vector<double> solveCubicReal(double c3, double c2, double c1, double c0) {
  double m = std::max(std::max(std::fabs(c3), std::fabs(c2)),
                      std::max(std::fabs(c1), std::fabs(c0)));
  if (m == 0.0) return {};
  std::vector<double> roots;
  if (std::fabs(c3) <= 1e-14 * m) {
    if (std::fabs(c2) <= 1e-14 * m) {
      if (std::fabs(c1) <= 1e-14 * m) return {};
      roots.push_back(-c0 / c1);
      return roots;
    }
    double d = c1 * c1 - 4.0 * c2 * c0;
    if (d < 0.0) {
      if (d > -1e-12 * m * m) d = 0.0;
      else return {};
    }
    double sd = std::sqrt(d);
    double q = -0.5 * (c1 + (c1 >= 0.0 ? sd : -sd));
    if (q != 0.0) {
      roots.push_back(q / c2);
      roots.push_back(c0 / q);
    } else {
      roots.push_back(0.0);  // c1 == 0 and d == 0: double root at 0
    }
    return roots;
  }
  double a = c2 / c3, b = c1 / c3, c = c0 / c3;
  double p = b - a * a / 3.0;
  double q = 2.0 * a * a * a / 27.0 - a * b / 3.0 + c;
  double shift = a / 3.0;
  if (std::fabs(p) <= 1e-13 * (1.0 + std::fabs(b)) &&
      std::fabs(q) <= 1e-13 * (1.0 + std::fabs(c))) {
    roots.push_back(-shift);  // triple root
    return roots;
  }
  double disc = q * q / 4.0 + p * p * p / 27.0;
  double tol = 1e-12 * (1.0 + std::fabs(q * q / 4.0) + std::fabs(p * p * p / 27.0));
  if (disc > tol) {
    double sd = std::sqrt(disc);
    roots.push_back(std::cbrt(-q / 2.0 + sd) + std::cbrt(-q / 2.0 - sd) - shift);
  } else {
    double rp = std::sqrt(-p / 3.0);
    double arg = (3.0 * q / (2.0 * p)) * std::sqrt(-3.0 / p);
    arg = std::max(-1.0, std::min(1.0, arg));
    double phi = std::acos(arg) / 3.0;
    for (int k = 0; k < 3; k++) {
      roots.push_back(2.0 * rp * std::cos(phi - 2.0 * 3.14159265358979323846 * k / 3.0) - shift);
    }
  }
  return roots;
}

// ---------------------------------------------------------------------------
// trim curve helpers
// ---------------------------------------------------------------------------

// convex hull of the 4 control points, then distance from p to that hull
double controlHullDistance(const TrimCurveSoft &cv, const glm::dvec2 &p) {
  glm::dvec2 pts[4] = {cv.control[0], cv.control[1], cv.control[2], cv.control[3]};
  std::sort(pts, pts + 4, [](const glm::dvec2 &a, const glm::dvec2 &b) {
    return a.x < b.x || (a.x == b.x && a.y < b.y);
  });
  // monotone chain
  glm::dvec2 hull[8];
  int hc = 0;
  auto cross = [](const glm::dvec2 &o, const glm::dvec2 &a, const glm::dvec2 &b) {
    return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
  };
  for (int rep = 0; rep < 2; rep++) {
    int base = hc;
    for (int i = 0; i < 4; i++) {
      const glm::dvec2 &pt = rep == 0 ? pts[i] : pts[3 - i];
      while (hc - base >= 2 && cross(hull[hc - 2], hull[hc - 1], pt) <= 0) hc--;
      hull[hc++] = pt;
    }
    hc--;  // last point repeats the start of the other chain
  }
  if (hc < 3) {
    // degenerate hull (collinear / coincident controls): distance to segment chain
    double best = std::numeric_limits<double>::max();
    for (int i = 0; i < 3; i++) {
      glm::dvec2 a = cv.control[i], b = cv.control[i + 1];
      glm::dvec2 ab = b - a;
      double len2 = glm::dot(ab, ab);
      double t = len2 > 0 ? glm::dot(p - a, ab) / len2 : 0.0;
      t = std::max(0.0, std::min(1.0, t));
      best = std::min(best, glm::length(p - (a + t * ab)));
    }
    return best;
  }
  // inside test (hull vertices are CCW)
  bool inside = true;
  for (int i = 0; i < hc; i++) {
    if (cross(hull[i], hull[(i + 1) % hc], p) < 0) {
      inside = false;
      break;
    }
  }
  if (inside) return 0.0;
  double best = std::numeric_limits<double>::max();
  for (int i = 0; i < hc; i++) {
    glm::dvec2 a = hull[i], b = hull[(i + 1) % hc];
    glm::dvec2 ab = b - a;
    double len2 = glm::dot(ab, ab);
    double t = len2 > 0 ? glm::dot(p - a, ab) / len2 : 0.0;
    t = std::max(0.0, std::min(1.0, t));
    best = std::min(best, glm::length(p - (a + t * ab)));
  }
  return best;
}

// exact squared distance from p to the cubic Bezier curve (roots of the
// quintic derivative of |C(t)-p|^2 isolated in Bernstein form)
double pointCurveDist2(const TrimCurveSoft &cv, const glm::dvec2 &p,
                       uint64_t &boxes, uint64_t maxBoxes) {
  double dx[4], dy[4];
  for (int i = 0; i < 4; i++) {
    dx[i] = cv.control[i].x - p.x;
    dy[i] = cv.control[i].y - p.y;
  }
  double ddx[3], ddy[3];
  for (int i = 0; i < 3; i++) {
    ddx[i] = 3.0 * (cv.control[i + 1].x - cv.control[i].x);
    ddy[i] = 3.0 * (cv.control[i + 1].y - cv.control[i].y);
  }
  // product of degree-3 (C-p) and degree-2 C' in Bernstein basis -> degree 5
  static const double b3[4] = {1, 3, 3, 1};
  static const double b2[3] = {1, 2, 1};
  static const double b5[6] = {1, 5, 10, 10, 5, 1};
  double h[6] = {0, 0, 0, 0, 0, 0};
  for (int i = 0; i < 4; i++) {
    for (int j = 0; j < 3; j++) {
      double w = b3[i] * b2[j] / b5[i + j];
      h[i + j] += w * (dx[i] * ddx[j] + dy[i] * ddy[j]);
    }
  }
  std::vector<double> crit;
  isolateBernsteinRoots(h, 6, crit, boxes, maxBoxes);
  crit.push_back(0.0);
  crit.push_back(1.0);
  double best = std::numeric_limits<double>::max();
  for (double t : crit) {
    if (t < 0.0 || t > 1.0) continue;
    double cx[4] = {cv.control[0].x, cv.control[1].x, cv.control[2].x, cv.control[3].x};
    double cy[4] = {cv.control[0].y, cv.control[1].y, cv.control[2].y, cv.control[3].y};
    double ex = bernEval(cx, 4, t) - p.x;
    double ey = bernEval(cy, 4, t) - p.y;
    best = std::min(best, ex * ex + ey * ey);
  }
  return best;
}

// roots of y(t) = py on one trim curve, t in [0,1], endpoints snapped
std::vector<double> trimCrossingRoots(const TrimCurveSoft &cv, double py,
                                      uint64_t &boxes, uint64_t maxBoxes) {
  double cy[4] = {cv.control[0].y, cv.control[1].y, cv.control[2].y, cv.control[3].y};
  double a0 = cy[0] - py;
  double a1 = 3.0 * (cy[1] - cy[0]);
  double a2 = 3.0 * (cy[0] - 2.0 * cy[1] + cy[2]);
  double a3 = -cy[0] + 3.0 * cy[1] - 3.0 * cy[2] + cy[3];

  std::vector<double> roots = solveCubicReal(a3, a2, a1, a0);
  std::vector<double> out;
  bool bad = false;
  for (double t : roots) {
    // polish on the power basis
    for (int it = 0; it < 3; it++) {
      double f = ((a3 * t + a2) * t + a1) * t + a0;
      double df = (3.0 * a3 * t + 2.0 * a2) * t + a1;
      if (df != 0.0) t -= f / df;
    }
    if (t < -kSnapEps || t > 1.0 + kSnapEps) continue;
    if (t < kSnapEps) t = 0.0;
    else if (t > 1.0 - kSnapEps) t = 1.0;
    double residual = bernEval(cy, 4, t) - py;
    if (std::fabs(residual) > 1e-7) {
      bad = true;
      break;
    }
    out.push_back(t);
  }
  if (bad) {
    // certified fallback: isolate on the Bernstein coefficients directly
    double shifted[4] = {cy[0] - py, cy[1] - py, cy[2] - py, cy[3] - py};
    out.clear();
    isolateBernsteinRoots(shifted, 4, out, boxes, maxBoxes);
  }
  // consume at least one box unit per isolated root (closed-form certificate)
  boxes += std::max<size_t>(1, out.size());
  if (boxes > maxBoxes) {
    throw std::runtime_error("drawTrimmedPatches: box budget exceeded in trim classification");
  }
  std::sort(out.begin(), out.end());
  std::vector<double> dedup;
  for (double t : out) {
    if (!dedup.empty() && t - dedup.back() <= kSnapEps) continue;
    dedup.push_back(t);
  }
  return dedup;
}

inline double curveX(const TrimCurveSoft &cv, double t) {
  double cx[4] = {cv.control[0].x, cv.control[1].x, cv.control[2].x, cv.control[3].x};
  return bernEval(cx, 4, t);
}

inline double curveY(const TrimCurveSoft &cv, double t) {
  double cy[4] = {cv.control[0].y, cv.control[1].y, cv.control[2].y, cv.control[3].y};
  return bernEval(cy, 4, t);
}

// oriented winding number of one closed loop around (px, py), horizontal ray
// in +u direction; tangents are never counted twice, endpoints are owned
// half-open (t in [0,1) of each curve, junctions merged into runs).
int loopWinding(const TrimLoopSoft &loop, double px, double py,
                uint64_t &boxes, uint64_t maxBoxes) {
  const int n = (int) loop.curves.size();
  std::vector<double> events;  // global loop parameter in [0, n)
  for (int k = 0; k < n; k++) {
    const TrimCurveSoft &cv = loop.curves[k];
    // curve identically on the ray line: contributes no crossings
    bool onRay = true;
    for (int i = 0; i < 4; i++) {
      if (std::fabs(cv.control[i].y - py) > 1e-12) {
        onRay = false;
        break;
      }
    }
    if (onRay) continue;
    std::vector<double> roots = trimCrossingRoots(cv, py, boxes, maxBoxes);
    for (double t : roots) {
      double g = k + t;
      if (g >= (double) n) g -= (double) n;  // t == 1 belongs to next curve's 0
      events.push_back(g);
    }
  }
  if (events.empty()) return 0;
  std::sort(events.begin(), events.end());

  // merge events into runs (gaps <= runEps, cyclically); rotate the sorted
  // events so the largest gap wraps around instead of splitting a run
  const double runEps = 1e-8;
  const int m = (int) events.size();
  int startIdx = 0;
  {
    double bestGap = -1.0;
    for (int i = 0; i < m; i++) {
      double nxt = (i + 1 < m) ? events[i + 1] : events[0] + n;
      double gap = nxt - events[i];
      if (gap > bestGap) {
        bestGap = gap;
        startIdx = i + 1;
      }
    }
    if (startIdx >= m) startIdx -= m;
  }
  std::vector<double> ev;
  ev.reserve(m);
  for (int k = 0; k < m; k++) {
    int idx = startIdx + k;
    double off = 0.0;
    if (idx >= m) {
      idx -= m;
      off = (double) n;
    }
    ev.push_back(events[idx] + off);
  }
  std::vector<std::pair<double, double>> runs;  // [start, end] global params
  {
    double runStart = ev[0];
    double prev = ev[0];
    for (int k = 1; k < m; k++) {
      if (ev[k] - prev > runEps) {
        runs.emplace_back(runStart, prev);
        runStart = ev[k];
      }
      prev = ev[k];
    }
    runs.emplace_back(runStart, prev);
  }

  auto evalYAt = [&](double g) -> double {
    g = std::fmod(g, (double) n);
    if (g < 0) g += n;
    int k = (int) g;
    if (k >= n) k = n - 1;
    double t = g - k;
    return curveY(loop.curves[k], t) - py;
  };
  auto evalXAt = [&](double g) -> double {
    g = std::fmod(g, (double) n);
    if (g < 0) g += n;
    int k = (int) g;
    if (k >= n) k = n - 1;
    double t = g - k;
    return curveX(loop.curves[k], t);
  };
  auto gapSign = [&](double from, double to) -> int {
    // sample sign of y-py inside the open gap (from, to)
    for (double f : {0.5, 1.0 / 3.0, 2.0 / 3.0, 0.25, 0.75}) {
      double g = from + (to - from) * f;
      double v = evalYAt(g);
      if (std::fabs(v) > 1e-11) return v > 0 ? 1 : -1;
    }
    return 0;
  };

  int winding = 0;
  for (size_t i = 0; i < runs.size(); i++) {
    double runEnd = runs[i].second;
    double nextStart = (i + 1 < runs.size()) ? runs[i + 1].first : runs[0].first + n;
    double prevEnd = (i > 0) ? runs[i - 1].second : runs.back().second - n;
    double runStart = runs[i].first;
    int signBefore = gapSign(prevEnd, runStart);
    int signAfter = gapSign(runEnd, nextStart);
    if (signBefore == 0 || signAfter == 0 || signBefore == signAfter) continue;
    double x = evalXAt(0.5 * (runStart + runEnd));
    if (x >= px - 1e-12) {
      winding += (signBefore < 0) ? 1 : -1;
    }
  }
  return winding;
}

// ---------------------------------------------------------------------------
// 2D projected-patch root solver
// ---------------------------------------------------------------------------
struct RootUV {
  double u, v;
};

struct Solver2D {
  Poly44 f1, f2;  // global, on [0,1]^2
  double uvTol;
  double resTol;
  uint64_t maxBoxes;
  uint64_t &boxes;
  std::vector<RootUV> roots;

  Solver2D(double uv, double res, uint64_t maxB, uint64_t &counter)
      : uvTol(uv), resTol(res), maxBoxes(maxB), boxes(counter) {}

  void evalF(double u, double v, double &r1, double &r2) const {
    r1 = eval44(f1, u, v);
    r2 = eval44(f2, u, v);
  }

  void evalJ(double u, double v, double J[2][2]) const {
    J[0][0] = eval44du(f1, u, v);
    J[0][1] = eval44dv(f1, u, v);
    J[1][0] = eval44du(f2, u, v);
    J[1][1] = eval44dv(f2, u, v);
  }

  bool newton(double &u, double &v) const {
    double du = 0.0, dv = 0.0;
    for (int it = 0; it < 80; it++) {
      double r1, r2;
      evalF(u, v, r1, r2);
      if (it > 0 && std::fabs(r1) <= resTol && std::fabs(r2) <= resTol &&
          std::fabs(du) <= uvTol * 0.1 && std::fabs(dv) <= uvTol * 0.1) {
        return true;
      }
      double J[2][2];
      evalJ(u, v, J);
      double det = J[0][0] * J[1][1] - J[0][1] * J[1][0];
      double js = std::max(std::max(std::fabs(J[0][0]), std::fabs(J[0][1])),
                           std::max(std::fabs(J[1][0]), std::fabs(J[1][1])));
      if (!(std::fabs(det) > 1e-14 * js * js)) return false;
      du = (J[1][1] * r1 - J[0][1] * r2) / det;
      dv = (-J[1][0] * r1 + J[0][0] * r2) / det;
      u -= du;
      v -= dv;
      if (u < -0.5 || u > 1.5 || v < -0.5 || v > 1.5) return false;
    }
    return false;
  }

  // interval Jacobian of the box-local polynomial over the box
  static Ival rangeDu(const Poly44 &p, double w) {
    double lo = std::numeric_limits<double>::max();
    double hi = -std::numeric_limits<double>::max();
    for (int j = 0; j < 4; j++) {
      for (int i = 0; i < 3; i++) {
        double d = 3.0 * (p.c[i + 1][j] - p.c[i][j]) / w;
        lo = std::min(lo, d);
        hi = std::max(hi, d);
      }
    }
    Ival r{lo, hi};
    iPad(r);
    return r;
  }

  static Ival rangeDv(const Poly44 &p, double w) {
    double lo = std::numeric_limits<double>::max();
    double hi = -std::numeric_limits<double>::max();
    for (int i = 0; i < 4; i++) {
      for (int j = 0; j < 3; j++) {
        double d = 3.0 * (p.c[i][j + 1] - p.c[i][j]) / w;
        lo = std::min(lo, d);
        hi = std::max(hi, d);
      }
    }
    Ival r{lo, hi};
    iPad(r);
    return r;
  }

  struct Box {
    double u0, v0, u1, v1;
    Poly44 f1, f2;  // local Bernstein coefficients on the box
  };

  void run() {
    std::vector<Box> stack;
    stack.push_back({0.0, 0.0, 1.0, 1.0, f1, f2});
    while (!stack.empty()) {
      Box b = stack.back();
      stack.pop_back();
      if (++boxes > maxBoxes) {
        throw std::runtime_error("drawTrimmedPatches: box budget exceeded in root isolation");
      }
      if (hullExcludesZero(b.f1) || hullExcludesZero(b.f2)) continue;

      double um = 0.5 * (b.u0 + b.u1);
      double vm = 0.5 * (b.v0 + b.v1);
      double wu = b.u1 - b.u0;
      double wv = b.v1 - b.v0;

      bool certified = false;
      bool pruned = false;
      double J[2][2];
      evalJ(um, vm, J);
      double det = J[0][0] * J[1][1] - J[0][1] * J[1][0];
      double js = std::max(std::max(std::fabs(J[0][0]), std::fabs(J[0][1])),
                           std::max(std::fabs(J[1][0]), std::fabs(J[1][1])));
      if (std::fabs(det) > 1e-13 * js * js && js > 0.0) {
        double C[2][2] = {{J[1][1] / det, -J[0][1] / det},
                          {-J[1][0] / det, J[0][0] / det}};
        double Fm[2];
        evalF(um, vm, Fm[0], Fm[1]);
        Ival j11 = rangeDu(b.f1, wu), j12 = rangeDv(b.f1, wv);
        Ival j21 = rangeDu(b.f2, wu), j22 = rangeDv(b.f2, wv);
        // R = I - C * J_interval
        Ival R[2][2];
        R[0][0] = iAdd({1.0, 1.0}, iScale(iAdd(iScale(j11, C[0][0]), iScale(j21, C[0][1])), -1.0));
        R[0][1] = iScale(iAdd(iScale(j12, C[0][0]), iScale(j22, C[0][1])), -1.0);
        R[1][0] = iScale(iAdd(iScale(j11, C[1][0]), iScale(j21, C[1][1])), -1.0);
        R[1][1] = iAdd({1.0, 1.0}, iScale(iAdd(iScale(j12, C[1][0]), iScale(j22, C[1][1])), -1.0));
        double cu = um - (C[0][0] * Fm[0] + C[0][1] * Fm[1]);
        double cv = vm - (C[1][0] * Fm[0] + C[1][1] * Fm[1]);
        Ival du{b.u0 - um, b.u1 - um};
        Ival dv{b.v0 - vm, b.v1 - vm};
        Ival ku = iAdd({cu, cu}, iAdd(iMul(R[0][0], du), iMul(R[0][1], dv)));
        Ival kv = iAdd({cv, cv}, iAdd(iMul(R[1][0], du), iMul(R[1][1], dv)));
        iPad(ku);
        iPad(kv);
        if (ku.hi < b.u0 || ku.lo > b.u1 || kv.hi < b.v0 || kv.lo > b.v1) {
          pruned = true;
        } else if (ku.lo >= b.u0 - kKrawczykInflate && ku.hi <= b.u1 + kKrawczykInflate &&
                   kv.lo >= b.v0 - kKrawczykInflate && kv.hi <= b.v1 + kKrawczykInflate) {
          certified = true;
        }
      }

      if (pruned) continue;

      if (certified) {
        double u = um, v = vm;
        if (!newton(u, v)) {
          throw std::runtime_error("drawTrimmedPatches: unresolved root (refinement failed)");
        }
        if (u < 0.0 && u > -kSnapEps) u = 0.0;
        if (u > 1.0 && u < 1.0 + kSnapEps) u = 1.0;
        if (v < 0.0 && v > -kSnapEps) v = 0.0;
        if (v > 1.0 && v < 1.0 + kSnapEps) v = 1.0;
        if (u >= 0.0 && u <= 1.0 && v >= 0.0 && v <= 1.0) {
          roots.push_back({u, v});
        }
        continue;
      }

      if (std::max(wu, wv) < kMinBoxWidth) {
        throw std::runtime_error("drawTrimmedPatches: unresolved root (singular projected Jacobian)");
      }

      if (wu >= wv) {
        Box bl = b, br = b;
        splitU(b.f1, bl.f1, br.f1);
        splitU(b.f2, bl.f2, br.f2);
        bl.u1 = br.u0 = um;
        stack.push_back(bl);
        stack.push_back(br);
      } else {
        Box bl = b, bh = b;
        splitV(b.f1, bl.f1, bh.f1);
        splitV(b.f2, bl.f2, bh.f2);
        bl.v1 = bh.v0 = vm;
        stack.push_back(bl);
        stack.push_back(bh);
      }
    }

    // deduplicate the same parameter root found by multiple boxes
    std::sort(roots.begin(), roots.end(), [](const RootUV &a, const RootUV &b) {
      return a.u < b.u || (a.u == b.u && a.v < b.v);
    });
    std::vector<RootUV> unique;
    for (const auto &r : roots) {
      if (!unique.empty() && std::fabs(r.u - unique.back().u) <= kRootDedupEps &&
          std::fabs(r.v - unique.back().v) <= kRootDedupEps) {
        continue;
      }
      unique.push_back(r);
    }
    roots.swap(unique);
  }
};

// ---------------------------------------------------------------------------
// validation helpers
// ---------------------------------------------------------------------------
double normInf(const glm::dmat4 &m) {
  double best = 0.0;
  for (int r = 0; r < 4; r++) {
    double sum = 0.0;
    for (int c = 0; c < 4; c++) sum += std::fabs(m[c][r]);
    best = std::max(best, sum);
  }
  return best;
}

void validateTrims(const TrimmedPatchSoft &patch) {
  if (patch.trims.size() > 16) {
    throw std::invalid_argument("drawTrimmedPatches: more than 16 trim loops");
  }
  for (const auto &loop : patch.trims) {
    if (loop.curves.empty() || loop.curves.size() > 32) {
      throw std::invalid_argument("drawTrimmedPatches: trim loop curve count out of range");
    }
    for (size_t k = 0; k < loop.curves.size(); k++) {
      const auto &cv = loop.curves[k];
      double extent = 0.0;
      for (int i = 0; i < 4; i++) {
        const glm::dvec2 &p = cv.control[i];
        if (!std::isfinite(p.x) || !std::isfinite(p.y) ||
            p.x < -1e-12 || p.x > 1.0 + 1e-12 || p.y < -1e-12 || p.y > 1.0 + 1e-12) {
          throw std::invalid_argument("drawTrimmedPatches: trim control outside [0,1]^2 or nonfinite");
        }
        extent = std::max(extent, std::fabs(p.x - cv.control[0].x));
        extent = std::max(extent, std::fabs(p.y - cv.control[0].y));
      }
      if (extent <= 1e-12) {
        throw std::invalid_argument("drawTrimmedPatches: zero-length trim curve");
      }
      const glm::dvec2 &nxt = loop.curves[(k + 1) % loop.curves.size()].control[0];
      if (std::fabs(cv.control[3].x - nxt.x) > kJoinEps ||
          std::fabs(cv.control[3].y - nxt.y) > kJoinEps) {
        throw std::invalid_argument("drawTrimmedPatches: trim loop join gap too large");
      }
    }
  }
}

}  // namespace

// ---------------------------------------------------------------------------
// RendererSoft::drawTrimmedPatches
// ---------------------------------------------------------------------------
PatchDrawStatsSoft RendererSoft::drawTrimmedPatches(const std::vector<TrimmedPatchSoft> &patches,
                                                    const glm::dmat4 &worldToClip,
                                                    const PatchOptionsSoft &options) {
  PatchDrawStatsSoft stats{0, 0, 0, 0};

  // ---- configuration validation (before any write) ----
  if (!std::isfinite(options.uvTolerance) || options.uvTolerance <= 0.0 || options.uvTolerance > 1e-2 ||
      !std::isfinite(options.residualTolerance) || options.residualTolerance <= 0.0 ||
      options.residualTolerance > 1e-2 || options.maxBoxes < 1) {
    throw std::invalid_argument("drawTrimmedPatches: invalid options");
  }
  if (!fbo_ || !fbo_->isValid() || !fbo_->isColorReady() || !fbo_->isDepthReady()) {
    throw std::invalid_argument("drawTrimmedPatches: need a complete color+depth framebuffer");
  }
  fboColor_ = fbo_->getColorBuffer();
  fboDepth_ = fbo_->getDepthBuffer();
  if (!fboColor_ || !fboDepth_ || !fboColor_->buffer || !fboDepth_->buffer) {
    throw std::invalid_argument("drawTrimmedPatches: framebuffer attachments not initialized");
  }
  if (fboColor_->multiSample || fboDepth_->multiSample) {
    throw std::invalid_argument("drawTrimmedPatches: only single-sample targets supported");
  }
  if (!shaderProgram_ || !renderState_) {
    throw std::invalid_argument("drawTrimmedPatches: shader program and pipeline must be bound");
  }
  double vx = viewport_.x, vy = viewport_.y, vw = viewport_.width, vh = viewport_.height;
  if (!(vw >= 1.0 && vh >= 1.0) || vx < 0.0 || vy < 0.0 ||
      vx + vw > (double) fboColor_->width || vy + vh > (double) fboColor_->height ||
      vx + vw > (double) fboDepth_->width || vy + vh > (double) fboDepth_->height) {
    throw std::invalid_argument("drawTrimmedPatches: viewport not wholly inside target");
  }
  if (patches.empty()) {
    return stats;  // empty arrays are valid no-ops
  }
  for (int c = 0; c < 4; c++) {
    for (int r = 0; r < 4; r++) {
      if (!std::isfinite(worldToClip[c][r])) {
        throw std::invalid_argument("drawTrimmedPatches: nonfinite transform");
      }
    }
  }
  glm::dmat4 invM = glm::inverse(worldToClip);
  for (int c = 0; c < 4; c++) {
    for (int r = 0; r < 4; r++) {
      if (!std::isfinite(invM[c][r])) {
        throw std::invalid_argument("drawTrimmedPatches: transform not invertible");
      }
    }
  }
  double cond = normInf(worldToClip) * normInf(invM);
  if (!std::isfinite(cond) || cond > 1e6) {
    throw std::invalid_argument("drawTrimmedPatches: transform condition number too large");
  }

  // ---- per-patch validation and polynomial setup ----
  struct PatchWork {
    const TrimmedPatchSoft *src;
    Poly44 cx, cy, cz, cw;  // clip space coefficient polynomials
    Poly44 hx, hy, hz, hw;  // world homogeneous coefficient polynomials
  };
  std::vector<PatchWork> works;
  works.reserve(patches.size());
  for (const auto &patch : patches) {
    validateTrims(patch);
    PatchWork wk;
    wk.src = &patch;
    for (int j = 0; j < 4; j++) {
      for (int i = 0; i < 4; i++) {
        const PatchControlSoft &pc = patch.control[4 * j + i];
        if (!std::isfinite(pc.position.x) || !std::isfinite(pc.position.y) ||
            !std::isfinite(pc.position.z) || !std::isfinite(pc.weight)) {
          throw std::invalid_argument("drawTrimmedPatches: nonfinite patch control");
        }
        if (std::fabs(pc.position.x) > 8.0 || std::fabs(pc.position.y) > 8.0 ||
            std::fabs(pc.position.z) > 8.0) {
          throw std::invalid_argument("drawTrimmedPatches: patch control position out of range");
        }
        if (pc.weight < 0.1 || pc.weight > 10.0) {
          throw std::invalid_argument("drawTrimmedPatches: patch weight out of range");
        }
        glm::dvec4 q(pc.position * pc.weight, pc.weight);
        glm::dvec4 clip = worldToClip * q;
        if (clip.w < 0.05 - 1e-9) {
          throw std::invalid_argument("drawTrimmedPatches: transformed homogeneous w below 0.05");
        }
        wk.hx.c[i][j] = q.x;
        wk.hy.c[i][j] = q.y;
        wk.hz.c[i][j] = q.z;
        wk.hw.c[i][j] = q.w;
        wk.cx.c[i][j] = clip.x;
        wk.cy.c[i][j] = clip.y;
        wk.cz.c[i][j] = clip.z;
        wk.cw.c[i][j] = clip.w;
      }
    }
    works.push_back(wk);
  }

  // ---- phase 1: all root and trim decisions, before any shader call/write ----
  struct Root {
    double u, v;
    double depth;
    double invW;
    float nx, ny, nz;
    uint64_t patchId;
    uint32_t patchIndex;
    bool front;
  };
  const int X0 = (int) vx;
  const int Y0 = (int) vy;
  const int vpW = (int) vw;
  const int vpH = (int) vh;
  std::vector<std::vector<Root>> perPixel((size_t) vpW * vpH);

  for (int py = 0; py < vpH; py++) {
    for (int px = 0; px < vpW; px++) {
      double ndcX = ((double) (X0 + px) + 0.5 - viewport_.innerO.x) / viewport_.innerP.x;
      double ndcY = ((double) (Y0 + py) + 0.5 - viewport_.innerO.y) / viewport_.innerP.y;
      for (uint32_t pi = 0; pi < works.size(); pi++) {
        const PatchWork &wk = works[pi];
        Solver2D solver(options.uvTolerance, options.residualTolerance, options.maxBoxes, stats.boxes);
        for (int j = 0; j < 4; j++) {
          for (int i = 0; i < 4; i++) {
            solver.f1.c[i][j] = wk.cx.c[i][j] - ndcX * wk.cw.c[i][j];
            solver.f2.c[i][j] = wk.cy.c[i][j] - ndcY * wk.cw.c[i][j];
          }
        }
        solver.run();

        for (const auto &rr : solver.roots) {
          double cwv = eval44(wk.cw, rr.u, rr.v);
          double depth = eval44(wk.cz, rr.u, rr.v) / cwv;
          if (!(depth >= 0.0 && depth <= 1.0)) continue;  // z clip
          stats.roots++;

          if (!wk.src->trims.empty()) {
            stats.trimTests++;
            // boundary inclusion: within uvTolerance of the exact curve -> kept
            bool onBoundary = false;
            for (const auto &loop : wk.src->trims) {
              for (const auto &cv : loop.curves) {
                if (controlHullDistance(cv, {rr.u, rr.v}) <= options.uvTolerance) {
                  double d2 = pointCurveDist2(cv, {rr.u, rr.v}, stats.boxes, options.maxBoxes);
                  if (d2 <= options.uvTolerance * options.uvTolerance) {
                    onBoundary = true;
                    break;
                  }
                }
              }
              if (onBoundary) break;
            }
            if (!onBoundary) {
              int windingSum = 0;
              for (const auto &loop : wk.src->trims) {
                windingSum += loopWinding(loop, rr.u, rr.v, stats.boxes, options.maxBoxes);
              }
              if (windingSum == 0) continue;  // trimmed away
            }
          }

          // world-space normal from rational partial derivatives
          double hw = eval44(wk.hw, rr.u, rr.v);
          glm::dvec3 P(eval44(wk.hx, rr.u, rr.v), eval44(wk.hy, rr.u, rr.v), eval44(wk.hz, rr.u, rr.v));
          double Wu = eval44du(wk.hw, rr.u, rr.v);
          double Wv = eval44dv(wk.hw, rr.u, rr.v);
          glm::dvec3 Pu(eval44du(wk.hx, rr.u, rr.v), eval44du(wk.hy, rr.u, rr.v), eval44du(wk.hz, rr.u, rr.v));
          glm::dvec3 Pv(eval44dv(wk.hx, rr.u, rr.v), eval44dv(wk.hy, rr.u, rr.v), eval44dv(wk.hz, rr.u, rr.v));
          glm::dvec3 Su = (Pu * hw - P * Wu) / (hw * hw);
          glm::dvec3 Sv = (Pv * hw - P * Wv) / (hw * hw);
          glm::dvec3 nrm = glm::cross(Su, Sv);
          double nl = glm::length(nrm);
          if (!(nl > 0.0) || !std::isfinite(nl)) {
            throw std::runtime_error("drawTrimmedPatches: degenerate surface normal");
          }
          nrm /= nl;

          double J[2][2];
          solver.evalJ(rr.u, rr.v, J);
          double jacDet = J[0][0] * J[1][1] - J[0][1] * J[1][0];

          Root root;
          root.u = rr.u;
          root.v = rr.v;
          root.depth = depth;
          root.invW = 1.0 / cwv;
          root.nx = (float) nrm.x;
          root.ny = (float) nrm.y;
          root.nz = (float) nrm.z;
          root.patchId = wk.src->id;
          root.patchIndex = pi;
          root.front = jacDet > 0.0;
          perPixel[(size_t) py * vpW + px].push_back(root);
        }
      }
    }
  }

  // ---- phase 2: depth-ordered shading through the bound pipeline ----
  shaderProgram_->prepareFragmentShader();
  auto &builtin = shaderProgram_->getShaderBuiltin();
  for (int py = 0; py < vpH; py++) {
    for (int px = 0; px < vpW; px++) {
      auto &list = perPixel[(size_t) py * vpW + px];
      if (list.empty()) continue;
      std::sort(list.begin(), list.end(), [](const Root &a, const Root &b) {
        if (a.depth != b.depth) return a.depth < b.depth;
        if (a.patchIndex != b.patchIndex) return a.patchIndex < b.patchIndex;
        if (a.u != b.u) return a.u < b.u;
        return a.v < b.v;
      });
      int fx = X0 + px;
      int fy = Y0 + py;
      for (const auto &r : list) {
        if (renderState_->cullFace && !r.front) continue;
        float depth = (float) r.depth;
        if (renderState_->depthTest && fboDepth_) {
          float dz = glm::clamp(depth, viewport_.absMinDepth, viewport_.absMaxDepth);
          float *zPtr = getFrameDepth(fx, fy, 0);
          if (!zPtr || !DepthTest(dz, *zPtr, renderState_->depthFunc)) {
            continue;
          }
        }
        builtin.FragCoord = glm::vec4((float) fx + 0.5f, (float) fy + 0.5f, depth, (float) r.invW);
        builtin.FrontFacing = r.front;
        builtin.PatchCoord = glm::vec2((float) r.u, (float) r.v);
        builtin.PatchNormal = glm::vec3(r.nx, r.ny, r.nz);
        builtin.PatchId = r.patchId;
        builtin.discard = false;
        shaderProgram_->execFragmentShader();
        stats.shadedRoots++;
        if (builtin.discard) {
          continue;  // uncommitted root must not occupy depth
        }
        if (renderState_->depthTest && fboDepth_ && renderState_->depthMask) {
          float *zPtr = getFrameDepth(fx, fy, 0);
          if (zPtr) {
            *zPtr = glm::clamp(depth, viewport_.absMinDepth, viewport_.absMaxDepth);
          }
        }
        if (fboColor_) {
          glm::vec4 color = glm::clamp(builtin.FragColor, 0.f, 1.f);
          if (renderState_->blend) {
            glm::vec4 dst(0.f);
            if (auto *ptr = getFrameColor(fx, fy, 0)) {
              dst = glm::vec4(*ptr) / 255.f;
            }
            color = calcBlendColor(color, dst, renderState_->blendParams);
          }
          setFrameColor(fx, fy, color * 255.f, 0);
        }
        break;  // first accepted root terminates this pixel's patch list
      }
    }
  }

  return stats;
}

}

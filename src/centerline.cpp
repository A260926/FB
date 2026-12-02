/*************************************************************************/
/* Implementation of the exact polygon centerline (medial axis).         */
/*                                                                       */
/* Strategy (exhaustive but exact for n <= 64):                          */
/*   * The boundary is represented by 2n features: n open edge interiors  */
/*     and n vertices (a shared polygon vertex is one feature).          */
/*   * For every pair of features we build their analytic equidistant    */
/*     curve: line-line and vertex-vertex bisectors are straight lines,  */
/*     edge-vertex bisectors are true parabolas (degenerate only when a  */
/*     vertex lies on the edge line, in which case the pair has no       */
/*     active edge-interior domain for a simple polygon).                */
/*   * Along each curve we solve every tie equation with a third         */
/*     feature (polynomials of degree <= 4, isolated with a Sturm        */
/*     sequence and refined by bisection/Newton). These events split    */
/*     the curve exactly where a third feature becomes nearest.          */
/*   * Each open interval is kept only when its midpoint is inside the   */
/*     polygon and the two pair features are the global nearest          */
/*     boundary features. Kept intervals are the centerline arcs.        */
/*   * Arc endpoints are clustered into shared graph nodes with one      */
/*     identity per geometric junction; close unresolved events and     */
/*     inconsistent geometry raise NumericalFailure instead of merging. */
/*************************************************************************/

#include "centerline.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace cl {

const char* statusName(Status s) {
  switch (s) {
    case Status::Ok:
      return "Ok";
    case Status::InvalidArgument:
      return "InvalidArgument";
    case Status::InvalidPolygon:
      return "InvalidPolygon";
    case Status::NumericalFailure:
      return "NumericalFailure";
    case Status::InternalError:
      return "InternalError";
  }
  return "Unknown";
}

// ---------------------------------------------------------------------------
// Small geometry helpers
// ---------------------------------------------------------------------------

double segmentDistance(const Vec2& p, const Vec2& a, const Vec2& b) {
  Vec2 ab = b - a;
  double l2 = ab.norm2();
  if (l2 <= 0.0) return (p - a).norm();
  double t = (p - a).dot(ab) / l2;
  t = std::max(0.0, std::min(1.0, t));
  Vec2 q = a + ab * t;
  return (p - q).norm();
}

double polygonBoundaryDistance(const Vec2& p, const std::vector<Vec2>& polygon) {
  int n = static_cast<int>(polygon.size());
  double best = std::numeric_limits<double>::infinity();
  for (int i = 0; i < n; ++i) {
    best = std::min(best, segmentDistance(p, polygon[i], polygon[(i + 1) % n]));
  }
  return best;
}

bool distanceToFeature(const FeatureRef& feature, const Vec2& p,
                       const std::vector<Vec2>& polygon, double& distance,
                       bool& active) {
  int n = static_cast<int>(polygon.size());
  if (feature.index < 0 || feature.index >= n) return false;
  if (feature.kind == FeatureKind::Vertex) {
    distance = (p - polygon[feature.index]).norm();
    active = true;
    return true;
  }
  const Vec2& a = polygon[feature.index];
  const Vec2& b = polygon[(feature.index + 1) % n];
  Vec2 e = b - a;
  double len = e.norm();
  if (len <= 0.0) return false;
  e = e * (1.0 / len);
  double u = (p - a).dot(e);  // projection coordinate along the edge
  Vec2 nrm(-e.y, e.x);        // left normal (interior side for CCW)
  double v = (p - a).dot(nrm);
  distance = std::fabs(v);
  active = (u > 0.0 && u < len);
  return true;
}

bool pointInPolygon(const Vec2& p, const std::vector<Vec2>& polygon) {
  int n = static_cast<int>(polygon.size());
  if (n < 3) return false;
  bool inside = false;
  for (int i = 0; i < n; ++i) {
    const Vec2& a = polygon[i];
    const Vec2& b = polygon[(i + 1) % n];
    if ((a.y > p.y) != (b.y > p.y)) {
      double dy = b.y - a.y;
      double xIntersect = a.x + (p.y - a.y) * (b.x - a.x) / dy;
      if (xIntersect > p.x) inside = !inside;
    }
  }
  return inside;
}

double defaultEpsilon(const std::vector<Vec2>& polygon) {
  if (polygon.empty()) return 0.0;
  double minX = std::numeric_limits<double>::infinity();
  double maxX = -std::numeric_limits<double>::infinity();
  double minY = minX;
  double maxY = maxX;
  for (const Vec2& p : polygon) {
    if (!std::isfinite(p.x) || !std::isfinite(p.y)) return 0.0;
    minX = std::min(minX, p.x);
    maxX = std::max(maxX, p.x);
    minY = std::min(minY, p.y);
    maxY = std::max(maxY, p.y);
  }
  double diag = std::hypot(maxX - minX, maxY - minY);
  if (!std::isfinite(diag) || diag <= 0.0) return 0.0;
  return 1e-8 * diag;
}

const Arc* CenterlineResult::findArc(int id) const {
  for (const Arc& a : arcs)
    if (a.id == id) return &a;
  return nullptr;
}

const Node* CenterlineResult::findNode(int id) const {
  for (const Node& nd : nodes)
    if (nd.id == id) return &nd;
  return nullptr;
}

bool CenterlineResult::queryArc(int arcId, double u, Vec2& center,
                                 double& radius) const {
  const Arc* a = findArc(arcId);
  if (!a) return false;
  u = std::max(0.0, std::min(1.0, u));
  center = a->pointAt(u);
  radius = a->radiusAt(u);
  return true;
}

// ---------------------------------------------------------------------------
// Tiny degree <= 4 polynomial with real-root isolation via Sturm sequence.
// ---------------------------------------------------------------------------

namespace {

constexpr double kMachEps = 2.2204460492503131e-16;

struct Poly {
  std::array<double, 5> c{};  // coefficients low -> high, degree <= 4
  int deg = -1;

  Poly() = default;

  static Poly constant(double v) {
    Poly p;
    p.c[0] = v;
    p.deg = (v != 0.0 ? 0 : -1);
    return p;
  }

  static Poly affine(double a0, double a1) {
    Poly p;
    p.c[0] = a0;
    p.c[1] = a1;
    p.deg = (a1 != 0.0 ? 1 : (a0 != 0.0 ? 0 : -1));
    return p;
  }

  static Poly quadratic(double a0, double a1, double a2) {
    Poly p;
    p.c[0] = a0;
    p.c[1] = a1;
    p.c[2] = a2;
    if (a2 != 0.0) p.deg = 2;
    else if (a1 != 0.0) p.deg = 1;
    else if (a0 != 0.0) p.deg = 0;
    else p.deg = -1;
    return p;
  }

  // Drop coefficients at round-off scale. relativeTol is relative to the
  // largest coefficient of THIS polynomial; absFloor anchors the tolerance to
  // the scale of the original problem (used by the gcd chain, where a
  // mathematically zero remainder can itself have tiny coefficients).
  void trim(double relativeTol, double absFloor = 0.0) {
    double mx = 0.0;
    for (int i = 0; i <= 4; ++i) mx = std::max(mx, std::fabs(c[i]));
    if (mx == 0.0) {
      deg = -1;
      c.fill(0.0);
      return;
    }
    double keep = std::max(relativeTol * mx, absFloor);
    for (int i = 4; i >= 0; --i) {
      if (std::fabs(c[i]) > keep) {
        deg = i;
        return;
      }
      c[i] = 0.0;
    }
    deg = -1;
  }

  double maxAbs() const {
    double mx = 0.0;
    for (int i = 0; i <= 4; ++i) mx = std::max(mx, std::fabs(c[i]));
    return mx;
  }

  Poly normalized() const {
    Poly r = *this;
    double mx = r.maxAbs();
    if (mx > 0.0) {
      for (double& v : r.c) v /= mx;
    }
    return r;
  }

  double eval(double t) const {
    // Horner.
    double v = 0.0;
    for (int i = 4; i >= 0; --i) v = v * t + c[i];
    return v;
  }

  Poly derivative() const {
    Poly r;
    for (int i = 1; i <= 4; ++i) r.c[i - 1] = c[i] * static_cast<double>(i);
    r.deg = deg >= 1 ? deg - 1 : -1;
    if (r.deg >= 0) r.trim(0.0);  // keep exact leading structure
    return r;
  }

  Poly neg() const {
    Poly r = *this;
    for (double& v : r.c) v = -v;
    return r;
  }

  Poly add(const Poly& o) const {
    Poly r;
    for (int i = 0; i <= 4; ++i) r.c[i] = c[i] + o.c[i];
    r.trim(1e-15);
    return r;
  }

  Poly sub(const Poly& o) const { return add(o.neg()); }

  Poly mul(const Poly& o) const {
    Poly r;
    for (int i = 0; i <= 4; ++i)
      for (int j = 0; j <= 4; ++j)
        if (i + j <= 4) r.c[i + j] += c[i] * o.c[j];
    r.trim(1e-15);
    return r;
  }

  Poly scale(double s) const {
    Poly r = *this;
    for (double& v : r.c) v *= s;
    return r;
  }
};

// Remainder a mod b for polynomials of degree <= 4.
Poly polyRemainder(const Poly& a, const Poly& b, double absFloor = 0.0) {
  Poly r = a;
  if (b.deg < 0 || r.deg < b.deg) return r;
  double leadB = b.c[b.deg];
  while (r.deg >= b.deg && r.deg >= 0) {
    double factor = r.c[r.deg] / leadB;
    int shift = r.deg - b.deg;
    for (int i = 0; i <= b.deg; ++i) {
      r.c[i + shift] -= factor * b.c[i];
    }
    r.c[r.deg] = 0.0;
    r.trim(1e-14, absFloor);
  }
  return r;
}

std::vector<Poly> sturmSequence(const Poly& p) {
  std::vector<Poly> seq;
  Poly p0 = p.normalized();
  p0.trim(1e-13);
  seq.push_back(p0);
  if (p0.deg < 1) return seq;
  Poly p1 = p0.derivative().normalized();
  p1.trim(1e-13);
  seq.push_back(p1);
  int guard = 0;
  while (static_cast<int>(seq.size()) < 10 && guard++ < 12) {
    const Poly& prev = seq[seq.size() - 2];
    const Poly& last = seq[seq.size() - 1];
    if (last.deg < 1) break;
    Poly rem = polyRemainder(prev, last);
    rem.trim(1e-13);
    if (rem.deg < 0) break;  // exact division: gcd reached
    Poly next = rem.neg().normalized();
    next.trim(1e-13);
    if (next.deg < 0) break;
    seq.push_back(next);
  }
  return seq;
}

// Sign variation of a Sturm sequence at x; zero entries are skipped (the
// value at a sequence-polynomial root is assigned by continuity elsewhere).
int signVariation(const std::vector<Poly>& seq, double x) {
  int changes = 0;
  int prevSign = 0;
  for (const Poly& p : seq) {
    double v = p.eval(x);
    int s = (v > 0.0 ? 1 : (v < 0.0 ? -1 : 0));
    if (s != 0) {
      if (prevSign != 0 && s != prevSign) ++changes;
      prevSign = s;
    }
  }
  return changes;
}

double polishRoot(const Poly& p, double a, double b, double guess) {
  double best = guess;
  double bestRes = std::fabs(p.eval(guess));
  double t = guess;
  for (int it = 0; it < 60; ++it) {
    double v = p.eval(t);
    double d = p.derivative().eval(t);
    if (!std::isfinite(v) || !std::isfinite(d)) break;
    if (std::fabs(v) < bestRes) {
      bestRes = std::fabs(v);
      best = t;
    }
    if (d == 0.0) break;
    double tn = t - v / d;
    if (!std::isfinite(tn)) break;
    if (tn < a) tn = a + 0.25 * (t - a);
    if (tn > b) tn = b - 0.25 * (b - t);
    if (std::fabs(tn - t) <= 1e-15 * std::max(1.0, std::fabs(t))) {
      t = tn;
      break;
    }
    t = tn;
  }
  // Bisection refinement when a sign bracket exists.
  double va = p.eval(a), vb = p.eval(b);
  if (std::isfinite(va) && std::isfinite(vb) && va * vb < 0.0) {
    double lo = a, hi = b;
    for (int it = 0; it < 80; ++it) {
      double m = 0.5 * (lo + hi);
      double vm = p.eval(m);
      if (!std::isfinite(vm)) break;
      if (vm == 0.0) {
        best = m;
        bestRes = 0.0;
        break;
      }
      if (va * vm < 0.0) {
        hi = m;
        vb = vm;
      } else {
        lo = m;
        va = vm;
      }
      if (hi == lo) break;
    }
    double mid = 0.5 * (lo + hi);
    if (std::fabs(p.eval(mid)) <= bestRes) {
      best = mid;
      bestRes = std::fabs(p.eval(mid));
    }
  }
  return best;
}

// Polynomial gcd via the Euclidean algorithm (degree <= 4). absFloor anchors
// zero-detection to the coefficient scale of the caller's polynomials.
Poly polyGcd(Poly a, Poly b, double absFloor = 0.0) {
  a.trim(1e-13, absFloor);
  b.trim(1e-13, absFloor);
  while (b.deg >= 0) {
    Poly rem = polyRemainder(a, b, absFloor);
    rem.trim(1e-13, absFloor);
    a = b;
    b = rem;
  }
  return a;
}

// Exact-ish polynomial quotient a / b (used for square-free reduction).
Poly polyDivide(const Poly& a, const Poly& b, double absFloor = 0.0) {
  Poly q;
  Poly r = a;
  r.trim(1e-13, absFloor);
  int guard = 0;
  while (r.deg >= b.deg && r.deg >= 0 && guard++ < 12) {
    double factor = r.c[r.deg] / b.c[b.deg];
    int shift = r.deg - b.deg;
    q.c[shift] += factor;
    q.deg = std::max(q.deg, shift);
    for (int i = 0; i <= b.deg; ++i) r.c[i + shift] -= factor * b.c[i];
    r.c[r.deg] = 0.0;
    r.trim(1e-13, absFloor);
  }
  q.trim(1e-13, absFloor);
  return q;
}

// All DISTINCT real roots of p in [lo, hi]. Repeated/tangent roots are
// reduced to the square-free part first so each geometric event is isolated
// once. Roots that cannot be separated below resolveWidth set ambiguous.
std::vector<double> findRealRoots(const Poly& pIn, double lo, double hi,
                                   double resolveWidth, bool& ambiguous) {
  ambiguous = false;
  std::vector<double> roots;
  Poly p = pIn;
  p.trim(1e-13);
  if (p.deg <= 0 || !(hi > lo)) return roots;

  // Square-free part: sf = p / gcd(p, p') removes multiplicities.
  Poly sf = p;
  Poly dp = p.derivative();
  dp.trim(1e-13);
  // Relative coefficient floor anchored to this polynomial's scale so that
  // Euclidean remainders that are mathematically zero (round-off ~1e-15 of
  // the coefficient scale) are recognized as zero, while genuinely small
  // coefficients of a small-scale polygon keep their meaning.
  double coefFloor = 1e-11 * p.maxAbs();
  if (dp.deg >= 0) {
    Poly g = polyGcd(p, dp, coefFloor);
    if (g.deg >= 1) {
      Poly q = polyDivide(p, g, coefFloor);
      // Only trust the reduction if the division reconstructs p.
      Poly check = q.mul(g);
      double err = 0.0;
      double scale = p.maxAbs();
      for (int i = 0; i <= 4; ++i) err = std::max(err, std::fabs(check.c[i] - p.c[i]));
      if (err <= 1e-10 * std::max(1.0, scale)) sf = q;
    }
  }

  const std::vector<Poly> seq = sturmSequence(sf);

  // Isolate roots into brackets via Sturm sign-variation counts.
  struct Bracket {
    double a, b;
  };
  std::vector<Bracket> brackets;
  std::function<void(double, double, int)> isolate = [&](double a, double b,
                                                        int depth) {
    int n = signVariation(seq, a) - signVariation(seq, b);
    if (n <= 0) return;
    if (n == 1) {
      brackets.push_back({a, b});
      return;
    }
    if (depth >= 60 || (b - a) < resolveWidth) {
      ambiguous = true;
      return;
    }
    double m = 0.5 * (a + b);
    isolate(a, m, depth + 1);
    isolate(m, b, depth + 1);
  };
  isolate(lo, hi, 0);

  for (const Bracket& br : brackets) {
    double guess = 0.5 * (br.a + br.b);
    double r = polishRoot(sf, br.a, br.b, guess);
    if (r < lo) r = lo;
    if (r > hi) r = hi;
    double scale = 0.0;
    for (int i = 0; i <= sf.deg; ++i)
      scale += std::fabs(sf.c[i]) * std::pow(std::max(1.0, std::fabs(r)), i);
    double residual = std::fabs(sf.eval(r));
    if (residual > 1e-8 * (scale + 1.0)) {
      ambiguous = true;
      continue;
    }
    roots.push_back(r);
  }

  // Endpoint roots (the Sturm count treats bound zeros conservatively).
  auto endpointRoot = [&](const Poly& pp, double t) {
    double scale = 0.0;
    for (int i = 0; i <= pp.deg; ++i)
      scale += std::fabs(pp.c[i]) * std::pow(std::max(1.0, std::fabs(t)), i);
    return std::fabs(pp.eval(t)) <= 1e-10 * (scale + 1.0);
  };
  if (endpointRoot(sf, lo) || endpointRoot(p, lo)) roots.push_back(lo);
  if (endpointRoot(sf, hi) || endpointRoot(p, hi)) roots.push_back(hi);

  std::sort(roots.begin(), roots.end());

  // Merge duplicate reports of the SAME root (bracket refinement versus an
  // injected domain endpoint, or repeated Sturm leaves) at round-off scale.
  // Wider same-event clustering happens later per curve; genuinely distinct
  // but unresolved events are caught at graph assembly by the node proximity
  // check, so here we only collapse exact-roundoff duplicates.
  double tScale = std::max(1.0, std::max(std::fabs(lo), std::fabs(hi)));
  double dupTol = 64.0 * kMachEps * tScale;
  std::vector<double> merged;
  for (double r : roots) {
    if (!merged.empty() && std::fabs(r - merged.back()) <= dupTol) {
      merged.back() = 0.5 * (merged.back() + r);
    } else {
      merged.push_back(r);
    }
  }
  return merged;
}

// ---------------------------------------------------------------------------
// Polygon validation and geometry context
// ---------------------------------------------------------------------------

struct EdgeGeom {
  Vec2 a;
  Vec2 b;
  Vec2 e;  // unit direction a -> b
  Vec2 n;  // left unit normal
  double len = 0.0;
  double h = 0.0;  // a . n, so signed line distance = q.n - h
};

struct Tol {
  double diag = 1.0;
  double coordMag = 1.0;
  double merge = 1e-11;     // same event / same node clustering
  double resolve = 1e-9;   // distinct events closer than this -> failure
  double classify = 1e-10;  // midpoint classification slack
  double activity = 1e-10;  // projection-activity slack
  double radCheck = 1e-10;  // node radius consistency
  double contract = 1e-9;  // internal result self-check
};

bool segmentsIntersect(const Vec2& a, const Vec2& b, const Vec2& c,
                       const Vec2& d) {
  auto orient = [](const Vec2& p, const Vec2& q, const Vec2& r) {
    return (q - p).cross(r - p);
  };
  double o1 = orient(a, b, c);
  double o2 = orient(a, b, d);
  double o3 = orient(c, d, a);
  double o4 = orient(c, d, b);
  if (((o1 > 0.0 && o2 < 0.0) || (o1 < 0.0 && o2 > 0.0)) &&
      ((o3 > 0.0 && o4 < 0.0) || (o3 < 0.0 && o4 > 0.0))) {
    return true;
  }
  auto onSegment = [](const Vec2& p, const Vec2& q, const Vec2& r) {
    return std::min(p.x, q.x) <= r.x && r.x <= std::max(p.x, q.x) &&
           std::min(p.y, q.y) <= r.y && r.y <= std::max(p.y, q.y);
  };
  if (o1 == 0.0 && onSegment(a, b, c)) return true;
  if (o2 == 0.0 && onSegment(a, b, d)) return true;
  if (o3 == 0.0 && onSegment(c, d, a)) return true;
  if (o4 == 0.0 && onSegment(c, d, b)) return true;
  return false;
}

// Returns an error message, or empty string when the polygon is acceptable.
std::string validatePolygon(const std::vector<Vec2>& P, Tol& tol) {
  int n = static_cast<int>(P.size());
  if (n < 3) return "polygon needs at least 3 vertices";
  if (n > 64) return "polygon has more than the supported 64 vertices";
  double minX = std::numeric_limits<double>::infinity();
  double maxX = -std::numeric_limits<double>::infinity();
  double minY = minX, maxY = maxX;
  double coordMag = 0.0;
  for (const Vec2& p : P) {
    if (!std::isfinite(p.x) || !std::isfinite(p.y))
      return "all coordinates must be finite doubles";
    minX = std::min(minX, p.x);
    maxX = std::max(maxX, p.x);
    minY = std::min(minY, p.y);
    maxY = std::max(maxY, p.y);
    coordMag = std::max(coordMag, std::max(std::fabs(p.x), std::fabs(p.y)));
  }
  double diag = std::hypot(maxX - minX, maxY - minY);
  if (!std::isfinite(diag) || diag <= 0.0)
    return "bounding-box diagonal must be positive";
  tol.diag = diag;
  tol.coordMag = std::max(coordMag, diag);
  double roundFloor = 64.0 * kMachEps * tol.coordMag;
  tol.merge = std::max(1e-11 * diag, 32.0 * roundFloor);
  tol.resolve = std::max(1e-9 * diag, 256.0 * roundFloor);
  tol.classify = std::max(1e-10 * diag, 16.0 * roundFloor);
  tol.activity = std::max(1e-10 * diag, 16.0 * roundFloor);
  tol.radCheck = std::max(1e-10 * diag, 64.0 * kMachEps * tol.coordMag);
  tol.contract = std::max(1e-9 * diag, 128.0 * kMachEps * tol.coordMag);

  for (int i = 0; i < n; ++i) {
    double len = (P[(i + 1) % n] - P[i]).norm();
    if (len == 0.0)
      return "zero-length edge at vertex " + std::to_string(i);
  }

  double area2 = 0.0;
  for (int i = 0; i < n; ++i)
    area2 += P[i].x * P[(i + 1) % n].y - P[i].y * P[(i + 1) % n].x;
  double areaScale = diag * diag;
  if (std::fabs(area2) <= 1e-12 * areaScale)
    return "polygon has zero area (degenerate)";
  if (area2 < 0.0)
    return "polygon must be ordered counter-clockwise";

  for (int i = 0; i < n; ++i) {
    Vec2 prev = P[i] - P[(i - 1 + n) % n];
    Vec2 cur = P[(i + 1) % n] - P[i];
    double lp = prev.norm();
    double lc = cur.norm();
    double sine = std::fabs(prev.cross(cur)) / (lp * lc);
    if (sine <= 1e-12)
      return "adjacent collinear edges at vertex " + std::to_string(i);
  }

  for (int i = 0; i < n; ++i) {
    for (int j = i + 1; j < n; ++j) {
      if (j == i + 1) continue;
      if (i == 0 && j == n - 1) continue;  // wrap-around adjacent pair
      Vec2 a = P[i], b = P[(i + 1) % n];
      Vec2 c = P[j], d = P[(j + 1) % n];
      if (segmentsIntersect(a, b, c, d))
        return "polygon is self-intersecting (edges " + std::to_string(i) +
               " and " + std::to_string(j) + ")";
    }
  }
  return "";
}

// ---------------------------------------------------------------------------
// Internal curve / arc records
// ---------------------------------------------------------------------------

struct Curve {
  CurveKind kind = CurveKind::Line;
  int f = -1;  // feature id in [0, n) edge interiors, [n, 2n) vertices
  int g = -1;
  Vec2 q0, q1, q2;
  Arc::RadiusMode rmode = Arc::RadiusMode::AbsPoly;
  double rc[3] = {0.0, 0.0, 0.0};
  double tLo = 0.0;
  double tHi = 1.0;
  int loSnap = -1;  // input vertex associated with the lo activity bound
  int hiSnap = -1;
};

struct RawArc {
  int f = -1, g = -1;
  CurveKind kind = CurveKind::Line;
  Vec2 q0, q1, q2;
  Arc::RadiusMode rmode = Arc::RadiusMode::AbsPoly;
  double rc[3] = {0.0, 0.0, 0.0};
  double t0 = 0.0, t1 = 1.0;
  int snap0 = -1, snap1 = -1;
  Vec2 p0, p1;
  double r0 = 0.0, r1 = 0.0;
};

struct Context {
  const std::vector<Vec2>& P;
  int n;
  std::vector<EdgeGeom> E;
  Tol tol;
  std::vector<RawArc> arcs;
  bool failed = false;
  std::string failMessage;

  explicit Context(const std::vector<Vec2>& p) : P(p), n(static_cast<int>(p.size())) {
    E.resize(n);
    for (int i = 0; i < n; ++i) {
      EdgeGeom& e = E[i];
      e.a = P[i];
      e.b = P[(i + 1) % n];
      e.e = e.b - e.a;
      e.len = e.e.norm();
      e.e = e.e * (1.0 / e.len);
      e.n = Vec2(-e.e.y, e.e.x);
      e.h = e.a.dot(e.n);
    }
  }

  void numericFailure(const std::string& m) {
    if (!failed) {
      failed = true;
      failMessage = m;
    }
  }

  bool isEdge(int fid) const { return fid < n; }
  int featureIndex(int fid) const { return fid < n ? fid : fid - n; }
  FeatureRef refOf(int fid) const {
    if (fid < n) return FeatureRef(FeatureKind::EdgeInterior, fid);
    return FeatureRef(FeatureKind::Vertex, fid - n);
  }

  Vec2 curvePoint(const Curve& c, double t) const {
    return c.q0 + c.q1 * t + c.q2 * t * t;
  }
  double curveRadius(const Curve& c, double t) const {
    double v = c.rc[0] + c.rc[1] * t + c.rc[2] * t * t;
    if (c.rmode == Arc::RadiusMode::SqrtPoly) return std::sqrt(std::max(0.0, v));
    return std::fabs(v);
  }

  // Distance squared from q to feature c (as a polynomial in curve parameter
  // t), plus activity filtering information for edge features.
  Poly featureDistanceSquaredPoly(int cid, const Curve& cv) const {
    if (isEdge(cid)) {
      const EdgeGeom& e = E[featureIndex(cid)];
      // signed line distance L(t) = (Q(t)-a).n = l0 + l1 t + l2 t^2
      double l0 = (cv.q0 - e.a).dot(e.n);
      double l1 = cv.q1.dot(e.n);
      double l2 = cv.q2.dot(e.n);
      Poly L = Poly::quadratic(l0, l1, l2);
      return L.mul(L);
    } else {
      const Vec2& v = P[featureIndex(cid)];
      Vec2 w0 = cv.q0 - v;
      Vec2 w1 = cv.q1;
      Vec2 w2 = cv.q2;
      Poly d2;
      d2.c[0] = w0.dot(w0);
      d2.c[1] = 2.0 * w0.dot(w1);
      d2.c[2] = w1.dot(w1) + 2.0 * w0.dot(w2);
      d2.c[3] = 2.0 * w1.dot(w2);
      d2.c[4] = w2.dot(w2);
      d2.deg = 4;
      d2.trim(1e-15);
      return d2;
    }
  }

  Poly radiusSquaredPoly(const Curve& cv) const {
    if (cv.rmode == Arc::RadiusMode::SqrtPoly) {
      return Poly::quadratic(cv.rc[0], cv.rc[1], cv.rc[2]);
    }
    Poly R = Poly::quadratic(cv.rc[0], cv.rc[1], cv.rc[2]);
    return R.mul(R);
  }

  // Feature distance at a point with the same semantics as the feature set.
  // Returns false if an edge-marked feature is inactive.
  bool pointFeatureDistance(int fid, const Vec2& q, double& d,
                            bool& active) const {
    if (isEdge(fid)) {
      const EdgeGeom& e = E[featureIndex(fid)];
      double u = (q - e.a).dot(e.e);
      double v = (q - e.a).dot(e.n);
      d = std::fabs(v);
      active = (u > tol.activity && u < e.len - tol.activity);
      return true;
    }
    d = (q - P[featureIndex(fid)]).norm();
    active = true;
    return true;
  }
};

// Intersect a linear activity constraint u0 + u1*t in [0,len] with the
// current [lo,hi] parameter domain. Updates bound snaps.
void applyActivityConstraint(double u0, double u1, double len, int snapStart,
                            int snapEnd, double& lo, double& hi,
                            int& loSnap, int& hiSnap, bool& empty) {
  auto tightenLo = [&](double v, int snap) {
    if (v > lo) {
      lo = v;
      loSnap = snap;
    }
  };
  auto tightenHi = [&](double v, int snap) {
    if (v < hi) {
      hi = v;
      hiSnap = snap;
    }
  };
  if (std::fabs(u1) < 1e-18) {
    if (u0 < -1e-12 * len || u0 > len + 1e-12 * len) empty = true;
    return;
  }
  if (u1 > 0.0) {
    tightenLo(-u0 / u1, snapStart);            // u >= 0
    tightenHi((len - u0) / u1, snapEnd);       // u <= len
  } else {
    tightenHi(-u0 / u1, snapStart);            // u >= 0 (divide by negative)
    tightenLo((len - u0) / u1, snapEnd);       // u <= len
  }
  if (lo > hi + 1e-12 * std::max(1.0, std::fabs(hi - lo))) empty = true;
}

// Build the bisector curve for a feature pair that is NOT two edges
// (edge-edge pairs produce up to two branches via buildEdgeEdgeCurves).
// Returns false when the pair has no usable curve domain.
bool buildCurve(Context& ctx, int f, int g, Curve& cv) {
  cv.f = f;
  cv.g = g;
  int n = ctx.n;

  if (ctx.isEdge(f) != ctx.isEdge(g)) {
    int eid = ctx.isEdge(f) ? f : g;
    int vid = ctx.isEdge(f) ? g - n : f - n;
    const EdgeGeom& e = ctx.E[eid];
    const Vec2& F = ctx.P[vid];
    double fu = (F - e.a).dot(e.e);
    double fv = (F - e.a).dot(e.n);
    Curve cand;
    cand.f = f;
    cand.g = g;
    if (std::fabs(fv) > ctx.tol.merge) {
      // True parabola: V(t) = ((t-fu)^2 + fv^2)/(2 fv), t = along-edge coord.
      double c2 = 1.0 / (2.0 * fv);
      double c1 = -fu / fv;
      double c0 = (fu * fu + fv * fv) / (2.0 * fv);
      cand.kind = CurveKind::Parabola;
      cand.q0 = e.a + e.n * c0;
      cand.q1 = e.e + e.n * c1;
      cand.q2 = e.n * c2;
      cand.rmode = Arc::RadiusMode::AbsPoly;
      cand.rc[0] = c0;
      cand.rc[1] = c1;
      cand.rc[2] = c2;
      cand.tLo = 0.0;
      cand.tHi = e.len;
      cand.loSnap = eid;  // bound t=0 has projection foot at A=V_eid (hint)
      cand.hiSnap = (eid + 1) % n;
      cv = cand;
      return true;
    }
    // Degenerate focus-on-line: the bisector is the perpendicular line through
    // F's along-coordinate. It is a candidate only if that coordinate lies
    // inside the edge interior.
    if (fu > ctx.tol.activity && fu < e.len - ctx.tol.activity) {
      cand.kind = CurveKind::Line;
      cand.q0 = e.a + e.e * fu;
      cand.q1 = e.n;  // unit normal parameter
      cand.q2 = Vec2(0, 0);
      cand.rmode = Arc::RadiusMode::AbsPoly;
      cand.rc[0] = 0.0;
      cand.rc[1] = 1.0;
      cand.rc[2] = 0.0;
      double pad = 2.0 * ctx.tol.diag;
      double minX = ctx.P[0].x, maxX = ctx.P[0].x;
      double minY = ctx.P[0].y, maxY = ctx.P[0].y;
      for (const Vec2& p : ctx.P) {
        minX = std::min(minX, p.x);
        maxX = std::max(maxX, p.x);
        minY = std::min(minY, p.y);
        maxY = std::max(maxY, p.y);
      }
      double tL = -1e300, tH = 1e300;
      auto clipCoord = [&](double p0c, double dc, double loC, double hiC) {
        if (std::fabs(dc) < 1e-18) return;
        double t1 = (loC - p0c) / dc;
        double t2 = (hiC - p0c) / dc;
        if (t1 > t2) std::swap(t1, t2);
        tL = std::max(tL, t1);
        tH = std::min(tH, t2);
      };
      clipCoord(cand.q0.x, cand.q1.x, minX - pad, maxX + pad);
      clipCoord(cand.q0.y, cand.q1.y, minY - pad, maxY + pad);
      if (tL < tH) {
        cand.tLo = tL;
        cand.tHi = tH;
        cv = cand;
        return true;
      }
    }
    return false;
  }

  // Vertex-vertex perpendicular bisector line.
  int i = f - n;
  int j = g - n;
  Vec2 d = ctx.P[j] - ctx.P[i];
  double dl = d.norm();
  if (dl <= 0.0) return false;  // duplicate vertices: validation rejects
  Vec2 m = d * (1.0 / dl);       // along the two vertices
  Vec2 dir = Vec2(-m.y, m.x);    // perpendicular bisector direction (unit)
  Vec2 mid = (ctx.P[i] + ctx.P[j]) * 0.5;
  double h = 0.5 * dl;
  Curve cand;
  cand.kind = CurveKind::Line;
  cand.f = f;
  cand.g = g;
  cand.q0 = mid;
  cand.q1 = dir;
  cand.q2 = Vec2(0, 0);
  cand.rmode = Arc::RadiusMode::SqrtPoly;
  cand.rc[0] = h * h;
  cand.rc[1] = 0.0;
  cand.rc[2] = 1.0;
  double pad = 2.0 * ctx.tol.diag;
  double minX = ctx.P[0].x, maxX = ctx.P[0].x;
  double minY = ctx.P[0].y, maxY = ctx.P[0].y;
  for (const Vec2& p : ctx.P) {
    minX = std::min(minX, p.x);
    maxX = std::max(maxX, p.x);
    minY = std::min(minY, p.y);
    maxY = std::max(maxY, p.y);
  }
  double tL = -1e300, tH = 1e300;
  auto clipCoord = [&](double p0c, double dc, double loC, double hiC) {
    if (std::fabs(dc) < 1e-18) return;
    double t1 = (loC - p0c) / dc;
    double t2 = (hiC - p0c) / dc;
    if (t1 > t2) std::swap(t1, t2);
    tL = std::max(tL, t1);
    tH = std::min(tH, t2);
  };
  clipCoord(mid.x, dir.x, minX - pad, maxX + pad);
  clipCoord(mid.y, dir.y, minY - pad, maxY + pad);
  if (!(tL < tH)) return false;
  cand.tLo = tL;
  cand.tHi = tH;
  cv = cand;
  return true;
}

// Edge-edge pairs yield up to two angle-bisector lines; build both.
std::vector<Curve> buildEdgeEdgeCurves(Context& ctx, int f, int g) {
  std::vector<Curve> out;
  int i = ctx.featureIndex(f);
  int j = ctx.featureIndex(g);
  const EdgeGeom& ei = ctx.E[i];
  const EdgeGeom& ej = ctx.E[j];
  int n = ctx.n;
  for (int sigma = 1; sigma >= -1; sigma -= 2) {
    Vec2 m = ei.n - ej.n * static_cast<double>(sigma);
    double c = ei.h - static_cast<double>(sigma) * ej.h;
    double mm = m.norm();
    if (mm < 1e-13) continue;
    Vec2 d = Vec2(-m.y, m.x) * (1.0 / mm);
    Vec2 p0 = m * (c / m.norm2());
    Curve cand;
    cand.kind = CurveKind::Line;
    cand.f = f;
    cand.g = g;
    cand.q0 = p0;
    cand.q1 = d;
    cand.q2 = Vec2(0, 0);
    cand.rmode = Arc::RadiusMode::AbsPoly;
    cand.rc[0] = (p0 - ei.a).dot(ei.n);
    cand.rc[1] = d.dot(ei.n);
    cand.rc[2] = 0.0;
    double lo = -std::numeric_limits<double>::infinity();
    double hi = std::numeric_limits<double>::infinity();
    int loSnap = -1, hiSnap = -1;
    bool empty = false;
    applyActivityConstraint((p0 - ei.a).dot(ei.e), d.dot(ei.e), ei.len, i,
                            (i + 1) % n, lo, hi, loSnap, hiSnap, empty);
    applyActivityConstraint((p0 - ej.a).dot(ej.e), d.dot(ej.e), ej.len, j,
                            (j + 1) % n, lo, hi, loSnap, hiSnap, empty);
    if (empty) continue;
    if (!std::isfinite(lo) || !std::isfinite(hi)) {
      double pad = 2.0 * ctx.tol.diag;
      double minX = ctx.P[0].x, maxX = ctx.P[0].x;
      double minY = ctx.P[0].y, maxY = ctx.P[0].y;
      for (const Vec2& p : ctx.P) {
        minX = std::min(minX, p.x);
        maxX = std::max(maxX, p.x);
        minY = std::min(minY, p.y);
        maxY = std::max(maxY, p.y);
      }
      double tL = -1e300, tH = 1e300;
      auto clipCoord = [&](double p0c, double dc, double loC, double hiC) {
        if (std::fabs(dc) < 1e-18) {
          if (p0c < loC || p0c > hiC) empty = true;
          return;
        }
        double t1 = (loC - p0c) / dc;
        double t2 = (hiC - p0c) / dc;
        if (t1 > t2) std::swap(t1, t2);
        tL = std::max(tL, t1);
        tH = std::min(tH, t2);
      };
      clipCoord(p0.x, d.x, minX - pad, maxX + pad);
      clipCoord(p0.y, d.y, minY - pad, maxY + pad);
      if (empty || tL > tH) continue;
      lo = std::max(lo, tL);
      hi = std::min(hi, tH);
    }
    if (!(hi > lo)) continue;
    cand.tLo = lo;
    cand.tHi = hi;
    cand.loSnap = loSnap;
    cand.hiSnap = hiSnap;
    out.push_back(cand);
  }
  return out;
}

struct EventGroup {
  double t = 0.0;
  int count = 0;
  int snap = -1;
};

// Classify the midpoint of a parameter interval: valid iff inside the polygon
// and the pair features are the global nearest boundary features.
bool intervalIsValid(Context& ctx, const Curve& cv, double tm, double r) {
  Vec2 q = ctx.curvePoint(cv, tm);
  if (!pointInPolygon(q, ctx.P)) return false;

  double dMin = std::numeric_limits<double>::infinity();
  int nearestThird = -1;
  for (int i = 0; i < ctx.n; ++i) {
    const EdgeGeom& e = ctx.E[i];
    double u = (q - e.a).dot(e.e);
    if (u > ctx.tol.activity && u < e.len - ctx.tol.activity) {
      double d = std::fabs((q - e.a).dot(e.n));
      if (d < dMin) {
        dMin = d;
        nearestThird = i;  // edge feature id == i
      }
    }
  }
  for (int k = 0; k < ctx.n; ++k) {
    double d = (q - ctx.P[k]).norm();
    if (d < dMin) {
      dMin = d;
      nearestThird = ctx.n + k;
    }
  }

  double dA = 0.0, dB = 0.0;
  bool actA = false, actB = false;
  ctx.pointFeatureDistance(cv.f, q, dA, actA);
  ctx.pointFeatureDistance(cv.g, q, dB, actB);
  if (!actA || !actB) return false;
  double matchTol = std::max(ctx.tol.resolve, 1e-12 * ctx.tol.diag);
  if (std::fabs(dA - r) > matchTol || std::fabs(dB - r) > matchTol) {
    ctx.numericFailure("bisector curve does not match its feature distances");
    return false;
  }
  // No third feature may be closer than the marked pair beyond numeric slack.
  if (dMin < r - ctx.tol.classify) return false;

  (void)nearestThird;
  return true;
}

// Process one built curve: collect tie events, split, keep valid intervals.
void processCurve(Context& ctx, const Curve& cv) {
  struct Ev {
    double t;
    int c;
    int snap;
  };
  std::vector<Ev> events;
  events.push_back({cv.tLo, -1, cv.loSnap});
  events.push_back({cv.tHi, -1, cv.hiSnap});

  Poly r2 = ctx.radiusSquaredPoly(cv);
  for (int c = 0; c < 2 * ctx.n; ++c) {
    if (c == cv.f || c == cv.g) continue;
    Poly d2 = ctx.featureDistanceSquaredPoly(c, cv);
    Poly g = d2.sub(r2);
    bool amb = false;
    std::vector<double> roots =
        findRealRoots(g, cv.tLo, cv.tHi, ctx.tol.resolve, amb);
    if (amb) {
      ctx.numericFailure(
          "geometric events are too close to resolve in double precision");
      return;
    }
    for (double t : roots) {
      // For edge sites, only count a tie where the projection is actually on
      // the edge interior; endpoint ties are represented by vertex features.
      if (ctx.isEdge(c)) {
        const EdgeGeom& e = ctx.E[ctx.featureIndex(c)];
        Vec2 q = ctx.curvePoint(cv, t);
        double u = (q - e.a).dot(e.e);
        if (u < -ctx.tol.activity || u > e.len + ctx.tol.activity) continue;
      }
      int snap = -1;
      events.push_back({t, c, snap});
    }
  }

  std::sort(events.begin(), events.end(),
            [](const Ev& a, const Ev& b) { return a.t < b.t; });

  // Merge events belonging to the same geometric point (different third
  // features solving the same triple tie, or duplicated bound roots).
  std::vector<EventGroup> groups;
  for (const Ev& ev : events) {
    if (groups.empty() ||
        std::fabs(ev.t - groups.back().t) > ctx.tol.merge) {
      EventGroup grp;
      grp.t = ev.t;
      grp.count = 1;
      grp.snap = ev.snap;
      groups.push_back(grp);
    } else {
      EventGroup& g = groups.back();
      g.t = (g.t * g.count + ev.t) / (g.count + 1);
      ++g.count;
      if (ev.snap >= 0) g.snap = ev.snap;
    }
  }

  for (int k = 0; k + 1 < static_cast<int>(groups.size()); ++k) {
    double ta = groups[k].t;
    double tb = groups[k + 1].t;
    if (!(tb > ta)) continue;
    if (tb - ta < 1e-14 * ctx.tol.diag) continue;
    double tm = 0.5 * (ta + tb);
    double r = ctx.curveRadius(cv, tm);
    if (!(r >= 0.0) || !std::isfinite(r)) continue;
    if (!intervalIsValid(ctx, cv, tm, r)) continue;

    RawArc arc;
    arc.f = cv.f;
    arc.g = cv.g;
    arc.kind = cv.kind;
    arc.q0 = cv.q0;
    arc.q1 = cv.q1;
    arc.q2 = cv.q2;
    arc.rmode = cv.rmode;
    arc.rc[0] = cv.rc[0];
    arc.rc[1] = cv.rc[1];
    arc.rc[2] = cv.rc[2];
    arc.t0 = ta;
    arc.t1 = tb;
    arc.snap0 = groups[k].snap;
    arc.snap1 = groups[k + 1].snap;
    arc.p0 = ctx.curvePoint(cv, ta);
    arc.p1 = ctx.curvePoint(cv, tb);
    arc.r0 = ctx.curveRadius(cv, ta);
    arc.r1 = ctx.curveRadius(cv, tb);
    ctx.arcs.push_back(arc);
  }
}

// ---------------------------------------------------------------------------
// Graph assembly
// ---------------------------------------------------------------------------

struct Endpoint {
  int arc;
  int which;  // 0 = t0, 1 = t1
  Vec2 p;
  double r;
  int snap;
};

struct Dsu {
  std::vector<int> parent;
  explicit Dsu(int n) : parent(n) {
    for (int i = 0; i < n; ++i) parent[i] = i;
  }
  int find(int x) {
    while (parent[x] != x) {
      parent[x] = parent[parent[x]];
      x = parent[x];
    }
    return x;
  }
  void unite(int a, int b) {
    a = find(a);
    b = find(b);
    if (a != b) parent[b] = a;
  }
};

CenterlineResult buildResult(const std::vector<Vec2>& polygon, double epsilon) {
  CenterlineResult result;
  result.epsilon = epsilon;
  result.polygon = polygon;

  if (!std::isfinite(epsilon) || epsilon <= 0.0) {
    result.status = Status::InvalidArgument;
    result.message = "epsilon must be a finite positive number";
    return result;
  }
  int n = static_cast<int>(polygon.size());
  for (const Vec2& p : polygon) {
    if (!std::isfinite(p.x) || !std::isfinite(p.y)) {
      result.status = Status::InvalidArgument;
      result.message = "all polygon coordinates must be finite doubles";
      return result;
    }
  }
  if (n < 3 || n > 64) {
    result.status = Status::InvalidArgument;
    result.message = "polygon must have between 3 and 64 vertices";
    return result;
  }

  // Work in a bbox-centered local frame so that arithmetic precision depends
  // on the polygon size rather than its absolute position (translation
  // invariance even for coordinates far from the origin). Results are
  // translated back to the caller's frame before returning.
  double minX = polygon[0].x, maxX = polygon[0].x;
  double minY = polygon[0].y, maxY = polygon[0].y;
  for (const Vec2& p : polygon) {
    minX = std::min(minX, p.x);
    maxX = std::max(maxX, p.x);
    minY = std::min(minY, p.y);
    maxY = std::max(maxY, p.y);
  }
  Vec2 origin(0.5 * (minX + maxX), 0.5 * (minY + maxY));
  std::vector<Vec2> localP;
  localP.reserve(n);
  for (const Vec2& p : polygon) localP.push_back(p - origin);

  Tol tol;
  std::string verr = validatePolygon(localP, tol);
  result.bboxDiagonal = tol.diag;
  if (!verr.empty()) {
    result.status = Status::InvalidPolygon;
    result.message = verr;
    return result;
  }

  Context ctx(localP);
  ctx.tol = tol;

  int nf = 2 * n;  // n edge-interior features + n vertex features
  for (int f = 0; f < nf && !ctx.failed; ++f) {
    for (int g = f + 1; g < nf && !ctx.failed; ++g) {
      if (ctx.isEdge(f) && ctx.isEdge(g)) {
        std::vector<Curve> curves = buildEdgeEdgeCurves(ctx, f, g);
        for (const Curve& cv : curves) {
          processCurve(ctx, cv);
          if (ctx.failed) break;
        }
      } else {
        Curve cv;
        if (buildCurve(ctx, f, g, cv)) processCurve(ctx, cv);
        if (ctx.failed) break;
      }
    }
  }

  if (ctx.failed) {
    result.status = Status::NumericalFailure;
    result.message = ctx.failMessage;
    return result;
  }
  if (ctx.arcs.empty()) {
    result.status = Status::NumericalFailure;
    result.message = "no centerline arcs could be constructed";
    return result;
  }

  // Collect arc endpoints and cluster shared junctions into single nodes.
  std::vector<Endpoint> eps;
  eps.reserve(2 * ctx.arcs.size());
  for (int ai = 0; ai < static_cast<int>(ctx.arcs.size()); ++ai) {
    const RawArc& a = ctx.arcs[ai];
    eps.push_back({ai, 0, a.p0, a.r0, a.snap0});
    eps.push_back({ai, 1, a.p1, a.r1, a.snap1});
  }
  int m = static_cast<int>(eps.size());
  Dsu dsu(m);
  for (int i = 0; i < m; ++i) {
    for (int j = i + 1; j < m; ++j) {
      if ((eps[i].p - eps[j].p).norm() <= tol.merge) dsu.unite(i, j);
    }
  }
  std::map<int, int> rootToNode;
  std::vector<std::vector<int>> members;
  for (int i = 0; i < m; ++i) {
    int r = dsu.find(i);
    auto it = rootToNode.find(r);
    if (it == rootToNode.end()) {
      rootToNode[r] = static_cast<int>(members.size());
      members.push_back({i});
    } else {
      members[it->second].push_back(i);
    }
  }
  int nnodes = static_cast<int>(members.size());

  std::vector<Node> nodes(nnodes);
  for (int k = 0; k < nnodes; ++k) {
    Node& nd = nodes[k];
    nd.id = k;
    Vec2 sum(0, 0);
    std::vector<double> rs;
    int cornerV = -1;
    for (int ei : members[k]) {
      sum += eps[ei].p;
      rs.push_back(eps[ei].r);
      if (eps[ei].snap >= 0 && eps[ei].snap < n) {
        const Vec2& sv = localP[eps[ei].snap];
        if ((eps[ei].p - sv).norm() <= tol.merge && eps[ei].r <= tol.radCheck) {
          cornerV = eps[ei].snap;
        }
      }
    }
    nd.position = sum * (1.0 / static_cast<double>(members[k].size()));
    std::sort(rs.begin(), rs.end());
    nd.radius = rs[rs.size() / 2];
    double rspread = rs.back() - rs.front();
    if (rspread > tol.radCheck * 100.0 + 1e-12 * tol.diag) {
      result.status = Status::NumericalFailure;
      result.message =
          "inconsistent circle radius at a shared junction (spread " +
          std::to_string(rspread) + ")";
      return result;
    }
    if (cornerV >= 0) {
      nd.isBoundaryCorner = true;
      nd.cornerVertex = cornerV;
      nd.position = localP[cornerV];  // exact local-frame input identity
      nd.radius = 0.0;
    }
  }

  // Distinct nodes that are closer than the resolution band are unresolved
  // events: never silently merge unrelated branches.
  for (int i = 0; i < nnodes; ++i) {
    for (int j = i + 1; j < nnodes; ++j) {
      double d = (nodes[i].position - nodes[j].position).norm();
      if (d < tol.resolve) {
        result.status = Status::NumericalFailure;
        result.message =
            "two distinct centerline junctions are " + std::to_string(d) +
            " apart, below the reliable resolution; refusing to merge";
        return result;
      }
    }
  }

  // Build public arcs.
  result.arcs.reserve(ctx.arcs.size());
  std::vector<int> endpointNode(m);
  for (int i = 0; i < m; ++i) endpointNode[i] = rootToNode[dsu.find(i)];

  for (int ai = 0; ai < static_cast<int>(ctx.arcs.size()); ++ai) {
    const RawArc& a = ctx.arcs[ai];
    Arc arc;
    arc.id = ai;
    arc.kind = a.kind;
    arc.featureA = ctx.refOf(a.f);
    arc.featureB = ctx.refOf(a.g);
    arc.startNode = endpointNode[2 * ai];
    arc.endNode = endpointNode[2 * ai + 1];
    arc.tMin = a.t0;
    arc.tMax = a.t1;
    arc.q0 = a.q0;
    arc.q1 = a.q1;
    arc.q2 = a.q2;
    arc.radiusMode = a.rmode;
    arc.rc[0] = a.rc[0];
    arc.rc[1] = a.rc[1];
    arc.rc[2] = a.rc[2];
    result.arcs.push_back(arc);
    nodes[arc.startNode].arcs.push_back(arc.id);
    nodes[arc.endNode].arcs.push_back(arc.id);
  }
  result.nodes = std::move(nodes);

  // Translate the whole graph back from the bbox-centered local frame to the
  // caller's input coordinate frame. A curve center(t)=q0+q1*t+q2*t^2 shifts
  // only its constant coefficient; radii/parameters/topology are unchanged.
  for (Node& nd : result.nodes) nd.position += origin;
  for (Arc& a : result.arcs) a.q0 += origin;

  // Referential integrity and connectivity (the medial axis of a simple
  // polygon is a connected tree-like graph).
  for (const Arc& a : result.arcs) {
    if (a.startNode < 0 || a.startNode >= result.nodeCount() ||
        a.endNode < 0 || a.endNode >= result.nodeCount()) {
      result.status = Status::InternalError;
      result.message = "arc references an unknown node";
      return result;
    }
  }
  std::vector<int> seen(result.nodeCount(), 0);
  std::vector<int> stack{0};
  seen[0] = 1;
  while (!stack.empty()) {
    int u = stack.back();
    stack.pop_back();
    for (int aid : result.nodes[u].arcs) {
      const Arc& a = result.arcs[aid];
      int v = (a.startNode == u ? a.endNode : a.startNode);
      if (!seen[v]) {
        seen[v] = 1;
        stack.push_back(v);
      }
    }
  }
  for (int i = 0; i < result.nodeCount(); ++i) {
    if (!seen[i]) {
      result.status = Status::NumericalFailure;
      result.message =
          "centerline graph is disconnected; an event split was unresolved";
      return result;
    }
  }

  // Duplicate interior check: two arcs must not claim the same curve piece.
  for (int i = 0; i < result.arcCount(); ++i) {
    Vec2 mi = result.arcs[i].pointAt(0.5);
    for (int j = i + 1; j < result.arcCount(); ++j) {
      Vec2 mj = result.arcs[j].pointAt(0.5);
      if ((mi - mj).norm() <= tol.merge) {
        result.status = Status::NumericalFailure;
        result.message =
            "duplicate/overlapping centerline arcs with different feature "
            "pairs (degenerate continuum tie)";
        return result;
      }
    }
  }

  // Contract self-check on interior query points: radius must equal the
  // distance to ALL original edges within the requested epsilon (and our
  // tighter internal precision floor).
  double checkTol = std::max(epsilon, tol.contract);
  for (const Arc& a : result.arcs) {
    for (double u : {0.25, 0.5, 0.75}) {
      Vec2 p = a.pointAt(u);
      double r = a.radiusAt(u);
      double bd = polygonBoundaryDistance(p, polygon);
      if (std::fabs(bd - r) > checkTol) {
        result.status = Status::NumericalFailure;
        std::ostringstream os;
        os << "arc " << a.id << " query at u=" << u
           << " violates radius/distance contract: r=" << r
           << " boundaryDistance=" << bd << " tol=" << checkTol;
        result.message = os.str();
        return result;
      }
      double dA = 0.0, dB = 0.0;
      bool act = false;
      if (!distanceToFeature(a.featureA, p, polygon, dA, act) || !act ||
          std::fabs(dA - r) > checkTol) {
        result.status = Status::NumericalFailure;
        result.message = "arc " + std::to_string(a.id) +
                         " marked feature A distance mismatch";
        return result;
      }
      if (!distanceToFeature(a.featureB, p, polygon, dB, act) || !act ||
          std::fabs(dB - r) > checkTol) {
        result.status = Status::NumericalFailure;
        result.message = "arc " + std::to_string(a.id) +
                         " marked feature B distance mismatch";
        return result;
      }
    }
  }

  result.status = Status::Ok;
  result.message.clear();
  return result;
}

}  // namespace

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

CenterlineResult computeCenterline(const std::vector<Vec2>& polygon,
                                  double epsilon) {
  return buildResult(polygon, epsilon);
}

CenterlineResult computeCenterline(const std::vector<Vec2>& polygon) {
  double eps = defaultEpsilon(polygon);
  return buildResult(polygon, eps);
}

bool computeCenterline(const std::vector<Vec2>& polygon, double epsilon,
                       CenterlineResult& out) {
  CenterlineResult r = computeCenterline(polygon, epsilon);
  if (!r.ok()) return false;  // `out` is intentionally left untouched
  out = std::move(r);
  return true;
}

bool CenterlineSolver::build(const std::vector<Vec2>& polygon) {
  double eps = defaultEpsilon(polygon);
  return build(polygon, eps);
}

bool CenterlineSolver::build(const std::vector<Vec2>& polygon, double epsilon) {
  CenterlineResult r = computeCenterline(polygon, epsilon);
  if (!r.ok()) {
    error_ = r.message;
    // last_ / hasResult_ are preserved on failure.
    return false;
  }
  last_ = std::move(r);
  hasResult_ = true;
  error_.clear();
  return true;
}

}  // namespace cl

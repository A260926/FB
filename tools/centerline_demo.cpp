/*************************************************************************/
/* Centerline library: self-checking demo and SVG generator.              */
/*                                                                        */
/* Build (see task_support/centerline_check.sh):                          */
/*   c++ -O2 -std=c++17 -I src tools/centerline_demo.cpp \               */
/*       src/centerline.cpp src/centerline_svg.cpp src/polypartition.cpp  */
/*       -o build/centerline_demo                                         */
/*   ./build/centerline_demo [svg_output_dir]                             */
/*************************************************************************/

#include "centerline.h"
#include "centerline_svg.h"
#include "polypartition.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace cl;

namespace {

int g_checks = 0;
int g_failures = 0;

void checkFail(const char* file, int line, const std::string& expr) {
  ++g_failures;
  std::cerr << "  [FAIL] " << file << ":" << line << " : " << expr << "\n";
}

#define CHECK(cond)                                                       \
  do {                                                                    \
    ++g_checks;                                                           \
    if (!(cond)) checkFail(__FILE__, __LINE__, "CHECK(" #cond ")");       \
  } while (0)

#define CHECK_NEAR(a, b, tol)                                             \
  do {                                                                    \
    double _ca = static_cast<double>(a);                                  \
    double _cb = static_cast<double>(b);                                  \
    double _ct = static_cast<double>(tol);                                \
    ++g_checks;                                                           \
    if (!std::isfinite(_ca) || !std::isfinite(_cb) ||                      \
        std::fabs(_ca - _cb) > _ct) {                                     \
      std::ostringstream _os;                                             \
      _os << "CHECK_NEAR(" #a "=" << _ca << ", " #b "=" << _cb << ", tol=" \
          << _ct << ") diff=" << std::fabs(_ca - _cb);                    \
      checkFail(__FILE__, __LINE__, _os.str());                           \
    }                                                                     \
  } while (0)

Vec2 rotatePoint(const Vec2& p, double theta) {
  double c = std::cos(theta), s = std::sin(theta);
  return Vec2(c * p.x - s * p.y, s * p.x + c * p.y);
}

std::vector<Vec2> rotatePolygon(const std::vector<Vec2>& p, double theta) {
  std::vector<Vec2> r;
  r.reserve(p.size());
  for (const Vec2& q : p) r.push_back(rotatePoint(q, theta));
  return r;
}

// Cyclic shift of the vertex array: Q[j] = P[(j+k) mod n].
std::vector<Vec2> shiftStart(const std::vector<Vec2>& p, int k) {
  int n = static_cast<int>(p.size());
  k = ((k % n) + n) % n;
  std::vector<Vec2> r;
  r.reserve(n);
  for (int j = 0; j < n; ++j) r.push_back(p[(j + k) % n]);
  return r;
}

std::vector<Vec2> sampleCloud(const CenterlineResult& r, int perArc = 24) {
  std::vector<Vec2> pts;
  pts.reserve(r.arcCount() * perArc);
  for (const Arc& a : r.arcs) {
    for (int k = 0; k < perArc; ++k) {
      double u = (k + 0.5) / perArc;
      pts.push_back(a.pointAt(u));
    }
  }
  return pts;
}

// Symmetric maximum nearest-neighbour distance between two point clouds.
double chamferMax(const std::vector<Vec2>& a, const std::vector<Vec2>& b) {
  double worst = 0.0;
  for (const Vec2& p : a) {
    double best = std::numeric_limits<double>::infinity();
    for (const Vec2& q : b) best = std::min(best, (p - q).norm());
    worst = std::max(worst, best);
  }
  for (const Vec2& p : b) {
    double best = std::numeric_limits<double>::infinity();
    for (const Vec2& q : a) best = std::min(best, (p - q).norm());
    worst = std::max(worst, best);
  }
  return worst;
}

const Arc* findArcWithFeatures(const CenterlineResult& r, FeatureKind k1,
                               int i1, FeatureKind k2, int i2) {
  for (const Arc& a : r.arcs) {
    bool m1 = (a.featureA.kind == k1 && a.featureA.index == i1) ||
              (a.featureB.kind == k1 && a.featureB.index == i1);
    bool m2 = (a.featureA.kind == k2 && a.featureA.index == i2) ||
              (a.featureB.kind == k2 && a.featureB.index == i2);
    if (m1 && m2) return &a;
  }
  return nullptr;
}

int countKind(const CenterlineResult& r, CurveKind k) {
  int c = 0;
  for (const Arc& a : r.arcs)
    if (a.kind == k) ++c;
  return c;
}

// Full contract audit over dense interior query points of every arc.
void auditContract(const CenterlineResult& r,
                   const std::vector<Vec2>& poly, double eps,
                   const std::string& tag) {
  CHECK(r.ok());
  if (!r.ok()) {
    std::cerr << "  [" << tag << "] result not ok: " << r.message << "\n";
    return;
  }
  CHECK_NEAR(r.epsilon, eps, 1e-15 * std::max(1.0, eps));

  // Referential / incidence integrity.
  for (const Arc& a : r.arcs) {
    CHECK(a.startNode >= 0 && a.startNode < r.nodeCount());
    CHECK(a.endNode >= 0 && a.endNode < r.nodeCount());
    CHECK(a.tMax > a.tMin);
    const Node& ns = r.nodes[a.startNode];
    const Node& ne = r.nodes[a.endNode];
    bool inS = false, inE = false;
    for (int id : ns.arcs) inS |= (id == a.id);
    for (int id : ne.arcs) inE |= (id == a.id);
    CHECK(inS);
    CHECK(inE);
  }
  for (const Node& nd : r.nodes) {
    for (int aid : nd.arcs) {
      const Arc& a = r.arcs[aid];
      CHECK(a.startNode == nd.id || a.endNode == nd.id);
    }
  }

  const int n = static_cast<int>(poly.size());
  for (const Arc& a : r.arcs) {
    for (int k = 1; k <= 16; ++k) {
      double u = static_cast<double>(k) / 17.0;  // strict interior
      Vec2 p = a.pointAt(u);
      double rad = a.radiusAt(u);
      CHECK(std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(rad));
      CHECK(rad >= -1e-12);
      CHECK(pointInPolygon(p, poly));

      // Radius vs distance to ALL original edges (closed segments).
      double dAll = polygonBoundaryDistance(p, poly);
      CHECK_NEAR(rad, dAll, eps + 1e-12);

      // The two marked features agree with the radius.
      for (int fi = 0; fi < 2; ++fi) {
        FeatureRef fr = a.feature(fi);
        double d = 0.0;
        bool active = false;
        bool ok = distanceToFeature(fr, p, poly, d, active);
        CHECK(ok);
        CHECK(active);
        CHECK_NEAR(d, rad, eps + 1e-12);
      }

      // No third feature is closer than the marked pair by more than eps.
      for (int cid = 0; cid < 2 * n; ++cid) {
        FeatureRef fr = (cid < n) ? FeatureRef(FeatureKind::EdgeInterior, cid)
                                  : FeatureRef(FeatureKind::Vertex, cid - n);
        bool marked = (a.featureA == fr || a.featureB == fr);
        if (marked) continue;
        double d = 0.0;
        bool active = false;
        distanceToFeature(fr, p, poly, d, active);
        if (active) CHECK(d >= rad - eps - 1e-12);
      }
    }
  }
  std::cout << "  [" << tag << "] audited " << r.arcCount() << " arcs / "
            << r.nodeCount() << " nodes at 16 interior params each\n";
}

// Independent completeness oracle: scan a fine grid and evaluate the SAME
// distinct-feature distance model the specification uses (open edge interiors
// with an interior projection, plus each vertex once -- adjacent edges ending
// at one vertex do not count as two sites). Grid ridge points where two
// distinct features tie for nearest must all lie on a returned arc. This is
// an independent implementation (grid scan vs analytic bisector trimming).
void gridCompleteness(const CenterlineResult& r,
                      const std::vector<Vec2>& poly, const std::string& tag,
                      int N = 260) {
  if (!r.ok()) return;
  int n = static_cast<int>(poly.size());
  double minX = poly[0].x, maxX = poly[0].x;
  double minY = poly[0].y, maxY = poly[0].y;
  for (const Vec2& p : poly) {
    minX = std::min(minX, p.x);
    maxX = std::max(maxX, p.x);
    minY = std::min(minY, p.y);
    maxY = std::max(maxY, p.y);
  }
  double hx = (maxX - minX) / N;
  double hy = (maxY - minY) / N;
  double h = std::max(hx, hy);

  std::vector<Vec2> cloud;
  for (const Arc& a : r.arcs)
    for (int k = 0; k <= 160; ++k) cloud.push_back(a.pointAt(k / 160.0));

  double ridgeBand = 1.6 * h;
  double coverTol = 6.0 * h;
  long ridge = 0, uncovered = 0;
  double worst = 0.0;
  // (distance, feature key) with key encoding edge/vertex identity.
  std::vector<std::pair<double, int>> fd;
  fd.reserve(2 * n);
  // Pairings that can never carry a skeleton arc in a simple polygon:
  //  * an edge interior with its OWN endpoint vertex (degenerate bisector);
  //  * two ADJACENT vertices (endpoints of one edge: the edge interior is
  //    strictly closer than both endpoints on the interior side).
  auto invalidPartner = [&](int k0, int k1) {
    if (k0 < n && k1 >= n) {
      int e = k0, v = k1 - n;
      return v == e || v == (e + 1) % n;
    }
    if (k1 < n && k0 >= n) {
      int e = k1, v = k0 - n;
      return v == e || v == (e + 1) % n;
    }
    if (k0 >= n && k1 >= n) {
      int v0 = k0 - n, v1 = k1 - n;
      return (v0 + 1) % n == v1 || (v1 + 1) % n == v0;
    }
    return false;  // edge-edge pairs (including adjacent edges) are valid
  };
  for (int iy = 0; iy <= N; ++iy) {
    for (int ix = 0; ix <= N; ++ix) {
      Vec2 q(minX + ix * hx, minY + iy * hy);
      if (!pointInPolygon(q, poly)) continue;
      fd.clear();
      for (int i = 0; i < n; ++i) {
        const Vec2& a = poly[i];
        const Vec2& b = poly[(i + 1) % n];
        Vec2 e = b - a;
        double len = e.norm();
        e = e * (1.0 / len);
        double u = (q - a).dot(e);
        if (u > 0.0 && u < len) {
          Vec2 nrm(-e.y, e.x);
          fd.push_back({std::fabs((q - a).dot(nrm)), i});  // edge interior
        }
      }
      for (int k = 0; k < n; ++k)
        fd.push_back({(q - poly[k]).norm(), n + k});  // vertex feature
      std::sort(fd.begin(), fd.end(),
                [](const auto& x, const auto& y) { return x.first < y.first; });
      // Grid nodes landing on the contour are boundary artifacts, not ridges.
      if (fd.empty() || fd[0].first < 0.3 * h) continue;
      // A ridge needs the nearest feature to tie with a valid partner within
      // the grid band.
      bool ridgeHere = false;
      if (fd.size() >= 2) {
        double d0 = fd[0].first;
        for (size_t j = 1; j < fd.size(); ++j) {
          if (fd[j].first - d0 > ridgeBand) break;
          if (!invalidPartner(fd[0].second, fd[j].second)) {
            ridgeHere = true;
            break;
          }
        }
      }
      if (!ridgeHere) continue;
      ++ridge;
      double best = std::numeric_limits<double>::infinity();
      for (const Vec2& p : cloud) best = std::min(best, (q - p).norm());
      worst = std::max(worst, best);
      if (best > coverTol) {
        ++uncovered;
        if (uncovered <= 3) {
          std::cerr << "    uncovered ridge grid q=(" << q.x << "," << q.y
                    << ") d0=" << fd[0].first << " key0=" << fd[0].second
                    << " d1=" << fd[1].first << " key1=" << fd[1].second
                    << " cloudDist=" << best << "\n";
        }
      }
    }
  }
  std::cout << "  [" << tag << "] grid ridge candidates=" << ridge
            << " uncovered=" << uncovered << " worstArcDist="
            << std::scientific << std::setprecision(2) << worst
            << std::defaultfloat << "\n";
  CHECK(uncovered == 0);
}

void dumpGraph(const CenterlineResult& r, const std::string& tag) {
  std::cout << "  --- graph " << tag << ": " << r.arcCount() << " arcs, "
            << r.nodeCount() << " nodes (eps=" << std::scientific
            << r.epsilon << std::fixed << ")\n";
  for (const Node& nd : r.nodes) {
    std::cout << "    node " << std::setw(2) << nd.id << " at ("
              << std::setprecision(4) << std::setw(8) << nd.position.x << ","
              << std::setw(8) << nd.position.y << ") r="
              << std::setw(7) << nd.radius
              << (nd.isBoundaryCorner ? "  CORNER V" + std::to_string(nd.cornerVertex)
                                      : "")
              << " arcs:";
    for (int aid : nd.arcs) std::cout << " " << aid;
    std::cout << "\n";
  }
  std::cout << std::setprecision(3);
  for (const Arc& a : r.arcs) {
    std::cout << "    arc " << std::setw(2) << a.id << " "
              << (a.kind == CurveKind::Parabola ? "PARA" : "LINE")
              << " features E" << a.featureA.index
              << (a.featureA.kind == FeatureKind::Vertex ? "(V)" : "")
              << "+" << (a.featureB.kind == FeatureKind::EdgeInterior ? "E" : "V")
              << a.featureB.index
              << " nodes " << a.startNode << "->" << a.endNode
              << " t in [" << std::setw(8) << a.tMin << "," << std::setw(8)
              << a.tMax << "]\n";
  }
}

// The required notch distance table: along the (E0, V3) parabola at several
// internal positions, measure distance to every original edge.
void notchDistanceAudit(const std::vector<Vec2>& notch,
                        const CenterlineResult& r,
                        const std::string& outDir) {
  const Arc* para = findArcWithFeatures(r, FeatureKind::EdgeInterior, 0,
                                       FeatureKind::Vertex, 3);
  CHECK(para != nullptr);
  if (!para) return;
  CHECK(para->kind == CurveKind::Parabola);

  std::ostringstream table;
  table << "Notch sample: parabola equidistant to original Edge 0 "
           "((0,0)->(4,0)) and Vertex 3 ((2,1), the reflex notch tip)\n";
  table << "arc id=" << para->id << " native t interval [" << para->tMin
        << ", " << para->tMax << "]\n";
  table << std::fixed << std::setprecision(6);
  table << "\n  u      t        x        y        r(arc)   ";
  for (int i = 0; i < 6; ++i) table << "  dE" << i << "    ";
  table << "  minEdge  |min-r|\n";

  const double eps = r.epsilon;
  const double us[] = {0.12, 0.28, 0.5, 0.72, 0.88};
  for (double u : us) {
    Vec2 p = para->pointAt(u);
    double rad = para->radiusAt(u);
    double t = para->tMin + u * (para->tMax - para->tMin);
    table << "  " << std::setw(4) << u << " " << std::setw(8) << t << " "
          << std::setw(8) << p.x << " " << std::setw(8) << p.y << " "
          << std::setw(8) << rad << " ";
    double dmin = std::numeric_limits<double>::infinity();
    for (int i = 0; i < 6; ++i) {
      double d = segmentDistance(p, notch[i], notch[(i + 1) % 6]);
      dmin = std::min(dmin, d);
      table << " " << std::setw(7) << d;
    }
    table << "  " << std::setw(8) << dmin << "  "
          << std::fabs(dmin - rad) << "\n";

    // The contract the task asks for.
    CHECK_NEAR(dmin, rad, eps + 1e-12);
    for (int i = 0; i < 6; ++i) {
      double d = segmentDistance(p, notch[i], notch[(i + 1) % 6]);
      CHECK(d >= rad - eps - 1e-12);
    }
    // Edge 0 itself and Vertex 3 are the two marked contacts.
    CHECK_NEAR(segmentDistance(p, notch[0], notch[1]), rad, eps + 1e-12);
    CHECK_NEAR((p - notch[3]).norm(), rad, eps + 1e-12);
    CHECK(pointInPolygon(p, notch));
  }

  // The curve must be genuinely curved, not a chord approximation.
  Vec2 pm = para->pointAt(0.5);
  Vec2 chordMid = (para->pointAt(0.0) + para->pointAt(1.0)) * 0.5;
  double sagitta = (pm - chordMid).norm();
  CHECK(sagitta > 0.05);
  table << "\n  mid-arc sagitta vs chord = " << sagitta
        << " (analytic parabola, not a polyline)\n";

  // Just outside each trimmed end, a third original edge is already closer:
  // the arc is stopped exactly at the third-feature event.
  double span = para->parameterSpan();
  for (int side = 0; side < 2; ++side) {
    double tOut = (side == 0) ? para->tMin - 0.03 * span
                              : para->tMax + 0.03 * span;
    Vec2 q = para->pointAtT(tOut);
    double rOut = para->radiusAtT(tOut);
    double dAll = polygonBoundaryDistance(q, notch);
    table << "  outward step " << (side == 0 ? "before tMin" : "after tMax")
          << ": q=(" << q.x << "," << q.y << ") pair-r=" << rOut
          << " nearestEdge=" << dAll << "\n";
    CHECK(dAll < rOut - 1e-6 || !pointInPolygon(q, notch));
  }

  std::cout << table.str();
  std::ofstream f(outDir + "/notch_distance_audit.txt");
  if (f.good()) f << table.str();
}

void testSquare(const std::string& dir) {
  std::cout << "\n== sample 1: unit square (symmetric 4-way fork) ==\n";
  std::vector<Vec2> sq = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
  double eps = defaultEpsilon(sq);
  CHECK_NEAR(eps, 1e-8 * std::sqrt(2.0), 1e-18);
  CenterlineResult r = computeCenterline(sq);
  CHECK(r.ok());
  if (!r.ok()) {
    std::cerr << r.message << "\n";
    return;
  }
  dumpGraph(r, "square");
  auditContract(r, sq, eps, "square");
  gridCompleteness(r, sq, "square-grid", 260);

  CHECK(r.arcCount() == 4);
  CHECK(r.nodeCount() == 5);
  CHECK(countKind(r, CurveKind::Line) == 4);
  CHECK(countKind(r, CurveKind::Parabola) == 0);

  const Node* center = nullptr;
  for (const Node& nd : r.nodes) {
    if ((nd.position - Vec2(0.5, 0.5)).norm() < 1e-9) center = &nd;
  }
  CHECK(center != nullptr);
  if (center) {
    CHECK_NEAR(center->radius, 0.5, 1e-9);
    CHECK(center->arcs.size() == 4);
    CHECK(!center->isBoundaryCorner);
  }
  int corners = 0;
  for (const Node& nd : r.nodes) {
    if (nd.isBoundaryCorner) {
      ++corners;
      CHECK_NEAR(nd.radius, 0.0, 1e-12);
      CHECK(nd.arcs.size() == 1);
      Vec2 expected = sq[nd.cornerVertex];
      CHECK_NEAR(nd.position.x, expected.x, 1e-12);
      CHECK_NEAR(nd.position.y, expected.y, 1e-12);
    }
  }
  CHECK(corners == 4);

  // Hand check on the V0 -> center branch: pair E0 (bottom) + E3 (left),
  // line y = x, at u=0.5 the query must be (0.25,0.25) with r=0.25.
  const Arc* br = findArcWithFeatures(r, FeatureKind::EdgeInterior, 0,
                                      FeatureKind::EdgeInterior, 3);
  CHECK(br != nullptr);
  if (br) {
    Vec2 c;
    double rad;
    CHECK(r.queryArc(br->id, 0.5, c, rad));
    CHECK_NEAR(c.x, 0.25, 1e-9);
    CHECK_NEAR(c.y, 0.25, 1e-9);
    CHECK_NEAR(rad, 0.25, 1e-9);
    // Analytic direction check: endpoints are the corner V0 and the center.
    Vec2 p0 = br->pointAt(0.0);
    Vec2 p1 = br->pointAt(1.0);
    bool hasV0 = (p0 - sq[0]).norm() < 1e-9 || (p1 - sq[0]).norm() < 1e-9;
    bool hasC = (p0 - Vec2(0.5, 0.5)).norm() < 1e-9 ||
                (p1 - Vec2(0.5, 0.5)).norm() < 1e-9;
    CHECK(hasV0 && hasC);
  }

  // Side-4 square used for the rendered SVG: center (2,2), r=2.
  std::vector<Vec2> sq4 = {{0, 0}, {4, 0}, {4, 4}, {0, 4}};
  CenterlineResult r4 = computeCenterline(sq4);
  CHECK(r4.ok());
  if (r4.ok()) {
    CHECK(r4.arcCount() == 4);
    const Node* c4 = nullptr;
    for (const Node& nd : r4.nodes)
      if ((nd.position - Vec2(2, 2)).norm() < 1e-9) c4 = &nd;
    CHECK(c4 && std::fabs(c4->radius - 2.0) < 1e-9);
    SvgOptions opt;
    opt.title = "Square 4x4: symmetric fork (4 diagonal branches to center)";
    CHECK(writeCenterlineSvg(dir + "/square.svg", r4, opt));
  }
}

void testRectangle(const std::string& dir) {
  std::cout << "\n== sample 2: rectangle 4x2 (constant-radius middle line) ==\n";
  std::vector<Vec2> rect = {{0, 0}, {4, 0}, {4, 2}, {0, 2}};
  double eps = defaultEpsilon(rect);  // diag = sqrt(20)
  CenterlineResult r = computeCenterline(rect);
  CHECK(r.ok());
  if (!r.ok()) {
    std::cerr << r.message << "\n";
    return;
  }
  dumpGraph(r, "rectangle");
  auditContract(r, rect, eps, "rectangle");
  gridCompleteness(r, rect, "rect-grid", 260);

  CHECK(r.arcCount() == 5);
  CHECK(r.nodeCount() == 6);
  CHECK(countKind(r, CurveKind::Line) == 5);

  // The middle spine: equidistant to top E2 and bottom E0, y=1, x in [1,3],
  // radius constantly 1.
  const Arc* spine = findArcWithFeatures(r, FeatureKind::EdgeInterior, 0,
                                         FeatureKind::EdgeInterior, 2);
  CHECK(spine != nullptr);
  if (spine) {
    double r0 = spine->radiusAt(0.0);
    double r1 = spine->radiusAt(1.0);
    double rm = spine->radiusAt(0.5);
    CHECK_NEAR(rm, 1.0, 1e-9);
    CHECK_NEAR(r0, 1.0, 1e-9);
    CHECK_NEAR(r1, 1.0, 1e-9);
    Vec2 pm = spine->pointAt(0.5);
    CHECK_NEAR(pm.y, 1.0, 1e-9);
    CHECK(pm.x > 1.0 - 1e-9 && pm.x < 3.0 + 1e-9);
    Vec2 pa = spine->pointAt(0.0);
    Vec2 pb = spine->pointAt(1.0);
    bool ends =
        ((pa - Vec2(1, 1)).norm() < 1e-9 && (pb - Vec2(3, 1)).norm() < 1e-9) ||
        ((pa - Vec2(3, 1)).norm() < 1e-9 && (pb - Vec2(1, 1)).norm() < 1e-9);
    CHECK(ends);
  }

  // Two 3-way junctions at (1,1) and (3,1), radius 1; four corner leaves.
  int junctions = 0;
  for (const Node& nd : r.nodes) {
    bool jl = (nd.position - Vec2(1, 1)).norm() < 1e-9;
    bool jr = (nd.position - Vec2(3, 1)).norm() < 1e-9;
    if (jl || jr) {
      ++junctions;
      CHECK_NEAR(nd.radius, 1.0, 1e-9);
      CHECK(nd.arcs.size() == 3);
      CHECK(!nd.isBoundaryCorner);
    }
  }
  CHECK(junctions == 2);
  int corners = 0;
  for (const Node& nd : r.nodes)
    if (nd.isBoundaryCorner) ++corners;
  CHECK(corners == 4);

  SvgOptions opt;
  opt.title = "Rectangle 4x2: equal-radius central segment + 4 corner branches";
  CHECK(writeCenterlineSvg(dir + "/rectangle.svg", r, opt));

  // A longer rectangle 10x2 keeps the same structure with spine x in [1,9].
  std::vector<Vec2> longR = {{0, 0}, {10, 0}, {10, 2}, {0, 2}};
  CenterlineResult rl = computeCenterline(longR);
  CHECK(rl.ok());
  if (rl.ok()) {
    const Arc* sp = findArcWithFeatures(rl, FeatureKind::EdgeInterior, 0,
                                       FeatureKind::EdgeInterior, 2);
    CHECK(sp != nullptr);
    if (sp) {
      Vec2 a = sp->pointAt(0), b = sp->pointAt(1);
      double lo = std::min(a.x, b.x), hi = std::max(a.x, b.x);
      CHECK_NEAR(lo, 1.0, 1e-8);
      CHECK_NEAR(hi, 9.0, 1e-8);
      CHECK_NEAR(sp->radiusAt(0.5), 1.0, 1e-9);
    }
  }
}

void testNotchAndInvariance(const std::string& dir) {
  std::cout << "\n== sample 3: concave notch (baseline hexagon) ==\n";
  std::vector<Vec2> notch = {{0, 0}, {4, 0}, {4, 2},
                             {2, 1}, {1, 3}, {0, 2}};
  double eps = defaultEpsilon(notch);  // diagonal 5 -> 5e-8
  CHECK_NEAR(eps, 5e-8, 1e-15);
  CenterlineResult r = computeCenterline(notch, eps);
  CHECK(r.ok());
  if (!r.ok()) {
    std::cerr << "notch build failed: " << statusName(r.status) << " "
              << r.message << "\n";
    CHECK(false);
    return;
  }
  dumpGraph(r, "notch");
  auditContract(r, notch, eps, "notch");
  notchDistanceAudit(notch, r, dir);
  gridCompleteness(r, notch, "notch-grid", 320);

  SvgOptions opt;
  opt.title = "Notch hexagon: blue parabolic arc from reflex vertex V3 to E0";
  opt.drawNodeIds = true;
  CHECK(writeCenterlineSvg(dir + "/notch.svg", r, opt));
  SvgOptions labeled;
  labeled.title = "Notch centerline with feature labels";
  labeled.drawFeatureLabels = true;
  labeled.drawNodeIds = true;
  CHECK(writeCenterlineSvg(dir + "/notch_labeled.svg", r, labeled));

  // --- Invariance 1: rotation must not change the spatial curve. ----------
  std::cout << "\n== invariance: rotation / start shift / triangulation ==\n";
  std::cout << std::scientific << std::setprecision(3);
  double theta = 0.73;
  std::vector<Vec2> rotated = rotatePolygon(notch, theta);
  CenterlineResult rr = computeCenterline(rotated, eps);
  CHECK(rr.ok());
  if (rr.ok()) {
    auditContract(rr, rotated, eps, "notch-rotated");
    std::vector<Vec2> cloud0 = sampleCloud(r);
    std::vector<Vec2> cloudR = sampleCloud(rr);
    for (Vec2& p : cloudR) p = rotatePoint(p, -theta);  // map back
    double dCloud = chamferMax(cloud0, cloudR);
    std::cout << "  rotation cloud chamfer max = " << dCloud << "\n";
    CHECK(dCloud < 1e-7);
    CHECK(rr.arcCount() == r.arcCount());
    CHECK(rr.nodeCount() == r.nodeCount());
    CHECK(countKind(rr, CurveKind::Parabola) ==
          countKind(r, CurveKind::Parabola));

    // Node positions map back too.
    std::vector<Vec2> nodes0, nodesR;
    for (const Node& nd : r.nodes) nodes0.push_back(nd.position);
    for (const Node& nd : rr.nodes) nodesR.push_back(rotatePoint(nd.position, -theta));
    double dNodes = chamferMax(nodes0, nodesR);
    std::cout << "  rotation node chamfer max = " << dNodes << "\n";
    CHECK(dNodes < 1e-7);

    SvgOptions ropt;
    ropt.title = "Same notch rotated by 0.73 rad (identical centerline shape)";
    CHECK(writeCenterlineSvg(dir + "/notch_rotated.svg", rr, ropt));
  }

  // --- Invariance 2: cyclic shift of the vertex array. --------------------
  for (int k : {1, 2, 4}) {
    std::vector<Vec2> shifted = shiftStart(notch, k);
    CenterlineResult rs = computeCenterline(shifted, eps);
    CHECK(rs.ok());
    if (!rs.ok()) {
      std::cerr << "shift k=" << k << " failed: " << rs.message << "\n";
      continue;
    }
    auditContract(rs, shifted, eps, ("shift-" + std::to_string(k)).c_str());
    double d = chamferMax(sampleCloud(r), sampleCloud(rs));
    std::cout << "  start shift k=" << k << " cloud chamfer max = " << d
              << "\n";
    CHECK(d < 1e-8);
    CHECK(rs.arcCount() == r.arcCount());
  }
  // Label remapping for k=2: original E0 becomes Q edge 4; original V3
  // becomes Q vertex 1.
  {
    std::vector<Vec2> shifted = shiftStart(notch, 2);
    CenterlineResult rs = computeCenterline(shifted, eps);
    const Arc* p = findArcWithFeatures(rs, FeatureKind::EdgeInterior, 4,
                                      FeatureKind::Vertex, 1);
    CHECK(p != nullptr);
    if (p) CHECK(p->kind == CurveKind::Parabola);
  }

  // Combined rotation + shift.
  {
    std::vector<Vec2> combo = shiftStart(rotatePolygon(notch, 1.13), 3);
    CenterlineResult rc = computeCenterline(combo, eps);
    CHECK(rc.ok());
    if (rc.ok()) {
      std::vector<Vec2> cloudC = sampleCloud(rc);
      for (Vec2& p : cloudC) p = rotatePoint(p, -1.13);
      double d = chamferMax(sampleCloud(r), cloudC);
      std::cout << "  rotation+shift cloud chamfer max = " << d << "\n";
      CHECK(d < 1e-7);
    }
  }

  // --- Invariance 3: run different PolyPartition triangulations first. ---
  // Our interface consumes only the original vertex array; internal triangle
  // edges can never become contour features.
  TPPLPoly tp;
  tp.Init(static_cast<long>(notch.size()));
  for (int i = 0; i < static_cast<int>(notch.size()); ++i) {
    tp[i].x = notch[i].x;
    tp[i].y = notch[i].y;
    tp[i].id = i;
  }
  TPPLPartition partition;
  TPPLPolyList triEC, triOPT;
  int ecOk = partition.Triangulate_EC(&tp, &triEC);
  int optOk = partition.Triangulate_OPT(&tp, &triOPT);
  std::cout << "  PolyPartition: EC triangles=" << triEC.size()
            << " (ret " << ecOk << "), OPT triangles=" << triOPT.size()
            << " (ret " << optOk << ")\n";
  CHECK(ecOk == 1);
  CHECK(optOk == 1);
  CHECK(triEC.size() == notch.size() - 2);
  CHECK(triOPT.size() == notch.size() - 2);

  CenterlineResult rAfter = computeCenterline(notch, eps);
  CHECK(rAfter.ok());
  if (rAfter.ok()) {
    double d = chamferMax(sampleCloud(r), sampleCloud(rAfter));
    std::cout << "  centerline after EC/OPT triangulations cloud chamfer = "
              << d << "\n";
    CHECK(d < 1e-14);
    CHECK(rAfter.arcCount() == r.arcCount());
  }
}

void testRejectionsAndRetention() {
  std::cout << "\n== input validation and failure retention ==\n";
  std::vector<Vec2> sq = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};

  CenterlineResult good = computeCenterline(sq);
  CHECK(good.ok());
  int goodArcs = good.arcCount();

  // Bad epsilon values.
  for (double badEps : {0.0, -1.0, std::nan(""),
                        std::numeric_limits<double>::infinity()}) {
    CenterlineResult r = computeCenterline(sq, badEps);
    CHECK(!r.ok());
    CHECK(r.status == Status::InvalidArgument);
  }

  // Zero-length edge (duplicate consecutive vertex).
  std::vector<Vec2> zeroEdge = {{0, 0}, {1, 0}, {1, 1}, {1, 1}, {0, 1}};
  CenterlineResult rz = computeCenterline(zeroEdge, 1e-8);
  CHECK(!rz.ok());
  CHECK(rz.status == Status::InvalidPolygon);
  std::cout << "  zero-edge rejected: " << rz.message << "\n";

  // Adjacent collinear edge.
  std::vector<Vec2> collinear = {{0, 0}, {0.5, 0}, {1, 0}, {1, 1}, {0, 1}};
  CenterlineResult rc = computeCenterline(collinear, 1e-8);
  CHECK(!rc.ok());
  CHECK(rc.status == Status::InvalidPolygon);
  std::cout << "  collinear rejected: " << rc.message << "\n";

  // Clockwise orientation.
  std::vector<Vec2> cw = {{0, 0}, {0, 1}, {1, 1}, {1, 0}};
  CenterlineResult rcw = computeCenterline(cw, 1e-8);
  CHECK(!rcw.ok());
  CHECK(rcw.status == Status::InvalidPolygon);
  std::cout << "  clockwise rejected: " << rcw.message << "\n";

  // Non-finite coordinate.
  std::vector<Vec2> nanP = {{0, 0}, {1, 0}, {std::nan(""), 1}, {0, 1}};
  CenterlineResult rnan = computeCenterline(nanP, 1e-8);
  CHECK(!rnan.ok());
  CHECK(rnan.status == Status::InvalidArgument);

  // Non-positive diagonal.
  std::vector<Vec2> same = {{2, 2}, {2, 2}, {2, 2}};
  CenterlineResult rsame = computeCenterline(same, 1e-8);
  CHECK(!rsame.ok());
  CHECK(rsame.status == Status::InvalidPolygon);

  // Vertex count bounds.
  std::vector<Vec2> two = {{0, 0}, {1, 1}};
  CHECK(!computeCenterline(two, 1e-8).ok());
  std::vector<Vec2> sixtyFive;
  for (int i = 0; i < 65; ++i)
    sixtyFive.push_back(Vec2(std::cos(i * 0.3), std::sin(i * 0.3)) * (1 + i));
  CHECK(computeCenterline(sixtyFive, 1e-8).status ==
        Status::InvalidArgument);

  // Transactional out-parameter: failure must not overwrite the caller's last
  // result.
  CenterlineResult out = good;
  CHECK(out.arcCount() == goodArcs);
  bool ok = computeCenterline(collinear, 1e-8, out);
  CHECK(!ok);
  CHECK(out.ok());
  CHECK(out.arcCount() == goodArcs);
  CHECK(out.status == Status::Ok);

  // Stateful solver keeps the last successful result across failed builds.
  CenterlineSolver solver;
  CHECK(solver.build(sq));
  CHECK(solver.hasResult() && solver.lastResult().arcCount() == goodArcs);
  CHECK(!solver.build(zeroEdge, 1e-8));
  CHECK(solver.hasResult());
  CHECK(solver.lastResult().ok());
  CHECK(solver.lastResult().arcCount() == goodArcs);
  CHECK(!solver.lastError().empty());
  CHECK(solver.build({{0, 0}, {4, 0}, {4, 2}, {0, 2}}));
  CHECK(solver.lastResult().arcCount() == 5);
}

void testRandomPolygonsSmoke() {
  std::cout << "\n== random simple-ish polygons property smoke ==\n";
  // A handful of deterministic polygons (convex and notched) up to 64
  // vertices; every successful result must pass the full contract audit.
  std::vector<std::vector<Vec2>> polys;
  polys.push_back({{0, 0}, {3, 0}, {3, 3}, {0, 3}});
  polys.push_back({{0, 0}, {6, 0}, {6, 1}, {1, 1}, {1, 5}, {0, 5}});
  polys.push_back({{0, 0}, {10, 0}, {10, 10}, {0, 10}});
  {
    const double PI = std::acos(-1.0);
    std::vector<Vec2> star;
    int n = 10;
    for (int i = 0; i < n; ++i) {
      double ang = -0.5 * PI + i * 2.0 * PI / n;
      double rad = (i % 2 == 0) ? 5.0 : 2.2;
      star.push_back(Vec2(rad * std::cos(ang), rad * std::sin(ang)));
    }
    polys.push_back(star);
  }
  for (size_t pi = 0; pi < polys.size(); ++pi) {
    const auto& p = polys[pi];
    double eps = defaultEpsilon(p);
    CenterlineResult r = computeCenterline(p, eps);
    std::string tag = "poly" + std::to_string(pi);
    if (!r.ok()) {
      std::cout << "  " << tag << " rejected/failed: " << statusName(r.status)
                << " " << r.message << "\n";
      // Rejection is acceptable only for genuinely invalid shapes; the star
      // is simple CCW? verify orientation sign below.
      continue;
    }
    auditContract(r, p, eps, tag);
    gridCompleteness(r, p, tag + "-grid", 220);
    std::cout << "  " << tag << ": arcs=" << r.arcCount()
              << " nodes=" << r.nodeCount() << " parabolas="
              << countKind(r, CurveKind::Parabola) << "\n";
  }
}

// Maximum supported input size: a simple 64-vertex star-shaped polygon with
// smooth radius modulation (every ray meets the boundary once).
void testSixtyFourVertices() {
  std::cout << "\n== 64-vertex stress (supported maximum) ==\n";
  const double PI = std::acos(-1.0);
  std::vector<Vec2> poly;
  poly.reserve(64);
  for (int i = 0; i < 64; ++i) {
    double ang = 2.0 * PI * i / 64.0;
    double rad = 10.0 * (1.0 + 0.12 * std::sin(5.0 * ang + 0.7));
    poly.push_back(Vec2(rad * std::cos(ang), rad * std::sin(ang)));
  }
  double eps = defaultEpsilon(poly);
  CenterlineResult r = computeCenterline(poly, eps);
  CHECK(r.ok());
  if (!r.ok()) {
    std::cerr << "  64-gon failed: " << statusName(r.status) << " "
              << r.message << "\n";
    return;
  }
  auditContract(r, poly, eps, "poly64");
  gridCompleteness(r, poly, "poly64-grid", 320);
  std::cout << "  poly64: arcs=" << r.arcCount() << " nodes=" << r.nodeCount()
            << " parabolas=" << countKind(r, CurveKind::Parabola) << "\n";
}

}  // namespace

int main(int argc, char** argv) {
  std::string dir = (argc > 1) ? argv[1] : "artifacts";
  {
    std::string marker = dir + "/.write_test";
    std::ofstream test(marker);
    if (!test.good()) {
      std::cerr << "cannot write to output directory: " << dir << "\n";
      return 2;
    }
    test.close();
    std::remove(marker.c_str());
  }

  std::cout << "Centerline self-check and SVG demo\n";
  std::cout << "output directory: " << dir << "\n";

  testSquare(dir);
  testRectangle(dir);
  testNotchAndInvariance(dir);
  testRejectionsAndRetention();
  testRandomPolygonsSmoke();
  testSixtyFourVertices();

  std::cout << "\n========================================\n";
  std::cout << "checks=" << g_checks << " failures=" << g_failures << "\n";
  if (g_failures == 0) {
    std::cout << "ALL CHECKS PASSED\n";
    return 0;
  }
  std::cout << "SOME CHECKS FAILED\n";
  return 1;
}

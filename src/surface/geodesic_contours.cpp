// Fixed-radius geodesic wavefront (iso-distance contour) extraction on top of the
// complete MMP window propagation produced by GeodesicAlgorithmExact.
//
// The strategy is purely intrinsic:
//   1. Inside each face every adjacent MMP window is represented exactly by a
//      circular branch centered at its unfolded pseudo-source, restricted to the
//      region where the ray from the pseudo-source crosses the window's edge
//      interval first (the visibility cone intersected with the triangle side of
//      the edge). Sources lying in the face add an unrestricted circle.
//   2. Circle/circle clipping keeps, per branch, the angular region it actually
//      wins: the nearest-source distance, including window competition and
//      equivalent branches. The in-face minimum over these branches equals the
//      exact shortest-path distance on the whole triangle.
//   3. The surviving arcs are stitched across original edges through one canonical
//      edge point (never by 3D proximity), then discretized by sag so the two-sided
//      Hausdorff distance between each arc and its chord chain stays below
//      maxChordError.
//
// Vertex distances are never handed to marching triangles: a source fully inside a
// large triangle therefore still yields its full in-face circle even when all three
// vertex distances exceed the radius.

#include "geometrycentral/surface/exact_geodesics.h"
#include "geometrycentral/surface/barycentric_coordinate_helpers.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <stdexcept>
#include <vector>

namespace geometrycentral {
namespace surface {

namespace {

constexpr double PI = 3.14159265358979323846;
constexpr double TWO_PI = 2.0 * PI;

double clampUnit(double x) { return std::max(-1.0, std::min(1.0, x)); }

double normalizeAngle(double a) {
  a = std::fmod(a, TWO_PI);
  if (a < 0.0) a += TWO_PI;
  return a;
}

// A subset of a circle parameterized by absolute angles in [0, 2*pi). Stored as
// disjoint, non-wrapping pieces [start, end] with 0 <= start < end <= 2*pi.
class AngleSet {
public:
  std::vector<std::pair<double, double>> pieces;

  static AngleSet fullCircle() {
    AngleSet s;
    s.pieces.emplace_back(0.0, TWO_PI);
    return s;
  }
  bool empty() const { return pieces.empty(); }

  bool contains(double a) const {
    a = normalizeAngle(a);
    for (const auto& p : pieces) {
      if (a >= p.first - 1e-15 && a <= p.second + 1e-15) return true;
    }
    return false;
  }

  // Generic AND / A-MINUS-B operation via a boundary sweep.
  static AngleSet combine(const AngleSet& A, const AngleSet& B, bool subtract) {
    std::vector<double> cuts = {0.0, TWO_PI};
    for (const auto& p : A.pieces) {
      cuts.push_back(p.first);
      cuts.push_back(p.second);
    }
    for (const auto& p : B.pieces) {
      cuts.push_back(p.first);
      cuts.push_back(p.second);
    }
    std::sort(cuts.begin(), cuts.end());
    cuts.erase(std::unique(cuts.begin(), cuts.end(),
                           [](double x, double y) { return std::abs(x - y) < 1e-14; }),
               cuts.end());

    AngleSet out;
    bool inRun = false;
    double runStart = 0.0;
    for (size_t i = 0; i + 1 < cuts.size(); ++i) {
      double lo = cuts[i];
      double hi = cuts[i + 1];
      if (hi - lo < 1e-14) continue;
      double mid = 0.5 * (lo + hi);
      bool a = A.contains(mid);
      bool b = B.contains(mid);
      bool keep = subtract ? (a && !b) : (a && b);
      if (keep && !inRun) {
        runStart = lo;
        inRun = true;
      } else if (!keep && inRun) {
        out.pieces.emplace_back(runStart, lo);
        inRun = false;
      }
    }
    if (inRun) out.pieces.emplace_back(runStart, TWO_PI);
    return out;
  }

  AngleSet intersected(const AngleSet& other) const { return combine(*this, other, false); }
  AngleSet minus(const AngleSet& other) const { return combine(*this, other, true); }

  AngleSet united(const AngleSet& other) const {
    struct Event {
      double x;
      int delta;
    };
    std::vector<Event> events;
    int balance = 0;
    for (const auto& p : pieces) {
      events.push_back({p.first, +1});
      events.push_back({p.second, -1});
    }
    for (const auto& p : other.pieces) {
      events.push_back({p.first, +1});
      events.push_back({p.second, -1});
    }
    std::sort(events.begin(), events.end(), [](const Event& e1, const Event& e2) {
      if (e1.x != e2.x) return e1.x < e2.x;
      return e1.delta < e2.delta;
    });
    AngleSet out;
    bool inRun = false;
    double runStart = 0.0;
    for (const Event& e : events) {
      bool wasInside = balance > 0;
      balance += e.delta;
      bool isInside = balance > 0;
      if (isInside && !wasInside) {
        runStart = e.x;
        inRun = true;
      } else if (!isInside && wasInside && inRun) {
        out.pieces.emplace_back(runStart, e.x);
        inRun = false;
      }
    }
    return out;
  }

  // Restrict the circle (center c, radius r) to the halfplane dot(n, x) >= b.
  // Flags a strict tangency (single contact point) so callers can reject critical
  // radii.
  AngleSet clippedByHalfplane(const Vector2& c, double r, const Vector2& n, double b,
                              bool& sawTangency) const {
    double s = dot(n, c) - b; // signed distance of the center from the line
    if (s >= r) {
      if (std::abs(s - r) <= 1e-10 * std::max(1.0, r)) sawTangency = true;
      return *this;
    }
    if (s <= -r) {
      if (std::abs(s + r) <= 1e-10 * std::max(1.0, r)) sawTangency = true;
      return AngleSet();
    }
    if (r - std::abs(s) <= 1e-10 * r) sawTangency = true;

    double am = std::atan2(n.y, n.x);
    // n.(c + r u) >= b  <=>  cos(theta - am) >= -s/r
    double delta = std::acos(clampUnit(-s / r));
    double lo = am - delta;
    double hi = am + delta;
    double shift = std::floor(lo / TWO_PI) * TWO_PI;
    lo -= shift;
    hi -= shift; // lo in [0, 2*pi), hi in (lo, lo + 2*pi]
    AngleSet inside;
    if (hi <= TWO_PI) {
      inside.pieces.emplace_back(lo, hi);
    } else {
      inside.pieces.emplace_back(lo, TWO_PI);
      inside.pieces.emplace_back(0.0, hi - TWO_PI);
    }
    return this->intersected(inside);
  }
};

// Halfplane dot(n, x) >= b in a face's local coordinates.
struct Halfplane {
  Vector2 n;
  double b;
};

// 2D frame of one original triangle: q[0] at the origin, q[1] along face.halfedge(),
// q[2] the remaining corner.
struct FaceFrame {
  Face face;
  std::array<Vector2, 3> q;
  double scale = 1.0;

  Vector2 pointFromBary(const Vector3& bary) const {
    return q[0] * bary.x + q[1] * bary.y + q[2] * bary.z;
  }

  Vector3 baryFromPoint(const Vector2& p) const {
    Vector2 e1 = q[1] - q[0];
    Vector2 e2 = q[2] - q[0];
    double det = cross(e1, e2);
    Vector2 v = p - q[0];
    double b1 = cross(v, e2) / det;
    double b2 = cross(e1, v) / det;
    return Vector3{1.0 - b1 - b2, b1, b2};
  }
};

// One unfolded (pseudo-)source wavefront inside a face. The level set at the query
// radius is a circle centered at c with radius (radius - d). domainRegions is a union
// of halfplane intersections (each inner list is AND-ed, the outer list OR-ed); an
// empty outer list means the whole face.
struct Branch {
  Vector2 c;
  double d;
  unsigned sourceIndex;
  std::vector<std::vector<Halfplane>> domainRegions;

  bool wholeFace() const { return domainRegions.empty(); }
};

// Arc of the true wavefront inside one face.
struct FaceArc {
  Face face;
  Vector2 center;
  double radius;
  double angleStart;
  double angleSweep; // positive, CCW, at most 2*pi
  unsigned sourceIndex;
  SurfacePoint endA;
  SurfacePoint endB;
  size_t nodeA = std::numeric_limits<size_t>::max();
  size_t nodeB = std::numeric_limits<size_t>::max();
};

struct Node {
  SurfacePoint point;
  Face frameFace;
  Vector2 framePosition;
  bool onBoundary = false;
};

struct Incidence {
  size_t arc;
  int direction; // +1: arc leaves its nodeA, -1: arc arrives at its nodeB
};

struct EdgeCross {
  double t;
  size_t nodeId;
};

} // unnamed namespace

// All bookkeeping is local to the extractor; the solver's windows are read only.
class GeodesicContourExtractor {
public:
  GeodesicContourExtractor(const GeodesicAlgorithmExact& solver_, double radius_, double chordError_)
      : solver(solver_), mesh(solver_.mesh), geom(solver_.geom), radius(radius_),
        chordError(chordError_) {}

  std::vector<GeodesicContour> run() {
    double globalScale = computeScale();
    edgeTolerance = 1e-11 * std::max(1.0, globalScale);
    pointTolerance = 1e-10 * std::max(1.0, globalScale);

    rejectCriticalVertexRadii();

    geom.requireEdgeLengths();
    geom.requireHalfedgeVectorsInFace();

    faceFrames = FaceData<FaceFrame>(mesh);
    for (Face f : mesh.faces()) faceFrames[f] = buildFrame(f);

    edgeCrossings = EdgeData<std::vector<EdgeCross>>(mesh);
    faceNodeLists = FaceData<std::vector<size_t>>(mesh);
    nodes.reserve(mesh.nEdges());

    for (Face f : mesh.faces()) processFace(f);

    buildEdgeNodes();
    resolveArcEndpoints();
    buildIncidence();
    auto walked = walkComponents();
    discretize(walked);

    geom.unrequireHalfedgeVectorsInFace();
    return outputComponents;
  }

private:
  const GeodesicAlgorithmExact& solver;
  SurfaceMesh& mesh;
  IntrinsicGeometryInterface& geom;
  double radius;
  double chordError;
  double edgeTolerance = 1e-11;
  double pointTolerance = 1e-10;

  FaceData<FaceFrame> faceFrames{mesh};
  EdgeData<std::vector<EdgeCross>> edgeCrossings{mesh};
  FaceData<std::vector<size_t>> faceNodeLists{mesh};
  std::vector<Node> nodes;
  std::vector<FaceArc> arcs;
  std::vector<std::vector<Incidence>> incidence;
  std::vector<GeodesicContour> outputComponents;

  double computeScale() {
    geom.requireEdgeLengths();
    double scale = 1.0;
    for (Edge e : mesh.edges()) scale = std::max(scale, geom.edgeLengths[e]);
    return scale;
  }

  void rejectCriticalVertexRadii() {
    double crit = 1e-9 * std::max(1.0, radius);
    for (Vertex v : mesh.vertices()) {
      double d = solver.getDistance(SurfacePoint(v));
      if (d >= GEODESIC_INF / 2.0) continue; // component without a source
      if (std::abs(d - radius) <= crit) {
        throw std::domain_error("contour radius passes through an original mesh vertex");
      }
    }
  }

  FaceFrame buildFrame(Face f) {
    FaceFrame frame;
    frame.face = f;
    Halfedge he0 = f.halfedge();
    Halfedge he2 = he0.next().next();
    frame.q[0] = Vector2{0.0, 0.0};
    frame.q[1] = geom.halfedgeVectorsInFace[he0];
    frame.q[2] = -geom.halfedgeVectorsInFace[he2];
    frame.scale = std::max({(frame.q[1] - frame.q[0]).norm(), (frame.q[2] - frame.q[1]).norm(),
                            (frame.q[0] - frame.q[2]).norm()});
    return frame;
  }

  // Unit direction along the halfedge, the inward normal (into this triangle), the
  // edge origin and the edge length, all in the face frame.
  void edgeFrameVectors(const FaceFrame& frame, Halfedge he, Vector2& ex, Vector2& nIn,
                        Vector2& origin, double& length) const {
    int i = halfedgeIndexInTriangle(he);
    Vector2 qi = frame.q[i];
    Vector2 qj = frame.q[(i + 1) % 3];
    Vector2 qk = frame.q[(i + 2) % 3];
    Vector2 dir = qj - qi;
    length = dir.norm();
    ex = dir / length;
    Vector2 left{-ex.y, ex.x};
    nIn = dot(left, qk - qi) >= 0.0 ? left : -left;
    origin = qi;
  }

  // Unfold an MMP window pseudo-source into the face frame. The window's distance
  // formula places the pseudo-source on the outward side of the evaluating
  // halfedge: in the canonical edge.halfedge() frame it sits at
  // (pseudo_x, pseudo_y) with pseudo_y <= 0, and a twin halfedge only reverses the
  // along-edge coordinate. The depth (negative, outward of this face) is therefore
  // always pseudo_y, for FROM_SOURCE and FROM_HALFEDGE windows alike; source faces
  // additionally contribute an unrestricted circle at the true source.
  Vector2 pseudoSourceInFace(const FaceFrame& frame, Halfedge he, const_interval_pointer interval,
                             double pseudoX, double pseudoY) const {
    (void)interval;
    Edge e = he.edge();
    double length = geom.edgeLengths[e];
    Vector2 ex, nIn, origin;
    double len;
    edgeFrameVectors(frame, he, ex, nIn, origin, len);
    double x = he.orientation() ? pseudoX : length - pseudoX;
    return origin + ex * x + nIn * pseudoY;
  }

  void windowRangeInFace(Halfedge he, double start, double stop, double& lo, double& hi) const {
    Edge e = he.edge();
    double length = geom.edgeLengths[e];
    if (he.orientation()) {
      lo = start;
      hi = stop;
    } else {
      lo = length - stop;
      hi = length - start;
    }
  }

  static void sideHalfplane(const Vector2& qi, const Vector2& qj, const Vector2& qk,
                            Vector2& n, double& b) {
    Vector2 dir = qj - qi;
    Vector2 left{-dir.y, dir.x};
    if (dot(left, qk - qi) < 0.0) left = -left;
    n = left / dir.norm();
    b = dot(n, qi);
  }

  // Inward halfplane of one triangle edge in face coordinates.
  void edgeSide(const FaceFrame& frame, Halfedge he, Vector2& n, double& b, Vector2& qi,
                Vector2& qj) const {
    int i = halfedgeIndexInTriangle(he);
    qi = frame.q[i];
    qj = frame.q[(i + 1) % 3];
    Vector2 qk = frame.q[(i + 2) % 3];
    sideHalfplane(qi, qj, qk, n, b);
  }

  // Part of a circle lying inside the triangle (three inward halfplanes).
  AngleSet triangleDomain(const FaceFrame& frame, const Vector2& c, double r,
                          bool& tangency) const {
    AngleSet domain = AngleSet::fullCircle();
    for (int i = 0; i < 3; ++i) {
      Vector2 n;
      double b;
      sideHalfplane(frame.q[i], frame.q[(i + 1) % 3], frame.q[(i + 2) % 3], n, b);
      domain = domain.clippedByHalfplane(c, r, n, b, tangency);
      if (domain.empty()) break;
    }
    return domain;
  }

  // Halfplane through c and `through`, keeping the side containing `contained`.
  static Halfplane rayHalfplane(const Vector2& c, const Vector2& through,
                                const Vector2& contained) {
    Vector2 dir = through - c;
    Vector2 left{-dir.y, dir.x};
    if (dot(left, contained - c) < 0.0) left = -left;
    double len = dir.norm();
    Halfplane hp;
    hp.n = left / len;
    hp.b = dot(hp.n, c);
    return hp;
  }

  // Restrict an angular set on circle (c, r) to a branch's domain regions.
  AngleSet clipToDomain(const AngleSet& set, const Branch& b, const Vector2& c, double r) const {
    if (b.wholeFace()) return set;
    AngleSet out;
    for (const auto& region : b.domainRegions) {
      AngleSet part = set;
      bool tangency = false;
      for (const Halfplane& hp : region) {
        part = part.clippedByHalfplane(c, r, hp.n, hp.b, tangency);
        if (part.empty()) break;
      }
      out = out.united(part);
    }
    return out;
  }

  void processFace(Face f) {
    const FaceFrame& frame = faceFrames[f];
    std::vector<Branch> branches;

    // In-face representation of one MMP window: a pseudo-source circle whose exact
    // coverage is the region where the ray from the unfolded pseudo-source crosses
    // the window's edge interval before reaching the face point, i.e. inside both
    // endpoint-ray halfplanes and on the triangle side of the edge. A source inside
    // this face additionally contributes an unrestricted circle below.
    for (Halfedge he : f.adjacentHalfedges()) {
      Edge e = he.edge();
      const IntervalList& list = solver.getEdgeIntervals(e);
      for (const_interval_pointer interval = list.m_first; interval != nullptr;
           interval = interval->next()) {
        if (interval->d() >= GEODESIC_INF / 10.0) continue;
        Vector2 c = pseudoSourceInFace(frame, he, interval, interval->pseudo_x(),
                                       interval->pseudo_y());

        Vector2 nOwn, qi, qj;
        double bOwn;
        edgeSide(frame, he, nOwn, bOwn, qi, qj);

        double lo, hi;
        windowRangeInFace(he, interval->start(), interval->stop(), lo, hi);
        Vector2 ex = (qj - qi) / (qj - qi).norm();
        Vector2 pa = qi + ex * lo;
        Vector2 pb = qi + ex * hi;
        Halfplane hp1 = rayHalfplane(c, pa, pb); // cone side toward pb
        Halfplane hp2 = rayHalfplane(c, pb, pa); // cone side toward pa
        std::vector<Halfplane> region{hp1, hp2, Halfplane{nOwn, bOwn}};
        branches.push_back(
            Branch{c, interval->d(), interval->source_index(), {region}});
      }
    }

    // Sources located directly inside this face: full-face circular wavefronts. This
    // is the case marching triangles cannot recover when every corner is farther
    // than the radius.
    SurfacePoint faceDummy(f, Vector3{1.0 / 3.0, 1.0 / 3.0, 1.0 / 3.0});
    SortedSources::const_sorted_iterator_pair local = solver.m_sources.sources(faceDummy);
    for (auto it = local.first; it != local.second; ++it) {
      const SurfacePointWithIndex& source = **it;
      Vector2 c = frame.pointFromBary(source.inFace(f).faceCoords);
      branches.push_back(Branch{c, 0.0, source.index(), {}});
    }

    // A vertex source bordering this face contributes a full circle over the whole
    // face; its py==0 edge windows have zero-width cones and would otherwise add
    // nothing.
    for (Vertex v : f.adjacentVertices()) {
      for (unsigned i = 0; i < solver.m_sources.size(); ++i) {
        const SurfacePointWithIndex& source = solver.m_sources[i];
        if (source.type != SurfacePointType::Vertex || source.vertex != v) continue;
        SurfacePoint inFace = SurfacePoint(v).inFace(f);
        Vector2 c = frame.pointFromBary(inFace.faceCoords);
        branches.push_back(Branch{c, 0.0, source.index(), {}});
      }
    }

    // An edge source lying on one of this face's edges likewise contributes a full
    // circle: a source point has no unfolded pseudo-source and its py==0 window has
    // a degenerate cone, but the straight-line distance to it is exact on the face.
    for (Halfedge he : f.adjacentHalfedges()) {
      Edge e = he.edge();
      for (unsigned i = 0; i < solver.m_sources.size(); ++i) {
        const SurfacePointWithIndex& source = solver.m_sources[i];
        if (source.type != SurfacePointType::Edge || source.edge != e) continue;
        SurfacePoint inFace = source.inFace(f);
        Vector2 c = frame.pointFromBary(inFace.faceCoords);
        branches.push_back(Branch{c, 0.0, source.index(), {}});
      }
    }

    if (branches.empty()) return;

    // Merge equivalent branches (same unfolded center and source distance); their
    // domains are united.
    std::vector<Branch> merged;
    for (const Branch& b : branches) {
      bool found = false;
      for (Branch& m : merged) {
        if ((m.c - b.c).norm() <= pointTolerance && std::abs(m.d - b.d) <= edgeTolerance) {
          if (m.wholeFace() || b.wholeFace()) {
            m.domainRegions.clear();
          } else {
            for (const auto& region : b.domainRegions) m.domainRegions.push_back(region);
          }
          m.sourceIndex = std::min(m.sourceIndex, b.sourceIndex);
          found = true;
          break;
        }
      }
      if (!found) merged.push_back(b);
    }

    // Trim every branch against the competition: on another branch's circle, the
    // victim only loses where the competitor is inside its own domain.
    for (size_t bi = 0; bi < merged.size(); ++bi) {
      const Branch& victim = merged[bi];
      double rv = radius - victim.d;
      if (rv <= 0.0) continue; // this wave has not reached the radius yet

      bool tangency = false;
      AngleSet alive = clipToDomain(triangleDomain(frame, victim.c, rv, tangency), victim,
                                    victim.c, rv);
      if (tangency) throw std::domain_error("wavefront is tangent to an original mesh edge");
      if (alive.empty()) continue;

      for (size_t ai = 0; ai < merged.size(); ++ai) {
        if (ai == bi) continue;
        const Branch& other = merged[ai];
        double ra = radius - other.d;
        if (ra <= 0.0) continue; // competitor wave has not reached the radius

        Vector2 delta = other.c - victim.c;
        double D = delta.norm();
        AngleSet losing;
        if (D <= 1e-15) {
          if (rv < ra) losing = AngleSet::fullCircle(); // concentric, larger d hides victim
        } else if (D + rv <= ra + pointTolerance) {
          // The whole victim circle lies inside the competitor's disk.
          losing = AngleSet::fullCircle();
        } else if (D + ra <= rv - pointTolerance) {
          // The competitor disk is strictly inside the victim circle: no victim
          // point (except an internal tangency of zero measure) is covered by it.
        } else if (D < rv + ra - pointTolerance && D > std::abs(rv - ra) + pointTolerance) {
          double gamma = std::acos(clampUnit((rv * rv + D * D - ra * ra) / (2.0 * rv * D)));
          double phi = std::atan2(delta.y, delta.x);
          // Angles on the victim circle that lie inside the competitor's disk.
          double lo = phi - gamma;
          double hi = phi + gamma;
          double shift = std::floor(lo / TWO_PI) * TWO_PI;
          lo -= shift;
          hi -= shift;
          if (hi <= TWO_PI) {
            losing.pieces.emplace_back(lo, hi);
          } else {
            losing.pieces.emplace_back(lo, TWO_PI);
            losing.pieces.emplace_back(0.0, hi - TWO_PI);
          }
        }
        if (losing.empty()) continue;

        AngleSet allowed = clipToDomain(losing, other, victim.c, rv);
        alive = alive.minus(allowed);
        if (alive.empty()) break;
      }

      emitArcs(frame, victim, rv, alive);
    }
  }

  void emitArcs(const FaceFrame& frame, const Branch& b, double r, const AngleSet& alive) {
    if (alive.empty()) return;

    // A single piece covering the whole circle is a full in-face loop.
    if (alive.pieces.size() == 1 && alive.pieces[0].first <= 1e-12 &&
        TWO_PI - alive.pieces[0].second <= 1e-12) {
      FaceArc arc;
      arc.face = frame.face;
      arc.center = b.c;
      arc.radius = r;
      arc.angleStart = 0.0;
      arc.angleSweep = TWO_PI;
      arc.sourceIndex = b.sourceIndex;
      Vector2 p0 = b.c + r * Vector2{1.0, 0.0};
      SurfacePoint sp(frame.face, frame.baryFromPoint(p0));
      arc.endA = arc.endB = sp;
      arc.nodeA = arc.nodeB = registerFaceNode(frame, sp, p0);
      arcs.push_back(arc);
      return;
    }

    // Pieces touching 0 and 2*pi are one wrapped arc; the rest are ordinary.
    const auto& p = alive.pieces;
    bool wraps = p.size() >= 2 && p.front().first <= 1e-12 && TWO_PI - p.back().second <= 1e-12;

    auto addArc = [&](double start, double sweep) {
      if (sweep < 1e-12) return;
      FaceArc arc;
      arc.face = frame.face;
      arc.center = b.c;
      arc.radius = r;
      arc.angleStart = start;
      arc.angleSweep = sweep;
      arc.sourceIndex = b.sourceIndex;
      Vector2 pa = b.c + r * Vector2{std::cos(start), std::sin(start)};
      Vector2 pb = b.c + r * Vector2{std::cos(start + sweep), std::sin(start + sweep)};
      arc.endA = surfacePointOnBoundary(frame, pa, arc.nodeA);
      arc.endB = surfacePointOnBoundary(frame, pb, arc.nodeB);
      arcs.push_back(arc);
    };

    if (wraps) {
      addArc(p.back().first, (TWO_PI - p.back().first) + p.front().second);
      for (size_t k = 1; k + 1 < p.size(); ++k) addArc(p[k].first, p[k].second - p[k].first);
    } else {
      for (const auto& piece : p) addArc(piece.first, piece.second - piece.first);
    }
  }

  // Classify a frame point as an original-edge point (registered later, once every
  // face has been seen) or a face-interior node.
  SurfacePoint surfacePointOnBoundary(const FaceFrame& frame, const Vector2& p, size_t& nodeId) {
    Vector3 bary = frame.baryFromPoint(p);
    int minIndex = 0;
    for (int i = 1; i < 3; ++i) {
      if (bary[i] < bary[minIndex]) minIndex = i;
    }
    double localEps = 1e-11 * std::max(1.0, frame.scale);
    if (bary[minIndex] > localEps) {
      SurfacePoint sp(frame.face, bary);
      nodeId = registerFaceNode(frame, sp, p);
      return sp;
    }

    // The edge opposite barycentric coordinate minIndex joins the other two
    // vertices: it is the halfedge at index minIndex+1 in the face ordering.
    Halfedge he = frame.face.halfedge();
    for (int step = 0; step < (minIndex + 1) % 3; ++step) he = he.next();
    int i = halfedgeIndexInTriangle(he);
    Vector2 qi = frame.q[i];
    Vector2 qj = frame.q[(i + 1) % 3];
    double t = dot(p - qi, qj - qi) / (qj - qi).norm2();
    t = std::max(0.0, std::min(1.0, t));
    SurfacePoint sp(he, t); // constructor canonicalizes the edge orientation
    edgeCrossings[sp.edge].push_back(EdgeCross{sp.tEdge, std::numeric_limits<size_t>::max()});
    nodeId = std::numeric_limits<size_t>::max();
    return sp;
  }

  size_t registerFaceNode(const FaceFrame& frame, const SurfacePoint& sp, const Vector2& p) {
    for (size_t id : faceNodeLists[frame.face]) {
      if ((nodes[id].framePosition - p).norm() <= pointTolerance) return id;
    }
    Node node;
    node.point = sp;
    node.frameFace = frame.face;
    node.framePosition = p;
    nodes.push_back(node);
    size_t id = nodes.size() - 1;
    faceNodeLists[frame.face].push_back(id);
    return id;
  }

  void buildEdgeNodes() {
    for (Edge e : mesh.edges()) {
      auto& crosses = edgeCrossings[e];
      if (crosses.empty()) continue;
      std::sort(crosses.begin(), crosses.end(),
                [](const EdgeCross& a, const EdgeCross& b) { return a.t < b.t; });
      std::vector<EdgeCross> unique;
      double length = geom.edgeLengths[e];
      for (const EdgeCross& c : crosses) {
        if (!unique.empty() &&
            std::abs(c.t - unique.back().t) <= 1e-11 * std::max(1.0, length)) {
          continue; // the same physical crossing seen from both incident faces
        }
        unique.push_back(c);
      }
      crosses.clear();
      Halfedge he = e.halfedge();
      const FaceFrame& frame = faceFrames[he.face()];
      int idx = halfedgeIndexInTriangle(he);
      Vector2 qi = frame.q[idx];
      Vector2 qj = frame.q[(idx + 1) % 3];
      for (const EdgeCross& c : unique) {
        Node node;
        node.point = SurfacePoint(e, c.t);
        node.onBoundary = e.isBoundary();
        node.frameFace = he.face();
        node.framePosition = qi + c.t * (qj - qi);
        nodes.push_back(node);
        crosses.push_back(EdgeCross{c.t, nodes.size() - 1});
      }
    }
  }

  size_t findEdgeNode(const SurfacePoint& sp) const {
    const auto& crosses = edgeCrossings[sp.edge];
    size_t best = std::numeric_limits<size_t>::max();
    double bestDiff = std::numeric_limits<double>::infinity();
    for (const EdgeCross& c : crosses) {
      double diff = std::abs(c.t - sp.tEdge);
      if (diff < bestDiff) {
        bestDiff = diff;
        best = c.nodeId;
      }
    }
    if (best == std::numeric_limits<size_t>::max()) {
      throw std::domain_error("internal error: edge contour node missing");
    }
    return best;
  }

  void resolveArcEndpoints() {
    for (FaceArc& arc : arcs) {
      if (arc.nodeA == std::numeric_limits<size_t>::max()) arc.nodeA = findEdgeNode(arc.endA);
      if (arc.nodeB == std::numeric_limits<size_t>::max()) arc.nodeB = findEdgeNode(arc.endB);
    }
  }

  void buildIncidence() {
    incidence.assign(nodes.size(), {});
    for (size_t ai = 0; ai < arcs.size(); ++ai) {
      const FaceArc& arc = arcs[ai];
      incidence[arc.nodeA].push_back(Incidence{ai, +1});
      incidence[arc.nodeB].push_back(Incidence{ai, -1});
    }
    for (size_t ni = 0; ni < nodes.size(); ++ni) {
      size_t deg = incidence[ni].size();
      // A boundary node either ends an open chain (degree one) or passes the
      // contour across two arcs (degree two); everything else, on boundary or
      // interior, is an excluded saddle/merge/triple-branch event.
      if (deg != 1 && deg != 2) {
        throw std::domain_error("critical contour junction on the surface");
      }
      if (deg == 1 && !nodes[ni].onBoundary) {
        throw std::domain_error("critical contour junction in the face interior");
      }
    }
  }

  struct WalkedComponent {
    std::vector<size_t> nodeOrder;
    std::vector<size_t> arcOrder;
    bool closed = false;
  };

  std::vector<WalkedComponent> walkComponents() {
    // Continuation table at every node with two incident arcs. A boundary node can
    // have degree one (a genuine open-chain endpoint) or degree two (the contour
    // runs along the mesh through it); only degree one ends a walk.
    std::map<std::pair<size_t, size_t>, size_t> nextArc;
    std::map<std::pair<size_t, size_t>, int> nextDirection;
    for (size_t ni = 0; ni < nodes.size(); ++ni) {
      const auto& inc = incidence[ni];
      if (inc.size() != 2) continue;
      nextArc[{ni, inc[0].arc}] = inc[1].arc;
      nextDirection[{ni, inc[0].arc}] = inc[1].direction;
      nextArc[{ni, inc[1].arc}] = inc[0].arc;
      nextDirection[{ni, inc[1].arc}] = inc[0].direction;
    }

    std::vector<bool> arcVisited(arcs.size(), false);
    std::vector<WalkedComponent> components;

    auto walkFrom = [&](size_t startArc, size_t startNode, int travelDirection) {
      WalkedComponent comp;
      comp.nodeOrder.push_back(startNode);
      size_t currentArc = startArc;
      int dir = travelDirection;
      while (true) {
        arcVisited[currentArc] = true;
        comp.arcOrder.push_back(currentArc);
        size_t nextNode = (dir > 0) ? arcs[currentArc].nodeB : arcs[currentArc].nodeA;
        comp.nodeOrder.push_back(nextNode);

        // A degree-one boundary node is the actual end of an open chain.
        if (incidence[nextNode].size() == 1) break;

        auto key = std::make_pair(nextNode, currentArc);
        auto it = nextArc.find(key);
        if (it == nextArc.end()) throw std::domain_error("dangling contour fragment");
        currentArc = it->second;
        dir = nextDirection[key];
        if (arcVisited[currentArc]) {
          comp.closed = true;
          break;
        }
      }
      return comp;
    };

    // Open chains first: every degree-one boundary node seeds one component.
    for (size_t ni = 0; ni < nodes.size(); ++ni) {
      if (incidence[ni].size() != 1) continue;
      size_t startArc = incidence[ni][0].arc;
      if (arcVisited[startArc]) continue;
      int dir = (arcs[startArc].nodeA == ni) ? +1 : -1;
      components.push_back(walkFrom(startArc, ni, dir));
    }

    // Everything left is a closed loop (a full in-face circle or an edge-stitched
    // loop).
    for (size_t startArc = 0; startArc < arcs.size(); ++startArc) {
      if (arcVisited[startArc]) continue;
      if (arcs[startArc].nodeA == arcs[startArc].nodeB &&
          arcs[startArc].angleSweep >= TWO_PI - 1e-11) {
        arcVisited[startArc] = true;
        WalkedComponent comp;
        comp.closed = true;
        comp.nodeOrder.push_back(arcs[startArc].nodeA);
        comp.arcOrder.push_back(startArc);
        components.push_back(comp);
      } else {
        components.push_back(walkFrom(startArc, arcs[startArc].nodeA, +1));
      }
    }
    return components;
  }

  long arcSubdivisions(double sweep, double r) const {
    double h = std::min(chordError, r);
    if (!(h > 0.0)) h = 1e-10;
    // sag = r (1 - cos(theta/2))  =>  theta = 2 acos(1 - h/r)
    double theta = 2.0 * std::acos(clampUnit(1.0 - h / r));
    long n = (long)std::ceil(sweep / std::max(theta, 1e-30));
    return std::max(1L, std::min(n, 1000000L));
  }

  void discretize(std::vector<WalkedComponent>& components) {
    for (WalkedComponent& comp : components) {
      GeodesicContour contour;

      if (comp.closed && comp.arcOrder.size() == 1 &&
          arcs[comp.arcOrder[0]].angleSweep >= TWO_PI - 1e-11) {
        discretizeFullLoop(arcs[comp.arcOrder[0]], contour);
        outputComponents.push_back(std::move(contour));
        continue;
      }

      std::vector<long> subdivs;
      subdivs.reserve(comp.arcOrder.size());
      for (size_t arcId : comp.arcOrder) {
        const FaceArc& arc = arcs[arcId];
        subdivs.push_back(arcSubdivisions(arc.angleSweep, arc.radius));
      }
      // A closed loop needs at least three distinct samples.
      if (comp.closed) {
        size_t guard = 0;
        while (std::accumulate(subdivs.begin(), subdivs.end(), 0L) < 3 && guard++ < 16) {
          for (long& n : subdivs) {
            ++n;
            if (std::accumulate(subdivs.begin(), subdivs.end(), 0L) >= 3) break;
          }
        }
      }

      contour.points.push_back(nodes[comp.nodeOrder[0]].point);
      for (size_t k = 0; k < comp.arcOrder.size(); ++k) {
        const FaceArc& arc = arcs[comp.arcOrder[k]];
        const FaceFrame& frame = faceFrames[arc.face];
        bool forward = (arc.nodeA == comp.nodeOrder[k]);
        long n = subdivs[k];
        for (long s = 1; s <= n; ++s) {
          double frac = (double)s / (double)n;
          double angle = forward ? arc.angleStart + frac * arc.angleSweep
                                 : arc.angleStart + (1.0 - frac) * arc.angleSweep;
          Vector2 p = arc.center + arc.radius * Vector2{std::cos(angle), std::sin(angle)};
          if (s == n) {
            contour.points.push_back(nodes[forward ? arc.nodeB : arc.nodeA].point);
          } else {
            contour.points.push_back(SurfacePoint(arc.face, frame.baryFromPoint(p)));
          }
          contour.segmentFaces.push_back(arc.face);
        }
      }

      if (comp.closed && contour.points.back() != contour.points.front()) {
        contour.points.push_back(contour.points.front());
      }
      if (!comp.closed) {
        if (!nodes[comp.nodeOrder.front()].onBoundary ||
            !nodes[comp.nodeOrder.back()].onBoundary) {
          throw std::domain_error("open contour chain does not end on the surface boundary");
        }
      }
      removeCoincidentPoints(contour, comp.closed);
      outputComponents.push_back(std::move(contour));
    }
  }

  void discretizeFullLoop(const FaceArc& arc, GeodesicContour& contour) {
    const FaceFrame& frame = faceFrames[arc.face];
    long n = std::max(3L, arcSubdivisions(arc.angleSweep, arc.radius));
    Vector2 p0 = arc.center + arc.radius * Vector2{1.0, 0.0};
    SurfacePoint first(frame.face, frame.baryFromPoint(p0));
    contour.points.push_back(first);
    for (long s = 1; s <= n; ++s) {
      double angle = TWO_PI * (double)s / (double)n;
      Vector2 p = arc.center + arc.radius * Vector2{std::cos(angle), std::sin(angle)};
      if (s == n) {
        contour.points.push_back(first); // closed loop repeats the first sample
      } else {
        contour.points.push_back(SurfacePoint(arc.face, frame.baryFromPoint(p)));
      }
      contour.segmentFaces.push_back(arc.face);
    }
  }

  // Drop zero-length steps while keeping every surviving chord's face aligned and
  // preserving the closed-loop repeat.
  static void removeCoincidentPoints(GeodesicContour& contour, bool closed) {
    std::vector<SurfacePoint> pts;
    std::vector<Face> faces;
    pts.push_back(contour.points.front());
    for (size_t i = 1; i < contour.points.size(); ++i) {
      if (contour.points[i] == pts.back()) continue;
      pts.push_back(contour.points[i]);
      faces.push_back(contour.segmentFaces[i - 1]);
    }
    if (closed && pts.back() != pts.front()) {
      pts.push_back(pts.front());
      faces.push_back(contour.segmentFaces.back());
    }
    contour.points = std::move(pts);
    contour.segmentFaces = std::move(faces);
  }
};

// =====================================================================================
// Public entry point
// =====================================================================================
std::vector<GeodesicContour>
GeodesicAlgorithmExact::traceDistanceContours(double radius, double maxChordError) const {
  if (!std::isfinite(radius) || radius <= 0.0) {
    throw std::invalid_argument("traceDistanceContours: radius must be finite and positive");
  }
  if (!std::isfinite(maxChordError) || maxChordError <= 0.0) {
    throw std::invalid_argument(
        "traceDistanceContours: maxChordError must be finite and positive");
  }
  if (!m_contours_valid) {
    throw std::logic_error(
        "traceDistanceContours: requires a complete propagation (GEODESIC_INF distance limit "
        "and no stop points) since the solver was constructed");
  }

  GeodesicContourExtractor extractor(*this, radius, maxChordError);
  return extractor.run();
}

} // namespace surface
} // namespace geometrycentral

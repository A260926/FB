/*************************************************************************/
/* Centerline (exact medial axis / inscribed-circle spine) for simple     */
/* counter-clockwise polygons.                                          */
/*                                                                       */
/* The centerline is defined purely by the Euclidean distance to the     */
/* ORIGINAL polygon boundary (edge interiors + the vertices themselves).  */
/* No triangulation or any other internal edge is ever used as a site.   */
/*                                                                       */
/* Every returned arc is an analytic quadratic curve (a straight line or */
/* a true vertex-to-edge parabola); it is never a sampled polyline.      */
/*************************************************************************/

#ifndef CL_CENTERLINE_H
#define CL_CENTERLINE_H

#include <cmath>
#include <string>
#include <vector>

namespace cl {

// 2D double precision vector.
struct Vec2 {
  double x = 0.0;
  double y = 0.0;

  Vec2() = default;
  Vec2(double x_, double y_) : x(x_), y(y_) {}

  Vec2 operator+(const Vec2& o) const { return Vec2(x + o.x, y + o.y); }
  Vec2 operator-(const Vec2& o) const { return Vec2(x - o.x, y - o.y); }
  Vec2 operator*(double s) const { return Vec2(x * s, y * s); }
  Vec2& operator+=(const Vec2& o) {
    x += o.x;
    y += o.y;
    return *this;
  }
  Vec2& operator-=(const Vec2& o) {
    x -= o.x;
    y -= o.y;
    return *this;
  }

  double dot(const Vec2& o) const { return x * o.x + y * o.y; }
  // Signed cross product (positive for a left turn).
  double cross(const Vec2& o) const { return x * o.y - y * o.x; }
  double norm2() const { return x * x + y * y; }
  double norm() const { return std::sqrt(norm2()); }
};

inline Vec2 operator*(double s, const Vec2& v) { return v * s; }

// A boundary feature that an arc is equidistant to.
//
// EdgeInterior i denotes the OPEN interior of original edge
// V_i -> V_(i+1 mod n). Its distance is the perpendicular distance to the
// supporting line while the orthogonal projection lies strictly inside the
// edge; at an endpoint the closest feature is the corresponding Vertex.
//
// Vertex i denotes the original input vertex V_i as a point site. The same
// polygon vertex is one feature even when two adjacent edges end there.
enum class FeatureKind : int {
  EdgeInterior = 0,
  Vertex = 1,
};

struct FeatureRef {
  FeatureKind kind = FeatureKind::Vertex;
  int index = -1;  // edge index or vertex index into the input array

  FeatureRef() = default;
  FeatureRef(FeatureKind kind_, int index_) : kind(kind_), index(index_) {}

  bool operator==(const FeatureRef& o) const {
    return kind == o.kind && index == o.index;
  }
  bool operator!=(const FeatureRef& o) const { return !(*this == o); }
};

enum class CurveKind : int {
  Line = 0,     // q(t) is affine in t (straight segment)
  Parabola = 1  // q(t) is quadratic in t (true equidistant parabola)
};

enum class Status : int {
  Ok = 0,
  InvalidArgument = 1,  // epsilon not finite/positive, vertex count out of range,
                        // non-finite coordinates
  InvalidPolygon = 2,   // zero-length edge, adjacent collinear edges, not CCW,
                        // self-intersecting, non-positive bounding diagonal
  NumericalFailure = 3, // events too close to resolve reliably in double, or
                        // inconsistent event/cluster geometry
  InternalError = 4,
};

const char* statusName(Status s);

// A shared graph node: a triple-or-more tie junction, or a radius-zero leaf
// at a convex input corner. The same geometric junction has exactly one id.
struct Node {
  int id = -1;
  Vec2 position;
  // Inscribed-circle radius at this node (0 for a convex-corner leaf).
  double radius = 0.0;
  // True when this node is the radius-zero end of the skeleton at an input
  // convex vertex.
  bool isBoundaryCorner = false;
  int cornerVertex = -1;  // input vertex index when isBoundaryCorner
  // Ids of arcs incident to this node (filled by compute).
  std::vector<int> arcs;
};

// One analytic centerline arc.
//
// Native parameter t is a spatial coordinate (arc length for Line curves,
// and the projection coordinate along the referenced edge for Parabola
// curves). The curve is stored as
//
//     center(t) = q0 + q1*t + q2*t^2
//
// (q2 == 0 for lines). The radius is the nearest-boundary distance:
//
//   radiusMode == AbsPoly:    r(t) = |rc0 + rc1*t + rc2*t^2|
//   radiusMode == SqrtPoly:   r(t) = sqrt(rc0 + rc1*t + rc2*t^2)
//
// The valid parameter interval is [tMin, tMax] with tMin < tMax; increasing
// t runs from startNode (at tMin) to endNode (at tMax), i.e. the stored
// direction is start -> end. `pointAt(u)` / `radiusAt(u)` accept a normalized
// u in [0,1] with t = tMin + u*(tMax-tMin).
struct Arc {
  int id = -1;
  CurveKind kind = CurveKind::Line;
  FeatureRef featureA;  // first nearest original feature
  FeatureRef featureB;  // second nearest original feature

  int startNode = -1;  // node id at tMin
  int endNode = -1;    // node id at tMax

  double tMin = 0.0;
  double tMax = 1.0;

  Vec2 q0;
  Vec2 q1;
  Vec2 q2;

  enum class RadiusMode : int { AbsPoly = 0, SqrtPoly = 1 };
  RadiusMode radiusMode = RadiusMode::AbsPoly;
  double rc[3] = {0.0, 0.0, 0.0};

  Vec2 pointAtT(double t) const { return q0 + q1 * t + q2 * (t * t); }

  double radiusAtT(double t) const {
    double v = rc[0] + rc[1] * t + rc[2] * t * t;
    if (radiusMode == RadiusMode::SqrtPoly) {
      return std::sqrt(v > 0.0 ? v : 0.0);
    }
    return std::fabs(v);
  }

  // Normalized parameter u in [0,1].
  Vec2 pointAt(double u) const {
    double t = tMin + u * (tMax - tMin);
    return pointAtT(t);
  }
  double radiusAt(double u) const {
    double t = tMin + u * (tMax - tMin);
    return radiusAtT(t);
  }

  double parameterSpan() const { return tMax - tMin; }

  const FeatureRef& feature(int i) const { return i == 0 ? featureA : featureB; }
};

struct CenterlineResult {
  Status status = Status::InternalError;
  std::string message;

  // Tolerance actually used (always finite and positive on success).
  double epsilon = 0.0;
  // Bounding-box diagonal of the input polygon (positive on success).
  double bboxDiagonal = 0.0;

  // Copy of the input vertices (kept so results are self-contained).
  std::vector<Vec2> polygon;

  std::vector<Node> nodes;
  std::vector<Arc> arcs;

  bool ok() const { return status == Status::Ok; }

  const Arc* findArc(int id) const;
  const Node* findNode(int id) const;

  // Query the center and inscribed-circle radius at normalized parameter u
  // (u clamped to [0,1]). Returns false if arcId is unknown.
  bool queryArc(int arcId, double u, Vec2& center, double& radius) const;

  // Total number of graph nodes / arcs.
  int nodeCount() const { return static_cast<int>(nodes.size()); }
  int arcCount() const { return static_cast<int>(arcs.size()); }
};

// Default spatial tolerance: 1e-8 times the bounding-box diagonal.
// Returns 0 (and sets ok=false semantics for the caller) when the diagonal
// is not finite or not positive.
double defaultEpsilon(const std::vector<Vec2>& polygon);

// Build the true centerline with an explicit tolerance. The returned result
// carries Status (no exceptions); an invalid epsilon/polygon yields a failed
// result rather than throwing.
CenterlineResult computeCenterline(const std::vector<Vec2>& polygon,
                                  double epsilon);

// Convenience overload using defaultEpsilon(polygon). The returned result
// carries its status; no exceptions are thrown for invalid input.
CenterlineResult computeCenterline(const std::vector<Vec2>& polygon);

// Transactional update: on success `out` is replaced by the result and true is
// returned; on ANY failure `out` is left untouched so a caller's previous
// result is preserved (inspect the value-returning overload or
// CenterlineSolver::lastError() for the reason).
bool computeCenterline(const std::vector<Vec2>& polygon, double epsilon,
                       CenterlineResult& out);

// Stateful solver: keeps the last successful result. A failed build leaves
// lastResult()/hasResult() exactly as before and records lastError().
class CenterlineSolver {
 public:
  CenterlineSolver() = default;

  bool build(const std::vector<Vec2>& polygon);  // default epsilon
  bool build(const std::vector<Vec2>& polygon, double epsilon);

  bool hasResult() const { return hasResult_; }
  const CenterlineResult& lastResult() const { return last_; }
  const std::string& lastError() const { return error_; }

 private:
  CenterlineResult last_;
  bool hasResult_ = false;
  std::string error_;
};

// ---------------------------------------------------------------------------
// Geometry helpers (also useful for independent verification of a result).
// ---------------------------------------------------------------------------

// Euclidean distance from p to the closed segment a-b.
double segmentDistance(const Vec2& p, const Vec2& a, const Vec2& b);

// Distance from p to the whole original polygon boundary, i.e. the minimum
// segmentDistance over every original edge. This is the radius definition
// used by the centerline.
double polygonBoundaryDistance(const Vec2& p, const std::vector<Vec2>& polygon);

// Distance to one named original feature.
// For EdgeInterior: d is the perpendicular distance to the edge supporting
// line when the orthogonal projection lies in the open edge; active is set
// accordingly (when inactive, the closest boundary point is the edge's end
// Vertex feature). For Vertex: always active and d = |p - V_index|.
bool distanceToFeature(const FeatureRef& feature, const Vec2& p,
                       const std::vector<Vec2>& polygon, double& distance,
                       bool& active);

// Ray-casting point-in-polygon test against the ORIGINAL edges only.
// Returns true for points inside or on the boundary.
bool pointInPolygon(const Vec2& p, const std::vector<Vec2>& polygon);

}  // namespace cl

#endif  // CL_CENTERLINE_H

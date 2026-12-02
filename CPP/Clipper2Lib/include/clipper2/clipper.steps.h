/*******************************************************************************
* Purpose  : Exact integer planar arrangement + stepped solid mesh builder.
*
*            Given an ordered sequence of contour groups ("stamps") and
*            non-negative heights, construct the boundary mesh of the stepped
*            solid
*
*                S = { (x,y,z) : 0 <= z <= h(x,y) }
*
*            where h(x,y) is the height of the LAST group whose NonZero fill
*            contains (x,y); a group with height 0 clears its fill back to
*            z = 0.  The bottom of the solid is always at z = 0.
*
*            Geometry stays in the integer convention of Clipper2's Path64:
*            every XY coordinate used for merging is int64.  Intersection
*            points of original edges are evaluated with __int128 rational
*            arithmetic and are required to lie on the integer lattice; a
*            non-integer intersection is a hard error (the point is never
*            rounded).  All faces (top caps, step walls, bottom cap) are
*            generated from one unified planar arrangement, so boundary
*            subdivision is shared at every junction and the indexed mesh
*            has no T-junctions.  The finished triangle soup is audited for
*            a closed, consistently oriented 2-manifold; point/edge-only
*            contacts that would make the solid non-manifold are reported
*            as errors and no mesh is returned.
*
*            Clipper2's original Boolean and Triangulate call styles are
*            untouched; cap triangulation goes through Clipper2Lib::Triangulate
*            on the exact integer boundary loops produced here.
*
* License  : Boost Software License 1.0 (same as Clipper2)
*******************************************************************************/

#ifndef CLIPPER_STEPS_H
#define CLIPPER_STEPS_H

#include "clipper2/clipper.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <exception>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace Clipper2Lib {

  // First-version contract: every input XY coordinate has absolute value
  // at most this many grid units.
  constexpr int64_t STEP_MESH_MAX_COORD_ABS = 100000000LL;

  enum class StepMeshStatus {
    ok,
    empty_input,              // no layers / no geometry to build
    invalid_argument,          // bad coordinate, height or contour
    non_integer_intersection,  // an original-edge crossing is off the lattice
    non_manifold,              // point/edge contact or audit failure
    triangulation_failed,      // Clipper Triangulate rejected a boundary loop
    internal_error             // should never happen
  };

  inline const char* StepMeshStatusName(StepMeshStatus s)
  {
    switch (s)
    {
    case StepMeshStatus::ok:                     return "ok";
    case StepMeshStatus::empty_input:            return "empty_input";
    case StepMeshStatus::invalid_argument:       return "invalid_argument";
    case StepMeshStatus::non_integer_intersection:
                                                 return "non_integer_intersection";
    case StepMeshStatus::non_manifold:           return "non_manifold";
    case StepMeshStatus::triangulation_failed:   return "triangulation_failed";
    case StepMeshStatus::internal_error:          return "internal_error";
    }
    return "unknown";
  }

  // One ordered stamp group.  `paths` are closed integer contours interpreted
  // with FillRule::NonZero: outer rings wind counter-clockwise (positive
  // area) and holes clockwise (negative area); overlapping contours accumulate
  // winding exactly as Clipper's NonZero rule.  `height` is used verbatim as
  // the Z level of this group's final coverage; it must be finite and >= 0,
  // and 0 means "clear this region down to the common z=0 bottom".
  struct StepLayer {
    Paths64 paths;
    double  height = 0.0;

    StepLayer() = default;
    StepLayer(Paths64 paths_, double height_)
      : paths(std::move(paths_)), height(height_) {}
  };

  // Integer-height convenience input.
  struct StepGroup64 {
    Paths64  paths;
    int64_t  height = 0;
  };

  struct StepVertex {
    int64_t x = 0;   // integer grid XY (never float-rounded)
    int64_t y = 0;
    double  z = 0.0; // original layer height (0 on the bottom)
  };

  struct StepMeshTriangle {
    size_t a = 0; // index into StepMesh::vertices, outward winding
    size_t b = 0;
    size_t c = 0;
  };

  struct StepMeshStats {
    size_t   vertex_count = 0;
    size_t   triangle_count = 0;
    size_t   cap_triangle_count = 0;    // triangles with all three Z equal
    size_t   wall_triangle_count = 0;   // triangles spanning two Z levels
    size_t   wall_strip_count = 0;      // atomic planar edges with dH != 0
    size_t   merged_edge_count = 0;     // atomic edges with equal side heights
    size_t   boundary_loop_count = 0;   // level-set loops fed to triangulation
    size_t   undirected_edge_count = 0;
    long long euler_characteristic = 0; // V - E + F of the indexed surface
    long double signed_volume = 0.0L;   // outward-wound directed volume / 6 sum
  };

  struct StepMesh {
    std::vector<StepVertex>   vertices;
    std::vector<StepMeshTriangle> triangles;
    std::vector<double>           levels; // distinct Z values actually used
    StepMeshStats                 stats;
  };

  struct StepMeshResult {
    bool            ok = false;
    StepMesh        mesh;
    StepMeshStatus  status = StepMeshStatus::internal_error;
    std::string     message;

    explicit operator bool() const noexcept { return ok; }
  };

  class StepMeshException : public std::runtime_error {
  public:
    StepMeshException(StepMeshStatus status, const std::string& message)
      : std::runtime_error(message), status_(status) {}
    StepMeshStatus status() const noexcept { return status_; }
  private:
    StepMeshStatus status_;
  };

  // Audit an indexed mesh: index range, non-degenerate triangles, and the
  // closed-manifold edge condition (every undirected edge used by exactly two
  // triangles with opposite traversal).  Also reports Euler characteristic
  // and the directed volume.
  struct StepMeshValidation {
    bool        ok = false;
    std::string error;
    size_t      undirected_edges = 0;
    long long   euler = 0;
    long double signed_volume = 0.0L;
  };

  StepMeshValidation ValidateStepMesh(const StepMesh& mesh);

  namespace stepmesh_detail {

    using i128 = __int128_t;

    inline int Sign128(i128 v) { return (v > 0) - (v < 0); }

    inline i128 Cross128(int64_t ax, int64_t ay, int64_t bx, int64_t by)
    {
      return static_cast<i128>(ax) * by - static_cast<i128>(ay) * bx;
    }

    // A rational point (x/q, y/q) with q > 0, all components integer.
    struct RationalPoint {
      i128 x, y, q;
    };

    // Sign of cross(B - A, P - A) multiplied by q for rational P.
    inline int OrientRatPoint(const RationalPoint& p,
      const Point64& a, const Point64& b)
    {
      const i128 c =
        static_cast<i128>(b.x - a.x) * (p.y - static_cast<i128>(a.y) * p.q) -
        static_cast<i128>(b.y - a.y) * (p.x - static_cast<i128>(a.x) * p.q);
      return Sign128(c);
    }

    // NonZero winding number of a rational point over a Paths64 group.
    // The probe is always kept strictly off every contour edge by the
    // caller's adaptive sampling, so boundary conventions do not arise.
    inline int NonZeroWindingRat(const Paths64& paths, const RationalPoint& p)
    {
      int wn = 0;
      for (const Path64& path : paths)
      {
        const size_t n = path.size();
        for (size_t i = 0; i < n; ++i)
        {
          const Point64& a = path[i];
          const Point64& b = path[(i + 1) % n];
          const i128 ay = static_cast<i128>(a.y) * p.q - p.y;
          const i128 by = static_cast<i128>(b.y) * p.q - p.y;
          if (ay <= 0 && by > 0)
          {
            if (OrientRatPoint(p, a, b) > 0) ++wn; // upward crossing, P on left
          }
          else if (by <= 0 && ay > 0)
          {
            if (OrientRatPoint(p, a, b) < 0) --wn; // downward crossing, P on right
          }
        }
      }
      return wn;
    }

    struct RawEdge {
      Point64 a, b;
      int     layer;
      int     contour;
      int     edge;
    };

    struct AtomicEdge {
      int u, v; // node ids
    };

    struct Dart {
      int from, to;
      int edge; // atomic edge id; dart 2*e and 2*e+1 are twins
    };

    inline bool PointOnSegment(const Point64& p, const Point64& a, const Point64& b)
    {
      if (Cross128(b.x - a.x, b.y - a.y, p.x - a.x, p.y - a.y) != 0)
        return false;
      const i128 dot =
        static_cast<i128>(p.x - a.x) * (p.x - b.x) +
        static_cast<i128>(p.y - a.y) * (p.y - b.y);
      return dot <= 0;
    }

    // Build the left-side local probe of dart A->B:
    //   P = mid(A,B) + (1/K) * leftNormal(B-A),  leftNormal = (-dy, dx)
    // represented with the common denominator q = 2K.
    inline void MakeProbe(const Point64& a, const Point64& b, int64_t k,
      RationalPoint& mid, RationalPoint& probe)
    {
      const i128 q = static_cast<i128>(2) * k;
      const i128 mx = (static_cast<i128>(a.x) + b.x) * k;
      const i128 my = (static_cast<i128>(a.y) + b.y) * k;
      const i128 dx = static_cast<i128>(b.x) - a.x;
      const i128 dy = static_cast<i128>(b.y) - a.y;
      mid = { mx, my, q };
      probe = { mx - 2 * dy, my + 2 * dx, q };
    }

    // Sign of cross(P-M, C-M) * q^2 where M,P share denominator q and C is
    // an integer point.  Stays within __int128 for the contracted bounds.
    inline int OrientRatSegmentVsInt(const RationalPoint& m,
      const RationalPoint& p, const Point64& c)
    {
      const i128 dxm = p.x - m.x;
      const i128 dym = p.y - m.y;
      const i128 cyq = static_cast<i128>(c.y) * m.q - m.y;
      const i128 cxq = static_cast<i128>(c.x) * m.q - m.x;
      const i128 v = dxm * cyq - dym * cxq;
      return Sign128(v);
    }

    // Is rational point P=(p.x/p.q,p.y/p.q) on the integer segment A-B
    // (collinear AND inside its bounding box)?
    inline bool RatPointOnIntSegment(const RationalPoint& p,
      const Point64& a, const Point64& b)
    {
      if (OrientRatPoint(p, a, b) != 0) return false;
      const i128 q = p.q;
      const i128 ax = static_cast<i128>(a.x) * q, bx = static_cast<i128>(b.x) * q;
      const i128 ay = static_cast<i128>(a.y) * q, by = static_cast<i128>(b.y) * q;
      return p.x >= (ax < bx ? ax : bx) && p.x <= (ax > bx ? ax : bx) &&
             p.y >= (ay < by ? ay : by) && p.y <= (ay > by ? ay : by);
    }

    // Is integer point C on the rational segment M-P (shared denominator q)?
    inline bool IntPointOnRatSegment(const Point64& c,
      const RationalPoint& m, const RationalPoint& p)
    {
      if (OrientRatSegmentVsInt(m, p, c) != 0) return false;
      const i128 cx = static_cast<i128>(c.x) * m.q;
      const i128 cy = static_cast<i128>(c.y) * m.q;
      return cx >= (m.x < p.x ? m.x : p.x) && cx <= (m.x > p.x ? m.x : p.x) &&
             cy >= (m.y < p.y ? m.y : p.y) && cy <= (m.y > p.y ? m.y : p.y);
    }

    // Exact inclusive segment intersection between rational segment M-P
    // (shared denominator) and integer segment C-D.
    inline bool RatSegmentHitsIntSegment(const RationalPoint& m,
      const RationalPoint& p, const Point64& c, const Point64& d)
    {
      const int o1 = OrientRatPoint(m, c, d);
      const int o2 = OrientRatPoint(p, c, d);
      const int o3 = OrientRatSegmentVsInt(m, p, c);
      const int o4 = OrientRatSegmentVsInt(m, p, d);
      if (o1 == 0 && o2 == 0 && o3 == 0 && o4 == 0)
      {
        // Collinear supporting lines: only a real overlap counts.
        return RatPointOnIntSegment(m, c, d) || RatPointOnIntSegment(p, c, d) ||
               IntPointOnRatSegment(c, m, p) || IntPointOnRatSegment(d, m, p);
      }
      return (o1 == 0 || o2 == 0 || o1 != o2) &&
             (o3 == 0 || o4 == 0 || o3 != o4);
    }

    // The builder itself.
    class StepMeshBuilder {
    public:
      explicit StepMeshBuilder(std::vector<StepLayer> layers)
        : layers_(std::move(layers)) {}

      StepMeshResult Run()
      {
        StepMeshResult result;
        result.status = StepMeshStatus::internal_error;

        if (layers_.empty())
          return Fail(StepMeshStatus::empty_input, "no step groups were supplied");

        if (!ValidateInputs(result))
          return result;

        if (!BuildArrangement(result))
          return result;

        if (!LabelDartSides(result))
          return result;

        if (!BuildMesh(result))
          return result;

        StepMeshValidation v = ValidateStepMesh(mesh_);
        if (!v.ok)
          return Fail(StepMeshStatus::non_manifold, v.error);

        mesh_.stats.vertex_count = mesh_.vertices.size();
        mesh_.stats.triangle_count = mesh_.triangles.size();
        mesh_.stats.undirected_edge_count = v.undirected_edges;
        mesh_.stats.euler_characteristic = v.euler;
        mesh_.stats.signed_volume = v.signed_volume;
        mesh_.stats.boundary_loop_count = loop_count_;
        mesh_.levels.clear();
        for (const StepVertex& vx : mesh_.vertices)
          mesh_.levels.push_back(vx.z);
        std::sort(mesh_.levels.begin(), mesh_.levels.end());
        mesh_.levels.erase(std::unique(mesh_.levels.begin(), mesh_.levels.end(),
          [](double a, double b) { return a == b; }), mesh_.levels.end());

        result.ok = true;
        result.status = StepMeshStatus::ok;
        result.message.clear();
        result.mesh = std::move(mesh_);
        return result;
      }

    private:
      std::vector<StepLayer> layers_;

      // arrangement
      std::vector<RawEdge> raw_edges_;
      std::vector<Point64> nodes_;
      std::map<std::pair<int64_t, int64_t>, int> node_index_;
      std::vector<AtomicEdge> atomics_;
      std::vector<Dart> darts_;
      std::vector<std::vector<int>> outgoing_;
      std::vector<int> pos_in_out_;
      std::vector<int> next_dart_;

      // labels
      std::vector<double> left_height_; // per dart

      // mesh construction
      StepMesh mesh_;
      std::map<std::tuple<int64_t, int64_t, double>, size_t> vertex_map_;
      size_t cap_triangles_ = 0;
      size_t wall_triangles_ = 0;
      size_t wall_strips_ = 0;
      size_t merged_edges_ = 0;
      size_t loop_count_ = 0;

      StepMeshResult Fail(StepMeshStatus st, const std::string& msg)
      {
        StepMeshResult r;
        r.ok = false;
        r.status = st;
        r.message = msg;
        return r;
      }

      int GetNodeId(const Point64& p)
      {
        const std::pair<int64_t, int64_t> key = { p.x, p.y };
        auto it = node_index_.find(key);
        if (it != node_index_.end()) return it->second;
        const int id = static_cast<int>(nodes_.size());
        node_index_.emplace(key, id);
        nodes_.push_back(p);
        return id;
      }

      bool ValidateInputs(StepMeshResult& result)
      {
        for (int li = 0; li < static_cast<int>(layers_.size()); ++li)
        {
          StepLayer& layer = layers_[li];
          if (!std::isfinite(layer.height) || layer.height < 0.0)
          {
            result = Fail(StepMeshStatus::invalid_argument,
              "group " + std::to_string(li) +
              ": height must be finite and non-negative (got " +
              std::to_string(layer.height) + ")");
            return false;
          }
          if (layer.height == 0.0) layer.height = 0.0; // normalize -0.0
          if (layer.paths.empty())
          {
            result = Fail(StepMeshStatus::invalid_argument,
              "group " + std::to_string(li) + ": contour list is empty");
            return false;
          }
          for (int ci = 0; ci < static_cast<int>(layer.paths.size()); ++ci)
          {
            const Path64& path = layer.paths[ci];
            if (path.size() < 3)
            {
              result = Fail(StepMeshStatus::invalid_argument,
                "group " + std::to_string(li) + " contour " + std::to_string(ci) +
                ": a closed contour needs at least 3 points");
              return false;
            }
            for (size_t i = 0; i < path.size(); ++i)
            {
              const Point64& p = path[i];
              if (p.x < -STEP_MESH_MAX_COORD_ABS || p.x > STEP_MESH_MAX_COORD_ABS ||
                  p.y < -STEP_MESH_MAX_COORD_ABS || p.y > STEP_MESH_MAX_COORD_ABS)
              {
                result = Fail(StepMeshStatus::invalid_argument,
                  "group " + std::to_string(li) + " contour " + std::to_string(ci) +
                  ": coordinate (" + std::to_string(p.x) + "," + std::to_string(p.y) +
                  ") exceeds +/-1e8");
                return false;
              }
              const Point64& q = path[(i + 1) % path.size()];
              if (p == q)
              {
                result = Fail(StepMeshStatus::invalid_argument,
                  "group " + std::to_string(li) + " contour " + std::to_string(ci) +
                  ": zero-length edge at (" + std::to_string(p.x) + "," +
                  std::to_string(p.y) + ")");
                return false;
              }
            }
            // NB: self-intersecting contours (whose signed shoelace area may
            // cancel to zero, e.g. bow-ties) are intentionally NOT rejected
            // here: the exact intersection audit below must classify their
            // crossings (integer lattice -> arrangement; otherwise the
            // required non_integer_intersection error).  Truly degenerate
            // collinear loops fail later as triangulation/non-manifold.
          }
        }
        return true;
      }

      // Pairwise exact intersection audit + unified node/atomic-edge graph.
      bool BuildArrangement(StepMeshResult& result)
      {
        for (int li = 0; li < static_cast<int>(layers_.size()); ++li)
        {
          for (int ci = 0; ci < static_cast<int>(layers_[li].paths.size()); ++ci)
          {
            const Path64& path = layers_[li].paths[ci];
            for (int ei = 0; ei < static_cast<int>(path.size()); ++ei)
            {
              raw_edges_.push_back({
                path[ei], path[(ei + 1) % path.size()], li, ci, ei });
              GetNodeId(path[ei]);
            }
          }
        }

        const size_t R = raw_edges_.size();
        for (size_t i = 0; i < R; ++i)
        {
          const RawEdge& e1 = raw_edges_[i];
          const int64_t dx1 = e1.b.x - e1.a.x;
          const int64_t dy1 = e1.b.y - e1.a.y;
          for (size_t j = i + 1; j < R; ++j)
          {
            const RawEdge& e2 = raw_edges_[j];
            const int64_t dx2 = e2.b.x - e2.a.x;
            const int64_t dy2 = e2.b.y - e2.a.y;
            const i128 den = Cross128(dx1, dy1, dx2, dy2);
            if (den == 0) continue; // parallel (incl. collinear overlap)

            const i128 c1 = Cross128(dx1, dy1, e2.a.x - e1.a.x, e2.a.y - e1.a.y);
            const i128 c2 = Cross128(dx1, dy1, e2.b.x - e1.a.x, e2.b.y - e1.a.y);
            const i128 c3 = Cross128(dx2, dy2, e1.a.x - e2.a.x, e1.a.y - e2.a.y);
            const i128 c4 = Cross128(dx2, dy2, e1.b.x - e2.a.x, e1.b.y - e2.a.y);
            const bool hit =
              (c1 == 0 || c2 == 0 || Sign128(c1) != Sign128(c2)) &&
              (c3 == 0 || c4 == 0 || Sign128(c3) != Sign128(c4));
            if (!hit) continue;

            // Exact rational intersection: t = tn / den on e1.
            const i128 tn =
              static_cast<i128>(e2.a.x - e1.a.x) * dy2 -
              static_cast<i128>(e2.a.y - e1.a.y) * dx2;
            i128 xn = static_cast<i128>(e1.a.x) * den + tn * dx1;
            i128 yn = static_cast<i128>(e1.a.y) * den + tn * dy1;
            i128 d = den;
            if (d < 0) { d = -d; xn = -xn; yn = -yn; }
            if (xn % d != 0 || yn % d != 0)
            {
              std::ostringstream os;
              os << "non-integer edge intersection between group "
                 << e1.layer << " contour " << e1.contour << " edge " << e1.edge
                 << " (" << e1.a.x << "," << e1.a.y << ")-(" << e1.b.x << ","
                 << e1.b.y << ") and group " << e2.layer << " contour "
                 << e2.contour << " edge " << e2.edge << " (" << e2.a.x << ","
                 << e2.a.y << ")-(" << e2.b.x << "," << e2.b.y
                 << "); intersection=(" << ToString128(xn) << "/" << ToString128(d)
                 << "," << ToString128(yn) << "/" << ToString128(d)
                 << ") is not on the integer lattice; refusing to round";
              result = Fail(StepMeshStatus::non_integer_intersection, os.str());
              return false;
            }
            const Point64 ip(
              static_cast<int64_t>(xn / d), static_cast<int64_t>(yn / d));
            GetNodeId(ip);
          }
        }

        // Split every raw edge at every node lying on it, then dedupe the
        // resulting atomic segments (collinear overlaps merge geometrically).
        std::vector<std::vector<int>> edge_nodes(R);
        for (size_t i = 0; i < R; ++i)
        {
          const RawEdge& e = raw_edges_[i];
          for (int nid = 0; nid < static_cast<int>(nodes_.size()); ++nid)
          {
            if (PointOnSegment(nodes_[nid], e.a, e.b))
              edge_nodes[i].push_back(nid);
          }
          const int64_t dx = e.b.x - e.a.x;
          const int64_t dy = e.b.y - e.a.y;
          std::sort(edge_nodes[i].begin(), edge_nodes[i].end(),
            [&](int na, int nb) {
              const Point64& pa = nodes_[na];
              const Point64& pb = nodes_[nb];
              const i128 qa =
                static_cast<i128>(pa.x - e.a.x) * dx +
                static_cast<i128>(pa.y - e.a.y) * dy;
              const i128 qb =
                static_cast<i128>(pb.x - e.a.x) * dx +
                static_cast<i128>(pb.y - e.a.y) * dy;
              if (qa != qb) return qa < qb;
              return na < nb;
            });
          edge_nodes[i].erase(
            std::unique(edge_nodes[i].begin(), edge_nodes[i].end()),
            edge_nodes[i].end());
        }

        std::map<std::pair<int, int>, int> atomic_map;
        for (size_t i = 0; i < R; ++i)
        {
          const auto& ids = edge_nodes[i];
          for (size_t k = 0; k + 1 < ids.size(); ++k)
          {
            int u = ids[k], v = ids[k + 1];
            if (u == v) continue;
            const std::pair<int, int> key =
              u < v ? std::make_pair(u, v) : std::make_pair(v, u);
            if (atomic_map.emplace(key, static_cast<int>(atomics_.size())).second)
              atomics_.push_back({ key.first, key.second });
          }
        }
        if (atomics_.empty())
        {
          result = Fail(StepMeshStatus::invalid_argument,
            "no usable edges after arrangement");
          return false;
        }

        // Darts (two per atomic edge) and per-node CCW angular order.
        const int E = static_cast<int>(atomics_.size());
        darts_.reserve(2 * E);
        for (int e = 0; e < E; ++e)
        {
          darts_.push_back({ atomics_[e].u, atomics_[e].v, e });
          darts_.push_back({ atomics_[e].v, atomics_[e].u, e });
        }
        outgoing_.assign(nodes_.size(), {});
        for (int d = 0; d < 2 * E; ++d)
          outgoing_[darts_[d].from].push_back(d);

        pos_in_out_.assign(2 * E, -1);
        for (int n = 0; n < static_cast<int>(nodes_.size()); ++n)
        {
          auto& lst = outgoing_[n];
          std::sort(lst.begin(), lst.end(), [&](int d1, int d2) {
            const Point64& o = nodes_[n];
            const Point64& p1 = nodes_[darts_[d1].to];
            const Point64& p2 = nodes_[darts_[d2].to];
            const i128 x1 = static_cast<i128>(p1.x - o.x);
            const i128 y1 = static_cast<i128>(p1.y - o.y);
            const i128 x2 = static_cast<i128>(p2.x - o.x);
            const i128 y2 = static_cast<i128>(p2.y - o.y);
            const int h1 = (y1 > 0 || (y1 == 0 && x1 > 0)) ? 0 : 1;
            const int h2 = (y2 > 0 || (y2 == 0 && x2 > 0)) ? 0 : 1;
            if (h1 != h2) return h1 < h2;
            const i128 cr = x1 * y2 - y1 * x2;
            if (cr != 0) return cr > 0; // CCW order
            return d1 < d2;             // identical ray tie-break
          });
          for (size_t i = 0; i < lst.size(); ++i)
            pos_in_out_[lst[i]] = static_cast<int>(i);
        }

        // Left-face permutation: for dart D arriving at v, the next dart of
        // the walk with the same side on the left is the outgoing dart just
        // clockwise from D's twin (predecessor in CCW order).
        next_dart_.assign(2 * E, -1);
        for (int d = 0; d < 2 * E; ++d)
        {
          const int v = darts_[d].to;
          const int twin = d ^ 1;
          const auto& lst = outgoing_[v];
          const int deg = static_cast<int>(lst.size());
          const int idx = pos_in_out_[twin];
          next_dart_[d] = lst[(idx - 1 + deg) % deg];
        }
        return true;
      }

      static std::string ToString128(i128 v)
      {
        if (v == 0) return "0";
        bool neg = v < 0;
        if (neg) v = -v;
        std::string s;
        while (v > 0) { s.push_back(char('0' + v % 10)); v /= 10; }
        if (neg) s.push_back('-');
        std::reverse(s.begin(), s.end());
        return s;
      }

      // Height of the cell on the LEFT side of dart D, via an adaptive exact
      // rational probe that is verified not to cross any arrangement edge.
      bool ProbeLeftHeight(int d, double& height, std::string& err)
      {
        const Dart& dart = darts_[d];
        const Point64 a = nodes_[dart.from];
        const Point64 b = nodes_[dart.to];
        // K doubles the rational denominator each try; the upper bound keeps
        // every __int128 product below 2^127 even at coord abs <= 1e8.
        for (int shift = 18; shift <= 62; ++shift)
        {
          const int64_t k = int64_t(1) << shift;
          RationalPoint mid, probe;
          MakeProbe(a, b, k, mid, probe);

          bool blocked = false;
          for (int e = 0; e < static_cast<int>(atomics_.size()); ++e)
          {
            if (e == dart.edge) continue;
            const AtomicEdge& ae = atomics_[e];
            if (RatSegmentHitsIntSegment(mid, probe,
                nodes_[ae.u], nodes_[ae.v]))
            {
              blocked = true;
              break;
            }
          }
          if (blocked) continue;

          // Exact NonZero evaluation with group precedence (last containing
          // group wins; height 0 clears).
          double h = 0.0;
          for (const StepLayer& layer : layers_)
          {
            if (NonZeroWindingRat(layer.paths, probe) != 0)
              h = layer.height;
          }
          height = h;
          return true;
        }
        err = "could not place an exact integer-safe sample next to edge (" +
          std::to_string(a.x) + "," + std::to_string(a.y) + ")-(" +
          std::to_string(b.x) + "," + std::to_string(b.y) +
          "); geometry is too close to a neighboring edge";
        return false;
      }

      bool LabelDartSides(StepMeshResult& result)
      {
        left_height_.assign(darts_.size(), 0.0);
        for (int d = 0; d < static_cast<int>(darts_.size()); ++d)
        {
          std::string err;
          double h = 0.0;
          if (!ProbeLeftHeight(d, h, err))
          {
            result = Fail(StepMeshStatus::non_manifold, err);
            return false;
          }
          left_height_[d] = h;
        }
        return true;
      }

      size_t GetVertexId(const Point64& p, double z)
      {
        if (z == 0.0) z = 0.0;
        const auto key = std::make_tuple(p.x, p.y, z);
        auto it = vertex_map_.find(key);
        if (it != vertex_map_.end()) return it->second;
        const size_t id = mesh_.vertices.size();
        vertex_map_.emplace(key, id);
        mesh_.vertices.push_back({ p.x, p.y, z });
        return id;
      }

      static i128 TriangleArea2(const Point64& a, const Point64& b, const Point64& c)
      {
        return Cross128(b.x - a.x, b.y - a.y, c.x - a.x, c.y - a.y);
      }

      // Ear-clip a convex polygon whose boundary may contain collinear
      // vertices (the refined boundary of one coarse Clipper triangle after
      // inserting prescribed junction nodes).  Every boundary vertex is used
      // so that all atomic boundary segments survive as triangle edges.
      static std::vector<Path64> EarClipConvexBoundary(const Path64& poly)
      {
        const int n = static_cast<int>(poly.size());
        std::vector<Path64> out;
        if (n < 3) return out;
        std::vector<int> lst(n);
        std::iota(lst.begin(), lst.end(), 0);
        int guard = 0;
        while (lst.size() > 3)
        {
            bool clipped = false;
            const int m = static_cast<int>(lst.size());
            for (int k = 0; k < m; ++k)
            {
              const int pi = lst[(k - 1 + m) % m];
              const int ci = lst[k];
              const int ni = lst[(k + 1) % m];
              const Point64& A = poly[pi];
              const Point64& B = poly[ci];
              const Point64& C = poly[ni];
              const i128 ar = TriangleArea2(A, B, C);
              if (ar == 0) continue; // collinear boundary point
              const int sgn = Sign128(ar);
              bool containsVertex = false;
              for (int q : lst)
              {
                if (q == pi || q == ci || q == ni) continue;
                const Point64& P = poly[q];
                const i128 o1 = Cross128(B.x - A.x, B.y - A.y, P.x - A.x, P.y - A.y);
                const i128 o2 = Cross128(C.x - B.x, C.y - B.y, P.x - B.x, P.y - B.y);
                const i128 o3 = Cross128(A.x - C.x, A.y - C.y, P.x - C.x, P.y - C.y);
                // Reject an ear if another active vertex is strictly inside
                // OR lies on the ear triangle (in particular on its diagonal):
                // clipping such an ear would skip a collinear boundary node
                // and leave a degenerate tail triangle / T-junction.
                const int s1 = Sign128(o1), s2 = Sign128(o2), s3 = Sign128(o3);
                auto onOrInside = [sgn](int s) { return s == 0 || s == sgn; };
                if (onOrInside(s1) && onOrInside(s2) && onOrInside(s3))
                { containsVertex = true; break; }
              }
              if (containsVertex) continue;
              out.push_back({ A, B, C });
              lst.erase(lst.begin() + k);
              clipped = true;
              break;
            }
            if (!clipped) return {};
            if (++guard > n * n + 16) return {};
        }
        if (lst.size() == 3)
          out.push_back({ poly[lst[0]], poly[lst[1]], poly[lst[2]] });
        return out;
      }

      // All prescribed boundary points lying strictly on segment A-B,
      // ordered along A->B.
      static std::vector<Point64> BoundaryNodesOnSegment(const Point64& a,
        const Point64& b, const std::set<std::pair<int64_t, int64_t>>& boundary_pts)
      {
        std::vector<Point64> nodes;
        for (const auto& key : boundary_pts)
        {
          const Point64 p(key.first, key.second);
          if (p == a || p == b) continue;
          if (PointOnSegment(p, a, b)) nodes.push_back(p);
        }
        const int64_t dx = b.x - a.x;
        const int64_t dy = b.y - a.y;
        std::sort(nodes.begin(), nodes.end(), [&](const Point64& p, const Point64& q) {
          const i128 vp = static_cast<i128>(p.x - a.x) * dx +
                          static_cast<i128>(p.y - a.y) * dy;
          const i128 vq = static_cast<i128>(q.x - a.x) * dx +
                          static_cast<i128>(q.y - a.y) * dy;
          if (vp != vq) return vp < vq;
          if (p.x != q.x) return p.x < q.x;
          return p.y < q.y;
        });
        return nodes;
      }

      // Assemble oriented boundary loops from a set of boundary darts using
      // the same angular pairing as the face walk but restricted to the set.
      bool AssembleLoops(const std::vector<char>& in_set,
        std::vector<Path64>& loops, std::string& err)
      {
        const int D = static_cast<int>(darts_.size());
        std::vector<char> visited(D, 0);
        size_t set_count = 0;
        for (char x : in_set) set_count += x;

        for (int start = 0; start < D; ++start)
        {
          if (!in_set[start] || visited[start]) continue;
          Path64 loop;
          int cur = start;
          int guard = 0;
          do
          {
            visited[cur] = 1;
            loop.push_back(nodes_[darts_[cur].from]);
            const int v = darts_[cur].to;
            const int twin = cur ^ 1;
            const auto& lst = outgoing_[v];
            const int deg = static_cast<int>(lst.size());
            const int idx = pos_in_out_[twin];
            int nxt = -1;
            for (int step = 1; step <= deg; ++step)
            {
              const int cand = lst[((idx - step) % deg + deg) % deg];
              if (in_set[cand]) { nxt = cand; break; }
            }
            if (nxt < 0)
            {
              err = "failed to close a level boundary loop at node (" +
                std::to_string(nodes_[v].x) + "," + std::to_string(nodes_[v].y) +
                ")";
              return false;
            }
            cur = nxt;
            if (++guard > D + 1)
            {
              err = "boundary loop assembly did not terminate";
              return false;
            }
          } while (cur != start);
          if (loop.size() < 3)
          {
            err = "a level boundary loop has fewer than 3 vertices";
            return false;
          }
          loops.push_back(std::move(loop));
        }

        size_t visited_count = 0;
        for (char x : visited) visited_count += x;
        if (visited_count != set_count)
        {
          err = "level boundary pairing is not a bijection (non-manifold contact)";
          return false;
        }
        return true;
      }

      void EmitCapTriangles(const Paths64& loops, double z, bool outward_up)
      {
        Paths64 coarse;
        const TriangulateResult tr = Triangulate(loops, coarse, true);
        if (tr != TriangulateResult::success)
          throw CapTriangulationError(
            std::string("Clipper Triangulate failed for Z=") +
            std::to_string(z) + " with result " +
            std::to_string(static_cast<int>(tr)));

        // Every prescribed boundary node (including collinear junction nodes
        // that Clipper's triangulator simplifies away) must survive as a
        // triangle vertex so cap rims match the wall subdivision exactly.
        std::set<std::pair<int64_t, int64_t>> boundary_pts;
        for (const Path64& loop : loops)
          for (const Point64& p : loop)
            boundary_pts.emplace(p.x, p.y);

        for (const Path64& t : coarse)
        {
          if (t.size() != 3) continue;
          if (TriangleArea2(t[0], t[1], t[2]) == 0) continue;

          // Refined ordered boundary of this coarse triangle: insert all
          // prescribed nodes lying on its three edges.
          Path64 poly;
          poly.push_back(t[0]);
          for (const Point64& p : BoundaryNodesOnSegment(t[0], t[1], boundary_pts))
            poly.push_back(p);
          poly.push_back(t[1]);
          for (const Point64& p : BoundaryNodesOnSegment(t[1], t[2], boundary_pts))
            poly.push_back(p);
          poly.push_back(t[2]);
          for (const Point64& p : BoundaryNodesOnSegment(t[2], t[0], boundary_pts))
            poly.push_back(p);

          const std::vector<Path64> ears = EarClipConvexBoundary(poly);
          if (ears.empty())
            throw CapTriangulationError(
              std::string("failed to refine cap triangle at Z=") +
              std::to_string(z));

          for (const Path64& e : ears)
          {
            if (e.size() != 3) continue;
            const i128 a2 = TriangleArea2(e[0], e[1], e[2]);
            if (a2 == 0) continue;
            size_t ia = GetVertexId(e[0], z);
            size_t ib = GetVertexId(e[1], z);
            size_t ic = GetVertexId(e[2], z);
            // Outward top normal is +Z -> CCW in XY (area2 > 0); bottom -Z.
            const bool ccw = a2 > 0;
            if (outward_up)
            {
              if (!ccw) std::swap(ib, ic);
            }
            else
            {
              if (ccw) std::swap(ib, ic);
            }
            mesh_.triangles.push_back({ ia, ib, ic });
            ++cap_triangles_;
          }
        }
      }

      class CapTriangulationError : public std::runtime_error {
      public:
        explicit CapTriangulationError(const std::string& m) : std::runtime_error(m) {}
      };

      bool BuildMesh(StepMeshResult& result)
      {
        try
        {
          const int D = static_cast<int>(darts_.size());

          // Distinct positive height labels.
          std::set<double> positive_levels;
          for (double h : left_height_)
            if (h > 0.0) positive_levels.insert(h);

          // Top caps, one Triangulate call per height on all of that level's
          // oriented boundary loops (outer rings + holes, all carrying the
          // shared atomic-edge subdivision).
          for (double h : positive_levels)
          {
            std::vector<char> in_set(D, 0);
            for (int d = 0; d < D; ++d)
            {
              if (left_height_[d] == h && left_height_[d ^ 1] != h)
                in_set[d] = 1;
            }
            std::vector<Path64> loops;
            std::string err;
            if (!AssembleLoops(in_set, loops, err))
            {
              result = Fail(StepMeshStatus::non_manifold, err);
              return false;
            }
            loop_count_ += loops.size();
            EmitCapTriangles(loops, h, /*outward_up=*/true);
          }

          // Actual bottom cap at z=0: every edge separating a positive cell
          // from a zero cell, oriented with the solid side on the left.
          {
            std::vector<char> in_bottom(D, 0);
            for (int d = 0; d < D; ++d)
            {
              if (left_height_[d] > 0.0 && left_height_[d ^ 1] == 0.0)
                in_bottom[d] = 1;
            }
            std::vector<Path64> loops;
            std::string err;
            if (!AssembleLoops(in_bottom, loops, err))
            {
              result = Fail(StepMeshStatus::non_manifold, err);
              return false;
            }
            if (!loops.empty())
            {
              loop_count_ += loops.size();
              EmitCapTriangles(loops, 0.0, /*outward_up=*/false);
            }
          }

          // Vertical walls, one strip per atomic edge whose side heights
          // differ.  Each strip is triangulated as a graded zipper between
          // the level chains of its two endpoint nodes: a level that exists
          // only at a triple junction subdivides only that endpoint's
          // vertical edge, so wall rims and cap boundaries share identical
          // vertex ids everywhere and no T-junction can appear.
          std::vector<std::vector<double>> node_levels(nodes_.size());
          for (int n = 0; n < static_cast<int>(nodes_.size()); ++n)
          {
            std::set<double> ls;
            ls.insert(0.0);
            for (int d : outgoing_[n]) ls.insert(left_height_[d]);
            node_levels[n].assign(ls.begin(), ls.end());
          }

          const int E = static_cast<int>(atomics_.size());
          for (int e = 0; e < E; ++e)
          {
            const int d0 = 2 * e;
            const int d1 = d0 ^ 1;
            const double ha = left_height_[d0]; // left side of d0 = u->v
            const double hb = left_height_[d1]; // left side of twin = v->u
            if (ha == hb) { ++merged_edges_; continue; }
            ++wall_strips_;

            const double lo = (ha < hb) ? ha : hb;
            const double hi = (ha < hb) ? hb : ha;
            const bool lower_on_left = ha < hb;

            const int u = atomics_[e].u;
            const int v = atomics_[e].v;
            const Point64 pu = nodes_[u];
            const Point64 pv = nodes_[v];

            // Per-endpoint ascending level chains inside [lo, hi].  lo/hi
            // are the two side heights of this edge and are present at both
            // endpoints; the explicit insertion keeps the chains closed.
            auto side_chain = [&](int node_id) {
              std::vector<double> chain;
              for (double lv : node_levels[node_id])
                if (lv >= lo && lv <= hi) chain.push_back(lv);
              if (chain.empty() || chain.front() != lo) chain.insert(chain.begin(), lo);
              if (chain.back() != hi) chain.push_back(hi);
              chain.erase(std::unique(chain.begin(), chain.end(),
                [](double a, double b) { return a == b; }), chain.end());
              return chain;
            };
            const std::vector<double> lu_levels = side_chain(u);
            const std::vector<double> lv_levels = side_chain(v);

            std::vector<size_t> lu_ids(lu_levels.size());
            std::vector<size_t> lv_ids(lv_levels.size());
            for (size_t k = 0; k < lu_levels.size(); ++k)
              lu_ids[k] = GetVertexId(pu, lu_levels[k]);
            for (size_t k = 0; k < lv_levels.size(); ++k)
              lv_ids[k] = GetVertexId(pv, lv_levels[k]);

            // Outward horizontal normal direction of this wall: it points
            // toward the lower side (the cell whose top is at lo).
            const int64_t dx = pv.x - pu.x;
            const int64_t dy = pv.y - pu.y;
            const int64_t ox = lower_on_left ? -dy : dy;
            const int64_t oy = lower_on_left ?  dx : -dx;

            auto emit_wall_tri = [&](size_t a, size_t b, size_t c) {
              const StepVertex& A = mesh_.vertices[a];
              const StepVertex& B = mesh_.vertices[b];
              const StepVertex& C = mesh_.vertices[c];
              const long double ux = (long double)B.x - A.x;
              const long double uy = (long double)B.y - A.y;
              const long double uz = B.z - A.z;
              const long double vx = (long double)C.x - A.x;
              const long double vy = (long double)C.y - A.y;
              const long double vz = C.z - A.z;
              const long double nx = uy * vz - uz * vy;
              const long double ny = uz * vx - ux * vz;
              // The wall plane is vertical, so the XY normal is +/- O;
              // flip the winding whenever it points inward.
              if (nx * (long double)ox + ny * (long double)oy < 0.0L)
                std::swap(b, c);
              mesh_.triangles.push_back({ a, b, c });
              ++wall_triangles_;
            };

            // Zipper triangulation of the two monotone level chains.
            size_t i = 0, j = 0;
            const size_t mi = lu_ids.size() - 1;
            const size_t mj = lv_ids.size() - 1;
            while (i < mi || j < mj)
            {
              if (i < mi && (j == mj || lu_levels[i + 1] <= lv_levels[j + 1]))
              {
                emit_wall_tri(lu_ids[i], lv_ids[j], lu_ids[i + 1]);
                ++i;
              }
              else
              {
                emit_wall_tri(lu_ids[i], lv_ids[j], lv_ids[j + 1]);
                ++j;
              }
            }
          }

          mesh_.stats.cap_triangle_count = cap_triangles_;
          mesh_.stats.wall_triangle_count = wall_triangles_;
          mesh_.stats.wall_strip_count = wall_strips_;
          mesh_.stats.merged_edge_count = merged_edges_;
          return true;
        }
        catch (const CapTriangulationError& ex)
        {
          result = Fail(StepMeshStatus::triangulation_failed, ex.what());
          return false;
        }
        catch (const std::exception& ex)
        {
          result = Fail(StepMeshStatus::internal_error,
            std::string("unexpected failure: ") + ex.what());
          return false;
        }
      }
    };

  } // namespace stepmesh_detail

  // Main entry point.  Input groups are ordered paint sequence; later groups
  // override earlier heights inside their NonZero fill; height 0 clears.
  inline StepMeshResult BuildStepMesh(const std::vector<StepLayer>& layers)
  {
    stepmesh_detail::StepMeshBuilder builder(layers);
    return builder.Run();
  }

  // Integer-height groups convenience overload.
  inline StepMeshResult BuildStepMesh(const std::vector<StepGroup64>& groups)
  {
    std::vector<StepLayer> layers;
    layers.reserve(groups.size());
    for (const StepGroup64& g : groups)
      layers.emplace_back(g.paths, static_cast<double>(g.height));
    return BuildStepMesh(layers);
  }

  inline StepMesh BuildStepMeshOrThrow(const std::vector<StepLayer>& layers)
  {
    StepMeshResult r = BuildStepMesh(layers);
    if (!r.ok) throw StepMeshException(r.status, r.message);
    return std::move(r.mesh);
  }

  inline StepMesh BuildStepMeshOrThrow(const std::vector<StepGroup64>& groups)
  {
    StepMeshResult r = BuildStepMesh(groups);
    if (!r.ok) throw StepMeshException(r.status, r.message);
    return std::move(r.mesh);
  }

  inline StepMeshValidation ValidateStepMesh(const StepMesh& mesh)
  {
    StepMeshValidation v;
    const size_t V = mesh.vertices.size();
    for (const StepMeshTriangle& t : mesh.triangles)
    {
      if (t.a >= V || t.b >= V || t.c >= V)
      {
        v.error = "triangle references a vertex index out of range";
        return v;
      }
      if (t.a == t.b || t.b == t.c || t.a == t.c)
      {
        v.error = "degenerate triangle with repeated vertex index";
        return v;
      }
      const StepVertex& A = mesh.vertices[t.a];
      const StepVertex& B = mesh.vertices[t.b];
      const StepVertex& C = mesh.vertices[t.c];
      const long double ux = (long double)B.x - A.x;
      const long double uy = (long double)B.y - A.y;
      const long double uz = B.z - A.z;
      const long double vx = (long double)C.x - A.x;
      const long double vy = (long double)C.y - A.y;
      const long double vz = C.z - A.z;
      const long double nx = uy * vz - uz * vy;
      const long double ny = uz * vx - ux * vz;
      const long double nz = ux * vy - uy * vx;
      if (nx == 0.0L && ny == 0.0L && nz == 0.0L)
      {
        v.error = "zero-area (degenerate) triangle";
        return v;
      }
    }

    std::map<std::pair<size_t, size_t>, int> directed;
    for (const StepMeshTriangle& t : mesh.triangles)
    {
      ++directed[{t.a, t.b}];
      ++directed[{t.b, t.c}];
      ++directed[{t.c, t.a}];
    }

    for (const auto& kv : directed)
    {
      const size_t u = kv.first.first;
      const size_t w = kv.first.second;
      const int cnt = kv.second;
      if (cnt != 1)
      {
        const StepVertex& A = mesh.vertices[u];
        const StepVertex& B = mesh.vertices[w];
        std::ostringstream os;
        os << "non-manifold edge between (" << A.x << "," << A.y << "," << A.z
           << ") and (" << B.x << "," << B.y << "," << B.z
           << ") is traversed " << cnt << " time(s) in one direction";
        v.error = os.str();
        return v;
      }
      auto it = directed.find({w, u});
      if (it == directed.end() || it->second != 1)
      {
        const StepVertex& A = mesh.vertices[u];
        const StepVertex& B = mesh.vertices[w];
        std::ostringstream os;
        os << "non-manifold edge between (" << A.x << "," << A.y << "," << A.z
           << ") and (" << B.x << "," << B.y << "," << B.z
           << ") lacks the opposite traversal (open seam or T-junction)";
        v.error = os.str();
        return v;
      }
    }

    long double volume6 = 0.0L;
    for (const StepMeshTriangle& t : mesh.triangles)
    {
      const StepVertex& A = mesh.vertices[t.a];
      const StepVertex& B = mesh.vertices[t.b];
      const StepVertex& C = mesh.vertices[t.c];
      // dot(A, cross(B, C))
      const long double cx = (long double)B.y * C.z - (long double)B.z * C.y;
      const long double cy = (long double)B.z * C.x - (long double)B.x * C.z;
      const long double cz = (long double)B.x * C.y - (long double)B.y * C.x;
      volume6 += (long double)A.x * cx + (long double)A.y * cy + A.z * cz;
    }

    v.ok = true;
    v.undirected_edges = directed.size() / 2;
    v.euler = static_cast<long long>(V) -
              static_cast<long long>(v.undirected_edges) +
              static_cast<long long>(mesh.triangles.size());
    v.signed_volume = volume6 / 6.0L;
    return v;
  }

} // namespace Clipper2Lib

#endif // CLIPPER_STEPS_H

//
// Copyright (c) 1993-2026 Robert McNeel & Associates. All rights reserved.
// OpenNURBS, Rhinoceros, and Rhino3D are registered trademarks of Robert
// McNeel & Associates.
//
// THIS SOFTWARE IS PROVIDED "AS IS" WITHOUT EXPRESS OR IMPLIED WARRANTY.
// ALL IMPLIED WARRANTIES OF FITNESS FOR ANY PARTICULAR PURPOSE AND OF
// MERCHANTABILITY ARE HEREBY DISCLAIMED.
//
// For complete openNURBS copyright information see <http://www.opennurbs.org>.
//
////////////////////////////////////////////////////////////////

#include "opennurbs_brep_isosplit.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <vector>

// Minimum normalized separation between transverse events.  The input
// contract guarantees at least this much room between cut crossings.
static constexpr double kOnIsoSplitEventSeparation = 1.0e-7;
// Construction time agreement tolerance between edge and surface points.
static constexpr double kOnIsoSplitBuildTolerance = 1.0e-7;
// Marker stored in ON_BrepEdge::m_edge_user.i for newly created cut edges.
static constexpr int kOnIsoSplitCutEdgeMarker = -2147483000;

namespace
{
  //------------------------------------------------------------
  // Basic helpers
  //------------------------------------------------------------

  static bool FiniteValue(double x)
  {
    return std::isfinite(x) && ON_IsValid(x);
  }

  static double AlongCoordinate(int dir, const ON_2dPoint& p)
  {
    // dir 0 cuts at fixed u: the cut line runs along v (coordinate 1).
    // dir 1 cuts at fixed v: the cut line runs along u (coordinate 0).
    return (0 == dir) ? p.y : p.x;
  }

  static double FixedCoordinate(int dir, const ON_2dPoint& p)
  {
    return (0 == dir) ? p.x : p.y;
  }

  static int PointSide(int dir, double parameter, const ON_2dPoint& p)
  {
    const double q = FixedCoordinate(dir, p);
    if (q < parameter)
      return -1;
    if (q > parameter)
      return +1;
    return 0;
  }

  // Signed area of a simple 2d polygon; positive for counter clockwise.
  static double PolygonSignedArea(const std::vector<ON_2dPoint>& polygon)
  {
    double twice_area = 0.0;
    const size_t count = polygon.size();
    for (size_t i = 0; i < count; ++i)
    {
      const ON_2dPoint& a = polygon[i];
      const ON_2dPoint& b = polygon[(i + 1) % count];
      twice_area += a.x * b.y - b.x * a.y;
    }
    return 0.5 * twice_area;
  }

  static bool PointInPolygon2d(
    const ON_2dPoint& p,
    const std::vector<ON_2dPoint>& polygon
    )
  {
    bool inside = false;
    const size_t count = polygon.size();
    for (size_t i = 0, j = count - 1; i < count; j = i++)
    {
      const ON_2dPoint& a = polygon[j];
      const ON_2dPoint& b = polygon[i];
      const bool spans = (a.y > p.y) != (b.y > p.y);
      if (spans)
      {
        const double x_cross =
          a.x + (p.y - a.y) * (b.x - a.x) / (b.y - a.y);
        if (x_cross > p.x)
          inside = !inside;
      }
    }
    return inside;
  }

  // The 2d curve actually referenced by a trim, stripped of any proxy.
  static const ON_LineCurve* TrimLineCurve(const ON_BrepTrim& trim)
  {
    const ON_Curve* curve = trim.ProxyCurve();
    if (nullptr == curve)
      curve = trim.TrimCurveOf();
    if (nullptr == curve || 2 != curve->Dimension())
      return nullptr;
    return ON_LineCurve::Cast(curve);
  }

  static bool Trim2dEndpoints(
    const ON_BrepTrim& trim,
    ON_2dPoint& start,
    ON_2dPoint& end
    )
  {
    const ON_Interval domain = trim.Domain();
    const ON_3dPoint p0 = trim.PointAt(domain.Min());
    const ON_3dPoint p1 = trim.PointAt(domain.Max());
    if (!ON_IsValid(p0.x) || !ON_IsValid(p0.y)
        || !ON_IsValid(p1.x) || !ON_IsValid(p1.y))
      return false;
    start.Set(p0.x, p0.y);
    end.Set(p1.x, p1.y);
    return true;
  }

  // Interior intersection of segment A->B with the cut line.
  // Rejects endpoint hits, collinear overlap and parallel segments.
  static bool SegmentCrossing(
    int dir,
    double parameter,
    const ON_2dPoint& a,
    const ON_2dPoint& b,
    double& fraction,
    ON_2dPoint& crossing
    )
  {
    const double qa = FixedCoordinate(dir, a);
    const double qb = FixedCoordinate(dir, b);
    if (std::fabs(qa - parameter) <= ON_ZERO_TOLERANCE
        || std::fabs(qb - parameter) <= ON_ZERO_TOLERANCE)
      return false; // through an original vertex or coincident with the cut
    if ((qa < parameter) == (qb < parameter))
      return false; // no interior crossing
    const double denom = qb - qa;
    if (0.0 == denom)
      return false;
    fraction = (parameter - qa) / denom;
    if (fraction <= 0.0 || fraction >= 1.0)
      return false;
    crossing = a + fraction * (b - a);
    if (0 == dir)
      crossing.x = parameter;
    else
      crossing.y = parameter;
    return true;
  }

  //------------------------------------------------------------
  // Data records
  //------------------------------------------------------------

  struct Crossing
  {
    int source_edge = -1;
    double edge_normalized = 0.0;
    ON_2dPoint uv;
    int result_vertex = -1;
  };

  // One ordered partition of an original edge.
  struct EdgeSplit
  {
    int source_edge = -1;
    std::vector<double> s;            // k+1 normalized edge params, 0..1
    std::vector<int> vertices;        // k+1 result vertex indices
    std::vector<int> sub_edges;       // k result edge indices
  };

  // Directed 2d half trim used while rebuilding the target face.
  struct HalfTrim
  {
    int start_vertex = -1;
    int end_vertex = -1;
    int edge_index = -1;
    ON_Interval this_domain;
    bool rev3d = false;
    int side = 0;
    bool is_cut = false;
    ON_2dPoint p0;
    ON_2dPoint p1;
  };

  static void Report(ON_TextLog* log, const char* message)
  {
    if (nullptr != log)
      log->Print("ON_SplitBrepFaceIso: %s\n", message);
  }

  // Create a fresh 2d line trim curve oriented from p_start to p_end
  // with an increasing domain derived from the requested trim interval.
  // Each new trim owns its own 2d curve, while all trims of an original
  // edge still share the single ordered sub edge split table.
  static int NewTrimLineCurve(
    ON_Brep& brep,
    const ON_2dPoint& p_start,
    const ON_2dPoint& p_end,
    const ON_Interval& this_domain
    )
  {
    ON_LineCurve* c2 = new ON_LineCurve(p_start, p_end);
    c2->SetDomain(this_domain.Min(), this_domain.Max());
    return brep.AddTrimCurve(c2);
  }

  // Remove a trim from its edge and loop without deleting geometry.
  static void DetachTrim(ON_Brep& brep, int trim_index)
  {
    ON_BrepTrim& trim = brep.m_T[trim_index];
    if (trim.m_ei >= 0)
    {
      ON_BrepEdge& edge = brep.m_E[trim.m_ei];
      int eti = edge.m_ti.Search(trim_index);
      if (eti >= 0)
        edge.m_ti.Remove(eti);
    }
    if (trim.m_li >= 0)
    {
      ON_BrepLoop& loop = brep.m_L[trim.m_li];
      int lti = loop.m_ti.Search(trim_index);
      if (lti >= 0)
        loop.m_ti.Remove(lti);
    }
    trim.m_ei = -1;
    trim.m_li = -1;
    trim.SetProxyCurve(nullptr);
    trim.DestroyPspaceInformation();
    trim.m_trim_index = -1;
  }

  // Configure a freshly created trim with its own 2d line curve.  The
  // new 2d curve is oriented along the half trim's p0 -> p1 direction
  // with an increasing domain, so no reversed proxy bookkeeping is
  // needed.  All trims of one original edge still share the single
  // ordered sub edge table.
  static void ConfigureTrim(
    ON_Brep& brep,
    ON_BrepTrim& trim,
    const HalfTrim& half
    )
  {
    const int c2i = NewTrimLineCurve(
      brep, half.p0, half.p1, half.this_domain);
    trim.ChangeTrimCurve(c2i);
    trim.m_pbox = brep.m_C2[c2i]->BoundingBox();
    trim.m_pbox.m_min.z = 0.0;
    trim.m_pbox.m_max.z = 0.0;
  }

  //============================================================
  // Builder
  //============================================================
  class IsoSplitBuilder
  {
  public:
    IsoSplitBuilder(
      const ON_Brep& source_brep,
      int split_face_index,
      int split_dir,
      double split_parameter,
      ON_IsoSplitMap& output_map,
      ON_TextLog* text_log
      )
      : m_source(source_brep)
      , m_face_index(split_face_index)
      , m_dir(split_dir)
      , m_parameter(split_parameter)
      , m_map(output_map)
      , m_log(text_log)
    {}

    bool Run(ON_Brep& output)
    {
      if (!ValidateInput())
        return false;
      if (!CollectCrossings())
        return false;
      if (!ValidateSplitEdgeTrims())
        return false;

      output = m_source; // full deep copy; geometry and indices align
      MarkIdentities(output);

      if (!BuildSplitTables(output))
        return false;
      if (!ReplaceSharedEdgeTrims(output))
        return false;
      if (!BuildCutGeometry(output))
        return false;
      if (!RebuildTargetFace(output))
        return false;
      if (!Finalize(output))
        return false;
      return true;
    }

  private:
    const ON_Brep& m_source;
    const int m_face_index;
    const int m_dir;
    const double m_parameter;
    ON_IsoSplitMap& m_map;
    ON_TextLog* m_log;

    const ON_BrepFace* m_face = nullptr;
    const ON_NurbsSurface* m_nurbs = nullptr;

    std::vector<Crossing> m_crossings;
    std::map<int, EdgeSplit> m_edge_splits; // keyed by source edge index
    std::vector<HalfTrim> m_cut_halves;
    std::vector<int> m_cut_edges;
    std::vector<int> m_changed_faces;

    bool Fail(const char* message)
    {
      Report(m_log, message);
      return false;
    }

    //----------------------------------------------------------
    // Validation
    //----------------------------------------------------------
    bool ValidateInput()
    {
      if (m_face_index < 0 || m_face_index >= m_source.m_F.Count())
        return Fail("face index is out of range");
      if (0 != m_dir && 1 != m_dir)
        return Fail("dir must be 0 (fixed u) or 1 (fixed v)");
      if (!FiniteValue(m_parameter))
        return Fail("split parameter is not finite");

      m_face = &m_source.m_F[m_face_index];
      const ON_Surface* surface = m_face->SurfaceOf();
      if (nullptr == surface)
        return Fail("split face has no surface");

      m_nurbs = ON_NurbsSurface::Cast(surface);
      if (nullptr == m_nurbs)
      {
        const ON_SurfaceProxy* proxy = ON_SurfaceProxy::Cast(surface);
        if (nullptr != proxy && nullptr != proxy->ProxySurface()
            && !proxy->ProxySurfaceIsTransposed())
          m_nurbs = ON_NurbsSurface::Cast(proxy->ProxySurface());
      }
      if (nullptr == m_nurbs)
        return Fail("split face underlying surface is not a supported ON_NurbsSurface");

      for (int axis = 0; axis < 2; ++axis)
      {
        const int degree = m_nurbs->Degree(axis);
        if (degree < 1 || degree > 3)
          return Fail("surface degree outside the supported 1..3 range");
        if (!m_nurbs->IsClamped(axis, 2))
          return Fail("surface knot vector is not clamped");
      }
      if (m_nurbs->IsRational())
      {
        for (int i = 0; i < m_nurbs->CVCount(0); ++i)
          for (int j = 0; j < m_nurbs->CVCount(1); ++j)
            if (!(m_nurbs->Weight(i, j) > 0.0))
              return Fail("surface has a non-positive control weight");
      }

      const ON_Interval face_domain = m_face->Domain(m_dir);
      if (!face_domain.IsIncreasing()
          || m_parameter <= face_domain.Min()
          || m_parameter >= face_domain.Max())
        return Fail("split parameter must be strictly inside the face domain");

      if (!m_source.IsValidTopology())
        return Fail("source brep topology is not valid");
      bool oriented = false;
      bool has_boundary = false;
      if (!m_source.IsManifold(&oriented, &has_boundary) || !oriented)
        return Fail("source brep is not an oriented manifold");

      for (int ti = 0; ti < m_source.m_T.Count(); ++ti)
      {
        if (ON_BrepTrim::singular == m_source.m_T[ti].m_type)
          return Fail("singular trims are not supported");
        if (ON_BrepTrim::seam == m_source.m_T[ti].m_type)
          return Fail("periodic seam trims are not supported");
      }
      for (int fi = 0; fi < m_source.m_F.Count(); ++fi)
        if (m_source.m_F[fi].m_face_index != fi)
          return Fail("source brep is not compact");
      for (int ei = 0; ei < m_source.m_E.Count(); ++ei)
        if (m_source.m_E[ei].m_edge_index != ei)
          return Fail("source brep is not compact");

      const ON_Interval dom0 = m_nurbs->Domain(0);
      const ON_Interval dom1 = m_nurbs->Domain(1);
      for (int fli = 0; fli < m_face->LoopCount(); ++fli)
      {
        const ON_BrepLoop* loop = m_face->Loop(fli);
        if (nullptr == loop
            || (ON_BrepLoop::outer != loop->m_type
                && ON_BrepLoop::inner != loop->m_type))
          return Fail("target face has an unsupported loop type");
        for (int lti = 0; lti < loop->TrimCount(); ++lti)
        {
          const ON_BrepTrim* trim = loop->Trim(lti);
          if (nullptr == trim || trim->m_ei < 0)
            return Fail("target face has a trim without an edge");
          if (nullptr == TrimLineCurve(*trim))
            return Fail("target face trim is not a 2d ON_LineCurve");
          ON_2dPoint p0, p1;
          if (!Trim2dEndpoints(*trim, p0, p1))
            return Fail("unable to evaluate a target face trim");
          if (!dom0.Includes(p0.x, false) || !dom0.Includes(p1.x, false)
              || !dom1.Includes(p0.y, false) || !dom1.Includes(p1.y, false))
            return Fail("trim boundary leaves the surface parameter rectangle");
        }
      }
      return true;
    }

    //----------------------------------------------------------
    // Crossing detection
    //----------------------------------------------------------
    bool CollectCrossings()
    {
      for (int fli = 0; fli < m_face->LoopCount(); ++fli)
      {
        const ON_BrepLoop* loop = m_face->Loop(fli);
        for (int lti = 0; lti < loop->TrimCount(); ++lti)
        {
          const ON_BrepTrim& trim = *loop->Trim(lti);
          ON_2dPoint p0, p1;
          if (!Trim2dEndpoints(trim, p0, p1))
            return Fail("unable to evaluate a target face trim");

          double fraction = 0.0;
          ON_2dPoint crossing_uv;
          if (!SegmentCrossing(m_dir, m_parameter, p0, p1,
                               fraction, crossing_uv))
          {
            const double q0 = FixedCoordinate(m_dir, p0);
            const double q1 = FixedCoordinate(m_dir, p1);
            if (std::fabs(q0 - m_parameter) <= ON_ZERO_TOLERANCE
                && std::fabs(q1 - m_parameter) <= ON_ZERO_TOLERANCE)
              return Fail("cut line coincides with a boundary segment");
            // An endpoint exactly on the cut line means the cut passes
            // through an original vertex, which is explicitly unsupported.
            if (std::fabs(q0 - m_parameter) <= ON_ZERO_TOLERANCE
                || std::fabs(q1 - m_parameter) <= ON_ZERO_TOLERANCE)
              return Fail("cut line passes through an original vertex");
            continue;
          }

          Crossing record;
          record.source_edge = trim.m_ei;
          record.edge_normalized =
            trim.m_bRev3d ? 1.0 - fraction : fraction;
          record.uv = crossing_uv;
          if (record.edge_normalized <= kOnIsoSplitEventSeparation
              || record.edge_normalized >= 1.0 - kOnIsoSplitEventSeparation)
            return Fail("crossing is too close to an edge endpoint");
          m_crossings.push_back(record);
        }
      }
      if (m_crossings.empty())
        return Fail("cut line does not intersect the face material");

      // One ordered, well separated table per original edge.
      std::map<int, std::vector<double>> per_edge;
      for (const Crossing& record : m_crossings)
        per_edge[record.source_edge].push_back(record.edge_normalized);
      for (auto& pair : per_edge)
      {
        std::vector<double>& values = pair.second;
        std::sort(values.begin(), values.end());
        values.erase(std::unique(values.begin(), values.end()), values.end());
        for (size_t i = 1; i < values.size(); ++i)
          if (values[i] - values[i - 1] < kOnIsoSplitEventSeparation)
            return Fail("transverse events are closer than 1e-7 normalized parameter");
      }
      return true;
    }

    // Every trim of every split edge (including trims on other faces)
    // must itself be a 2d line curve.
    bool ValidateSplitEdgeTrims()
    {
      for (const Crossing& record : m_crossings)
      {
        const ON_BrepEdge& edge = m_source.m_E[record.source_edge];
        for (int eti = 0; eti < edge.TrimCount(); ++eti)
        {
          const ON_BrepTrim& trim = *edge.Trim(eti);
          if (nullptr == TrimLineCurve(trim))
            return Fail("a trim of a split edge is not a 2d ON_LineCurve");
        }
      }
      return true;
    }

    //----------------------------------------------------------
    // Identity markers survive ON_Brep::Compact()
    //----------------------------------------------------------
    static void MarkIdentities(ON_Brep& brep)
    {
      for (int vi = 0; vi < brep.m_V.Count(); ++vi)
        brep.m_V[vi].m_vertex_user.i = vi + 1;
      for (int ei = 0; ei < brep.m_E.Count(); ++ei)
        brep.m_E[ei].m_edge_user.i = ei + 1;
      for (int ti = 0; ti < brep.m_T.Count(); ++ti)
        brep.m_T[ti].m_trim_user.i = ti + 1;
      for (int li = 0; li < brep.m_L.Count(); ++li)
        brep.m_L[li].m_loop_user.i = li + 1;
      for (int fi = 0; fi < brep.m_F.Count(); ++fi)
        brep.m_F[fi].m_face_user.i = fi + 1;
    }

    //----------------------------------------------------------
    // Split tables: vertices and sub edges
    //----------------------------------------------------------
    bool BuildSplitTables(ON_Brep& brep)
    {
      std::map<int, std::vector<const Crossing*>> by_edge;
      for (const Crossing& record : m_crossings)
        by_edge[record.source_edge].push_back(&record);

      for (auto& pair : by_edge)
      {
        const int source_edge_index = pair.first;
        const ON_BrepEdge& source_edge = m_source.m_E[source_edge_index];
        std::vector<const Crossing*>& records = pair.second;
        std::sort(records.begin(), records.end(),
          [](const Crossing* a, const Crossing* b)
          { return a->edge_normalized < b->edge_normalized; });

        EdgeSplit split;
        split.source_edge = source_edge_index;
        split.s.push_back(0.0);
        for (const Crossing* record : records)
          split.s.push_back(record->edge_normalized);
        split.s.push_back(1.0);
        split.vertices.resize(split.s.size());
        split.vertices.front() = source_edge.m_vi[0];
        split.vertices.back() = source_edge.m_vi[1];

        const ON_3dPoint edge_start =
          source_edge.PointAt(source_edge.Domain().Min());
        const ON_3dPoint edge_end =
          source_edge.PointAt(source_edge.Domain().Max());
        if (brep.m_V[split.vertices.front()].Point().DistanceTo(edge_start)
            > kOnIsoSplitBuildTolerance)
          return Fail("edge start vertex does not match its curve");
        if (brep.m_V[split.vertices.back()].Point().DistanceTo(edge_end)
            > kOnIsoSplitBuildTolerance)
          return Fail("edge end vertex does not match its curve");

        for (size_t k = 1; k + 1 < split.s.size(); ++k)
        {
          Crossing& record = const_cast<Crossing&>(*records[k - 1]);
          const ON_3dPoint surface_point =
            m_nurbs->PointAt(record.uv.x, record.uv.y);
          const ON_3dPoint edge_point = source_edge.PointAt(
            source_edge.Domain().ParameterAt(record.edge_normalized));
          const double gap = surface_point.DistanceTo(edge_point);
          if (gap > kOnIsoSplitBuildTolerance)
            return Fail("edge and surface disagree at a split point");
          ON_BrepVertex& vertex = brep.NewVertex(surface_point, gap);
          vertex.m_vertex_user.i = 0; // new vertex, no source identity
          record.result_vertex = vertex.m_vertex_index;
          split.vertices[k] = vertex.m_vertex_index;
        }

        const ON_Interval real_domain = source_edge.ProxyCurveDomain();
        const int c3i = source_edge.m_c3i;
        for (size_t k = 0; k + 1 < split.s.size(); ++k)
        {
          const ON_Interval sub_real(
            real_domain.ParameterAt(split.s[k]),
            real_domain.ParameterAt(split.s[k + 1]));
          ON_BrepEdge& edge = brep.NewEdge(
            brep.m_V[split.vertices[k]],
            brep.m_V[split.vertices[k + 1]],
            c3i);
          if (!brep.SetEdgeCurve(edge, c3i, &sub_real))
            return Fail("failed to attach a restricted edge curve");
          edge.m_tolerance = source_edge.m_tolerance;
          edge.m_edge_user.i = source_edge_index + 1;
          split.sub_edges.push_back(edge.m_edge_index);
        }
        m_edge_splits[source_edge_index] = split;
      }
      return true;
    }

    //----------------------------------------------------------
    // Replace every trim of each split original edge with the
    // same ordered batch of sub edge trims.
    //----------------------------------------------------------
    bool ReplaceSharedEdgeTrims(ON_Brep& brep)
    {
      for (auto& pair : m_edge_splits)
      {
        EdgeSplit& split = pair.second;
        const ON_BrepEdge& source_edge = m_source.m_E[pair.first];
        for (int eti = 0; eti < source_edge.TrimCount(); ++eti)
        {
          const int source_trim_index = source_edge.m_ti[eti];
          const ON_BrepTrim& source_trim = m_source.m_T[source_trim_index];
          ON_BrepTrim& working_trim = brep.m_T[source_trim_index];
          ON_BrepLoop* loop = brep.Loop(working_trim.m_li);
          if (nullptr == loop)
            return Fail("trim is not attached to a loop");

          // Record the loop position, then detach the old trim.
          int loop_position = loop->m_ti.Search(source_trim_index);
          if (loop_position < 0)
            return Fail("trim not found in its loop order");
          const ON_Interval trim_domain = source_trim.Domain();

          std::vector<int> new_trim_indices;
          for (size_t k = 0; k + 1 < split.s.size(); ++k)
          {
            const double na = source_trim.m_bRev3d
              ? 1.0 - split.s[k + 1]
              : split.s[k];
            const double nb = source_trim.m_bRev3d
              ? 1.0 - split.s[k]
              : split.s[k + 1];
            const double ta = trim_domain.ParameterAt(na);
            const double tb = trim_domain.ParameterAt(nb);

            // Fresh, correctly oriented 2d line for this sub trim.
            const ON_3dPoint pa3 = source_trim.PointAt(ta);
            const ON_3dPoint pb3 = source_trim.PointAt(tb);
            const ON_2dPoint pa(pa3.x, pa3.y);
            const ON_2dPoint pb(pb3.x, pb3.y);
            const ON_Interval this_sub(ta, tb);
            const int new_c2i =
              NewTrimLineCurve(brep, pa, pb, this_sub);

            ON_BrepEdge& sub_edge = brep.m_E[split.sub_edges[k]];
            ON_BrepTrim& sub_trim =
              brep.NewTrim(sub_edge, source_trim.m_bRev3d, *loop, new_c2i);
            sub_trim.m_tolerance[0] = source_trim.m_tolerance[0];
            sub_trim.m_tolerance[1] = source_trim.m_tolerance[1];
            sub_trim.m_trim_user.i = 0;
            new_trim_indices.push_back(sub_trim.m_trim_index);
          }

          // NewTrim appended to the end of the loop; restore order.
          DetachTrim(brep, source_trim_index);
          for (int ti : new_trim_indices)
            loop->m_ti.Remove(loop->m_ti.Search(ti));
          for (size_t k = 0; k < new_trim_indices.size(); ++k)
            loop->m_ti.Insert(
              loop_position + static_cast<int>(k),
              new_trim_indices[k]);
        }
        // The original edge is fully replaced.
        brep.m_E[pair.first].SetProxyCurve(nullptr);
        brep.m_E[pair.first].m_edge_index = -1;
      }
      return true;
    }

    //----------------------------------------------------------
    // Exact cut edges along the isoparametric curve
    //----------------------------------------------------------
    bool BuildCutGeometry(ON_Brep& brep)
    {
      std::map<double, const Crossing*> ordered;
      for (const Crossing& record : m_crossings)
        ordered.emplace(AlongCoordinate(m_dir, record.uv), &record);
      if (ordered.size() < 2)
        return Fail("cut line must cross the boundary at least twice");

      // Polygons describing the current target face material.
      std::map<int, std::vector<ON_2dPoint>> loop_polygons;
      std::map<int, ON_BrepLoop::TYPE> loop_types;
      for (int fli = 0; fli < m_face->LoopCount(); ++fli)
      {
        const ON_BrepLoop* source_loop = m_face->Loop(fli);
        // The working copy loop carries the replaced sub trims, but
        // its 2d locus is unchanged, so use source loop geometry.
        std::vector<ON_2dPoint>& polygon =
          loop_polygons[source_loop->m_loop_index];
        loop_types[source_loop->m_loop_index] = source_loop->m_type;
        for (int lti = 0; lti < source_loop->TrimCount(); ++lti)
        {
          const ON_BrepTrim& trim = *source_loop->Trim(lti);
          ON_2dPoint p0, p1;
          Trim2dEndpoints(trim, p0, p1);
          if (0 == lti)
            polygon.push_back(p0);
          polygon.push_back(p1);
        }
      }
      auto material_at = [&](double along) -> bool
      {
        ON_2dPoint sample;
        if (0 == m_dir)
          sample.Set(m_parameter, along);
        else
          sample.Set(along, m_parameter);
        bool inside_outer = false;
        for (auto& polygon_pair : loop_polygons)
        {
          const bool hit = PointInPolygon2d(sample, polygon_pair.second);
          if (ON_BrepLoop::outer == loop_types[polygon_pair.first])
          {
            if (hit)
              inside_outer = true;
          }
          else if (hit)
          {
            return false; // inside a hole
          }
        }
        return inside_outer;
      };

      const int varying_dir = 1 - m_dir;
      std::unique_ptr<ON_Curve> full_iso(
        m_nurbs->IsoCurve(varying_dir, m_parameter));
      if (!full_iso || !full_iso->IsValid())
        return Fail("failed to evaluate the exact isoparametric curve");

      std::vector<const Crossing*> chain;
      for (auto& ordered_pair : ordered)
        chain.push_back(ordered_pair.second);

      for (size_t k = 0; k + 1 < chain.size(); ++k)
      {
        const double w0 = AlongCoordinate(m_dir, chain[k]->uv);
        const double w1 = AlongCoordinate(m_dir, chain[k + 1]->uv);
        const double wm = 0.5 * (w0 + w1);
        if (!material_at(wm))
          continue; // hole opening or region outside the concave outline

        std::unique_ptr<ON_Curve> edge_curve(full_iso->DuplicateCurve());
        if (!edge_curve || !edge_curve->Trim(ON_Interval(w0, w1)))
          return Fail("failed to restrict the isoparametric cut curve");
        const int c3i = brep.AddEdgeCurve(edge_curve.release());
        if (c3i < 0)
          return Fail("failed to add the cut edge curve");

        ON_2dPoint q0, q1;
        if (0 == m_dir)
        {
          q0.Set(m_parameter, w0);
          q1.Set(m_parameter, w1);
        }
        else
        {
          q0.Set(w0, m_parameter);
          q1.Set(w1, m_parameter);
        }
        ON_LineCurve* c2 = new ON_LineCurve(q0, q1);
        c2->SetDomain(w0, w1);
        const int c2i = brep.AddTrimCurve(c2);
        if (c2i < 0)
          return Fail("failed to add the cut trim curve");

        const int v0 = chain[k]->result_vertex;
        const int v1 = chain[k + 1]->result_vertex;
        if (v0 < 0 || v1 < 0)
          return Fail("cut segment endpoint vertex is missing");
        ON_BrepEdge& edge = brep.NewEdge(
          brep.m_V[v0], brep.m_V[v1], c3i);
        edge.m_tolerance = 0.0;
        edge.m_edge_user.i = kOnIsoSplitCutEdgeMarker;
        m_cut_edges.push_back(edge.m_edge_index);

        // Forward cut trim runs w0 -> w1 and keeps its left side
        // material; the reversed trim keeps the opposite side.
        const ON_2dVector direction = q1 - q0;
        const ON_2dVector left_normal(-direction.y, direction.x);
        const ON_2dPoint left_mid =
          ON_2dPoint(0.5 * (q0.x + q1.x), 0.5 * (q0.y + q1.y))
          + 1.0e-5 * left_normal;
        const int left_side = PointSide(m_dir, m_parameter, left_mid);
        const int right_side = -left_side;

        HalfTrim forward;
        forward.start_vertex = v0;
        forward.end_vertex = v1;
        forward.edge_index = edge.m_edge_index;
        forward.this_domain = ON_Interval(w0, w1);
        forward.rev3d = false;
        forward.side = (0 != left_side) ? left_side : +1;
        forward.is_cut = true;
        forward.p0 = q0;
        forward.p1 = q1;

        HalfTrim backward;
        backward.start_vertex = v1;
        backward.end_vertex = v0;
        backward.edge_index = edge.m_edge_index;
        backward.this_domain = ON_Interval(w0, w1);
        backward.rev3d = true;
        backward.side = right_side;
        backward.is_cut = true;
        backward.p0 = q1;
        backward.p1 = q0;

        m_cut_halves.push_back(forward);
        m_cut_halves.push_back(backward);
      }
      if (m_cut_edges.empty())
        return Fail("no material was found along the cut line");
      return true;
    }

    //----------------------------------------------------------
    // Rebuild the split face into per-component faces
    //----------------------------------------------------------
    bool RebuildTargetFace(ON_Brep& brep)
    {
      std::vector<HalfTrim> halves = m_cut_halves;

      // Collect the current boundary half trims of the target face,
      // including the sub trims created in ReplaceSharedEdgeTrims.
      for (int fli = 0; fli < m_face->LoopCount(); ++fli)
      {
        const ON_BrepLoop* source_loop = m_face->Loop(fli);
        ON_BrepLoop& working_loop = brep.m_L[source_loop->m_loop_index];
        for (int lti = 0; lti < working_loop.TrimCount(); ++lti)
        {
          const ON_BrepTrim& trim =
            brep.m_T[working_loop.m_ti[lti]];
          ON_2dPoint p0, p1;
          if (!Trim2dEndpoints(trim, p0, p1))
            return Fail("unable to evaluate a rebuilt trim");
          const ON_2dPoint mid(0.5 * (p0.x + p1.x), 0.5 * (p0.y + p1.y));
          const int side = PointSide(m_dir, m_parameter, mid);
          if (0 == side)
            return Fail("boundary piece lies on the cut line");
          HalfTrim half;
          half.start_vertex = trim.m_vi[0];
          half.end_vertex = trim.m_vi[1];
          half.edge_index = trim.m_ei;
          half.this_domain = trim.Domain();
          half.rev3d = trim.m_bRev3d;
          half.side = side;
          half.is_cut = false;
          half.p0 = p0;
          half.p1 = p1;
          halves.push_back(half);
        }
      }

      // Outgoing half trims at every vertex.
      std::map<int, std::vector<size_t>> outgoing;
      for (size_t h = 0; h < halves.size(); ++h)
        outgoing[halves[h].start_vertex].push_back(h);

      auto angle_of = [&](const HalfTrim& h) -> double
      {
        const ON_2dVector d = h.p1 - h.p0;
        double angle = std::atan2(d.y, d.x);
        if (angle < 0.0)
          angle += 2.0 * ON_PI;
        return angle;
      };

      // Walk minimal planar loops: at each vertex take the outgoing
      // half trim immediately clockwise from the reversed arrival.
      std::vector<bool> used(halves.size(), false);
      struct Cycle
      {
        int side = 0;
        std::vector<size_t> halves;
        std::vector<ON_2dPoint> polygon;
      };
      std::vector<Cycle> cycles;

      for (size_t first = 0; first < halves.size(); ++first)
      {
        if (used[first])
          continue;
        Cycle cycle;
        cycle.side = halves[first].side;
        size_t current = first;
        int guard = 0;
        const int max_steps = static_cast<int>(halves.size()) + 1;
        while (!used[current])
        {
          if (++guard > max_steps)
            return Fail("loop assembly did not close");
          const HalfTrim& half = halves[current];
          if (half.side != cycle.side)
            return Fail("assembled loop crosses the cut line");
          used[current] = true;
          cycle.halves.push_back(current);
          cycle.polygon.push_back(half.p0);

          const double reverse_angle =
            std::fmod(angle_of(half) + ON_PI, 2.0 * ON_PI);
          const std::vector<size_t>& candidates =
            outgoing[half.end_vertex];
          size_t next = ~static_cast<size_t>(0);
          double best_gap = 1.0e300;
          for (size_t candidate : candidates)
          {
            if (used[candidate])
              continue;
            // A face loop never crosses the cut: every half trim in a
            // cycle must bound material on the same side.
            if (halves[candidate].side != cycle.side)
              continue;
            const double candidate_angle = angle_of(halves[candidate]);
            double gap = reverse_angle - candidate_angle;
            if (gap < 0.0)
              gap += 2.0 * ON_PI;
            if (gap < best_gap)
            {
              best_gap = gap;
              next = candidate;
            }
          }
          if (~next == 0)
          {
            if (half.end_vertex != halves[first].start_vertex)
              return Fail("loop assembly reached a dead end");
            break;
          }
          current = next;
        }
        if (halves[cycle.halves.back()].end_vertex
            != halves[cycle.halves.front()].start_vertex)
          return Fail("assembled loop is not closed");
        cycles.push_back(cycle);
      }

      // Detach and retire every current trim, loop and the old face.
      std::vector<int> old_loop_indices;
      for (int fli = 0; fli < m_face->LoopCount(); ++fli)
        old_loop_indices.push_back(m_face->Loop(fli)->m_loop_index);
      for (int li : old_loop_indices)
      {
        ON_BrepLoop& loop = brep.m_L[li];
        while (loop.m_ti.Count() > 0)
          DetachTrim(brep, loop.m_ti[0]);
        loop.m_loop_index = -1;
        loop.m_fi = -1;
      }
      ON_BrepFace& old_face = brep.m_F[m_face_index];
      old_face.m_li.Empty();
      old_face.m_face_index = -1;

      // Outer cycles seed new faces; inner cycles attach by containment.
      struct LoopPlan
      {
        Cycle* cycle;
        bool is_outer;
        int face_number = -1;
      };
      std::vector<LoopPlan> plans;
      for (Cycle& cycle : cycles)
        plans.push_back({&cycle, PolygonSignedArea(cycle.polygon) > 0.0, -1});

      int new_face_number = 0;
      for (LoopPlan& outer_plan : plans)
      {
        if (!outer_plan.is_outer)
          continue;
        ON_BrepFace& face = brep.NewFace(m_face->m_si);
        face.m_bRev = m_face->m_bRev;
        face.m_face_user.i = m_face_index + 1;
        outer_plan.face_number = new_face_number++;
        m_changed_faces.push_back(m_face_index);

        ON_BrepLoop& outer_loop =
          brep.NewLoop(ON_BrepLoop::outer, face);
        for (size_t h : outer_plan.cycle->halves)
        {
          const HalfTrim& half = halves[h];
          ON_BrepEdge& edge = brep.m_E[half.edge_index];
          ON_BrepTrim& trim =
            brep.NewTrim(edge, half.rev3d, outer_loop, -1);
          ConfigureTrim(brep, trim, half);
        }

        for (LoopPlan& inner_plan : plans)
        {
          if (inner_plan.is_outer)
            continue;
          if (inner_plan.cycle->side != outer_plan.cycle->side)
            continue;
          if (!PointInPolygon2d(
                inner_plan.cycle->polygon.front(),
                outer_plan.cycle->polygon))
            continue;
          ON_BrepLoop& inner_loop =
            brep.NewLoop(ON_BrepLoop::inner, face);
          for (size_t h : inner_plan.cycle->halves)
          {
            const HalfTrim& half = halves[h];
            ON_BrepEdge& edge = brep.m_E[half.edge_index];
            ON_BrepTrim& trim =
              brep.NewTrim(edge, half.rev3d, inner_loop, -1);
            ConfigureTrim(brep, trim, half);
          }
        }
      }
      if (0 == new_face_number)
        return Fail("no material faces were produced");

      // Neighbor faces that share a split edge also changed topology.
      for (const auto& split_pair : m_edge_splits)
      {
        const ON_BrepEdge& source_edge = m_source.m_E[split_pair.first];
        for (int eti = 0; eti < source_edge.TrimCount(); ++eti)
        {
          const ON_BrepTrim& trim = *source_edge.Trim(eti);
          const int neighbor_face = brep.m_L[trim.m_li].m_fi;
          if (neighbor_face >= 0 && neighbor_face != m_face_index)
            m_changed_faces.push_back(neighbor_face);
          // Target face loops were detached above; skip stale entries.
        }
      }
      return true;
    }

    //----------------------------------------------------------
    // Tolerances.  The public ON_Brep setters leave edge and
    // vertex tolerances unset in openNURBS, so they are measured
    // here from the actual edge/trim/surface relationships.
    //----------------------------------------------------------
    void ComputeTolerances(ON_Brep& brep)
    {
      // Trim tolerances from consecutive 2d endpoint agreement.
      for (int li = 0; li < brep.m_L.Count(); ++li)
      {
        ON_BrepLoop& loop = brep.m_L[li];
        const int count = loop.TrimCount();
        for (int lti = 0; lti < count; ++lti)
        {
          ON_BrepTrim& trim = brep.m_T[loop.m_ti[lti]];
          const ON_BrepTrim& next =
            brep.m_T[loop.m_ti[(lti + 1) % count]];
          const ON_3dPoint this_end = trim.PointAtEnd();
          const ON_3dPoint next_start = next.PointAtStart();
          double dx = std::fabs(this_end.x - next_start.x);
          double dy = std::fabs(this_end.y - next_start.y);
          if (dx <= ON_ZERO_TOLERANCE) dx = 0.0;
          if (dy <= ON_ZERO_TOLERANCE) dy = 0.0;
          trim.m_tolerance[0] = 0.0;
          trim.m_tolerance[1] = 1.001 * (dx > dy ? dx : dy);
        }
      }

      // Edge tolerances from the maximum edge-curve to surface
      // distance measured along every attached trim.
      for (int ei = 0; ei < brep.m_E.Count(); ++ei)
      {
        ON_BrepEdge& edge = brep.m_E[ei];
        double worst = 0.0;
        for (int eti = 0; eti < edge.TrimCount(); ++eti)
        {
          const ON_BrepTrim& trim = brep.m_T[edge.m_ti[eti]];
          const ON_BrepFace* face = trim.Face();
          if (nullptr == face)
            continue;
          for (int sample = 0; sample <= 16; ++sample)
          {
            const double n = sample / 16.0;
            const ON_3dPoint uv =
              trim.PointAt(trim.Domain().ParameterAt(n));
            const ON_3dPoint surface_point =
              face->PointAt(uv.x, uv.y);
            const double edge_n =
              trim.m_bRev3d ? 1.0 - n : n;
            const ON_3dPoint edge_point =
              edge.PointAt(edge.Domain().ParameterAt(edge_n));
            worst = std::fmax(worst,
              surface_point.DistanceTo(edge_point));
          }
        }
        edge.m_tolerance = worst;
      }

      // Vertex tolerances from the incident edge curve endpoints.
      for (int vi = 0; vi < brep.m_V.Count(); ++vi)
      {
        ON_BrepVertex& vertex = brep.m_V[vi];
        double worst = 0.0;
        for (int vei = 0; vei < vertex.m_ei.Count(); ++vei)
        {
          const ON_BrepEdge& edge = brep.m_E[vertex.m_ei[vei]];
          if (edge.m_vi[0] == vi)
          {
            worst = std::fmax(worst,
              vertex.Point().DistanceTo(
                edge.PointAt(edge.Domain().Min())));
          }
          if (edge.m_vi[1] == vi)
          {
            worst = std::fmax(worst,
              vertex.Point().DistanceTo(
                edge.PointAt(edge.Domain().Max())));
          }
        }
        vertex.m_tolerance = worst;
      }
    }

    //----------------------------------------------------------
    // Compact, validate and map
    //----------------------------------------------------------
    bool Finalize(ON_Brep& brep)
    {
      if (!brep.Compact())
        return Fail("Compact() failed on the rebuilt brep");

      ComputeTolerances(brep);
      brep.SetTrimIsoFlags();
      brep.SetTrimTypeFlags(false);
      brep.SetTrimBoundingBoxes(false);
      brep.ClearBoundingBox();

      std::sort(m_changed_faces.begin(), m_changed_faces.end());
      m_changed_faces.erase(
        std::unique(m_changed_faces.begin(), m_changed_faces.end()),
        m_changed_faces.end());
      for (int fi = 0; fi < brep.m_F.Count(); ++fi)
      {
        ON_BrepFace& face = brep.m_F[fi];
        const int source_face = face.m_face_user.i - 1;
        const bool changed =
          std::binary_search(m_changed_faces.begin(),
                             m_changed_faces.end(),
                             source_face);
        if (changed)
        {
          face.DestroyMesh(ON::any_mesh);
          face.DestroyRuntimeCache();
        }
      }
      for (int ei = 0; ei < brep.m_E.Count(); ++ei)
        brep.m_E[ei].UnsetPlineEdgeParameters();

      if (!brep.IsValid())
        return Fail("rebuilt brep failed validation");
      return BuildMap(brep);
    }

    bool BuildMap(ON_Brep& brep)
    {
      m_map.face_images.assign(m_source.m_F.Count(), {});
      m_map.edge_images.assign(m_source.m_E.Count(), {});
      m_map.cut_edges.clear();

      for (int fi = 0; fi < brep.m_F.Count(); ++fi)
      {
        const int source_face = brep.m_F[fi].m_face_user.i - 1;
        if (source_face < 0 || source_face >= m_source.m_F.Count())
          return Fail("internal error: unmapped result face");
        m_map.face_images[source_face].push_back(fi);
        brep.m_F[fi].m_face_user.i = 0;
      }

      // Sub edges carry their source edge identity; compact preserves
      // their creation order, which follows increasing edge parameter.
      std::vector<int> partitioned_edges;
      for (int ei = 0; ei < brep.m_E.Count(); ++ei)
      {
        const int code = brep.m_E[ei].m_edge_user.i;
        if (kOnIsoSplitCutEdgeMarker == code)
        {
          m_map.cut_edges.push_back(ei);
          brep.m_E[ei].m_edge_user.i = 0;
          continue;
        }
        if (code <= 0)
          return Fail("internal error: unmapped result edge");
        const int source_edge = code - 1;
        m_map.edge_images[source_edge].push_back(ei);
        partitioned_edges.push_back(ei);
        brep.m_E[ei].m_edge_user.i = 0;
      }
      for (int ei = 0; ei < m_source.m_E.Count(); ++ei)
      {
        if (m_map.edge_images[ei].empty())
          return Fail("internal error: a source edge has no image");
      }
      for (int fi = 0; fi < m_source.m_F.Count(); ++fi)
      {
        if (m_map.face_images[fi].empty())
          return Fail("internal error: a source face has no image");
      }

      // The non-cut edges must partition the result edge set exactly once.
      std::sort(partitioned_edges.begin(), partitioned_edges.end());
      const int expected_noncut =
        brep.m_E.Count() - static_cast<int>(m_map.cut_edges.size());
      if (static_cast<int>(partitioned_edges.size()) != expected_noncut
          || std::adjacent_find(partitioned_edges.begin(),
                                partitioned_edges.end())
             != partitioned_edges.end())
        return Fail("internal error: edge mapping is not a partition");

      // Every cut edge has exactly two opposite trims on distinct faces.
      for (int ei : m_map.cut_edges)
      {
        const ON_BrepEdge& edge = brep.m_E[ei];
        if (2 != edge.TrimCount())
          return Fail("cut edge is not shared by exactly two trims");
        const ON_BrepTrim& t0 = brep.m_T[edge.m_ti[0]];
        const ON_BrepTrim& t1 = brep.m_T[edge.m_ti[1]];
        if (t0.m_bRev3d == t1.m_bRev3d
            || brep.m_L[t0.m_li].m_fi == brep.m_L[t1.m_li].m_fi)
          return Fail("cut edge trims are not opposing face boundaries");
      }
      std::sort(m_map.cut_edges.begin(), m_map.cut_edges.end());
      return true;
    }
  };
}

//------------------------------------------------------------
// Public entry point
//------------------------------------------------------------

bool ON_SplitBrepFaceIso(
  const ON_Brep& source,
  int face,
  int dir,
  double parameter,
  ON_Brep& result,
  ON_IsoSplitMap& map,
  ON_TextLog* log
  )
{
  if (&result == &source)
  {
    Report(log, "result cannot alias source");
    return false;
  }

  ON_Brep working;
  ON_IsoSplitMap working_map;
  IsoSplitBuilder builder(
    source, face, dir, parameter, working_map, log);
  if (!builder.Run(working))
    return false;

  result = working;
  map = working_map;
  return true;
}

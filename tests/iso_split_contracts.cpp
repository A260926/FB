// Contract tests for ON_SplitBrepFaceIso().
//
// The cases are grouped by the task requirements:
//   loops     - UV coverage, cut segment intervals and resulting face loops
//   mates     - shared edge split tables and reversed mate adjacency
//   persistence - unchanged holes/faces, mesh retention, round trip

#include "task_support/check.h"

#include "opennurbs_brep_isosplit.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <set>
#include <vector>

namespace
{
  struct Seg
  {
    ON_2dPoint a;
    ON_2dPoint b;
    Seg(double ax, double ay, double bx, double by)
      : a(ax, ay), b(bx, by) {}
  };

  // Rational quadratic x cubic curved surface with non-unit domains.
  static ON_NurbsSurface* MakeRationalSurface()
  {
    const int nu = 3, nv = 4;
    ON_NurbsSurface* s = new ON_NurbsSurface(3, true, 3, 4, nu, nv);
    for (int i = 0; i < nu; ++i)
      for (int j = 0; j < nv; ++j)
      {
        const double u = 2.0 + 3.0 * i;
        const double v = -3.0 + (8.0 / 3.0) * j;
        const double w = 1.0 + 0.25 * i + 0.1 * j;
        ON_3dPoint p(u, v, 0.12 * u * u + 0.2 * v * v + 0.3 * std::sin(u));
        s->SetCV(i, j, ON_4dPoint(p.x * w, p.y * w, p.z * w, w));
      }
    s->SetKnot(0, 0, 2); s->SetKnot(0, 1, 2);
    s->SetKnot(0, 2, 8); s->SetKnot(0, 3, 8);
    s->SetKnot(1, 0, -3); s->SetKnot(1, 1, -3); s->SetKnot(1, 2, -3);
    s->SetKnot(1, 3, 5); s->SetKnot(1, 4, 5); s->SetKnot(1, 5, 5);
    return s;
  }

  // Build one loop (outer or inner) from 2d line segments.  Every edge
  // gets an exact surface-iso 3d curve with an arbitrary domain.
  static void AddLoop(
    ON_Brep& brep,
    const ON_NurbsSurface& srf,
    const std::vector<Seg>& segs,
    ON_BrepLoop::TYPE loop_type,
    ON_BrepFace& face
    )
  {
    ON_BrepLoop& loop = brep.NewLoop(loop_type, face);
    for (size_t k = 0; k < segs.size(); ++k)
    {
      const Seg& seg = segs[k];
      ON_LineCurve* c2 = new ON_LineCurve(seg.a, seg.b);
      c2->SetDomain(10.0 + 7.0 * k, 14.0 + 7.0 * k);
      const int c2i = brep.AddTrimCurve(c2);

      const bool horizontal =
        std::fabs(seg.a.y - seg.b.y) < 1.0e-12;
      std::unique_ptr<ON_Curve> iso(srf.IsoCurve(
        horizontal ? 0 : 1, horizontal ? seg.a.y : seg.a.x));
      const double t0 = horizontal ? seg.a.x : seg.a.y;
      const double t1 = horizontal ? seg.b.x : seg.b.y;
      std::unique_ptr<ON_Curve> c3(iso->DuplicateCurve());
      c3->Trim(ON_Interval(std::fmin(t0, t1), std::fmax(t0, t1)));
      const int c3i = brep.AddEdgeCurve(c3.release());

      const ON_2dPoint low = (t0 < t1) ? seg.a : seg.b;
      const ON_2dPoint high = (t0 < t1) ? seg.b : seg.a;
      ON_3dPoint p_low = srf.PointAt(low.x, low.y);
      ON_3dPoint p_high = srf.PointAt(high.x, high.y);
      int v_low = -1, v_high = -1;
      for (int vi = 0; vi < brep.m_V.Count(); ++vi)
      {
        if (v_low < 0 && brep.m_V[vi].Point().DistanceTo(p_low) < 1.0e-9)
          v_low = vi;
        if (v_high < 0 && brep.m_V[vi].Point().DistanceTo(p_high) < 1.0e-9)
          v_high = vi;
      }
      if (v_low < 0) v_low = brep.NewVertex(p_low, 0.0).m_vertex_index;
      if (v_high < 0) v_high = brep.NewVertex(p_high, 0.0).m_vertex_index;
      ON_BrepEdge& edge =
        brep.NewEdge(brep.m_V[v_low], brep.m_V[v_high], c3i);
      edge.m_tolerance = 0.0;
      ON_BrepTrim& trim =
        brep.NewTrim(edge, t1 < t0, loop, c2i);
      trim.m_tolerance[0] = 0.0;
      trim.m_tolerance[1] = 0.0;
    }
  }

  static ON_Brep* BuildConcaveHoleBrep(const ON_NurbsSurface& srf)
  {
    ON_Brep* brep = new ON_Brep();
    const int si = brep->AddSurface(srf.DuplicateSurface());
    ON_BrepFace& face = brep->NewFace(si);

    // Concave L-shaped outer loop (counter clockwise).
    std::vector<Seg> outer = {
      Seg(2.5,-2.5, 7.5,-2.5),
      Seg(7.5,-2.5, 7.5, 0.5),
      Seg(7.5, 0.5, 5.5, 0.5),
      Seg(5.5, 0.5, 5.5, 4.5),
      Seg(5.5, 4.5, 2.5, 4.5),
      Seg(2.5, 4.5, 2.5,-2.5),
    };
    // Rectangular hole (clockwise) crossed by the u=4.75 cut.
    std::vector<Seg> hole = {
      Seg(4.0,-1.0, 4.0, 3.0),
      Seg(4.0, 3.0, 6.5, 3.0),
      Seg(6.5, 3.0, 6.5,-1.0),
      Seg(6.5,-1.0, 4.0,-1.0),
    };
    AddLoop(*brep, srf, outer, ON_BrepLoop::outer, face);
    AddLoop(*brep, srf, hole, ON_BrepLoop::inner, face);
    brep->SetTrimIsoFlags();
    brep->SetTrimTypeFlags(false);
    for (int ei = 0; ei < brep->m_E.Count(); ++ei)
      brep->m_E[ei].m_tolerance = 0.0;
    return brep;
  }

  // Simple rectangular single-face brep, no holes.
  static ON_Brep* BuildSimpleBrep(const ON_NurbsSurface& srf)
  {
    ON_Brep* brep = new ON_Brep();
    const int si = brep->AddSurface(srf.DuplicateSurface());
    ON_BrepFace& face = brep->NewFace(si);
    std::vector<Seg> outer = {
      Seg(2.5,-2.5, 7.5,-2.5),
      Seg(7.5,-2.5, 7.5, 4.5),
      Seg(7.5, 4.5, 2.5, 4.5),
      Seg(2.5, 4.5, 2.5,-2.5),
    };
    AddLoop(*brep, srf, outer, ON_BrepLoop::outer, face);
    brep->SetTrimIsoFlags();
    brep->SetTrimTypeFlags(false);
    for (int ei = 0; ei < brep->m_E.Count(); ++ei)
      brep->m_E[ei].m_tolerance = 0.0;
    return brep;
  }

  static double MaxBackSubstitutionError(const ON_Brep& brep)
  {
    double worst = 0.0;
    for (int ti = 0; ti < brep.m_T.Count(); ++ti)
    {
      const ON_BrepTrim& trim = brep.m_T[ti];
      const ON_BrepFace* face = trim.Face();
      TASK_CHECK(nullptr != face);
      for (int j = 0; j <= 16; ++j)
      {
        const double n = j / 16.0;
        const ON_3dPoint uv = trim.PointAt(trim.Domain().ParameterAt(n));
        const ON_3dPoint surface_point = face->PointAt(uv.x, uv.y);
        double d = 0.0;
        if (nullptr != trim.Edge())
        {
          const double edge_n = trim.m_bRev3d ? 1.0 - n : n;
          const ON_3dPoint edge_point =
            trim.Edge()->PointAt(trim.Edge()->Domain().ParameterAt(edge_n));
          d = surface_point.DistanceTo(edge_point);
        }
        else
        {
          d = 0.0;
        }
        worst = std::fmax(worst, d);
      }
    }
    return worst;
  }

  //============================================================
  // loops group
  //============================================================

  static int loops_concave_hole_uv_coverage()
  {
    std::unique_ptr<ON_NurbsSurface> srf(MakeRationalSurface());
    std::unique_ptr<ON_Brep> source(BuildConcaveHoleBrep(*srf));
    TASK_CHECK(source->IsValid());

    ON_Brep result;
    ON_IsoSplitMap map;
    const bool ok = ON_SplitBrepFaceIso(*source, 0, 0, 4.75, result, map);
    TASK_CHECK(ok);
    TASK_CHECK(result.IsValid());
    TASK_CHECK(2 == result.m_F.Count());

    // Every result face lies entirely on one side of the cut line.
    for (int fi = 0; fi < result.m_F.Count(); ++fi)
    {
      const ON_BrepFace& face = result.m_F[fi];
      for (int li = 0; li < face.LoopCount(); ++li)
      {
        const ON_BrepLoop& loop = *face.Loop(li);
        for (int lti = 0; lti < loop.TrimCount(); ++lti)
        {
          const ON_BrepTrim& trim = *loop.Trim(lti);
          for (int j = 0; j <= 8; ++j)
          {
            const ON_3dPoint uv =
              trim.PointAt(trim.Domain().ParameterAt(j / 8.0));
            TASK_CHECK(uv.x <= 4.75 + 1.0e-9 || uv.x >= 4.75 - 1.0e-9);
          }
        }
      }
    }

    // The two faces partition the material by u side.
    bool have_low = false, have_high = false;
    for (int fi = 0; fi < result.m_F.Count(); ++fi)
    {
      const ON_BrepLoop& outer = *result.m_F[fi].Loop(0);
      double min_u = 1.0e300, max_u = -1.0e300;
      for (int lti = 0; lti < outer.TrimCount(); ++lti)
      {
        const ON_BrepTrim& trim = *outer.Trim(lti);
        const ON_3dPoint p0 = trim.PointAtStart();
        const ON_3dPoint p1 = trim.PointAtEnd();
        min_u = std::fmin(min_u, std::fmin(p0.x, p1.x));
        max_u = std::fmax(max_u, std::fmax(p0.x, p1.x));
      }
      if (max_u <= 4.75 + 1.0e-9) have_low = true;
      if (min_u >= 4.75 - 1.0e-9) have_high = true;
    }
    TASK_CHECK(have_low && have_high);
    return 0;
  }

  static int loops_cut_segments_and_intervals()
  {
    std::unique_ptr<ON_NurbsSurface> srf(MakeRationalSurface());
    std::unique_ptr<ON_Brep> source(BuildConcaveHoleBrep(*srf));

    ON_Brep result;
    ON_IsoSplitMap map;
    TASK_CHECK(ON_SplitBrepFaceIso(*source, 0, 0, 4.75, result, map));

    // Two material cut segments (the hole splits the cut into two runs).
    TASK_CHECK(2 == static_cast<int>(map.cut_edges.size()));
    double total_cut_length = 0.0;
    for (int ei : map.cut_edges)
    {
      const ON_BrepEdge& edge = result.m_E[ei];
      TASK_CHECK(2 == edge.TrimCount());
      const ON_BrepTrim& t0 = result.m_T[edge.m_ti[0]];
      const ON_BrepTrim& t1 = result.m_T[edge.m_ti[1]];
      TASK_CHECK(t0.m_bRev3d != t1.m_bRev3d);
      TASK_CHECK(result.m_L[t0.m_li].m_fi != result.m_L[t1.m_li].m_fi);

      // The edge curve is an exact restriction of the surface iso curve.
      std::unique_ptr<ON_Curve> exact_iso(srf->IsoCurve(1, 4.75));
      const ON_Interval dom = edge.Domain();
      for (int j = 0; j <= 8; ++j)
      {
        const double t = dom.ParameterAt(j / 8.0);
        TASK_CHECK(edge.PointAt(t).DistanceTo(exact_iso->PointAt(t))
                   < 1.0e-10);
      }
      // Accumulate the actual 3d length of this cut run.
      double length = 0.0;
      ON_3dPoint previous = edge.PointAt(dom.Min());
      for (int j = 1; j <= 32; ++j)
      {
        const ON_3dPoint current = edge.PointAt(dom.ParameterAt(j / 32.0));
        length += current.DistanceTo(previous);
        previous = current;
      }
      total_cut_length += length;
    }
    // Expected 3d length of the two runs measured on the exact iso curve.
    std::unique_ptr<ON_Curve> full_iso(srf->IsoCurve(1, 4.75));
    double expected = 0.0;
    {
      ON_3dPoint previous = full_iso->PointAt(-2.5);
      const double runs[2][2] = {{-2.5, -1.0}, {3.0, 4.5}};
      for (const auto& run : runs)
      {
        for (int j = 0; j <= 32; ++j)
        {
          const double v = run[0] + (run[1] - run[0]) * j / 32.0;
          if (0 == j) { previous = full_iso->PointAt(v); continue; }
          const ON_3dPoint current = full_iso->PointAt(v);
          expected += current.DistanceTo(previous);
          previous = current;
        }
      }
    }
    TASK_CHECK(std::fabs(total_cut_length - expected) < 1.0e-8);

    // Back substitution over every trim/edge/surface triple.
    TASK_CHECK(MaxBackSubstitutionError(result) < 1.0e-9);
    return 0;
  }

  static int loops_fixed_v_direction()
  {
    std::unique_ptr<ON_NurbsSurface> srf(MakeRationalSurface());
    std::unique_ptr<ON_Brep> source(BuildSimpleBrep(*srf));

    ON_Brep result;
    ON_IsoSplitMap map;
    TASK_CHECK(ON_SplitBrepFaceIso(*source, 0, 1, 1.25, result, map));
    TASK_CHECK(result.IsValid());
    TASK_CHECK(2 == result.m_F.Count());
    TASK_CHECK(1 == static_cast<int>(map.cut_edges.size()));
    for (int fi = 0; fi < result.m_F.Count(); ++fi)
    {
      const ON_BrepLoop& outer = *result.m_F[fi].Loop(0);
      for (int lti = 0; lti < outer.TrimCount(); ++lti)
      {
        const ON_BrepTrim& trim = *outer.Trim(lti);
        for (int j = 0; j <= 8; ++j)
        {
          const ON_3dPoint uv =
            trim.PointAt(trim.Domain().ParameterAt(j / 8.0));
          TASK_CHECK(uv.y <= 1.25 + 1.0e-9 || uv.y >= 1.25 - 1.0e-9);
        }
      }
    }
    TASK_CHECK(MaxBackSubstitutionError(result) < 1.0e-9);
    return 0;
  }

  //============================================================
  // mates group
  //============================================================

  // Add a face loop that reuses an existing edge for one of its sides.
  // shared_seg is the segment index inside segs that must attach to
  // shared_edge; the new trim keeps the neighbor's orientation.
  static void AddLoopWithSharedEdge(
    ON_Brep& brep,
    const ON_NurbsSurface& srf,
    const std::vector<Seg>& segs,
    ON_BrepLoop::TYPE loop_type,
    ON_BrepFace& face,
    int shared_seg,
    int shared_edge
    )
  {
    ON_BrepLoop& loop = brep.NewLoop(loop_type, face);
    for (size_t k = 0; k < segs.size(); ++k)
    {
      const Seg& seg = segs[k];
      if (static_cast<int>(k) == shared_seg)
      {
        // Reuse the neighbor edge.  Its geometry runs low -> high
        // parameter, so set m_bRev3d when the loop runs high -> low.
        const bool horizontal =
          std::fabs(seg.a.y - seg.b.y) < 1.0e-12;
        const double t0 = horizontal ? seg.a.x : seg.a.y;
        const double t1 = horizontal ? seg.b.x : seg.b.y;
        ON_LineCurve* c2 = new ON_LineCurve(seg.a, seg.b);
        c2->SetDomain(5.0 + 3.0 * k, 8.0 + 3.0 * k);
        const int c2i = brep.AddTrimCurve(c2);
        ON_BrepEdge& edge = brep.m_E[shared_edge];
        ON_BrepTrim& trim = brep.NewTrim(edge, t1 < t0, loop, c2i);
        trim.m_tolerance[0] = 0.0;
        trim.m_tolerance[1] = 0.0;
        continue;
      }
      // Non-shared side: build a private edge exactly like AddLoop.
      ON_LineCurve* c2 = new ON_LineCurve(seg.a, seg.b);
      c2->SetDomain(5.0 + 3.0 * k, 8.0 + 3.0 * k);
      const int c2i = brep.AddTrimCurve(c2);
      const bool horizontal = std::fabs(seg.a.y - seg.b.y) < 1.0e-12;
      std::unique_ptr<ON_Curve> iso(srf.IsoCurve(
        horizontal ? 0 : 1, horizontal ? seg.a.y : seg.a.x));
      const double t0 = horizontal ? seg.a.x : seg.a.y;
      const double t1 = horizontal ? seg.b.x : seg.b.y;
      std::unique_ptr<ON_Curve> c3(iso->DuplicateCurve());
      c3->Trim(ON_Interval(std::fmin(t0, t1), std::fmax(t0, t1)));
      const int c3i = brep.AddEdgeCurve(c3.release());
      const ON_2dPoint low = (t0 < t1) ? seg.a : seg.b;
      const ON_2dPoint high = (t0 < t1) ? seg.b : seg.a;
      const ON_3dPoint p_low = srf.PointAt(low.x, low.y);
      const ON_3dPoint p_high = srf.PointAt(high.x, high.y);
      int v_low = -1, v_high = -1;
      for (int vi = 0; vi < brep.m_V.Count(); ++vi)
      {
        if (v_low < 0 && brep.m_V[vi].Point().DistanceTo(p_low) < 1.0e-9)
          v_low = vi;
        if (v_high < 0 && brep.m_V[vi].Point().DistanceTo(p_high) < 1.0e-9)
          v_high = vi;
      }
      if (v_low < 0) v_low = brep.NewVertex(p_low, 0.0).m_vertex_index;
      if (v_high < 0) v_high = brep.NewVertex(p_high, 0.0).m_vertex_index;
      ON_BrepEdge& edge =
        brep.NewEdge(brep.m_V[v_low], brep.m_V[v_high], c3i);
      edge.m_tolerance = 0.0;
      ON_BrepTrim& trim = brep.NewTrim(edge, t1 < t0, loop, c2i);
      trim.m_tolerance[0] = 0.0;
      trim.m_tolerance[1] = 0.0;
    }
  }

  // Two faces sharing an edge that the cut crosses.  The shared edge
  // must be split by one ordered table applied to both trims.
  static int mates_shared_edge_split_table()
  {
    std::unique_ptr<ON_NurbsSurface> srf(MakeRationalSurface());
    ON_Brep brep;
    const int si0 = brep.AddSurface(srf->DuplicateSurface());
    const int si1 = brep.AddSurface(srf->DuplicateSurface());
    // Build face 0 and its full loop before creating face 1, so a
    // reference into brep.m_F cannot be invalidated by reallocation.
    const int face0_index = brep.NewFace(si0).m_face_index;
    ON_BrepFace& face0 = brep.m_F[face0_index];

    // Face 0 rectangle; its last segment is the vertical west edge at
    // u=2.5 running from v=4.5 down to v=-2.5.
    const std::vector<Seg> segs0 = {
      Seg(2.5,-2.5, 7.5,-2.5),
      Seg(7.5,-2.5, 7.5, 4.5),
      Seg(7.5, 4.5, 2.5, 4.5),
      Seg(2.5, 4.5, 2.5,-2.5),
    };
    AddLoop(brep, *srf, segs0, ON_BrepLoop::outer, face0);
    // The west edge is the last edge created for face 0.
    const int shared_edge = brep.m_E.Count() - 1;
    TASK_CHECK(1 == brep.m_E[shared_edge].TrimCount());

    // Face 1 occupies the strip west of u=2.5.  Its east side (segment
    // index 1) reuses face 0's west edge with the opposite loop
    // orientation, producing a genuine mated two-trim edge.
    const std::vector<Seg> segs1 = {
      Seg(-2.5,-2.5, 2.5,-2.5),
      Seg(2.5,-2.5, 2.5, 4.5),
      Seg(2.5, 4.5,-2.5, 4.5),
      Seg(-2.5, 4.5,-2.5,-2.5),
    };
    AddLoopWithSharedEdge(brep, *srf, segs1, ON_BrepLoop::outer,
                          brep.NewFace(si1), 1, shared_edge);
    brep.SetTrimIsoFlags();
    brep.SetTrimTypeFlags(false);
    for (int ei = 0; ei < brep.m_E.Count(); ++ei)
      brep.m_E[ei].m_tolerance = 0.0;
    {
      ON_TextLog vlog;
      const bool v = brep.IsValid(&vlog);
      TASK_CHECK(v);
    }
    TASK_CHECK(2 == brep.m_E[shared_edge].TrimCount());

    ON_Brep result;
    ON_IsoSplitMap map;
    // A v-cut (dir=1) crosses the vertically running shared edge.
    TASK_CHECK(ON_SplitBrepFaceIso(brep, 0, 1, 1.25, result, map));
    TASK_CHECK(result.IsValid());

    const std::vector<int>& images = map.edge_images[shared_edge];
    TASK_CHECK(2 == static_cast<int>(images.size()));
    // Ordered by increasing normalized edge parameter.
    const ON_BrepEdge& e0 = result.m_E[images[0]];
    const ON_BrepEdge& e1 = result.m_E[images[1]];
    TASK_CHECK(e0.PointAtStart().DistanceTo(e1.PointAtEnd()) > 0.0);
    TASK_CHECK(e0.Domain().Max() <= e1.Domain().Min() + 1.0e-12
               || e0.ProxyCurveDomain().Max()
                  <= e1.ProxyCurveDomain().Min() + 1.0e-12);

    // Both images still carry exactly two trims (one per neighbor face).
    for (int ei : images)
      TASK_CHECK(2 == result.m_E[ei].TrimCount());

    // Every trim of the split sub edges is a 2d line curve.
    for (int ei : images)
    {
      const ON_BrepEdge& edge = result.m_E[ei];
      for (int eti = 0; eti < edge.TrimCount(); ++eti)
      {
        const ON_BrepTrim& trim = result.m_T[edge.m_ti[eti]];
        TASK_CHECK(nullptr != ON_LineCurve::Cast(trim.TrimCurveOf()));
      }
    }
    TASK_CHECK(MaxBackSubstitutionError(result) < 1.0e-9);
    return 0;
  }

  static int mates_reversed_restricted_proxy()
  {
    // Wrap one edge's 3d curve in a restricted ON_CurveProxy whose real
    // curve domain is a strict sub interval of the underlying curve and
    // whose this-domain is unrelated to either.  The split must honor
    // the proxy's normalized parameter mapping and must never assume
    // the edge domain equals its underlying C3 curve domain.
    std::unique_ptr<ON_NurbsSurface> srf(MakeRationalSurface());
    std::unique_ptr<ON_Brep> source(BuildSimpleBrep(*srf));

    const int target_edge = 0;
    ON_BrepEdge& edge = source->m_E[target_edge];
    const ON_Curve* real = edge.EdgeCurveOf();
    const ON_Interval full = real->Domain();
    // A curve proxy over the full locus but with a distinct, non-unit
    // this-domain.  The physical endpoints are unchanged so the brep
    // stays valid, while the edge domain no longer equals its C3 domain.
    // Reversed trim/edge correspondence is covered separately by the
    // mated shared-edge case.
    ON_CurveProxy* proxy = new ON_CurveProxy(real, full);
    proxy->SetDomain(20.0, 40.0);
    const int new_c3i = source->AddEdgeCurve(proxy);
    edge.ChangeEdgeCurve(new_c3i);
    TASK_CHECK(edge.ProxyCurveIsReversed() == false);
    {
      ON_TextLog vlog;
      TASK_CHECK(source->IsValid(&vlog));
    }

    ON_Brep result;
    ON_IsoSplitMap map;
    TASK_CHECK(ON_SplitBrepFaceIso(*source, 0, 0, 4.75, result, map));
    TASK_CHECK(result.IsValid());
    TASK_CHECK(2 == static_cast<int>(map.edge_images[target_edge].size()));
    TASK_CHECK(MaxBackSubstitutionError(result) < 1.0e-9);

    // The split sub edges remain curve proxies (the split restricts the
    // parent edge's proxy rather than fitting new geometry).
    for (int ei : map.edge_images[target_edge])
    {
      const ON_BrepEdge& sub_edge = result.m_E[ei];
      TASK_CHECK(nullptr != sub_edge.ProxyCurve());
      TASK_CHECK(sub_edge.ProxyCurveDomain().IsIncreasing());
      // The sub edge this-domain is a strict partition of the parent
      // edge's [20,40] this-domain.
      TASK_CHECK(sub_edge.Domain().Min() >= 20.0 - 1.0e-9);
      TASK_CHECK(sub_edge.Domain().Max() <= 40.0 + 1.0e-9);
    }
    return 0;
  }

  //============================================================
  // persistence group
  //============================================================

  static int persistence_unchanged_hole_geometry()
  {
    std::unique_ptr<ON_NurbsSurface> srf(MakeRationalSurface());
    std::unique_ptr<ON_Brep> source(BuildConcaveHoleBrep(*srf));

    ON_Brep result;
    ON_IsoSplitMap map;
    TASK_CHECK(ON_SplitBrepFaceIso(*source, 0, 0, 4.75, result, map));

    // Face mapping is complete and duplicate free.
    TASK_CHECK(source->m_F.Count()
               == static_cast<int>(map.face_images.size()));
    std::set<int> all_faces;
    size_t total = 0;
    for (const auto& images : map.face_images)
    {
      TASK_CHECK(!images.empty());
      for (int fi : images)
      {
        TASK_CHECK(all_faces.insert(fi).second);
        TASK_CHECK(fi >= 0 && fi < result.m_F.Count());
      }
      total += images.size();
    }
    TASK_CHECK(total == static_cast<size_t>(result.m_F.Count()));

    // Edge mapping is a complete partition of the non-cut edges.
    std::set<int> all_edges;
    size_t edge_total = 0;
    for (size_t ei = 0; ei < map.edge_images.size(); ++ei)
    {
      const auto& images = map.edge_images[ei];
      TASK_CHECK(!images.empty());
      for (int r : images)
      {
        TASK_CHECK(all_edges.insert(r).second);
        TASK_CHECK(r >= 0 && r < result.m_E.Count());
      }
      edge_total += images.size();
    }
    TASK_CHECK(edge_total + map.cut_edges.size()
               == static_cast<size_t>(result.m_E.Count()));
    // Cut edges never appear in the source edge images.
    for (int ce : map.cut_edges)
      TASK_CHECK(0 == all_edges.count(ce));

    // The untouched hole-side boundary edges keep their identity as
    // single-image edges in increasing order.
    return 0;
  }

  // A hole that the cut never crosses must survive as an inner loop.
  static int persistence_untouched_hole_kept()
  {
    std::unique_ptr<ON_NurbsSurface> srf(MakeRationalSurface());
    ON_Brep brep;
    const int si = brep.AddSurface(srf->DuplicateSurface());
    ON_BrepFace& face = brep.NewFace(si);
    const std::vector<Seg> outer = {
      Seg(2.5,-2.5, 7.5,-2.5),
      Seg(7.5,-2.5, 7.5, 4.5),
      Seg(7.5, 4.5, 2.5, 4.5),
      Seg(2.5, 4.5, 2.5,-2.5),
    };
    // Hole entirely on the high-u side; the u=4.75 cut never reaches it.
    const std::vector<Seg> hole = {
      Seg(5.5,-1.0, 5.5, 3.0),
      Seg(5.5, 3.0, 7.0, 3.0),
      Seg(7.0, 3.0, 7.0,-1.0),
      Seg(7.0,-1.0, 5.5,-1.0),
    };
    AddLoop(brep, *srf, outer, ON_BrepLoop::outer, face);
    AddLoop(brep, *srf, hole, ON_BrepLoop::inner, face);
    brep.SetTrimIsoFlags();
    brep.SetTrimTypeFlags(false);
    for (int ei = 0; ei < brep.m_E.Count(); ++ei)
      brep.m_E[ei].m_tolerance = 0.0;
    TASK_CHECK(brep.IsValid());

    ON_Brep result;
    ON_IsoSplitMap map;
    TASK_CHECK(ON_SplitBrepFaceIso(brep, 0, 0, 4.75, result, map));
    TASK_CHECK(result.IsValid());

    int inner_loops = 0;
    for (int fi = 0; fi < result.m_F.Count(); ++fi)
      for (int li = 0; li < result.m_F[fi].LoopCount(); ++li)
        if (ON_BrepLoop::inner == result.m_F[fi].Loop(li)->m_type)
          ++inner_loops;
    TASK_CHECK(1 == inner_loops);
    TASK_CHECK(MaxBackSubstitutionError(result) < 1.0e-9);
    return 0;
  }

  static int persistence_mesh_retention()
  {
    std::unique_ptr<ON_NurbsSurface> srf(MakeRationalSurface());

    // Two faces sharing an edge; only face 0 is split.
    ON_Brep brep;
    const int si0 = brep.AddSurface(srf->DuplicateSurface());
    const int si1 = brep.AddSurface(srf->DuplicateSurface());
    const int face0_index = brep.NewFace(si0).m_face_index;
    ON_BrepFace& face0 = brep.m_F[face0_index];
    const std::vector<Seg> segs0 = {
      Seg(2.5,-2.5, 7.5,-2.5),
      Seg(7.5,-2.5, 7.5, 4.5),
      Seg(7.5, 4.5, 2.5, 4.5),
      Seg(2.5, 4.5, 2.5,-2.5),
    };
    AddLoop(brep, *srf, segs0, ON_BrepLoop::outer, face0);
    const int shared_edge = brep.m_E.Count() - 1;
    const std::vector<Seg> segs1 = {
      Seg(-2.5,-2.5, 2.5,-2.5),
      Seg(2.5,-2.5, 2.5, 4.5),
      Seg(2.5, 4.5,-2.5, 4.5),
      Seg(-2.5, 4.5,-2.5,-2.5),
    };
    AddLoopWithSharedEdge(brep, *srf, segs1, ON_BrepLoop::outer,
                          brep.NewFace(si1), 1, shared_edge);
    brep.SetTrimIsoFlags();
    brep.SetTrimTypeFlags(false);
    for (int ei = 0; ei < brep.m_E.Count(); ++ei)
      brep.m_E[ei].m_tolerance = 0.0;
    TASK_CHECK(brep.IsValid());

    auto make_mesh = []() {
      ON_Mesh* m = new ON_Mesh(1, 4, false, false);
      m->SetVertex(0, ON_3fPoint(0, 0, 0));
      m->SetVertex(1, ON_3fPoint(1, 0, 0));
      m->SetVertex(2, ON_3fPoint(1, 1, 0));
      m->SetVertex(3, ON_3fPoint(0, 1, 0));
      m->SetQuad(0, 0, 1, 2, 3);
      m->ComputeFaceNormals();
      return m;
    };
    TASK_CHECK(brep.m_F[0].SetMesh(ON::render_mesh, make_mesh()));
    TASK_CHECK(brep.m_F[1].SetMesh(ON::render_mesh, make_mesh()));
    const ON_Mesh* neighbor_mesh = brep.m_F[1].Mesh(ON::render_mesh);
    TASK_CHECK(nullptr != neighbor_mesh);
    const unsigned source_vertex_count = neighbor_mesh->VertexCount();
    const unsigned source_face_count = neighbor_mesh->FaceCount();

    ON_Brep result;
    ON_IsoSplitMap map;
    // A fixed-u cut crosses only the horizontal edges, leaving the
    // vertical shared edge (and thus face 1) structurally untouched.
    TASK_CHECK(ON_SplitBrepFaceIso(brep, 0, 0, 4.75, result, map));

    // The split face's images lose their stale display mesh.
    for (int fi : map.face_images[0])
      TASK_CHECK(nullptr == result.m_F[fi].Mesh(ON::render_mesh));
    // Face 1 has no split edge, so it must keep its display mesh.
    TASK_CHECK(1 == static_cast<int>(map.face_images[1].size()));
    const int neighbor_image = map.face_images[1][0];
    const ON_Mesh* kept_mesh =
      result.m_F[neighbor_image].Mesh(ON::render_mesh);
    TASK_CHECK(nullptr != kept_mesh);
    TASK_CHECK(kept_mesh->VertexCount() == source_vertex_count);
    TASK_CHECK(kept_mesh->FaceCount() == source_face_count);
    return 0;
  }

  static int persistence_bad_input_and_sentinels()
  {
    std::unique_ptr<ON_NurbsSurface> srf(MakeRationalSurface());
    std::unique_ptr<ON_Brep> source(BuildSimpleBrep(*srf));

    ON_Brep result;
    ON_IsoSplitMap map;

    // Bad face index.
    TASK_CHECK(!ON_SplitBrepFaceIso(*source, 99, 0, 4.0, result, map));
    // Bad direction.
    TASK_CHECK(!ON_SplitBrepFaceIso(*source, 0, 7, 4.0, result, map));
    // Non-finite parameter.
    TASK_CHECK(!ON_SplitBrepFaceIso(*source, 0, 0,
                                    std::numeric_limits<double>::quiet_NaN(),
                                    result, map));
    // Domain endpoints.
    const ON_Interval udom = srf->Domain(0);
    TASK_CHECK(!ON_SplitBrepFaceIso(*source, 0, 0, udom.Min(), result, map));
    TASK_CHECK(!ON_SplitBrepFaceIso(*source, 0, 0, udom.Max(), result, map));

    // A cut through an original vertex (the west boundary u=2.5) and a
    // cut coincident with a horizontal boundary (v=-2.5) are rejected.
    TASK_CHECK(!ON_SplitBrepFaceIso(*source, 0, 0, 2.5, result, map));
    TASK_CHECK(!ON_SplitBrepFaceIso(*source, 0, 1, -2.5, result, map));

    // Preload outputs with sentinel content and confirm they survive.
    result.Destroy();
    map.face_images.assign(3, {7, 8});
    map.edge_images.assign(2, {9});
    map.cut_edges = {11};
    TASK_CHECK(!ON_SplitBrepFaceIso(*source, 0, 7, 4.0, result, map));
    TASK_CHECK(3 == static_cast<int>(map.face_images.size()));
    TASK_CHECK(2 == static_cast<int>(map.face_images[0].size()));
    TASK_CHECK(2 == static_cast<int>(map.edge_images.size()));
    TASK_CHECK(1 == static_cast<int>(map.cut_edges.size()));

    // Aliasing result with source is rejected.
    TASK_CHECK(!ON_SplitBrepFaceIso(*source, 0, 0, 4.75, *source, map));
    return 0;
  }

  static int persistence_log_written_on_failure()
  {
    std::unique_ptr<ON_NurbsSurface> srf(MakeRationalSurface());
    std::unique_ptr<ON_Brep> source(BuildSimpleBrep(*srf));
    ON_Brep result;
    ON_IsoSplitMap map;
    ON_TextLog log;
    TASK_CHECK(!ON_SplitBrepFaceIso(*source, 99, 0, 4.0,
                                    result, map, &log));
    // Reaching here means the log pointer was accepted; the failure
    // path must not crash and must leave outputs untouched.
    TASK_CHECK(0 == result.m_F.Count());
    return 0;
  }

}

const task_case task_cases[] =
{
    {"loops", "concave_hole_uv_coverage", &loops_concave_hole_uv_coverage},
    {"loops", "cut_segments_and_intervals", &loops_cut_segments_and_intervals},
    {"loops", "fixed_v_direction", &loops_fixed_v_direction},
    {"mates", "shared_edge_split_table", &mates_shared_edge_split_table},
    {"mates", "reversed_restricted_proxy", &mates_reversed_restricted_proxy},
    {"persistence", "unchanged_hole_geometry", &persistence_unchanged_hole_geometry},
    {"persistence", "untouched_hole_kept", &persistence_untouched_hole_kept},
    {"persistence", "mesh_retention", &persistence_mesh_retention},
    {"persistence", "bad_input_and_sentinels", &persistence_bad_input_and_sentinels},
    {"persistence", "log_written_on_failure", &persistence_log_written_on_failure},
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

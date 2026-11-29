// Example: split a trimmed curved face along an isoparametric curve,
// write the result to a .3dm file, read it back and verify the split.

#include "opennurbs.h"
#include "opennurbs_brep_isosplit.h"

#include <cmath>
#include <cstdio>
#include <memory>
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

  static void AddLoop(
    ON_Brep& brep, const ON_NurbsSurface& srf,
    const std::vector<Seg>& segs, ON_BrepLoop::TYPE loop_type,
    ON_BrepFace& face
    )
  {
    ON_BrepLoop& loop = brep.NewLoop(loop_type, face);
    for (size_t k = 0; k < segs.size(); ++k)
    {
      const Seg& seg = segs[k];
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

  static ON_Brep* BuildModelBrep(const ON_NurbsSurface& srf)
  {
    ON_Brep* brep = new ON_Brep();
    const int si = brep->AddSurface(srf.DuplicateSurface());
    ON_BrepFace& face = brep->NewFace(si);

    // Concave outer loop plus a rectangular hole, both 2d line trims.
    const std::vector<Seg> outer = {
      Seg(2.5,-2.5, 7.5,-2.5),
      Seg(7.5,-2.5, 7.5, 0.5),
      Seg(7.5, 0.5, 5.5, 0.5),
      Seg(5.5, 0.5, 5.5, 4.5),
      Seg(5.5, 4.5, 2.5, 4.5),
      Seg(2.5, 4.5, 2.5,-2.5),
    };
    const std::vector<Seg> hole = {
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
}

int main(int argc, char** argv)
{
  const wchar_t* filename = L"iso_split.3dm";
  ON_wString filename_holder;
  if (argc >= 2)
  {
    filename_holder = ON_wString(argv[1]);
    filename = filename_holder.Array();
  }

  ON::Begin();
  int rc = 1;
  std::unique_ptr<ON_NurbsSurface> srf(MakeRationalSurface());
  std::unique_ptr<ON_Brep> source(BuildModelBrep(*srf));
  if (!source->IsValid())
  {
    std::fprintf(stderr, "source brep is not valid\n");
    ON::End();
    return 1;
  }

  ON_Brep split;
  ON_IsoSplitMap map;
  ON_TextLog error_log;
  const bool ok = ON_SplitBrepFaceIso(*source, 0, 0, 4.75,
                                      split, map, &error_log);
  if (!ok || !split.IsValid())
  {
    std::fprintf(stderr, "isoparametric split failed\n");
    ON::End();
    return 1;
  }
  std::printf("split produced %d faces and %d new cut edges\n",
              split.m_F.Count(), static_cast<int>(map.cut_edges.size()));

  // Write the split brep to a 3dm archive.
  ONX_Model model;
  model.AddDefaultLayer(nullptr, ON_Color::UnsetColor);
  model.AddModelGeometryComponent(&split, nullptr);
  if (!model.Write(filename, 0, &error_log))
  {
    std::fprintf(stderr, "failed to write %ls\n", filename);
    ON::End();
    return 1;
  }
  std::printf("wrote %ls\n", filename);

  // Read it back and verify the split survived the round trip.
  ONX_Model read_model;
  if (!read_model.Read(filename, &error_log))
  {
    std::fprintf(stderr, "failed to read %ls\n", filename);
    ON::End();
    return 1;
  }
  if (read_model.ActiveComponentCount(
        ON_ModelComponent::Type::ModelGeometry) < 1)
  {
    std::fprintf(stderr, "archive contained no model geometry\n");
    ON::End();
    return 1;
  }

  ONX_ModelComponentIterator it(
    read_model, ON_ModelComponent::Type::ModelGeometry);
  it.FirstComponent();
  const ON_ModelGeometryComponent* geometry_component =
    ON_ModelGeometryComponent::FromModelComponentRef(
      it.CurrentComponentReference(), nullptr);
  const ON_Brep* read_brep =
    nullptr != geometry_component
      ? ON_Brep::Cast(geometry_component->Geometry(nullptr))
      : nullptr;
  if (nullptr == read_brep)
  {
    std::fprintf(stderr, "archive did not contain a brep\n");
    ON::End();
    return 1;
  }
  if (!read_brep->IsValid()
      || read_brep->m_F.Count() != split.m_F.Count())
  {
    std::fprintf(stderr, "round trip brep mismatch\n");
    ON::End();
    return 1;
  }

  // Verify face-to-edge associations in the read back brep: every cut
  // edge is shared by exactly two opposing trims on distinct faces.
  for (int ei = 0; ei < read_brep->m_E.Count(); ++ei)
  {
    const ON_BrepEdge& edge = read_brep->m_E[ei];
    if (edge.TrimCount() == 2)
    {
      const ON_BrepTrim& t0 = read_brep->m_T[edge.m_ti[0]];
      const ON_BrepTrim& t1 = read_brep->m_T[edge.m_ti[1]];
      if (t0.m_bRev3d == t1.m_bRev3d
          || read_brep->m_L[t0.m_li].m_fi
             == read_brep->m_L[t1.m_li].m_fi)
      {
        std::fprintf(stderr, "invalid shared edge in read back brep\n");
        ON::End();
        return 1;
      }
    }
  }
  std::printf("read back brep with %d faces, %d edges: OK\n",
              read_brep->m_F.Count(), read_brep->m_E.Count());
  rc = 0;
  ON::End();
  return rc;
}

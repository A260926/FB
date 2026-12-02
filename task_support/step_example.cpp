// Fixed-grid stepped-solid example for clipper2/clipper.steps.h.
//
// Scene (all coordinates are integer grid units, XY in [0,20]x[0,14]):
//
//   group 0  base plate  h=1 : outer rect (0,0)-(20,14)
//                               + through hole (1,1)-(3,3)  (CW)
//   group 1  convex glyph T   h=4 : triangle (8,2),(16,2),(12,10)
//   group 2  convex glyph Q   h=2 : rect (6,4)-(14,12)  (later -> overrides)
//
// T and Q are two overlapping convex stamp groups.  Their boundaries cross
// at the integer lattice points P=(9,4) (T left slant x Q bottom) and
// R=(14,6) (T right slant x Q right).  Around P and R the final heights are
// 1 (base only), 2 (Q) and 4 (T \\ Q): a branching edge junction across
// three height levels.  The (1,1)-(3,3) hole is never covered by a later
// group, so it runs through z=0..1 and is open on both top and bottom.
//
// The program rebuilds the mesh through the public index interface and checks
// purely from the index buffer:
//   * every 3D edge has exactly two opposite triangles (seam closure);
//   * the number of real step wall strips / wall triangles (internal
//     partition walls from naive per-outline extrusion must be gone);
//   * the exact directed volume and per-level top/bottom areas;
//   * shared vertex ids at the three-height junctions.
// It also cross-checks the height areas with Clipper2 Boolean calls and
// writes an OBJ preview into $TMPDIR.
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "clipper2/clipper.h"
#include "clipper2/clipper.steps.h"
#include "step_checks.h"

using namespace Clipper2Lib;
using namespace stepcheck;

namespace {

  int g_failures = 0;
  int g_checks = 0;

  void Check(bool cond, const std::string& what)
  {
    ++g_checks;
    if (cond)
      std::cout << "  [PASS] " << what << "\n";
    else
    {
      ++g_failures;
      std::cout << "  [FAIL] " << what << "\n";
    }
  }

  // The fixed scene, expressed as ordered integer contour groups + heights.
  std::vector<StepGroup64> MakeScene()
  {
    const Path64 baseOuter = MakePath({ 0,0, 20,0, 20,14, 0,14 });
    // Clockwise hole (NonZero hole winding opposite the CCW outer).
    const Path64 throughHole = MakePath({ 1,1, 1,3, 3,3, 3,1 });
    const Path64 glyphT = MakePath({ 8,2, 16,2, 12,10 });       // h=4 triangle
    const Path64 glyphQ = MakePath({ 6,4, 14,4, 14,12, 6,12 }); // h=2 rect

    return {
      StepGroup64{ Paths64{ baseOuter, throughHole }, 1 },
      StepGroup64{ Paths64{ glyphT }, 4 },
      StepGroup64{ Paths64{ glyphQ }, 2 },
    };
  }

  // Independent reference: sequential Clipper Boolean overlay with the same
  // precedence semantics, reporting area per final height.  Uses Clipper2's
  // standard Union/Difference + FillRule::NonZero call style.
  std::map<double, double> ClipperReferenceAreas(
    const std::vector<StepGroup64>& groups)
  {
    struct RefRegion { Paths64 geom; double h; };
    std::vector<RefRegion> regions;

    for (const StepGroup64& g : groups)
    {
      Paths64 fill = Union(g.paths, FillRule::NonZero);
      for (RefRegion& r : regions)
      {
        Paths64 kept = Difference(r.geom, fill, FillRule::NonZero);
        Paths64 clean;
        for (Path64& p : kept)
          if (p.size() >= 3) clean.push_back(std::move(p));
        r.geom = std::move(clean);
      }
      regions.erase(std::remove_if(regions.begin(), regions.end(),
        [](const RefRegion& r) { return r.geom.empty(); }), regions.end());
      if (g.height > 0)
        regions.push_back({ fill, static_cast<double>(g.height) });
    }

    std::map<double, double> areaByHeight;
    for (const RefRegion& r : regions)
      areaByHeight[r.h] += Area(r.geom);
    return areaByHeight;
  }

  void PrintVertex(const StepMesh& m, int id)
  {
    const StepVertex& v = m.vertices[id];
    std::cout << "    vertex[" << id << "] = (" << v.x << "," << v.y
              << "," << v.z << ") incident_triangles="
              << IncidentTriangleCount(m, static_cast<size_t>(id)) << "\n";
  }

} // namespace

int main()
{
  std::cout << "=== StepMesh fixed-grid example ===\n";
  std::vector<StepGroup64> groups = MakeScene();

  StepMeshResult result = BuildStepMesh(groups);
  if (!result.ok)
  {
    std::cerr << "BuildStepMesh failed: status="
              << StepMeshStatusName(result.status) << "\n"
              << result.message << "\n";
    return 2;
  }
  const StepMesh& m = result.mesh;
  const IndexAudit audit = Audit(m);

  std::cout << "input groups: " << groups.size()
            << " (base h=1 + through hole; T h=4; Q h=2)\n";
  std::cout << "mesh: vertices=" << m.vertices.size()
            << " triangles=" << m.triangles.size()
            << " levels=";
  for (double z : m.levels) std::cout << z << ' ';
  std::cout << "\n";

  // ---- 1. seam closure from the index buffer ---------------------------
  std::cout << "\n[1] Seam closure / manifold check from indices\n";
  Check(audit.manifold,
    std::string("every indexed 3D edge has exactly two opposite triangles") +
    (audit.manifold ? "" : (" (" + audit.manifold_error + ")")));
  std::cout << "    undirected_edges=" << audit.undirected_edges
            << " V=" << m.vertices.size()
            << " F=" << m.triangles.size()
            << " Euler(V-E+F)=" << audit.euler << " (one through hole -> 0)\n";
  Check(audit.euler == 0, "Euler characteristic is 0 (one through tunnel, torus)");

  // ---- 2. wall / internal partition counts -----------------------------
  std::cout << "\n[2] Wall and internal-partition counts\n";
  std::cout << "    construction stats: wall_strip_count="
            << m.stats.wall_strip_count
            << " wall_triangles=" << m.stats.wall_triangle_count
            << " cap_triangles=" << m.stats.cap_triangle_count
            << " merged_equal_height_edges=" << m.stats.merged_edge_count
            << " loops_triangulated=" << m.stats.boundary_loop_count << "\n";
  Check(m.stats.wall_strip_count == 17,
    "17 atomic planar edges carry a real height difference (4 base outer + "
    "4 hole + 3 T steps + 6 Q steps)");
  Check(m.stats.merged_edge_count == 2,
    "2 buried T-slant pieces inside Q are merged at equal height (no wall)");
  Check(audit.wall_triangles == 36,
    "36 wall triangles from the graded zipper (15 uniform strips x2 + "
    "two three-level junction strips x3)");
  Check(audit.cap_triangles == 32,
    "32 cap triangles (h1=17, h2=4, h4=3, bottom=8)");
  Check(m.triangles.size() == 68, "total indexed triangles = 68");
  Check(m.vertices.size() == 34, "total indexed vertices = 34");

  // ---- 3. directed volume and exact plane areas -------------------------
  std::cout << "\n[3] Directed volume and plane coverage from indices\n";
  std::cout << "    exact directed 6*volume = "
            << I128ToString(audit.directed_volume6_exact)
            << "  (volume = "
            << I128ToString(audit.directed_volume6_exact / 6) << ")\n";
  std::cout << "    long-double directed volume = "
            << std::setprecision(12) << audit.directed_volume_long << "\n";
  Check(audit.all_z_integral, "all example Z values are integral");
  Check(audit.directed_volume6_exact == 2310,
    "exact outward directed volume = 385 (197*1 + 64*2 + 15*4)");
  Check(std::llabs((long long)(audit.directed_volume_long - 385.0L)) < 1,
    "floating directed volume agrees with 385");

  const i128 a1 = audit.cap_area2_signed.count(1.0) ?
                  audit.cap_area2_signed.at(1.0) : 0;
  const i128 a2 = audit.cap_area2_signed.count(2.0) ?
                  audit.cap_area2_signed.at(2.0) : 0;
  const i128 a4 = audit.cap_area2_signed.count(4.0) ?
                  audit.cap_area2_signed.at(4.0) : 0;
  std::cout << "    top area h=1: " << I128ToString(a1 / 2)
            << " (doubled signed area2=" << I128ToString(a1) << ")\n";
  std::cout << "    top area h=2: " << I128ToString(a2 / 2)
            << " (area2=" << I128ToString(a2) << ")\n";
  std::cout << "    top area h=4: " << I128ToString(a4 / 2)
            << " (area2=" << I128ToString(a4) << ")\n";
  std::cout << "    bottom |area| = "
            << I128ToString((audit.bottom_area2_signed < 0 ?
                            -audit.bottom_area2_signed :
                            audit.bottom_area2_signed) / 2)
            << " (signed area2=" << I128ToString(audit.bottom_area2_signed)
            << ", outward bottom winding is clockwise)\n";
  Check(a1 == 394, "h=1 visible top area = 197 (base 280 - hole 4 - union 79)");
  Check(a2 == 128, "h=2 visible top area = 64 (whole later Q stamp)");
  Check(a4 == 30, "h=4 visible top area = 15 (T minus Q overlap)");
  Check(audit.bottom_area2_signed == -552,
    "bottom cap area = 276 (base 280 minus through hole 4), outward -Z winding");
  Check(a1 + a2 + a4 == 552,
    "top areas sum to footprint area 276 (every footprint cell has one top)");

  // ---- 4. Clipper boolean cross-check -----------------------------------
  std::cout << "\n[4] Clipper2 Boolean reference (Union/Difference, NonZero)\n";
  std::map<double, double> ref = ClipperReferenceAreas(groups);
  for (const auto& kv : ref)
    std::cout << "    Clipper area at h=" << kv.first << " = " << kv.second << "\n";
  auto nearEq = [](double a, double b) { return std::fabs(a - b) < 1e-9; };
  Check(ref.count(1.0) && nearEq(ref.at(1.0), 197.0), "Clipper h=1 area = 197");
  Check(ref.count(2.0) && nearEq(ref.at(2.0), 64.0),  "Clipper h=2 area = 64");
  Check(ref.count(4.0) && nearEq(ref.at(4.0), 15.0), "Clipper h=4 area = 15");
  Check(nearEq(static_cast<double>(a1 / 2), ref.at(1.0)) &&
        nearEq(static_cast<double>(a2 / 2), ref.at(2.0)) &&
        nearEq(static_cast<double>(a4 / 2), ref.at(4.0)),
        "index-derived top areas match Clipper overlay exactly");

  // ---- 5. three-height junction shared indices ---------------------------
  std::cout << "\n[5] Three-height branching junction P=(9,4) indices\n";
  const int p1 = FindVertex(m, 9, 4, 1.0);
  const int p2 = FindVertex(m, 9, 4, 2.0);
  const int p4 = FindVertex(m, 9, 4, 4.0);
  Check(p1 >= 0 && p2 >= 0 && p4 >= 0,
    "junction P has shared vertices at Z=1, Z=2 and Z=4");
  if (p1 >= 0) PrintVertex(m, p1);
  if (p2 >= 0) PrintVertex(m, p2);
  if (p4 >= 0) PrintVertex(m, p4);
  // The Z=2 vertex is the cut point where the 2<->4 wall rim meets the
  // 1<->4 T-slope wall (split into 1..2 and 2..4 bands) and the h=2 top.
  Check(p2 >= 0 && IncidentTriangleCount(m, (size_t)p2) >= 4,
    "P@Z=2 is a shared cut vertex used by top + both wall bands (no T-junction)");

  std::cout << "\n    junction R=(14,6) indices\n";
  const int r1 = FindVertex(m, 14, 6, 1.0);
  const int r2 = FindVertex(m, 14, 6, 2.0);
  const int r4 = FindVertex(m, 14, 6, 4.0);
  Check(r1 >= 0 && r2 >= 0 && r4 >= 0,
    "junction R has shared vertices at Z=1, Z=2 and Z=4");

  // Through-hole rim: hole corners must exist at Z=0 and Z=1 and the hole
  // wall must connect them (manifold audit already proves closure).
  const int h00 = FindVertex(m, 1, 1, 0.0);
  const int h01 = FindVertex(m, 1, 1, 1.0);
  Check(h00 >= 0 && h01 >= 0,
    "through hole corner (1,1) has Z=0 bottom and Z=1 top rim vertices");

  // ---- 6. OBJ preview ----------------------------------------------------
  const char* tmp = std::getenv("TMPDIR");
  const std::string objPath =
    std::string(tmp && *tmp ? tmp : "/tmp") + "/step_mesh_example.obj";
  Check(WriteObj(m, objPath), "wrote OBJ preview to " + objPath);

  std::cout << "\n========================================\n";
  std::cout << "checks run: " << g_checks << ", failures: " << g_failures << "\n";
  if (g_failures == 0)
  {
    std::cout << "STEP_EXAMPLE_ALL_CHECKS_PASSED\n";
    return 0;
  }
  std::cout << "STEP_EXAMPLE_HAS_FAILURES\n";
  return 1;
}

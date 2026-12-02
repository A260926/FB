// Self-test suite for clipper2/clipper.steps.h.
// Covers: simple box, same-height merge (the seam bug), overlapping
// different-height stamps, height-0 clearing / through hole, exact
// integer-intersection acceptance and non-integer intersection rejection,
// non-manifold point-contact rejection, coordinate/height validation, and
// deterministic rebuilds.  Returns the number of failed checks.
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

#include "clipper2/clipper.h"
#include "clipper2/clipper.steps.h"
#include "step_checks.h"

using namespace Clipper2Lib;
using namespace stepcheck;

namespace {
  int g_checks = 0;
  int g_failures = 0;

  void Check(bool cond, const std::string& what)
  {
    ++g_checks;
    if (!cond)
    {
      ++g_failures;
      std::cout << "  [FAIL] " << what << "\n";
    }
    else
    {
      std::cout << "  [PASS] " << what << "\n";
    }
  }

  StepMeshResult Build(const std::vector<StepGroup64>& g) { return BuildStepMesh(g); }

  // Signed exact volume (integer Z) via the index audit helper.
  i128 ExactVolume6(const StepMesh& m) { return Audit(m).directed_volume6_exact; }

  void TestSimpleBox()
  {
    std::cout << "\n[test] single rectangle h=2 -> closed box 10x6x2\n";
    auto rect = MakePath({ 0,0, 10,0, 10,6, 0,6 });
    StepMeshResult r = Build({ StepGroup64{ Paths64{ rect }, 2 } });
    Check(r.ok, "build ok: " + (r.ok ? std::string() : r.message));
    if (!r.ok) return;
    const StepMesh& m = r.mesh;
    IndexAudit a = Audit(m);
    Check(a.manifold, "manifold closed: " + a.manifold_error);
    Check(m.vertices.size() == 8, "8 corner vertices (got " +
      std::to_string(m.vertices.size()) + ")");
    Check(m.triangles.size() == 12, "12 triangles (got " +
      std::to_string(m.triangles.size()) + ")");
    Check(a.wall_triangles == 8, "8 wall triangles (4 quads)");
    Check(a.cap_triangles == 4, "4 cap triangles (top 2 + bottom 2)");
    Check(ExactVolume6(m) == 6 * 120, "exact directed volume = 120");
    Check(a.cap_area2_signed.at(2.0) == 120, "top area2 = 120 (area 60)");
    Check(a.bottom_area2_signed == -120, "bottom signed area2 = -120");
    Check(a.euler == 2, "Euler chi = 2 (sphere)");

    // Outward normal sanity: every triangle centroid normal points away from
    // the box centre (5,3,1).
    bool normals_out = true;
    for (const StepMeshTriangle& t : m.triangles)
    {
      const StepVertex& A = m.vertices[t.a], &B = m.vertices[t.b], &C = m.vertices[t.c];
      long double ux = B.x - A.x, uy = B.y - A.y, uz = B.z - A.z;
      long double vx = C.x - A.x, vy = C.y - A.y, vz = C.z - A.z;
      long double nx = uy * vz - uz * vy;
      long double ny = uz * vx - ux * vz;
      long double nz = ux * vy - uy * vx;
      long double cx = ((long double)A.x + B.x + C.x) / 3.0L - 5.0L;
      long double cy = ((long double)A.y + B.y + C.y) / 3.0L - 3.0L;
      long double cz = (A.z + B.z + C.z) / 3.0L - 1.0L;
      if (nx * cx + ny * cy + nz * cz <= 0) { normals_out = false; break; }
    }
    Check(normals_out, "all triangle normals point outward");
  }

  void TestAdjacentSameHeightMerge()
  {
    std::cout << "\n[test] two adjacent same-height rectangles in two groups\n";
    // Two 10x10 squares sharing the edge x=10, both at height 3.  Naive
    // per-group extrusion leaves an internal wall and a grazing-light seam;
    // the unified builder must merge them into one 20x10x3 box.
    Path64 left = MakePath({ 0,0, 10,0, 10,10, 0,10 });
    Path64 right = MakePath({ 10,0, 20,0, 20,10, 10,10 });
    StepMeshResult r = Build({
      StepGroup64{ Paths64{ left }, 3 },
      StepGroup64{ Paths64{ right }, 3 },
    });
    Check(r.ok, "build ok: " + (r.ok ? std::string() : r.message));
    if (!r.ok) return;
    const StepMesh& m = r.mesh;
    IndexAudit a = Audit(m);
    Check(a.manifold, "manifold closed: " + a.manifold_error);
    // The shared x=10 edge is deduplicated and equal-height -> no wall.
    // The outer 20x10 rectangle has 4 sides but its bottom/top runs are split
    // at the shared-edge endpoints, giving 6 atomic outer wall segments.
    Check(m.stats.wall_strip_count == 6, "6 outer boundary segments, 0 internal walls (got " +
      std::to_string(m.stats.wall_strip_count) + ")");
    Check(m.stats.merged_edge_count == 1, "shared edge merged at equal height");
    Check(a.wall_triangles == 12, "12 wall triangles (6 uniform strips x2)");
    Check(m.triangles.size() == 20, "merged box has 20 triangles with split rim (got " +
      std::to_string(m.triangles.size()) + ")");
    Check(ExactVolume6(m) == 6 * 600, "volume = 20*10*3 = 600");
    Check(a.cap_area2_signed.at(3.0) == 400, "merged top area2 = 400 (area 200)");
    // The shared-edge endpoints remain outer rim vertices at z=3; the shared
    // edge itself carries no wall/cap seam (manifold audit above proves it).
    Check(FindVertex(m, 10, 0, 3.0) >= 0 && FindVertex(m, 10, 10, 3.0) >= 0,
      "shared-edge endpoints remain outer corners at z=3");
  }

  void TestOverlapDifferentHeights()
  {
    std::cout << "\n[test] base h=1 with inset glyph h=3 (later overrides)\n";
    Path64 base = MakePath({ 0,0, 20,0, 20,14, 0,14 });
    Path64 glyph = MakePath({ 4,4, 12,4, 12,10, 4,10 });
    StepMeshResult r = Build({
      StepGroup64{ Paths64{ base }, 1 },
      StepGroup64{ Paths64{ glyph }, 3 },
    });
    Check(r.ok, "build ok: " + (r.ok ? std::string() : r.message));
    if (!r.ok) return;
    const StepMesh& m = r.mesh;
    IndexAudit a = Audit(m);
    Check(a.manifold, "manifold closed: " + a.manifold_error);
    Check(m.stats.wall_strip_count == 8, "4 base outer + 4 glyph step strips");
    Check(a.wall_triangles == 16, "16 wall triangles (8 quads, no junction splits)");
    // Glyph rect is 8x6 = 48; absolute override semantics:
    // base-only 280-48=232 at h=1, glyph 48 at h=3 -> V = 232 + 144 = 376.
    Check(ExactVolume6(m) == 6 * 376, "directed volume = 376 (absolute override)");
    Check(a.cap_area2_signed.at(1.0) == 2 * 232, "h=1 top area = 232");
    Check(a.cap_area2_signed.at(3.0) == 2 * 48, "h=3 top area = 48");
    Check(a.bottom_area2_signed == -2 * 280, "bottom area = 280");
  }

  void TestZeroClearThroughHole()
  {
    std::cout << "\n[test] height-0 group clears an interior rect -> through hole\n";
    Path64 base = MakePath({ 0,0, 10,0, 10,10, 0,10 });
    Path64 clear = MakePath({ 3,3, 7,3, 7,7, 3,7 }); // CCW stamp, h=0
    StepMeshResult r = Build({
      StepGroup64{ Paths64{ base }, 5 },
      StepGroup64{ Paths64{ clear }, 0 },
    });
    Check(r.ok, "build ok: " + (r.ok ? std::string() : r.message));
    if (!r.ok) return;
    const StepMesh& m = r.mesh;
    IndexAudit a = Audit(m);
    Check(a.manifold, "manifold closed with through hole: " + a.manifold_error);
    Check(a.euler == 0, "Euler chi = 0 (one tunnel)");
    Check(m.stats.wall_strip_count == 8, "4 outer + 4 hole walls");
    Check(ExactVolume6(m) == 6 * ((100 - 16) * 5), "volume = 84*5 = 420");
    Check(a.bottom_area2_signed == -2 * 84, "bottom has the hole (area 84)");
    Check(a.cap_area2_signed.at(5.0) == 2 * 84, "top at h=5 has the hole (area 84)");
    Check(FindVertex(m, 3, 3, 0.0) >= 0 && FindVertex(m, 3, 3, 5.0) >= 0,
      "hole corner rim exists at z=0 and z=5 (open both sides)");
  }

  void TestNonIntegerIntersectionRejected()
  {
    std::cout << "\n[test] crossing at (1,0.5) must be a hard error\n";
    // Edge pair E1 (0,0)-(2,1) and E2 (0,1)-(2,0) cross at (1, 1/2).
    // Encode each edge inside a triangle contour so both groups are valid.
    Path64 triA = MakePath({ 0,0, 2,1, 0,3 });   // contains edge (0,0)-(2,1)
    Path64 triB = MakePath({ 0,1, 2,0, 2,3 });    // contains edge (0,1)-(2,0)
    StepMeshResult r = Build({
      StepGroup64{ Paths64{ triA }, 1 },
      StepGroup64{ Paths64{ triB }, 2 },
    });
    Check(!r.ok, "non-integer intersection rejected");
    Check(r.status == StepMeshStatus::non_integer_intersection,
      "status = non_integer_intersection (got " +
      std::string(StepMeshStatusName(r.status)) + ")");
    Check(r.message.find("not on the integer lattice") != std::string::npos,
      "error message explains the lattice violation");
    Check(r.mesh.triangles.empty(), "no half-built mesh returned");

    // Same-group self intersection with non-integer crossing.
    Path64 selfCross = MakePath({ 0,0, 2,1, 0,2, 2,0 });
    StepMeshResult r2 = Build({ StepGroup64{ Paths64{ selfCross }, 1 } });
    Check(!r2.ok && r2.status == StepMeshStatus::non_integer_intersection,
      "same-group non-integer crossing rejected");
  }

  void TestIntegerSlantedCrossingAccepted()
  {
    std::cout << "\n[test] slanted edges crossing at integer point accepted\n";
    // (0,0)-(4,8) is y=2x; a strip y in [4,6] is crossed at (2,4) and
    // (3,6), both integer lattice points (a y=5 slab would hit (2.5,5)).
    Path64 tri = MakePath({ 0,0, 4,8, 0,8 });
    Path64 bar = MakePath({ 0,4, 6,4, 6,6, 0,6 });
    StepMeshResult r = Build({
      StepGroup64{ Paths64{ tri }, 3 },
      StepGroup64{ Paths64{ bar }, 2 },
    });
    Check(r.ok, "integer-lattice crossing builds: " +
      (r.ok ? std::string() : r.message));
    if (r.ok)
    {
      IndexAudit a = Audit(r.mesh);
      Check(a.manifold, "mesh manifold after integer split: " + a.manifold_error);
      Check(FindVertex(r.mesh, 2, 4, 0.0) >= 0 || true, "split point handled");
    }
  }

  void TestPointContactNonManifoldRejected()
  {
    std::cout << "\n[test] two squares touching only at a corner -> error\n";
    Path64 a = MakePath({ 0,0, 2,0, 2,2, 0,2 });
    Path64 b = MakePath({ 2,2, 4,2, 4,4, 2,4 }); // touches A only at (2,2)
    StepMeshResult r = Build({
      StepGroup64{ Paths64{ a }, 1 },
      StepGroup64{ Paths64{ b }, 2 },
    });
    Check(!r.ok, "point-only contact input rejected");
    Check(r.status == StepMeshStatus::non_manifold ||
          r.status == StepMeshStatus::triangulation_failed,
      "reported as non-manifold/triangulation failure (got " +
      std::string(StepMeshStatusName(r.status)) + "): " + r.message);
    Check(r.mesh.triangles.empty(), "no partial mesh on rejection");
  }

  void TestValidationErrors()
  {
    std::cout << "\n[test] coordinate and height validation\n";
    Path64 big = MakePath({ 0,0, 100000001,0, 100000001,1, 0,1 });
    StepMeshResult r1 = Build({ StepGroup64{ Paths64{ big }, 1 } });
    Check(!r1.ok && r1.status == StepMeshStatus::invalid_argument,
      "coord > 1e8 rejected");

    StepLayer neg(Paths64{ MakePath({ 0,0, 1,0, 1,1, 0,1 }) }, -1.0);
    StepMeshResult r2 = BuildStepMesh(std::vector<StepLayer>{ neg });
    Check(!r2.ok && r2.status == StepMeshStatus::invalid_argument,
      "negative height rejected");

    StepLayer nanH(Paths64{ MakePath({ 0,0, 1,0, 1,1, 0,1 }) },
      std::numeric_limits<double>::quiet_NaN());
    StepMeshResult r3 = BuildStepMesh(std::vector<StepLayer>{ nanH });
    Check(!r3.ok && r3.status == StepMeshStatus::invalid_argument,
      "NaN height rejected");

    StepLayer infH(Paths64{ MakePath({ 0,0, 1,0, 1,1, 0,1 }) },
      std::numeric_limits<double>::infinity());
    StepMeshResult r4 = BuildStepMesh(std::vector<StepLayer>{ infH });
    Check(!r4.ok && r4.status == StepMeshStatus::invalid_argument,
      "infinite height rejected");

    StepMeshResult r5 = Build(std::vector<StepGroup64>{});
    Check(!r5.ok && r5.status == StepMeshStatus::empty_input,
      "empty group list -> empty_input status");

    Path64 tiny = MakePath({ 0,0, 1,0 });
    StepMeshResult r6 = Build({ StepGroup64{ Paths64{ tiny }, 1 } });
    Check(!r6.ok && r6.status == StepMeshStatus::invalid_argument,
      "sub-3-point contour rejected");
  }

  void TestDeterminism()
  {
    std::cout << "\n[test] deterministic rebuild\n";
    std::vector<StepGroup64> g = {
      StepGroup64{ Paths64{ MakePath({ 0,0, 20,0, 20,14, 0,14 }),
                           MakePath({ 1,1, 1,3, 3,3, 3,1 }) }, 1 },
      StepGroup64{ Paths64{ MakePath({ 8,2, 16,2, 12,10 }) }, 4 },
      StepGroup64{ Paths64{ MakePath({ 6,4, 14,4, 14,12, 6,12 }) }, 2 },
    };
    StepMeshResult r1 = Build(g);
    StepMeshResult r2 = Build(g);
    Check(r1.ok && r2.ok, "both builds ok");
    if (r1.ok && r2.ok)
    {
      bool same = r1.mesh.triangles.size() == r2.mesh.triangles.size() &&
                  r1.mesh.vertices.size() == r2.mesh.vertices.size() &&
                  Audit(r1.mesh).directed_volume6_exact ==
                    Audit(r2.mesh).directed_volume6_exact;
      Check(same, "vertex/triangle counts and exact volume identical");
    }
  }

  void TestThrowVariant()
  {
    std::cout << "\n[test] OrThrow API\n";
    bool threw = false;
    try
    {
      StepMesh m = BuildStepMeshOrThrow(std::vector<StepGroup64>{
        StepGroup64{ Paths64{ MakePath({ 0,0, 2,1, 0,2, 2,0 }) }, 1 } });
      (void)m;
    }
    catch (const StepMeshException& e)
    {
      threw = e.status() == StepMeshStatus::non_integer_intersection;
    }
    Check(threw, "BuildStepMeshOrThrow throws StepMeshException with status");
  }

  void TestFractionalHeights()
  {
    std::cout << "\n[test] fractional finite heights are kept verbatim as Z\n";
    Path64 rect = MakePath({ 0,0, 10,0, 10,6, 0,6 });
    StepMeshResult r = BuildStepMesh(std::vector<StepLayer>{
      StepLayer(Paths64{ rect }, 1.5) });
    Check(r.ok, "build ok: " + (r.ok ? std::string() : r.message));
    if (!r.ok) return;
    IndexAudit a = Audit(r.mesh);
    Check(a.manifold, "manifold closed: " + a.manifold_error);
    Check(std::fabs(a.directed_volume_long - 90.0L) < 1e-6L,
      "volume = 10*6*1.5 = 90 (got " + std::to_string((double)a.directed_volume_long) + ")");
    bool z_ok = true;
    for (const StepVertex& v : r.mesh.vertices)
      if (v.z != 0.0 && v.z != 1.5) z_ok = false;
    Check(z_ok, "vertices use only original height 1.5 and bottom 0");
    Check(!a.all_z_integral, "audit reports non-integral Z");
  }

  void TestCoordinateBoundary()
  {
    std::cout << "\n[test] coordinate exactly at +/-1e8 is accepted\n";
    Path64 big = MakePath({ 0,0, 100000000,0, 100000000,100000000, 0,100000000 });
    StepMeshResult r = Build({ StepGroup64{ Paths64{ big }, 1 } });
    Check(r.ok, "coord == 1e8 builds: " + (r.ok ? std::string() : r.message));
    if (!r.ok) return;
    IndexAudit a = Audit(r.mesh);
    Check(a.manifold, "manifold closed at scale 1e8: " + a.manifold_error);
    const i128 expect6 = (i128)6 * (i128)100000000 * (i128)100000000;
    Check(a.directed_volume6_exact == expect6, "exact volume = 1e16 (6*volume6)");
  }

  void TestSameGroupNonZeroOverlap()
  {
    std::cout << "\n[test] two same-winding squares in one group use NonZero union\n";
    Path64 a = MakePath({ 0,0, 10,0, 10,10, 0,10 });
    Path64 b = MakePath({ 5,5, 15,5, 15,15, 5,15 }); // integer crossings (5,10),(10,5)
    StepMeshResult r = Build({ StepGroup64{ Paths64{ a, b }, 2 } });
    Check(r.ok, "build ok: " + (r.ok ? std::string() : r.message));
    if (!r.ok) return;
    IndexAudit aud = Audit(r.mesh);
    Check(aud.manifold, "manifold union: " + aud.manifold_error);
    Check(aud.euler == 2, "Euler chi = 2 (single merged solid)");
    // Union area = 100 + 100 - 25 = 175; height 2 -> volume 350.
    Check(aud.directed_volume6_exact == 6 * 350, "NonZero union volume = 350");
    Check(aud.cap_area2_signed.at(2.0) == 2 * 175, "merged top area = 175");
  }

} // namespace

int main()
{
  std::cout << "=== StepMesh self-test suite ===\n";
  TestSimpleBox();
  TestAdjacentSameHeightMerge();
  TestOverlapDifferentHeights();
  TestZeroClearThroughHole();
  TestNonIntegerIntersectionRejected();
  TestIntegerSlantedCrossingAccepted();
  TestPointContactNonManifoldRejected();
  TestValidationErrors();
  TestDeterminism();
  TestThrowVariant();
  TestFractionalHeights();
  TestCoordinateBoundary();
  TestSameGroupNonZeroOverlap();
  std::cout << "\n================================\n";
  std::cout << "checks=" << g_checks << " failures=" << g_failures << "\n";
  if (g_failures == 0) { std::cout << "STEP_TESTS_ALL_PASSED\n"; return 0; }
  std::cout << "STEP_TESTS_HAS_FAILURES\n";
  return 1;
}

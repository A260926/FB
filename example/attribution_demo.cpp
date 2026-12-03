// attribution_demo.cpp — End-to-end demonstration of the reverse
// surface-to-convex-hull attribution table.
//
// Scene (no OBJ import; everything is generated here):
//   * A groove (step/recess channel) built from TWO CONNECTED PRISMS:
//       prism A (left tall column): x[0,2] y[0,2] z[0,4]
//       prism B (right low slab) : x[2,6] y[0,2] z[0,1]
//     they share the contact patch x=2, y[0,2], z[0,1].  V-HACD is asked for
//     exactly two hulls and (on this simple axis-aligned shape) returns the
//     vertical split with hull 0 ~= A and hull 1 ~= B.
//   * Probe triangle #24 "spanning the boundary" (area hand-computable):
//       S0=(1,0.2,0.5) S1=(5,0.2,0.5) S2=(1,1.8,0.5), lying in z=0.5.
//     Total area = 3.2.  The nominal split plane x=2 cuts it into
//       hull-0 quad area 1.4 = 7/5  (ratio 7/16 = 0.4375)
//       hull-1 tri  area 1.8 = 9/5  (ratio 9/16 = 0.5625)
//     Primary = hull 1; conflict (two positive overlaps).
//   * Probe triangle #25 "edge-only":
//       E0=(3,2,1) E1=(5,2,1) E2=(4,2,2), sharing only the slab's
//       top/+Y edge E0-E1 with prism B -> zero positive area, unattributed,
//       EdgeContact diagnostic.
//   * Probe triangle #26 degenerate (three collinear points) -> flagged.
//
// The program runs the attribution twice through the SAME clipping core:
//   (1) against the exact two prism hulls (the hand-checkable reference,
//       with explicit PASS/FAIL and a translate+scale invariance check);
//   (2) against the REAL V-HACD output hull planes (the production path),
//       published through the generation-gated AttributionCache.
//
// Artifacts written to the output directory (default ./attribution_output,
// override with argv[1]):
//   attribution_table.json      full ordered table + hand-check verdict
//   groove_hulls.obj/.mtl      the REAL V-HACD blocks, unchanged geometry,
//                              each hull id with its own material color
//   groove_attribution.ply      real source triangles in input order,
//                              per-face RGB = primary-attribution color
//                              (gray=unattributed, magenta=degenerate)
//   groove_fragments.ply        every positive-area clipped fragment of the
//                              real run, colored by its hull id
//   handcheck_source_primary.ply  ideal-reference source triangles colored by
//                              primary/status (edge probe is gray)
//   handcheck_spanning_split.ply the two EXACT clipped pieces of probe #24
//                              colored hull0/hull1 — a color-only tool can
//                              compute 1.4 vs 1.8 from the PLY vertices
//
// Build/run: task_support/run_attribution_demo.sh
// (example/hull.cpp remains the minimal synchronous library smoke entry and
//  is built by task_support/baseline.sh unchanged.)

#include <cstdio>
#include <cstdint>
#include <cmath>
#include <string>
#include <vector>
#include <array>
#include <fstream>
#include <iomanip>
#include <filesystem>
#include <cstdlib>

#include "Attribution.h"
#define ENABLE_VHACD_IMPLEMENTATION 1
#include "VHACD.h"
#include "VHACDAttribution.h"

using namespace attr;

namespace fs = std::filesystem;

// ---------------------------------------------------------------------------
// Deterministic hull palette (ids are the GetConvexHull index order).
// ---------------------------------------------------------------------------
struct RGB { uint8_t r, g, b; };

static const RGB kPalette[] = {
    {222, 64, 64},    // hull 0 : red
    { 64, 120, 232},  // hull 1 : blue
    { 52, 178, 96},   // hull 2 : green
    {240, 170, 32},   // hull 3 : amber
    {168, 96, 224},   // hull 4 : purple
    { 32, 190, 190},  // hull 5 : teal
};
static const uint32_t kPaletteSize = sizeof(kPalette) / sizeof(kPalette[0]);

static RGB HullColor(uint32_t id) { return kPalette[id % kPaletteSize]; }
static RGB kColorUnattributed{110, 110, 110};
static RGB kColorDegenerate{255, 0, 255};

static std::string ColorCSS(const RGB& c) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "#%02x%02x%02x", c.r, c.g, c.b);
    return buf;
}

// ---------------------------------------------------------------------------
// Scene construction: two connected axis-aligned prisms (closed boxes).
// ---------------------------------------------------------------------------
struct Prism {
    const char* name;
    double x0, x1, y0, y1, z0, z1;
};

static const Prism kPrismA{"left tall column (prism A)", 0, 2, 0, 2, 0, 4};
static const Prism kPrismB{"right low slab (prism B)",  2, 6, 0, 2, 0, 1};

static void AppendBox(std::vector<Vec3>& pts,
                      std::vector<std::array<uint32_t, 3>>& tris,
                      const Prism& b) {
    uint32_t base = static_cast<uint32_t>(pts.size());
    pts.emplace_back(b.x0, b.y0, b.z0);  // 0
    pts.emplace_back(b.x1, b.y0, b.z0);  // 1
    pts.emplace_back(b.x1, b.y1, b.z0);  // 2
    pts.emplace_back(b.x0, b.y1, b.z0);  // 3
    pts.emplace_back(b.x0, b.y0, b.z1);  // 4
    pts.emplace_back(b.x1, b.y0, b.z1);  // 5
    pts.emplace_back(b.x1, b.y1, b.z1);  // 6
    pts.emplace_back(b.x0, b.y1, b.z1);  // 7
    // Outward winding.
    uint32_t f[][3] = {
        {0,3,2}, {0,2,1},  // -z
        {4,5,6}, {4,6,7},  // +z
        {0,1,5}, {0,5,4},  // -y
        {2,3,7}, {2,7,6},  // +y
        {0,4,7}, {0,7,3},  // -x
        {1,2,6}, {1,6,5},  // +x
    };
    for (const auto& t : f) tris.push_back({base + t[0], base + t[1], base + t[2]});
}

static Hull PrismHull(const Prism& b) {
    Hull h;
    AppendBox(h.vertices, h.faces, b);
    h.center = Vec3((b.x0 + b.x1) * 0.5, (b.y0 + b.y1) * 0.5, (b.z0 + b.z1) * 0.5);
    h.hasCenter = true;
    return h;
}

// Build the ordered query/source triangle list: 24 prism triangles first
// (A: indices 0..11, B: 12..23), then the three special probes.
struct Scene {
    std::vector<Vec3> points;
    std::vector<std::array<uint32_t, 3>> triangles;
    uint32_t iSpanning = 0;
    uint32_t iEdge = 0;
    uint32_t iDegenerate = 0;
};

static Scene BuildScene() {
    Scene s;
    AppendBox(s.points, s.triangles, kPrismA);
    AppendBox(s.points, s.triangles, kPrismB);

    s.iSpanning = static_cast<uint32_t>(s.triangles.size());
    s.points.emplace_back(1.0, 0.2, 0.5);  // S0
    s.points.emplace_back(5.0, 0.2, 0.5);  // S1
    s.points.emplace_back(1.0, 1.8, 0.5);  // S2
    s.triangles.push_back({static_cast<uint32_t>(s.points.size()) - 3,
                           static_cast<uint32_t>(s.points.size()) - 2,
                           static_cast<uint32_t>(s.points.size()) - 1});

    s.iEdge = static_cast<uint32_t>(s.triangles.size());
    s.points.emplace_back(3.0, 2.0, 1.0);  // E0 = edge endpoint on slab top/+Y edge
    s.points.emplace_back(5.0, 2.0, 1.0);  // E1
    s.points.emplace_back(4.0, 2.0, 2.0);  // E2 outward above
    s.triangles.push_back({static_cast<uint32_t>(s.points.size()) - 3,
                           static_cast<uint32_t>(s.points.size()) - 2,
                           static_cast<uint32_t>(s.points.size()) - 1});

    s.iDegenerate = static_cast<uint32_t>(s.triangles.size());
    s.points.emplace_back(0.5, 0.5, 0.5);
    s.points.emplace_back(1.5, 0.5, 0.5);
    s.points.emplace_back(2.5, 0.5, 0.5);  // collinear
    s.triangles.push_back({static_cast<uint32_t>(s.points.size()) - 3,
                           static_cast<uint32_t>(s.points.size()) - 2,
                           static_cast<uint32_t>(s.points.size()) - 1});
    return s;
}

// ---------------------------------------------------------------------------
// Writers.
// ---------------------------------------------------------------------------
struct PlyFace {
    std::array<uint32_t, 3> idx;
    RGB color;
};

static bool WritePLY(const std::string& path,
                     const std::vector<Vec3>& vertices,
                     const std::vector<PlyFace>& faces) {
    std::ofstream out(path);
    if (!out) { std::printf("  ERROR: cannot write %s\n", path.c_str()); return false; }
    out << "ply\nformat ascii 1.0\n";
    out << "comment reverse-attribution colored mesh\n";
    out << "element vertex " << vertices.size() << "\n";
    out << "property float x\nproperty float y\nproperty float z\n";
    out << "element face " << faces.size() << "\n";
    out << "property list uchar int vertex_indices\n";
    out << "property uchar red\nproperty uchar green\nproperty uchar blue\n";
    out << "end_header\n";
    out << std::fixed << std::setprecision(6);
    for (const Vec3& p : vertices) out << p.x << ' ' << p.y << ' ' << p.z << '\n';
    out << std::defaultfloat << std::setprecision(10);
    for (const PlyFace& f : faces) {
        out << "3 " << f.idx[0] << ' ' << f.idx[1] << ' ' << f.idx[2] << ' '
            << static_cast<int>(f.color.r) << ' ' << static_cast<int>(f.color.g) << ' '
            << static_cast<int>(f.color.b) << '\n';
    }
    return true;
}

static RGB PrimaryColor(const TriangleResult& t) {
    if (t.degenerate) return kColorDegenerate;
    if (t.unattributed || t.primaryHull == INVALID_HULL) return kColorUnattributed;
    return HullColor(t.primaryHull);
}

// PLY of the query triangles themselves, one face per input triangle in
// input order, colored by primary attribution / status.
static bool WriteSourcePrimaryPLY(const std::string& path, const Scene& scene,
                                  const Report& report) {
    std::vector<PlyFace> faces;
    faces.reserve(scene.triangles.size());
    for (uint32_t i = 0; i < scene.triangles.size(); ++i) {
        faces.push_back({scene.triangles[i], PrimaryColor(report[i])});
    }
    return WritePLY(path, scene.points, faces);
}

// PLY of every positive-area clipped fragment, colored by its hull.
static bool WriteFragmentPLY(const std::string& path, const Scene& scene,
                              const Report& report, const std::vector<Hull>& hulls,
                              const Options& opt) {
    std::vector<Vec3> verts;
    std::vector<PlyFace> faces;
    for (uint32_t ti = 0; ti < report.Count(); ++ti) {
        const TriangleResult& tr = report[ti];
        if (tr.degenerate || tr.overlaps.empty()) continue;
        const Vec3& A = scene.points[scene.triangles[ti][0]];
        const Vec3& B = scene.points[scene.triangles[ti][1]];
        const Vec3& C = scene.points[scene.triangles[ti][2]];
        for (const Overlap& o : tr.overlaps) {
            if (o.hullId >= hulls.size()) continue;
            ClipResult clip = ClipTriangleToHull(A, B, C, hulls[o.hullId], report.frame, opt);
            if (!clip.positive || clip.polygonWorld.size() < 3) continue;
            uint32_t base = static_cast<uint32_t>(verts.size());
            for (const Vec3& p : clip.polygonWorld) verts.push_back(p);
            RGB col = HullColor(o.hullId);
            for (size_t k = 1; k + 1 < clip.polygonWorld.size(); ++k) {
                faces.push_back({{base,
                                  base + static_cast<uint32_t>(k),
                                  base + static_cast<uint32_t>(k + 1)}, col});
            }
        }
    }
    return WritePLY(path, verts, faces);
}

// PLY containing ONLY the exact clipped pieces of the spanning probe (the
// hand-checkable color witness).
static bool WriteSpanningSplitPLY(const std::string& path, const Scene& scene,
                                  const Report& report, const std::vector<Hull>& hulls,
                                  const Options& opt) {
    const TriangleResult& tr = report[scene.iSpanning];
    const Vec3& A = scene.points[scene.triangles[scene.iSpanning][0]];
    const Vec3& B = scene.points[scene.triangles[scene.iSpanning][1]];
    const Vec3& C = scene.points[scene.triangles[scene.iSpanning][2]];
    std::vector<Vec3> verts;
    std::vector<PlyFace> faces;
    for (const Overlap& o : tr.overlaps) {
        ClipResult clip = ClipTriangleToHull(A, B, C, hulls[o.hullId], report.frame, opt);
        if (!clip.positive) continue;
        uint32_t base = static_cast<uint32_t>(verts.size());
        for (const Vec3& p : clip.polygonWorld) verts.push_back(p);
        RGB col = HullColor(o.hullId);
        for (size_t k = 1; k + 1 < clip.polygonWorld.size(); ++k) {
            faces.push_back({{base,
                              base + static_cast<uint32_t>(k),
                              base + static_cast<uint32_t>(k + 1)}, col});
        }
    }
    return WritePLY(path, verts, faces);
}

// The REAL V-HACD hull blocks as OBJ + MTL; geometry is copied verbatim from
// the solver output (the convex blocks keep the original results), only the
// per-hull material color is added.
static bool WriteHullOBJ(const std::string& objPath, const std::string& mtlName,
                         const std::vector<Hull>& hulls) {
    std::string mtlPath = objPath.substr(0, objPath.rfind('.')) + ".mtl";
    std::ofstream obj(objPath);
    std::ofstream mtl(mtlPath);
    if (!obj || !mtl) { std::printf("  ERROR: cannot write OBJ/MTL\n"); return false; }
    obj << "# Real V-HACD convex hulls (geometry unchanged), colored by hull id\n";
    obj << "mtllib " << mtlName << "\n";
    uint32_t vertexOffset = 0;
    for (uint32_t h = 0; h < hulls.size(); ++h) {
        const Hull& hull = hulls[h];
        obj << "o hull_" << h << "\n";
        obj << "usemtl hull_" << h << "\n";
        obj << std::fixed << std::setprecision(10);
        for (const Vec3& p : hull.vertices) obj << "v " << p.x << ' ' << p.y << ' ' << p.z << '\n';
        obj << std::defaultfloat;
        for (const auto& f : hull.faces) {
            obj << "f " << vertexOffset + f[0] + 1 << ' '
                       << vertexOffset + f[1] + 1 << ' '
                       << vertexOffset + f[2] + 1 << '\n';
        }
        vertexOffset += static_cast<uint32_t>(hull.vertices.size());

        RGB c = HullColor(h);
        double r = c.r / 255.0, g = c.g / 255.0, b = c.b / 255.0;
        mtl << "newmtl hull_" << h << "\n";
        mtl << "Kd " << r << ' ' << g << ' ' << b << "\n";
        mtl << "Ka 0.15 0.15 0.15\nKs 0.2 0.2 0.2\n";
        mtl << "illum 1\n\n";
    }
    return true;
}

// ---------------------------------------------------------------------------
// JSON table (hand-rolled, deterministic, ASCII numbers).
// ---------------------------------------------------------------------------
static const char* ContactKindName(Contact::Kind k) {
    switch (k) {
        case Contact::PointContact: return "point";
        case Contact::EdgeContact:  return "edge";
        case Contact::DegenerateClip: return "thin";
    }
    return "unknown";
}

static void WriteReportJSON(std::ofstream& j, const Report& r, const Scene& scene, int indent) {
    std::string pad(indent, ' ');
    std::string pad2(indent + 2, ' ');
    std::string pad3(indent + 4, ' ');
    j << pad << "{\n";
    j << pad2 << "\"generation\": " << r.generation << ",\n";
    j << pad2 << "\"hullCount\": " << r.hullCount << ",\n";
    j << pad2 << "\"frameScale\": " << std::setprecision(17) << r.frame.scale << std::defaultfloat << ",\n";
    j << pad2 << "\"options\": {\"planeEpsRel\": " << r.options.planeEpsRel
      << ", \"positiveAreaRel\": " << r.options.positiveAreaRel
      << ", \"degenerateRel\": " << r.options.degenerateRel << "},\n";
    j << pad2 << "\"triangles\": [\n";
    for (uint32_t i = 0; i < r.Count(); ++i) {
        const TriangleResult& t = r[i];
        double area = TriangleArea(scene.points[scene.triangles[i][0]],
                                   scene.points[scene.triangles[i][1]],
                                   scene.points[scene.triangles[i][2]]);
        j << pad3 << "{";
        j << "\"index\": " << t.index;
        j << ", \"sourceArea\": " << std::setprecision(12) << area;
        j << ", \"degenerate\": " << (t.degenerate ? "true" : "false");
        j << ", \"unattributed\": " << (t.unattributed ? "true" : "false");
        j << ", \"conflict\": " << (t.conflict ? "true" : "false");
        if (t.primaryHull == INVALID_HULL) j << ", \"primaryHull\": null";
        else j << ", \"primaryHull\": " << t.primaryHull;
        j << ", \"primaryRatio\": " << std::setprecision(12) << t.primaryRatio;
        j << ", \"overlaps\": [";
        for (size_t k = 0; k < t.overlaps.size(); ++k) {
            const Overlap& o = t.overlaps[k];
            if (k) j << ",";
            j << "{\"hull\": " << o.hullId << ", \"area\": " << std::setprecision(12) << o.area
              << ", \"ratio\": " << std::setprecision(12) << o.ratio << "}";
        }
        j << "], \"contacts\": [";
        for (size_t k = 0; k < t.contacts.size(); ++k) {
            const Contact& c = t.contacts[k];
            if (k) j << ",";
            j << "{\"hull\": " << c.hullId << ", \"kind\": \"" << ContactKindName(c.kind)
              << "\", \"area\": " << std::setprecision(6) << c.area << "}";
        }
        j << "]}";
        if (i + 1 < r.Count()) j << ",";
        j << "\n";
    }
    j << pad2 << "]\n";
    j << pad << "}\n";
}

static bool WriteJSON(const std::string& path, const Scene& scene,
                      const Report& ideal, const Report& real,
                      uint32_t realHullCount, uint32_t resolution,
                      bool handCheckPassed, const std::vector<std::string>& checkLines) {
    std::ofstream j(path);
    if (!j) { std::printf("  ERROR: cannot write %s\n", path.c_str()); return false; }
    j << std::setprecision(12);
    j << "{\n";
    j << "  \"tool\": \"vhacd-reverse-attribution-demo\",\n";
    j << "  \"description\": \"Source-triangle -> convex-hull positive-area attribution table\",\n";
    j << "  \"scene\": {\n";
    j << "    \"prismA\": {\"name\": \"" << kPrismA.name << "\", \"bounds\": [0,2,0,2,0,4]},\n";
    j << "    \"prismB\": {\"name\": \"" << kPrismB.name << "\", \"bounds\": [2,6,0,2,0,1]},\n";
    j << "    \"triangleOrder\": \"24 prism triangles (A 0..11, B 12..23), then probes\",\n";
    j << "    \"spanningProbeIndex\": " << scene.iSpanning << ",\n";
    j << "    \"edgeProbeIndex\": " << scene.iEdge << ",\n";
    j << "    \"degenerateProbeIndex\": " << scene.iDegenerate << "\n";
    j << "  },\n";
    j << "  \"palette\": [";
    for (uint32_t h = 0; h < kPaletteSize; ++h) {
        if (h) j << ",";
        RGB c = HullColor(h);
        j << "{\"hull\": " << h << ", \"rgb\": [" << (int)c.r << ',' << (int)c.g << ',' << (int)c.b << "]}";
    }
    j << "],\n";
    j << "  \"handCheck\": {\n";
    j << "    \"passed\": " << (handCheckPassed ? "true" : "false") << ",\n";
    j << "    \"spanning\": {\"triangleArea\": 3.2,\n";
    j << "      \"expectedOverlaps\": [{\"hull\": 0, \"area\": 1.4, \"ratio\": 0.4375},\n";
    j << "                         {\"hull\": 1, \"area\": 1.8, \"ratio\": 0.5625}],\n";
    j << "      \"expectedPrimary\": 1, \"expectedConflict\": true},\n";
    j << "    \"edgeProbe\": {\"expectedUnattributed\": true, \"expectedContactHull\": 1, \"expectedContactKind\": \"edge\"},\n";
    j << "    \"degenerateProbe\": {\"expectedDegenerate\": true},\n";
    j << "    \"checks\": [";
    for (size_t i = 0; i < checkLines.size(); ++i) {
        if (i) j << ",";
        j << "\"" << checkLines[i] << "\"";
    }
    j << "]\n  },\n";
    j << "  \"idealReference\":\n";
    WriteReportJSON(j, ideal, scene, 2);
    j << ",\n  \"vhacdReal\": {\n";
    j << "    \"solver\": \"VHACD::CreateVHACD (synchronous)\",\n";
    j << "    \"parameters\": {\"m_asyncACD\": false, \"m_maxConvexHulls\": 2, "
         "\"m_resolution\": " << resolution << ", \"m_shrinkWrap\": true},\n";
    j << "    \"snapshotHullCount\": " << realHullCount << ",\n";
    j << "    \"report\":\n";
    WriteReportJSON(j, real, scene, 4);
    j << "}\n";
    j << "}\n";
    return true;
}

// Long-format CSV reverse table for the rendering tool / scripts:
// one row per (source triangle, positive-area hull overlap); triangles with
// no positive overlap get a single status row (unattributed/degenerate).
static bool WriteCSV(const std::string& path, const Scene& scene, const Report& r) {
    std::ofstream csv(path);
    if (!csv) { std::printf("  ERROR: cannot write %s\n", path.c_str()); return false; }
    csv << "triangle_index,source_area,status,conflict,primary_hull,primary_ratio,"
           "hull_id,overlap_area,overlap_ratio\n";
    csv << std::fixed << std::setprecision(10);
    for (uint32_t i = 0; i < r.Count(); ++i) {
        const TriangleResult& t = r[i];
        double area = TriangleArea(scene.points[scene.triangles[i][0]],
                                   scene.points[scene.triangles[i][1]],
                                   scene.points[scene.triangles[i][2]]);
        const char* status = t.degenerate ? "degenerate"
                                          : (t.unattributed ? "unattributed" : "attributed");
        const char* conflict = t.conflict ? "true" : "false";
        auto prim = (t.primaryHull == INVALID_HULL) ? std::string("") : std::to_string(t.primaryHull);
        if (t.overlaps.empty()) {
            csv << i << ',' << area << ',' << status << ',' << conflict << ',' << prim
                << ',' << t.primaryRatio << ",,,\n";
        } else {
            for (const Overlap& o : t.overlaps) {
                csv << i << ',' << area << ',' << status << ',' << conflict << ',' << prim
                    << ',' << t.primaryRatio << ',' << o.hullId << ',' << o.area << ',' << o.ratio << '\n';
            }
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// Hand checks on the exact prism hulls + transform invariance.
// ---------------------------------------------------------------------------
static int g_checks = 0, g_failures = 0;
static void Check(bool cond, const std::string& msg, std::vector<std::string>* lines) {
    ++g_checks;
    if (cond) {
        std::printf("    [PASS] %s\n", msg.c_str());
        if (lines) lines->push_back(std::string("PASS: ") + msg);
    } else {
        ++g_failures;
        std::printf("    [FAIL] %s\n", msg.c_str());
        if (lines) lines->push_back(std::string("FAIL: ") + msg);
    }
}

static bool Near(double a, double b, double eps = 1e-8) { return std::fabs(a - b) <= eps; }

int main(int argc, char** argv) {
    std::string outDir = (argc > 1) ? argv[1] : "attribution_output";
    std::error_code ec;
    fs::create_directories(outDir, ec);
    if (ec) { std::printf("ERROR: cannot create output dir %s: %s\n", outDir.c_str(), ec.message().c_str()); return 2; }

    Scene scene = BuildScene();
    std::vector<Hull> idealHulls{PrismHull(kPrismA), PrismHull(kPrismB)};
    const Options opt;  // documented scale-relative rules

    std::printf("============================================================\n");
    std::printf(" V-HACD reverse attribution demo\n");
    std::printf("============================================================\n");
    std::printf("Scene: two connected prisms forming a groove\n");
    std::printf("  A %s bounds x[%.0f,%.0f] y[%.0f,%.0f] z[%.0f,%.0f]\n",
                kPrismA.name, kPrismA.x0,kPrismA.x1,kPrismA.y0,kPrismA.y1,kPrismA.z0,kPrismA.z1);
    std::printf("  B %s bounds x[%.0f,%.0f] y[%.0f,%.0f] z[%.0f,%.0f]\n",
                kPrismB.name, kPrismB.x0,kPrismB.x1,kPrismB.y0,kPrismB.y1,kPrismB.z0,kPrismB.z1);
    std::printf("Query triangles: %zu total (24 prism faces + spanning #%u + edge #%u + degenerate #%u)\n",
                scene.triangles.size(), scene.iSpanning, scene.iEdge, scene.iDegenerate);

    // ---- (1) Exact reference hulls: hand calculation + rule checks --------
    std::printf("\n-- (1) Attribution against the exact prism hulls (hand check) --\n");
    Report ideal = AttributeTriangles(scene.points, scene.triangles, idealHulls, opt, /*gen=*/1);

    std::vector<std::string> checkLines;
    const TriangleResult& sp = ideal[scene.iSpanning];
    std::printf("  spanning probe #%u: source area = %.4f (hand 3.2)\n", scene.iSpanning,
                TriangleArea(scene.points[scene.triangles[scene.iSpanning][0]],
                             scene.points[scene.triangles[scene.iSpanning][1]],
                             scene.points[scene.triangles[scene.iSpanning][2]]));
    for (const Overlap& o : sp.overlaps)
        std::printf("    hull %u: area=%.10f ratio=%.10f\n", o.hullId, o.area, o.ratio);
    std::printf("    primary=%u conflict=%s\n", sp.primaryHull, sp.conflict ? "YES" : "NO");

    Check(!sp.degenerate && sp.conflict && sp.overlaps.size() == 2,
          "spanning triangle has exactly two positive-area overlaps and a conflict flag", &checkLines);
    double a0 = -1, a1 = -1, r0 = -1, r1 = -1;
    for (const Overlap& o : sp.overlaps) {
        if (o.hullId == 0) { a0 = o.area; r0 = o.ratio; }
        if (o.hullId == 1) { a1 = o.area; r1 = o.ratio; }
    }
    Check(Near(a0, 1.4, 1e-9) && Near(r0, 0.4375, 1e-12),
          "spanning hull0 piece area 1.4 and ratio 7/16=0.4375", &checkLines);
    Check(Near(a1, 1.8, 1e-9) && Near(r1, 0.5625, 1e-12),
          "spanning hull1 piece area 1.8 and ratio 9/16=0.5625", &checkLines);
    Check(sp.primaryHull == 1, "deterministic primary = hull 1 (larger piece)", &checkLines);

    const TriangleResult& ed = ideal[scene.iEdge];
    std::printf("  edge probe #%u: unattributed=%d contacts=%zu\n", scene.iEdge, ed.unattributed, ed.contacts.size());
    for (const Contact& c : ed.contacts)
        std::printf("    contact hull %u kind=%s area=%.3e\n", c.hullId, ContactKindName(c.kind), c.area);
    Check(ed.unattributed && ed.overlaps.empty(),
          "edge-only triangle has NO positive-area overlap and is reported unattributed", &checkLines);
    Check(!ed.contacts.empty() && ed.contacts[0].hullId == 1 &&
          ed.contacts[0].kind == Contact::EdgeContact,
          "edge-only contact is classified as edge (point/edge contact is not positive area)", &checkLines);

    const TriangleResult& dg = ideal[scene.iDegenerate];
    Check(dg.degenerate && dg.primaryHull == INVALID_HULL,
          "degenerate probe is flagged independently and gets no primary", &checkLines);

    // Translation + uniform scale invariance of the whole ordered table.
    {
        Vec3 T(41.0, -17.5, 8.25);
        double k = 3.0;
        Scene moved = scene;
        for (Vec3& p : moved.points) p = p * k + T;
        std::vector<Hull> movedHulls;
        for (const Hull& h : idealHulls) {
            Hull g;
            for (const Vec3& p : h.vertices) g.vertices.push_back(p * k + T);
            g.faces = h.faces;
            g.center = h.center * k + T;
            g.hasCenter = true;
            movedHulls.push_back(std::move(g));
        }
        Report movedReport = AttributeTriangles(moved.points, moved.triangles, movedHulls, opt, 1);
        bool invariant = true;
        for (uint32_t i = 0; i < ideal.Count(); ++i) {
            const TriangleResult& a = ideal[i], & b = movedReport[i];
            if (a.degenerate != b.degenerate || a.unattributed != b.unattributed ||
                a.conflict != b.conflict || a.primaryHull != b.primaryHull ||
                a.overlaps.size() != b.overlaps.size()) { invariant = false; break; }
            for (size_t j = 0; j < a.overlaps.size(); ++j) {
                if (a.overlaps[j].hullId != b.overlaps[j].hullId ||
                    std::fabs(a.overlaps[j].ratio - b.overlaps[j].ratio) > 1e-12)
                    invariant = false;
            }
        }
        Check(invariant, "common translation + uniform scale keeps attribution and ratios within precision", &checkLines);
    }

    // ---- (2) Real V-HACD decomposition + attribution against real planes --
    std::printf("\n-- (2) V-HACD decomposition of the groove (synchronous) --\n");
    std::vector<double> meshPoints;
    std::vector<uint32_t> meshTris;
    // The solver consumes the groove mesh only: the first 24 query triangles
    // (same vertices as Scene's first 16 points).
    for (uint32_t i = 0; i < 16; ++i) {
        meshPoints.push_back(scene.points[i].x);
        meshPoints.push_back(scene.points[i].y);
        meshPoints.push_back(scene.points[i].z);
    }
    for (uint32_t i = 0; i < 24; ++i) {
        meshTris.push_back(scene.triangles[i][0]);
        meshTris.push_back(scene.triangles[i][1]);
        meshTris.push_back(scene.triangles[i][2]);
    }

    const uint32_t kResolution = 2000000;
    VHACD::IVHACD* solver = VHACD::CreateVHACD();
    VHACD::IVHACD::Parameters params;
    params.m_asyncACD = false;          // this example mirrors hull.cpp sync entry
    params.m_maxConvexHulls = 2;
    params.m_resolution = kResolution;
    params.m_maxRecursionDepth = 12;
    params.m_shrinkWrap = true;
    params.m_minEdgeLength = 1;

    AttributionCache cache;
    uint64_t gen = cache.BeginGeneration();
    bool computeOk = solver->Compute(meshPoints.data(), 16, meshTris.data(), 24, params);
    uint32_t nHulls = solver->GetNConvexHulls();
    std::printf("  Compute ok=%d, hulls=%u (resolution=%u)\n", computeOk, nHulls, kResolution);

    std::vector<Hull> realHulls;
    bool snapshotOk = SnapshotVHACDHulls(solver, realHulls);
    Check(computeOk && nHulls == 2 && snapshotOk && realHulls.size() == 2,
          "V-HACD produced a complete same-generation set of 2 real hulls", &checkLines);
    for (uint32_t h = 0; h < realHulls.size(); ++h) {
        const Hull& hh = realHulls[h];
        Vec3 mn = hh.vertices[0], mx = hh.vertices[0];
        for (const Vec3& p : hh.vertices) {
            mn.x = std::min(mn.x, p.x); mn.y = std::min(mn.y, p.y); mn.z = std::min(mn.z, p.z);
            mx.x = std::max(mx.x, p.x); mx.y = std::max(mx.y, p.y); mx.z = std::max(mx.z, p.z);
        }
        std::printf("  real hull %u: %zu verts %zu tris bbox (%.4f,%.4f,%.4f)-(%.4f,%.4f,%.4f) color %s\n",
                    h, hh.vertices.size(), hh.faces.size(),
                    mn.x, mn.y, mn.z, mx.x, mx.y, mx.z, ColorCSS(HullColor(h)).c_str());
    }

    std::vector<double> queryPoints;
    for (const Vec3& p : scene.points) { queryPoints.push_back(p.x); queryPoints.push_back(p.y); queryPoints.push_back(p.z); }
    std::vector<uint32_t> queryTris;
    for (const auto& t : scene.triangles) { queryTris.push_back(t[0]); queryTris.push_back(t[1]); queryTris.push_back(t[2]); }

    bool published = PublishSolverAttribution(cache, solver,
                                              queryPoints.data(), (uint32_t)scene.points.size(),
                                              queryTris.data(), (uint32_t)scene.triangles.size(),
                                              gen, opt);
    std::shared_ptr<const Report> real = cache.Query();
    Check(published && real != nullptr && real->Count() == scene.triangles.size() &&
          real->hullCount == nHulls,
          "attribution cache published for the current generation with input order + hull numbering", &checkLines);

    if (real) {
        std::printf("\n  Real-output attribution for the special probes:\n");
        for (uint32_t pi : {scene.iSpanning, scene.iEdge, scene.iDegenerate}) {
            const TriangleResult& t = (*real)[pi];
            std::printf("  #%u %s deg=%d unatt=%d conflict=%d primary=%s\n", pi,
                        pi == scene.iSpanning ? "SPANNING " : pi == scene.iEdge ? "EDGE     " : "DEGENERATE",
                        t.degenerate, t.unattributed, t.conflict,
                        t.primaryHull == INVALID_HULL ? "none" : std::to_string(t.primaryHull).c_str());
            for (const Overlap& o : t.overlaps)
                std::printf("      hull %u area=%.6f ratio=%.6f\n", o.hullId, o.area, o.ratio);
            for (const Contact& c : t.contacts)
                std::printf("      contact hull %u kind=%s\n", c.hullId, ContactKindName(c.kind));
        }
        const TriangleResult& rsp = (*real)[scene.iSpanning];
        Check(rsp.conflict && rsp.overlaps.size() >= 2,
              "real spanning probe is split across the real output hulls (conflict returned)", &checkLines);
        Check((*real)[scene.iDegenerate].degenerate,
              "degenerate probe stays flagged against the real hull run", &checkLines);
    }

    // ---- (3) Write artifacts ------------------------------------------------
    std::printf("\n-- (3) Writing colored artifacts to %s --\n", outDir.c_str());
    std::string pJSON = outDir + "/attribution_table.json";
    std::string pCSV  = outDir + "/attribution_table.csv";
    std::string pOBJ  = outDir + "/groove_hulls.obj";
    std::string pMTLName = "groove_hulls.mtl";
    std::string pRealSrc = outDir + "/groove_attribution.ply";
    std::string pRealFrag = outDir + "/groove_fragments.ply";
    std::string pIdealSrc = outDir + "/handcheck_source_primary.ply";
    std::string pSplit = outDir + "/handcheck_spanning_split.ply";

    bool jsonOk = WriteJSON(pJSON, scene, ideal, *real, nHulls, kResolution, g_failures == 0, checkLines);
    bool csvOk = WriteCSV(pCSV, scene, *real);
    bool objOk = WriteHullOBJ(pOBJ, pMTLName, realHulls);
    bool realSrcOk = WriteSourcePrimaryPLY(pRealSrc, scene, *real);
    bool realFragOk = WriteFragmentPLY(pRealFrag, scene, *real, realHulls, opt);
    bool idealSrcOk = WriteSourcePrimaryPLY(pIdealSrc, scene, ideal);
    bool splitOk = WriteSpanningSplitPLY(pSplit, scene, ideal, idealHulls, opt);
    std::printf("  %s  (%s)\n", jsonOk ? "wrote" : "FAILED", pJSON.c_str());
    std::printf("  %s  (long-format reverse table for render tools)\n", pCSV.c_str());
    std::printf("  %s + %s  (real V-HACD blocks, per-hull materials)\n", pOBJ.c_str(), (outDir + "/" + pMTLName).c_str());
    std::printf("  %s  (real source triangles colored by primary attribution)\n", pRealSrc.c_str());
    std::printf("  %s  (real clipped fragments colored by hull)\n", pRealFrag.c_str());
    std::printf("  %s  (ideal reference source colors; edge probe = gray)\n", pIdealSrc.c_str());
    std::printf("  %s  (exact 1.4 red / 1.8 blue hand-check split)\n", pSplit.c_str());

    // Release the solver; the cache already holds an immutable report snapshot.
    solver->Release();

    std::printf("\n============================================================\n");
    std::printf(" demo checks: %d passed, %d failed\n", g_checks - g_failures, g_failures);
    if (g_failures == 0)
        std::printf(" HAND CHECK PASSED — verify colors with:\n"
                    "   python3 task_support/verify_demo.py %s\n", outDir.c_str());
    else
        std::printf(" HAND CHECK FAILED\n");
    std::printf("============================================================\n");
    return (g_failures == 0 && jsonOk && csvOk && objOk && realSrcOk && realFragOk && idealSrcOk && splitOk) ? 0 : 1;
}

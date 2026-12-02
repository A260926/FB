/*
 * attribution_demo.cpp
 *
 * End-to-end demonstration of the reverse hull attribution table on a real
 * V-HACD decomposition.
 *
 * The scene is two connected prisms forming an L-shaped groove, built
 * directly in C++ (no OBJ import). V-HACD splits them into two convex hulls
 * whose shared cut plane does not line up exactly with the geometric seam,
 * and whose cut axis is chosen by the voxel grid. The demo therefore:
 *
 *   1. decomposes the closed groove mesh and measures the REAL cut plane,
 *   2. clips against the actual output half-space planes (never the idealized
 *      geometric seam),
 *   3. runs the attribution query over the source triangles plus four
 *      hand-checkable probe triangles, using the input ordering and the real
 *      hull ids,
 *   4. verifies every reported ratio against closed-form calculations,
 *   5. writes OBJ/PLY surface patches colored by primary hull.
 *
 * Probe triangles are query-only geometry: they are attributed against the
 * hulls of the groove decomposition but are not fed back into V-HACD, so they
 * cannot perturb the voxelization. The groove's own triangles are the exact
 * decomposition input and appear first, in input order.
 *
 * Outputs:
 *   build/attribution_colored.ply
 *   build/attribution_colored.obj
 */
#define ENABLE_VHACD_IMPLEMENTATION 1
#include "VHACD.h"
#include "HullAttribution.h"
#include "HullAttributionVHACD.h"

#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

using namespace hullattr;

namespace {

struct SceneMesh
{
    std::vector<Vec3> vertices;
    std::vector<std::array<uint32_t, 3>> triangles;

    uint32_t addVertex(const Vec3& v)
    {
        vertices.push_back(v);
        return static_cast<uint32_t>(vertices.size() - 1);
    }
    void addTriangle(uint32_t a, uint32_t b, uint32_t c)
    {
        triangles.push_back({ a, b, c });
    }
};

// L-shaped solid: lower prism [0,2]x[0,1] and upper prism [0,1]x[1,2],
// both extruded along z in [0,1]. Built as a closed triangle mesh (20 tris).
SceneMesh buildLGrooveMesh()
{
    SceneMesh mesh;
    const double polygon[6][2] = {
        {0, 0}, {2, 0}, {2, 1}, {1, 1}, {1, 2}, {0, 2}
    };
    for (int z = 0; z < 2; ++z)
    {
        for (const auto& xy : polygon)
        {
            mesh.addVertex(Vec3(xy[0], xy[1], static_cast<double>(z)));
        }
    }
    for (int i = 1; i < 5; ++i) // bottom and top fans
    {
        mesh.addTriangle(0, i, i + 1);
        mesh.addTriangle(6, 7 + i, 6 + i);
    }
    for (int i = 0; i < 6; ++i) // side quads
    {
        const int j = (i + 1) % 6;
        mesh.addTriangle(i, j, 6 + j);
        mesh.addTriangle(i, 6 + j, 6 + i);
    }
    return mesh;
}

struct CutPlane
{
    int axis;       // 0=x, 1=y (the demo tolerates either cut direction)
    double value;   // face constant along that axis
};

// Finds the separating plane shared by the two hulls: the same axis-aligned
// constant appears in both hulls, but with opposing inward normals (one hull
// is on each side). Merely coincident outer faces (same side for both hulls)
// are rejected this way.
bool findCutPlane(const std::vector<ConvexHullModel>& hulls, CutPlane& cut)
{
    if (hulls.size() != 2)
    {
        return false;
    }
    const double tol = 1.0e-6;
    for (int axis = 0; axis < 2; ++axis)
    {
        for (const Plane& p0 : hulls[0].planes)
        {
            if (std::abs(p0.n[axis]) < 1.0 - tol)
            {
                continue;
            }
            const double constant = -p0.d / p0.n[axis];
            for (const Plane& p1 : hulls[1].planes)
            {
                if (std::abs(p1.n[axis]) < 1.0 - tol)
                {
                    continue;
                }
                const double other = -p1.d / p1.n[axis];
                if (std::abs(other - constant) < 1.0e-9 &&
                    p0.n[axis] * p1.n[axis] < 0.0) // opposing sides
                {
                    cut.axis = axis;
                    cut.value = constant;
                    return true;
                }
            }
        }
    }
    return false;
}

// Axis-aligned box extents of one hull model, read from its six face planes.
struct BoxBounds
{
    Vec3 lo{ 0, 0, 0 };
    Vec3 hi{ 0, 0, 0 };
};

bool hullBounds(const ConvexHullModel& hull, BoxBounds& bounds)
{
    const double tol = 1.0e-6;
    bool seen[3] = { false, false, false };
    for (const Plane& plane : hull.planes)
    {
        for (int axis = 0; axis < 3; ++axis)
        {
            if (std::abs(std::abs(plane.n[axis]) - 1.0) > tol)
            {
                continue;
            }
            const double constant = -plane.d / plane.n[axis];
            if (plane.n[axis] > 0.0) // interior axis coordinate >= constant
            {
                bounds.lo[axis] = constant;
                seen[axis] = true;
            }
            else
            {
                bounds.hi[axis] = constant;
                seen[axis] = true;
            }
        }
    }
    return seen[0] && seen[1] && seen[2];
}

struct ExtraTriangles
{
    uint32_t splitIndex;      // crosses the cut, 3/4 + 1/4
    uint32_t edgeOnlyIndex;   // touches one hull along one edge only
    uint32_t coplanarIndex;   // lies on the shared cut plane, conflict
    uint32_t degenerateIndex; // collinear vertices
};

// Builds the four probe triangles from the MEASURED cut plane so every
// expected area is a simple rational number. `other` is the in-plane axis
// perpendicular to the cut axis, and z is fixed.
ExtraTriangles addProbeTriangles(SceneMesh& mesh,
                                 const CutPlane& cut,
                                 const BoxBounds& rightHullBounds)
{
    ExtraTriangles ids;
    const int axis = cut.axis;
    const int other = axis == 0 ? 1 : 0;
    auto point = [&](double along, double across, double z) -> Vec3 {
        Vec3 v;
        v[axis] = along;
        v[other] = across;
        v[2] = z;
        return v;
    };

    ids.splitIndex = static_cast<uint32_t>(mesh.triangles.size());
    {
        // Base edge 0.5 below the cut, apex 0.5 above it: the cut line is
        // exactly halfway up, giving lower 3/4 and upper 1/4 by area.
        const Vec3 a = point(cut.value - 0.5, 0.5, 1.0);
        const Vec3 b = point(cut.value - 0.5, 1.5, 1.0);
        const Vec3 c = point(cut.value + 0.5, 0.5, 1.0);
        const uint32_t i0 = mesh.addVertex(a);
        const uint32_t i1 = mesh.addVertex(b);
        const uint32_t i2 = mesh.addVertex(c);
        mesh.addTriangle(i0, i1, i2);
    }

    ids.edgeOnlyIndex = static_cast<uint32_t>(mesh.triangles.size());
    {
        // One edge lies on the right hull's top cap (along the non-cut,
        // non-z axis); the triangle extends past it into empty groove space,
        // so only that edge can touch a hull.
        const int capAxis = other; // cap normal points along the in-plane axis
        const double cap = rightHullBounds.hi[capAxis];
        const double along0 = rightHullBounds.lo[axis] + 0.25;
        const double along1 = rightHullBounds.hi[axis] - 0.25;
        const Vec3 a = point(along0, cap, 1.0);
        const Vec3 b = point(along1, cap, 1.0);
        const Vec3 c = point(0.5 * (along0 + along1), cap + 0.3, 1.0);
        const uint32_t i0 = mesh.addVertex(a);
        const uint32_t i1 = mesh.addVertex(b);
        const uint32_t i2 = mesh.addVertex(c);
        mesh.addTriangle(i0, i1, i2);
    }

    ids.coplanarIndex = static_cast<uint32_t>(mesh.triangles.size());
    {
        // In the shared cut plane, within both hull footprints: each hull
        // covers its full area, a genuine overlap conflict.
        const Vec3 a = point(cut.value, 0.2, 0.2);
        const Vec3 b = point(cut.value, 0.8, 0.2);
        const Vec3 c = point(cut.value, 0.2, 0.8);
        const uint32_t i0 = mesh.addVertex(a);
        const uint32_t i1 = mesh.addVertex(b);
        const uint32_t i2 = mesh.addVertex(c);
        mesh.addTriangle(i0, i1, i2);
    }

    ids.degenerateIndex = static_cast<uint32_t>(mesh.triangles.size());
    {
        const Vec3 a = point(cut.value - 0.8, 0.3, 1.0);
        const Vec3 b = point(cut.value - 0.2, 0.3, 1.0);
        const Vec3 c = point(cut.value - 0.5, 0.3, 1.0);
        const uint32_t i0 = mesh.addVertex(a);
        const uint32_t i1 = mesh.addVertex(b);
        const uint32_t i2 = mesh.addVertex(c);
        mesh.addTriangle(i0, i1, i2);
    }
    return ids;
}

std::vector<double> flattenPoints(const SceneMesh& mesh)
{
    std::vector<double> out;
    out.reserve(mesh.vertices.size() * 3);
    for (const Vec3& v : mesh.vertices)
    {
        out.push_back(v.x);
        out.push_back(v.y);
        out.push_back(v.z);
    }
    return out;
}

std::vector<uint32_t> flattenTriangles(const SceneMesh& mesh)
{
    std::vector<uint32_t> out;
    out.reserve(mesh.triangles.size() * 3);
    for (const auto& t : mesh.triangles)
    {
        out.push_back(t[0]);
        out.push_back(t[1]);
        out.push_back(t[2]);
    }
    return out;
}

const char* statusName(TriangleStatus status)
{
    switch (status)
    {
        case TriangleStatus::PositiveArea: return "positive-area";
        case TriangleStatus::Unattributed: return "unattributed";
        case TriangleStatus::Degenerate:   return "degenerate";
    }
    return "?";
}

void printRow(const TriangleAttribution& row)
{
    std::printf("  tri %2u: status=%-13s area=%.6f primary=%d conflict=%d overlaps=",
                row.triangleIndex, statusName(row.status), row.sourceArea,
                row.primaryHull, static_cast<int>(row.conflict));
    if (row.overlaps.empty())
    {
        std::printf("none\n");
        return;
    }
    for (const auto& o : row.overlaps)
    {
        std::printf("{hull %u area %.6f ratio %.6f} ", o.hullId, o.area, o.ratio);
    }
    std::printf("\n");
}

Vec3 hullColor(uint32_t hullId)
{
    static const Vec3 palette[] = {
        Vec3(0.90, 0.15, 0.15), // hull 0: red
        Vec3(0.15, 0.35, 0.90), // hull 1: blue
        Vec3(0.20, 0.75, 0.30)
    };
    return palette[hullId < 3 ? hullId : 2];
}

struct ColoredVertex { Vec3 position; Vec3 color; };

// Every positive-area overlap becomes a clipped, fan-triangulated patch in the
// owning hull's color; unattributed triangles are kept whole in gray.
std::vector<ColoredVertex> buildExportGeometry(
    const SceneMesh& mesh,
    const AttributionTable& table,
    const std::vector<ConvexHullModel>& hulls,
    size_t& degenerateCount)
{
    std::vector<ColoredVertex> out;
    degenerateCount = 0;
    const Vec3 gray(0.55, 0.55, 0.55);

    for (const auto& row : table.rows())
    {
        const auto& tri = mesh.triangles[row.triangleIndex];
        if (row.status == TriangleStatus::Degenerate)
        {
            ++degenerateCount;
            continue;
        }
        if (row.status == TriangleStatus::Unattributed)
        {
            for (uint32_t k : tri)
            {
                out.push_back({ mesh.vertices[k], gray });
            }
            continue;
        }
        for (const auto& overlap : row.overlaps)
        {
            const ConvexHullModel& hull = hulls[overlap.hullId];
            const std::vector<Vec3> polygon =
                queryOverlapPolygon(mesh.vertices, tri, hull);
            if (polygon.size() < 3)
            {
                continue;
            }
            const Vec3 color = hullColor(overlap.hullId);
            for (size_t k = 1; k + 1 < polygon.size(); ++k)
            {
                out.push_back({ polygon[0], color });
                out.push_back({ polygon[k], color });
                out.push_back({ polygon[k + 1], color });
            }
        }
    }
    return out;
}

void writePly(const std::string& path, const std::vector<ColoredVertex>& faces)
{
    std::ofstream f(path);
    const size_t faceCount = faces.size() / 3;
    f << "ply\nformat ascii 1.0\n";
    f << "comment reverse hull attribution, face color = owning hull\n";
    f << "element vertex " << faces.size() << "\n";
    f << "property float x\nproperty float y\nproperty float z\n";
    f << "element face " << faceCount << "\n";
    f << "property list uchar int vertex_indices\n";
    f << "property uchar red\nproperty uchar green\nproperty uchar blue\n";
    f << "end_header\n";
    for (const auto& cv : faces)
    {
        f << cv.position.x << ' ' << cv.position.y << ' ' << cv.position.z << '\n';
    }
    for (size_t i = 0; i < faceCount; ++i)
    {
        const Vec3& c = faces[3 * i].color;
        f << "3 " << 3 * i << ' ' << 3 * i + 1 << ' ' << 3 * i + 2 << ' '
          << static_cast<int>(c.x * 255) << ' '
          << static_cast<int>(c.y * 255) << ' '
          << static_cast<int>(c.z * 255) << '\n';
    }
}

void writeObj(const std::string& path, const std::vector<ColoredVertex>& faces)
{
    std::ofstream f(path);
    f << "# reverse hull attribution; vertex colors encode the owning hull\n";
    f << "# red=hull0 blue=hull1 gray=unattributed\n";
    for (const auto& cv : faces)
    {
        f << "v " << cv.position.x << ' ' << cv.position.y << ' ' << cv.position.z
          << ' ' << cv.color.x << ' ' << cv.color.y << ' ' << cv.color.z << '\n';
    }
    for (size_t i = 0; i < faces.size(); i += 3)
    {
        f << "f " << i + 1 << ' ' << i + 2 << ' ' << i + 3 << '\n';
    }
}

bool nearlyEqual(double a, double b, double tol = 1.0e-7)
{
    return std::abs(a - b) <= tol * std::max(1.0, std::max(std::abs(a), std::abs(b)));
}

void check(bool condition, const std::string& message, int& failures)
{
    std::printf("  [%s] %s\n", condition ? "PASS" : "FAIL", message.c_str());
    if (!condition)
    {
        ++failures;
    }
}

std::vector<ConvexHullModel> decompose(const SceneMesh& mesh,
                                       VHACD::IVHACD* solver)
{
    const auto points = flattenPoints(mesh);
    const auto indices = flattenTriangles(mesh);
    VHACD::IVHACD::Parameters params;
    params.m_asyncACD = false;
    params.m_resolution = 27000;   // clean axis-aligned voxel hulls
    params.m_maxConvexHulls = 2;
    params.m_shrinkWrap = false;   // hull faces stay on voxel grid planes
    const bool ok = solver->Compute(points.data(),
                                    static_cast<uint32_t>(mesh.vertices.size()),
                                    indices.data(),
                                    static_cast<uint32_t>(mesh.triangles.size()),
                                    params);
    assert(ok);
    const double sceneScale = computeSceneScale(mesh.vertices);
    return convertAllHulls(*solver, sceneScale);
}

SceneMesh transformMesh(const SceneMesh& mesh, double scale, const Vec3& shift)
{
    SceneMesh out;
    for (const Vec3& v : mesh.vertices)
    {
        out.vertices.push_back(Vec3(v.x * scale + shift.x,
                                    v.y * scale + shift.y,
                                    v.z * scale + shift.z));
    }
    out.triangles = mesh.triangles;
    return out;
}

} // namespace

int main()
{
    int failures = 0;

    // ---- 1. Decompose the closed groove mesh (the real V-HACD input) -------
    SceneMesh groove = buildLGrooveMesh();
    assert(groove.triangles.size() == 20);

    VHACD::IVHACD* solver = VHACD::CreateVHACD();
    std::vector<ConvexHullModel> hulls = decompose(groove, solver);

    CutPlane cut;
    if (!findCutPlane(hulls, cut))
    {
        std::printf("unexpected hull structure; cannot locate shared cut plane\n");
        solver->Release();
        return 2;
    }
    BoxBounds rightBounds;
    if (!hullBounds(hulls[1], rightBounds))
    {
        std::printf("hull 1 is not an axis-aligned box at this resolution\n");
        solver->Release();
        return 2;
    }

    const char* axisName[2] = { "x", "y" };
    std::printf("V-HACD produced %zu hulls\n", hulls.size());
    std::printf("measured shared cut plane: %s = %.9f (geometric seam %s = 1, "
                "voxel deviation %.6f)\n\n",
                axisName[cut.axis], cut.value, axisName[cut.axis], cut.value - 1.0);

    // ---- 2. Query mesh = source triangles (input order) + probe triangles --
    SceneMesh query = groove;
    const ExtraTriangles ids = addProbeTriangles(query, cut, rightBounds);
    std::printf("query mesh: %zu source triangles first, then 4 probes "
                "(%zu total, %zu vertices)\n\n",
                groove.triangles.size(), query.triangles.size(),
                query.vertices.size());

    const AttributionTable table = buildAttributionTable(
        query.vertices, query.triangles.data(), query.triangles.size(),
        hulls, /*generation*/ 1);

    // ---- 3. Every real source triangle must be covered (no nearest-point) --
    int sourceConflicts = 0;
    for (uint32_t i = 0; i < groove.triangles.size(); ++i)
    {
        if (table.rows()[i].status != TriangleStatus::PositiveArea)
        {
            std::printf("  FAIL: source triangle %u is not positively covered\n", i);
            ++failures;
        }
        if (table.rows()[i].conflict)
        {
            ++sourceConflicts;
        }
    }
    check(failures == 0, "all 20 decomposition-input triangles have positive-area hull coverage",
          failures);
    std::printf("  (source triangles crossing the cut are honestly conflict-flagged: %d)\n\n",
                sourceConflicts);

    std::printf("attribution of the four hand-checkable probe triangles:\n");
    printRow(table.rows()[ids.splitIndex]);
    printRow(table.rows()[ids.edgeOnlyIndex]);
    printRow(table.rows()[ids.coplanarIndex]);
    printRow(table.rows()[ids.degenerateIndex]);
    std::printf("\n");

    // ---- 4. Closed-form expectations ---------------------------------------
    const auto& splitRow = table.rows()[ids.splitIndex];
    check(splitRow.status == TriangleStatus::PositiveArea,
          "split probe is covered", failures);
    check(splitRow.overlaps.size() == 2,
          "split probe meets both hulls", failures);
    check(splitRow.overlaps[0].hullId == 0 &&
          nearlyEqual(splitRow.overlaps[0].ratio, 0.75),
          "hull 0 covers the lower 3/4 (formula: 1 - u0^2, u0 = 1/2)",
          failures);
    check(splitRow.overlaps[1].hullId == 1 &&
          nearlyEqual(splitRow.overlaps[1].ratio, 0.25),
          "hull 1 covers the upper 1/4 (formula: u0^2, u0 = 1/2)",
          failures);
    check(splitRow.primaryHull == 0 && !splitRow.conflict,
          "primary is hull 0; a disjoint partition is not a conflict", failures);
    std::printf("       split probe area %.6f = 1/2 * base 1 * height 1\n\n",
                splitRow.sourceArea);

    const auto& edgeRow = table.rows()[ids.edgeOnlyIndex];
    check(edgeRow.status == TriangleStatus::Unattributed,
          "edge-only contact over the groove is unattributed", failures);
    check(edgeRow.overlaps.empty() && edgeRow.primaryHull == -1,
          "no nearest-point hull is fabricated", failures);
    std::printf("       edge-only probe area %.6f = 1/2 * 0.5 * 0.3\n\n",
                edgeRow.sourceArea);

    const auto& coplanarRow = table.rows()[ids.coplanarIndex];
    check(coplanarRow.overlaps.size() == 2,
          "cut-plane probe is covered by both hulls", failures);
    check(coplanarRow.overlaps[0].ratio > 0.999 &&
          coplanarRow.overlaps[1].ratio > 0.999,
          "each hull covers its full area", failures);
    check(coplanarRow.conflict && coplanarRow.primaryHull == 0,
          "overlap conflict flagged; deterministic primary is hull 0",
          failures);
    std::printf("       cut-plane probe area %.6f = 1/2 * 0.6 * 0.6\n\n",
                coplanarRow.sourceArea);

    check(table.rows()[ids.degenerateIndex].status == TriangleStatus::Degenerate,
          "degenerate probe flagged independently", failures);

    // ---- 5. Translation / uniform scale invariance -------------------------
    const double scale = 2.5;
    const Vec3 translation(7.0, -3.0, 4.25);
    const SceneMesh scaledGroove = transformMesh(groove, scale, translation);
    const std::vector<ConvexHullModel> scaledHulls = decompose(scaledGroove, solver);
    const SceneMesh scaledQuery = transformMesh(query, scale, translation);
    const AttributionTable scaledTable = buildAttributionTable(
        scaledQuery.vertices, scaledQuery.triangles.data(),
        scaledQuery.triangles.size(), scaledHulls, 1);

    bool invarianceOk = table.rows().size() == scaledTable.rows().size();
    for (size_t i = 0; invarianceOk && i < table.rows().size(); ++i)
    {
        const auto& a = table.rows()[i];
        const auto& b = scaledTable.rows()[i];
        if (a.status != b.status || a.primaryHull != b.primaryHull ||
            a.conflict != b.conflict ||
            a.overlaps.size() != b.overlaps.size())
        {
            invarianceOk = false;
            break;
        }
        for (size_t k = 0; k < a.overlaps.size(); ++k)
        {
            if (a.overlaps[k].hullId != b.overlaps[k].hullId ||
                !nearlyEqual(a.overlaps[k].ratio, b.overlaps[k].ratio, 1.0e-9))
            {
                invarianceOk = false;
            }
        }
    }
    check(invarianceOk,
          "common translation and uniform scale preserve attribution and ratios",
          failures);

    // ---- 6. Colored export from the primary attribution --------------------
    size_t degenerateCount = 0;
    const auto exportFaces = buildExportGeometry(query, table, hulls,
                                                 degenerateCount);
    writePly("build/attribution_colored.ply", exportFaces);
    writeObj("build/attribution_colored.obj", exportFaces);
    std::printf("\nwrote build/attribution_colored.ply and .obj "
                "(%zu colored faces, %zu degenerate triangles omitted)\n",
                exportFaces.size() / 3, degenerateCount);

    solver->Release();
    std::printf("\n%s\n", failures == 0 ? "ALL DEMO CHECKS PASSED"
                                        : "DEMO CHECKS FAILED");
    return failures == 0 ? 0 : 1;
}

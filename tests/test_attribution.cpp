/*
 * Unit tests for the reverse hull attribution library. These use exact,
 * hand-built half-space boxes (not V-HACD output) so that every expected area
 * is a simple rational number that can be checked by hand.
 */
#include "HullAttribution.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace hullattr;

namespace {

int g_failures = 0;
int g_checks = 0;

void report(bool ok, const std::string& message)
{
    ++g_checks;
    if (!ok)
    {
        ++g_failures;
        std::printf("  FAIL: %s\n", message.c_str());
    }
}

#define CHECK(cond) report((cond), std::string(#cond) + " @ " + __FILE__ + \
                           ":" + std::to_string(__LINE__))

bool near(double a, double b, double relTol = 1.0e-9)
{
    const double scale = std::max({ 1.0, std::abs(a), std::abs(b) });
    return std::abs(a - b) <= relTol * scale;
}

// Axis-aligned box as six half-spaces with interior satisfying n.p+d >= 0.
ConvexHullModel boxHull(uint32_t id,
                        double x0, double y0, double z0,
                        double x1, double y1, double z1)
{
    ConvexHullModel hull;
    hull.hullId = id;
    hull.planes = {
        { Vec3( 1, 0, 0), -x0 },  // x >= x0
        { Vec3(-1, 0, 0),  x1 },  // x <= x1
        { Vec3( 0, 1, 0), -y0 },  // y >= y0
        { Vec3( 0,-1, 0),  y1 },  // y <= y1
        { Vec3( 0, 0, 1), -z0 },  // z >= z0
        { Vec3( 0, 0,-1),  z1 }   // z <= z1
    };
    return hull;
}

struct Mesh {
    std::vector<Vec3> verts;
    std::vector<std::array<uint32_t, 3>> tris;
};

AttributionTable run(const Mesh& mesh,
                     const std::vector<ConvexHullModel>& hulls,
                     const AttributionOptions& options = AttributionOptions())
{
    return buildAttributionTable(mesh.verts, mesh.tris.data(),
                                 mesh.tris.size(), hulls, 1, options);
}

const TriangleAttribution* findRow(const AttributionTable& table, uint32_t tri)
{
    return &table.rows()[tri];
}

// Two L-shaped prisms as exact boxes:
// L = [0,2] x [0,1] x [0,1], U = [0,1] x [1,2] x [0,1].
std::vector<ConvexHullModel> lShapeHulls()
{
    return {
        boxHull(0, 0, 0, 0, 2, 1, 1),
        boxHull(1, 0, 1, 0, 1, 2, 1)
    };
}

void testHandComputedSplit()
{
    std::printf("testHandComputedSplit\n");
    Mesh mesh;
    // Triangle spanning the boundary y=1:
    // V0=(0,.5), V1=(2,.5), V2=(0,1.5) in the z=.5 plane. Area = 1.
    mesh.verts = { Vec3(0, .5, .5), Vec3(2, .5, .5), Vec3(0, 1.5, .5) };
    mesh.tris = { { 0, 1, 2 } };

    auto table = run(mesh, lShapeHulls());
    const auto* row = findRow(table, 0);

    CHECK(row->status == TriangleStatus::PositiveArea);
    CHECK(near(row->sourceArea, 1.0));
    CHECK(row->overlaps.size() == 2);
    // Lower quad area 3/4 in hull 0, upper triangle area 1/4 in hull 1.
    CHECK(near(row->overlaps[0].hullId, 0.0));
    CHECK(near(row->overlaps[0].area, 0.75));
    CHECK(near(row->overlaps[0].ratio, 0.75));
    CHECK(near(row->overlaps[1].hullId, 1.0));
    CHECK(near(row->overlaps[1].area, 0.25));
    CHECK(near(row->overlaps[1].ratio, 0.25));
    // Partition is disjoint: no conflict, deterministic primary is hull 0.
    CHECK(row->primaryHull == 0);
    CHECK(row->conflict == false);
}

void testEdgeOnlyContactIsUnattributed()
{
    std::printf("testEdgeOnlyContactIsUnattributed\n");
    Mesh mesh;
    // Triangle over the groove (x>1, y>1) that only shares one edge with
    // hull 0 (the edge y=1, x in [1,2]) and one point with hull 1.
    mesh.verts = { Vec3(1, 1, .5), Vec3(2, 1, .5), Vec3(1.5, 1.5, .5) };
    mesh.tris = { { 0, 1, 2 } };

    auto table = run(mesh, lShapeHulls());
    const auto* row = findRow(table, 0);

    CHECK(near(row->sourceArea, 0.25));
    CHECK(row->status == TriangleStatus::Unattributed);
    CHECK(row->overlaps.empty());   // edge/point contact is not positive area
    CHECK(row->primaryHull == -1);  // no nearest-point fill-in
    CHECK(row->conflict == false);
}

void testDegenerateTriangle()
{
    std::printf("testDegenerateTriangle\n");
    Mesh mesh;
    mesh.verts = { Vec3(0, .2, .5), Vec3(1, .2, .5), Vec3(.5, .2, .5) };
    mesh.tris = { { 0, 1, 2 } };

    auto table = run(mesh, lShapeHulls());
    const auto* row = findRow(table, 0);

    CHECK(row->status == TriangleStatus::Degenerate);
    CHECK(row->overlaps.empty());
    CHECK(row->primaryHull == -1);
}

void testCoplanarFaceIsCovered()
{
    std::printf("testCoplanarFaceIsCovered\n");
    Mesh mesh;
    // Triangle lying exactly in the hull 0 boundary plane y=1, fully inside
    // hull 0's other bounds. Coplanar contact still has positive area.
    mesh.verts = { Vec3(1, 1, .5), Vec3(2, 1, .5), Vec3(1.5, 1, .75) };
    mesh.tris = { { 0, 1, 2 } };

    auto table = run(mesh, lShapeHulls());
    const auto* row = findRow(table, 0);

    CHECK(row->status == TriangleStatus::PositiveArea);
    CHECK(row->overlaps.size() == 1);
    CHECK(row->overlaps[0].hullId == 0);
    CHECK(near(row->overlaps[0].ratio, 1.0, 1.0e-8));
    CHECK(row->primaryHull == 0);
}

void testOverlapConflictAndPrimary()
{
    std::printf("testOverlapConflictAndPrimary\n");
    // Two boxes with a genuine overlap band y in [.75, 1.25].
    std::vector<ConvexHullModel> hulls = {
        boxHull(0, 0, 0, 0, 2, 1.25, 1),
        boxHull(1, 0, .75, 0, 1, 2, 1)
    };
    Mesh mesh;
    mesh.verts = { Vec3(0, .5, .5), Vec3(1, .5, .5), Vec3(0, 1.5, .5) };
    mesh.tris = { { 0, 1, 2 } }; // area 0.5

    auto table = run(mesh, hulls);
    const auto* row = findRow(table, 0);

    CHECK(row->status == TriangleStatus::PositiveArea);
    CHECK(row->overlaps.size() == 2);
    // Hull 0 covers 0.46875 (ratio .9375), hull 1 covers .28125 (ratio .5625).
    CHECK(near(row->overlaps[0].area, 0.46875));
    CHECK(near(row->overlaps[0].ratio, 0.9375));
    CHECK(near(row->overlaps[1].area, 0.28125));
    CHECK(near(row->overlaps[1].ratio, 0.5625));
    CHECK(row->primaryHull == 0);
    CHECK(row->conflict == true);   // covered area sum 0.75 > source 0.5
}

void testPrimaryTieBreaksToLowestHullId()
{
    std::printf("testPrimaryTieBreaksToLowestHullId\n");
    std::vector<ConvexHullModel> hulls = {
        boxHull(0, 0, 0, 0, 1, 1, 1),
        boxHull(1, 0, 0, 0, 1, 1, 1) // identical hull, same coverage
    };
    Mesh mesh;
    mesh.verts = { Vec3(0, 0, 0), Vec3(1, 0, 0), Vec3(0, 1, 0) };
    mesh.tris = { { 0, 1, 2 } };

    auto table = run(mesh, hulls);
    const auto* row = findRow(table, 0);

    CHECK(row->overlaps.size() == 2);
    CHECK(near(row->overlaps[0].ratio, 1.0));
    CHECK(near(row->overlaps[1].ratio, 1.0));
    CHECK(row->primaryHull == 0); // exact tie -> lowest hull id
    CHECK(row->conflict == true);
}

void testUnattributedTriangle()
{
    std::printf("testUnattributedTriangle\n");
    Mesh mesh;
    // Floating triangle well outside both L prisms.
    mesh.verts = { Vec3(5, 5, 5), Vec3(6, 5, 5), Vec3(5, 6, 5) };
    mesh.tris = { { 0, 1, 2 } };

    auto table = run(mesh, lShapeHulls());
    const auto* row = findRow(table, 0);

    CHECK(row->status == TriangleStatus::Unattributed);
    CHECK(row->overlaps.empty());
    CHECK(row->primaryHull == -1);
}

void testTranslationAndScaleInvariance()
{
    std::printf("testTranslationAndScaleInvariance\n");
    Mesh base;
    base.verts = {
        Vec3(0, .5, .5), Vec3(2, .5, .5), Vec3(0, 1.5, .5),   // split triangle
        Vec3(1, 1, .5), Vec3(2, 1, .5), Vec3(1.5, 1.5, .5),   // edge-only
        Vec3(0, .2, .5), Vec3(1, .2, .5), Vec3(.5, .2, .5)    // degenerate
    };
    base.tris = { { 0, 1, 2 }, { 3, 4, 5 }, { 6, 7, 8 } };

    const auto baseTable = run(base, lShapeHulls());

    // Common transform: uniform scale 3.7 followed by a translation.
    const double s = 3.7;
    const Vec3 shift(11.0, -4.0, 2.3);
    Mesh transformed;
    for (const Vec3& v : base.verts)
    {
        transformed.verts.push_back(Vec3(v.x * s + shift.x,
                                         v.y * s + shift.y,
                                         v.z * s + shift.z));
    }
    transformed.tris = base.tris;

    std::vector<ConvexHullModel> txHulls = {
        boxHull(0, 0 * s + shift.x, 0 * s + shift.y, 0 * s + shift.z,
                2 * s + shift.x, 1 * s + shift.y, 1 * s + shift.z),
        boxHull(1, 0 * s + shift.x, 1 * s + shift.y, 0 * s + shift.z,
                1 * s + shift.x, 2 * s + shift.y, 1 * s + shift.z)
    };

    const auto txTable = run(transformed, txHulls);
    CHECK(baseTable.size() == txTable.size());
    for (size_t i = 0; i < baseTable.size(); ++i)
    {
        const auto& a = baseTable.rows()[i];
        const auto& b = txTable.rows()[i];
        CHECK(a.status == b.status);
        CHECK(a.overlaps.size() == b.overlaps.size());
        CHECK(a.primaryHull == b.primaryHull);
        CHECK(a.conflict == b.conflict);
        for (size_t k = 0; k < a.overlaps.size(); ++k)
        {
            CHECK(a.overlaps[k].hullId == b.overlaps[k].hullId);
            CHECK(near(a.overlaps[k].ratio, b.overlaps[k].ratio, 1.0e-10));
            // Absolute areas scale by s^2.
            CHECK(near(a.overlaps[k].area * s * s, b.overlaps[k].area, 1.0e-8));
        }
    }
}

void testCacheGenerationLifecycle()
{
    std::printf("testCacheGenerationLifecycle\n");
    AttributionCache cache;

    Mesh mesh;
    mesh.verts = { Vec3(0, 0, 0), Vec3(1, 0, 0), Vec3(0, 1, 0) };
    mesh.tris = { { 0, 1, 2 } };
    auto hulls = std::vector<ConvexHullModel>{ boxHull(0, 0, 0, 0, 1, 1, 1) };

    const uint64_t gen1 = cache.beginGeneration();
    CHECK(gen1 == 1);
    CHECK(cache.hasPublishedData() == false);

    auto table1 = std::make_shared<AttributionTable>(
        buildAttributionTable(mesh.verts, mesh.tris.data(), mesh.tris.size(),
                              hulls, gen1));
    CHECK(cache.publish(gen1, table1) == true);
    CHECK(cache.hasPublishedData() == true);
    uint64_t seen = 0;
    CHECK(cache.current(&seen) != nullptr);
    CHECK(seen == gen1);

    // A stale generation cannot publish.
    CHECK(cache.publish(gen1 - 1, table1) == false);

    // A new generation retires the old table and rejects old publications.
    const uint64_t gen2 = cache.beginGeneration();
    CHECK(gen2 == 2);
    CHECK(cache.current() == nullptr);
    CHECK(cache.publish(gen1, table1) == false);

    auto table2 = std::make_shared<AttributionTable>(
        buildAttributionTable(mesh.verts, mesh.tris.data(), mesh.tris.size(),
                              hulls, gen2));
    CHECK(cache.publish(gen2, table2) == true);
    CHECK(cache.current(&seen) != nullptr && seen == gen2);

    // Cancel/Clean invalidation: old data gone, publication refused.
    cache.invalidate();
    CHECK(cache.current() == nullptr);
    CHECK(cache.hasPublishedData() == false);
    CHECK(cache.publish(gen2, table2) == false);

    // A later generation can publish again.
    const uint64_t gen3 = cache.beginGeneration();
    auto table3 = std::make_shared<AttributionTable>(
        buildAttributionTable(mesh.verts, mesh.tris.data(), mesh.tris.size(),
                              hulls, gen3));
    CHECK(cache.publish(gen3, table3) == true);
    CHECK(cache.current(&seen) != nullptr && seen == gen3);
}

void testTriangleOrderIsInputOrder()
{
    std::printf("testTriangleOrderIsInputOrder\n");
    Mesh mesh;
    mesh.verts = {
        Vec3(5, 5, 5), Vec3(6, 5, 5), Vec3(5, 6, 5),       // unattributed
        Vec3(0, .5, .5), Vec3(2, .5, .5), Vec3(0, 1.5, .5) // split
    };
    mesh.tris = { { 0, 1, 2 }, { 3, 4, 5 } };

    auto table = run(mesh, lShapeHulls());
    CHECK(table.rows()[0].triangleIndex == 0);
    CHECK(table.rows()[0].status == TriangleStatus::Unattributed);
    CHECK(table.rows()[1].triangleIndex == 1);
    CHECK(table.rows()[1].status == TriangleStatus::PositiveArea);
    CHECK(table.rows()[1].primaryHull == 0);
}

} // namespace

int main()
{
    testHandComputedSplit();
    testEdgeOnlyContactIsUnattributed();
    testDegenerateTriangle();
    testCoplanarFaceIsCovered();
    testOverlapConflictAndPrimary();
    testPrimaryTieBreaksToLowestHullId();
    testUnattributedTriangle();
    testTranslationAndScaleInvariance();
    testCacheGenerationLifecycle();
    testTriangleOrderIsInputOrder();

    std::printf("\n%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}

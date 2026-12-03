// attribution_test.cpp — standalone checks for the reverse attribution
// library and its VHACD generation/cache contract.
//
// Build (see task_support/run_tests.sh):
//   c++ -std=c++17 -O1 -pthread -Iinclude test/attribution_test.cpp -o <bin>

#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <vector>
#include <array>
#include <string>
#include <thread>
#include <chrono>

#include "Attribution.h"
#define ENABLE_VHACD_IMPLEMENTATION 1
#include "VHACD.h"
#include "VHACDAttribution.h"

using namespace attr;

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond, msg) do { \
    ++g_checks; \
    if (!(cond)) { ++g_failures; std::printf("  FAIL [%s:%d] %s\n", __FILE__, __LINE__, msg); } \
} while (0)

static bool Near(double a, double b, double eps = 1e-9) { return std::fabs(a - b) <= eps; }

struct Box { double x0, x1, y0, y1, z0, z1; };

static void AddBox(std::vector<Vec3>& pv, std::vector<std::array<uint32_t,3>>& tf, const Box& b) {
    uint32_t base = (uint32_t)pv.size();
    pv.emplace_back(b.x0,b.y0,b.z0); pv.emplace_back(b.x1,b.y0,b.z0);
    pv.emplace_back(b.x1,b.y1,b.z0); pv.emplace_back(b.x0,b.y1,b.z0);
    pv.emplace_back(b.x0,b.y0,b.z1); pv.emplace_back(b.x1,b.y0,b.z1);
    pv.emplace_back(b.x1,b.y1,b.z1); pv.emplace_back(b.x0,b.y1,b.z1);
    uint32_t f[][3] = {{0,3,2},{0,2,1},{4,5,6},{4,6,7},{0,1,5},{0,5,4},
                       {2,3,7},{2,7,6},{0,4,7},{0,7,3},{1,2,6},{1,6,5}};
    for (auto& t : f) tf.push_back({base+t[0], base+t[1], base+t[2]});
}

static Hull BoxHull(const Box& b) {
    Hull h;
    AddBox(h.vertices, h.faces, b);
    h.center = Vec3((b.x0+b.x1)*0.5,(b.y0+b.y1)*0.5,(b.z0+b.z1)*0.5);
    h.hasCenter = true;
    return h;
}

// ---------------------------------------------------------------------------
// 1. Hand-computed groove case (two connected prisms + special triangles).
// ---------------------------------------------------------------------------
static void TestHandComputedGroove() {
    std::printf("test: hand-computed groove\n");
    const Box A{0,2, 0,2, 0,4};   // left tall column (hull 0)
    const Box B{2,6, 0,2, 0,1};   // right low slab  (hull 1)
    std::vector<Hull> hulls{BoxHull(A), BoxHull(B)};

    std::vector<Vec3> pts; std::vector<std::array<uint32_t,3>> tris;
    AddBox(pts, tris, A);
    AddBox(pts, tris, B);

    const uint32_t iSpanning = (uint32_t)tris.size();
    pts.emplace_back(1, 0.2, 0.5); pts.emplace_back(5, 0.2, 0.5); pts.emplace_back(1, 1.8, 0.5);
    tris.push_back({(uint32_t)pts.size()-3,(uint32_t)pts.size()-2,(uint32_t)pts.size()-1});

    const uint32_t iEdge = (uint32_t)tris.size();
    pts.emplace_back(3, 2, 1); pts.emplace_back(5, 2, 1); pts.emplace_back(4, 2, 2);
    tris.push_back({(uint32_t)pts.size()-3,(uint32_t)pts.size()-2,(uint32_t)pts.size()-1});

    const uint32_t iDegenerate = (uint32_t)tris.size();
    pts.emplace_back(0.5,0.5,0.5); pts.emplace_back(1.5,0.5,0.5); pts.emplace_back(2.5,0.5,0.5);
    tris.push_back({(uint32_t)pts.size()-3,(uint32_t)pts.size()-2,(uint32_t)pts.size()-1});

    Report r = AttributeTriangles(pts, tris, hulls);
    CHECK(r.Count() == tris.size(), "report has one result per input triangle in order");
    CHECK(r.hullCount == 2, "two hulls numbered 0,1");

    const TriangleResult& sp = r[iSpanning];
    CHECK(!sp.degenerate && sp.conflict && sp.overlaps.size() == 2,
          "spanning triangle: two positive overlaps and conflict");
    CHECK(sp.primaryHull == 1, "spanning primary is hull 1 (9/16)");
    CHECK(Near(sp.primaryRatio, 0.5625, 1e-12), "spanning primary ratio 9/16");
    double a0 = -1, a1 = -1, r0 = -1, r1 = -1;
    for (const auto& o : sp.overlaps) {
        if (o.hullId == 0) { a0 = o.area; r0 = o.ratio; }
        if (o.hullId == 1) { a1 = o.area; r1 = o.ratio; }
    }
    CHECK(Near(a0, 1.4, 1e-9), "spanning hull0 clipped area hand value 1.4");
    CHECK(Near(a1, 1.8, 1e-9), "spanning hull1 clipped area hand value 1.8");
    CHECK(Near(r0, 0.4375, 1e-12), "spanning hull0 ratio 7/16");
    CHECK(Near(r1, 0.5625, 1e-12), "spanning hull1 ratio 9/16");

    const TriangleResult& ed = r[iEdge];
    CHECK(ed.unattributed && ed.overlaps.empty(), "edge-only triangle is unattributed");
    CHECK(!ed.contacts.empty() && ed.contacts[0].hullId == 1 &&
          ed.contacts[0].kind == Contact::EdgeContact, "edge-only triangle records EdgeContact hull1");

    const TriangleResult& dg = r[iDegenerate];
    CHECK(dg.degenerate && dg.primaryHull == INVALID_HULL && dg.overlaps.empty(),
          "degenerate triangle flagged independently with no primary");

    // Every prism face is exactly a face of its own ideal hull, so it must
    // have a full-area overlap (ratio ~1) with that hull under the
    // closed-set coplanar rule.  The two prisms share the x=2 contact patch
    // (B's -X face, global triangle indices 20/21): those two triangles are
    // fully covered by BOTH hulls at equal area -> conflict and the
    // deterministic area-then-id primary resolves to hull 0 (or an
    // area-ordered result within round-off; the table must report both).
    uint32_t ownFull = 0;
    for (uint32_t i = 0; i < 24; ++i) {
        const TriangleResult& t = r[i];
        uint32_t ownHull = i < 12 ? 0u : 1u;
        bool hasOwnFull = false;
        for (const auto& o : t.overlaps)
            if (o.hullId == ownHull && Near(o.ratio, 1.0, 1e-9)) hasOwnFull = true;
        if (hasOwnFull) ++ownFull;
    }
    CHECK(ownFull == 24, "all 24 prism faces have a full-ratio overlap with their own prism hull");

    for (uint32_t shared : {20u, 21u}) {
        const TriangleResult& t = r[shared];
        uint32_t fullCount = 0;
        for (const auto& o : t.overlaps) if (Near(o.ratio, 1.0, 1e-9)) ++fullCount;
        CHECK(t.conflict && fullCount == 2,
              "shared contact-face triangle is fully covered by both hulls (conflict)");
    }

    // Non-interface outer faces keep their own hull as primary with ratio 1.
    uint32_t outerPrimaryOk = 0;
    for (uint32_t i = 0; i < 24; ++i) {
        if (i == 20 || i == 21) continue;
        uint32_t ownHull = i < 12 ? 0u : 1u;
        const TriangleResult& t = r[i];
        if (t.primaryHull == ownHull && Near(t.primaryRatio, 1.0, 1e-9)) ++outerPrimaryOk;
    }
    CHECK(outerPrimaryOk == 22, "22 non-shared prism faces have their own hull as primary at ratio 1");
}

// ---------------------------------------------------------------------------
// 2. Point-only contact, fully uncovered, overlapping hulls, symmetry.
// ---------------------------------------------------------------------------
static void TestContactAndOverlapRules() {
    std::printf("test: contact / overlap / uncovered rules\n");
    Hull cube = BoxHull(Box{0,2, 0,2, 0,2});

    // Point-only contact at the corner (2,2,2).
    {
        std::vector<Vec3> p{Vec3(2,2,2), Vec3(3,2,2), Vec3(2,3,2)};
        std::vector<std::array<uint32_t,3>> t{{{0,1,2}}};
        Report r = AttributeTriangles(p, t, {cube});
        CHECK(r[0].unattributed && r[0].overlaps.empty(), "point-contact triangle unattributed");
        CHECK(!r[0].contacts.empty() && r[0].contacts[0].kind == Contact::PointContact,
              "point-contact classified as PointContact");
    }

    // Fully uncovered triangle far away: no nearest-point fallback.
    {
        std::vector<Vec3> p{Vec3(100,100,100), Vec3(101,100,100), Vec3(100,101,100)};
        std::vector<std::array<uint32_t,3>> t{{{0,1,2}}};
        Report r = AttributeTriangles(p, t, {cube});
        CHECK(r[0].unattributed && r[0].primaryHull == INVALID_HULL,
              "far triangle reported unattributed, no nearest hull filled in");
    }

    // Two overlapping boxes; a triangle crosses both and the overlap band is
    // returned for BOTH hulls with a deterministic primary + conflict.
    {
        Hull h0 = BoxHull(Box{0,2, 0,2, 0,2});
        Hull h1 = BoxHull(Box{1,3, 0,2, 0,2});
        std::vector<Vec3> p{Vec3(0,0,1), Vec3(3,0,1), Vec3(0,2,1)};
        std::vector<std::array<uint32_t,3>> t{{{0,1,2}}};
        Report r = AttributeTriangles(p, t, {h0, h1});
        const TriangleResult& tr = r[0];
        CHECK(tr.conflict && tr.overlaps.size() == 2, "overlapping hulls -> two overlaps + conflict");
        CHECK(tr.primaryHull == 0, "larger overlap (hull0, 8/3) is primary");
        CHECK(Near(tr.overlaps[0].area, 8.0/3.0, 1e-9) && tr.overlaps[0].hullId == 0,
              "primary overlap area 8/3");
        CHECK(Near(tr.overlaps[1].area, 4.0/3.0, 1e-9) && tr.overlaps[1].hullId == 1,
              "secondary overlap area 4/3 (overlap band double counted)");
    }

    // Symmetric split: deterministic primary across repeated runs (sort tie
    // falls back to hull id; the ordering itself is total and stable).
    {
        Hull h0 = BoxHull(Box{0,1, 0,2, 0,2});
        Hull h1 = BoxHull(Box{1,2, 0,2, 0,2});
        std::vector<Vec3> p{Vec3(0,0,1), Vec3(2,0,1), Vec3(1,2,1)};
        std::vector<std::array<uint32_t,3>> t{{{0,1,2}}};
        uint32_t primary1 = AttributeTriangles(p, t, {h0, h1})[0].primaryHull;
        uint32_t primary2 = AttributeTriangles(p, t, {h0, h1})[0].primaryHull;
        Report r = AttributeTriangles(p, t, {h0, h1});
        CHECK(r[0].conflict && (primary1 == 0 || primary1 == 1) && primary1 == primary2,
              "symmetric overlap gives a stable deterministic primary");
    }
}

// ---------------------------------------------------------------------------
// 3. Translation + uniform scale invariance.
// ---------------------------------------------------------------------------
static void TestTransformInvariance() {
    std::printf("test: translation / uniform scale invariance\n");
    const Box A{0,2, 0,2, 0,4};
    const Box B{2,6, 0,2, 0,1};
    std::vector<Hull> h0{BoxHull(A), BoxHull(B)};
    std::vector<Vec3> p; std::vector<std::array<uint32_t,3>> t;
    AddBox(p, t, A); AddBox(p, t, B);
    p.emplace_back(1,0.2,0.5); p.emplace_back(5,0.2,0.5); p.emplace_back(1,1.8,0.5);
    t.push_back({(uint32_t)p.size()-3,(uint32_t)p.size()-2,(uint32_t)p.size()-1});
    p.emplace_back(3,2,1); p.emplace_back(5,2,1); p.emplace_back(4,2,2);
    t.push_back({(uint32_t)p.size()-3,(uint32_t)p.size()-2,(uint32_t)p.size()-1});

    Report base = AttributeTriangles(p, t, h0);

    const Vec3 T(1234.5, -678.25, 90.0);
    const double k = 3.7;
    std::vector<Vec3> p2;
    for (const Vec3& v : p) p2.push_back(v * k + T);
    std::vector<Hull> h2;
    for (const Hull& h : h0) {
        Hull g;
        for (const Vec3& v : h.vertices) g.vertices.push_back(v * k + T);
        g.faces = h.faces; g.center = h.center * k + T; g.hasCenter = true;
        h2.push_back(std::move(g));
    }
    Report moved = AttributeTriangles(p2, t, h2);

    bool ok = true;
    for (uint32_t i = 0; i < base.Count(); ++i) {
        const TriangleResult& a = base[i], & b = moved[i];
        if (a.degenerate != b.degenerate || a.unattributed != b.unattributed ||
            a.conflict != b.conflict || a.primaryHull != b.primaryHull ||
            a.overlaps.size() != b.overlaps.size()) { ok = false; break; }
        for (size_t j = 0; j < a.overlaps.size(); ++j) {
            if (a.overlaps[j].hullId != b.overlaps[j].hullId ||
                std::fabs(a.overlaps[j].ratio - b.overlaps[j].ratio) > 1e-12) { ok = false; }
            // Areas scale by k^2.
            if (!Near(b.overlaps[j].area, a.overlaps[j].area * k * k, 1e-6 * a.overlaps[j].area)) ok = false;
        }
    }
    CHECK(ok, "attribution ids/flags/ratios invariant under common translate+scale; areas scale by k^2");

    // Pure translation by a large offset still agrees to precision.
    std::vector<Vec3> p3;
    for (const Vec3& v : p) p3.push_back(v + Vec3(1e6, -1e6, 1e6));
    std::vector<Hull> h3;
    for (const Hull& h : h0) {
        Hull g;
        for (const Vec3& v : h.vertices) g.vertices.push_back(v + Vec3(1e6,-1e6,1e6));
        g.faces = h.faces; g.center = h.center + Vec3(1e6,-1e6,1e6); g.hasCenter = true;
        h3.push_back(std::move(g));
    }
    Report far = AttributeTriangles(p3, t, h3);
    bool farOk = true;
    for (uint32_t i = 0; i < base.Count(); ++i) {
        if (base[i].primaryHull != far[i].primaryHull ||
            base[i].overlaps.size() != far[i].overlaps.size()) { farOk = false; break; }
        for (size_t j = 0; j < base[i].overlaps.size(); ++j)
            if (std::fabs(base[i].overlaps[j].ratio - far[i].overlaps[j].ratio) > 1e-9) farOk = false;
    }
    CHECK(farOk, "large common translation preserves attribution within precision");
}

// ---------------------------------------------------------------------------
// 4. Generation-gated cache semantics.
// ---------------------------------------------------------------------------
static void TestCacheGeneration() {
    std::printf("test: attribution cache generation / invalidation\n");
    std::vector<Vec3> p{Vec3(0,0,0), Vec3(2,0,0), Vec3(0,2,0)};
    std::vector<std::array<uint32_t,3>> t{{{0,1,2}}};
    Hull h = BoxHull(Box{-1,3, -1,3, -1,1});
    Report r1 = AttributeTriangles(p, t, {h}, Options{}, /*generation=*/1);
    Report r2 = AttributeTriangles(p, t, {h}, Options{}, /*generation=*/2);

    AttributionCache cache;
    uint64_t g1 = cache.BeginGeneration();
    CHECK(g1 == 1 && cache.CurrentGeneration() == 1 && !cache.HasPublished(), "BeginGeneration bumps token and clears");
    CHECK(cache.Publish(std::move(r1), g1), "publish current generation succeeds");
    CHECK(cache.HasPublished() && cache.Query() != nullptr && cache.Query()->generation == 1,
          "query returns the published immutable report");

    uint64_t g2 = cache.BeginGeneration();
    CHECK(g2 == 2 && !cache.HasPublished() && cache.Query() == nullptr, "new generation drops old cache");
    CHECK(!cache.Publish(AttributeTriangles(p, t, {h}), g1), "stale generation publish rejected");
    CHECK(cache.Query() == nullptr, "stale publish did not repopulate cache");
    CHECK(cache.Publish(std::move(r2), g2), "current generation publish succeeds");
    CHECK(cache.Query()->generation == 2, "cache now serves generation 2");

    uint64_t g3 = cache.Invalidate();  // Cancel()/Clean()/re-Compute pairing
    CHECK(g3 == 3 && cache.Query() == nullptr && !cache.HasPublished(),
          "Invalidate (Cancel/Clean) drops published data");
    CHECK(!cache.Publish(AttributeTriangles(p, t, {h}), g2), "late publish from canceled generation rejected");
}

// ---------------------------------------------------------------------------
// 5. VHACD sync adapter + cache integration and Clean invalidation pairing.
// ---------------------------------------------------------------------------
static std::vector<double> ToFlat(const std::vector<Vec3>& p) {
    std::vector<double> d; d.reserve(p.size()*3);
    for (const Vec3& v : p) { d.push_back(v.x); d.push_back(v.y); d.push_back(v.z); }
    return d;
}
static std::vector<uint32_t> ToFlatTri(const std::vector<std::array<uint32_t,3>>& t) {
    std::vector<uint32_t> d; d.reserve(t.size()*3);
    for (auto& x : t) { d.push_back(x[0]); d.push_back(x[1]); d.push_back(x[2]); }
    return d;
}

static void TestVHACDSyncIntegration() {
    std::printf("test: VHACD sync adapter + cache\n");
    const Box A{0,2, 0,2, 0,4};
    const Box B{2,6, 0,2, 0,1};
    std::vector<Vec3> mp; std::vector<std::array<uint32_t,3>> mt;
    AddBox(mp, mt, A); AddBox(mp, mt, B);
    std::vector<double> md = ToFlat(mp);
    std::vector<uint32_t> mi = ToFlatTri(mt);

    VHACD::IVHACD* solver = VHACD::CreateVHACD();
    VHACD::IVHACD::Parameters opt;
    opt.m_asyncACD = false;
    opt.m_maxConvexHulls = 2;
    opt.m_resolution = 1000000;
    opt.m_maxRecursionDepth = 12;

    AttributionCache cache;
    uint64_t gen = cache.BeginGeneration();
    bool started = solver->Compute(md.data(), (uint32_t)mp.size(), mi.data(), (uint32_t)mt.size(), opt);
    CHECK(started, "sync Compute starts");
    CHECK(solver->GetNConvexHulls() == 2, "groove decomposes into 2 hulls");

    std::vector<Hull> snap;
    CHECK(SnapshotVHACDHulls(solver, snap) && snap.size() == 2, "complete same-generation hull snapshot");

    bool pub = PublishSolverAttribution(cache, solver, md.data(), (uint32_t)mp.size(),
                                        mi.data(), (uint32_t)mt.size(), gen);
    CHECK(pub, "attribution published through gated adapter");
    auto rep = cache.Query();
    CHECK(rep != nullptr && rep->hullCount == 2 && rep->Count() == mt.size(),
          "cached report matches input triangle order and hull numbering");

    // Clean() must be paired with cache invalidation by the application.
    solver->Clean();
    cache.Invalidate();
    CHECK(solver->GetNConvexHulls() == 0 && cache.Query() == nullptr,
          "after Clean + Invalidate solver hulls and attribution cache are empty");
    solver->Release();
}

// ---------------------------------------------------------------------------
// 6. VHACD async lifecycle: cancel race + successful ready publication.
// ---------------------------------------------------------------------------
static void TestVHACDAsyncLifecycle() {
    std::printf("test: VHACD async cancel / ready publication\n");
    const Box A{0,2, 0,2, 0,4};
    const Box B{2,6, 0,2, 0,1};
    std::vector<Vec3> mp; std::vector<std::array<uint32_t,3>> mt;
    AddBox(mp, mt, A); AddBox(mp, mt, B);
    std::vector<double> md = ToFlat(mp);
    std::vector<uint32_t> mi = ToFlatTri(mt);

    // --- Cancel path: a heavy-ish job canceled shortly after start. --------
    {
        VHACD::IVHACD* async = VHACD::CreateVHACD_ASYNC();
        VHACD::IVHACD::Parameters opt;
        opt.m_asyncACD = true;
        opt.m_maxConvexHulls = 2;
        opt.m_resolution = 8000000;  // wide enough window to cancel
        opt.m_maxRecursionDepth = 12;

        AttributionCache cache;
        uint64_t gen = cache.BeginGeneration();
        bool started = async->Compute(md.data(), (uint32_t)mp.size(), mi.data(), (uint32_t)mt.size(), opt);
        CHECK(started, "async Compute starts");

        std::this_thread::sleep_for(std::chrono::milliseconds(80));
        async->Cancel();                 // joins the worker
        cache.Invalidate();             // application contract: drop old table
        CHECK(cache.Query() == nullptr, "cache empty after cancel + invalidate");

        // A late publish carrying the canceled generation must be rejected.
        bool late = PublishSolverAttribution(cache, async, md.data(), (uint32_t)mp.size(),
                                             mi.data(), (uint32_t)mt.size(), gen);
        CHECK(!late, "late attribution for canceled generation is not published");

        async->Clean();                  // releases solver hulls
        CHECK(async->GetNConvexHulls() == 0, "async Clean clears hull set");
        async->Release();
    }

    // --- Success path: poll IsReady, then publish the same generation. ----
    {
        VHACD::IVHACD* async = VHACD::CreateVHACD_ASYNC();
        VHACD::IVHACD::Parameters opt;
        opt.m_asyncACD = true;
        opt.m_maxConvexHulls = 2;
        opt.m_resolution = 300000;
        opt.m_maxRecursionDepth = 12;

        AttributionCache cache;
        uint64_t gen = cache.BeginGeneration();
        async->Compute(md.data(), (uint32_t)mp.size(), mi.data(), (uint32_t)mt.size(), opt);

        bool ready = false;
        for (int i = 0; i < 600; ++i) {  // up to ~60 s
            if (async->IsReady()) { ready = true; break; }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        CHECK(ready, "async decomposition reaches IsReady");
        CHECK(async->GetNConvexHulls() == 2, "async produced 2 hulls");

        bool pub = PublishSolverAttribution(cache, async, md.data(), (uint32_t)mp.size(),
                                             mi.data(), (uint32_t)mt.size(), gen);
        CHECK(pub, "async attribution published only after same-generation hulls ready");
        auto rep = cache.Query();
        CHECK(rep != nullptr && rep->Count() == mt.size() && rep->hullCount == 2,
              "async cached report complete and ordered");

        async->Clean();
        cache.Invalidate();
        CHECK(cache.Query() == nullptr, "post-Clean cache invalidated");
        async->Release();
    }
}

int main() {
    TestHandComputedGroove();
    TestContactAndOverlapRules();
    TestTransformInvariance();
    TestCacheGeneration();
    TestVHACDSyncIntegration();
    TestVHACDAsyncLifecycle();

    std::printf("\n========================================\n");
    std::printf("attribution tests: %d checks, %d failures\n", g_checks, g_failures);
    if (g_failures == 0) std::printf("ALL TESTS PASSED\n");
    return g_failures ? 1 : 0;
}

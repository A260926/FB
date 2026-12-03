// VHACDAttribution.h — Adapter between the bundled single-header V-HACD
// library (include/VHACD.h) and the reverse attribution table in
// Attribution.h, plus the generation-gated publication rule required for
// asynchronous decompositions.
//
// Publication contract
// ---------------------
// A decomposition run has a monotonically increasing generation token owned
// by attr::AttributionCache.  The attribution cache for a generation is
// published ONLY through PublishSolverAttribution(), which:
//
//   1. verifies the cache still accepts `generation` (a Cancel/Clean or a
//      newer Compute() called Invalidate()/BeginGeneration() and bumped the
//      token, so a late result from an old async job is rejected);
//   2. takes a COMPLETE same-generation hull snapshot from the solver:
//      GetNConvexHulls() must be > 0 and every GetConvexHull(i) must succeed
//      with non-empty point/triangle arrays — either the whole hull set of
//      this generation is available together or nothing is published;
//   3. clips the caller's source triangles against those REAL output hull
//      planes and builds the Report tagged with the generation;
//   4. publishes the immutable Report snapshot atomically (mutex +
//      shared_ptr) only if the generation is still current after the
//      (possibly expensive) computation.
//
// Application lifecycle (sync or async):
//
//   uint64_t gen = cache.BeginGeneration();   // drops any old table
//   solver->Compute(...);                     // sync blocks; async returns
//   ... for async: wait until solver->IsReady() ...
//   bool ok = PublishSolverAttribution(cache, solver, pts, nPts, tris, nTris, gen);
//   // On Cancel()/Clean()/re-Compute: cache.Invalidate() (or BeginGeneration()).
//
// The adapter never modifies the V-HACD hulls: the convex blocks keep the
// library's original results and numbering (GetConvexHull index order).

#ifndef VHACD_ATTRIBUTION_H
#define VHACD_ATTRIBUTION_H

#include "Attribution.h"
#include "VHACD.h"

#include <cstdint>
#include <vector>

namespace attr {

// Convert one real V-HACD output hull into the attribution Hull geometry.
// Plane derivation uses the hull's own output triangles and its computed
// interior center, so clipping is performed against the REAL output planes
// (including any shrink-wrap / reduction facets), not against ideal boxes.
inline Hull FromVHACDHull(const VHACD::IVHACD::ConvexHull& ch) {
    Hull h;
    h.vertices.reserve(ch.m_points.size());
    for (const VHACD::Vertex& p : ch.m_points)
        h.vertices.emplace_back(p.mX, p.mY, p.mZ);
    h.faces.reserve(ch.m_triangles.size());
    for (const VHACD::Triangle& t : ch.m_triangles)
        h.faces.push_back({t.mI0, t.mI1, t.mI2});
    h.center = Vec3(ch.m_center[0], ch.m_center[1], ch.m_center[2]);
    h.hasCenter = true;
    return h;
}

// Atomically-ish snapshot the complete hull set in GetConvexHull index order
// (the per-decomposition hull numbering used by the report).  Returns false
// if the set is not complete/consistent (count zero, a fetch failed, or an
// empty hull), in which case `out` is cleared.
inline bool SnapshotVHACDHulls(const VHACD::IVHACD* solver,
                               std::vector<Hull>& out) {
    out.clear();
    if (solver == nullptr) return false;

    uint32_t n = solver->GetNConvexHulls();
    if (n == 0) return false;

    out.reserve(n);
    for (uint32_t i = 0; i < n; ++i) {
        VHACD::IVHACD::ConvexHull ch;
        if (!solver->GetConvexHull(i, ch)) { out.clear(); return false; }
        if (ch.m_points.empty() || ch.m_triangles.empty()) { out.clear(); return false; }
        out.push_back(FromVHACDHull(ch));
    }
    return true;
}

// Snapshot + attribute + gated publish in one call.  The source triangle
// arrays are exactly those passed to V-HACD (same order); the report indexes
// them 0..nTriangles-1.  On any gate failure the cache is left untouched.
inline bool PublishSolverAttribution(AttributionCache& cache,
                                     const VHACD::IVHACD* solver,
                                     const double* pointVertices,
                                     uint32_t nPoints,
                                     const uint32_t* triangles,
                                     uint32_t nTriangles,
                                     uint64_t generation,
                                     const Options& opt = Options{}) {
    // Gate 1: generation still current before doing the work.
    if (cache.CurrentGeneration() != generation) return false;

    // Gate 2: the whole same-generation hull set must be retrievable together.
    std::vector<Hull> hulls;
    if (!SnapshotVHACDHulls(solver, hulls)) return false;

    Report report = BuildAttribution(pointVertices, nPoints, triangles, nTriangles,
                                    hulls, opt, generation);

    // Gate 3: publish only if no Cancel/Clean/new run bumped the token while
    // we were clipping.  AttributionCache::Publish re-checks under its lock.
    return cache.Publish(std::move(report), generation);
}

// Convenience for the common synchronous flow: begin a generation, run the
// blocking Compute, then publish.  Returns the published report (nullptr if
// Compute failed or the snapshot gate failed).  The caller owns `solver` and
// the input arrays must remain valid for the duration of the call.
inline std::shared_ptr<const Report>
ComputeAndPublishSync(AttributionCache& cache,
                      VHACD::IVHACD* solver,
                      const double* pointVertices, uint32_t nPoints,
                      const uint32_t* triangles, uint32_t nTriangles,
                      const VHACD::IVHACD::Parameters& params,
                      const Options& attrOpt = Options{}) {
    uint64_t gen = cache.BeginGeneration();
    bool ok = solver->Compute(pointVertices, nPoints, triangles, nTriangles, params);
    if (!ok) {
        cache.Invalidate();  // canceled/failed run: never leave stale data
        return nullptr;
    }
    if (!PublishSolverAttribution(cache, solver, pointVertices, nPoints,
                                  triangles, nTriangles, gen, attrOpt)) {
        return nullptr;
    }
    return cache.Query();
}

}  // namespace attr

#endif  // VHACD_ATTRIBUTION_H

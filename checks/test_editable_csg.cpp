// Copyright 2026 The Manifold Authors.
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//      http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

// Regression cases for manifold::EditableCSG. No main(): task_support/driver.c
// drives the registered cases. Three groups: dependency (live DAG caching and
// invalidation), geometry (parity with native rebuilds, origins, properties,
// rejection), concurrency (one committer plus readers on expression copies,
// synchronized purely with mutexes / condition variables).

#include "task_support/check.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

#include "manifold/editable_csg.h"

using namespace manifold;

namespace {

Manifold Tagged(const Manifold& m, int numProp, double tag) {
  return m.SetProperties(numProp, [tag, numProp](double* out, vec3,
                                                 const double*) {
    for (int i = 0; i < numProp; ++i) out[i] = tag + 0.01 * i;
  });
}

// Order-insensitive but winding- and attribute-sensitive mesh comparison.
// Each triangle is flattened to its three corner records (position followed by
// every property channel); the sorted triangle lists must match. This still
// distinguishes duplicated property verts at a shared geometric position, so
// attribute seams are covered.
bool SameGeometry(const MeshGL64& a, const MeshGL64& b) {
  if (a.numProp != b.numProp || a.NumTri() != b.NumTri()) return false;
  auto triangles = [](const MeshGL64& m) {
    std::vector<std::vector<double>> out;
    out.reserve(m.NumTri());
    for (size_t t = 0; t < m.NumTri(); ++t) {
      std::vector<double> rec;
      rec.reserve(3 * m.numProp);
      for (int k = 0; k < 3; ++k) {
        const size_t v = m.triVerts[3 * t + k];
        for (int p = 0; p < m.numProp; ++p)
          rec.push_back(m.vertProperties[v * m.numProp + p]);
      }
      out.push_back(std::move(rec));
    }
    std::sort(out.begin(), out.end());
    return out;
  };
  return triangles(a) == triangles(b);
}

std::vector<uint32_t> SortedOriginIDs(const MeshGL64& m) {
  auto ids = m.runOriginalID;
  std::sort(ids.begin(), ids.end());
  return ids;
}

std::vector<double> SortedRunTransforms(const MeshGL64& m) {
  auto v = m.runTransform;
  std::sort(v.begin(), v.end());
  return v;
}

bool ThrowsInvalidArgument(const std::function<void()>& fn) {
  try {
    fn();
  } catch (const std::invalid_argument&) {
    return true;
  } catch (...) {
    return false;
  }
  return false;
}

Manifold ErrorManifold() {
  MeshGL64 bad;
  bad.numProp = 3;
  bad.vertProperties = {0, 0, 0, 1, 0, 0, 0, 1, 0};
  bad.triVerts = {0, 1, 2};
  return Manifold(bad);  // fewer than four verts -> NotManifold
}

// A non-finite vertex *property* survives construction (a non-finite position
// is collapsed at input), exercising the validator's property-channel scan.
Manifold NonFiniteManifold() {
  return Manifold::Cube({1, 1, 1})
      .SetProperties(1, [](double* out, vec3, const double*) {
        out[0] = std::nan("");
      });
}

// ===========================================================================
// dependency group
// ===========================================================================

int DepSharedRootsAndInvalidation() {
  EditableCSG s;
  const size_t a = s.Add(Tagged(Manifold::Cube({2, 2, 2}), 1, 10));
  const size_t b = s.Add(
      Tagged(Manifold::Cube({2, 2, 2}).Translate({1, 1, 1}), 1, 20));
  const size_t c =
      s.Add(Tagged(Manifold::Cube({1, 1, 1}).Translate({3, 3, 3}), 1, 30));
  const size_t d = s.Add(Tagged(Manifold::Cube({1, 1, 1}), 1, 40));

  // mid is one shared boolean node used by two distinct roots.
  Manifold mid = s.Leaf(a) + s.Leaf(b);
  Manifold rootSub = mid - s.Leaf(c);
  Manifold rootUnion = mid + s.Leaf(c);

  const auto r0sub = s.Read(rootSub);
  const auto r0uni = s.Read(rootUnion);
  TASK_CHECK(r0sub.revision == 0 && r0uni.revision == 0);
  // mid once, each root once: three boolean node evaluations.
  TASK_CHECK(s.EvaluationCount() == 3);

  // Re-reading the same generation is entirely cached.
  TASK_CHECK(s.Read(rootSub).value.NumTri() == r0sub.value.NumTri());
  TASK_CHECK(s.EvaluationCount() == 3);

  // Replace a leaf that neither root can reach: nothing re-evaluates.
  TASK_CHECK(s.Commit({{d, Tagged(Manifold::Cube({2, 2, 2}), 1, 41)}}) == 1);
  TASK_CHECK(s.Read(rootSub).revision == 1);
  TASK_CHECK(s.Read(rootUnion).revision == 1);
  TASK_CHECK(s.EvaluationCount() == 3);

  // Replace a reachable leaf: mid is shared, so it evaluates once more and
  // each root once more - exactly three, not four (mid must not be evaluated
  // per root).
  TASK_CHECK(s.Commit({{a, Tagged(Manifold::Cube({2, 2, 2}), 1, 11)}}) == 2);
  const auto r2sub = s.Read(rootSub);
  const auto r2uni = s.Read(rootUnion);
  TASK_CHECK(r2sub.revision == 2 && r2uni.revision == 2);
  TASK_CHECK(s.EvaluationCount() == 6);
  // Another read of the new generation stays cached.
  TASK_CHECK(s.Read(rootUnion).value.NumTri() == r2uni.value.NumTri());
  TASK_CHECK(s.EvaluationCount() == 6);
  return 0;
}

int DepTransformCopiesAndManifoldCopies() {
  EditableCSG s;
  const size_t a = s.Add(Tagged(Manifold::Cube({2, 2, 2}), 1, 1));
  const size_t b =
      s.Add(Tagged(Manifold::Cube({1, 1, 1}).Translate({1, 1, 1}), 1, 2));
  Manifold root = (s.Leaf(a) - s.Leaf(b)).Translate({0, 0, 5});
  Manifold rootCopy = root;  // raw copy shares the whole live DAG
  Manifold scaled = root.Scale({2, 2, 2});

  const auto first = s.Read(root);
  const uint64_t afterFirst = s.EvaluationCount();
  TASK_CHECK(afterFirst >= 1);
  TASK_CHECK(s.Read(rootCopy).value.NumTri() == first.value.NumTri());
  TASK_CHECK(s.Read(scaled).value.NumTri() == first.value.NumTri());
  // Transforms and copies add no boolean evaluations.
  TASK_CHECK(s.EvaluationCount() == afterFirst);

  // A translated live leaf still participates and tracks replacements.
  Manifold movedLeaf = s.Leaf(b).Translate({10, 0, 0});
  Manifold root2 = s.Leaf(a) + movedLeaf;
  const uint64_t before = s.EvaluationCount();
  TASK_CHECK(s.Read(root2).revision == 0);
  TASK_CHECK(s.EvaluationCount() > before);
  TASK_CHECK(s.Commit({{b, Tagged(Manifold::Cube({1, 1, 1}), 1, 3)}}) == 1);
  TASK_CHECK(s.Read(root2).revision == 1);
  return 0;
}

int DepSessionMixAndDestruction() {
  EditableCSG s1;
  EditableCSG s2;
  const size_t h1 = s1.Add(Manifold::Cube({1, 1, 1}));
  const size_t h2 = s2.Add(Manifold::Cube({1, 1, 1}));
  Manifold leaf1 = s1.Leaf(h1);
  Manifold leaf2 = s2.Leaf(h2);
  TASK_CHECK(ThrowsInvalidArgument([&] { (void)(leaf1 + leaf2); }));
  TASK_CHECK(ThrowsInvalidArgument([&] {
    (void)Manifold::BatchBoolean({leaf1, leaf2}, OpType::Add);
  }));

  // After the session object is gone, existing live expressions still read
  // the last committed state through ordinary Manifold queries.
  Manifold surviving;
  double expectedVolume = 0;
  {
    EditableCSG tmp;
    const size_t base = tmp.Add(Manifold::Cube({2, 2, 2}));
    const size_t tool = tmp.Add(
        Manifold::Cube({1, 1, 1}).Translate({1, 1, 1}));
    surviving = tmp.Leaf(base) - tmp.Leaf(tool);
    tmp.Commit({{base, Manifold::Cube({3, 3, 3})}});
    expectedVolume = tmp.Read(surviving).value.Volume();
  }
  TASK_CHECK(surviving.Status() == Manifold::Error::NoError);
  TASK_CHECK(std::abs(surviving.Volume() - expectedVolume) < 1e-9);
  TASK_CHECK(surviving.GetMeshGL64().NumTri() > 0);
  return 0;
}

int DepHandleAndRevisionRules() {
  EditableCSG s;
  const size_t h0 = s.Add(Manifold::Cube({1, 1, 1}));
  const size_t h1 = s.Add(Manifold::Cube({1, 1, 1}));
  TASK_CHECK(h0 == 0 && h1 == 1);
  TASK_CHECK(s.Read(s.Leaf(h0)).revision == 0);
  // Empty commit changes nothing.
  TASK_CHECK(s.Commit({}) == 0);
  TASK_CHECK(s.EvaluationCount() == 0);
  // Handles are never reused: replace h0, then add a new operand.
  TASK_CHECK(s.Commit({{h0, Manifold::Cube({2, 2, 2})}}) == 1);
  const size_t h2 = s.Add(Manifold::Cube({1, 1, 1}));
  TASK_CHECK(h2 == 2);
  TASK_CHECK(ThrowsInvalidArgument([&] { (void)s.Leaf(12345); }));
  return 0;
}

// ===========================================================================
// geometry group
// ===========================================================================

int GeomNativeParityAcrossGenerations() {
  EditableCSG s;
  const size_t base = s.Add(Tagged(Manifold::Cube({3, 2, 2}), 2, 1));
  const size_t tool = s.Add(
      Tagged(Manifold::Cube({1, 1, 3}).Translate({1, .5, -.5}), 2, 2));
  Manifold live = s.Leaf(base) - s.Leaf(tool);

  // Independent native operands tracking every committed generation.
  Manifold nBase = Tagged(Manifold::Cube({3, 2, 2}), 2, 1);
  Manifold nTool =
      Tagged(Manifold::Cube({1, 1, 3}).Translate({1, .5, -.5}), 2, 2);

  const auto snap0 = s.Read(live);
  Manifold native0 = nBase - nTool;
  const MeshGL64 m0 = snap0.value.GetMeshGL64();
  const MeshGL64 want0 = native0.GetMeshGL64();
  TASK_CHECK(SameGeometry(m0, want0));
  // Auto-assigned mesh IDs differ between independent builds, but the run
  // transforms are deterministic and must match one-to-one.
  TASK_CHECK(m0.runOriginalID.size() == want0.runOriginalID.size());
  TASK_CHECK(SortedRunTransforms(m0) == SortedRunTransforms(want0));
  TASK_CHECK(m0.faceID == want0.faceID);

  // Replacement changes topology, emptiness behavior and property seams. The
  // new cutter is disjoint from the new base, so the difference collapses to
  // the intact base: a guaranteed triangle-count change, still parity-checked
  // against an independent native rebuild.
  nBase = Tagged(Manifold::Cube({4, 2, 2}), 2, 3);
  nTool = Tagged(Manifold::Cube({3, 3, 3}).Translate({10, 10, 10}), 2, 4);
  TASK_CHECK(s.Commit({{base, nBase}, {tool, nTool}}) == 1);
  const auto snap1 = s.Read(live);
  TASK_CHECK(snap1.revision == 1);
  const MeshGL64 m1 = snap1.value.GetMeshGL64();
  const MeshGL64 want1 = (nBase - nTool).GetMeshGL64();
  TASK_CHECK(SameGeometry(m1, want1));
  TASK_CHECK(m1.runOriginalID.size() == want1.runOriginalID.size());
  TASK_CHECK(SortedRunTransforms(m1) == SortedRunTransforms(want1));
  TASK_CHECK(m1.faceID == want1.faceID);
  TASK_CHECK(m1.NumTri() != m0.NumTri());

  // Single direct queries observe the same coherent generation.
  TASK_CHECK(live.Status() == Manifold::Error::NoError);
  TASK_CHECK(std::abs(live.Volume() - (nBase - nTool).Volume()) < 1e-9);
  return 0;
}

int GeomIntersectionOriginsAndPropertySeams() {
  const uint32_t idA = Manifold::ReserveIDs(1);
  const uint32_t idB = Manifold::ReserveIDs(1);
  EditableCSG s;
  Manifold a0 = Tagged(Manifold::Cube({2, 2, 2}), 1, 1).AsOriginal(
      static_cast<int>(idA));
  Manifold b0 = Tagged(Manifold::Cube({2, 2, 2}).Translate({1, 1, 1}), 1, 9)
                    .AsOriginal(static_cast<int>(idB));
  const size_t ha = s.Add(a0);
  const size_t hb = s.Add(b0);
  Manifold live = s.Leaf(ha) ^ s.Leaf(hb);

  const MeshGL64 m0 = s.Read(live).value.GetMeshGL64();
  const MeshGL64 want0 = (a0 ^ b0).GetMeshGL64();
  TASK_CHECK(SameGeometry(m0, want0));
  // Both sources survive into the intersection's origins.
  auto origins = SortedOriginIDs(m0);
  TASK_CHECK(std::find(origins.begin(), origins.end(), idA) != origins.end());
  TASK_CHECK(std::find(origins.begin(), origins.end(), idB) != origins.end());
  // Distinct per-body attributes force property-vertex splits at the seam.
  TASK_CHECK(s.Read(live).value.NumPropVert() >
             s.Read(live).value.NumVert());
  // Origin and transform metadata are populated coherently with the native
  // rebuild (AsOriginal pins the same reserved IDs on both sides), including
  // the faceID vector - here empty in both because no explicit faceIDs were
  // supplied.
  TASK_CHECK(m0.faceID == want0.faceID);
  TASK_CHECK(m0.runTransform.size() == 12 * m0.runOriginalID.size());
  TASK_CHECK(!m0.runOriginalID.empty());

  // Replacing the cutter with a fully-inside sphere changes the real
  // intersection topology (a curved mesh, not a unit cube) and the seam.
  Manifold b1 =
      Tagged(Manifold::Sphere(0.5, 12).Translate({1.0, 1.0, 1.0}), 1, 99)
          .AsOriginal(static_cast<int>(idB));
  TASK_CHECK(s.Commit({{hb, b1}}) == 1);
  const MeshGL64 m1 = s.Read(live).value.GetMeshGL64();
  const MeshGL64 want1 = (a0 ^ b1).GetMeshGL64();
  TASK_CHECK(SameGeometry(m1, want1));
  TASK_CHECK(m1.NumTri() != m0.NumTri());
  origins = SortedOriginIDs(m1);
  TASK_CHECK(std::find(origins.begin(), origins.end(), idA) != origins.end());
  TASK_CHECK(std::find(origins.begin(), origins.end(), idB) != origins.end());
  return 0;
}

int GeomBatchRejectionLeavesStateIntact() {
  EditableCSG s;
  const size_t a = s.Add(Manifold::Cube({1, 1, 1}));
  const size_t b = s.Add(Manifold::Cube({1, 1, 1}));
  const size_t c = s.Add(Manifold::Cube({1, 1, 1}));
  Manifold root = s.Leaf(a) + s.Leaf(b);
  const auto before = s.Read(root);

  // TASK_CHECK expands to a `return 1`, so this helper itself returns int
  // (0 = all checks passed) instead of relying on the macro inside a void
  // lambda.
  auto expectReject =
      [&](const std::vector<std::pair<size_t, Manifold>>& batch) -> int {
    const uint64_t rev = s.Read(root).revision;
    if (!task_check(ThrowsInvalidArgument([&] { s.Commit(batch); }),
                    "reject batch", __FILE__, __LINE__))
      return 1;
    if (!task_check(s.Read(root).revision == rev, "revision unchanged",
                    __FILE__, __LINE__))
      return 1;
    return 0;
  };
  TASK_CHECK(expectReject({{999u, Manifold::Cube({1, 1, 1})}}) == 0);
  TASK_CHECK(expectReject({{a, Manifold::Cube({1, 1, 1})},
                           {a, Manifold::Cube({2, 2, 2})}}) == 0);
  TASK_CHECK(expectReject({{b, ErrorManifold()}}) == 0);
  TASK_CHECK(expectReject({{b, NonFiniteManifold()}}) == 0);
  TASK_CHECK(expectReject({{b, s.Leaf(c)}}) == 0);  // live operand rejected
  TASK_CHECK(ThrowsInvalidArgument([&] { s.Add(ErrorManifold()); }));
  TASK_CHECK(ThrowsInvalidArgument([&] { s.Add(NonFiniteManifold()); }));
  TASK_CHECK(ThrowsInvalidArgument([&] { s.Add(s.Leaf(a)); }));

  // The whole failed batch left the generation and geometry untouched.
  const auto after = s.Read(root);
  TASK_CHECK(after.revision == before.revision);
  TASK_CHECK(SameGeometry(after.value.GetMeshGL64(),
                          before.value.GetMeshGL64()));
  return 0;
}

int GeomEmptyOperandsAndDifferenceOrder() {
  EditableCSG s;
  const size_t a = s.Add(Manifold::Cube({2, 2, 2}));
  const size_t b = s.Add(Manifold());
  const size_t c =
      s.Add(Manifold::Cube({1, 1, 1}).Translate({1, 1, 1}));
  Manifold live = (s.Leaf(a) - s.Leaf(b)) - s.Leaf(c);
  Manifold native =
      (Manifold::Cube({2, 2, 2}) - Manifold()) -
      Manifold::Cube({1, 1, 1}).Translate({1, 1, 1});
  TASK_CHECK(SameGeometry(s.Read(live).value.GetMeshGL64(),
                          native.GetMeshGL64()));

  // Swap an operand to empty and back: parity with native each time.
  TASK_CHECK(s.Commit({{a, Manifold()}}) == 1);
  TASK_CHECK(s.Read(live).value.IsEmpty());
  TASK_CHECK(s.Read(live).value.Status() == Manifold::Error::NoError);
  Manifold a2 = Manifold::Cube({2, 2, 2}).Translate({0, 0, 4});
  TASK_CHECK(s.Commit({{a, a2}, {b, Manifold::Cube({1, 1, 1})}}) == 2);
  Manifold native2 =
      (a2 - Manifold::Cube({1, 1, 1})) -
      Manifold::Cube({1, 1, 1}).Translate({1, 1, 1});
  TASK_CHECK(SameGeometry(s.Read(live).value.GetMeshGL64(),
                          native2.GetMeshGL64()));

  // Compose (disjoint) and BatchBoolean over live leaves match native.
  EditableCSG s2;
  const size_t x = s2.Add(Manifold::Cube({1, 1, 1}));
  const size_t y =
      s2.Add(Manifold::Cube({1, 1, 1}).Translate({5, 5, 5}));
  Manifold lx = s2.Leaf(x), ly = s2.Leaf(y);
  Manifold composeLive = Manifold::Compose({lx, ly});
  Manifold composeNative =
      Manifold::Compose({Manifold::Cube({1, 1, 1}),
                         Manifold::Cube({1, 1, 1}).Translate({5, 5, 5})});
  TASK_CHECK(SameGeometry(s2.Read(composeLive).value.GetMeshGL64(),
                          composeNative.GetMeshGL64()));
  Manifold batchLive =
      Manifold::BatchBoolean({lx, ly}, OpType::Intersect);
  TASK_CHECK(s2.Read(batchLive).value.IsEmpty());
  return 0;
}

int GeomDirectQueriesStayLiveAndCoherent() {
  EditableCSG s;
  const size_t a = s.Add(Manifold::Cube({3, 2, 2}));
  const size_t b =
      s.Add(Manifold::Cube({1, 1, 3}).Translate({1, .5, -.5}));
  Manifold root = s.Leaf(a) - s.Leaf(b);

  // Direct queries on the live expression each pin one whole generation and,
  // crucially, do not freeze the expression: it must keep tracking commits.
  TASK_CHECK(root.Status() == Manifold::Error::NoError);
  TASK_CHECK(std::abs(root.Volume() - 10.0) < 1e-9);
  const MeshGL64 m0 = root.GetMeshGL64();
  TASK_CHECK(m0.NumTri() > 0);

  s.Commit({{a, Manifold::Cube({4, 2, 2})}});
  TASK_CHECK(std::abs(root.Volume() - 14.0) < 1e-9);
  const MeshGL64 m1 = root.GetMeshGL64();
  TASK_CHECK(!SameGeometry(m1, m0));
  Manifold expected = Manifold::Cube({4, 2, 2}) -
                      Manifold::Cube({1, 1, 3}).Translate({1, .5, -.5});
  TASK_CHECK(SameGeometry(m1, expected.GetMeshGL64()));
  return 0;
}

int GeomSnapshotIndependence() {
  EditableCSG s;
  const size_t a = s.Add(Tagged(Manifold::Cube({2, 2, 2}), 1, 1));
  const size_t b =
      s.Add(Tagged(Manifold::Cube({1, 1, 1}).Translate({1, 1, 1}), 1, 2));
  Manifold root = s.Leaf(a) - s.Leaf(b);
  const auto old = s.Read(root);
  const MeshGL64 oldMesh = old.value.GetMeshGL64();
  const MeshGL64 oldMeshCopy = oldMesh;

  s.Commit({{a, Tagged(Manifold::Cube({3, 3, 3}), 1, 3)}});
  s.Commit({{b, Tagged(Manifold::Cube({2, 2, 2}), 1, 4)}});
  const auto now = s.Read(root);
  TASK_CHECK(now.revision == 2);
  TASK_CHECK(old.revision == 0);
  // The held Snapshot and an earlier extracted mesh are untouched by later
  // commits and reads.
  TASK_CHECK(SameGeometry(old.value.GetMeshGL64(), oldMeshCopy));
  TASK_CHECK(oldMesh.vertProperties == oldMeshCopy.vertProperties);
  TASK_CHECK(oldMesh.triVerts == oldMeshCopy.triVerts);
  TASK_CHECK(!SameGeometry(now.value.GetMeshGL64(), oldMeshCopy));
  return 0;
}

// ===========================================================================
// concurrency group
// ===========================================================================

struct RoundSync {
  std::mutex mutex;
  std::condition_variable roundStart;
  std::condition_variable allEntered;
  std::condition_variable roundDone;
  int round = 0;        // number of rounds released to the readers
  int entered = 0;      // readers that entered Read in the current round
  int finished = 0;     // readers that finished the current round
  bool stop = false;
};

int ConcurrentCommitterAndReaders() {
  constexpr int kReaders = 4;
  constexpr int kRounds = 3;
  constexpr int kReadsPerRound = 4;

  EditableCSG s;
  const size_t base = s.Add(Tagged(Manifold::Cube({3, 2, 2}), 2, 1));
  const size_t tool = s.Add(
      Tagged(Manifold::Cube({1, 1, 3}).Translate({1, .5, -.5}), 2, 2));
  Manifold root = s.Leaf(base) - s.Leaf(tool);

  // Two distinguishable replacement sets per round; precompute the native,
  // independently rebuilt expected mesh for every revision on this thread.
  struct Expected {
    MeshGL64 mesh;
    double volume;
  };
  std::vector<Expected> expected(kRounds + 1);
  {
    Manifold nBase = Tagged(Manifold::Cube({3, 2, 2}), 2, 1);
    Manifold nTool =
        Tagged(Manifold::Cube({1, 1, 3}).Translate({1, .5, -.5}), 2, 2);
    Manifold g0 = nBase - nTool;
    expected[0] = {g0.GetMeshGL64(), g0.Volume()};
  }
  std::vector<std::pair<Manifold, Manifold>> generations;
  for (int r = 1; r <= kRounds; ++r) {
    Manifold nBase = Tagged(Manifold::Cube({3.0 + r, 2, 2}), 2, 10.0 * r);
    Manifold nTool =
        Tagged(Manifold::Cube({1.0, 1.0, 1.0 + r}).Translate({1.0, .5, -.5}),
               2, 20.0 * r);
    generations.emplace_back(nBase, nTool);
    Manifold g = nBase - nTool;
    expected[r] = {g.GetMeshGL64(), g.Volume()};
  }

  RoundSync sync;
  std::atomic<int> failures{0};

  // Every reader works from its own copy of the live expression, exactly as
  // the concurrency contract describes.
  auto reader = [&](int) {
    Manifold local = root;
    for (int r = 1; r <= kRounds; ++r) {
      {
        std::unique_lock<std::mutex> lock(sync.mutex);
        sync.roundStart.wait(
            lock, [&] { return sync.round >= r || sync.stop; });
        if (sync.stop) {
          failures.fetch_add(1);
          return;
        }
      }
      // Announce entry before the first Read: the committer waits for every
      // reader to be in flight, so the commit below genuinely overlaps these
      // reads instead of happening in a quiescent gap.
      {
        std::lock_guard<std::mutex> lock(sync.mutex);
        ++sync.entered;
        if (sync.entered == kReaders * r) sync.allEntered.notify_all();
      }
      for (int k = 0; k < kReadsPerRound; ++k) {
        const auto snap = s.Read(local);
        // Only revisions r-1 and r can exist while this round is in flight.
        if (snap.revision != static_cast<uint64_t>(r - 1) &&
            snap.revision != static_cast<uint64_t>(r)) {
          failures.fetch_add(1);
          continue;
        }
        const MeshGL64 got = snap.value.GetMeshGL64();
        const Expected& want = expected[static_cast<size_t>(snap.revision)];
        if (!SameGeometry(got, want.mesh) ||
            std::abs(snap.value.Volume() - want.volume) > 1e-9) {
          failures.fetch_add(1);
        }
      }
      {
        std::unique_lock<std::mutex> lock(sync.mutex);
        ++sync.finished;
        if (sync.finished == kReaders * r) sync.roundDone.notify_all();
        // Hold this round's readers here until the next round is released,
        // keeping the per-round accounting exact.
        sync.roundStart.wait(
            lock, [&] { return sync.round > r || sync.stop; });
      }
    }
  };

  std::vector<std::thread> threads;
  for (int i = 0; i < kReaders; ++i) threads.emplace_back(reader, i);

  for (int r = 1; r <= kRounds; ++r) {
    {
      std::lock_guard<std::mutex> lock(sync.mutex);
      sync.round = r;
    }
    sync.roundStart.notify_all();
    {
      // Deterministic overlap point: all readers are inside their read loop
      // before the committing thread changes the generation. No sleeps.
      std::unique_lock<std::mutex> lock(sync.mutex);
      sync.allEntered.wait(
          lock, [&] { return sync.entered == kReaders * r; });
    }
    const uint64_t rev = s.Commit(
        {{base, generations[r - 1].first},
         {tool, generations[r - 1].second}});
    if (rev != static_cast<uint64_t>(r)) failures.fetch_add(1);
    {
      std::unique_lock<std::mutex> lock(sync.mutex);
      sync.roundDone.wait(
          lock, [&] { return sync.finished == kReaders * r; });
    }
  }
  {
    std::lock_guard<std::mutex> lock(sync.mutex);
    sync.stop = true;
  }
  sync.roundStart.notify_all();
  for (auto& t : threads) t.join();
  TASK_CHECK(failures.load() == 0);

  // Final state matches the last independent rebuild.
  const auto finalSnap = s.Read(root);
  TASK_CHECK(finalSnap.revision == static_cast<uint64_t>(kRounds));
  TASK_CHECK(SameGeometry(finalSnap.value.GetMeshGL64(),
                          expected[kRounds].mesh));
  return 0;
}

}  // namespace

const task_case task_cases[] = {
    {"dependency", "shared_roots_invalidation", &DepSharedRootsAndInvalidation},
    {"dependency", "transform_and_manifold_copies",
     &DepTransformCopiesAndManifoldCopies},
    {"dependency", "session_mixing_and_destruction",
     &DepSessionMixAndDestruction},
    {"dependency", "handle_and_revision_rules", &DepHandleAndRevisionRules},
    {"geometry", "native_parity_generations", &GeomNativeParityAcrossGenerations},
    {"geometry", "intersection_origins_property_seams",
     &GeomIntersectionOriginsAndPropertySeams},
    {"geometry", "batch_rejection_atomic", &GeomBatchRejectionLeavesStateIntact},
    {"geometry", "empty_operands_compose_batch",
     &GeomEmptyOperandsAndDifferenceOrder},
    {"geometry", "direct_queries_stay_live",
     &GeomDirectQueriesStayLiveAndCoherent},
    {"geometry", "snapshot_independence", &GeomSnapshotIndependence},
    {"concurrency", "committer_and_readers", &ConcurrentCommitterAndReaders},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

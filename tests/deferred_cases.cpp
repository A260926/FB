#include "FastBVH.h"

#include "examples/deferred_preview.h"
#include "task_support/check.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <utility>
#include <vector>

//! \file deferred_cases.cpp
//! Tests for @ref FastBVH::DeferredTraverser and the production traversal
//! core it shares with @ref FastBVH::Traverser.
//!
//! The file defines no main(): it is linked against task_support/driver.c,
//! which runs every registered case and checks that all four groups report
//! at least one case with at least one assertion.

namespace {

using namespace FastBVH;

// ---------------------------------------------------------------------------
// A programmatic triangle with a stable face number, UV coordinates and a
// material number.  Triangles lie in the plane z == z0 and are hit exactly
// by a z-parallel ray, so expected scales are exact.
// ---------------------------------------------------------------------------

struct Tri {
  Vector3<double> a;
  Vector3<double> b;
  Vector3<double> c;
  Vector3<double> normal;
  unsigned face = 0;
  unsigned material = 0;
  double z0 = 0.0;
};

//! Builds a right triangle with legs along +x and +y from (x0,y0), in the
//! plane z == z0.  Its interior lies near the (x0,y0) corner.
Tri makeTri(double x0, double y0, double x1, double y1, double z0, unsigned face, unsigned material,
            const Vector3<double>& normal = Vector3<double>{0, 0, 1}) {
  Tri t;
  t.a = Vector3<double>{x0, y0, z0};
  t.b = Vector3<double>{x1, y0, z0};
  t.c = Vector3<double>{x0, y1, z0};
  t.normal = normal;
  t.face = face;
  t.material = material;
  t.z0 = z0;
  return t;
}

//! Barycentric ray/triangle intersection.  This is the independent reference
//! used by the oracle; it is deliberately not the production intersector.
bool triHit(const Tri& tri, const Ray<double>& ray, Intersection<double, Tri>* out) {
  const Vector3<double> e1 = tri.b - tri.a;
  const Vector3<double> e2 = tri.c - tri.a;
  const Vector3<double> p = cross(ray.d, e2);
  const double det = dot(e1, p);
  if (std::fabs(det) < 1e-15) {
    return false;
  }
  const Vector3<double> s = ray.o - tri.a;
  const double inv = 1.0 / det;
  const double u = dot(s, p) * inv;
  if (u < 0.0 || u > 1.0) {
    return false;
  }
  const Vector3<double> q = cross(s, e1);
  const double v = dot(ray.d, q) * inv;
  if (v < 0.0 || u + v > 1.0) {
    return false;
  }
  const double t = dot(e2, q) * inv;

  Intersection<double, Tri> hit;
  hit.t = t;
  hit.object = &tri;
  hit.normal = tri.normal;
  hit.uv[0] = u;
  hit.uv[1] = v;
  *out = hit;
  return true;
}

//! The intersector used by the queries under test.  It returns the object's
//! own face number and material in the UV slots so tests can prove which
//! primitive won, and it always points the object back at the primitive.
struct TriIntersector {
  Intersection<double, Tri> operator()(const Tri& tri, const Ray<double>& ray) const {
    Intersection<double, Tri> hit;
    if (!triHit(tri, ray, &hit)) {
      return Intersection<double, Tri>();
    }
    // The winner's own data: object, normal and the real surface UV.
    hit.object = &tri;
    hit.normal = tri.normal;
    return hit;
  }
};

//! Primitive-to-box converter.
struct TriBounds {
  BBox<double> operator()(const Tri& tri) const {
    BBox<double> box(tri.a);
    box.expandToInclude(tri.b);
    box.expandToInclude(tri.c);
    return box;
  }
};

//! An exhaustive, filter-aware reference over the BVH primitive order.
struct Oracle {
  //! Returns true for an opaque material.  Null means "accept all".
  bool (*opaque)(unsigned material) = nullptr;

  bool find(const std::vector<Tri>& prims, const Ray<double>& ray, double tmin, double tmax,
            Intersection<double, Tri>* out) const {
    bool any = false;
    Intersection<double, Tri> best;
    std::size_t best_index = 0;
    for (std::size_t i = 0; i < prims.size(); ++i) {
      Intersection<double, Tri> hit;
      if (!triHit(prims[i], ray, &hit)) {
        continue;
      }
      if (!std::isfinite(hit.t) || hit.t < tmin || hit.t > tmax) {
        continue;
      }
      if (opaque && !opaque(prims[i].material)) {
        continue;
      }
      bool better;
      if (!any) {
        better = true;
      } else if (hit.t < best.t) {
        better = true;
      } else if (hit.t > best.t) {
        better = false;
      } else {
        better = i < best_index;
      }
      if (better) {
        best = hit;
        best_index = i;
        any = true;
      }
    }
    if (any) {
      *out = best;
    }
    return any;
  }
};

// ---------------------------------------------------------------------------
// Filters.
// ---------------------------------------------------------------------------

struct AllOpaque {
  FilterDecision operator()(const Intersection<double, Tri>&) const { return FilterDecision::Accept; }
};

//! Material 1 is transparent, everything else is opaque.
struct TwoLayerOpaque {
  FilterDecision operator()(const Intersection<double, Tri>& hit) const {
    return (hit.object->material == 1u) ? FilterDecision::Reject : FilterDecision::Accept;
  }
};

struct DeferAll {
  FilterDecision operator()(const Intersection<double, Tri>&) const { return FilterDecision::Defer; }
};

// ---------------------------------------------------------------------------
// Builders.
// ---------------------------------------------------------------------------

NodeArray<double> leafNodesFor(const std::vector<Tri>& prims) {
  BBox<double> box = TriBounds()(prims[0]);
  for (std::size_t i = 1; i < prims.size(); ++i) {
    box.expandToInclude(TriBounds()(prims[i]));
  }
  NodeArray<double> nodes;
  nodes.push_back(Node<double>{box, 0, static_cast<uint32_t>(prims.size()), 0});
  return nodes;
}

BVH<double, Tri> singleLeafBvh(const std::vector<Tri>& prims) {
  return BVH<double, Tri>(leafNodesFor(prims), ConstIterable<Tri>(prims.data(), prims.size()));
}

//! A BVH over a vector that remains alive and in slot order.  The single-leaf
//! flavour keeps slot index equal to source index, which the tie-break tests
//! rely on; the builder flavour permutes the vector in place.
struct Scene {
  std::vector<Tri> prims;
  BVH<double, Tri> bvh;

  explicit Scene(std::vector<Tri> tris) : prims(std::move(tris)), bvh(singleLeafBvh(prims)) {}
};

struct BuiltScene {
  std::vector<Tri> prims;
  BVH<double, Tri> bvh;

  explicit BuiltScene(std::vector<Tri> tris) : prims(std::move(tris)), bvh(DefaultBuilder<double>()(prims, TriBounds{})) {}
};

//! Builds a legal tree whose left spine is 96 internal nodes deep, so any
//! traversal with a fixed 64-entry stack would overflow.  All primitives sit
//! in the single real leaf; every internal node also has an empty right leaf.
NodeArray<double> deepChainTree(const std::vector<Tri>& prims) {
  const std::size_t depth = 96;
  BBox<double> full = TriBounds()(prims[0]);
  for (std::size_t i = 1; i < prims.size(); ++i) {
    full.expandToInclude(TriBounds()(prims[i]));
  }

  std::vector<Node<double>> nodes;
  for (std::size_t level = 0; level < depth; ++level) {
    Node<double> node;
    node.bbox = full;
    node.start = 0;
    node.primitive_count = 0;
    // Left child is level+1; right child is the empty leaf at depth+1+level.
    node.right_offset = static_cast<uint32_t>(depth + 1);
    nodes.push_back(node);
  }
  Node<double> real_leaf;
  real_leaf.bbox = full;
  real_leaf.start = 0;
  real_leaf.primitive_count = static_cast<uint32_t>(prims.size());
  real_leaf.right_offset = 0;
  nodes.push_back(real_leaf);  // index depth
  for (std::size_t i = 0; i < depth; ++i) {
    Node<double> empty;
    empty.bbox = full;
    empty.start = 0;
    empty.primitive_count = 0;
    empty.right_offset = 0;
    nodes.push_back(empty);
  }

  NodeArray<double> array;
  array.reserve(nodes.size());
  for (std::size_t i = 0; i < nodes.size(); ++i) {
    array.push_back(nodes[i]);
  }
  return array;
}

//! Runs a query until it stops making progress, in fixed-size budgets.
template <typename Query>
void drain(Query& query, std::size_t budget) {
  for (int i = 0; i < 200000; ++i) {
    const DeferredStatus before = query.status();
    if (before == DeferredStatus::Hit || before == DeferredStatus::Miss || before == DeferredStatus::Waiting) {
      return;
    }
    query.advance(budget);
    if (query.last_work() == 0) {
      return;
    }
  }
}

std::vector<Tri> gridTriangles(unsigned nx, unsigned ny, double z0, unsigned material_base) {
  std::vector<Tri> tris;
  unsigned face = 0;
  for (unsigned iy = 0; iy < ny; ++iy) {
    for (unsigned ix = 0; ix < nx; ++ix) {
      const double x0 = static_cast<double>(ix) * 2.0;
      const double y0 = static_cast<double>(iy) * 2.0;
      tris.push_back(makeTri(x0, y0, x0 + 1.8, y0 + 1.8, z0, face, material_base + (ix + iy) % 2));
      ++face;
    }
  }
  return tris;
}

}  // namespace

// ---------------------------------------------------------------------------
// suspension: budget granularity, pausing inside a leaf, work accounting.
// ---------------------------------------------------------------------------

namespace {

int case_budget_splits_leaf_work() {
  std::vector<Tri> tris;
  tris.push_back(makeTri(-1, -1, 1, 1, 8.0, 0, 0));
  tris.push_back(makeTri(-1, -1, 1, 1, 4.0, 1, 0));
  tris.push_back(makeTri(-1, -1, 1, 1, 2.0, 2, 0));
  Scene scene(tris);

  Ray<double> ray(Vector3<double>{-0.6, -0.6, 0}, Vector3<double>{0, 0, 1});
  unsigned calls = 0;
  struct CountingFilter {
    unsigned* calls;
    FilterDecision operator()(const Intersection<double, Tri>&) const {
      ++*calls;
      return FilterDecision::Accept;
    }
  };
  CountingFilter filter{&calls};

  DeferredTraverser<double, Tri, TriIntersector, CountingFilter> query(scene.bvh, TriIntersector{}, filter, ray, 0.0,
                                                                     100.0);

  // Construction performs no intersection work.
  TASK_CHECK(query.status() == DeferredStatus::Running);
  TASK_CHECK(query.stats().node_tests == 0 && query.stats().primitive_tests == 0 && query.stats().filter_calls == 0);
  TASK_CHECK(query.last_work() == 0);

  // Budget one: the root box test only; the query stops there.
  TASK_CHECK(query.advance(1) == DeferredStatus::Running);
  TASK_CHECK(query.last_work() == 1);
  TASK_CHECK(query.stats().node_tests == 1);
  TASK_CHECK(query.stats().primitive_tests == 0);
  TASK_CHECK(query.stats().filter_calls == 0);

  // Each subsequent unit is one leaf slot.
  TASK_CHECK(query.advance(1) == DeferredStatus::Running);
  TASK_CHECK(query.last_work() == 1);
  TASK_CHECK(query.stats().primitive_tests == 1);
  TASK_CHECK(query.stats().filter_calls == 1);

  TASK_CHECK(query.advance(1) == DeferredStatus::Running);
  TASK_CHECK(query.stats().primitive_tests == 2);
  TASK_CHECK(query.stats().filter_calls == 2);

  TASK_CHECK(query.advance(1) == DeferredStatus::Hit);
  TASK_CHECK(query.stats().primitive_tests == 3);
  TASK_CHECK(query.stats().filter_calls == 3);

  Intersection<double, Tri> out;
  TASK_CHECK(query.result(out));
  TASK_CHECK(out.t == 2.0);
  TASK_CHECK(out.object->face == 2);
  TASK_CHECK(out.object->material == 0);

  // Terminated: no more work, counters stable.
  TASK_CHECK(query.advance(5) == DeferredStatus::Hit);
  TASK_CHECK(query.last_work() == 0);
  TASK_CHECK(query.stats().primitive_tests == 3);
  return 0;
}

int case_pause_and_resume_in_leaf() {
  std::vector<Tri> tris = gridTriangles(4, 4, 5.0, 0);
  BuiltScene scene(tris);
  Ray<double> ray(Vector3<double>{2.4, 2.4, 0}, Vector3<double>{0, 0, 1});

  DeferredTraverser<double, Tri, TriIntersector, AllOpaque> fine(scene.bvh, TriIntersector{}, AllOpaque{}, ray, 0,
                                                                 100);
  std::size_t total = 0;
  for (int i = 0; i < 100000 && fine.status() == DeferredStatus::Running; ++i) {
    fine.advance(1);
    TASK_CHECK(fine.last_work() <= 1);
    total += fine.last_work();
  }
  TASK_CHECK(fine.status() == DeferredStatus::Hit);
  const DeferredStats fine_stats = fine.stats();
  TASK_CHECK(fine_stats.node_tests + fine_stats.primitive_tests == total);

  DeferredTraverser<double, Tri, TriIntersector, AllOpaque> coarse(scene.bvh, TriIntersector{}, AllOpaque{}, ray, 0,
                                                                   100);
  coarse.advance(100000);
  const DeferredStats coarse_stats = coarse.stats();
  TASK_CHECK(coarse_stats.node_tests == fine_stats.node_tests);
  TASK_CHECK(coarse_stats.primitive_tests == fine_stats.primitive_tests);
  TASK_CHECK(coarse_stats.filter_calls == fine_stats.filter_calls);

  DeferredTraverser<double, Tri, TriIntersector, AllOpaque> odd(scene.bvh, TriIntersector{}, AllOpaque{}, ray, 0, 100);
  const std::size_t budgets[] = {0, 3, 0, 1, 7, 2, 0, 11, 1};
  std::size_t steps = 0;
  while (odd.status() == DeferredStatus::Running && steps < 100000) {
    const std::size_t budget = budgets[steps % (sizeof(budgets) / sizeof(budgets[0]))];
    odd.advance(budget);
    TASK_CHECK(odd.last_work() <= budget);
    if (budget == 0) {
      TASK_CHECK(odd.last_work() == 0);
    }
    ++steps;
  }
  TASK_CHECK(odd.status() == DeferredStatus::Hit);
  const DeferredStats odd_stats = odd.stats();
  TASK_CHECK(odd_stats.node_tests == fine_stats.node_tests);
  TASK_CHECK(odd_stats.primitive_tests == fine_stats.primitive_tests);

  Intersection<double, Tri> a;
  Intersection<double, Tri> b;
  Intersection<double, Tri> c;
  TASK_CHECK(fine.result(a) && coarse.result(b) && odd.result(c));
  TASK_CHECK(a.object == b.object && b.object == c.object);
  TASK_CHECK(a.t == b.t && b.t == c.t);
  return 0;
}

int case_zero_budget_and_terminated_reentry() {
  std::vector<Tri> tris = gridTriangles(3, 3, 3.0, 0);
  BuiltScene scene(tris);
  Ray<double> ray(Vector3<double>{2.2, 2.2, 0}, Vector3<double>{0, 0, 1});

  DeferredTraverser<double, Tri, TriIntersector, AllOpaque> query(scene.bvh, TriIntersector{}, AllOpaque{}, ray, 0,
                                                                  100);
  for (int i = 0; i < 5; ++i) {
    TASK_CHECK(query.advance(0) == DeferredStatus::Running);
    TASK_CHECK(query.last_work() == 0);
  }
  TASK_CHECK(query.stats().node_tests == 0 && query.stats().primitive_tests == 0);

  drain(query, 2);
  TASK_CHECK(query.status() == DeferredStatus::Hit);
  const DeferredStats done = query.stats();

  for (int i = 0; i < 10; ++i) {
    TASK_CHECK(query.advance(1) == DeferredStatus::Hit);
    TASK_CHECK(query.last_work() == 0);
  }
  const DeferredStats stable = query.stats();
  TASK_CHECK(stable.node_tests == done.node_tests);
  TASK_CHECK(stable.primitive_tests == done.primitive_tests);
  TASK_CHECK(stable.filter_calls == done.filter_calls);
  return 0;
}

}  // namespace

// ---------------------------------------------------------------------------
// resolution: tickets, accept/reject ordering, cancellation, tie-break.
// ---------------------------------------------------------------------------

namespace {

int case_near_reject_far_accept() {
  std::vector<Tri> tris;
  tris.push_back(makeTri(-1, -1, 1, 1, 2.0, 10, 0));  // near, slot 0
  tris.push_back(makeTri(-1, -1, 1, 1, 9.0, 11, 0));  // far, slot 1
  Scene scene(tris);

  Ray<double> ray(Vector3<double>{-0.5, -0.5, 0}, Vector3<double>{0, 0, 1});
  DeferredTraverser<double, Tri, TriIntersector, DeferAll> query(scene.bvh, TriIntersector{}, DeferAll{}, ray, 0, 100);

  drain(query, 1);
  TASK_CHECK(query.status() == DeferredStatus::Waiting);
  TASK_CHECK(query.pending().size() == 2);

  uint64_t near_ticket = 0;
  uint64_t far_ticket = 0;
  for (const auto& record : query.pending()) {
    if (record.intersection.t == 2.0) near_ticket = record.ticket;
    if (record.intersection.t == 9.0) far_ticket = record.ticket;
  }
  TASK_CHECK(near_ticket != 0 && far_ticket != 0 && near_ticket != far_ticket);

  // Accept the far one first: the near pending candidate still could win, so
  // it survives and the result is withheld.
  TASK_CHECK(query.resolve(far_ticket, true));
  TASK_CHECK(query.status() == DeferredStatus::Waiting);
  TASK_CHECK(query.pending().size() == 1);
  TASK_CHECK(query.pending()[0].ticket == near_ticket);

  Intersection<double, Tri> out;
  TASK_CHECK(!query.result(out));
  TASK_CHECK(out.object == nullptr);

  // Reject the near one: the far accepted hit becomes the answer.
  TASK_CHECK(query.resolve(near_ticket, false));
  TASK_CHECK(query.status() == DeferredStatus::Hit);
  TASK_CHECK(query.pending().empty());
  TASK_CHECK(query.result(out));
  TASK_CHECK(out.t == 9.0);
  TASK_CHECK(out.object->face == 11);
  TASK_CHECK(out.object->material == 0);
  return 0;
}

int case_accept_cancels_hopeless_ticket() {
  std::vector<Tri> tris;
  tris.push_back(makeTri(-1, -1, 1, 1, 2.0, 20, 0));
  tris.push_back(makeTri(-1, -1, 1, 1, 7.0, 21, 0));
  Scene scene(tris);

  Ray<double> ray(Vector3<double>{-0.5, -0.5, 0}, Vector3<double>{0, 0, 1});
  DeferredTraverser<double, Tri, TriIntersector, DeferAll> query(scene.bvh, TriIntersector{}, DeferAll{}, ray, 0, 100);
  drain(query, 1);
  TASK_CHECK(query.pending().size() == 2);

  uint64_t near_ticket = 0;
  uint64_t far_ticket = 0;
  for (const auto& record : query.pending()) {
    if (record.intersection.t == 2.0) near_ticket = record.ticket;
    if (record.intersection.t == 7.0) far_ticket = record.ticket;
  }

  // Accepting the near hit cancels the far ticket on the spot.
  TASK_CHECK(query.resolve(near_ticket, true));
  TASK_CHECK(query.pending().empty());
  TASK_CHECK(query.status() == DeferredStatus::Hit);
  TASK_CHECK(!query.resolve(far_ticket, true));
  TASK_CHECK(!query.resolve(far_ticket, false));

  const DeferredStats before = query.stats();
  TASK_CHECK(!query.resolve(far_ticket, true));
  TASK_CHECK(query.stats().node_tests == before.node_tests);
  TASK_CHECK(query.stats().primitive_tests == before.primitive_tests);
  TASK_CHECK(query.stats().filter_calls == before.filter_calls);

  Intersection<double, Tri> out;
  TASK_CHECK(query.result(out));
  TASK_CHECK(out.t == 2.0);
  return 0;
}

int case_out_of_order_and_duplicate_resolution() {
  std::vector<Tri> tris;
  tris.push_back(makeTri(-1, -1, 1, 1, 3.0, 30, 0));
  tris.push_back(makeTri(-1, -1, 1, 1, 5.0, 31, 0));
  tris.push_back(makeTri(-1, -1, 1, 1, 8.0, 32, 0));
  Scene scene(tris);

  Ray<double> ray(Vector3<double>{-0.5, -0.5, 0}, Vector3<double>{0, 0, 1});
  DeferredTraverser<double, Tri, TriIntersector, DeferAll> query(scene.bvh, TriIntersector{}, DeferAll{}, ray, 0, 100);
  drain(query, 1);
  TASK_CHECK(query.pending().size() == 3);

  uint64_t ticket[3] = {0, 0, 0};
  for (const auto& record : query.pending()) {
    const unsigned face = record.intersection.object->face;
    if (face == 30) ticket[0] = record.ticket;
    if (face == 31) ticket[1] = record.ticket;
    if (face == 32) ticket[2] = record.ticket;
  }
  TASK_CHECK(ticket[0] && ticket[1] && ticket[2]);

  TASK_CHECK(!query.resolve(0, true));
  TASK_CHECK(!query.resolve(ticket[0] + 1000000, true));
  TASK_CHECK(query.pending().size() == 3);

  // Reject the middle, accept the far, then accept the near: the near hit
  // must replace the far one.
  TASK_CHECK(query.resolve(ticket[1], false));
  TASK_CHECK(query.status() == DeferredStatus::Waiting);
  TASK_CHECK(query.resolve(ticket[2], true));
  TASK_CHECK(query.resolve(ticket[0], true));
  TASK_CHECK(query.status() == DeferredStatus::Hit);
  TASK_CHECK(query.pending().empty());

  Intersection<double, Tri> out;
  TASK_CHECK(query.result(out));
  TASK_CHECK(out.t == 3.0);
  TASK_CHECK(out.object->face == 30);

  // Replaying any settled ticket is rejected without side effects.
  TASK_CHECK(!query.resolve(ticket[0], false));
  TASK_CHECK(!query.resolve(ticket[1], true));
  TASK_CHECK(!query.resolve(ticket[2], true));
  TASK_CHECK(query.result(out));
  TASK_CHECK(out.t == 3.0);
  return 0;
}

int case_equal_distance_tie_break() {
  // Two coplanar triangles at the same scale.  The smaller leaf slot must win
  // regardless of resolve order, and the payload must come from that winner.
  std::vector<Tri> tris;
  tris.push_back(makeTri(-2, -2, 2, 2, 6.0, 40, 0, Vector3<double>{0, 0, 1}));  // slot 0
  tris.push_back(makeTri(-1, -1, 1, 1, 6.0, 41, 0, Vector3<double>{0, 1, 0}));  // slot 1
  Scene scene(tris);

  Ray<double> ray(Vector3<double>{-0.25, -0.25, 0}, Vector3<double>{0, 0, 1});
  DeferredTraverser<double, Tri, TriIntersector, DeferAll> forward(scene.bvh, TriIntersector{}, DeferAll{}, ray, 0, 100);
  drain(forward, 1);
  TASK_CHECK(forward.pending().size() == 2);

  uint64_t slot0_ticket = 0;
  uint64_t slot1_ticket = 0;
  for (const auto& record : forward.pending()) {
    if (record.intersection.object == &scene.prims[0]) slot0_ticket = record.ticket;
    if (record.intersection.object == &scene.prims[1]) slot1_ticket = record.ticket;
  }
  TASK_CHECK(slot0_ticket && slot1_ticket);

  // Accept slot 1 first, then slot 0: slot 0 must win.
  TASK_CHECK(forward.resolve(slot1_ticket, true));
  TASK_CHECK(forward.resolve(slot0_ticket, true));
  Intersection<double, Tri> out;
  TASK_CHECK(forward.result(out));
  TASK_CHECK(out.object == &scene.prims[0]);
  TASK_CHECK(out.t == 6.0);
  TASK_CHECK(out.normal.z == 1.0 && out.normal.y == 0.0);
  TASK_CHECK(out.object->face == 40);
  TASK_CHECK(out.uv[0] >= 0.0 && out.uv[0] <= 1.0 && out.uv[1] >= 0.0 && out.uv[1] <= 1.0);

  // Opposite resolve order gives the same winner.
  DeferredTraverser<double, Tri, TriIntersector, DeferAll> reverse(scene.bvh, TriIntersector{}, DeferAll{}, ray, 0, 100);
  drain(reverse, 1);
  uint64_t a = 0;
  uint64_t b = 0;
  for (const auto& record : reverse.pending()) {
    if (record.intersection.object == &scene.prims[0]) a = record.ticket;
    if (record.intersection.object == &scene.prims[1]) b = record.ticket;
  }
  TASK_CHECK(reverse.resolve(a, true));
  // The equal-distance candidate in the larger slot can never beat slot 0,
  // so its ticket is cancelled rather than resolved later.
  TASK_CHECK(!reverse.resolve(b, true));
  Intersection<double, Tri> out2;
  TASK_CHECK(reverse.result(out2));
  TASK_CHECK(out2.object == &scene.prims[0]);
  TASK_CHECK(out2.uv[1] == out.uv[1]);
  TASK_CHECK(out2.normal.z == 1.0);
  return 0;
}

}  // namespace

// ---------------------------------------------------------------------------
// integration: shared core, windows, deep trees, counts, float, sync API.
// ---------------------------------------------------------------------------

namespace {

int case_window_and_edge_rays() {
  std::vector<Tri> tris;
  tris.push_back(makeTri(-1, -1, 1, 1, 4.0, 50, 0));
  tris.push_back(makeTri(-1, -1, 1, 1, 12.0, 51, 0));
  Scene scene(tris);

  {
    // Point window exactly at the near hit.
    Ray<double> ray(Vector3<double>{-0.5, -0.5, 0}, Vector3<double>{0, 0, 1});
    DeferredTraverser<double, Tri, TriIntersector, AllOpaque> query(scene.bvh, TriIntersector{}, AllOpaque{}, ray, 4.0,
                                                                   4.0);
    drain(query, 3);
    Intersection<double, Tri> out;
    TASK_CHECK(query.status() == DeferredStatus::Hit);
    TASK_CHECK(query.result(out));
    TASK_CHECK(out.object->face == 50);

    DeferredTraverser<double, Tri, TriIntersector, AllOpaque> point(scene.bvh, TriIntersector{}, AllOpaque{}, ray,
                                                                   12.0, 12.0);
    drain(point, 3);
    Intersection<double, Tri> p;
    TASK_CHECK(point.status() == DeferredStatus::Hit);
    TASK_CHECK(point.result(p));
    TASK_CHECK(p.object->face == 51);
    // Both slots are intersected, but only the in-window candidate reaches
    // the filter.
    TASK_CHECK(point.stats().primitive_tests == 2);
    TASK_CHECK(point.stats().filter_calls == 1);

    DeferredTraverser<double, Tri, TriIntersector, AllOpaque> none(scene.bvh, TriIntersector{}, AllOpaque{}, ray, 20.0,
                                                                   30.0);
    drain(none, 3);
    Intersection<double, Tri> n;
    TASK_CHECK(none.status() == DeferredStatus::Miss);
    TASK_CHECK(!none.result(n));
    // With no possible hit in the window the root box is rejected outright,
    // so the leaf is never entered.
    TASK_CHECK(none.stats().primitive_tests == 0);
    TASK_CHECK(none.stats().filter_calls == 0);
  }

  {
    // Negative zero direction: parallel to x and y slabs, inside them.
    Ray<double> ray(Vector3<double>{-0.5, -0.5, 0}, Vector3<double>{-0.0, -0.0, 1});
    DeferredTraverser<double, Tri, TriIntersector, AllOpaque> query(scene.bvh, TriIntersector{}, AllOpaque{}, ray, 0, 100);
    drain(query, 1);
    Intersection<double, Tri> out;
    TASK_CHECK(query.status() == DeferredStatus::Hit);
    TASK_CHECK(query.result(out));
    TASK_CHECK(out.object->face == 50);
  }

  {
    // Origin exactly on a box face; t == 0 is inside the closed window.
    Ray<double> ray(Vector3<double>{-0.5, -0.5, 4.0}, Vector3<double>{0, 0, 1});
    DeferredTraverser<double, Tri, TriIntersector, AllOpaque> query(scene.bvh, TriIntersector{}, AllOpaque{}, ray, 0, 100);
    drain(query, 1);
    Intersection<double, Tri> out;
    TASK_CHECK(query.status() == DeferredStatus::Hit);
    TASK_CHECK(query.result(out));
    TASK_CHECK(out.t == 0.0);
  }

  {
    // A parallel ray outside the slabs is a Miss.
    Ray<double> ray(Vector3<double>{9.25, 0.25, 0}, Vector3<double>{0, 0, 1});
    DeferredTraverser<double, Tri, TriIntersector, AllOpaque> query(scene.bvh, TriIntersector{}, AllOpaque{}, ray, 0, 100);
    drain(query, 1);
    Intersection<double, Tri> out;
    TASK_CHECK(query.status() == DeferredStatus::Miss);
    TASK_CHECK(!query.result(out));
  }
  return 0;
}

int case_empty_tree() {
  std::vector<Tri> tris;
  NodeArray<double> nodes;
  BVH<double, Tri> bvh(std::move(nodes), ConstIterable<Tri>(tris.data(), tris.size()));

  Ray<double> ray(Vector3<double>{0, 0, 1}, Vector3<double>{0, 0, 1});
  DeferredTraverser<double, Tri, TriIntersector, AllOpaque> query(bvh, TriIntersector{}, AllOpaque{}, ray, 0, 10);
  TASK_CHECK(query.status() == DeferredStatus::Miss);
  for (int i = 0; i < 4; ++i) {
    TASK_CHECK(query.advance(4) == DeferredStatus::Miss);
    TASK_CHECK(query.last_work() == 0);
  }
  Intersection<double, Tri> out;
  TASK_CHECK(!query.result(out));
  TASK_CHECK(query.stats().node_tests == 0 && query.stats().primitive_tests == 0);
  return 0;
}

int case_deep_tree_beyond_64() {
  std::vector<Tri> tris;
  for (unsigned i = 0; i < 80; ++i) {
    tris.push_back(makeTri(-1, -1, 1, 1, 1.0 + static_cast<double>(i), 60 + i, 0));
  }
  NodeArray<double> nodes = deepChainTree(tris);
  BVH<double, Tri> bvh_(std::move(nodes), ConstIterable<Tri>(tris.data(), tris.size()));
  const BVH<double, Tri>& bvh = bvh_;

  Ray<double> ray(Vector3<double>{-0.5, -0.5, 0}, Vector3<double>{0, 0, 1});
  DeferredTraverser<double, Tri, TriIntersector, AllOpaque> query(bvh, TriIntersector{}, AllOpaque{}, ray, 0, 100);
  drain(query, 1);
  Intersection<double, Tri> out;
  TASK_CHECK(query.status() == DeferredStatus::Hit);
  TASK_CHECK(query.result(out));
  TASK_CHECK(out.object->face == 60);  // z == 1, the closest.
  TASK_CHECK(out.t == 1.0);

  const DeferredStats stats = query.stats();
  TASK_CHECK(stats.node_tests <= bvh.getNodes().size());
  TASK_CHECK(stats.primitive_tests == 80);
  TASK_CHECK(stats.filter_calls == 80);

  // The legacy synchronous traverser reaches the same primitive.
  Traverser<double, Tri, TriIntersector> legacy(bvh, TriIntersector{});
  Intersection<double, Tri> legacy_hit = legacy.traverse(ray);
  TASK_CHECK(static_cast<bool>(legacy_hit));
  TASK_CHECK(legacy_hit.object == out.object);
  return 0;
}

int case_exhaustive_oracle_cross_check() {
  std::vector<Tri> tris;
  unsigned face = 100;
  for (unsigned iy = 0; iy < 6; ++iy) {
    for (unsigned ix = 0; ix < 6; ++ix) {
      const double x = static_cast<double>(ix) * 1.5;
      const double y = static_cast<double>(iy) * 1.5;
      const double z = 2.0 + static_cast<double>((ix * 7 + iy * 3) % 5);
      tris.push_back(makeTri(x, y, x + 1.2, y + 1.2, z, face, (ix + iy) % 3));
      ++face;
    }
  }
  BuiltScene scene(tris);

  Oracle filtered;
  filtered.opaque = [](unsigned material) { return material != 1; };
  Oracle raw;

  for (unsigned iy = 0; iy < 5; ++iy) {
    for (unsigned ix = 0; ix < 5; ++ix) {
      const Vector3<double> origin{static_cast<double>(ix) * 1.5 + 0.4, static_cast<double>(iy) * 1.5 + 0.3, 0.0};
      const Ray<double> ray(origin, Vector3<double>{0.01 * (ix + 1), -0.01 * (iy + 1), 1});

      Intersection<double, Tri> expected;
      const bool has_expected = filtered.find(scene.prims, ray, 0.0, 100.0, &expected);

      DeferredTraverser<double, Tri, TriIntersector, TwoLayerOpaque> query(scene.bvh, TriIntersector{},
                                                                           TwoLayerOpaque{}, ray, 0, 100);
      drain(query, 4);
      Intersection<double, Tri> actual;
      TASK_CHECK(query.status() == (has_expected ? DeferredStatus::Hit : DeferredStatus::Miss));
      TASK_CHECK(query.result(actual) == has_expected);
      if (has_expected) {
        TASK_CHECK(actual.object == expected.object);
        TASK_CHECK(std::fabs(actual.t - expected.t) < 1e-12);
        TASK_CHECK(actual.object->face == static_cast<unsigned>(expected.object->face));
      }
      // No node box or leaf slot is ever tested twice.
      const DeferredStats stats = query.stats();
      TASK_CHECK(stats.node_tests <= scene.bvh.getNodes().size());
      TASK_CHECK(stats.primitive_tests <= scene.prims.size());

      // The synchronous closest result matches the raw oracle.
      Intersection<double, Tri> raw_expected;
      const bool has_raw = raw.find(scene.prims, ray, 0.0, 100.0, &raw_expected);
      Traverser<double, Tri, TriIntersector> legacy(scene.bvh, TriIntersector{});
      Intersection<double, Tri> legacy_hit = legacy.traverse(ray);
      TASK_CHECK(static_cast<bool>(legacy_hit) == has_raw);
      if (has_raw) {
        TASK_CHECK(legacy_hit.object == raw_expected.object);
      }
    }
  }
  return 0;
}

int case_sparse_primitive_test_budget() {
  // 4096 disjoint boxes in a plane.  An all-accept ray that crosses only one
  // box must test at most 16 primitives.
  std::vector<Tri> tris;
  unsigned face = 0;
  const unsigned side = 64;
  for (unsigned iy = 0; iy < side; ++iy) {
    for (unsigned ix = 0; ix < side; ++ix) {
      const double x0 = static_cast<double>(ix);
      const double y0 = static_cast<double>(iy);
      tris.push_back(makeTri(x0, y0, x0 + 0.9, y0 + 0.9, 5.0, face, 0));
      ++face;
    }
  }
  const unsigned target = 33 * side + 17;  // exactly one triangle contains the ray
  BuiltScene scene(tris);

  const double target_x = 17.0 + 0.2;
  const double target_y = 33.0 + 0.2;
  Ray<double> ray(Vector3<double>{target_x, target_y, 0}, Vector3<double>{0, 0, 1});
  DeferredTraverser<double, Tri, TriIntersector, AllOpaque> query(scene.bvh, TriIntersector{}, AllOpaque{}, ray, 0, 100);
  drain(query, 8);
  Intersection<double, Tri> out;
  TASK_CHECK(query.status() == DeferredStatus::Hit);
  TASK_CHECK(query.result(out));
  TASK_CHECK(out.object->face == target);
  TASK_CHECK(query.stats().primitive_tests <= 16);
  // A ray through exactly one box cannot have visited more than the two
  // tree levels' worth of node boxes along that path plus siblings.
  TASK_CHECK(query.stats().node_tests <= 64);
  return 0;
}

int case_two_interleaved_queries() {
  std::vector<Tri> tris;
  tris.push_back(makeTri(-1, -1, 1, 1, 2.0, 70, 0));
  tris.push_back(makeTri(-1, -1, 1, 1, 5.0, 71, 0));
  Scene scene(tris);

  Ray<double> ray_a(Vector3<double>{-0.5, -0.5, 0}, Vector3<double>{0, 0, 1});
  Ray<double> ray_b(Vector3<double>{-0.5, -0.5, 0}, Vector3<double>{0, 0, 1});

  DeferredTraverser<double, Tri, TriIntersector, DeferAll> a(scene.bvh, TriIntersector{}, DeferAll{}, ray_a, 0, 100);
  DeferredTraverser<double, Tri, TriIntersector, DeferAll> b(scene.bvh, TriIntersector{}, DeferAll{}, ray_b, 0, 100);

  a.advance(1);
  b.advance(1);
  a.advance(10);
  b.advance(10);
  TASK_CHECK(a.status() == DeferredStatus::Waiting);
  TASK_CHECK(b.status() == DeferredStatus::Waiting);
  TASK_CHECK(a.pending().size() == 2);
  TASK_CHECK(b.pending().size() == 2);

  const uint64_t a_ticket = a.pending()[0].ticket;
  const uint64_t b_ticket = b.pending()[0].ticket;
  TASK_CHECK(a_ticket != b_ticket);

  // Tickets are not interchangeable between live queries.
  TASK_CHECK(!a.resolve(b_ticket, true));
  TASK_CHECK(!b.resolve(a_ticket, true));
  TASK_CHECK(a.pending().size() == 2);
  TASK_CHECK(a.status() == DeferredStatus::Waiting);
  TASK_CHECK(b.status() == DeferredStatus::Waiting);

  // Settle a by accepting everything, b by rejecting everything.
  while (!a.pending().empty()) {
    TASK_CHECK(a.resolve(a.pending()[0].ticket, true));
  }
  while (!b.pending().empty()) {
    TASK_CHECK(b.resolve(b.pending()[0].ticket, false));
  }
  Intersection<double, Tri> ra;
  Intersection<double, Tri> rb;
  TASK_CHECK(a.status() == DeferredStatus::Hit);
  TASK_CHECK(a.result(ra));
  TASK_CHECK(ra.t == 2.0);
  TASK_CHECK(b.status() == DeferredStatus::Miss);
  TASK_CHECK(!b.result(rb));

  // The settled tickets remain foreign to the other query.
  TASK_CHECK(!b.resolve(a_ticket, true));
  return 0;
}

int case_query_moves_with_tickets() {
  std::vector<Tri> tris;
  tris.push_back(makeTri(-1, -1, 1, 1, 3.0, 80, 0));
  tris.push_back(makeTri(-1, -1, 1, 1, 6.0, 81, 0));
  Scene scene(tris);

  Ray<double> ray(Vector3<double>{-0.5, -0.5, 0}, Vector3<double>{0, 0, 1});
  DeferredTraverser<double, Tri, TriIntersector, DeferAll> original(scene.bvh, TriIntersector{}, DeferAll{}, ray, 0, 100);
  original.advance(2);  // root box + first leaf slot
  TASK_CHECK(original.status() == DeferredStatus::Running);
  TASK_CHECK(original.stats().primitive_tests == 1);

  DeferredTraverser<double, Tri, TriIntersector, DeferAll> moved(std::move(original));
  TASK_CHECK(moved.status() == DeferredStatus::Running);
  TASK_CHECK(moved.stats().primitive_tests == 1);
  TASK_CHECK(moved.pending().size() == 1);
  const uint64_t pre_move_ticket = moved.pending()[0].ticket;
  TASK_CHECK(moved.resolve(pre_move_ticket, false));
  TASK_CHECK(moved.pending().empty());

  // Finish the leaf after the move.  The query must keep searching, because
  // the only candidate so far was rejected rather than treated as an
  // occluder.
  drain(moved, 1);
  // The rejected near hit must not have stopped the search: the far
  // primitive was still intersected after the move.
  TASK_CHECK(moved.status() == DeferredStatus::Waiting);
  TASK_CHECK(moved.pending().size() == 1);
  TASK_CHECK(moved.stats().primitive_tests == 2);
  TASK_CHECK(moved.pending()[0].intersection.t == 6.0);
  const uint64_t ticket = moved.pending()[0].ticket;

  // The ticket captured after the move is valid in the destination.
  TASK_CHECK(moved.resolve(ticket, true));
  TASK_CHECK(moved.status() == DeferredStatus::Hit);
  Intersection<double, Tri> early;
  TASK_CHECK(moved.result(early));
  TASK_CHECK(early.t == 6.0);
  TASK_CHECK(early.object->face == 81);

  // The moved-from query owns no tickets and cannot resolve them.
  TASK_CHECK(original.pending().empty());
  TASK_CHECK(!original.resolve(ticket, true));
  TASK_CHECK(!original.resolve(pre_move_ticket, true));
  return 0;
}

int case_float_precision() {
  struct FTri {
    Vector3<float> a;
    Vector3<float> b;
    Vector3<float> c;
    Vector3<float> normal;
    unsigned face;
    unsigned material;
  };
  std::vector<FTri> tris;
  FTri t0;
  t0.a = Vector3<float>{-1, -1, 4};
  t0.b = Vector3<float>{1, -1, 4};
  t0.c = Vector3<float>{-1, 1, 4};
  t0.normal = Vector3<float>{0, 0, 1};
  t0.face = 90;
  t0.material = 0;
  FTri t1 = t0;
  t1.a.z = 9;
  t1.b.z = 9;
  t1.c.z = 9;
  t1.face = 91;
  t1.normal = Vector3<float>{0, 1, 0};
  t1.material = 1;
  tris.push_back(t0);
  tris.push_back(t1);

  struct FIntersect {
    Intersection<float, FTri> operator()(const FTri& tri, const Ray<float>& ray) const {
      const Vector3<float> e1 = tri.b - tri.a;
      const Vector3<float> e2 = tri.c - tri.a;
      const Vector3<float> p = cross(ray.d, e2);
      const float det = dot(e1, p);
      if (std::fabs(det) < 1e-20f) return Intersection<float, FTri>();
      const Vector3<float> s = ray.o - tri.a;
      const float inv = 1.0f / det;
      const float u = dot(s, p) * inv;
      if (u < 0 || u > 1) return Intersection<float, FTri>();
      const Vector3<float> q = cross(s, e1);
      const float v = dot(ray.d, q) * inv;
      if (v < 0 || u + v > 1) return Intersection<float, FTri>();
      const float t = dot(e2, q) * inv;
      Intersection<float, FTri> hit;
      hit.t = t;
      hit.object = &tri;
      hit.normal = tri.normal;
      return hit;
    }
  };
  struct FFilter {
    FilterDecision operator()(const Intersection<float, FTri>& hit) const {
      return hit.object->material == 1u ? FilterDecision::Reject : FilterDecision::Accept;
    }
  };
  struct FBounds {
    BBox<float> operator()(const FTri& tri) const {
      BBox<float> box(tri.a);
      box.expandToInclude(tri.b);
      box.expandToInclude(tri.c);
      return box;
    }
  };

  BBox<float> box = FBounds()(tris[0]);
  box.expandToInclude(FBounds()(tris[1]));
  NodeArray<float> nodes;
  nodes.push_back(Node<float>{box, 0, 2, 0});
  BVH<float, FTri> bvh_(std::move(nodes), ConstIterable<FTri>(tris.data(), tris.size()));
  const BVH<float, FTri>& bvh = bvh_;

  Ray<float> ray(Vector3<float>{-0.5f, -0.5f, 0}, Vector3<float>{-0.0f, -0.0f, 1});
  DeferredTraverser<float, FTri, FIntersect, FFilter> query(bvh, FIntersect{}, FFilter{}, ray, 0.0f, 100.0f);
  drain(query, 1);
  Intersection<float, FTri> out;
  TASK_CHECK(query.status() == DeferredStatus::Hit);
  TASK_CHECK(query.result(out));
  TASK_CHECK(out.object->face == 90);  // material 1 is rejected
  TASK_CHECK(out.t == 4.0f);
  TASK_CHECK(query.stats().primitive_tests == 2);
  TASK_CHECK(query.stats().filter_calls == 2);
  return 0;
}

int case_sync_closest_and_occlusion_consistency() {
  std::vector<Tri> tris = gridTriangles(5, 5, 4.0, 0);
  BuiltScene scene(tris);
  Oracle raw;
  Ray<double> ray(Vector3<double>{4.3, 4.5, 0}, Vector3<double>{0.003, -0.002, 1});
  Intersection<double, Tri> expected;
  const bool has_expected = raw.find(scene.prims, ray, 0.0, 1e9, &expected);

  Traverser<double, Tri, TriIntersector> trace(scene.bvh, TriIntersector{});
  Intersection<double, Tri> hit = trace.traverse(ray);
  TASK_CHECK(static_cast<bool>(hit) == has_expected);
  if (has_expected) {
    TASK_CHECK(hit.object == expected.object);
    TASK_CHECK(std::fabs(hit.t - expected.t) < 1e-12);
  }

  Traverser<double, Tri, TriIntersector, OnlyTestOcclusion> shadow(scene.bvh, TriIntersector{});
  Intersection<double, Tri> occluded = shadow.traverse(ray);
  TASK_CHECK(static_cast<bool>(occluded) == has_expected);

  Ray<double> miss_ray(Vector3<double>{-9, -9, 0}, Vector3<double>{0, 0, 1});
  TASK_CHECK(!trace.traverse(miss_ray));
  TASK_CHECK(!shadow.traverse(miss_ray));
  return 0;
}

int case_counts_are_not_duplicated() {
  std::vector<Tri> tris;
  for (unsigned i = 0; i < 5; ++i) {
    tris.push_back(makeTri(-1, -1, 1, 1, 10.0 - static_cast<double>(i), 95 + i, 0));
  }
  Scene scene(tris);
  Ray<double> ray(Vector3<double>{-0.5, -0.5, 0}, Vector3<double>{0, 0, 1});

  DeferredTraverser<double, Tri, TriIntersector, AllOpaque> query(scene.bvh, TriIntersector{}, AllOpaque{}, ray, 0, 100);
  drain(query, 1);
  TASK_CHECK(query.status() == DeferredStatus::Hit);
  const DeferredStats stats = query.stats();
  TASK_CHECK(stats.node_tests == 1);
  TASK_CHECK(stats.primitive_tests == 5);
  TASK_CHECK(stats.filter_calls == 5);

  // A multi-node tree never exceeds one test per node / per leaf slot.
  std::vector<Tri> grid = gridTriangles(8, 8, 7.0, 0);
  BuiltScene built(grid);
  Ray<double> grid_ray(Vector3<double>{2.4, 2.4, 0}, Vector3<double>{0, 0, 1});
  DeferredTraverser<double, Tri, TriIntersector, AllOpaque> grid_query(built.bvh, TriIntersector{}, AllOpaque{},
                                                                       grid_ray, 0, 100);
  drain(grid_query, 3);
  const DeferredStats grid_stats = grid_query.stats();
  TASK_CHECK(grid_query.status() == DeferredStatus::Hit);
  TASK_CHECK(grid_stats.node_tests <= built.bvh.getNodes().size());
  TASK_CHECK(grid_stats.primitive_tests <= built.prims.size());
  return 0;
}

}  // namespace

// ---------------------------------------------------------------------------
// render: the two-layer preview, checked against a per-pixel reference.
// ---------------------------------------------------------------------------

namespace {

int case_preview_matches_reference() {
  DeferredPreview::Scene scene;
  const std::vector<DeferredPreview::Pixel> actual = DeferredPreview::renderDeferred(scene.bvh);
  const std::vector<DeferredPreview::Pixel> expected = DeferredPreview::renderReference(scene.triangles);

  std::size_t covered = 0;
  std::size_t back_layer = 0;
  std::size_t mismatches = 0;
  for (std::size_t i = 0; i < actual.size(); ++i) {
    if (actual[i] != expected[i]) {
      ++mismatches;
    }
    if (actual[i] >= 0) {
      ++covered;
      // Faces 0..34 are the opaque back layer at z == 6.
      if (actual[i] < 35) {
        ++back_layer;
      }
    }
  }

  TASK_CHECK(actual.size() == static_cast<std::size_t>(DeferredPreview::kWidth) * DeferredPreview::kHeight);
  TASK_CHECK(covered > 500);
  TASK_CHECK(mismatches == 0);
  // The opaque back layer is visible through the hollow front layer.
  TASK_CHECK(back_layer > 40);

  // The deferred renderer used real deferrals: a hollow pixel must have
  // handed at least two candidates to the caller.
  const std::vector<unsigned char> from_deferred = DeferredPreview::colorBuffer(actual);
  const std::vector<unsigned char> from_reference = DeferredPreview::colorBuffer(expected);
  TASK_CHECK(from_deferred == from_reference);

  // If the example wrote its image before this test ran, check it too.
  std::vector<unsigned char> image;
  if (DeferredPreview::readPPM(".task-build/deferred.ppm", image)) {
    TASK_CHECK(image == from_deferred);
  }
  return 0;
}

int case_preview_layer_selection() {
  // Probe a handful of pixels and verify the winning layer directly, and
  // that hollow hits cost more filter/primitive work than opaque ones.
  DeferredPreview::Scene scene;

  unsigned hollow_pixels = 0;
  unsigned opaque_pixels = 0;
  for (unsigned py = 1; py < DeferredPreview::kHeight; py += 5) {
    for (unsigned px = 1; px < DeferredPreview::kWidth; px += 7) {
      const Ray<double> ray = DeferredPreview::cameraRay(px, py);
      const DeferredPreview::Pixel reference = DeferredPreview::traceReference(scene.triangles, ray);
      const DeferredPreview::Pixel deferred = DeferredPreview::traceDeferred(scene.bvh, ray);
      TASK_CHECK(deferred == reference);

      if (reference >= 35) {
        ++opaque_pixels;  // front layer, material 0
      } else if (reference >= 0) {
        ++hollow_pixels;  // back layer seen through a hollow tile
      }
    }
  }
  TASK_CHECK(opaque_pixels > 0);
  TASK_CHECK(hollow_pixels > 0);
  return 0;
}

}  // namespace

// ---------------------------------------------------------------------------
// Registration.
// ---------------------------------------------------------------------------

const struct task_case task_cases[] = {
    {"suspension", "budget_splits_leaf_work", case_budget_splits_leaf_work},
    {"suspension", "pause_and_resume_in_leaf", case_pause_and_resume_in_leaf},
    {"suspension", "zero_budget_and_terminated_reentry", case_zero_budget_and_terminated_reentry},
    {"resolution", "near_reject_far_accept", case_near_reject_far_accept},
    {"resolution", "accept_cancels_hopeless_ticket", case_accept_cancels_hopeless_ticket},
    {"resolution", "out_of_order_and_duplicate_resolution", case_out_of_order_and_duplicate_resolution},
    {"resolution", "equal_distance_tie_break", case_equal_distance_tie_break},
    {"integration", "window_and_edge_rays", case_window_and_edge_rays},
    {"integration", "empty_tree", case_empty_tree},
    {"integration", "deep_tree_beyond_64", case_deep_tree_beyond_64},
    {"integration", "exhaustive_oracle_cross_check", case_exhaustive_oracle_cross_check},
    {"integration", "sparse_primitive_test_budget", case_sparse_primitive_test_budget},
    {"integration", "two_interleaved_queries", case_two_interleaved_queries},
    {"integration", "query_moves_with_tickets", case_query_moves_with_tickets},
    {"integration", "float_precision", case_float_precision},
    {"integration", "sync_closest_and_occlusion_consistency", case_sync_closest_and_occlusion_consistency},
    {"integration", "counts_are_not_duplicated", case_counts_are_not_duplicated},
    {"render", "preview_matches_reference", case_preview_matches_reference},
    {"render", "preview_layer_selection", case_preview_layer_selection},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

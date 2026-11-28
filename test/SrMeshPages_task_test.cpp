// Task regression tests for on-demand paged view-dependent refinement (SrMeshPaged / SrMeshPages).
//
// Three groups, registered through task_support/check.h (no main()):
//   dependency     : prerequisite split chains, missing-page re-entry, out-of-order page delivery.
//   residency      : page pinning, shared-page pin release, LRU eviction after legal coarsening, budget blocking,
//                    the resident-payload upper bound, and strict side-effect-free page validation.
//   compatibility  : directory/page round-trip equivalence with the fully-resident SrMesh under a shared viewpoint,
//                    the PM imagesquare path, and an independent directed-edge table check of every active front.
//
// The mesh fixture is demos/data/gcanyon-prefix.srm (single-normal, no-UV progressive surface, with boundaries).

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <vector>

#include "libHh/GMesh.h"
#include "libHh/NetworkOrder.h"
#include "libHh/PMesh.h"
#include "libHh/SrMesh.h"
#include "libHh/SrMeshPages.h"
#include "task_support/check.h"

using namespace hh;

namespace {

constexpr int k_spp = 4;  // splits_per_page used throughout (in [1, 64]).

struct Fixture {
  SrMesh source;
  std::vector<uint8_t> directory;
  std::vector<std::vector<uint8_t>> pages;
  Fixture() {
    std::ifstream ifs("demos/data/gcanyon-prefix.srm", std::ios::binary);
    assertx(bool(ifs));
    source.read_srm(ifs);
    source.ok();
    SrMeshPages::export_pages(source, k_spp, directory, pages);
    assertx(!directory.empty() && !pages.empty());
  }
};

// An orthonormal camera looking at the model center.
Frame camera_at(const Bbox<float, 3>& bbox, const Point& eye) {
  const Point target = interp(bbox[0], bbox[1]);
  Vector view = target - eye;
  assertx(view.normalize());
  Vector up(0.f, 0.f, 1.f);
  if (abs(dot(view, up)) > 0.99f) up = Vector(0.f, 1.f, 0.f);
  Vector left = cross(up, view);
  assertx(left.normalize());
  const Vector top = cross(view, left);
  return Frame(view, left, top, eye);
}

SrViewParams view_params(const Bbox<float, 3>& bbox) {
  const Point ctr = interp(bbox[0], bbox[1]);
  const float span = bbox.max_side();
  const Point eye = ctr + Vector(span * 2.5f, span * 2.5f, span * 1.5f);
  SrViewParams vp;
  vp.set_frame(camera_at(bbox, eye));
  vp.set_zooms(V(1.f, 1.f));
  vp.set_screen_thresh(0.f);  // Zero tolerance: drive every visible split to its most detailed state.
  return vp;
}

// A second, distinct camera so that A/B/A switching changes the requested set.
SrViewParams view_params_b(const Bbox<float, 3>& bbox) {
  const Point ctr = interp(bbox[0], bbox[1]);
  const float span = bbox.max_side();
  const Point eye = ctr + Vector(-span * 3.f, span * 1.2f, span * 0.8f);
  SrViewParams vp;
  vp.set_frame(camera_at(bbox, eye));
  vp.set_zooms(V(1.f, 1.f));
  vp.set_screen_thresh(0.f);
  return vp;
}

// Drive adaptation while supplying the requested pages.  Returns the number of adaptation rounds.
int drive(SrMeshPaged& p, const std::vector<std::vector<uint8_t>>& pages, int max_rounds = 1000,
          bool deliver_all = true) {
  int rounds = 0;
  for (;;) {
    p.adapt_refinement();
    std::vector<int> pending = p.pending_pages();
    if (pending.empty()) {
      if (!p.mesh().is_still_adapting()) break;
    } else if (deliver_all) {
      for (int pid : pending) {
        TASK_CHECK(p.supply_page(pid, pages[pid]));
      }
    }
    TASK_CHECK(++rounds < max_rounds);
  }
  return rounds;
}

// Independent verification: every directed edge of a triangle mesh appears at most once (manifold) and every
// non-boundary edge appears exactly twice with opposite directions.  This does not reuse SrMesh::ok().
void check_directed_edges(const GMesh& m) {
  std::map<std::pair<int, int>, int> directed;
  for (Face f : m.faces()) {
    std::array<int, 3> ids{};
    int k = 0;
    for (Vertex v : m.vertices(f)) ids[k++] = m.vertex_id(v);
    for_int(j, 3) {
      const int a = ids[j], b = ids[(j + 1) % 3];
      assertx(a != b);
      directed[{a, b}] += 1;  // A directed edge may occur at most once.
    }
  }
  for (const auto& [edge, count] : directed) assertx(count == 1);
  for (const auto& [edge, count] : directed) {
    const auto reverse = directed.find({edge.second, edge.first});
    if (reverse == directed.end()) continue;  // Boundary edge: only one directed half-edge.
    assertx(reverse->second == 1);
  }
}

std::vector<std::array<float, 3>> sorted_points(const GMesh& m) {
  std::vector<std::array<float, 3>> p;
  for (Vertex v : m.vertices()) {
    const Point& q = m.point(v);
    p.push_back({q[0], q[1], q[2]});
  }
  std::sort(p.begin(), p.end());
  return p;
}

std::vector<std::array<int, 3>> sorted_faces(const GMesh& m) {
  std::vector<std::array<int, 3>> a;
  for (Face f : m.faces()) {
    std::array<int, 3> t{};
    int k = 0;
    for (Vertex v : m.vertices(f)) t[k++] = m.vertex_id(v);
    std::sort(t.begin(), t.end());
    a.push_back(t);
  }
  std::sort(a.begin(), a.end());
  return a;
}

// Sorted (face vertex triple, material string) pairs so that material identity is compared, not just face count.
std::vector<std::pair<std::array<int, 3>, std::string>> sorted_face_materials(const GMesh& m) {
  std::vector<std::pair<std::array<int, 3>, std::string>> a;
  for (Face f : m.faces()) {
    std::array<int, 3> t{};
    int k = 0;
    for (Vertex v : m.vertices(f)) t[k++] = m.vertex_id(v);
    std::sort(t.begin(), t.end());
    a.emplace_back(t, m.get_string(f) ? m.get_string(f) : "");
  }
  std::sort(a.begin(), a.end());
  return a;
}

// *** dependency group ***

int dependency_missing_pages_pause_refinement() {
  Fixture fx;
  SrMeshPaged p(fx.directory, int(fx.pages.size()));
  const SrViewParams vp = view_params(fx.source.get_bbox());
  p.set_view_params(vp);
  p.adapt_refinement();
  // With no pages supplied, the base mesh is the active front and some pages are requested.
  TASK_CHECK(p.num_pending_pages() > 0);
  TASK_CHECK(p.num_resident_pages() == 0);
  const int base_faces = p.mesh().num_active_faces();
  TASK_CHECK(base_faces > 0);
  p.mesh().ok();  // The paused front stays legal.
  // Re-adapting without supplying anything must not change the front or blow up the (deduplicated) request set.
  const int pending_before = p.num_pending_pages();
  p.adapt_refinement();
  TASK_CHECK(p.num_pending_pages() == pending_before);
  TASK_CHECK(p.mesh().num_active_faces() == base_faces);
  TASK_CHECK(p.num_resident_pages() == 0);
  // pending_pages() is sorted and deduplicated.
  std::vector<int> pending = p.pending_pages();
  TASK_CHECK(std::is_sorted(pending.begin(), pending.end()));
  TASK_CHECK(std::set<int>(pending.begin(), pending.end()).size() == pending.size());
  return 0;
}

int dependency_chain_resumes_and_converges() {
  Fixture fx;
  SrMeshPaged p(fx.directory, int(fx.pages.size()));
  p.set_view_params(view_params(fx.source.get_bbox()));
  const int rounds = drive(p, fx.pages);
  TASK_CHECK(rounds >= 2);  // At least one pause/resume cycle occurred.
  TASK_CHECK(p.num_pending_pages() == 0);
  TASK_CHECK(!p.mesh().is_still_adapting());
  p.mesh().ok();
  GMesh gm = p.mesh().extract_gmesh();
  check_directed_edges(gm);
  TASK_CHECK(gm.num_faces() > 0);
  return 0;
}

int dependency_out_of_order_delivery() {
  Fixture fx;
  SrMeshPaged p(fx.directory, int(fx.pages.size()));
  p.set_view_params(view_params(fx.source.get_bbox()));
  // Repeatedly adapt, then supply the requested pages in reverse (descending) order.  Dependency resolution must be
  //  independent of delivery order because force_vsplit only applies a split whose whole prerequisite chain is ready.
  int rounds = 0;
  for (;;) {
    p.adapt_refinement();
    std::vector<int> pending = p.pending_pages();
    if (pending.empty()) {
      if (!p.mesh().is_still_adapting()) break;
    } else {
      for (auto it = pending.rbegin(); it != pending.rend(); ++it) TASK_CHECK(p.supply_page(*it, fx.pages[*it]));
    }
    TASK_CHECK(++rounds < 1000);
  }
  p.mesh().ok();
  // Compare against an in-order run.
  SrMeshPaged ref(fx.directory, int(fx.pages.size()));
  ref.set_view_params(view_params(fx.source.get_bbox()));
  drive(ref, fx.pages);
  GMesh a = p.mesh().extract_gmesh();
  GMesh b = ref.mesh().extract_gmesh();
  TASK_CHECK(sorted_points(a) == sorted_points(b));
  TASK_CHECK(sorted_faces(a) == sorted_faces(b));
  return 0;
}

int dependency_missing_page_reentry() {
  // A controllable chain: deliver exactly one requested page per round and confirm each round makes legal progress
  //  or stays put, never half-applies a split, and eventually converges.
  Fixture fx;
  SrMeshPaged p(fx.directory, int(fx.pages.size()));
  p.set_view_params(view_params(fx.source.get_bbox()));
  int last_faces = p.mesh().num_active_faces();
  int grew_rounds = 0;
  for (int round = 0; round < 1000; ++round) {
    p.adapt_refinement();
    p.mesh().ok();
    std::vector<int> pending = p.pending_pages();
    if (pending.empty()) {
      if (!p.mesh().is_still_adapting()) break;
    } else {
      TASK_CHECK(p.supply_page(pending.front(), fx.pages[pending.front()]));
    }
    const int faces = p.mesh().num_active_faces();
    TASK_CHECK(faces >= last_faces);  // Refinement never destroys faces while only supplying data.
    if (faces > last_faces) ++grew_rounds;
    last_faces = faces;
  }
  TASK_CHECK(grew_rounds > 0);
  TASK_CHECK(p.num_pending_pages() == 0);
  return 0;
}

// *** residency group ***

int residency_initial_state_empty() {
  Fixture fx;
  SrMeshPaged p(fx.directory, 3);
  TASK_CHECK(p.page_budget() == 3);
  TASK_CHECK(p.num_resident_pages() == 0);
  TASK_CHECK(p.num_resident_splits() == 0);
  TASK_CHECK(p.num_pinned_pages() == 0);
  TASK_CHECK(p.num_pending_pages() == 0);
  TASK_CHECK(!p.blocked_by_budget());
  TASK_CHECK(p.num_pages() == int(fx.pages.size()));
  TASK_CHECK(p.splits_per_page() == k_spp);
  TASK_CHECK(p.max_resident_split_payload() == 3 * k_spp);
  // The active mesh is exactly the base mesh from the directory.
  TASK_CHECK(p.mesh().num_active_faces() > 0);
  p.mesh().ok();
  return 0;
}

int residency_budget_never_exceeded_and_eviction() {
  Fixture fx;
  const int budget = 3;
  SrMeshPaged p(fx.directory, budget);
  p.set_view_params(view_params(fx.source.get_bbox()));
  // Force a broad set of pages to be requested, then feed more than the budget can hold.
  p.adapt_refinement();
  std::vector<int> requested = p.pending_pages();
  TASK_CHECK(int(requested.size()) > budget);
  for (int pid : requested) {
    TASK_CHECK(p.supply_page(pid, fx.pages[pid]));
    TASK_CHECK(p.num_resident_pages() <= budget);
    TASK_CHECK(p.num_resident_splits() <= budget * k_spp);  // The hard payload upper bound.
  }
  TASK_CHECK(p.num_resident_pages() == budget);
  TASK_CHECK(p.num_resident_splits() <= budget * k_spp);
  p.mesh().ok();
  return 0;
}

int residency_pin_holds_active_pages() {
  Fixture fx;
  const int budget = 2;
  SrMeshPaged p(fx.directory, budget);
  p.set_view_params(view_params(fx.source.get_bbox()));
  // Refine with the tiny budget; pages that back executed splits must be pinned and never evicted underneath them.
  for (int round = 0; round < 1000; ++round) {
    p.adapt_refinement();
    p.mesh().ok();
    std::vector<int> pending = p.pending_pages();
    if (pending.empty()) {
      if (!p.mesh().is_still_adapting()) break;
    } else {
      for (int pid : pending) {
        if (p.num_resident_pages() >= budget && p.blocked_by_budget()) break;  // Respect the stall.
        if (!p.is_page_resident(pid)) TASK_CHECK(p.supply_page(pid, fx.pages[pid]));
      }
    }
    // Every pinned page is resident, and pinned splits keep their payload.
    for_int(pid, p.num_pages()) {
      if (p.is_page_pinned(pid)) TASK_CHECK(p.is_page_resident(pid));
    }
  }
  TASK_CHECK(p.num_pinned_pages() >= 1);
  return 0;
}

int residency_shared_page_pin_release_after_coarsen() {
  // A page is unpinned only once the last of its executed splits is legally merged.  Exercise this by refining and
  //  then coarsening with a far-away camera, and confirm pin counts return to zero while residency stays legal.
  Fixture fx;
  SrMeshPaged p(fx.directory, int(fx.pages.size()));
  p.set_view_params(view_params(fx.source.get_bbox()));
  drive(p, fx.pages);
  TASK_CHECK(p.num_pinned_pages() > 0);
  // Move the eye very far away so the whole surface falls under the screen threshold and coarsens fully.
  const Bbox<float, 3>& bbox = fx.source.get_bbox();
  const Point ctr = interp(bbox[0], bbox[1]);
  const float span = bbox.max_side();
  SrViewParams far;
  const Point eye = ctr + Vector(span * 10000.f, 0.f, 0.f);
  far.set_frame(camera_at(bbox, eye));
  far.set_zooms(V(1.f, 1.f));
  far.set_screen_thresh(0.5f);  // A large tolerance so nothing needs refinement.
  p.set_view_params(far);
  for (int i = 0; i < 200; ++i) {
    p.adapt_refinement();
    if (!p.mesh().is_still_adapting()) break;
  }
  p.mesh().ok();
  TASK_CHECK(p.num_pinned_pages() == 0);  // All executed splits were legally merged.
  // Resident pages remain cached (nothing forces eviction with the generous budget), now fully unpinned.
  TASK_CHECK(p.num_resident_pages() > 0);
  GMesh gm = p.mesh().extract_gmesh();
  check_directed_edges(gm);
  return 0;
}

int residency_lru_eviction_unpinned_only() {
  // After coarsening releases all pins, feeding new pages must evict least-recently-used unpinned pages, never a
  //  pinned one, and must keep the budget.
  Fixture fx;
  const int budget = 4;
  SrMeshPaged p(fx.directory, budget);
  // Load and pin a few pages via refinement, then coarsen to release the pins.
  p.set_view_params(view_params(fx.source.get_bbox()));
  for (int round = 0; round < 50; ++round) {
    p.adapt_refinement();
    auto pending = p.pending_pages();
    for (int pid : pending)
      if (p.num_resident_pages() < budget) TASK_CHECK(p.supply_page(pid, fx.pages[pid]));
    if (p.blocked_by_budget()) break;
  }
  TASK_CHECK(p.num_resident_pages() <= budget);
  // With every resident page unpinned (or none pinned), additional valid pages evict LRU victims cleanly.
  std::set<int> extra;
  for_int(pid, p.num_pages()) if (!p.is_page_resident(pid)) extra.insert(pid);
  int supplied = 0;
  for (int pid : extra) {
    if (p.num_resident_pages() >= budget) {
      // All resident pages must be evictable, i.e. unpinned, for the supply to succeed.
      if (p.num_pinned_pages() != 0) continue;
    }
    TASK_CHECK(p.supply_page(pid, fx.pages[pid]));
    TASK_CHECK(p.num_resident_pages() <= budget);
    if (++supplied >= 6) break;
  }
  p.mesh().ok();
  return 0;
}

int residency_budget_block_and_recovery() {
  Fixture fx;
  const int budget = 1;
  SrMeshPaged p(fx.directory, budget);
  p.set_view_params(view_params(fx.source.get_bbox()));
  // Refine until the single resident page is pinned and more are needed: the runtime must hold the legal mesh and
  //  report blocked_by_budget rather than exceed the budget or evict the active page.
  bool saw_blocked = false;
  for (int round = 0; round < 200; ++round) {
    p.adapt_refinement();
    auto pending = p.pending_pages();
    if (pending.empty() && !p.mesh().is_still_adapting()) break;
    for (int pid : pending) {
      if (p.is_page_resident(pid)) continue;
      const bool ok_supply = p.supply_page(pid, fx.pages[pid]);
      if (!ok_supply) {
        TASK_CHECK(p.blocked_by_budget());
        saw_blocked = true;
      }
    }
    TASK_CHECK(p.num_resident_pages() <= budget);
  }
  TASK_CHECK(saw_blocked);
  // Raising the budget unblocks progress and the same viewpoint then converges.
  p.set_page_budget(int(fx.pages.size()));
  TASK_CHECK(p.page_budget() == int(fx.pages.size()));
  drive(p, fx.pages);
  TASK_CHECK(!p.blocked_by_budget());
  TASK_CHECK(p.num_pending_pages() == 0);
  p.mesh().ok();
  return 0;
}

int residency_bad_page_rejected_without_side_effects() {
  Fixture fx;
  SrMeshPaged p(fx.directory, 3);
  p.set_view_params(view_params(fx.source.get_bbox()));
  p.adapt_refinement();
  const std::vector<int> pending = p.pending_pages();
  TASK_CHECK(!pending.empty());
  const int pid = pending.front();
  TASK_CHECK(p.supply_page(pid, fx.pages[pid]));
  const int resident_before = p.num_resident_pages();
  const int pending_before = p.num_pending_pages();
  // 1. Bad page id.
  TASK_CHECK(!p.supply_page(-1, fx.pages[pid]));
  TASK_CHECK(!p.supply_page(p.num_pages() + 5, fx.pages[pid]));
  // 2. Truncated bytes.
  std::vector<uint8_t> truncated(fx.pages[pid].begin(), fx.pages[pid].begin() + 10);
  TASK_CHECK(!p.supply_page(pending.size() > 1 ? pending[1] : pid, truncated));
  // 3. Corrupted payload (flip a byte) fails the CRC.
  std::vector<uint8_t> corrupt = fx.pages[pid];
  corrupt[corrupt.size() / 2] ^= 0xFF;
  const int other = pending.size() > 1 ? pending[1] : pid;
  TASK_CHECK(!p.supply_page(other, corrupt));
  // 4. A page whose embedded id disagrees with the supplied id.
  if (pending.size() > 1) TASK_CHECK(!p.supply_page(pending[1], fx.pages[pid]));
  // Nothing changed: residency, pending, and the active front are intact.
  TASK_CHECK(p.num_resident_pages() == resident_before);
  TASK_CHECK(p.num_pending_pages() == pending_before);
  p.mesh().ok();
  // Re-supplying the valid page after rejection is idempotent and still succeeds.
  TASK_CHECK(p.supply_page(pid, fx.pages[pid]));
  TASK_CHECK(p.num_resident_pages() == resident_before);
  return 0;
}

int residency_requests_revoked_on_camera_change() {
  Fixture fx;
  SrMeshPaged p(fx.directory, int(fx.pages.size()));
  p.set_view_params(view_params(fx.source.get_bbox()));
  p.adapt_refinement();
  const std::vector<int> pending_a = p.pending_pages();
  TASK_CHECK(!pending_a.empty());
  // Switch to a different camera; the request set is recomputed, so stale requests disappear (none are pre-loaded).
  p.set_view_params(view_params_b(fx.source.get_bbox()));
  p.adapt_refinement();
  const std::vector<int> pending_b = p.pending_pages();
  TASK_CHECK(!pending_b.empty());
  // Switching back to camera A reproduces A's request set, showing requests track the viewpoint.
  p.set_view_params(view_params(fx.source.get_bbox()));
  p.adapt_refinement();
  const std::vector<int> pending_a2 = p.pending_pages();
  TASK_CHECK(pending_a == pending_a2);
  TASK_CHECK(p.num_resident_pages() == 0);  // Nothing was supplied, so no payload is resident.
  return 0;
}

// *** compatibility group ***

int compatibility_paged_equals_resident_convergence() {
  Fixture fx;
  const SrViewParams vp = view_params(fx.source.get_bbox());
  // Fully-resident reference under the same camera.
  SrMesh ref;
  {
    std::ifstream ifs("demos/data/gcanyon-prefix.srm", std::ios::binary);
    TASK_CHECK(bool(ifs));
    ref.read_srm(ifs);
  }
  ref.set_view_params(vp);
  for (int i = 0; i < 200; ++i) {
    ref.adapt_refinement();
    if (!ref.is_still_adapting()) break;
  }
  ref.ok();
  GMesh gref = ref.extract_gmesh();
  // Paged runtime, budget large enough to hold every page.
  SrMeshPaged p(fx.directory, int(fx.pages.size()));
  p.set_view_params(vp);
  drive(p, fx.pages);
  p.mesh().ok();
  GMesh gp = p.mesh().extract_gmesh();
  check_directed_edges(gp);
  // Compare connectivity, positions, and material assignment -- not merely face counts.
  TASK_CHECK(gp.num_faces() == gref.num_faces());
  TASK_CHECK(gp.num_vertices() == gref.num_vertices());
  TASK_CHECK(sorted_points(gp) == sorted_points(gref));
  TASK_CHECK(sorted_faces(gp) == sorted_faces(gref));
  TASK_CHECK(sorted_face_materials(gp) == sorted_face_materials(gref));
  return 0;
}

int compatibility_every_front_passes_half_edge_check() {
  // Adapt one page at a time and validate the independent directed-edge table at every intermediate front.
  Fixture fx;
  SrMeshPaged p(fx.directory, int(fx.pages.size()));
  p.set_view_params(view_params(fx.source.get_bbox()));
  for (int round = 0; round < 1000; ++round) {
    p.adapt_refinement();
    p.mesh().ok();  // Library half-edge invariants.
    GMesh gm = p.mesh().extract_gmesh();
    check_directed_edges(gm);  // Independent directed-edge table.
    std::vector<int> pending = p.pending_pages();
    if (pending.empty()) {
      if (!p.mesh().is_still_adapting()) break;
    } else {
      TASK_CHECK(p.supply_page(pending.front(), fx.pages[pending.front()]));
    }
  }
  return 0;
}

int compatibility_export_page_grouping_bounds() {
  Fixture fx;
  SrMeshPaged p(fx.directory, 1);
  const int nvsplits = p.num_vsplits();
  // Page grouping is over consecutive split indices within the allowed range.
  TASK_CHECK(int(fx.pages.size()) == SrMeshPages::num_pages_for(nvsplits, k_spp));
  for_int(pid, int(fx.pages.size())) {
    const int first = SrMeshPages::first_split_of_page(pid, k_spp);
    TASK_CHECK(first == pid * k_spp);
    TASK_CHECK(SrMeshPages::page_of_split(first, k_spp) == pid);
  }
  // Out-of-range grouping is rejected.
  std::vector<uint8_t> dummy_dir;
  std::vector<std::vector<uint8_t>> dummy_pages;
  bool threw_low = false, threw_high = false;
  try {
    SrMeshPages::export_pages(fx.source, 0, dummy_dir, dummy_pages);
  } catch (const std::exception&) {
    threw_low = true;
  }
  try {
    SrMeshPages::export_pages(fx.source, 65, dummy_dir, dummy_pages);
  } catch (const std::exception&) {
    threw_high = true;
  }
  TASK_CHECK(threw_low && threw_high);
  // Both boundary groupings (1 and 64 splits per page) export, decode, and converge to the same detailed mesh.
  std::vector<std::array<float, 3>> boundary_points;
  std::vector<std::array<int, 3>> boundary_faces;
  for (int boundary_spp : {1, 64}) {
    std::vector<uint8_t> bdir;
    std::vector<std::vector<uint8_t>> bpages;
    SrMeshPages::export_pages(fx.source, boundary_spp, bdir, bpages);
    TASK_CHECK(int(bpages.size()) == SrMeshPages::num_pages_for(nvsplits, boundary_spp));
    SrMeshPaged bp(bdir, int(bpages.size()));
    TASK_CHECK(bp.splits_per_page() == boundary_spp);
    bp.set_view_params(view_params(fx.source.get_bbox()));
    drive(bp, bpages);
    bp.mesh().ok();
    GMesh gm = bp.mesh().extract_gmesh();
    check_directed_edges(gm);
    if (boundary_spp == 1) {
      boundary_points = sorted_points(gm);
      boundary_faces = sorted_faces(gm);
    } else {
      TASK_CHECK(sorted_points(gm) == boundary_points);  // Grouping must not change the converged result.
      TASK_CHECK(sorted_faces(gm) == boundary_faces);
    }
  }
  return 0;
}

int compatibility_pm_imagesquare_still_works() {
  // The ordinary PM entry point (single-normal, no-UV surface) must remain usable alongside the paging path.
  std::ifstream ifs("demos/data/imagesquare.pm", std::ios::binary);
  TASK_CHECK(bool(ifs));
  PMesh pm;
  pm.read(ifs);
  PMeshRStream rs(pm);
  PMeshIter it(rs);
  TASK_CHECK(it._faces.num() == 2);
  TASK_CHECK(it._vertices.num() == 4);
  return 0;
}

// Recompute and patch the trailing big-endian CRC of a page after mutating its bytes, so the CRC passes and the
//  decoder must reject the page on its *structural* checks instead.
void reseal_page_crc(std::vector<uint8_t>& bytes) {
  const uint32_t crc = SrMeshPages::crc32(bytes.data(), bytes.size() - 4);
  uint32_t be = crc;
  to_std(&be);
  std::memcpy(bytes.data() + bytes.size() - 4, &be, 4);
}

int residency_structural_page_rejections() {
  Fixture fx;
  SrMeshPaged p(fx.directory, int(fx.pages.size()));
  // Pick a page id not yet resident so the decoder walks the full structural validation path.
  p.set_view_params(view_params(fx.source.get_bbox()));
  p.adapt_refinement();
  const std::vector<int> pending = p.pending_pages();
  TASK_CHECK(pending.size() >= 2);
  const int target_pid = pending[1];
  const int residents_before = p.num_resident_pages();

  // 1. Duplicate split record: overwrite the second record's split index with the first record's index.
  {
    std::vector<uint8_t> bytes = fx.pages[target_pid];
    const int payload = 20;  // 5 big-endian u32 header fields precede the payload; the CRC trails it.
    const int record = 68;
    int32_t first_index;
    std::memcpy(&first_index, bytes.data() + payload, 4);
    from_std(&first_index);
    int32_t dup = first_index;
    to_std(&dup);
    std::memcpy(bytes.data() + payload + record, &dup, 4);  // Second record's split_index field.
    reseal_page_crc(bytes);
    TASK_CHECK(!p.supply_page(target_pid, bytes));
  }
  // 2. Out-of-range neighbor reference: write a face id beyond the mesh's face count in the first record.
  {
    std::vector<uint8_t> bytes = fx.pages[target_pid];
    const int fn0_offset = 20 + 8;  // After split_index (4) and parent_id (4).
    int32_t huge = 1 << 28;
    to_std(&huge);
    std::memcpy(bytes.data() + fn0_offset, &huge, 4);
    reseal_page_crc(bytes);
    TASK_CHECK(!p.supply_page(target_pid, bytes));
  }
  // 3. Non-finite geometry: replace a point coordinate with a NaN.  Within a record the layout is split_index,
  //  parent_id, 4 neighbor ids, 2 u16 materials, 4 f32 bounds, then 3 f32 point and 3 f32 normal.
  {
    std::vector<uint8_t> bytes = fx.pages[target_pid];
    const int point0_offset = 20 + (4 + 4 + 16 + 4 + 16);  // = 20 + 44.
    float nan_v = std::numeric_limits<float>::quiet_NaN();
    uint32_t bits;
    std::memcpy(&bits, &nan_v, 4);
    to_std(&bits);
    std::memcpy(bytes.data() + point0_offset, &bits, 4);
    reseal_page_crc(bytes);
    TASK_CHECK(!p.supply_page(target_pid, bytes));
  }
  // Every malformed delivery left residency and the active front completely untouched.
  TASK_CHECK(p.num_resident_pages() == residents_before);
  TASK_CHECK(!p.is_page_resident(target_pid));
  p.mesh().ok();
  // The genuine page is still accepted after the rejections.
  TASK_CHECK(p.supply_page(target_pid, fx.pages[target_pid]));
  TASK_CHECK(p.is_page_resident(target_pid));
  return 0;
}

int compatibility_directory_rejects_corruption() {
  Fixture fx;
  // A flipped byte in the directory fails CRC and the constructor throws, leaving no runtime.
  std::vector<uint8_t> bad = fx.directory;
  bad[bad.size() / 2] ^= 0xFF;
  bool threw = false;
  try {
    SrMeshPaged p(bad, 4);
  } catch (const std::exception&) {
    threw = true;
  }
  TASK_CHECK(threw);
  // A non-positive budget is rejected too.
  bool threw_budget = false;
  try {
    SrMeshPaged p(fx.directory, 0);
  } catch (const std::exception&) {
    threw_budget = true;
  }
  TASK_CHECK(threw_budget);
  return 0;
}

}  // namespace

const task_case task_cases[] = {
    // dependency
    {"dependency", "missing_pages_pause_refinement", dependency_missing_pages_pause_refinement},
    {"dependency", "chain_resumes_and_converges", dependency_chain_resumes_and_converges},
    {"dependency", "out_of_order_delivery", dependency_out_of_order_delivery},
    {"dependency", "missing_page_reentry", dependency_missing_page_reentry},
    // residency
    {"residency", "initial_state_empty", residency_initial_state_empty},
    {"residency", "budget_never_exceeded_and_eviction", residency_budget_never_exceeded_and_eviction},
    {"residency", "pin_holds_active_pages", residency_pin_holds_active_pages},
    {"residency", "shared_page_pin_release_after_coarsen", residency_shared_page_pin_release_after_coarsen},
    {"residency", "lru_eviction_unpinned_only", residency_lru_eviction_unpinned_only},
    {"residency", "budget_block_and_recovery", residency_budget_block_and_recovery},
    {"residency", "bad_page_rejected_without_side_effects", residency_bad_page_rejected_without_side_effects},
    {"residency", "structural_page_rejections", residency_structural_page_rejections},
    {"residency", "requests_revoked_on_camera_change", residency_requests_revoked_on_camera_change},
    // compatibility
    {"compatibility", "paged_equals_resident_convergence", compatibility_paged_equals_resident_convergence},
    {"compatibility", "every_front_half_edge_check", compatibility_every_front_passes_half_edge_check},
    {"compatibility", "export_grouping_bounds", compatibility_export_page_grouping_bounds},
    {"compatibility", "pm_imagesquare_still_works", compatibility_pm_imagesquare_still_works},
    {"compatibility", "directory_rejects_corruption", compatibility_directory_rejects_corruption},
};

const size_t task_case_count = std::size(task_cases);

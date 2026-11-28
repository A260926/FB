// -*- C++ -*-  Copyright (c) Microsoft Corporation; see LICENSE.
#ifndef MESH_PROCESSING_LIBHH_SRMESHPAGES_H_
#define MESH_PROCESSING_LIBHH_SRMESHPAGES_H_

// On-demand paging of a selectively-refinable progressive mesh (SrMesh).
//
// The fully-resident SrMesh::read_pm()/read_srm()/write_srm() entry points are unchanged.  This module adds a
// second path in which the rendering mesh is always usable while the real per-split payloads (the SrVsplit
// records: neighbor-face quadruplets, subdivision geometry and view-admission bounds) arrive later, grouped into
// fixed-size pages delivered over an arbitrary byte channel by the caller.  There is no dependency on networking,
// threads, GPUs, or windows.
//
// Data flow:
//   1. SrMeshPages::export_pages() turns a fully-coarsened ordinary SrMesh into a directory plus a sequence of
//      encoded pages.  The directory grows linearly with the mesh and contains only the base mesh, materials,
//      bounding box, stable hierarchy identities, and conservative per-split view-admission scalars.  It never
//      contains neighbor-face quadruplets or subdivision geometry; that payload lives only in the pages.
//   2. A SrMeshPaged runtime is constructed from the directory bytes and a *positive* page budget.  It starts
//      with zero split pages resident (only the base mesh is active).
//   3. adapt_refinement() drives the original SrMesh qrefine/qcoarsen/force_vsplit/apply_vspl/apply_ecol code
//      with its real half-edge adjacency updates.  Missing prerequisite splits make their pages enter the
//      pending set; the stalled refinement is skipped while other ready regions keep adapting.
//   4. The caller drains pending_pages(), later calls supply_page() with the page bytes, raises the budget with
//      set_page_budget(), and calls adapt_refinement() again.  Adaptation always resumes from the current legal
//      front rather than replaying history from the base mesh.
//
// Residency rules:
//   - A page is pinned while any of its splits is executed and not yet legally merged; several splits on the same
//     page share the pin, which is released only when the last one merges.
//   - The runtime allocates payload for at most (page_budget * splits_per_page) splits; there is never a complete
//     resident copy of the _vsplits array beyond the directory's scalar summary.
//   - When the cache is full, least-recently-used unpinned pages are evicted; active-split payload is never
//     evicted and the budget is never silently exceeded.  If everything needed is pinned, the legal mesh is held
//     and blocked_by_budget() reports the stall until the budget grows.
//
// Wire format (all multi-byte integers and floats are big-endian / network order):
//   Directory:
//     magic[4]        'S','R','P','D'
//     u32 version     == k_srp_version (1)
//     u32 header_size bytes from after this field to the end of the header section
//     u32 nbase_v, u32 nbase_f, u32 nvsplits, u32 splits_per_page (1..64), u32 npages
//     6 f32           bbox min/max
//     materials blob: u32 mlen, mlen raw bytes (the textual Materials section)
//     base vertices:  nbase_v * (3 f32 point, 3 f32 normal)
//     base faces:     nbase_f * (3 i32 vertex ids, 3 i32 neighbor ids [0 = boundary], i32 matid)
//     split summary:  nvsplits * (i32 parent vertex id, 4 f32 conservative bounds)
//     u32 crc32       over every preceding directory byte
//   Page:
//     magic[4]        'S','R','P','P'
//     u32 version     == k_srp_version
//     u32 page_id, u32 nrecords (1..splits_per_page), u32 payload_size
//     payload_size bytes of split records, each:
//       i32 split_index, i32 parent vertex id, 4 i32 neighbor face ids (0 = isolated),
//       2 u16 material ids, 4 f32 bounds, 3 f32 point, 3 f32 normal
//     u32 crc32       over every preceding page byte (the 20-byte header and the payload)
//
// Each record is a fixed 68 bytes, so payload_size == nrecords * 68 and page sizes have exact length bounds.
//
// Validation is strict and side-effect free on failure: a bad page id, duplicate split record, truncation,
// out-of-range reference, or non-finite geometry is rejected without evicting an old page and without changing the
// active front, the resident set, or the pending requests.

#include <cstdint>
#include <iosfwd>
#include <vector>

#include "libHh/SrMesh.h"

namespace hh {

class SrMeshPaged;

// Static producer/decoder for the directory and page byte streams.  Holds no runtime residency state.
class SrMeshPages {
  friend class SrMeshPaged;

 public:
  static constexpr uint32_t k_srp_version = 1;
  static constexpr int k_min_splits_per_page = 1;
  static constexpr int k_max_splits_per_page = 64;
  static constexpr unsigned k_dir_magic = 0x53525044u;  // "SRPD"
  static constexpr unsigned k_page_magic = 0x53525050u;  // "SRPP"

  // Export a fully-coarsened ordinary SrMesh into a directory and a set of pages.
  // splits_per_page is the caller-chosen grouping of consecutive split indices and must be in [1, 64].
  // On return, directory_bytes and page_bytes (indexed by stable page id) are fully self-contained.
  static void export_pages(const SrMesh& sr, int splits_per_page, std::vector<uint8_t>& directory_bytes,
                           std::vector<std::vector<uint8_t>>& page_bytes);

  // Number of pages needed for nvsplits splits under the given grouping.
  [[nodiscard]] static int num_pages_for(int nvsplits, int splits_per_page);
  // Stable page id (0-based) of a split index.
  [[nodiscard]] static int page_of_split(int vspli, int splits_per_page);
  // First split index of a page.
  [[nodiscard]] static int first_split_of_page(int page_id, int splits_per_page);

  // CRC-32 (IEEE polynomial) used by both streams; exposed for tests and independent validation.
  [[nodiscard]] static uint32_t crc32(const uint8_t* data, size_t n);

 private:
  // Decode a directory into a fresh, fully-coarsened SrMesh plus its paging bookkeeping.  Throws
  // std::runtime_error on any validation failure; the destination is left empty on failure.
  static void decode_directory(SrMesh& sr, SrPagingState& ps, const uint8_t* data, size_t n);
  // Validate and decode one page into an already-resident slot of sr.  Returns false without side effects if the
  //  bytes are malformed or do not belong to this directory.
  [[nodiscard]] static bool decode_page(SrMesh& sr, SrPagingState& ps, int page_id, const uint8_t* data, size_t n);
};

// Runtime view: a paged SrMesh that keeps the active triangle mesh legal while pages are supplied on demand.
class SrMeshPaged {
 public:
  // Build the runtime from a validated directory and a positive page budget.  No split page is resident yet, so
  // the active mesh is the directory's base mesh.
  SrMeshPaged(const uint8_t* directory_bytes, size_t directory_size, int page_budget);
  explicit SrMeshPaged(const std::vector<uint8_t>& directory_bytes, int page_budget)
      : SrMeshPaged(directory_bytes.data(), directory_bytes.size(), page_budget) {}
  ~SrMeshPaged();
  SrMeshPaged(const SrMeshPaged&) = delete;
  SrMeshPaged& operator=(const SrMeshPaged&) = delete;

  // The always-renderable active mesh.  It is legal at every instant (see SrMesh::ok()).
  [[nodiscard]] SrMesh& mesh() { return _sr; }
  [[nodiscard]] const SrMesh& mesh() const { return _sr; }

  // Sorted, deduplicated ids of pages that refinement wants but does not yet have.  Missing pages are not treated
  // as goal satisfaction; repeated requests never grow the set, and camera changes let stale requests disappear.
  [[nodiscard]] std::vector<int> pending_pages() const;
  // Supply a page.  Idempotent: re-supplying a resident page is a no-op that still re-validates the bytes.  A
  // malformed page (or bad id) is rejected with false and changes nothing; the same id may be retried afterward.
  // Supplying a page never changes the active topology by itself.
  [[nodiscard]] bool supply_page(int page_id, const uint8_t* data, size_t n);
  [[nodiscard]] bool supply_page(int page_id, const std::vector<uint8_t>& bytes) {
    return supply_page(page_id, bytes.data(), bytes.size());
  }
  // Grow (only) the page budget; never shrinks residency and never evicts active splits.  A higher budget unblocks
  // a previously stalled refinement on the next adapt_refinement().
  void set_page_budget(int budget);
  [[nodiscard]] int page_budget() const;

  // Run one view-dependent adaptation pass using the original SrMesh machinery and the current view parameters.
  // Refinement of a region whose prerequisite splits are missing is paused (its pages become pending) while all
  // ready regions are processed; adaptation resumes from the current legal front on later calls.
  void set_view_params(const SrViewParams& vp);
  void adapt_refinement();

  // True when refinement wants to grow but every page it could load is pinned and the budget cannot hold another
  // page; the current legal mesh is retained until the budget increases.
  [[nodiscard]] bool blocked_by_budget() const;

  // Residency observability, backed by the real cache counters.
  [[nodiscard]] int num_resident_pages() const;   // Current cache occupancy; always <= page_budget().
  [[nodiscard]] int num_resident_splits() const;  // Resident split payloads; always <= max_resident_split_payload().
  [[nodiscard]] int num_pinned_pages() const;     // Resident pages pinned by executed, un-merged splits.
  [[nodiscard]] int num_pending_pages() const;
  [[nodiscard]] int num_pages() const;
  [[nodiscard]] int splits_per_page() const;
  [[nodiscard]] int num_vsplits() const;
  // Upper bound on split payloads that may be allocated at once: budget pages * splits per page.
  [[nodiscard]] int max_resident_split_payload() const;
  [[nodiscard]] bool is_page_resident(int page_id) const;
  [[nodiscard]] bool is_page_pinned(int page_id) const;

 private:
  SrMesh _sr;
};

}  // namespace hh

#endif  // MESH_PROCESSING_LIBHH_SRMESHPAGES_H_

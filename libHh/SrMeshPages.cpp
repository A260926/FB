// -*- C++ -*-  Copyright (c) Microsoft Corporation; see LICENSE.
#include "libHh/SrMeshPages.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <sstream>
#include <stdexcept>

#include "libHh/NetworkOrder.h"

namespace hh {

namespace {

// *** Deterministic big-endian byte stream helpers.

class ByteWriter {
 public:
  void u8(uint8_t v) { _bytes.push_back(v); }
  void u16(uint16_t v) {
    to_std(&v);
    raw(&v, sizeof(v));
  }
  void u32(uint32_t v) {
    to_std(&v);
    raw(&v, sizeof(v));
  }
  void i32(int32_t v) { u32(static_cast<uint32_t>(v)); }
  void f32(float v) {
    uint32_t bits;
    std::memcpy(&bits, &v, sizeof(bits));
    u32(bits);
  }
  void raw(const void* p, size_t n) {
    const auto* q = static_cast<const uint8_t*>(p);
    _bytes.insert(_bytes.end(), q, q + n);
  }
  [[nodiscard]] const std::vector<uint8_t>& bytes() const { return _bytes; }
  [[nodiscard]] size_t size() const { return _bytes.size(); }

 private:
  std::vector<uint8_t> _bytes;
};

class ByteReader {
 public:
  ByteReader(const uint8_t* data, size_t n) : _data(data), _n(n) {}
  [[nodiscard]] bool can_read(size_t k) const { return _pos + k <= _n; }
  [[nodiscard]] size_t pos() const { return _pos; }
  [[nodiscard]] size_t size() const { return _n; }
  uint8_t u8() {
    if (!can_read(1)) fail();
    return _data[_pos++];
  }
  uint16_t u16() {
    if (!can_read(2)) fail();
    uint16_t v;
    std::memcpy(&v, _data + _pos, sizeof(v));
    _pos += sizeof(v);
    from_std(&v);
    return v;
  }
  uint32_t u32() {
    if (!can_read(4)) fail();
    uint32_t v;
    std::memcpy(&v, _data + _pos, sizeof(v));
    _pos += sizeof(v);
    from_std(&v);
    return v;
  }
  int32_t i32() { return static_cast<int32_t>(u32()); }
  float f32() {
    const uint32_t bits = u32();
    float v;
    std::memcpy(&v, &bits, sizeof(v));
    return v;
  }
  void require_end() {
    if (_pos != _n) fail();
  }
  [[noreturn]] void fail() const { throw std::runtime_error("SrMeshPages: truncated or malformed byte stream"); }

 private:
  const uint8_t* _data;
  size_t _n;
  size_t _pos{0};
};

bool finite_f32(float v) { return std::isfinite(v); }

}  // namespace

uint32_t SrMeshPages::crc32(const uint8_t* data, size_t n) {
  static const uint32_t* const table = []() -> const uint32_t* {
    static uint32_t t[256];
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t c = i;
      for_int(k, 8) c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
      t[i] = c;
    }
    return t;
  }();
  uint32_t crc = 0xFFFFFFFFu;
  for (size_t i = 0; i < n; ++i) crc = table[(crc ^ data[i]) & 0xFFu] ^ (crc >> 8);
  return crc ^ 0xFFFFFFFFu;
}

int SrMeshPages::num_pages_for(int nvsplits, int splits_per_page) {
  assertx(splits_per_page >= k_min_splits_per_page && splits_per_page <= k_max_splits_per_page);
  assertx(nvsplits >= 0);
  return (nvsplits + splits_per_page - 1) / splits_per_page;
}

int SrMeshPages::page_of_split(int vspli, int splits_per_page) {
  assertx(splits_per_page >= 1);
  return vspli / splits_per_page;
}

int SrMeshPages::first_split_of_page(int page_id, int splits_per_page) {
  assertx(splits_per_page >= 1 && page_id >= 0);
  return page_id * splits_per_page;
}

// *** Export

void SrMeshPages::export_pages(const SrMesh& sr, int splits_per_page,
                               std::vector<uint8_t>& directory_bytes,
                               std::vector<std::vector<uint8_t>>& page_bytes) {
  if (splits_per_page < k_min_splits_per_page || splits_per_page > k_max_splits_per_page)
    throw std::runtime_error("SrMeshPages::export_pages: splits_per_page must be in [1, 64]");
  if (sr.paging_active()) throw std::runtime_error("SrMeshPages::export_pages: source mesh is already paged");
  if (sr.num_active_faces() != sr._base_faces.num())
    throw std::runtime_error("SrMeshPages::export_pages: SrMesh must be fully coarsened");
  const int nbase_v = sr._base_vertices.num();
  const int nbase_f = sr._base_faces.num();
  const int nvsplits = sr._vsplits.num();
  if (nvsplits <= 0) throw std::runtime_error("SrMeshPages::export_pages: mesh has no vsplits to page");
  const int npages = num_pages_for(nvsplits, splits_per_page);

  // Serialize the textual materials section once; it is part of the directory.
  std::string materials_blob;
  {
    std::ostringstream oss;
    sr._materials.write(oss);
    materials_blob = oss.str();
  }
  if (materials_blob.size() > 0xFFFFFFFFu) throw std::runtime_error("SrMeshPages: materials section too large");

  // --- Directory body (everything after the fixed 12-byte prefix). ---
  ByteWriter body;
  body.u32(uint32_t(nbase_v));
  body.u32(uint32_t(nbase_f));
  body.u32(uint32_t(nvsplits));
  body.u32(uint32_t(splits_per_page));
  body.u32(uint32_t(npages));
  for_int(i, 2) for_int(c, 3) body.f32(sr._bbox[i][c]);
  body.u32(uint32_t(materials_blob.size()));
  body.raw(materials_blob.data(), materials_blob.size());
  // Base vertices: point + normal.
  for_int(vi, nbase_v) {
    const SrVertexGeometry& vg = sr._base_vertices[vi].vgeom;
    for_int(c, 3) body.f32(vg.point[c]);
    for_int(c, 3) body.f32(vg.vnormal[c]);
  }
  // Base faces: 3 vertex ids, 3 neighbor ids (0 = boundary), material id.
  for_int(fi, nbase_f) {
    const SrAFace* fa = &sr._base_faces[fi];
    for_int(j, 3) body.i32(int32_t(fa->vertices[j] - sr._base_vertices.data()));
    for_int(j, 3) {
      const SrAFace* fn = fa->fnei[j];
      body.i32(fn == &sr._isolated_aface ? 0 : int32_t(fn - sr._base_faces.data()) + 1);
    }
    body.i32(int32_t(fa->matid));
  }
  // Linear-sized split summary: stable hierarchy identity (parent vertex id) and the four conservative
  // view-admission scalars.  No neighbor quadruplets and no subdivision geometry are written here.
  for_int(vspli, nvsplits) {
    const SrVsplit* vspl = &sr._vsplits[vspli];
    const SrVertex* parent = assertx((sr._quick_first_vt + size_t(vspli) * 2)->parent);
    body.i32(int32_t(parent - sr._vertices.data()));
    body.f32(vspl->uni_error_mag2);
    body.f32(vspl->dir_error_mag2);
    body.f32(vspl->radius_neg);
    body.f32(vspl->sin2alpha);
  }

  ByteWriter dirw;
  dirw.u8('S');
  dirw.u8('R');
  dirw.u8('P');
  dirw.u8('D');
  dirw.u32(k_srp_version);
  dirw.u32(uint32_t(body.size()));
  dirw.raw(body.bytes().data(), body.size());
  dirw.u32(crc32(dirw.bytes().data(), dirw.size()));
  directory_bytes = dirw.bytes();

  // --- Pages: the only place holding the real split payloads. ---
  page_bytes.clear();
  page_bytes.resize(npages);
  for_int(page_id, npages) {
    const int first = first_split_of_page(page_id, splits_per_page);
    const int last = min(nvsplits, first + splits_per_page);
    const int nrecords = last - first;
    ByteWriter payload;
    for_intL(vspli, first, last) {
      const SrVsplit* vspl = &sr._vsplits[vspli];
      const SrVertex* parent = assertx((sr._quick_first_vt + size_t(vspli) * 2)->parent);
      payload.i32(int32_t(vspli));
      payload.i32(int32_t(parent - sr._vertices.data()));
      for_int(j, 4) {
        const SrFace* fn = vspl->fn[j];
        payload.i32(fn == &sr._isolated_face ? 0 : int32_t(fn - sr._faces.data()) + 1);
      }
#if !defined(SR_PREDICT_MATID)
      payload.u16(uint16_t(vspl->fl_matid));
      payload.u16(uint16_t(vspl->fr_matid));
#else
      payload.u16(0);
      payload.u16(0);
#endif
      payload.f32(vspl->uni_error_mag2);
      payload.f32(vspl->dir_error_mag2);
      payload.f32(vspl->radius_neg);
      payload.f32(vspl->sin2alpha);
      for_int(c, 3) payload.f32(vspl->vu_vgeom.point[c]);
      for_int(c, 3) payload.f32(vspl->vu_vgeom.vnormal[c]);
    }
    assertx(payload.size() == size_t(nrecords) * 68u);
    ByteWriter page;
    page.u8('S');
    page.u8('R');
    page.u8('P');
    page.u8('P');
    page.u32(k_srp_version);
    page.i32(int32_t(page_id));
    page.u32(uint32_t(nrecords));
    page.u32(uint32_t(payload.size()));
    page.raw(payload.bytes().data(), payload.size());
    page.u32(crc32(page.bytes().data(), page.size()));
    page_bytes[page_id] = page.bytes();
  }
}

// *** Directory decoding

void SrMeshPages::decode_directory(SrMesh& sr, SrPagingState& ps, const uint8_t* data, size_t n) {
  if (n < 16) throw std::runtime_error("SrMeshPages: directory too short");
  ByteReader r(data, n);
  if (r.u8() != 'S' || r.u8() != 'R' || r.u8() != 'P' || r.u8() != 'D')
    throw std::runtime_error("SrMeshPages: bad directory magic");
  if (r.u32() != k_srp_version) throw std::runtime_error("SrMeshPages: unsupported directory version");
  const uint32_t header_size = r.u32();
  if (size_t(header_size) != n - 16u) throw std::runtime_error("SrMeshPages: directory length mismatch");
  const size_t body_end = 12u + header_size;
  // The trailing crc32 covers the magic/version/header_size prefix and the whole body, but not itself.
  const uint32_t stored_crc = ByteReader(data + body_end, 4).u32();
  if (crc32(data, body_end) != stored_crc) throw std::runtime_error("SrMeshPages: directory crc mismatch");

  const int nbase_v = int(r.u32());
  const int nbase_f = int(r.u32());
  const int nvsplits = int(r.u32());
  const int splits_per_page = int(r.u32());
  const int npages = int(r.u32());
  if (nbase_v <= 0 || nbase_f <= 0 || nvsplits <= 0)
    throw std::runtime_error("SrMeshPages: non-positive mesh dimensions");
  if (splits_per_page < k_min_splits_per_page || splits_per_page > k_max_splits_per_page)
    throw std::runtime_error("SrMeshPages: splits_per_page out of range");
  if (npages != num_pages_for(nvsplits, splits_per_page))
    throw std::runtime_error("SrMeshPages: page count inconsistent with split count");

  Bbox<float, 3> bbox;
  for_int(i, 2) for_int(c, 3) {
    const float v = r.f32();
    if (!finite_f32(v)) throw std::runtime_error("SrMeshPages: non-finite bbox");
    bbox[i][c] = v;
  }
  const uint32_t mlen = r.u32();
  if (!r.can_read(mlen)) throw std::runtime_error("SrMeshPages: truncated materials");
  std::string materials_blob(reinterpret_cast<const char*>(data + r.pos()), mlen);
  for (uint32_t i = 0; i < mlen; ++i) r.u8();

  // Allocate the SrMesh arrays exactly like read_srm() does.
  sr._vertices.init(nbase_v + 2 * nvsplits);
  sr._faces.init(nbase_f + 2 * nvsplits);
  sr._vsplits.init(nvsplits);
  for_int(vspli, nvsplits) sr._vsplits[vspli] = SrVsplit{};  // Zeroed until a page supplies real payload.
  sr._base_vertices.init(nbase_v);
  sr._base_faces.init(nbase_f);
  sr._quick_first_vt = &sr._vertices[nbase_v];
  sr._quick_first_fl = &sr._faces[nbase_f];
  sr._bbox = bbox;
  {
    std::istringstream iss(materials_blob);
    sr._materials.read(iss);
  }

  for_int(vi, nbase_v) {
    SrAVertex* va = &sr._base_vertices[vi];
    sr._vertices[vi].avertex = va;
    sr._vertices[vi].parent = nullptr;
    sr._vertices[vi].vspli = -1;
    va->activev.link_before(sr._active_vertices.delim());
    va->vertex = &sr._vertices[vi];
    va->visible = false;
    va->cached_time = 0;
    for_int(c, 3) {
      const float v = r.f32();
      if (!finite_f32(v)) throw std::runtime_error("SrMeshPages: non-finite base point");
      va->vgeom.point[c] = v;
    }
    for_int(c, 3) {
      const float v = r.f32();
      if (!finite_f32(v)) throw std::runtime_error("SrMeshPages: non-finite base normal");
      va->vgeom.vnormal[c] = v;
    }
  }
  for_int(fi, nbase_f) {
    SrAFace* fa = &sr._base_faces[fi];
    sr._faces[fi].aface = fa;
    fa->activef.link_before(sr._active_faces.delim());
    Vec3<int> vi;
    Vec3<int> fni;
    for_int(j, 3) {
      vi[j] = r.i32();
      if (vi[j] < 0 || vi[j] >= nbase_v) throw std::runtime_error("SrMeshPages: base vertex id out of range");
    }
    for_int(j, 3) {
      fni[j] = r.i32();
      if (fni[j] < 0 || fni[j] > nbase_f) throw std::runtime_error("SrMeshPages: base neighbor id out of range");
    }
    const int matid = r.i32();
    if (!sr._materials.ok(matid)) throw std::runtime_error("SrMeshPages: base material id out of range");
    for_int(j, 3) fa->vertices[j] = &sr._base_vertices[vi[j]];
    for_int(j, 3) fa->fnei[j] = fni[j] ? &sr._base_faces[fni[j] - 1] : &sr._isolated_aface;
    fa->matid = matid;
  }
  sr._num_active_vertices = nbase_v;
  sr._num_active_faces = nbase_f;

  // Hierarchy identities and conservative bounds from the summary; no payload records yet.
  ps.bounds_uni.assign(nvsplits, 0.f);
  ps.bounds_dir.assign(nvsplits, 0.f);
  ps.bounds_radiusneg.assign(nvsplits, 0.f);
  ps.bounds_sin2alpha.assign(nvsplits, 0.f);
  std::vector<int> parent_id(nvsplits);
  for_int(vspli, nvsplits) {
    parent_id[vspli] = r.i32();
    if (parent_id[vspli] < 0 || parent_id[vspli] >= nbase_v + 2 * nvsplits)
      throw std::runtime_error("SrMeshPages: parent vertex id out of range");
    const float uni = r.f32();
    const float dir = r.f32();
    const float rneg = r.f32();
    const float sin2 = r.f32();
    if (!finite_f32(uni) || !finite_f32(dir) || !finite_f32(rneg) || !finite_f32(sin2))
      throw std::runtime_error("SrMeshPages: non-finite split bounds");
    ps.bounds_uni[vspli] = uni;
    ps.bounds_dir[vspli] = dir;
    ps.bounds_radiusneg[vspli] = rneg;
    ps.bounds_sin2alpha[vspli] = sin2;
  }
  // The main reader covers exactly the body (the trailing 4-byte crc was validated separately above).
  if (r.pos() != body_end) throw std::runtime_error("SrMeshPages: directory body length mismatch");

  // Build the parent/child hierarchy and inactive split faces, mirroring read_srm().  Parent ids must point at a
  // vertex that precedes the split's children, which is what makes the integer identities stable.
  for_int(vspli, nvsplits) {
    SrVertex* vs = &sr._vertices[parent_id[vspli]];
    if (vs->vspli != -1 && vs->vspli != vspli)
      throw std::runtime_error("SrMeshPages: vertex is parent of multiple splits");
    vs->vspli = vspli;
    SrVertex* vt = sr._quick_first_vt + size_t(vspli) * 2;
    for_int(i, 2) {
      (vt + i)->avertex = nullptr;
      (vt + i)->parent = vs;
      (vt + i)->vspli = -1;
    }
    SrFace* fl = sr._quick_first_fl + size_t(vspli) * 2;
    for_int(i, 2) (fl + i)->aface = &sr._isolated_aface;
  }
  sr.set_initial_view_params();

  ps.splits_per_page = splits_per_page;
  ps.num_pages = npages;
  ps.split_resident.assign(nvsplits, 0);
  ps.page_resident.assign(npages, 0);
  ps.page_pin_count.assign(npages, 0);
  ps.page_last_used.assign(npages, 0);
  ps.resident_page_count = 0;
  ps.pinned_page_count = 0;
  ps.clock = 0;
  ps.blocked_by_budget = false;
}

// *** Page decoding

bool SrMeshPages::decode_page(SrMesh& sr, SrPagingState& ps, int page_id, const uint8_t* data, size_t n) {
  if (!sr._paging) return false;
  if (page_id < 0 || page_id >= ps.num_pages) return false;
  if (n < 24) return false;
  ByteReader r(data, n);
  if (r.u8() != 'S' || r.u8() != 'R' || r.u8() != 'P' || r.u8() != 'P') return false;
  if (r.u32() != k_srp_version) return false;
  const int stored_page_id = r.i32();
  if (stored_page_id != page_id) return false;
  const uint32_t nrecords = r.u32();
  const uint32_t payload_size = r.u32();
  if (n != size_t(24) + payload_size) return false;
  // The trailing crc32 covers the 20 header bytes and the payload, but not itself.
  const uint32_t stored_crc = ByteReader(data + n - 4, 4).u32();
  if (crc32(data, n - 4) != stored_crc) return false;

  const int first = first_split_of_page(page_id, ps.splits_per_page);
  const int expected_last = min(sr._vsplits.num(), first + ps.splits_per_page);
  const int expected_records = expected_last - first;
  if (nrecords < 1 || int(nrecords) != expected_records) return false;
  if (payload_size != nrecords * 68u) return false;

  // Decode into a local buffer first so that a validation failure leaves the resident mesh untouched.
  struct Record {
    int split_index;
    int parent_id;
    Vec4<int> fni;
    uint16_t fl_matid;
    uint16_t fr_matid;
    float uni, dir, rneg, sin2;
    Vec3<float> point;
    Vec3<float> normal;
  };
  std::vector<Record> records(nrecords);
  std::vector<uint8_t> seen(nrecords, 0);
  const int nfaces = sr._faces.num();
  const int nvertices = sr._vertices.num();
  for (uint32_t k = 0; k < nrecords; ++k) {
    Record& rec = records[k];
    rec.split_index = r.i32();
    rec.parent_id = r.i32();
    for_int(j, 4) rec.fni[j] = r.i32();
    rec.fl_matid = r.u16();
    rec.fr_matid = r.u16();
    rec.uni = r.f32();
    rec.dir = r.f32();
    rec.rneg = r.f32();
    rec.sin2 = r.f32();
    for_int(c, 3) rec.point[c] = r.f32();
    for_int(c, 3) rec.normal[c] = r.f32();
    if (rec.split_index < first || rec.split_index >= expected_last) return false;
    const int slot = rec.split_index - first;
    if (seen[slot]) return false;  // Duplicate split record.
    seen[slot] = 1;
    if (rec.parent_id < 0 || rec.parent_id >= nvertices) return false;
    for_int(j, 4) {
      if (rec.fni[j] < 0 || rec.fni[j] > nfaces) return false;  // 0 means isolated.
    }
    if (!sr._materials.ok(int(rec.fl_matid)) || (rec.fr_matid != 0 && !sr._materials.ok(int(rec.fr_matid))))
      return false;
    if (!finite_f32(rec.uni) || !finite_f32(rec.dir) || !finite_f32(rec.rneg) || !finite_f32(rec.sin2)) return false;
    for_int(c, 3) if (!finite_f32(rec.point[c]) || !finite_f32(rec.normal[c])) return false;
  }
  if (r.pos() != n - 4) return false;  // Only the trailing crc remains, and it was validated above.

  // Commit the validated records into the real SrVsplit slots and mark the splits resident.
  for (const Record& rec : records) {
    SrVsplit* vspl = &sr._vsplits[rec.split_index];
    *vspl = SrVsplit{};
    for_int(j, 4) vspl->fn[j] = rec.fni[j] ? &sr._faces[rec.fni[j] - 1] : &sr._isolated_face;
#if !defined(SR_PREDICT_MATID)
    vspl->fl_matid = short(rec.fl_matid);
    vspl->fr_matid = short(rec.fr_matid);
#endif
    vspl->uni_error_mag2 = rec.uni;
    vspl->dir_error_mag2 = rec.dir;
    vspl->radius_neg = rec.rneg;
    vspl->sin2alpha = rec.sin2;
    for_int(c, 3) vspl->vu_vgeom.point[c] = rec.point[c];
    for_int(c, 3) vspl->vu_vgeom.vnormal[c] = rec.normal[c];
    ps.split_resident[rec.split_index] = 1;
  }
  return true;
}

// *** SrMeshPaged runtime

SrMeshPaged::SrMeshPaged(const uint8_t* directory_bytes, size_t directory_size, int page_budget) {
  if (page_budget <= 0) throw std::runtime_error("SrMeshPaged: page budget must be a positive integer");
  auto ps = std::make_unique<SrPagingState>();
  SrMeshPages::decode_directory(_sr, *ps, directory_bytes, directory_size);
  ps->page_budget = page_budget;
  _sr._paging = std::move(ps);
  // Both geomorphs stay disabled for the paged path; ordinary SrMesh morph behavior is untouched.
  _sr.set_refine_morph_time(0);
  _sr.set_coarsen_morph_time(0);
  _sr.ok();
}

SrMeshPaged::~SrMeshPaged() = default;

std::vector<int> SrMeshPaged::pending_pages() const {
  return std::vector<int>(_sr._paging->pending.begin(), _sr._paging->pending.end());
}

bool SrMeshPaged::supply_page(int page_id, const uint8_t* data, size_t n) {
  SrPagingState& ps = *_sr._paging;
  if (page_id < 0 || page_id >= ps.num_pages) return false;
  if (ps.page_resident[page_id]) {
    // Idempotent re-supply: re-validate but keep the existing resident page regardless of the new bytes'
    // validity, so a duplicate delivery can never disturb the active front.
    return SrMeshPages::decode_page(_sr, ps, page_id, data, n);
  }
  // Need room in the cache; evict least-recently-used unpinned pages.  Active (pinned) split payload is never
  // evicted and the budget is never silently exceeded.
  if (ps.resident_page_count >= ps.page_budget) {
    for (;;) {
      int victim = -1;
      unsigned long long oldest = 0;
      for_int(pid, ps.num_pages) {
        if (!ps.page_resident[pid] || ps.page_pin_count[pid] > 0) continue;
        if (victim < 0 || ps.page_last_used[pid] < oldest) {
          victim = pid;
          oldest = ps.page_last_used[pid];
        }
      }
      if (victim < 0) {  // Every resident page is pinned and the cache is full.
        ps.blocked_by_budget = true;
        return false;
      }
      const int first = SrMeshPages::first_split_of_page(victim, ps.splits_per_page);
      const int last = min(_sr._vsplits.num(), first + ps.splits_per_page);
      for_intL(vspli, first, last) {
        _sr._vsplits[vspli] = SrVsplit{};  // Release the real payload; only directory scalars remain.
        ps.split_resident[vspli] = 0;
      }
      ps.page_resident[victim] = 0;
      ps.page_last_used[victim] = 0;
      ps.resident_page_count--;
      ps.pending.erase(victim);
      if (ps.resident_page_count < ps.page_budget) break;
    }
  }
  // Validate before any residency bookkeeping changes, so a malformed page has no side effects.
  const int old_resident = ps.resident_page_count;
  if (!SrMeshPages::decode_page(_sr, ps, page_id, data, n)) {
    assertx(ps.resident_page_count == old_resident);
    return false;
  }
  ps.page_resident[page_id] = 1;
  ps.page_last_used[page_id] = ++ps.clock;
  ps.resident_page_count++;
  ps.pending.erase(page_id);
  ps.blocked_by_budget = false;
  _sr.ok();
  return true;
}

void SrMeshPaged::set_page_budget(int budget) {
  if (budget <= 0) throw std::runtime_error("SrMeshPaged::set_page_budget: budget must be positive");
  SrPagingState& ps = *_sr._paging;
  ps.page_budget = max(ps.page_budget, budget);  // Only grows; never forces eviction.
  if (ps.resident_page_count < ps.page_budget) ps.blocked_by_budget = false;
}

int SrMeshPaged::page_budget() const { return _sr._paging->page_budget; }

void SrMeshPaged::set_view_params(const SrViewParams& vp) { _sr.set_view_params(vp); }

void SrMeshPaged::adapt_refinement() {
  SrPagingState& ps = *_sr._paging;
  // Re-derive requests for the current viewpoint: stale requests from an earlier camera are withdrawn, while
  // resident pages are retained independently of the pending set.
  ps.pending.clear();
  ps.blocked_by_budget = false;
  _sr.adapt_refinement();
  _sr.paging_recompute_blocked();
  _sr.ok();
}

bool SrMeshPaged::blocked_by_budget() const { return _sr._paging->blocked_by_budget; }

int SrMeshPaged::num_resident_pages() const { return _sr._paging->resident_page_count; }

int SrMeshPaged::num_resident_splits() const {
  const SrPagingState& ps = *_sr._paging;
  int count = 0;
  for (uint8_t r : ps.split_resident) count += r;
  return count;
}

int SrMeshPaged::num_pinned_pages() const { return _sr._paging->pinned_page_count; }

int SrMeshPaged::num_pending_pages() const { return int(_sr._paging->pending.size()); }

int SrMeshPaged::num_pages() const { return _sr._paging->num_pages; }

int SrMeshPaged::splits_per_page() const { return _sr._paging->splits_per_page; }

int SrMeshPaged::num_vsplits() const { return _sr._vsplits.num(); }

int SrMeshPaged::max_resident_split_payload() const {
  const SrPagingState& ps = *_sr._paging;
  return ps.page_budget * ps.splits_per_page;
}

bool SrMeshPaged::is_page_resident(int page_id) const {
  const SrPagingState& ps = *_sr._paging;
  return page_id >= 0 && page_id < ps.num_pages && bool(ps.page_resident[page_id]);
}

bool SrMeshPaged::is_page_pinned(int page_id) const {
  const SrPagingState& ps = *_sr._paging;
  return page_id >= 0 && page_id < ps.num_pages && ps.page_pin_count[page_id] > 0;
}

}  // namespace hh

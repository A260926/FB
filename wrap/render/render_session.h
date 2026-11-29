/****************************************************************************
* RenderSession - a windowless, persistent render-view of a VCGlib mesh.
*
* The session keeps the geometry on the source mesh and derives a render
* vertex/triangle view from it:
*
*   - a render vertex is one continuous fan of face corners around a source
*     vertex (a "wedge" split further by UV / texture / wedge-normal seams);
*   - a render triangle is one source face, referencing three render slots.
*
* Every mutation is reported through a RenderEdit.  The session updates only
* the fans and triangles that can possibly have changed, produces a
* RenderDelta against the previous version, and leaves the previously
* published deltas untouched.
*
* The source mesh must outlive the session.  Source identity is stored in
* uint64_t dynamic per-vertex / per-face Allocator attributes; the session
* never keeps pointers into the (reallocatable) vertex or face containers.
****************************************************************************/
#ifndef VCG_RENDER_SESSION_H
#define VCG_RENDER_SESSION_H

#include "render_delta.h"

#include <vcg/complex/allocate.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace vcg {
namespace tri {

/// Reported source-mesh modifications.
///
/// `vertex_slots` / `face_slots` are container indices of every vertex / face
/// that was created or changed; duplicates are ignored.  Every vertex created
/// together with a new face must appear in `vertex_slots`.  Deleted faces are
/// reported by their stable source identity in `removed_face_ids` (captured
/// with source_face_id() before deleting them) and must already be flagged
/// deleted on the source mesh.
struct RenderEdit {
  std::vector<std::size_t> vertex_slots;
  std::vector<std::size_t> face_slots;
  std::vector<std::uint64_t> removed_face_ids;
};

template <class MeshType>
class RenderSession {
public:
  typedef MeshType Mesh;
  typedef typename Mesh::VertexType VertexType;
  typedef typename Mesh::FaceType FaceType;
  typedef typename Mesh::CoordType CoordType;
  typedef typename Mesh::VertexType::ScalarType CoordScalarType;

  typedef typename Mesh::template PerVertexAttributeHandle<std::uint64_t> VertexAttr;
  typedef typename Mesh::template PerFaceAttributeHandle<std::uint64_t> FaceAttr;
  typedef Allocator<Mesh> MeshAllocator;

  explicit RenderSession(Mesh &mesh) : mesh_(mesh), version_(0), initialized_(false) {
    // Identities are stored in dynamically added Allocator attributes.  Their
    // names are unique per session so two sessions over the same mesh never
    // collide (or overwrite each other's source identities).
    const std::uint64_t serial = ++session_counter_;
    vattr_name_ = "RenderSession:vertex-id:" + std::to_string(serial);
    fattr_name_ = "RenderSession:face-id:" + std::to_string(serial);
    vattr_ = MeshAllocator::template AddPerVertexAttribute<std::uint64_t>(mesh_, vattr_name_);
    fattr_ = MeshAllocator::template AddPerFaceAttribute<std::uint64_t>(mesh_, fattr_name_);
  }

  RenderSession(const RenderSession &) = delete;
  RenderSession &operator=(const RenderSession &) = delete;

  /// Publish the complete render view of the current mesh as version 1.
  /// Calling it again simply returns the same initial delta.
  RenderDelta initial() {
    if (initialized_)
      return initial_delta_;

    // Fresh source identities, in container order.
    for (std::size_t i = 0; i < mesh_.vert.size(); ++i) {
      VertexType &v = mesh_.vert[i];
      if (v.IsD())
        continue;
      std::uint64_t &id = vattr_[i];
      if (id == 0)
        id = next_vertex_id_++;
      else if (id >= next_vertex_id_)
        next_vertex_id_ = id + 1;
      vertex_pos_[id] = i;
    }

    std::vector<std::uint64_t> face_ids;
    face_ids.reserve(mesh_.face.size());
    for (std::size_t i = 0; i < mesh_.face.size(); ++i) {
      FaceType &f = mesh_.face[i];
      if (f.IsD())
        continue;
      if (f.VN() != 3)
        throw std::invalid_argument("RenderSession::initial: face is not triangular");
      std::uint64_t &id = fattr_[i];
      if (id == 0)
        id = next_face_id_++;
      else if (id >= next_face_id_)
        next_face_id_ = id + 1;

      FaceState st;
      st.slot = next_triangle_slot_++;
      st.verts[0] = id_at_vertex_ptr(f.V(0));
      st.verts[1] = id_at_vertex_ptr(f.V(1));
      st.verts[2] = id_at_vertex_ptr(f.V(2));
      st.record.slot = st.slot;
      st.record.source_face_id = id;
      faces_[id] = st;
      face_pos_[id] = i;
      for (int j = 0; j < 3; ++j)
        vertex_faces_[st.verts[j]].insert(id);
      face_ids.push_back(id);
    }

    std::set<std::uint64_t> visited(face_ids.begin(), face_ids.end());

    std::vector<std::uint64_t> vertex_ids;
    vertex_ids.reserve(vertex_pos_.size());
    for (const auto &kv : vertex_pos_)
      vertex_ids.push_back(kv.first);
    std::sort(vertex_ids.begin(), vertex_ids.end());

    std::vector<RenderVertexRecord> vup, vrem;
    for (std::uint64_t vid : vertex_ids)
      recompute_vertex(vid, vup, vrem, visited);

    std::vector<std::uint64_t> sorted_faces = face_ids;
    std::sort(sorted_faces.begin(), sorted_faces.end());
    std::vector<RenderTriangleRecord> tup, trem;
    for (std::uint64_t fid : sorted_faces)
      rebuild_triangle(fid, tup, trem, visited);

    RenderDelta delta(0, 1);
    publish_arrays(delta, vup, vrem, tup, trem);
    version_ = 1;
    initialized_ = true;
    initial_delta_ = delta;
    visited_ = visited;
    return delta;
  }

  /// Commit one batch of source edits and return the next version's delta.
  ///
  /// Validation failures throw std::invalid_argument without touching the
  /// session: caches, identity allocation and the version stay as they were.
  RenderDelta update(const RenderEdit &edit) {
    if (!initialized_)
      initial();

    std::vector<std::size_t> vertex_slots = edit.vertex_slots;
    std::vector<std::size_t> face_slots = edit.face_slots;
    std::vector<std::uint64_t> removed_ids = edit.removed_face_ids;
    std::sort(vertex_slots.begin(), vertex_slots.end());
    vertex_slots.erase(std::unique(vertex_slots.begin(), vertex_slots.end()), vertex_slots.end());
    std::sort(face_slots.begin(), face_slots.end());
    face_slots.erase(std::unique(face_slots.begin(), face_slots.end()), face_slots.end());
    std::sort(removed_ids.begin(), removed_ids.end());
    removed_ids.erase(std::unique(removed_ids.begin(), removed_ids.end()), removed_ids.end());

    // ---- validation, before any mutation -------------------------------
    std::set<std::uint64_t> visited;

    const std::unordered_set<std::size_t> vertex_slot_set(vertex_slots.begin(), vertex_slots.end());

    for (std::size_t idx : vertex_slots) {
      if (idx >= mesh_.vert.size())
        throw std::invalid_argument("RenderSession::update: vertex index out of range");
      const VertexType &v = mesh_.vert[idx];
      if (v.IsD())
        throw std::invalid_argument("RenderSession::update: vertex is deleted");
      validate_position(v);
    }

    for (std::size_t idx : face_slots) {
      if (idx >= mesh_.face.size())
        throw std::invalid_argument("RenderSession::update: face index out of range");
      const FaceType &f = mesh_.face[idx];
      if (f.IsD())
        throw std::invalid_argument("RenderSession::update: face is deleted");
      if (f.VN() != 3)
        throw std::invalid_argument("RenderSession::update: face is not triangular");
      validate_face(f);
      // New vertices of a reported face must be reported themselves.
      for (int j = 0; j < 3; ++j) {
        const VertexType *vp = f.cV(j);
        if (!vp || vp->IsD())
          throw std::invalid_argument("RenderSession::update: face references a deleted vertex");
        if (id_at_vertex_ptr(vp) == 0 && !vertex_slot_set.count(vertex_index(vp)))
          throw std::invalid_argument(
              "RenderSession::update: new face vertex missing from vertex_slots");
      }
    }

    for (std::uint64_t id : removed_ids) {
      auto it = faces_.find(id);
      if (it == faces_.end())
        throw std::invalid_argument("RenderSession::update: unknown removed face identity");
      auto pit = face_pos_.find(id);
      if (pit == face_pos_.end() || pit->second >= mesh_.face.size())
        throw std::invalid_argument("RenderSession::update: removed face has no container slot");
      const std::size_t pos = pit->second;
      if (!mesh_.face[pos].IsD())
        throw std::invalid_argument("RenderSession::update: removed face is not marked deleted");
      if (fattr_[pos] != id)
        throw std::invalid_argument("RenderSession::update: removed face identity mismatch");
      visited.insert(id);
    }

    const bool topology_edit = !face_slots.empty() || !removed_ids.empty();

    // ---- identity assignment (after validation, never fails) -----------
    for (std::size_t idx : vertex_slots) {
      std::uint64_t &id = vattr_[idx];
      if (id == 0)
        id = next_vertex_id_++;
      else if (id >= next_vertex_id_)
        next_vertex_id_ = id + 1;
      vertex_pos_[id] = idx;
    }
    for (std::size_t idx : face_slots) {
      std::uint64_t &id = fattr_[idx];
      if (id == 0)
        id = next_face_id_++;
      else if (id >= next_face_id_)
        next_face_id_ = id + 1;
      face_pos_[id] = idx;
    }

    // ---- bring every reported vertex into the star index ---------------
    // A newly allocated vertex has no star until a face referencing it is
    // registered below; registering it here keeps the fan recomputation from
    // dropping a vertex reported without any face.
    {
      std::unordered_set<std::uint64_t> known;
      for (std::size_t idx : vertex_slots)
        known.insert(vattr_[idx]);
      for (std::uint64_t vid : known)
        vertex_faces_[vid];
    }

    // A brand-new face cannot share a source edge with anything yet; only
    // faces already known contribute an old ring.
    // ---- which fans can be affected -------------------------------------
    std::unordered_set<std::uint64_t> affected;
    std::vector<std::array<std::uint64_t, 3>> dirty_old, dirty_new;

    if (topology_edit) {
      // New/updated faces: remember both the pre-edit and post-edit rings.
      for (std::size_t idx : face_slots) {
        const std::uint64_t fid = fattr_[idx];
        const FaceType &f = mesh_.face[idx];
        std::array<std::uint64_t, 3> nv = {id_at_vertex_ptr(f.cV(0)),
                                           id_at_vertex_ptr(f.cV(1)),
                                           id_at_vertex_ptr(f.cV(2))};
        auto it = faces_.find(fid);
        if (it != faces_.end()) {
          std::array<std::uint64_t, 3> ov = {it->second.verts[0], it->second.verts[1],
                                             it->second.verts[2]};
          dirty_old.push_back(ov);
          for (std::uint64_t v : ov)
            affected.insert(v);
        }
        dirty_new.push_back(nv);
        for (std::uint64_t v : nv)
          affected.insert(v);
        visited.insert(fid);
      }
      for (std::uint64_t rid : removed_ids) {
        auto it = faces_.find(rid);
        if (it == faces_.end())
          continue;
        std::array<std::uint64_t, 3> ov = {it->second.verts[0], it->second.verts[1],
                                           it->second.verts[2]};
        dirty_old.push_back(ov);
        for (std::uint64_t v : ov)
          affected.insert(v);
      }

      // Opposite faces across every old/new edge are local too.
      for (const auto &verts : dirty_old)
        add_edge_neighbour_vertices(verts, affected);
      for (const auto &verts : dirty_new)
        add_edge_neighbour_vertices(verts, affected);
    } else {
      // Pure vertex edit (typically a position change): only that vertex.
      for (std::size_t idx : vertex_slots)
        affected.insert(vattr_[idx]);
    }

    // ---- apply the star / face bookkeeping ------------------------------
    // Removed faces leave the stars first.
    for (std::uint64_t rid : removed_ids) {
      auto it = faces_.find(rid);
      if (it == faces_.end())
        continue;
      for (int j = 0; j < 3; ++j)
        vertex_faces_[it->second.verts[j]].erase(rid);
      removed_triangles_.push_back(it->second.record);
      faces_.erase(it);
      face_pos_.erase(rid);
    }

    // Updated faces: move them between the old and new vertex stars.
    for (std::size_t idx : face_slots) {
      const std::uint64_t fid = fattr_[idx];
      const FaceType &f = mesh_.face[idx];
      std::uint64_t nv[3] = {id_at_vertex_ptr(f.cV(0)), id_at_vertex_ptr(f.cV(1)),
                             id_at_vertex_ptr(f.cV(2))};
      auto it = faces_.find(fid);
      if (it != faces_.end()) {
        for (int j = 0; j < 3; ++j)
          vertex_faces_[it->second.verts[j]].erase(fid);
        it->second.verts[0] = nv[0];
        it->second.verts[1] = nv[1];
        it->second.verts[2] = nv[2];
      } else {
        FaceState st;
        st.slot = next_triangle_slot_++;
        st.verts[0] = nv[0];
        st.verts[1] = nv[1];
        st.verts[2] = nv[2];
        st.record.slot = st.slot;
        st.record.source_face_id = fid;
        it = faces_.emplace(fid, st).first;
      }
      face_pos_[fid] = idx;
      for (int j = 0; j < 3; ++j)
        vertex_faces_[nv[j]].insert(fid);
    }

    // ---- rebuild the local fans ----------------------------------------
    std::vector<std::uint64_t> affected_list(affected.begin(), affected.end());
    std::sort(affected_list.begin(), affected_list.end());

    std::vector<RenderVertexRecord> vup, vrem;
    for (std::uint64_t vid : affected_list)
      recompute_vertex(vid, vup, vrem, visited);

    // ---- rebuild triangles of every face touching an affected fan ------
    std::set<std::uint64_t> candidates;
    for (std::uint64_t vid : affected_list) {
      auto it = vertex_faces_.find(vid);
      if (it == vertex_faces_.end())
        continue;
      for (std::uint64_t fid : it->second)
        candidates.insert(fid);
    }
    for (std::size_t idx : face_slots)
      candidates.insert(fattr_[idx]);

    std::vector<RenderTriangleRecord> tup;
    std::vector<RenderTriangleRecord> trem;
    for (std::uint64_t fid : candidates)
      rebuild_triangle(fid, tup, trem, visited);

    RenderDelta delta(version_, version_ + 1);
    // Triangles retired above are collected with the remaining removals; every
    // removal gets an identity-first key sorted by (source id, render slot).
    for (const RenderTriangleRecord &r : removed_triangles_)
      trem.push_back(r);
    removed_triangles_.clear();
    publish_arrays(delta, vup, vrem, tup, trem);
    ++version_;
    visited_ = std::move(visited);
    return delta;
  }

  /// Rebind the session after Allocator::CompactEveryVector().
  ///
  /// All edits must already have been committed with update().  This performs
  /// one scan to re-find the identity attributes and container indices; it
  /// does not change the version, render slots or any published content.
  void rebind_after_compaction() {
    vattr_ = MeshAllocator::template GetPerVertexAttribute<std::uint64_t>(mesh_, vattr_name_);
    fattr_ = MeshAllocator::template GetPerFaceAttribute<std::uint64_t>(mesh_, fattr_name_);

    vertex_pos_.clear();
    for (std::size_t i = 0; i < mesh_.vert.size(); ++i) {
      if (mesh_.vert[i].IsD())
        continue;
      const std::uint64_t id = vattr_[i];
      if (id != 0)
        vertex_pos_[id] = i;
    }

    face_pos_.clear();
    for (std::size_t i = 0; i < mesh_.face.size(); ++i) {
      if (mesh_.face[i].IsD())
        continue;
      const std::uint64_t id = fattr_[i];
      if (id == 0)
        continue;
      face_pos_[id] = i;
      auto it = faces_.find(id);
      if (it != faces_.end()) {
        const FaceType &f = mesh_.face[i];
        it->second.verts[0] = id_at_vertex_ptr(f.cV(0));
        it->second.verts[1] = id_at_vertex_ptr(f.cV(1));
        it->second.verts[2] = id_at_vertex_ptr(f.cV(2));
      }
    }
  }

  /// Source vertex identity stored for a vertex container index (0 if none).
  std::uint64_t source_vertex_id(std::size_t index) {
    if (index >= mesh_.vert.size())
      throw std::invalid_argument("RenderSession::source_vertex_id: index out of range");
    return vattr_[index];
  }

  /// Source face identity stored for a face container index (0 if none).
  std::uint64_t source_face_id(std::size_t index) {
    if (index >= mesh_.face.size())
      throw std::invalid_argument("RenderSession::source_face_id: index out of range");
    return fattr_[index];
  }

  std::uint64_t version() const { return version_; }

  /// Source face identities actually read by the most recent update().
  const std::set<std::uint64_t> &visited_face_ids() const { return visited_; }

private:
  struct FanState {
    std::uint64_t slot = 0;
    std::set<std::uint64_t> members;
    RenderVertexRecord record;
  };

  struct FaceState {
    std::uint64_t slot = 0;
    std::uint64_t verts[3] = {0, 0, 0};
    RenderTriangleRecord record;
  };

  struct CornerValues {
    double uv0 = 0.0, uv1 = 0.0;
    long texture = 0;
    double n0 = 0.0, n1 = 0.0, n2 = 0.0;
  };

  template <class P>
  static bool finite_point2(const P &p) {
    return std::isfinite(static_cast<double>(p[0])) &&
           std::isfinite(static_cast<double>(p[1]));
  }
  template <class P>
  static bool finite_point3(const P &p) {
    return std::isfinite(static_cast<double>(p[0])) &&
           std::isfinite(static_cast<double>(p[1])) &&
           std::isfinite(static_cast<double>(p[2]));
  }

  static void validate_position(const VertexType &v) {
    if (!finite_point3(v.P()))
      throw std::invalid_argument("RenderSession::update: non-finite vertex position");
  }

  static void validate_face(const FaceType &f) {
    for (int j = 0; j < 3; ++j) {
      if (!finite_point2(f.WT(j).P()))
        throw std::invalid_argument("RenderSession::update: non-finite texture coordinate");
      const auto &n = f.WN(j);
      if (!finite_point3(n))
        throw std::invalid_argument("RenderSession::update: non-finite wedge normal");
      const double len2 = static_cast<double>(n[0]) * static_cast<double>(n[0]) +
                          static_cast<double>(n[1]) * static_cast<double>(n[1]) +
                          static_cast<double>(n[2]) * static_cast<double>(n[2]);
      if (std::fabs(std::sqrt(len2) - 1.0) > 1.0e-4)
        throw std::invalid_argument("RenderSession::update: wedge normal is not unit length");
    }
    const long tex = static_cast<long>(f.cWT(0).N());
    if (tex < 0)
      throw std::invalid_argument("RenderSession::update: negative texture index");
    for (int j = 1; j < 3; ++j)
      if (static_cast<long>(f.cWT(j).N()) != tex)
        throw std::invalid_argument("RenderSession::update: inconsistent face texture index");
  }

  std::size_t vertex_index(const VertexType *vp) const {
    return static_cast<std::size_t>(vp - &mesh_.vert[0]);
  }
  std::size_t face_index(const FaceType *fp) const {
    return static_cast<std::size_t>(fp - &mesh_.face[0]);
  }

  std::uint64_t id_at_vertex_ptr(const VertexType *vp) const {
    if (!vp)
      return 0;
    const std::size_t i = vertex_index(vp);
    if (!vattr_._handle)
      return 0;
    return (*vattr_._handle)[i];
  }

  static CornerValues corner_values(const FaceType &f, int j) {
    CornerValues c;
    c.uv0 = static_cast<double>(f.cWT(j).P()[0]);
    c.uv1 = static_cast<double>(f.cWT(j).P()[1]);
    c.texture = static_cast<long>(f.cWT(j).N());
    const auto &n = f.cWN(j);
    c.n0 = static_cast<double>(n[0]);
    c.n1 = static_cast<double>(n[1]);
    c.n2 = static_cast<double>(n[2]);
    return c;
  }

  static bool same_corner(const CornerValues &a, const CornerValues &b) {
    // Component-wise equality; +0 and -0 compare equal.
    return a.uv0 == b.uv0 && a.uv1 == b.uv1 && a.texture == b.texture &&
           a.n0 == b.n0 && a.n1 == b.n1 && a.n2 == b.n2;
  }

  static int corner_of(const std::uint64_t v[3], std::uint64_t id) {
    if (v[0] == id) return 0;
    if (v[1] == id) return 1;
    if (v[2] == id) return 2;
    return -1;
  }

  static int direction(const std::uint64_t /*v*/[3], int from, int to) {
    if ((from + 1) % 3 == to) return 1;
    if ((from + 2) % 3 == to) return 2;
    return 0;
  }

  // Add the vertices of every face opposite `verts` across one of its edges.
  void add_edge_neighbour_vertices(const std::array<std::uint64_t, 3> &verts,
                                   std::unordered_set<std::uint64_t> &affected) const {
    for (int e = 0; e < 3; ++e) {
      const std::uint64_t a = verts[e];
      const std::uint64_t b = verts[(e + 1) % 3];
      auto it = vertex_faces_.find(a);
      if (it == vertex_faces_.end())
        continue;
      for (std::uint64_t g : it->second) {
        auto git = faces_.find(g);
        if (git == faces_.end())
          continue;
        const std::uint64_t *gv = git->second.verts;
        const bool hasA = gv[0] == a || gv[1] == a || gv[2] == a;
        const bool hasB = gv[0] == b || gv[1] == b || gv[2] == b;
        if (hasA && hasB) {
          affected.insert(gv[0]);
          affected.insert(gv[1]);
          affected.insert(gv[2]);
        }
      }
    }
  }

  bool vertex_position(std::uint64_t vid, float out[3]) const {
    auto it = vertex_pos_.find(vid);
    if (it != vertex_pos_.end() && it->second < mesh_.vert.size()) {
      const VertexType &v = mesh_.vert[it->second];
      out[0] = static_cast<float>(v.P()[0]);
      out[1] = static_cast<float>(v.P()[1]);
      out[2] = static_cast<float>(v.P()[2]);
      return true;
    }
    // Fallback: recover the position from any face incident to the vertex.
    auto sit = vertex_faces_.find(vid);
    if (sit != vertex_faces_.end()) {
      for (std::uint64_t fid : sit->second) {
        auto fit = face_pos_.find(fid);
        if (fit == face_pos_.end() || fit->second >= mesh_.face.size())
          continue;
        const FaceType &f = mesh_.face[fit->second];
        for (int j = 0; j < 3; ++j) {
          const VertexType *vp = f.cV(j);
          if (vp && id_at_vertex_ptr(vp) == vid) {
            out[0] = static_cast<float>(vp->P()[0]);
            out[1] = static_cast<float>(vp->P()[1]);
            out[2] = static_cast<float>(vp->P()[2]);
            return true;
          }
        }
      }
    }
    out[0] = out[1] = out[2] = 0.0f;
    return false;
  }

  // Recompute the fan partition of one source vertex and diff it against the
  // previously published fans.  Only local faces are touched.
  void recompute_vertex(std::uint64_t vid, std::vector<RenderVertexRecord> &upserts,
                        std::vector<RenderVertexRecord> &removes,
                        std::set<std::uint64_t> &visited) {
    auto sit = vertex_faces_.find(vid);
    const bool has_star = sit != vertex_faces_.end() && !sit->second.empty();

    std::vector<FanState> &old_fans = vertex_fans_[vid];

    if (!has_star) {
      for (const FanState &f : old_fans)
        removes.push_back(f.record);
      vertex_fans_.erase(vid);
      return;
    }

    std::vector<std::uint64_t> star(sit->second.begin(), sit->second.end());

    // Corner index of this vertex in every star face.
    std::vector<int> cidx(star.size(), -1);
    for (std::size_t i = 0; i < star.size(); ++i) {
      const std::uint64_t fid = star[i];
      auto fit = faces_.find(fid);
      auto pit = face_pos_.find(fid);
      if (fit == faces_.end() || pit == face_pos_.end() || pit->second >= mesh_.face.size()) {
        cidx[i] = -1;
        continue;
      }
      visited.insert(fid);
      cidx[i] = corner_of(fit->second.verts, vid);
    }

    // A fan component is a connected component of the corner adjacency graph:
    // two faces of the star are adjacent only when they genuinely share an
    // edge incident to this vertex, in opposite directions, and both endpoints
    // of that edge carry identical UV / texture / wedge-normal data on the two
    // sides.  Faces that merely carry equal values but meet nowhere (or meet
    // across a broken edge) therefore stay distinct.
    std::vector<std::vector<std::size_t>> adj(star.size());
    for (std::size_t i = 0; i < star.size(); ++i) {
      const int ci = cidx[i];
      if (ci < 0)
        continue;
      auto ffit = faces_.find(star[i]);
      auto fpit = face_pos_.find(star[i]);
      if (ffit == faces_.end() || fpit == face_pos_.end() ||
          fpit->second >= mesh_.face.size())
        continue;
      const std::uint64_t *fv = ffit->second.verts;
      const FaceType &f = mesh_.face[fpit->second];
      for (int e = 0; e < 3; ++e) {
        const std::uint64_t a = fv[e];
        const std::uint64_t b = fv[(e + 1) % 3];
        if (a != vid && b != vid)
          continue;
        const std::uint64_t w = (a == vid) ? b : a;
        const int fi = corner_of(fv, w);
        if (fi < 0)
          continue;
        const int fdir = direction(fv, ci, fi);
        if (fdir == 0)
          continue;
        for (std::size_t j = 0; j < star.size(); ++j) {
          if (j == i || cidx[j] < 0)
            continue;
          auto gfit = faces_.find(star[j]);
          auto gpit = face_pos_.find(star[j]);
          if (gfit == faces_.end() || gpit == face_pos_.end() ||
              gpit->second >= mesh_.face.size())
            continue;
          const std::uint64_t *gv = gfit->second.verts;
          const int gci = corner_of(gv, vid);
          const int gwi = corner_of(gv, w);
          if (gci < 0 || gwi < 0)
            continue;
          const int gdir = direction(gv, gci, gwi);
          if (gdir == 0 || gdir == fdir)
            continue; // same orientation: not the shared, opposite side
          const FaceType &g = mesh_.face[gpit->second];
          if (same_corner(corner_values(f, ci), corner_values(g, gci)) &&
              same_corner(corner_values(f, fi), corner_values(g, gwi)))
            adj[i].push_back(j);
        }
      }
    }

    // Connected components of the edge-adjacency graph.
    std::vector<int> comp(star.size(), -1);
    std::map<int, std::set<std::uint64_t>> components;
    int cid = 0;
    for (std::size_t i = 0; i < star.size(); ++i) {
      if (comp[i] >= 0)
        continue;
      std::vector<std::size_t> stack(1, i);
      comp[i] = cid;
      while (!stack.empty()) {
        std::size_t u = stack.back();
        stack.pop_back();
        components[cid].insert(star[u]);
        for (std::size_t v : adj[u])
          if (comp[v] < 0) {
            comp[v] = cid;
            stack.push_back(v);
          }
      }
      ++cid;
    }

    float pos3[3];
    vertex_position(vid, pos3);

    std::vector<char> used(old_fans.size(), 0);
    std::vector<FanState> new_fans;

    for (auto &kv : components) {
      const std::set<std::uint64_t> &members = kv.second;
      const std::uint64_t any = *members.begin();
      auto fit = faces_.find(any);
      auto pit = face_pos_.find(any);
      if (fit == faces_.end() || pit == face_pos_.end() || pit->second >= mesh_.face.size())
        continue;
      const FaceType &f = mesh_.face[pit->second];
      const int cj = corner_of(fit->second.verts, vid);
      if (cj < 0)
        continue;
      const CornerValues cv = corner_values(f, cj);

      RenderVertexRecord rec;
      rec.source_vertex_id = vid;
      rec.position[0] = pos3[0];
      rec.position[1] = pos3[1];
      rec.position[2] = pos3[2];
      rec.uv[0] = static_cast<float>(cv.uv0);
      rec.uv[1] = static_cast<float>(cv.uv1);
      rec.texture = static_cast<int>(cv.texture);
      rec.normal[0] = static_cast<float>(cv.n0);
      rec.normal[1] = static_cast<float>(cv.n1);
      rec.normal[2] = static_cast<float>(cv.n2);

      int matched = -1;
      for (std::size_t k = 0; k < old_fans.size(); ++k) {
        if (!used[k] && old_fans[k].members == members) {
          matched = static_cast<int>(k);
          break;
        }
      }
      if (matched >= 0) {
        used[matched] = 1;
        rec.slot = old_fans[matched].slot;
        if (!(rec == old_fans[matched].record))
          upserts.push_back(rec);
      } else {
        rec.slot = next_vertex_slot_++;
        upserts.push_back(rec);
      }
      FanState ns;
      ns.slot = rec.slot;
      ns.members = members;
      ns.record = rec;
      new_fans.push_back(std::move(ns));
    }

    for (std::size_t k = 0; k < old_fans.size(); ++k)
      if (!used[k])
        removes.push_back(old_fans[k].record);

    vertex_fans_[vid] = std::move(new_fans);
  }

  std::uint64_t fan_slot_for(std::uint64_t vid, std::uint64_t fid) const {
    auto it = vertex_fans_.find(vid);
    if (it == vertex_fans_.end())
      return 0;
    for (const FanState &f : it->second)
      if (f.members.count(fid))
        return f.slot;
    return 0;
  }

  void rebuild_triangle(std::uint64_t fid, std::vector<RenderTriangleRecord> &upserts,
                        std::vector<RenderTriangleRecord> &removes,
                        std::set<std::uint64_t> &visited) {
    auto fit = faces_.find(fid);
    if (fit == faces_.end())
      return;
    auto pit = face_pos_.find(fid);
    if (pit == face_pos_.end() || pit->second >= mesh_.face.size())
      return;
    visited.insert(fid);
    const FaceType &f = mesh_.face[pit->second];

    std::uint64_t verts[3] = {id_at_vertex_ptr(f.cV(0)), id_at_vertex_ptr(f.cV(1)),
                              id_at_vertex_ptr(f.cV(2))};

    RenderTriangleRecord rec;
    rec.slot = fit->second.slot;
    rec.source_face_id = fid;
    for (int j = 0; j < 3; ++j) {
      rec.v[j] = fan_slot_for(verts[j], fid);
      if (rec.v[j] == 0)
        throw std::logic_error("RenderSession: internal fan lookup failed");
    }
    rec.texture = static_cast<int>(f.cWT(0).N());

    if (!(rec == fit->second.record)) {
      upserts.push_back(rec);
      fit->second.record = rec;
    }
    (void)removes;
  }

  static void publish_arrays(RenderDelta &delta, std::vector<RenderVertexRecord> &vup,
                             std::vector<RenderVertexRecord> &vrem,
                             std::vector<RenderTriangleRecord> &tup,
                             std::vector<RenderTriangleRecord> &trem) {
    std::sort(vup.begin(), vup.end(), [](const RenderVertexRecord &a, const RenderVertexRecord &b) {
      if (a.source_vertex_id != b.source_vertex_id)
        return a.source_vertex_id < b.source_vertex_id;
      return a.slot < b.slot;
    });
    std::sort(vrem.begin(), vrem.end(), [](const RenderVertexRecord &a, const RenderVertexRecord &b) {
      if (a.source_vertex_id != b.source_vertex_id)
        return a.source_vertex_id < b.source_vertex_id;
      return a.slot < b.slot;
    });
    std::sort(tup.begin(), tup.end(), [](const RenderTriangleRecord &a, const RenderTriangleRecord &b) {
      if (a.source_face_id != b.source_face_id)
        return a.source_face_id < b.source_face_id;
      return a.slot < b.slot;
    });
    std::sort(trem.begin(), trem.end(), [](const RenderTriangleRecord &a, const RenderTriangleRecord &b) {
      if (a.source_face_id != b.source_face_id)
        return a.source_face_id < b.source_face_id;
      return a.slot < b.slot;
    });
    delta.vertices_upsert = std::move(vup);
    delta.vertices_remove = std::move(vrem);
    delta.triangles_upsert = std::move(tup);
    delta.triangles_remove = std::move(trem);
    // Defensive: duplicates must never reach a consumer.
    auto dedupe = [](auto &v) {
      v.erase(std::unique(v.begin(), v.end(),
                          [](const auto &a, const auto &b) {
                            return a.slot == b.slot;
                          }),
              v.end());
    };
    dedupe(delta.vertices_upsert);
    dedupe(delta.vertices_remove);
    dedupe(delta.triangles_upsert);
    dedupe(delta.triangles_remove);
  }

  inline static std::atomic<std::uint64_t> session_counter_{0};

  Mesh &mesh_;
  std::string vattr_name_;
  std::string fattr_name_;
  VertexAttr vattr_;
  FaceAttr fattr_;

  std::uint64_t next_vertex_id_ = 1;
  std::uint64_t next_face_id_ = 1;
  std::uint64_t next_vertex_slot_ = 1;
  std::uint64_t next_triangle_slot_ = 1;
  std::uint64_t version_ = 0;
  bool initialized_ = false;

  std::unordered_map<std::uint64_t, std::size_t> vertex_pos_;
  std::unordered_map<std::uint64_t, std::size_t> face_pos_;
  std::unordered_map<std::uint64_t, std::vector<FanState>> vertex_fans_;
  std::unordered_map<std::uint64_t, std::set<std::uint64_t>> vertex_faces_;
  std::unordered_map<std::uint64_t, FaceState> faces_;
  std::vector<RenderTriangleRecord> removed_triangles_;
  std::set<std::uint64_t> visited_;
  RenderDelta initial_delta_;
};

} // namespace tri
} // namespace vcg

#endif // VCG_RENDER_SESSION_H

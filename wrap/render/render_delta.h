/****************************************************************************
* RenderDelta - persistent render vertex/triangle mirror data structures.    *
*                                                                           *
* Part of the render session facility built on top of VCGlib.  Everything    *
* here is plain data: no Mesh is referenced, and every published object is   *
* immutable so deltas handed out earlier are never written through.          *
****************************************************************************/
#ifndef VCG_RENDER_DELTA_H
#define VCG_RENDER_DELTA_H

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <vector>

namespace vcg {
namespace tri {

/// One render-vertex record: a (source vertex, continuous corner fan) pair.
///
/// Several render vertices may share one source_vertex_id when UV / texture /
/// wedge-normal seams split the fan around that vertex; each split fan gets its
/// own render slot.
struct RenderVertexRecord {
  std::uint64_t slot = 0;              ///< render slot, >= 1, monotonic, never reused
  std::uint64_t source_vertex_id = 0;  ///< identity of the source vertex, >= 1
  float position[3] = {0.0f, 0.0f, 0.0f};
  float uv[2] = {0.0f, 0.0f};
  int texture = -1;                    ///< wedge texture index of this fan
  float normal[3] = {0.0f, 0.0f, 1.0f};

  bool operator==(const RenderVertexRecord &o) const;
  bool operator!=(const RenderVertexRecord &o) const { return !(*this == o); }
};

/// One render-triangle record.  Holds render slots, never source vertices.
struct RenderTriangleRecord {
  std::uint64_t slot = 0;              ///< triangle slot, >= 1, monotonic, never reused
  std::uint64_t source_face_id = 0;    ///< identity of the source face, >= 1
  std::uint64_t v[3] = {0, 0, 0};      ///< render slots of the three wedges
  int texture = -1;

  bool operator==(const RenderTriangleRecord &o) const;
  bool operator!=(const RenderTriangleRecord &o) const { return !(*this == o); }
};

/// A delta between two consecutive published versions of a render session.
///
/// `base_version` is the version the consumer must already hold; `version` is
/// the version produced after applying this delta.  Arrays are sorted by
/// source identity (ties broken by render slot), contain no duplicates and only
/// carry records whose content actually changed (or that were created/retired).
struct RenderDelta {
  std::uint64_t base_version = 0;
  std::uint64_t version = 0;

  std::vector<RenderVertexRecord> vertices_upsert;
  std::vector<RenderVertexRecord> vertices_remove;
  std::vector<RenderTriangleRecord> triangles_upsert;
  std::vector<RenderTriangleRecord> triangles_remove;

  RenderDelta() {}
  RenderDelta(std::uint64_t base, std::uint64_t ver) : base_version(base), version(ver) {}
};

/// A windowless mirror of the render data produced by a session.
///
/// It owns render records only and never references a mesh.  Deltas are applied
/// atomically: after a successful `apply` the mirror reflects exactly the
/// delta's version; a rejected delta leaves the previous mirror untouched.
class RenderMirror {
public:
  RenderMirror();

  /// Apply a delta to the mirror.  Validates version continuity, slot
  /// references and identity conflicts, then publishes in one shot.
  /// Throws std::invalid_argument and leaves the mirror unchanged on error.
  void apply(const RenderDelta &delta);

  std::uint64_t version() const;
  std::size_t vertex_count() const;
  std::size_t triangle_count() const;

  /// Readable live records, ordered by render slot.
  const std::map<std::uint64_t, RenderVertexRecord> &vertices() const { return vertices_; }
  const std::map<std::uint64_t, RenderTriangleRecord> &triangles() const { return triangles_; }

  const RenderVertexRecord *find_vertex(std::uint64_t slot) const;
  const RenderTriangleRecord *find_triangle(std::uint64_t slot) const;

private:
  std::uint64_t version_;
  std::map<std::uint64_t, RenderVertexRecord> vertices_;
  std::map<std::uint64_t, RenderTriangleRecord> triangles_;
  /// vertex slot -> triangle slots referencing it
  std::map<std::uint64_t, std::set<std::uint64_t>> slot_users_;
  /// source face identity -> triangle slot
  std::map<std::uint64_t, std::uint64_t> face_slot_;
};

} // namespace tri
} // namespace vcg

#endif // VCG_RENDER_DELTA_H

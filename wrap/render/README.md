# RenderSession / RenderDelta / RenderMirror

A windowless, persistent render view of a VCGlib triangle mesh.

The editor keeps the geometry on the source mesh.  Rendering needs a different
vertex layout: UV islands and hard wedge normals split a source vertex into
several render vertices, so a per-corner (wedge) pipeline had to copy every
attribute on every edit.  `RenderSession` keeps that render layout incrementally
and reports only the deltas that an edit actually changes.

```
wrap/render/render_session.h   vcg::tri::RenderSession<Mesh>, RenderEdit
wrap/render/render_delta.h/.cpp vcg::tri::RenderDelta, RenderMirror, records
```

Only C++17, the standard library and the bundled Eigen are required.

## Identities

* Each source vertex and face gets a `std::uint64_t` **identity**, stored in a
  dynamic per-vertex / per-face attribute created through
  `vcg::tri::Allocator`.  Identities start at 1 and are allocated monotonically;
  they are never reused.  Sessions over the same mesh use distinct attribute
  names, so their identities are independent.
* `source_vertex_id(container_index)` and `source_face_id(container_index)`
  return the identity stored for a source container slot (0 if the slot is
  deleted / has none).
* A **render slot** is likewise a `std::uint64_t` starting at 1, monotonic and
  never reused.  Several render slots may share one `source_vertex_id` when a
  seam splits the fan; the render slot is memoised as long as a fan keeps the
  same face-corner members.

## Render vertices (fans)

A render vertex is one connected component of the corner graph around a source
vertex.  Two face corners are adjacent only when:

1. the two faces genuinely share a source edge incident to the vertex, with
   **opposite orientation**, and
2. at **both** endpoints of that edge the two sides carry identical UV,
   texture index and wedge normal (compared component-wise; `+0 == -0`).

Components are then taken.  Two faces that merely carry equal values but do not
meet across such an edge are never welded.  A record stores the source vertex
identity, position, the fan's UV, texture index and wedge normal.

## Render triangles

One per source face.  A record stores the source face identity, three render
slots and the face's texture index.  The render slots are the fans containing
the corresponding corners.

## Notifying the session

All edits are committed through `RenderSession::update(const RenderEdit&)`,
which returns the `RenderDelta` for the next version.  `RenderEdit` fields:

| field              | meaning                                                        |
|--------------------|----------------------------------------------------------------|
| `vertex_slots`     | source container indices of every vertex created or changed    |
| `face_slots`       | source container indices of every face created or changed      |
| `removed_face_ids` | source face identities captured **before** deleting the faces  |

Rules:

* Duplicate entries are ignored.
* Every vertex created together with a new face must be listed in
  `vertex_slots`.
* Deleted faces must already be flagged deleted on the source mesh
  (`Allocator::DeleteFace`) and are reported by identity in
  `removed_face_ids`.
* A pure position change only needs the vertex in `vertex_slots`; the
  corresponding render records are updated and no triangle changes.
* Unreported changes are unsupported.

Invalid indices, non-finite data, and deleted / unknown identities throw
`std::invalid_argument`.  When that happens the session's caches, identity
allocation and version are left untouched: the caller should undo its own
source edits and retry.

`visited_face_ids()` reports the source face identities actually read by the
most recent `update()`, for tests that verify far-away components are not
touched.

## Deltas and the mirror

`RenderDelta` carries `base_version`, `version`, and four arrays:
`vertices_upsert`, `vertices_remove`, `triangles_upsert`, `triangles_remove`.
Arrays are sorted by source identity (ties by render slot), have no duplicates,
and contain only records that truly changed.  An empty edit still produces a
version bump with empty content.  Delivered deltas are value copies, so later
edits never write through them.

`RenderMirror::apply(const RenderDelta&)` validates version continuity, slot
references and identity conflicts, then publishes in one shot; on error it
throws `std::invalid_argument` and leaves the old mirror intact.  The mirror
holds render data only and never references a mesh.

## Compaction

All edits must be committed before compacting.  After
`Allocator::CompactEveryVector()`, call `rebind_after_compaction()`.  It performs
one scan to rebind the dynamic attributes and container indices; it does not
change the version, render slots, or any published content.

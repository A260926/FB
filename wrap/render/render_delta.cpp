/****************************************************************************
* RenderDelta / RenderMirror implementation.                                 *
****************************************************************************/
#include "render_delta.h"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <utility>

namespace vcg {
namespace tri {

namespace {

std::string id_text(std::uint64_t v) {
  return std::to_string(v);
}

bool all_finite(const float *v, int n) {
  for (int i = 0; i < n; ++i)
    // NaN fails the comparison; infinities exceed the float range.
    if (!(v[i] == v[i]) || v[i] > 3.402823466e38f || v[i] < -3.402823466e38f)
      return false;
  return true;
}

} // namespace

bool RenderVertexRecord::operator==(const RenderVertexRecord &o) const {
  if (slot != o.slot || source_vertex_id != o.source_vertex_id ||
      texture != o.texture)
    return false;
  for (int i = 0; i < 3; ++i)
    if (position[i] != o.position[i])
      return false;
  for (int i = 0; i < 2; ++i)
    if (uv[i] != o.uv[i])
      return false;
  for (int i = 0; i < 3; ++i)
    if (normal[i] != o.normal[i])
      return false;
  return true;
}

bool RenderTriangleRecord::operator==(const RenderTriangleRecord &o) const {
  if (slot != o.slot || source_face_id != o.source_face_id ||
      texture != o.texture)
    return false;
  for (int i = 0; i < 3; ++i)
    if (v[i] != o.v[i])
      return false;
  return true;
}

RenderMirror::RenderMirror() : version_(0) {}

std::uint64_t RenderMirror::version() const { return version_; }

std::size_t RenderMirror::vertex_count() const { return vertices_.size(); }

std::size_t RenderMirror::triangle_count() const { return triangles_.size(); }

const RenderVertexRecord *RenderMirror::find_vertex(std::uint64_t slot) const {
  auto it = vertices_.find(slot);
  return it == vertices_.end() ? nullptr : &it->second;
}

const RenderTriangleRecord *RenderMirror::find_triangle(std::uint64_t slot) const {
  auto it = triangles_.find(slot);
  return it == triangles_.end() ? nullptr : &it->second;
}

void RenderMirror::apply(const RenderDelta &delta) {
  if (delta.base_version != version_)
    throw std::invalid_argument(
        "RenderMirror::apply: version gap, mirror is at " + id_text(version_) +
        " but delta expects base " + id_text(delta.base_version));
  if (delta.version != delta.base_version + 1)
    throw std::invalid_argument(
        "RenderMirror::apply: delta version " + id_text(delta.version) +
        " does not follow base version " + id_text(delta.base_version));

  // ---- validate the removal sets -----------------------------------------
  std::set<std::uint64_t> tri_remove;
  for (const RenderTriangleRecord &r : delta.triangles_remove) {
    if (r.slot == 0)
      throw std::invalid_argument("RenderMirror::apply: zero triangle slot in removal");
    if (!tri_remove.insert(r.slot).second)
      throw std::invalid_argument("RenderMirror::apply: duplicate removed triangle slot " + id_text(r.slot));
    if (triangles_.find(r.slot) == triangles_.end())
      throw std::invalid_argument("RenderMirror::apply: removal of unknown triangle slot " + id_text(r.slot));
  }

  std::set<std::uint64_t> vert_remove;
  for (const RenderVertexRecord &r : delta.vertices_remove) {
    if (r.slot == 0)
      throw std::invalid_argument("RenderMirror::apply: zero vertex slot in removal");
    if (!vert_remove.insert(r.slot).second)
      throw std::invalid_argument("RenderMirror::apply: duplicate removed vertex slot " + id_text(r.slot));
    if (vertices_.find(r.slot) == vertices_.end())
      throw std::invalid_argument("RenderMirror::apply: removal of unknown vertex slot " + id_text(r.slot));
  }

  // ---- validate the upsert sets ------------------------------------------
  std::set<std::uint64_t> tri_upsert;
  std::set<std::uint64_t> batch_face_ids;
  for (const RenderTriangleRecord &r : delta.triangles_upsert) {
    if (r.slot == 0)
      throw std::invalid_argument("RenderMirror::apply: zero render triangle slot");
    if (!tri_upsert.insert(r.slot).second)
      throw std::invalid_argument("RenderMirror::apply: duplicate upsert triangle slot " + id_text(r.slot));
    if (tri_remove.count(r.slot))
      throw std::invalid_argument("RenderMirror::apply: triangle slot both removed and upserted: " + id_text(r.slot));
    if (r.source_face_id == 0)
      throw std::invalid_argument("RenderMirror::apply: zero source face identity");
    if (r.texture < 0)
      throw std::invalid_argument("RenderMirror::apply: negative triangle texture index");
    for (int i = 0; i < 3; ++i)
      if (r.v[i] == 0)
        throw std::invalid_argument("RenderMirror::apply: zero render slot referenced by triangle " + id_text(r.slot));
    if (!batch_face_ids.insert(r.source_face_id).second)
      throw std::invalid_argument("RenderMirror::apply: duplicate source face identity " + id_text(r.source_face_id));

    auto existing = triangles_.find(r.slot);
    if (existing != triangles_.end() &&
        existing->second.source_face_id != r.source_face_id)
      throw std::invalid_argument("RenderMirror::apply: render slot " + id_text(r.slot) + " changed source identity");
    auto mapped = face_slot_.find(r.source_face_id);
    if (mapped != face_slot_.end() && mapped->second != r.slot &&
        !tri_remove.count(mapped->second))
      throw std::invalid_argument("RenderMirror::apply: conflicting source face identity " + id_text(r.source_face_id));
  }

  std::set<std::uint64_t> vert_upsert;
  for (const RenderVertexRecord &r : delta.vertices_upsert) {
    if (r.slot == 0)
      throw std::invalid_argument("RenderMirror::apply: zero render vertex slot");
    if (!vert_upsert.insert(r.slot).second)
      throw std::invalid_argument("RenderMirror::apply: duplicate upsert vertex slot " + id_text(r.slot));
    if (vert_remove.count(r.slot))
      throw std::invalid_argument("RenderMirror::apply: vertex slot both removed and upserted: " + id_text(r.slot));
    if (r.source_vertex_id == 0)
      throw std::invalid_argument("RenderMirror::apply: zero source vertex identity");
    if (!all_finite(r.position, 3) || !all_finite(r.uv, 2) ||
        !all_finite(r.normal, 3))
      throw std::invalid_argument("RenderMirror::apply: non-finite vertex data");
    if (r.texture < 0)
      throw std::invalid_argument("RenderMirror::apply: negative vertex texture index");

    auto existing = vertices_.find(r.slot);
    if (existing != vertices_.end() &&
        existing->second.source_vertex_id != r.source_vertex_id)
      throw std::invalid_argument("RenderMirror::apply: render slot " + id_text(r.slot) + " changed source identity");
  }

  // ---- cross-checks against the surviving state --------------------------
  auto final_vertex_exists = [&](std::uint64_t slot) {
    if (vert_remove.count(slot))
      return false;
    if (vert_upsert.count(slot))
      return true;
    return vertices_.find(slot) != vertices_.end();
  };

  // A vertex slot cannot be retired while a surviving triangle uses it.
  for (std::uint64_t vslot : vert_remove) {
    auto users = slot_users_.find(vslot);
    if (users == slot_users_.end())
      continue;
    for (std::uint64_t tslot : users->second) {
      if (tri_remove.count(tslot))
        continue;
      auto up = std::find_if(delta.triangles_upsert.begin(),
                             delta.triangles_upsert.end(),
                             [&](const RenderTriangleRecord &r) { return r.slot == tslot; });
      if (up != delta.triangles_upsert.end()) {
        bool still = false;
        for (int i = 0; i < 3; ++i)
          if (up->v[i] == vslot)
            still = true;
        if (!still)
          continue;
      }
      throw std::invalid_argument("RenderMirror::apply: removal of vertex slot " +
                                  id_text(vslot) + " still referenced by triangle " + id_text(tslot));
    }
  }

  // Every triangle upsert must reference a live final vertex slot.
  for (const RenderTriangleRecord &r : delta.triangles_upsert)
    for (int i = 0; i < 3; ++i)
      if (!final_vertex_exists(r.v[i]))
        throw std::invalid_argument("RenderMirror::apply: dangling render slot " + id_text(r.v[i]) +
                                    " referenced by triangle " + id_text(r.slot));

  // Every surviving triangle must keep referencing live vertex slots.
  for (const auto &kv : triangles_) {
    if (tri_remove.count(kv.first) || tri_upsert.count(kv.first))
      continue;
    for (int i = 0; i < 3; ++i)
      if (!final_vertex_exists(kv.second.v[i]))
        throw std::invalid_argument("RenderMirror::apply: dangling render slot " + id_text(kv.second.v[i]) +
                                    " referenced by triangle " + id_text(kv.first));
  }

  // ---- publish -----------------------------------------------------------
  for (std::uint64_t tslot : tri_remove) {
    auto it = triangles_.find(tslot);
    for (int i = 0; i < 3; ++i) {
      auto u = slot_users_.find(it->second.v[i]);
      if (u != slot_users_.end()) {
        u->second.erase(tslot);
        if (u->second.empty())
          slot_users_.erase(u);
      }
    }
    face_slot_.erase(it->second.source_face_id);
    triangles_.erase(it);
  }

  for (const RenderTriangleRecord &r : delta.triangles_upsert) {
    auto existing = triangles_.find(r.slot);
    if (existing != triangles_.end()) {
      for (int i = 0; i < 3; ++i) {
        auto u = slot_users_.find(existing->second.v[i]);
        if (u != slot_users_.end()) {
          u->second.erase(r.slot);
          if (u->second.empty())
            slot_users_.erase(u);
        }
      }
      face_slot_.erase(existing->second.source_face_id);
    }
    triangles_[r.slot] = r;
    face_slot_[r.source_face_id] = r.slot;
    for (int i = 0; i < 3; ++i)
      slot_users_[r.v[i]].insert(r.slot);
  }

  for (std::uint64_t vslot : vert_remove) {
    vertices_.erase(vslot);
    slot_users_.erase(vslot);
  }

  for (const RenderVertexRecord &r : delta.vertices_upsert)
    vertices_[r.slot] = r;

  version_ = delta.version;
}

} // namespace tri
} // namespace vcg

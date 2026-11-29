// Regression tests for vcg::tri::RenderSession / RenderMirror.
//
// The session is checked against an independent, full per-corner rebuild of
// the fan graph after every edit.  Render slots are compared by identity and
// by the attributes they must carry, never by guessing the allocator order.
#include "task_support/mesh.hpp"
#include "task_support/check.h"
#include "wrap/render/render_session.h"
#include "wrap/render/render_delta.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

typedef RenderTestMesh Mesh;
typedef vcg::tri::RenderSession<Mesh> Session;
typedef vcg::tri::RenderMirror Mirror;
typedef vcg::tri::RenderDelta Delta;
typedef vcg::tri::RenderEdit Edit;

// Same components as task_support/mesh.hpp, but with single-precision
// coordinates.  The session must template over both scalar types.
class FloatVertex;
class FloatFace;
struct FloatTypes
    : vcg::UsedTypes<vcg::Use<FloatVertex>::AsVertexType,
                     vcg::Use<FloatFace>::AsFaceType> {};
class FloatVertex
    : public vcg::Vertex<FloatTypes, vcg::vertex::Coord3f,
                         vcg::vertex::Normal3f, vcg::vertex::BitFlags> {};
class FloatFace
    : public vcg::Face<FloatTypes, vcg::face::VertexRef, vcg::face::Normal3d,
                       vcg::face::WedgeNormal, vcg::face::WedgeTexCoord2f,
                       vcg::face::FFAdj, vcg::face::BitFlags> {};
class FloatMesh
    : public vcg::tri::TriMesh<std::vector<FloatVertex>, std::vector<FloatFace>> {};

namespace {

// ---------------------------------------------------------------- scene data

struct FaceSpec {
  std::array<int, 3> v;
  std::array<vcg::Point2f, 3> uv;
  std::array<vcg::Point3f, 3> wn;
  int tex;
};

struct Scene {
  std::vector<vcg::Point3d> P;
  std::vector<FaceSpec> F;
  /// Optional per-vertex deletion flag (compaction tests).
  std::vector<char> deletedV;
};

Scene make_quad() {
  Scene s;
  s.P = {{0, 0, 0}, {2, 0, 0}, {2, 1, 0}, {0, 1, 0}};
  FaceSpec f0;
  f0.v = {{0, 1, 2}};
  f0.uv = {{vcg::Point2f(0, 0), vcg::Point2f(2, 0), vcg::Point2f(2, 1)}};
  f0.wn = {{vcg::Point3f(0, 0, 1), vcg::Point3f(0, 0, 1), vcg::Point3f(0, 0, 1)}};
  f0.tex = 0;
  FaceSpec f1;
  f1.v = {{0, 2, 3}};
  f1.uv = {{vcg::Point2f(0, 0), vcg::Point2f(2, 1), vcg::Point2f(0, 1)}};
  f1.wn = f0.wn;
  f1.tex = 0;
  s.F = {f0, f1};
  return s;
}

// A closed 4-face fan around v0.  The v0-w2 edge (faces 0/1) and v0-w4 edge
// (faces 2/3) are broken, so the star splits into {face0,face3} and
// {face1,face2}.  Both components carry identical v0 UV/normal data, which must
// NOT be welded together.
Scene make_split_fan_same_values() {
  Scene s;
  s.P = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {-1, 0, 0}, {0, -1, 0}};
  // faces: (0,1,2),(0,2,3),(0,3,4),(0,4,1)
  const int idx[4][3] = {{0, 1, 2}, {0, 2, 3}, {0, 3, 4}, {0, 4, 1}};
  // Far-endpoint UVs: vertex 2 -> 20, 3 -> 30, 4 -> 40, 1 -> 10.  Face 1
  // (index 1) uses 21 at vertex 2 and face 2 (index 2) uses 41 at vertex 4,
  // breaking the v0-w2 and v0-w4 edges while leaving all v0 corners identical.
  for (int f = 0; f < 4; ++f) {
    FaceSpec fs;
    fs.tex = 0;
    for (int k = 0; k < 3; ++k) {
      fs.v[k] = idx[f][k];
      fs.wn[k] = vcg::Point3f(0, 0, 1);
      const int v = fs.v[k];
      float u = 0.0f;
      if (v == 1) u = 10.0f;
      if (v == 2) u = (f == 1 ? 21.0f : 20.0f);
      if (v == 3) u = 30.0f;
      if (v == 4) u = (f == 2 ? 41.0f : 40.0f);
      fs.uv[k] = vcg::Point2f(u, 0.0f);
    }
    s.F.push_back(fs);
  }
  return s;
}

// A 4x4 planar grid sharing all vertices; a stress mesh for local reads.
Scene make_grid(int nx, int ny) {
  Scene s;
  for (int j = 0; j <= ny; ++j)
    for (int i = 0; i <= nx; ++i)
      s.P.push_back(vcg::Point3d(i, j, 0));
  auto vid = [&](int i, int j) { return j * (nx + 1) + i; };
  for (int j = 0; j < ny; ++j) {
    for (int i = 0; i < nx; ++i) {
      int a = vid(i, j), b = vid(i + 1, j), c = vid(i + 1, j + 1), d = vid(i, j + 1);
      FaceSpec f0;
      f0.v = {{a, b, c}};
      f0.uv = {{vcg::Point2f(a, 0), vcg::Point2f(b, 0), vcg::Point2f(c, 0)}};
      f0.wn = {{vcg::Point3f(0, 0, 1), vcg::Point3f(0, 0, 1), vcg::Point3f(0, 0, 1)}};
      f0.tex = 0;
      FaceSpec f1;
      f1.v = {{a, c, d}};
      f1.uv = {{vcg::Point2f(a, 0), vcg::Point2f(c, 0), vcg::Point2f(d, 0)}};
      f1.wn = f0.wn;
      f1.tex = 0;
      s.F.push_back(f0);
      s.F.push_back(f1);
    }
  }
  return s;
}

void build_mesh(Mesh &m, const Scene &s) {
  using A = vcg::tri::Allocator<Mesh>;
  A::AddVertices(m, s.P.size());
  for (std::size_t i = 0; i < s.P.size(); ++i)
    m.vert[i].P() = s.P[i];
  A::AddFaces(m, s.F.size());
  for (std::size_t f = 0; f < s.F.size(); ++f) {
    const FaceSpec &spec = s.F[f];
    for (int k = 0; k < 3; ++k) {
      m.face[f].V(k) = &m.vert[spec.v[k]];
      m.face[f].WT(k) = vcg::TexCoord2<float>(spec.uv[k][0], spec.uv[k][1]);
      m.face[f].WT(k).N() = static_cast<short>(spec.tex);
      m.face[f].WN(k) = spec.wn[k];
    }
  }
}

// ------------------------------------------------------------- independent ref

struct RCorner {
  float uv[2];
  int tex;
  float n[3];
  bool operator==(const RCorner &o) const {
    return uv[0] == o.uv[0] && uv[1] == o.uv[1] && tex == o.tex &&
           n[0] == o.n[0] && n[1] == o.n[1] && n[2] == o.n[2];
  }
};

struct RFan {
  std::uint64_t vid;
  RCorner corner;
  float pos[3];
  std::set<std::size_t> faces;
};

struct RTri {
  std::uint64_t fid;
  std::uint64_t vid[3];
  RCorner corner[3];
  int tex;
};

struct Reference {
  std::vector<RFan> fans;
  std::vector<RTri> tris;
};

std::size_t vindex(const Mesh &m, const RenderTestVertex *v) {
  return static_cast<std::size_t>(v - &m.vert[0]);
}

RCorner corner_of(const Mesh & /*m*/, const RenderTestFace &f, int k) {
  RCorner c;
  c.uv[0] = f.cWT(k).P()[0];
  c.uv[1] = f.cWT(k).P()[1];
  c.tex = f.cWT(k).N();
  c.n[0] = f.cWN(k)[0];
  c.n[1] = f.cWN(k)[1];
  c.n[2] = f.cWN(k)[2];
  return c;
}

bool same_corner(const RCorner &a, const RCorner &b) {
  return a == b;
}

int corner_of_vid(const Mesh &m, const RenderTestFace &f, std::uint64_t vid,
                  const std::vector<std::uint64_t> &vidOf) {
  for (int k = 0; k < 3; ++k)
    if (vidOf[vindex(m, f.cV(k))] == vid)
      return k;
  return -1;
}

int dir_of(const RenderTestFace & /*f*/, int from, int to) {
  if ((from + 1) % 3 == to) return 1;
  if ((from + 2) % 3 == to) return 2;
  return 0;
}

Reference build_reference(const Mesh &m, const std::vector<std::uint64_t> &vidOf,
                          const std::vector<std::uint64_t> &fidOf) {
  Reference ref;

  // Live faces and per-vertex stars.
  std::vector<std::size_t> liveFaces;
  std::unordered_map<std::uint64_t, std::vector<std::size_t>> star;
  for (std::size_t fi = 0; fi < m.face.size(); ++fi) {
    if (m.face[fi].IsD())
      continue;
    liveFaces.push_back(fi);
    for (int k = 0; k < 3; ++k)
      star[vidOf[vindex(m, m.face[fi].cV(k))]].push_back(fi);
  }

  for (std::size_t vi = 0; vi < m.vert.size(); ++vi) {
    if (m.vert[vi].IsD())
      continue;
    const std::uint64_t vid = vidOf[vi];
    auto sit = star.find(vid);
    if (sit == star.end())
      continue;
    const std::vector<std::size_t> &faces = sit->second;
    const std::size_t n = faces.size();
    std::vector<int> parent(n);
    for (std::size_t i = 0; i < n; ++i) parent[i] = static_cast<int>(i);
    std::function<int(int)> find = [&](int x) {
      while (parent[x] != x) {
        parent[x] = parent[parent[x]];
        x = parent[x];
      }
      return x;
    };
    for (std::size_t i = 0; i < n; ++i) {
      const RenderTestFace &f = m.face[faces[i]];
      const int ci = corner_of_vid(m, f, vid, vidOf);
      if (ci < 0) continue;
      for (std::size_t j = i + 1; j < n; ++j) {
        const RenderTestFace &g = m.face[faces[j]];
        const int cj = corner_of_vid(m, g, vid, vidOf);
        if (cj < 0) continue;
        // Look for a shared edge incident to vid, oppositely oriented, with
        // identical data at both endpoints.
        bool joined = false;
        for (int e = 0; e < 3 && !joined; ++e) {
          const std::uint64_t a = vidOf[vindex(m, f.cV(e))];
          const std::uint64_t b = vidOf[vindex(m, f.cV((e + 1) % 3))];
          if (a != vid && b != vid) continue;
          const std::uint64_t w = (a == vid) ? b : a;
          const int fi = corner_of_vid(m, f, w, vidOf);
          if (fi < 0) continue;
          const int gi = corner_of_vid(m, g, w, vidOf);
          if (gi < 0) continue;
          const int gf = corner_of_vid(m, g, vid, vidOf);
          if (gf < 0) continue;
          const int fd = dir_of(f, ci, fi);
          const int gd = dir_of(g, gf, gi);
          if (fd == 0 || gd == 0 || fd == gd) continue;
          if (same_corner(corner_of(m, f, ci), corner_of(m, g, gf)) &&
              same_corner(corner_of(m, f, fi), corner_of(m, g, gi))) {
            joined = true;
          }
        }
        if (joined) {
          int ri = find(static_cast<int>(i));
          int rj = find(static_cast<int>(j));
          if (ri != rj) parent[rj] = ri;
        }
      }
    }
    std::map<int, std::set<std::size_t>> comps;
    for (std::size_t i = 0; i < n; ++i)
      comps[find(static_cast<int>(i))].insert(faces[i]);
    for (auto &kv : comps) {
      RFan fan;
      fan.vid = vid;
      fan.faces = kv.second;
      std::size_t anyFace = *kv.second.begin();
      const RenderTestFace &f = m.face[anyFace];
      const int ci = corner_of_vid(m, f, vid, vidOf);
      fan.corner = corner_of(m, f, ci);
      const RenderTestVertex &vv = m.vert[vi];
      fan.pos[0] = static_cast<float>(vv.P()[0]);
      fan.pos[1] = static_cast<float>(vv.P()[1]);
      fan.pos[2] = static_cast<float>(vv.P()[2]);
      ref.fans.push_back(fan);
    }
  }

  for (std::size_t fi : liveFaces) {
    const RenderTestFace &f = m.face[fi];
    RTri t;
    t.fid = fidOf[fi];
    t.tex = f.cWT(0).N();
    for (int k = 0; k < 3; ++k) {
      t.vid[k] = vidOf[vindex(m, f.cV(k))];
      t.corner[k] = corner_of(m, f, k);
    }
    ref.tris.push_back(t);
  }

  return ref;
}

std::vector<std::uint64_t> vertex_ids(const Mesh &m, Session &s) {
  std::vector<std::uint64_t> v(m.vert.size(), 0);
  for (std::size_t i = 0; i < m.vert.size(); ++i)
    if (!m.vert[i].IsD())
      v[i] = s.source_vertex_id(i);
  return v;
}

std::vector<std::uint64_t> face_ids(const Mesh &m, Session &s) {
  std::vector<std::uint64_t> v(m.face.size(), 0);
  for (std::size_t i = 0; i < m.face.size(); ++i)
    if (!m.face[i].IsD())
      v[i] = s.source_face_id(i);
  return v;
}

bool corner_matches(const Mirror &mir, std::uint64_t slot, std::uint64_t vid,
                    const RCorner &c, const float pos[3]) {
  const vcg::tri::RenderVertexRecord *r = mir.find_vertex(slot);
  if (!r) return false;
  if (r->source_vertex_id != vid) return false;
  if (r->uv[0] != c.uv[0] || r->uv[1] != c.uv[1]) return false;
  if (r->texture != c.tex) return false;
  for (int i = 0; i < 3; ++i)
    if (r->normal[i] != c.n[i]) return false;
  for (int i = 0; i < 3; ++i)
    if (r->position[i] != pos[i]) return false;
  return true;
}

// Full comparison of a mirror against the independent rebuild.
bool mirror_matches(const Mirror &mir, const Mesh &m, Session &s,
                    std::string *why = nullptr) {
  const std::vector<std::uint64_t> vidOf = vertex_ids(m, s);
  const std::vector<std::uint64_t> fidOf = face_ids(m, s);
  Reference ref = build_reference(m, vidOf, fidOf);

  std::size_t liveFaces = 0;
  for (std::size_t i = 0; i < m.face.size(); ++i)
    if (!m.face[i].IsD()) ++liveFaces;

  if (mir.triangle_count() != liveFaces) {
    if (why) *why = "triangle count mismatch";
    return false;
  }

  // Vertices: each reference fan must be present exactly once with the right
  // attributes, allowing identical twins (same-values split fans).
  std::vector<char> usedFan(ref.fans.size(), 0);
  if (mir.vertex_count() != ref.fans.size()) {
    if (why) *why = "vertex count mismatch";
    return false;
  }
  for (const auto &kv : mir.vertices()) {
    const vcg::tri::RenderVertexRecord &r = kv.second;
    bool matched = false;
    for (std::size_t i = 0; i < ref.fans.size(); ++i) {
      if (usedFan[i]) continue;
      const RFan &fan = ref.fans[i];
      if (fan.vid != r.source_vertex_id) continue;
      if (fan.corner.uv[0] != r.uv[0] || fan.corner.uv[1] != r.uv[1]) continue;
      if (fan.corner.tex != r.texture) continue;
      bool normEq = true;
      for (int k = 0; k < 3; ++k)
        if (fan.corner.n[k] != r.normal[k]) normEq = false;
      bool posEq = true;
      for (int k = 0; k < 3; ++k)
        if (fan.pos[k] != r.position[k]) posEq = false;
      if (!normEq || !posEq) continue;
      usedFan[i] = 1;
      matched = true;
      break;
    }
    if (!matched) {
      if (why) *why = "unexpected/mismatched render vertex";
      return false;
    }
  }

  // Triangles: identity, texture and per-corner slot references.
  std::map<std::uint64_t, const RTri *> triByFid;
  for (const RTri &t : ref.tris) triByFid[t.fid] = &t;
  std::vector<char> usedTri(ref.tris.size(), 0);
  for (const auto &kv : mir.triangles()) {
    const vcg::tri::RenderTriangleRecord &r = kv.second;
    auto it = triByFid.find(r.source_face_id);
    if (it == triByFid.end()) {
      if (why) *why = "unknown triangle identity";
      return false;
    }
    const RTri &t = *it->second;
    if (r.texture != t.tex) {
      if (why) *why = "triangle texture mismatch";
      return false;
    }
    for (int k = 0; k < 3; ++k) {
      if (!corner_matches(mir, r.v[k], t.vid[k], t.corner[k],
                          mir.find_vertex(r.v[k])->position)) {
        if (why) *why = "triangle corner mismatch";
        return false;
      }
    }
    // Mark one reference triangle consumed.
    for (std::size_t i = 0; i < ref.tris.size(); ++i)
      if (&ref.tris[i] == &t) usedTri[i] = 1;
  }
  (void)usedFan;
  (void)usedTri;
  return true;
}

// ------------------------------------------------------------------- editing

std::size_t add_vertex(Mesh &m, const vcg::Point3d &p) {
  using A = vcg::tri::Allocator<Mesh>;
  A::AddVertices(m, 1);
  const std::size_t idx = m.vert.size() - 1;
  m.vert[idx].P() = p;
  return idx;
}

std::size_t add_face(Mesh &m, int a, int b, int c, vcg::Point2f uva, vcg::Point2f uvb,
                     vcg::Point2f uvc, int tex, vcg::Point3f wn) {
  using A = vcg::tri::Allocator<Mesh>;
  A::AddFaces(m, 1);
  const std::size_t idx = m.face.size() - 1;
  RenderTestFace &f = m.face[idx];
  f.V(0) = &m.vert[a];
  f.V(1) = &m.vert[b];
  f.V(2) = &m.vert[c];
  f.WT(0) = vcg::TexCoord2<float>(uva[0], uva[1]);
  f.WT(1) = vcg::TexCoord2<float>(uvb[0], uvb[1]);
  f.WT(2) = vcg::TexCoord2<float>(uvc[0], uvc[1]);
  for (int k = 0; k < 3; ++k) {
    f.WT(k).N() = static_cast<short>(tex);
    f.WN(k) = wn;
  }
  return idx;
}

std::uint64_t delete_face(Mesh &m, Session &s, std::size_t idx) {
  const std::uint64_t id = s.source_face_id(idx);
  vcg::tri::Allocator<Mesh>::DeleteFace(m, m.face[idx]);
  return id;
}

bool apply_ok(Mirror &mir, const Delta &d) {
  try {
    mir.apply(d);
    return true;
  } catch (const std::invalid_argument &) {
    return false;
  }
}

bool apply_throws(Mirror &mir, const Delta &d) {
  try {
    mir.apply(d);
  } catch (const std::invalid_argument &) {
    return true;
  }
  return false;
}

bool update_throws(Session &s, const Edit &e) {
  try {
    (void)s.update(e);
  } catch (const std::invalid_argument &) {
    return true;
  }
  return false;
}

// ============================================================== fans group

int fan_quad_initial() {
  Mesh m;
  build_mesh(m, make_quad());
  Session s(m);
  Delta d = s.initial();
  TASK_CHECK(d.base_version == 0);
  TASK_CHECK(d.version == 1);
  TASK_CHECK(d.vertices_upsert.size() == 4);
  TASK_CHECK(d.triangles_upsert.size() == 2);
  Mirror mir;
  TASK_CHECK(apply_ok(mir, d));
  TASK_CHECK(mir.vertex_count() == 4);
  TASK_CHECK(mir.triangle_count() == 2);
  std::string why;
  TASK_CHECK(mirror_matches(mir, m, s, &why));
  // Ids and slots start at 1, monotonic.
  for (const auto &kv : mir.vertices()) TASK_CHECK(kv.first >= 1);
  for (const auto &kv : mir.triangles()) TASK_CHECK(kv.first >= 1);
  return 0;
}

int fan_split_identical_values() {
  Mesh m;
  build_mesh(m, make_split_fan_same_values());
  Session s(m);
  Delta d = s.initial();
  Mirror mir;
  TASK_CHECK(apply_ok(mir, d));
  // Vertex 0 has two fan components that carry identical data.
  std::size_t fansOfV0 = 0;
  for (const auto &kv : mir.vertices())
    if (kv.second.source_vertex_id == s.source_vertex_id(0)) ++fansOfV0;
  TASK_CHECK(fansOfV0 == 2);
  TASK_CHECK(mirror_matches(mir, m, s));
  return 0;
}

int fan_edge_one_endpoint_seam() {
  Mesh m;
  build_mesh(m, make_quad());
  Session s(m);
  Mirror mir;
  TASK_CHECK(apply_ok(mir, s.initial()));

  // Break only the far endpoint (vertex 2) of the shared edge on face 1.
  m.face[1].WT(1).P() = vcg::Point2f(9.0f, 9.0f);
  Edit e;
  e.face_slots = {1};
  Delta d = s.update(e);
  TASK_CHECK(apply_ok(mir, d));
  TASK_CHECK(mirror_matches(mir, m, s));

  // Both endpoints of the shared edge must now have two fans.
  std::size_t fansV0 = 0, fansV2 = 0;
  for (const auto &kv : mir.vertices()) {
    if (kv.second.source_vertex_id == s.source_vertex_id(0)) ++fansV0;
    if (kv.second.source_vertex_id == s.source_vertex_id(2)) ++fansV2;
  }
  TASK_CHECK(fansV0 == 2);
  TASK_CHECK(fansV2 == 2);
  // Vertex 1 (not on the shared edge) stays a single fan.
  std::size_t fansV1 = 0;
  for (const auto &kv : mir.vertices())
    if (kv.second.source_vertex_id == s.source_vertex_id(1)) ++fansV1;
  TASK_CHECK(fansV1 == 1);
  return 0;
}

int fan_hard_normals() {
  Scene sc = make_quad();
  // The two quad faces already share identical UVs along the shared edge, so a
  // different wedge normal on face 1 must be what splits the fan.
  sc.F[1].wn[0] = vcg::Point3f(0, 1, 0);
  sc.F[1].wn[1] = vcg::Point3f(0, 1, 0);
  sc.F[1].wn[2] = vcg::Point3f(0, 1, 0);
  Mesh m;
  build_mesh(m, sc);
  Session s(m);
  Mirror mir;
  TASK_CHECK(apply_ok(mir, s.initial()));
  TASK_CHECK(mirror_matches(mir, m, s));
  // Hard normals split the fan at both endpoints of the shared edge.
  std::size_t fs0 = 0, fs2 = 0;
  for (const auto &kv : mir.vertices()) {
    if (kv.second.source_vertex_id == s.source_vertex_id(0)) ++fs0;
    if (kv.second.source_vertex_id == s.source_vertex_id(2)) ++fs2;
  }
  TASK_CHECK(fs0 == 2);
  TASK_CHECK(fs2 == 2);
  return 0;
}

int fan_texture_seam() {
  Scene sc = make_quad();
  sc.F[1].tex = 3;
  Mesh m;
  build_mesh(m, sc);
  Session s(m);
  Mirror mir;
  TASK_CHECK(apply_ok(mir, s.initial()));
  TASK_CHECK(mirror_matches(mir, m, s));
  std::size_t fs0 = 0;
  for (const auto &kv : mir.vertices())
    if (kv.second.source_vertex_id == s.source_vertex_id(0)) ++fs0;
  TASK_CHECK(fs0 == 2);
  return 0;
}

int fan_float_coordinates() {
  FloatMesh m;
  using A = vcg::tri::Allocator<FloatMesh>;
  A::AddVertices(m, 4);
  A::AddFaces(m, 2);
  const float P[4][3] = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}};
  for (int i = 0; i < 4; ++i)
    m.vert[i].P() = vcg::Point3f(P[i][0], P[i][1], P[i][2]);
  const int idx[2][3] = {{0, 1, 2}, {0, 2, 3}};
  for (int f = 0; f < 2; ++f)
    for (int k = 0; k < 3; ++k) {
      m.face[f].V(k) = &m.vert[idx[f][k]];
      m.face[f].WT(k) = vcg::TexCoord2<float>(P[idx[f][k]][0], P[idx[f][k]][1]);
      m.face[f].WT(k).N() = 0;
      m.face[f].WN(k) = vcg::Point3f(0, 0, 1);
    }

  vcg::tri::RenderSession<FloatMesh> s(m);
  Mirror mir;
  TASK_CHECK(apply_ok(mir, s.initial()));
  TASK_CHECK(mir.vertex_count() == 4);
  TASK_CHECK(mir.triangle_count() == 2);
  // Positions were read from the float coordinate type without loss.
  const auto *v2 = mir.find_vertex(3);
  TASK_CHECK(v2 != nullptr);
  if (v2) TASK_CHECK(v2->position[0] == 1.0f && v2->position[1] == 1.0f);

  // Edit and continue.
  m.vert[2].P() = vcg::Point3f(2.5f, 1.5f, 0.0f);
  vcg::tri::RenderEdit e;
  e.vertex_slots = {2};
  TASK_CHECK(apply_ok(mir, s.update(e)));
  TASK_CHECK(mir.vertex_count() == 4);
  return 0;
}

// ============================================================= edits group

int edit_seam_open_close() {
  Mesh m;
  build_mesh(m, make_quad());
  Session s(m);
  Mirror mir;
  TASK_CHECK(apply_ok(mir, s.initial()));
  TASK_CHECK(mirror_matches(mir, m, s));

  const std::size_t v0 = 0;
  const std::uint64_t fan0 = s.source_vertex_id(v0);

  // Open the seam at vertex 2 on face 1.
  m.face[1].WT(1).P() = vcg::Point2f(7.0f, 7.0f);
  Edit open;
  open.face_slots = {1};
  Delta dOpen = s.update(open);
  TASK_CHECK(apply_ok(mir, dOpen));
  TASK_CHECK(mirror_matches(mir, m, s));
  std::size_t fs0 = 0;
  for (const auto &kv : mir.vertices())
    if (kv.second.source_vertex_id == fan0) ++fs0;
  TASK_CHECK(fs0 == 2);

  // Close it again: both sides carry the same UV once more.
  m.face[1].WT(1).P() = vcg::Point2f(2.0f, 1.0f);
  Edit close;
  close.face_slots = {1};
  Delta dClose = s.update(close);
  TASK_CHECK(apply_ok(mir, dClose));
  TASK_CHECK(mirror_matches(mir, m, s));
  fs0 = 0;
  for (const auto &kv : mir.vertices())
    if (kv.second.source_vertex_id == fan0) ++fs0;
  TASK_CHECK(fs0 == 1);
  TASK_CHECK(mir.vertex_count() == 4);
  TASK_CHECK(mir.triangle_count() == 2);
  return 0;
}

int edit_pure_position_is_local_record() {
  Mesh m;
  build_mesh(m, make_quad());
  Session s(m);
  Mirror mir;
  TASK_CHECK(apply_ok(mir, s.initial()));

  m.vert[1].P() = vcg::Point3d(5, -1, 2);
  Edit e;
  e.vertex_slots = {1};
  Delta d = s.update(e);
  TASK_CHECK(d.vertices_upsert.size() == 1);
  TASK_CHECK(d.vertices_remove.size() == 0);
  TASK_CHECK(d.triangles_upsert.size() == 0);
  TASK_CHECK(d.triangles_remove.size() == 0);
  TASK_CHECK(apply_ok(mir, d));
  TASK_CHECK(mirror_matches(mir, m, s));
  // Only the faces of vertex 1 are read.
  TASK_CHECK(s.visited_face_ids().size() == 1);
  return 0;
}

int edit_add_face_and_vertices() {
  Mesh m;
  build_mesh(m, make_quad());
  Session s(m);
  Mirror mir;
  TASK_CHECK(apply_ok(mir, s.initial()));

  // Add two new vertices and two faces extending the fan around vertex 2 (one
  // of the existing quad corners), then a brand-new patch off vertex 3.
  const std::size_t a = add_vertex(m, vcg::Point3d(3, 0, 0));
  const std::size_t b = add_vertex(m, vcg::Point3d(3, 1, 0));
  Edit e;
  e.vertex_slots = {a, b};
  const std::size_t f2 = add_face(m, 2, a, b, vcg::Point2f(2, 1), vcg::Point2f(3, 0),
                                  vcg::Point2f(3, 1), 0, vcg::Point3f(0, 0, 1));
  e.face_slots = {f2};
  Delta d = s.update(e);
  TASK_CHECK(apply_ok(mir, d));
  TASK_CHECK(mirror_matches(mir, m, s));
  TASK_CHECK(mir.triangle_count() == 3);

  // Duplicated entries are harmless.
  Edit dup;
  dup.vertex_slots = {a, a, b};
  dup.face_slots = {f2, f2};
  Delta dDup = s.update(dup);
  TASK_CHECK(apply_ok(mir, dDup));
  TASK_CHECK(mirror_matches(mir, m, s));
  TASK_CHECK(dDup.version == 3);
  return 0;
}

int edit_delete_face() {
  Mesh m;
  build_mesh(m, make_quad());
  Session s(m);
  Mirror mir;
  TASK_CHECK(apply_ok(mir, s.initial()));

  const std::uint64_t id = delete_face(m, s, 0);
  Edit e;
  e.removed_face_ids = {id};
  Delta d = s.update(e);
  TASK_CHECK(d.triangles_remove.size() == 1);
  TASK_CHECK(apply_ok(mir, d));
  TASK_CHECK(mirror_matches(mir, m, s));
  TASK_CHECK(mir.triangle_count() == 1);
  // Deleting an already-deleted face is rejected.
  Edit again;
  again.removed_face_ids = {id};
  const std::uint64_t before = s.version();
  TASK_CHECK(update_throws(s, again));
  TASK_CHECK(s.version() == before);
  return 0;
}

int edit_forced_expansion() {
  Mesh m;
  build_mesh(m, make_quad());
  Session s(m);
  Mirror mir;
  TASK_CHECK(apply_ok(mir, s.initial()));

  // Force lots of vector growth, committing in batches.  Each batch builds a
  // fresh fan of 32 faces around one hub vertex.
  for (int batch = 0; batch < 12; ++batch) {
    Edit e;
    const std::size_t base = m.vert.size();
    for (int k = 0; k < 33; ++k) {
      const std::size_t idx = add_vertex(m, vcg::Point3d(base + k, batch, 0));
      e.vertex_slots.push_back(idx);
    }
    for (int k = 0; k < 32; ++k) {
      const std::size_t idx = add_face(
          m, static_cast<int>(base + k), static_cast<int>(base + ((k + 1) % 32)),
          static_cast<int>(base + 32), vcg::Point2f(0, 0),
          vcg::Point2f(1, 0), vcg::Point2f(1, 1), 0, vcg::Point3f(0, 0, 1));
      e.face_slots.push_back(idx);
    }
    Delta d = s.update(e);
    TASK_CHECK(apply_ok(mir, d));
  }
  std::string why;
  TASK_CHECK(mirror_matches(mir, m, s, &why));
  return 0;
}

int edit_compaction_rebind() {
  Mesh m;
  build_mesh(m, make_quad());
  Session s(m);
  Mirror mir;
  TASK_CHECK(apply_ok(mir, s.initial()));

  const std::uint64_t id0 = delete_face(m, s, 0);
  Edit e;
  e.removed_face_ids = {id0};
  TASK_CHECK(apply_ok(mir, s.update(e)));
  TASK_CHECK(mirror_matches(mir, m, s));

  const std::uint64_t versionBefore = s.version();
  const std::size_t vcount = mir.vertex_count();
  const std::uint64_t sourceId0 = s.source_vertex_id(0);

  vcg::tri::Allocator<Mesh>::CompactEveryVector(m);
  s.rebind_after_compaction();

  TASK_CHECK(s.version() == versionBefore);
  TASK_CHECK(mir.vertex_count() == vcount);
  TASK_CHECK(mir.triangle_count() == 1);
  TASK_CHECK(mirror_matches(mir, m, s));

  // The remaining face now lives at index 0; continue editing after compaction.
  TASK_CHECK(!m.face[0].IsD());
  m.vert[0].P() = vcg::Point3d(0.5, 0.5, 0);
  Edit move;
  move.vertex_slots = {0};
  Delta d = s.update(move);
  TASK_CHECK(apply_ok(mir, d));
  TASK_CHECK(mirror_matches(mir, m, s));
  TASK_CHECK(s.source_vertex_id(0) == sourceId0);
  return 0;
}

int edit_two_sessions_interleaved() {
  Mesh m;
  build_mesh(m, make_quad());
  Session a(m);
  Session b(m);
  Mirror ma, mb;
  TASK_CHECK(apply_ok(ma, a.initial()));
  TASK_CHECK(apply_ok(mb, b.initial()));
  TASK_CHECK(mirror_matches(ma, m, a));
  TASK_CHECK(mirror_matches(mb, m, b));

  for (int step = 0; step < 4; ++step) {
    m.vert[step % 4].P() = vcg::Point3d(step, step * 2, step * 3);
    Edit e;
    e.vertex_slots = {static_cast<std::size_t>(step % 4)};
    TASK_CHECK(apply_ok(ma, a.update(e)));
    TASK_CHECK(apply_ok(mb, b.update(e)));
    TASK_CHECK(mirror_matches(ma, m, a));
    TASK_CHECK(mirror_matches(mb, m, b));
  }
  // The two sessions assign independent identities but must agree structurally.
  TASK_CHECK(ma.vertex_count() == mb.vertex_count());
  TASK_CHECK(ma.triangle_count() == mb.triangle_count());
  return 0;
}

int edit_bad_input_then_retry() {
  Mesh m;
  build_mesh(m, make_quad());
  Session s(m);
  Mirror mir;
  TASK_CHECK(apply_ok(mir, s.initial()));
  const std::uint64_t v0 = s.version();

  // Out-of-range indices.
  {
    Edit e;
    e.vertex_slots = {9999};
    TASK_CHECK(update_throws(s, e));
    Edit f;
    f.face_slots = {m.face.size() + 5};
    TASK_CHECK(update_throws(s, f));
    Edit r;
    r.removed_face_ids = {123456};
    TASK_CHECK(update_throws(s, r));
  }
  // Deleted face reported as present.
  {
    const std::uint64_t id = delete_face(m, s, 1);
    Edit e;
    e.face_slots = {1};
    TASK_CHECK(update_throws(s, e));
    // Restore is the caller's job; report it as removed instead.
    Edit ok;
    ok.removed_face_ids = {id};
    Delta d = s.update(ok);
    TASK_CHECK(apply_ok(mir, d));
    TASK_CHECK(mirror_matches(mir, m, s));
  }
  // Non-finite position.
  {
    m.vert[0].P() = vcg::Point3d(std::nan(""), 0, 0);
    Edit e;
    e.vertex_slots = {0};
    const std::uint64_t before = s.version();
    TASK_CHECK(update_throws(s, e));
    TASK_CHECK(s.version() == before);
    m.vert[0].P() = vcg::Point3d(0, 0, 0);
  }
  // Non-finite UV.
  {
    Edit e;
    e.face_slots = {0};
    const float saved = m.face[0].WT(0).P()[0];
    m.face[0].WT(0).P()[0] = std::nanf("");
    TASK_CHECK(update_throws(s, e));
    m.face[0].WT(0).P()[0] = saved;
  }
  // Non-unit wedge normal.
  {
    Edit e;
    e.face_slots = {0};
    const vcg::Point3f saved = m.face[0].WN(0);
    m.face[0].WN(0) = vcg::Point3f(0, 0, 2);
    TASK_CHECK(update_throws(s, e));
    m.face[0].WN(0) = saved;
  }
  // Negative / inconsistent texture on a face.
  {
    Edit e;
    e.face_slots = {0};
    m.face[0].WT(2).N() = -1;
    TASK_CHECK(update_throws(s, e));
    m.face[0].WT(2).N() = 0;
    m.face[0].WT(1).N() = 2;
    TASK_CHECK(update_throws(s, e));
    m.face[0].WT(1).N() = 0;
  }

  // The session is intact and still at the same version.
  TASK_CHECK(s.version() == v0 + 1);
  Delta clean = s.update(Edit());
  TASK_CHECK(clean.version == s.version());
  TASK_CHECK(apply_ok(mir, clean));
  TASK_CHECK(mirror_matches(mir, m, s));

  // A caller-side source edit that was rejected can be undone and retried.
  m.vert[2].P() = vcg::Point3d(std::nan(""), 0, 0);
  {
    Edit e;
    e.vertex_slots = {2};
    TASK_CHECK(update_throws(s, e));
  }
  m.vert[2].P() = vcg::Point3d(2, 1.5, 0);
  {
    Edit e;
    e.vertex_slots = {2};
    Delta d = s.update(e);
    TASK_CHECK(apply_ok(mir, d));
    TASK_CHECK(mirror_matches(mir, m, s));
  }
  return 0;
}

// ============================================================ replay group

int replay_sequence_matches_full_rebuild() {
  Mesh m;
  build_mesh(m, make_quad());
  Session s(m);
  Mirror mir;
  TASK_CHECK(apply_ok(mir, s.initial()));
  TASK_CHECK(mirror_matches(mir, m, s));

  // Frame 1: seam open.
  m.face[1].WT(1).P() = vcg::Point2f(6.0f, 6.0f);
  {
    Edit e;
    e.face_slots = {1};
    TASK_CHECK(apply_ok(mir, s.update(e)));
    TASK_CHECK(mirror_matches(mir, m, s));
  }
  // Frame 2: add a face sharing an edge with face 0.
  std::size_t nv = add_vertex(m, vcg::Point3d(1, -1, 0));
  std::size_t nf = add_face(m, 1, 0, static_cast<int>(nv), vcg::Point2f(2, 0),
                            vcg::Point2f(0, 0), vcg::Point2f(1, -1), 0,
                            vcg::Point3f(0, 0, 1));
  {
    Edit e;
    e.vertex_slots = {nv};
    e.face_slots = {nf};
    TASK_CHECK(apply_ok(mir, s.update(e)));
    TASK_CHECK(mirror_matches(mir, m, s));
  }
  // Frame 3: position change.
  m.vert[3].P() = vcg::Point3d(-1, 2, 1);
  {
    Edit e;
    e.vertex_slots = {3};
    TASK_CHECK(apply_ok(mir, s.update(e)));
    TASK_CHECK(mirror_matches(mir, m, s));
  }
  // Frame 4: delete the original second face.
  const std::uint64_t id = delete_face(m, s, 1);
  {
    Edit e;
    e.removed_face_ids = {id};
    TASK_CHECK(apply_ok(mir, s.update(e)));
    TASK_CHECK(mirror_matches(mir, m, s));
  }
  // Frame 5: empty edit still bumps the version with empty content.
  {
    Delta d = s.update(Edit());
    TASK_CHECK(d.base_version + 1 == d.version);
    TASK_CHECK(d.vertices_upsert.empty());
    TASK_CHECK(d.vertices_remove.empty());
    TASK_CHECK(d.triangles_upsert.empty());
    TASK_CHECK(d.triangles_remove.empty());
    TASK_CHECK(apply_ok(mir, d));
    TASK_CHECK(mirror_matches(mir, m, s));
  }
  return 0;
}

int replay_rejects_stale_and_bad() {
  Mesh m;
  build_mesh(m, make_quad());
  Session s(m);
  Mirror mir;
  TASK_CHECK(apply_ok(mir, s.initial()));
  TASK_CHECK(mir.version() == 1);

  // Re-applying the same initial delta is stale.
  TASK_CHECK(apply_throws(mir, s.initial()));
  // A delta that skips a version is rejected.
  {
    Delta skip(1, 3);
    TASK_CHECK(apply_throws(mir, skip));
  }
  // A fabricated delta with a dangling slot reference is rejected and leaves
  // the mirror intact.
  {
    Delta bad(1, 2);
    vcg::tri::RenderTriangleRecord t;
    t.slot = 99;
    t.source_face_id = 777;
    t.v[0] = 12345;
    t.v[1] = 1;
    t.v[2] = 2;
    t.texture = 0;
    bad.triangles_upsert.push_back(t);
    TASK_CHECK(apply_throws(mir, bad));
    TASK_CHECK(mir.version() == 1);
    TASK_CHECK(mir.vertex_count() == 4);
    TASK_CHECK(mir.triangle_count() == 2);
  }
  // Removing a live vertex while a triangle still references it is rejected.
  {
    Delta bad(1, 2);
    vcg::tri::RenderVertexRecord vr;
    vr.slot = 1;
    vr.source_vertex_id = 1;
    vr.texture = 0;
    bad.vertices_remove.push_back(vr);
    TASK_CHECK(apply_throws(mir, bad));
    TASK_CHECK(mir.version() == 1);
  }
  // Re-labeling a live render slot with a different source identity is
  // rejected: identities are immutable once published.
  {
    Delta bad(1, 2);
    vcg::tri::RenderVertexRecord a;
    a.slot = 1;
    a.source_vertex_id = 999;
    a.texture = 0;
    bad.vertices_upsert.push_back(a);
    TASK_CHECK(apply_throws(mir, bad));
    TASK_CHECK(mir.version() == 1);
  }
  // Non-finite data is rejected.
  {
    Delta bad(1, 2);
    vcg::tri::RenderVertexRecord a;
    a.slot = 1;
    a.source_vertex_id = 1;
    a.position[0] = std::nanf("");
    bad.vertices_upsert.push_back(a);
    TASK_CHECK(apply_throws(mir, bad));
  }
  return 0;
}

int replay_old_deltas_are_stable() {
  Mesh m;
  build_mesh(m, make_quad());
  Session s(m);
  Delta first = s.initial();
  Mirror mir;
  TASK_CHECK(apply_ok(mir, first));

  m.vert[0].P() = vcg::Point3d(9, 9, 9);
  Edit e;
  e.vertex_slots = {0};
  Delta second = s.update(e);
  m.vert[1].P() = vcg::Point3d(8, 8, 8);
  Edit e2;
  e2.vertex_slots = {1};
  Delta third = s.update(e2);

  // The snapshots handed out earlier must not have been rewritten.
  TASK_CHECK(first.vertices_upsert.size() == 4);
  TASK_CHECK(first.version == 1);
  TASK_CHECK(second.vertices_upsert.size() == 1);
  TASK_CHECK(second.version == 2);
  TASK_CHECK(second.vertices_upsert[0].source_vertex_id ==
             first.vertices_upsert[0].source_vertex_id);
  TASK_CHECK(third.version == 3);
  // Replaying the first two onto a fresh mirror still works.
  Mirror fresh;
  TASK_CHECK(apply_ok(fresh, first));
  TASK_CHECK(apply_ok(fresh, second));
  return 0;
}

int replay_large_mesh_local_read() {
  Scene sc = make_grid(24, 24);
  Mesh m;
  build_mesh(m, sc);
  Session s(m);
  Mirror mir;
  TASK_CHECK(apply_ok(mir, s.initial()));
  TASK_CHECK(mirror_matches(mir, m, s));

  // Change one interior vertex and require only its star to be read.
  const std::size_t center = 12 * 25 + 12;
  m.vert[center].P() = vcg::Point3d(12.3, 12.7, 4.0);
  Edit e;
  e.vertex_slots = {center};
  const std::set<std::uint64_t> beforeVisited = s.visited_face_ids();
  Delta d = s.update(e);
  TASK_CHECK(apply_ok(mir, d));
  TASK_CHECK(mirror_matches(mir, m, s));

  // At most the six faces around the vertex should have been read.
  TASK_CHECK(s.visited_face_ids().size() <= 8);
  TASK_CHECK(d.vertices_upsert.size() == 1);
  TASK_CHECK(d.triangles_upsert.empty());

  // A face far from the edited vertex must never have been read.
  std::uint64_t farFace = 0;
  for (std::size_t i = 0; i < m.face.size(); ++i) {
    if (m.face[i].IsD()) continue;
    bool touches = false;
    for (int k = 0; k < 3; ++k)
      if (vindex(m, m.face[i].cV(k)) == center) touches = true;
    if (!touches) {
      farFace = s.source_face_id(i);
      bool near = false;
      for (int k = 0; k < 3; ++k) {
        const std::size_t vi = vindex(m, m.face[i].cV(k));
        if (vi == center - 25 || vi == center + 25 || vi == center - 1 ||
            vi == center + 1)
          near = true;
      }
      if (!near && farFace != 0) break;
    }
  }
  TASK_CHECK(farFace != 0);
  TASK_CHECK(s.visited_face_ids().count(farFace) == 0);

  // Total render content is still a full, correct rebuild.
  TASK_CHECK(mir.vertex_count() == (25 * 25));
  TASK_CHECK(mir.triangle_count() == 2 * 24 * 24);
  (void)beforeVisited;
  return 0;
}

int replay_compaction_during_sequence() {
  Mesh m;
  build_mesh(m, make_grid(3, 3));
  Session s(m);
  Mirror mir;
  TASK_CHECK(apply_ok(mir, s.initial()));

  // Delete two faces, commit, compact and rebind, then keep replaying.
  const std::uint64_t idA = delete_face(m, s, 0);
  const std::uint64_t idB = delete_face(m, s, 3);
  Edit e;
  e.removed_face_ids = {idA, idB};
  TASK_CHECK(apply_ok(mir, s.update(e)));
  TASK_CHECK(mirror_matches(mir, m, s));

  vcg::tri::Allocator<Mesh>::CompactEveryVector(m);
  s.rebind_after_compaction();
  TASK_CHECK(mirror_matches(mir, m, s));

  // One more seam/open edit on whatever face now occupies index 1.
  m.face[1].WT(0).P() = vcg::Point2f(123.0f, 456.0f);
  Edit e2;
  e2.face_slots = {1};
  TASK_CHECK(apply_ok(mir, s.update(e2)));
  TASK_CHECK(mirror_matches(mir, m, s));
  return 0;
}

int replay_compaction_after_vertex_deletion() {
  Mesh m;
  build_mesh(m, make_grid(3, 3));
  Session s(m);
  Mirror mir;
  TASK_CHECK(apply_ok(mir, s.initial()));

  // Remove every face using corner vertex 0, commit, then delete that vertex
  // and compact.  The surviving identity data must rebind cleanly.
  std::vector<std::uint64_t> removed;
  Edit e;
  for (std::size_t fi = 0; fi < m.face.size(); ++fi) {
    if (m.face[fi].IsD())
      continue;
    bool touches = false;
    for (int k = 0; k < 3; ++k)
      if (vindex(m, m.face[fi].cV(k)) == 0) touches = true;
    if (touches) {
      removed.push_back(s.source_face_id(fi));
      e.removed_face_ids.push_back(removed.back());
    }
  }
  TASK_CHECK(!removed.empty());
  for (std::size_t fi = 0; fi < m.face.size(); ++fi) {
    if (m.face[fi].IsD())
      continue;
    bool touches = false;
    for (int k = 0; k < 3; ++k)
      if (vindex(m, m.face[fi].cV(k)) == 0) touches = true;
    if (touches)
      vcg::tri::Allocator<Mesh>::DeleteFace(m, m.face[fi]);
  }
  TASK_CHECK(apply_ok(mir, s.update(e)));
  const std::uint64_t versionBefore = s.version();

  vcg::tri::Allocator<Mesh>::DeleteVertex(m, m.vert[0]);
  vcg::tri::Allocator<Mesh>::CompactEveryVector(m);
  s.rebind_after_compaction();
  TASK_CHECK(s.version() == versionBefore);
  TASK_CHECK(mirror_matches(mir, m, s));

  // A further edit over the compacted mesh still works.
  m.vert[1].P() = vcg::Point3d(7, 7, 7);
  Edit move;
  move.vertex_slots = {1};
  TASK_CHECK(apply_ok(mir, s.update(move)));
  TASK_CHECK(mirror_matches(mir, m, s));
  return 0;
}

} // namespace

const struct task_case task_cases[] = {
    {"fans", "quad_initial", fan_quad_initial},
    {"fans", "split_identical_values", fan_split_identical_values},
    {"fans", "edge_one_endpoint_seam", fan_edge_one_endpoint_seam},
    {"fans", "hard_normals", fan_hard_normals},
    {"fans", "texture_seam", fan_texture_seam},
    {"fans", "float_coordinates", fan_float_coordinates},

    {"edits", "seam_open_close", edit_seam_open_close},
    {"edits", "pure_position_local", edit_pure_position_is_local_record},
    {"edits", "add_face_and_vertices", edit_add_face_and_vertices},
    {"edits", "delete_face", edit_delete_face},
    {"edits", "forced_expansion", edit_forced_expansion},
    {"edits", "compaction_rebind", edit_compaction_rebind},
    {"edits", "two_sessions_interleaved", edit_two_sessions_interleaved},
    {"edits", "bad_input_then_retry", edit_bad_input_then_retry},

    {"replay", "sequence_matches_full_rebuild", replay_sequence_matches_full_rebuild},
    {"replay", "rejects_stale_and_bad", replay_rejects_stale_and_bad},
    {"replay", "old_deltas_are_stable", replay_old_deltas_are_stable},
    {"replay", "large_mesh_local_read", replay_large_mesh_local_read},
    {"replay", "compaction_during_sequence", replay_compaction_during_sequence},
    {"replay", "compaction_after_vertex_deletion", replay_compaction_after_vertex_deletion},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

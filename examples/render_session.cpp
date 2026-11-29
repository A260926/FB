// Windowless RenderSession demo.
//
// Builds a small textured, hard-normal mesh, opens and closes a UV seam, then
// performs a real topological edit (adds a strip of faces, removes one).  The
// render mirror is advanced purely by applying the deltas the session reports,
// and the resulting state is written as before.obj / after.obj.
#include "task_support/mesh.hpp"
#include "wrap/render/render_session.h"
#include "wrap/render/render_delta.h"

#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <vector>

typedef RenderTestMesh Mesh;
typedef vcg::tri::RenderSession<Mesh> Session;
typedef vcg::tri::RenderMirror Mirror;
typedef vcg::tri::RenderDelta Delta;

namespace {

void set_corner(RenderTestFace &f, int k, RenderTestVertex *v, float u, float vv,
                const vcg::Point3f &wn, int tex) {
  f.V(k) = v;
  f.WT(k) = vcg::TexCoord2<float>(u, vv);
  f.WT(k).N() = static_cast<short>(tex);
  f.WN(k) = wn;
}

// Render a "seam": every render triangle becomes its own OBJ face, using the
// render vertex slots (and their published attributes) as OBJ vertex indices.
void write_obj(const std::string &path, const Mirror &mir,
               const std::vector<std::string> &comments) {
  std::ofstream out(path);
  out << "# RenderSession mirror dump\n";
  for (const std::string &c : comments)
    out << "# " << c << "\n";

  // OBJ vertex indices are 1-based; emit render vertices and map slots.
  std::vector<std::uint64_t> slots;
  for (const auto &kv : mir.vertices())
    slots.push_back(kv.first);
  for (const auto &kv : mir.vertices()) {
    const vcg::tri::RenderVertexRecord &r = kv.second;
    out << "v " << r.position[0] << ' ' << r.position[1] << ' ' << r.position[2] << "\n";
  }
  for (const auto &kv : mir.vertices()) {
    const vcg::tri::RenderVertexRecord &r = kv.second;
    out << "vt " << r.uv[0] << ' ' << r.uv[1] << "\n";
  }
  for (const auto &kv : mir.vertices()) {
    const vcg::tri::RenderVertexRecord &r = kv.second;
    out << "vn " << r.normal[0] << ' ' << r.normal[1] << ' ' << r.normal[2] << "\n";
  }
  out << "# render slots: slot source_vertex texture\n";
  std::map<std::uint64_t, std::size_t> objIndex;
  for (std::size_t i = 0; i < slots.size(); ++i) {
    objIndex[slots[i]] = i + 1;
    const vcg::tri::RenderVertexRecord &r = *mir.find_vertex(slots[i]);
    out << "# slot " << r.slot << " source_vertex " << r.source_vertex_id
        << " texture " << r.texture << "\n";
  }

  out << "# triangles: f v/vt/vn (one render slot each)\n";
  for (const auto &kv : mir.triangles()) {
    const vcg::tri::RenderTriangleRecord &t = kv.second;
    out << "f";
    for (int k = 0; k < 3; ++k) {
      const std::size_t idx = objIndex[t.v[k]];
      out << ' ' << idx << '/' << idx << '/' << idx;
    }
    out << "\n";
  }
}

void make_demo_mesh(Mesh &m) {
  using A = vcg::tri::Allocator<Mesh>;
  // 3x3 grid of vertices, 4x4 quads split into triangles.
  const int nx = 3, ny = 3;
  A::AddVertices(m, (nx + 1) * (ny + 1));
  for (int j = 0; j <= ny; ++j)
    for (int i = 0; i <= nx; ++i)
      m.vert[j * (nx + 1) + i].P() = vcg::Point3d(i, j, (i + j) * 0.1);
  auto vid = [&](int i, int j) { return &m.vert[j * (nx + 1) + i]; };

  A::AddFaces(m, nx * ny * 2);
  std::size_t fi = 0;
  for (int j = 0; j < ny; ++j) {
    for (int i = 0; i < nx; ++i) {
      RenderTestVertex *a = vid(i, j), *b = vid(i + 1, j), *c = vid(i + 1, j + 1),
                       *d = vid(i, j + 1);
      RenderTestFace &f0 = m.face[fi++];
      set_corner(f0, 0, a, float(i), float(j), vcg::Point3f(0, 0, 1), 0);
      set_corner(f0, 1, b, float(i + 1), float(j), vcg::Point3f(0, 0, 1), 0);
      set_corner(f0, 2, c, float(i + 1), float(j + 1), vcg::Point3f(0, 0, 1), 0);
      RenderTestFace &f1 = m.face[fi++];
      set_corner(f1, 0, a, float(i), float(j), vcg::Point3f(0, 0, 1), 0);
      set_corner(f1, 1, c, float(i + 1), float(j + 1), vcg::Point3f(0, 0, 1), 0);
      set_corner(f1, 2, d, float(i), float(j + 1), vcg::Point3f(0, 0, 1), 0);
    }
  }
}

} // namespace

int main(int argc, char **argv) {
  const std::string outDir = argc > 1 ? argv[1] : ".";
  Mesh mesh;
  make_demo_mesh(mesh);

  Session session(mesh);
  Mirror mirror;

  // Version 1: full initial render view.
  Delta first = session.initial();
  mirror.apply(first);

  write_obj(outDir + "/before.obj", mirror,
            {"initial render view", "vertices=" + std::to_string(mirror.vertex_count()),
             "triangles=" + std::to_string(mirror.triangle_count())});

  // --- seam open: pull the UV at one face corner away from its neighbours ---
  // Face index 4 is the first triangle of the second cell; move its UV at the
  // shared upper-left corner so the fan around that source vertex splits.
  {
    RenderTestFace &f = mesh.face[4];
    f.WT(0).P() = vcg::Point2f(10.0f, 10.0f);
    vcg::tri::RenderEdit edit;
    edit.face_slots.push_back(4);
    Delta d = session.update(edit);
    mirror.apply(d);
  }
  // --- seam close: restore the UV ------------------------------------------
  {
    RenderTestFace &f = mesh.face[4];
    f.WT(0).P() = vcg::Point2f(1.0f, 0.0f);
    vcg::tri::RenderEdit edit;
    edit.face_slots.push_back(4);
    Delta d = session.update(edit);
    mirror.apply(d);
  }

  // --- topology edit: append a strip of faces and remove one ----------------
  {
    using A = vcg::tri::Allocator<Mesh>;
    const std::size_t baseVert = mesh.vert.size();
    const std::size_t baseFace = mesh.face.size();

    vcg::tri::RenderEdit edit;
    A::AddVertices(mesh, 3);
    for (std::size_t k = 0; k < 3; ++k) {
      mesh.vert[baseVert + k].P() = vcg::Point3d(3.0 + k * 0.4, -0.5 - k * 0.3, 0.3);
      edit.vertex_slots.push_back(baseVert + k);
    }
    // Two new triangles hanging off the mesh border: (v1, A, B) and (v1, B, C).
    RenderTestVertex *anchor = &mesh.vert[1];
    RenderTestVertex *nv0 = &mesh.vert[baseVert + 0];
    RenderTestVertex *nv1 = &mesh.vert[baseVert + 1];
    RenderTestVertex *nv2 = &mesh.vert[baseVert + 2];
    A::AddFaces(mesh, 2);
    RenderTestFace &nf0 = mesh.face[baseFace + 0];
    set_corner(nf0, 0, anchor, 100.0f, 0.0f, vcg::Point3f(0, 0, 1), 0);
    set_corner(nf0, 1, nv0, 101.0f, 0.0f, vcg::Point3f(0, 0, 1), 0);
    set_corner(nf0, 2, nv1, 101.0f, 1.0f, vcg::Point3f(0, 0, 1), 0);
    RenderTestFace &nf1 = mesh.face[baseFace + 1];
    set_corner(nf1, 0, anchor, 100.0f, 0.0f, vcg::Point3f(0, 0, 1), 0);
    set_corner(nf1, 1, nv1, 101.0f, 1.0f, vcg::Point3f(0, 0, 1), 0);
    set_corner(nf1, 2, nv2, 102.0f, 1.0f, vcg::Point3f(0, 0, 1), 0);
    edit.face_slots.push_back(baseFace + 0);
    edit.face_slots.push_back(baseFace + 1);

    // Delete one original face; capture its identity first.
    const std::uint64_t removed = session.source_face_id(0);
    A::DeleteFace(mesh, mesh.face[0]);
    edit.removed_face_ids.push_back(removed);

    Delta d = session.update(edit);
    mirror.apply(d);
  }

  write_obj(outDir + "/after.obj", mirror,
            {"after seam open/close and a topology edit",
             "vertices=" + std::to_string(mirror.vertex_count()),
             "triangles=" + std::to_string(mirror.triangle_count())});

  std::cout << "RENDER_SESSION_EXAMPLE vertices=" << mirror.vertex_count()
            << " triangles=" << mirror.triangle_count()
            << " version=" << mirror.version() << "\n";
  return 0;
}

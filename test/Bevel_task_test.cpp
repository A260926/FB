// -*- C++ -*-  Copyright (c) Microsoft Corporation; see LICENSE.
#include "task_support/check.h"

#include <cmath>
#include <sstream>
#include <stdexcept>

#include "libHh/GMesh.h"
#include "libHh/Set.h"

using namespace hh;

namespace {

constexpr float k_tol = 1e-5f;

// A one-element CArrayView over a (non-const) edge variable.
CArrayView<Edge> one_edge(Edge& e) { return CArrayView<Edge>(&e, 1); }

GMesh make_tetra() {
  GMesh m;
  std::istringstream in("Vertex 1 1 1 1\nVertex 2 1 -1 -1\nVertex 3 -1 1 -1\nVertex 4 -1 -1 1\n"
                        "Face 1 1 2 3\nFace 2 1 3 4\nFace 3 1 4 2\nFace 4 2 4 3\n");
  m.read(in);
  m.ok();
  return m;
}

// A triangulated cube: 8 vertices, 12 outward-oriented triangles.  Vertex 1 is the (-1, -1, -1) corner and
// vertex 7 is the opposite (1, 1, 1) corner.
GMesh make_cube() {
  GMesh m;
  std::istringstream in(
      "Vertex 1 -1 -1 -1\nVertex 2 1 -1 -1\nVertex 3 1 1 -1\nVertex 4 -1 1 -1\n"
      "Vertex 5 -1 -1 1\nVertex 6 1 -1 1\nVertex 7 1 1 1\nVertex 8 -1 1 1\n"
      "Face 1 1 3 2\nFace 2 1 4 3\n"            // z = -1
      "Face 3 5 6 7\nFace 4 5 7 8\n"            // z = +1
      "Face 5 1 2 6\nFace 6 1 6 5\n"            // y = -1
      "Face 7 4 8 7\nFace 8 4 7 3\n"            // y = +1
      "Face 9 1 5 8\nFace 10 1 8 4\n"           // x = -1
      "Face 11 2 7 6\nFace 12 2 3 7\n");        // x = +1
  m.read(in);
  m.ok();
  return m;
}

float dist_point_line(const Point& p, const Point& a, const Point& b) {
  Vector d = b - a;
  d.normalize();
  const Vector w = p - a;
  return mag(w - d * dot(w, d));
}

bool all_finite(const GMesh& m) {
  for (Vertex v : m.vertices()) {
    const Point& p = m.point(v);
    if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2])) return false;
  }
  return true;
}

// Closed manifold: every edge has two opposite incident faces, no repeated vertices, and positive-area faces.
bool is_manifold(const GMesh& m) {
  for (Edge e : m.edges()) {
    if (m.is_boundary(e)) return false;
    const Face f1 = m.face1(e), f2 = m.face2(e);
    if (!f1 || !f2 || f1 == f2) return false;
  }
  for (Face f : m.faces()) {
    if (m.area(f) <= 0.f) return false;
    Set<Vertex> seen;
    int n = 0;
    for (Vertex v : m.vertices(f)) {
      if (!seen.add(v)) return false;
      ++n;
    }
    if (n < 3) return false;
  }
  return true;
}

int count_faces_with_key(const GMesh& m, const char* key) {
  int n = 0;
  for (Face f : m.faces())
    if (GMesh::string_has_key(m.get_string(f), key)) ++n;
  return n;
}

// --- bevel_geometry -------------------------------------------------------

int tetra_actual_width() {
  GMesh m = make_tetra();
  Edge e = m.edge(m.id_vertex(1), m.id_vertex(2));
  const float width = 0.25f;
  m.bevel_edges(one_edge(e), width);
  m.ok();
  TASK_CHECK(all_finite(m));
  TASK_CHECK(is_manifold(m));
  // Every tetra face touches an endpoint of the selected edge, so all four faces are trimmed and one bevel
  // face appears.  Vertices 1 and 2 are cut away, 3 and 4 survive, and four new vertices are created.
  TASK_CHECK(m.num_faces() == 5);
  TASK_CHECK(m.num_vertices() == 6);
  TASK_CHECK(count_faces_with_key(m, "source_edge") == 1);
  TASK_CHECK(count_faces_with_key(m, "source_face") == 4);
  TASK_CHECK(m.id_retrieve_vertex(1) == nullptr && m.id_retrieve_vertex(2) == nullptr);
  TASK_CHECK(m.id_retrieve_vertex(3) && m.id_retrieve_vertex(4));
  // The four new vertices lie at the requested perpendicular distance from the selected edge line.
  const GMesh orig = make_tetra();
  const Point p1 = orig.point(orig.id_vertex(1)), p2 = orig.point(orig.id_vertex(2));
  int num_new = 0;
  for (Vertex v : m.vertices()) {
    if (m.vertex_id(v) <= 4) continue;  // Surviving original vertices keep their ids and positions.
    ++num_new;
    TASK_CHECK(abs(dist_point_line(m.point(v), p1, p2) - width) < k_tol);
  }
  TASK_CHECK(num_new == 4);
  // The result is exactly the halfspace intersection: every output point obeys the cutting halfspace.
  const Vector n1 = get_normal(orig.triangle_points(orig.id_face(1)));
  const Vector n2 = get_normal(orig.triangle_points(orig.id_face(3)));
  const Vector hn = n1 + n2;
  const float rhs = -width * sqrt(1.f - dot(n1, n2) * dot(n1, n2));
  for (Vertex v : m.vertices()) TASK_CHECK(dot(hn, m.point(v) - p1) <= rhs + k_tol);
  // The two surviving original vertices are untouched.
  for_int(i, 2) {
    const int id = i == 0 ? 3 : 4;
    TASK_CHECK(m.point(m.id_vertex(id)) == orig.point(orig.id_vertex(id)));
  }
  return 0;
}

int tetra_bevel_all_edges() {
  GMesh m = make_tetra();
  Array<Edge> all;
  for (Edge e : m.edges()) all.push(e);
  m.bevel_edges(all, 0.1f);
  m.ok();
  TASK_CHECK(all_finite(m));
  TASK_CHECK(is_manifold(m));
  TASK_CHECK(m.num_faces() == 10);       // 4 trimmed faces + 6 bevel faces.
  TASK_CHECK(count_faces_with_key(m, "source_edge") == 6);
  TASK_CHECK(count_faces_with_key(m, "source_face") == 4);
  for (Face f : m.faces()) TASK_CHECK(m.area(f) > 0.f);
  return 0;
}

int rejects_bad_arguments() {
  {
    GMesh m = make_tetra();
    Edge e = m.edge(m.id_vertex(1), m.id_vertex(2));
    bool threw = false;
    try { m.bevel_edges(one_edge(e), 0.f); } catch (const std::invalid_argument&) { threw = true; }
    TASK_CHECK(threw);
    threw = false;
    try { m.bevel_edges(one_edge(e), -1.f); } catch (const std::invalid_argument&) { threw = true; }
    TASK_CHECK(threw);
    threw = false;
    try { m.bevel_edges(one_edge(e), std::numeric_limits<float>::quiet_NaN()); }
    catch (const std::invalid_argument&) { threw = true; }
    TASK_CHECK(threw);
  }
  {
    GMesh m = make_tetra();
    GMesh other = make_tetra();
    Edge foreign = other.edge(other.id_vertex(1), other.id_vertex(2));
    bool threw = false;
    try { m.bevel_edges(one_edge(foreign), 0.1f); } catch (const std::invalid_argument&) { threw = true; }
    TASK_CHECK(threw);
    Edge e = m.edge(m.id_vertex(1), m.id_vertex(2));
    Array<Edge> dup{e, e};
    threw = false;
    try { m.bevel_edges(dup, 0.1f); } catch (const std::invalid_argument&) { threw = true; }
    TASK_CHECK(threw);
  }
  {
    GMesh m = make_tetra();
    const int nv = m.num_vertices(), nf = m.num_faces();
    Array<Edge> empty;
    m.bevel_edges(empty, 0.1f);  // Empty selection leaves the mesh untouched.
    TASK_CHECK(m.num_vertices() == nv && m.num_faces() == nf);
  }
  return 0;
}

// --- junction_topology ----------------------------------------------------

int cube_unaffected_handles() {
  GMesh m = make_cube();
  const Vertex keep_v = m.id_vertex(7);
  const Face keep_f = m.id_face(3);  // Face (5 6 7), not incident to edge (1, 2) and far from it.
  const Point keep_p = m.point(keep_v);
  Edge e = m.edge(m.id_vertex(1), m.id_vertex(2));
  m.bevel_edges(one_edge(e), 0.3f);
  m.ok();
  TASK_CHECK(is_manifold(m));
  // Elements the cut never reaches keep their exact handles and positions.
  TASK_CHECK(m.id_retrieve_vertex(7) == keep_v);
  TASK_CHECK(m.id_retrieve_face(3) == keep_f);
  TASK_CHECK(m.point(keep_v) == keep_p);
  // An untouched face is not recreated, so it carries no source_face marker.
  TASK_CHECK(!GMesh::string_has_key(m.get_string(keep_f), "source_face"));
  // Trimmed faces are recreated and record their source face id.
  TASK_CHECK(count_faces_with_key(m, "source_face") > 0);
  TASK_CHECK(count_faces_with_key(m, "source_edge") == 1);
  // The two endpoints of the selected edge are cut away.
  TASK_CHECK(m.id_retrieve_vertex(1) == nullptr && m.id_retrieve_vertex(2) == nullptr);
  return 0;
}

int three_edges_share_junction() {
  GMesh m = make_cube();
  const Array<Edge> sel{m.edge(m.id_vertex(1), m.id_vertex(2)), m.edge(m.id_vertex(1), m.id_vertex(4)),
                        m.edge(m.id_vertex(1), m.id_vertex(5))};
  const int nv_before = m.num_vertices();
  m.bevel_edges(sel, 0.3f);
  m.ok();
  TASK_CHECK(is_manifold(m));
  TASK_CHECK(m.id_retrieve_vertex(1) == nullptr);  // The cut-off corner vertex disappears.
  TASK_CHECK(m.num_vertices() > nv_before - 1);
  Array<Face> bevel;
  for (Face f : m.faces())
    if (GMesh::string_has_key(m.get_string(f), "source_edge")) bevel.push(f);
  TASK_CHECK(bevel.num() == 3);
  // The three bevel faces meet at one common, newly created vertex (a real shared handle, not a coincidence).
  Set<Vertex> common;
  for (Vertex v : m.vertices(bevel[0])) common.add(v);
  for_intL(k, 1, bevel.num()) {
    Set<Vertex> next;
    for (Vertex v : m.vertices(bevel[k])) next.add(v);
    Set<Vertex> inter;
    for (Vertex v : common)
      if (next.contains(v)) inter.add(v);
    common = std::move(inter);
  }
  TASK_CHECK(common.num() == 1);
  const Vertex junction = common.get_one();
  TASK_CHECK(m.vertex_id(junction) > 8);  // A freshly created vertex.
  // Every pair of bevel faces shares a real manifold edge ending at the junction.
  for_int(i, bevel.num())
    for_intL(j, i + 1, bevel.num()) {
      Set<Vertex> shared;
      for (Vertex v : m.vertices(bevel[i]))
        for (Vertex w : m.vertices(bevel[j]))
          if (v == w) shared.add(v);
      TASK_CHECK(shared.num() >= 2);
      bool found_edge = false;
      for (Vertex a : shared)
        for (Vertex b : shared)
          if (a != b && m.query_edge(a, b)) found_edge = true;
      TASK_CHECK(found_edge);
    }
  return 0;
}

// --- attributes_replay ----------------------------------------------------

string full_mesh_signature(const GMesh& m) {
  std::ostringstream oss;
  for (Face f : m.ordered_faces()) {
    oss << "F" << m.face_id(f) << "=[";
    for (Vertex v : m.vertices(f)) oss << m.vertex_id(v) << ' ';
    oss << "]{" << (m.get_string(f) ? m.get_string(f) : "") << "}\n";
    for (Corner c : m.corners(f))
      if (m.get_string(c)) oss << "  C" << m.vertex_id(m.corner_vertex(c)) << "={" << m.get_string(c) << "}\n";
  }
  for (Edge e : m.edges())
    if (m.get_string(e)) oss << "E " << m.get_string(e) << '\n';
  return oss.str();
}

int combined_junction_uv_and_attribute_replay() {
  GMesh m = make_cube();
  // Give every cube face complete corner uvs.  Around corner 1 the uvs differ per face (a texture seam), so a
  // vertex uv cannot represent them: each face side is interpolated independently.
  for_int(fi, 12) {
    Face f = m.id_face(fi + 1);
    int k = 0;
    for (Corner c : m.corners(f)) {
      const int vi = m.vertex_id(m.corner_vertex(c));
      m.update_string(c, "uv", sform("(%g %g)", 0.1f * fi + 0.01f * k, 0.2f * vi).c_str());
      ++k;
    }
  }
  // An edge whose both endpoints survive the cut; its string must be carried through the rebuild.
  m.set_string(m.edge(m.id_vertex(6), m.id_vertex(7)), "sharp");

  std::ostringstream seed, edit;
  m.write(seed);
  TASK_CHECK(!m.record_changes(&edit));
  const Array<Edge> sel{m.edge(m.id_vertex(1), m.id_vertex(2)), m.edge(m.id_vertex(1), m.id_vertex(4)),
                        m.edge(m.id_vertex(1), m.id_vertex(5))};
  m.bevel_edges(sel, 0.3f);
  m.ok();
  TASK_CHECK(is_manifold(m));

  // Trimmed faces keep complete, barycentrically interpolated uvs; bevel faces inherit no uvs.
  for (Face f : m.faces()) {
    if (GMesh::string_has_key(m.get_string(f), "source_edge")) {
      for (Corner c : m.corners(f)) TASK_CHECK(!GMesh::string_has_key(m.get_string(c), "uv"));
    } else {
      for (Corner c : m.corners(f)) TASK_CHECK(GMesh::string_has_key(m.get_string(c), "uv"));
    }
  }
  // The edge string survives because both endpoints (6, 7) are kept and the edge is recreated.
  Edge e67 = m.edge(m.id_vertex(6), m.id_vertex(7));
  TASK_CHECK(m.get_string(e67) != nullptr);
  TASK_CHECK(string(m.get_string(e67)) == "sharp");

  // Locate the trimmed face that replaced original face 3 (it still contains surviving vertex 7).
  Face trim3 = nullptr;
  for (Face f : m.faces()) {
    string str;
    if (GMesh::string_key(str, m.get_string(f), "source_face") && str == "3") {
      trim3 = f;
      break;
    }
  }
  TASK_CHECK(trim3 != nullptr);
  TASK_CHECK(m.query_edge(m.id_vertex(6), m.id_vertex(7)));

  // Subsequent attribute edits on surviving vertex, edge, face, and corner elements, including key deletion.
  m.update_string(m.id_vertex(7), "tag", "v7");
  m.update_string(m.id_vertex(7), "tag", nullptr);  // Delete the key.
  m.set_string(e67, "crease");
  m.update_string(trim3, "mat", "7");
  m.update_string(trim3, "mat", nullptr);
  Corner corner7 = m.corner(m.id_vertex(7), trim3);
  m.update_string(corner7, "rgb", "(1 0 0)");
  m.record_changes(nullptr);

  const string changes = edit.str();
  for (std::istringstream iss(changes);;) {
    string line;
    if (!std::getline(iss, line)) break;
    if (line.empty()) continue;
    TASK_CHECK(GMesh::recognize_line(line));
    TASK_CHECK(!line.starts_with("Vertex ") && !line.starts_with("Face "));  // Edits, not a full-mesh rewrite.
  }
  TASK_CHECK(changes.starts_with("Bevl "));

  // Replay the seed text followed by every recorded edit.
  GMesh replay;
  std::istringstream whole(seed.str() + changes);
  replay.read(whole);
  replay.ok();
  TASK_CHECK(is_manifold(replay));
  TASK_CHECK(replay.num_vertices() == m.num_vertices());
  TASK_CHECK(replay.num_faces() == m.num_faces());
  TASK_CHECK(replay.num_edges() == m.num_edges());
  for (Vertex v : m.vertices()) {
    Vertex vr = replay.id_retrieve_vertex(m.vertex_id(v));
    TASK_CHECK(vr);
    TASK_CHECK(dist(replay.point(vr), m.point(v)) < 1e-5f);
  }
  TASK_CHECK(full_mesh_signature(replay) == full_mesh_signature(m));
  TASK_CHECK(!GMesh::string_has_key(replay.get_string(replay.id_vertex(7)), "tag"));
  TASK_CHECK(string(replay.get_string(replay.edge(replay.id_vertex(6), replay.id_vertex(7)))) == "crease");
  // The trimmed face carrying source_face=3 exists in the replay too and lost its mat key.
  Face replay_trim3 = nullptr;
  for (Face f : replay.faces()) {
    string str;
    if (GMesh::string_key(str, replay.get_string(f), "source_face") && str == "3") {
      replay_trim3 = f;
      break;
    }
  }
  TASK_CHECK(replay_trim3 != nullptr);
  TASK_CHECK(!GMesh::string_has_key(replay.get_string(replay_trim3), "mat"));
  string rgb;
  TASK_CHECK(GMesh::string_key(rgb, replay.get_string(replay.corner(replay.id_vertex(7), replay_trim3)), "rgb"));
  return 0;
}

// --- compatibility --------------------------------------------------------

int selection_order_independence() {
  GMesh m1 = make_tetra();
  GMesh m2 = make_tetra();
  const Edge e12 = m1.edge(m1.id_vertex(1), m1.id_vertex(2));
  const Edge e13 = m1.edge(m1.id_vertex(1), m1.id_vertex(3));
  const Edge e24 = m1.edge(m1.id_vertex(2), m1.id_vertex(4));
  m1.bevel_edges(Array<Edge>{e12, e13, e24}, 0.1f);
  const Edge f12 = m2.edge(m2.id_vertex(2), m2.id_vertex(1));
  const Edge f24 = m2.edge(m2.id_vertex(4), m2.id_vertex(2));
  const Edge f13 = m2.edge(m2.id_vertex(3), m2.id_vertex(1));
  m2.bevel_edges(Array<Edge>{f24, f12, f13}, 0.1f);
  TASK_CHECK(m1.num_vertices() == m2.num_vertices() && m1.num_faces() == m2.num_faces());
  std::ostringstream o1, o2;
  m1.write(o1);
  m2.write(o2);
  TASK_CHECK(o1.str() == o2.str());  // Canonical ordering makes the result permutation-independent.
  return 0;
}

int legacy_split_replay_unchanged() {
  GMesh m = make_tetra();
  std::ostringstream seed, edit;
  m.write(seed);
  m.record_changes(&edit);
  m.split_edge(m.edge(m.id_vertex(1), m.id_vertex(2)));
  m.record_changes(nullptr);
  GMesh replay;
  std::istringstream whole(seed.str() + edit.str());
  replay.read(whole);
  replay.ok();
  TASK_CHECK(replay.num_vertices() == 5 && replay.num_faces() == 6);
  TASK_CHECK(GMesh::recognize_line("Espl 1 2 5") && GMesh::recognize_line("SVertex 7 {a=1}"));
  TASK_CHECK(GMesh::recognize_line("SCorner 3 2 {uv=(1 1)}") && GMesh::recognize_line("SEdge 1 2 {sharp}"));
  TASK_CHECK(GMesh::recognize_line("SFace 4 {mat=2}"));
  return 0;
}

int string_edits_replay_standalone() {
  GMesh m = make_cube();
  std::ostringstream seed, edit;
  m.write(seed);
  m.record_changes(&edit);
  m.set_string(m.id_vertex(1), "cusp");
  m.update_string(m.id_face(1), "mat", "3");
  m.update_string(m.edge(m.id_vertex(2), m.id_vertex(3)), "sharp", "");
  m.update_string(m.corner(m.id_vertex(7), m.id_face(3)), "uv", "(0.5 0.5)");
  m.update_string(m.id_face(1), "mat", nullptr);  // Delete a key.
  m.record_changes(nullptr);
  GMesh replay;
  std::istringstream whole(seed.str() + edit.str());
  replay.read(whole);
  replay.ok();
  TASK_CHECK(GMesh::string_has_key(replay.get_string(replay.id_vertex(1)), "cusp"));
  TASK_CHECK(!GMesh::string_has_key(replay.get_string(replay.id_face(1)), "mat"));
  TASK_CHECK(GMesh::string_has_key(replay.get_string(replay.edge(replay.id_vertex(2), replay.id_vertex(3))),
                                    "sharp"));
  string uv;
  TASK_CHECK(GMesh::string_key(uv, replay.get_string(replay.corner(replay.id_vertex(7), replay.id_face(3))),
                                "uv"));
  return 0;
}

}  // namespace

const task_case task_cases[] = {
    {"bevel_geometry", "tetra_actual_width", tetra_actual_width},
    {"bevel_geometry", "tetra_bevel_all_edges", tetra_bevel_all_edges},
    {"bevel_geometry", "rejects_bad_arguments", rejects_bad_arguments},
    {"junction_topology", "cube_unaffected_handles", cube_unaffected_handles},
    {"junction_topology", "three_edges_share_junction", three_edges_share_junction},
    {"attributes_replay", "combined_junction_uv_and_attribute_replay", combined_junction_uv_and_attribute_replay},
    {"compatibility", "selection_order_independence", selection_order_independence},
    {"compatibility", "legacy_split_replay_unchanged", legacy_split_replay_unchanged},
    {"compatibility", "string_edits_replay_standalone", string_edits_replay_standalone},
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

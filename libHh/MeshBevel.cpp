// -*- C++ -*-  Copyright (c) Microsoft Corporation; see LICENSE.
#include "libHh/GMesh.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>
#include <tuple>

#include "libHh/Map.h"
#include "libHh/RangeOp.h"  // sort()
#include "libHh/Set.h"
#include "libHh/UnionFind.h"

namespace hh {

namespace {

constexpr float k_plane_eps = 1e-9f;   // Sign tests against the cutting planes.
constexpr float k_area_eps = 1e-14f;   // Zero-area face rejection.
constexpr float k_vol_eps = 1e-14f;    // Zero-volume result rejection.
constexpr float k_plane_dup = 1e-7f;   // Distinct solid plane separation (relative to the mesh radius).

struct HSpace {
  Vector nor;         // Unnormalized inward normal (n1 + n2); the spec halfspace is nor . x <= offset.
  Vector unit;        // Unit version of nor.
  float offset;       // Right-hand side paired with nor.
  float unit_offset;  // Right-hand side paired with unit.
};

struct NodeData {
  Point point;
  int orig_vid;  // Original vertex id for surviving vertices, else 0.
};

// Canonical identity of an output node.
//   kind 0: surviving original vertex       {0, vertex id, 0, 0}
//   kind 1: intersection of three planes    {1, p0, p1, p2}, ids sorted ascending and distinct.
//   kind 2: cut of a solid plane on an original edge {2, solid plane id, cut plane id, packed edge id}.
// Solid planes use negative ids; cutting planes use positive packed edge ids.
using NodeKey = std::tuple<int, int64_t, int64_t, int64_t>;

// A segment of a clipping polygon lies either on an original triangle edge or in a cutting plane.
struct ClipSeg {
  int n0, n1;    // Node indices.
  bool on_cut;   // True if the segment lies in a cutting plane.
  int64_t cut;   // For on_cut: the cutting plane id.
  int64_t edge;  // For !on_cut: the packed original edge supporting the segment.
};

[[noreturn]] void bevel_error(const string& msg) { throw std::invalid_argument("bevel_edges: " + msg); }

int64_t edge_packed(Vertex u, Vertex v) {
  int a = u->_id, b = v->_id;
  if (a > b) std::swap(a, b);
  return (int64_t(a) << 32) | (uint32_t)b;
}

int64_t edge_packed(const GMesh& m, Edge e) { return edge_packed(m.vertex1(e), m.vertex2(e)); }

// Intersection of segment (p1, p2) with unit plane nor . x == offset, endpoints on opposite sides.
Point segment_plane(const Point& p1, const Point& p2, const Vector& nor, float offset) {
  const float s1 = offset - dot(p1, nor), s2 = offset - dot(p2, nor);
  assertx(s1 * s2 < 0.f);
  const float t = s1 / (s1 - s2);  // q = p1 + t (p2 - p1)
  return interp(p1, p2, 1.f - t);  // interp weights its first argument by the parameter.
}

// Intersection of three planes with unit normals n_k and right-hand sides d_k.
Point three_planes(const Vector& n0, float d0, const Vector& n1, float d1, const Vector& n2, float d2) {
  const Vector cross12 = cross(n1, n2);
  const float det = dot(n0, cross12);
  if (!(abs(det) > 1e-20f)) bevel_error("degenerate cutting-plane junction");
  const Vector cross20 = cross(n2, n0), cross01 = cross(n0, n1);
  return Point(cross12 * (d0 / det) + cross20 * (d1 / det) + cross01 * (d2 / det));
}

// Barycentric coordinates of a point lying in the plane of triangle (p1, p2, p3).
Bary bary_coords(const Point& p, const Point& p1, const Point& p2, const Point& p3) {
  const Vector v1 = p2 - p1, v2 = p3 - p1, vp = p - p1;
  const float d00 = dot(v1, v1), d01 = dot(v1, v2), d11 = dot(v2, v2);
  const float d20 = dot(vp, v1), d21 = dot(vp, v2);
  const float denom = d00 * d11 - d01 * d01;
  if (!(abs(denom) > 1e-20f)) bevel_error("degenerate original triangle");
  const float b2 = (d11 * d20 - d01 * d21) / denom;
  const float b3 = (d00 * d21 - d01 * d20) / denom;
  return Bary(1.f - b2 - b3, b2, b3);
}

struct FaceResult {
  int face_id;          // The original face id.
  Array<int> nodes;     // Trimmed polygon nodes, in ccw order.
  Vec3<Point> tri;      // Original triangle points.
  bool has_uv;          // The original triangle had a uv on all three corners.
  Vec3<Uv> uvs;         // The original corner uvs when has_uv.
  string face_string;   // A copy of the original face string.
};

// Collapse consecutive repeated polygon nodes and reject any remaining duplicates.
void dedupe_ring(Array<int>& ring) {
  if (ring.num() < 3) bevel_error("bevel produces a degenerate face");
  Array<int> out;
  for (int nid : ring) {
    if (out.num() && out.last() == nid) continue;
    out.push(nid);
  }
  if (out.num() > 1 && out[0] == out.last()) out.sub(1);
  for_int(i, out.num())
    for_intL(j, i + 1, out.num())
      if (out[i] == out[j]) bevel_error("bevel produces a face with duplicate vertices");
  ring = std::move(out);
}

// A clipping halfspace n . x <= d with a canonical plane id.
struct ClipPlane {
  int64_t id;
  Vector n;
  float d;
};

}  // namespace

void GMesh::bevel_edges(CArrayView<Edge> edge_sel, float width) {
  if (!std::isfinite(width) || width <= 0.f) bevel_error("width must be finite and positive");

  // Validate the selection against the mesh's own edge set, rejecting foreign and repeated edges.
  Set<Edge> mesh_edges;
  for (Edge e : edges()) mesh_edges.add(e);
  Set<Edge> selected;
  for (Edge e : edge_sel) {
    if (!e || !mesh_edges.contains(e)) bevel_error("selected edge does not belong to the mesh");
    if (!selected.add(e)) bevel_error("duplicate edge in selection");
  }
  if (selected.empty()) return;  // Empty selection leaves the mesh untouched.

  // Require a closed triangle surface with finite positions and positive-area faces.
  for (Face f : faces()) {
    if (!is_triangle(f)) bevel_error("mesh is not a triangle surface");
    if (area(f) <= 0.f) bevel_error("mesh has a degenerate face");
  }
  for (Vertex v : vertices()) {
    const Point& p = point(v);
    if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2]))
      bevel_error("mesh contains a non-finite vertex position");
  }
  for (Edge e : edges())
    if (is_boundary(e)) bevel_error("mesh is not closed");

  // Outward orientation and strict convexity: an interior point lies strictly on the negative side of every
  // face plane; a reflex edge violates strict convexity, while a coplanar diagonal (d == 0) is allowed.
  Point interior(0.f, 0.f, 0.f);
  for (Vertex v : vertices()) interior += point(v);
  interior /= float(num_vertices());
  Map<Face, Vector> face_nor;
  for (Face f : ordered_faces()) face_nor.enter(f, get_normal(triangle_points(f)));
  for (Face f : faces()) {
    const Vector& nor = face_nor.get(f);
    if (dot(interior - point(vertex(f, 0)), nor) >= 0.f) bevel_error("mesh is not outward-oriented or not convex");
  }
  for (Edge e : edges()) {
    const Vector& n1 = face_nor.get(face1(e));
    const Vector& n2 = face_nor.get(face2(e));
    if (dot(point(side_vertex1(e)) - point(vertex1(e)), n2) > 0.f ||
        dot(point(side_vertex2(e)) - point(vertex1(e)), n1) > 0.f)
      bevel_error("mesh is not strictly convex");
  }

  // Order the selection canonically so the result never depends on its input permutation.
  Array<Edge> sel;
  for (Edge e : selected) sel.push(e);
  sort(sel, [&](Edge e1, Edge e2) { return edge_packed(*this, e1) < edge_packed(*this, e2); });
  Array<int64_t> sel_keys;  // Packed endpoint ids, retained past the mesh rebuild.
  for (Edge e : sel) sel_keys.push(edge_packed(*this, e));
  Map<Edge, HSpace> hspace;
  Map<Edge, int64_t> sel_key;
  for (Edge e : sel) {
    const Vector n1 = face_nor.get(face1(e)), n2 = face_nor.get(face2(e));
    const Vector hn = n1 + n2;
    const float hn2 = mag2(hn);
    if (!(hn2 > 1e-20f)) bevel_error("selected edge has opposite face normals");
    const float hn_mag = sqrt(hn2);
    const float nd = dot(n1, n2);
    const float root = 1.f - nd * nd;
    if (!(root > 1e-20f)) bevel_error("selected edge has coplanar incident faces");
    // The spec halfspace uses the unnormalized (n1 + n2): (n1 + n2) . (x - p) <= -width * sqrt(1 - (n1.n2)^2).
    const float offset = dot(point(vertex1(e)), hn) - width * sqrt(root);
    if (!std::isfinite(offset)) bevel_error("non-finite cutting plane");
    const Vector unit = hn / hn_mag;
    hspace.enter(e, HSpace{hn, unit, offset, offset / hn_mag});
    sel_key.enter(e, edge_packed(*this, e));
  }

  // Deduplicate the solid face planes: coplanar triangles (a triangulated planar polygon) share one plane id,
  // so every three-plane node key is formed from distinct planes and is globally unique.
  float mesh_radius = 0.f;
  for (Vertex v : vertices()) mesh_radius = max(mesh_radius, dist(point(v), interior));
  struct SolidPlane {
    int64_t id;
    Vector n;
    float d;
  };
  Array<SolidPlane> solid_planes;
  Map<Face, int64_t> face_plane;  // Face -> its (deduped) solid plane id.
  int plane_seq = 0;
  for (Face f : ordered_faces()) {
    const Vector n = face_nor.get(f);
    const float d = dot(point(vertex(f, 0)), n);
    int64_t pid = 0;
    for (const SolidPlane& sp : solid_planes) {
      if (abs(sp.d - d) <= k_plane_dup * max(1.f, mesh_radius) && mag2(sp.n - n) <= k_plane_dup * k_plane_dup) {
        pid = sp.id;
        break;
      }
    }
    if (!pid) {
      pid = -int64_t(++plane_seq);
      solid_planes.push(SolidPlane{pid, n, d});
    }
    face_plane.enter(f, pid);
  }

  // Global output node table shared by every clipped face and every bevel face.
  Array<NodeData> nodes;
  std::map<NodeKey, int> node_index;
  const float merge_tol = 1e-6f * max(1.f, mesh_radius);
  auto find_or_insert = [&](const NodeKey& key, const Point& p, int orig_vid) -> int {
    if (auto it = node_index.find(key); it != node_index.end()) return it->second;
    if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2])) bevel_error("non-finite new position");
    const int nid = nodes.num();
    node_index.emplace(key, nid);
    nodes.push(NodeData{p, orig_vid});
    return nid;
  };
  auto three_plane_node = [&](int64_t a, int64_t b, int64_t c, const Point& p) -> int {
    int64_t ids[3] = {a, b, c};
    std::sort(ids, ids + 3);
    return find_or_insert(NodeKey{1, ids[0], ids[1], ids[2]}, p, 0);
  };
  // Nodes where a cutting plane crosses an original edge.  Keyed by (solid plane, cut plane, original edge),
  // so coplanar triangles sharing that edge resolve to the same node even though only two planes are involved.
  std::map<int64_t, int> edge_cut_node;
  auto get_edge_cut_node = [&](int64_t solid_pid, int64_t cut_pid, int64_t ekey, const Point& p) -> int {
    const int64_t key = (solid_pid << 40) ^ (cut_pid * 7919LL) ^ (ekey * 104729LL);
    if (auto it = edge_cut_node.find(key); it != edge_cut_node.end()) return it->second;
    const int nid = find_or_insert(NodeKey{2, solid_pid, cut_pid, ekey}, p, 0);
    edge_cut_node.emplace(key, nid);
    return nid;
  };

  Set<Face> affected_faces;
  Array<FaceResult> results;

  // Clip every original triangle against every cutting plane in canonical order.
  for (Face f : ordered_faces()) {
    const Vec3<Vertex> tv = triangle_vertices(f);
    const Vec3<Point> tri = triangle_points(f);
    Vec3<Corner> tcorner;
    for_int(k, 3) tcorner[k] = corner(tv[k], f);
    Vec3<Uv> tri_uv;
    bool has_uv = true;
    for_int(k, 3) {
      if (!parse_corner_key_vec(tcorner[k], "uv", tri_uv[k])) has_uv = false;
    }
    const string orig_face_string = get_string(f) ? get_string(f) : "";
    const int64_t fpid = face_plane.get(f);

    Array<int> ring;
    Array<ClipSeg> csegs;
    for_int(k, 3) {
      ring.push(find_or_insert(NodeKey{0, tv[k]->_id, 0, 0}, tri[k], tv[k]->_id));
    }
    for_int(k, 3) {
      const Vertex u = tv[k], v = tv[(k + 1) % 3];
      csegs.push(ClipSeg{ring[k], ring[(k + 1) % 3], false, 0, edge_packed(u, v)});
    }

    for (Edge pe : sel) {
      const HSpace& hp = hspace.get(pe);
      const int64_t pek = sel_key.get(pe);
      const int n = ring.num();
      Array<float> sval(n);
      for_int(i, n) sval[i] = hp.unit_offset - dot(nodes[ring[i]].point, hp.unit);
      struct Emitted {
        int nid;
        bool is_new;
        int src;
      };
      Array<Emitted> emitted;
      for_int(i, n) {
        const int j = (i + 1) % n;
        const bool ini = sval[i] >= -k_plane_eps, inj = sval[j] >= -k_plane_eps;
        if (ini && inj) {
          emitted.push(Emitted{ring[j], false, i});
        } else if (ini != inj) {
          const ClipSeg& cs = csegs[i];
          Point q;
          int nid;
          if (cs.on_cut) {
            // Intersection of the face plane with two cutting planes: three distinct planes.
            const Edge prev = ordered_edge(id_vertex(int(uint32_t(cs.cut >> 32))),
                                           id_vertex(int(uint32_t(cs.cut))));
            const HSpace& he = hspace.get(prev);
            const Vector& fnor = face_nor.get(f);
            q = three_planes(he.unit, he.unit_offset, hp.unit, hp.unit_offset, fnor, dot(tri[0], fnor));
            nid = three_plane_node(fpid, cs.cut, pek, q);
          } else {
            // A cutting plane crossing an original edge, which is the intersection of two solid planes.
            const Vertex eu = id_vertex(int(uint32_t(cs.edge >> 32)));
            const Vertex ev = id_vertex(int(uint32_t(cs.edge)));
            const Edge e0 = query_edge(eu, ev);
            const int64_t p2 = face_plane.get(opp_face(f, e0));
            q = segment_plane(nodes[cs.n0].point, nodes[cs.n1].point, hp.unit, hp.unit_offset);
            if (p2 == fpid) {
              // Coplanar diagonal: only one distinct solid plane, so key by the original edge instead.
              nid = get_edge_cut_node(fpid, pek, cs.edge, q);
            } else {
              nid = three_plane_node(fpid, p2, pek, q);
            }
          }
          emitted.push(Emitted{nid, true, i});
          if (!ini) emitted.push(Emitted{ring[j], false, i});
        }
      }
      if (emitted.num() < 3) break;  // The face collapses; rejected once clipping is done.
      Array<int> nring;
      Array<ClipSeg> nsegs;
      for (const Emitted& em : emitted) nring.push(em.nid);
      const int ne = emitted.num();
      for_int(i, ne) {
        const Emitted& e0 = emitted[i];
        const Emitted& e1 = emitted[(i + 1) % ne];
        if (e0.is_new && e1.is_new) {
          nsegs.push(ClipSeg{e0.nid, e1.nid, true, pek, 0});
        } else {
          const int src = e0.src == e1.src ? e0.src : e1.src;
          const ClipSeg& cs = csegs[src];
          nsegs.push(ClipSeg{e0.nid, e1.nid, cs.on_cut, cs.cut, cs.edge});
        }
      }
      ring = std::move(nring);
      csegs = std::move(nsegs);
      dedupe_ring(ring);
    }
    if (ring.num() < 3) bevel_error("bevel width removes an entire original face");

    // The face is unchanged only when it still consists exactly of its three original vertex nodes.
    bool changed = ring.num() != 3;
    if (!changed)
      for (int nid : ring) {
        const int vid = nodes[nid].orig_vid;
        if (!vid || (vid != tv[0]->_id && vid != tv[1]->_id && vid != tv[2]->_id)) changed = true;
      }
    if (!changed) continue;  // Keep this face entirely untouched.
    affected_faces.add(f);

    FaceResult result;
    result.face_id = f->_id;
    result.nodes = ring;
    result.tri = tri;
    result.has_uv = has_uv;
    result.uvs = tri_uv;
    result.face_string = orig_face_string;
    results.push(std::move(result));
  }

  // All clipping halfspaces with canonical ids: deduplicated solid faces (negative) and cuts (positive).
  Array<ClipPlane> all_planes;
  for (const SolidPlane& sp : solid_planes) all_planes.push(ClipPlane{sp.id, sp.n, sp.d});
  for (Edge e : sel) {
    const HSpace& hp = hspace.get(e);
    all_planes.push(ClipPlane{sel_key.get(e), hp.unit, hp.unit_offset});
  }

  // Build each bevel face by clipping a large polygon in its cutting plane against every solid and cutting
  // halfspace.  Vertices are keyed by the three distinct planes they lie on, so they reuse the exact nodes of
  // the trimmed faces and neighboring bevel faces, giving real shared vertices and edges.
  struct BevelFace {
    int64_t edge_key;
    Array<int> nodes;
  };
  struct V2 {
    float u, v;
  };
  Array<BevelFace> bevel_faces;
  for (Edge e : sel) {
    const HSpace& hc = hspace.get(e);
    const int64_t cid = sel_key.get(e);
    const Point c0 = interior + hc.unit * (hc.unit_offset - dot(interior, hc.unit));
    Vector e1 = orthogonal_vector(hc.unit);
    e1.normalize();
    const Vector e2 = cross(hc.unit, e1);
    const float L = 4.f * max(mesh_radius, 1.f);
    Array<V2> poly;
    for (const auto& p2 : V(V2{-L, -L}, V2{L, -L}, V2{L, L}, V2{-L, L})) poly.push(p2);
    // Intersect the cutting plane (a 2D halfspace set) with every solid and other cutting halfspace.
    for (const ClipPlane& pl : all_planes) {
      if (pl.id == cid) continue;
      const float au = dot(pl.n, e1), av = dot(pl.n, e2);
      const float rhs = pl.d - dot(pl.n, c0);
      auto val = [&](const V2& p) { return rhs - (au * p.u + av * p.v); };
      Array<V2> npoly;
      const int n = poly.num();
      for_int(i, n) {
        const V2& pa = poly[i];
        const V2& pb = poly[(i + 1) % n];
        const float sa = val(pa), sb = val(pb);
        const bool ina = sa >= -k_plane_eps, inb = sb >= -k_plane_eps;
        if (ina && inb) {
          npoly.push(pb);
        } else if (ina != inb) {
          const float t = sa / (sa - sb);  // q = pa + t (pb - pa); interp weights its first argument.
          npoly.push(V2{interp(pa.u, pb.u, 1.f - t), interp(pa.v, pb.v, 1.f - t)});
          if (inb) npoly.push(pb);
        }
      }
      poly = std::move(npoly);
      if (poly.num() < 3) break;
    }
    if (poly.num() < 3) bevel_error("bevel produces a degenerate face");

    // The 2D clipping gives the cross-section, but coplanar solid diagonals are not separate clipping planes,
    // so it can miss vertices that face clipping placed on those diagonals.  Insert every existing global node
    // lying in this cutting plane (and inside the section) into the polygon, then resolve all vertices through
    // the shared node table by position.  This guarantees the bevel face and the trimmed faces use identical
    // nodes and therefore share real edges.
    Array<Point> points3d;
    for (const V2& v2 : poly) points3d.push(c0 + e1 * v2.u + e2 * v2.v);
    for_int(ni, nodes.num()) {
      const Point& q = nodes[ni].point;
      if (abs(dot(q, hc.unit) - hc.unit_offset) > k_plane_eps * max(1.f, mesh_radius)) continue;
      bool inside = true;
      for (const ClipPlane& pl : all_planes) {
        if (pl.id == cid) continue;
        if (pl.d - dot(pl.n, q) < -k_plane_eps * max(1.f, mesh_radius)) {
          inside = false;
          break;
        }
      }
      if (!inside) continue;
      bool duplicate = false;
      for (const Point& r : points3d)
        if (dist2(r, q) <= merge_tol * merge_tol) {
          duplicate = true;
          break;
        }
      if (!duplicate) points3d.push(q);
    }

    BevelFace bf;
    bf.edge_key = cid;
    // Sort the section vertices around the cutting-plane normal so the polygon is a simple ccw loop.
    const Point center3d = c0;
    sort(points3d, [&](const Point& a, const Point& b) {
      const Vector va = a - center3d, vb = b - center3d;
      const float ua0 = dot(va, e1), va1 = dot(va, e2);
      const float ub0 = dot(vb, e1), vb1 = dot(vb, e2);
      return std::atan2(va1, ua0) < std::atan2(vb1, ub0);
    });
    // Map each section point to its existing global node (all were produced by the face clipping above).
    for (const Point& q : points3d) {
      int match = -1;
      for_int(ni, nodes.num())
        if (dist2(nodes[ni].point, q) <= merge_tol * merge_tol) {
          match = ni;
          break;
        }
      if (match < 0) {
        // A junction the face clipping did not produce (rounding-scale separation): insert it and let the
        // global near-coincident merge below unify it with the physical vertex.
        match = find_or_insert(NodeKey{3, cid, int64_t(nodes.num()), 0}, q, 0);
      }
      bf.nodes.push(match);
    }
    dedupe_ring(bf.nodes);
    Vector ndir{};
    for_intL(i, 1, bf.nodes.num() - 1)
      ndir += cross(nodes[bf.nodes[0]].point, nodes[bf.nodes[i]].point, nodes[bf.nodes[i + 1]].point);
    if (mag2(ndir) <= k_area_eps) bevel_error("bevel produces a zero-area face");
    if (dot(interior - nodes[bf.nodes[0]].point, ndir) >= 0.f) std::reverse(bf.nodes.begin(), bf.nodes.end());
    bevel_faces.push(std::move(bf));
  }

  // Every trimmed original face must keep positive area.
  for (const FaceResult& r : results) {
    Vector ndir{};
    for_intL(i, 1, r.nodes.num() - 1)
      ndir += cross(nodes[r.nodes[0]].point, nodes[r.nodes[i]].point, nodes[r.nodes[i + 1]].point);
    if (mag2(ndir) <= k_area_eps) bevel_error("bevel produces a zero-area face");
  }
  // The clipped solid must still enclose volume.
  double volume = 0.0;
  auto add_volume = [&](CArrayView<int> face_nodes) {
    const Point& p0 = nodes[face_nodes[0]].point;
    for_intL(i, 1, face_nodes.num() - 1)
      volume += double(dot(p0, cross(nodes[face_nodes[i]].point, nodes[face_nodes[i + 1]].point)));
  };
  for (const FaceResult& r : results) add_volume(r.nodes);
  for (const BevelFace& bf : bevel_faces) add_volume(bf.nodes);
  if (abs(volume) <= k_vol_eps) bevel_error("bevel removes all volume");

  // Prune nodes that no output face references.
  Set<int> used_nodes;
  for (const FaceResult& r : results)
    for (int nid : r.nodes) used_nodes.add(nid);
  for (const BevelFace& bf : bevel_faces)
    for (int nid : bf.nodes) used_nodes.add(nid);

  // Nodes whose independently computed positions coincide up to rounding describe one physical vertex.
  Array<int> node_list;
  for (int nid : used_nodes) node_list.push(nid);
  UnionFind<int> uf;
  const float merge_tol2 = merge_tol * merge_tol;
  for_int(i, node_list.num())
    for_intL(j, i + 1, node_list.num()) {
      const int a = node_list[i], b = node_list[j];
      if (dist2(nodes[a].point, nodes[b].point) <= merge_tol2) uf.unify(a, b);
    }
  Map<int, int> node_remap;
  for (int nid : node_list) {
    const int label = uf.get_label(nid);
    node_remap.enter(nid, label);
    if (nodes[nid].orig_vid) nodes[label].orig_vid = nodes[nid].orig_vid;
  }
  for (FaceResult& r : results) {
    for (int& nid : r.nodes) nid = node_remap.get(nid);
    dedupe_ring(r.nodes);
  }
  for (BevelFace& bf : bevel_faces) {
    for (int& nid : bf.nodes) nid = node_remap.get(nid);
    dedupe_ring(bf.nodes);
  }
  Set<int> merged_nodes;
  for (const FaceResult& r : results)
    for (int nid : r.nodes) merged_nodes.add(nid);
  for (const BevelFace& bf : bevel_faces)
    for (int nid : bf.nodes) merged_nodes.add(nid);

  // Snapshot strings and flags of the edges about to be destroyed.
  struct EdgeInfo {
    unique_ptr<char[]> string;
    FlagMask flags;
  };
  Map<int64_t, EdgeInfo> edge_info;
  for (Face f : affected_faces)
    for (Edge e : edges(f)) {
      const int64_t key = edge_packed(*this, e);
      if (!edge_info.contains(key)) edge_info.enter(key, EdgeInfo{make_unique_c_string(get_string(e)), flags(e)});
    }

  // Rebuild the mesh.  Untouched faces and vertices keep their handles.
  std::ostream* const os = _os;
  _os = nullptr;
  Set<Vertex> used_vertices;
  for (Face f : faces())
    if (!affected_faces.contains(f))
      for (Vertex v : vertices(f)) used_vertices.add(v);
  for (int nid : merged_nodes)
    if (nodes[nid].orig_vid) used_vertices.add(id_vertex(nodes[nid].orig_vid));
  Array<Vertex> dead_vertices;
  for (Vertex v : vertices())
    if (!used_vertices.contains(v)) dead_vertices.push(v);

  Array<Face> old_faces(affected_faces.num());
  {
    int i = 0;
    for (Face f : ordered_faces())
      if (affected_faces.contains(f)) old_faces[i++] = f;
  }
  for (Face f : old_faces) destroy_face(f);
  for (Vertex v : dead_vertices) destroy_vertex(v);

  Map<int, Vertex> node_vertex;
  for (int nid : merged_nodes) {
    const NodeData& nd = nodes[nid];
    Vertex v;
    if (nd.orig_vid) {
      v = id_vertex(nd.orig_vid);
    } else {
      v = create_vertex();
      set_point(v, nd.point);
    }
    node_vertex.enter(nid, v);
  }

  struct NewFace {
    Array<Vertex> verts;
    int orig_face_id;
    int64_t edge_key;
    const FaceResult* result;
  };
  Array<NewFace> new_faces;
  for (const FaceResult& r : results) {
    NewFace nf;
    for (int nid : r.nodes) nf.verts.push(node_vertex.get(nid));
    nf.orig_face_id = r.face_id;
    nf.edge_key = 0;
    nf.result = &r;
    new_faces.push(std::move(nf));
  }
  for (const BevelFace& bf : bevel_faces) {
    NewFace nf;
    for (int nid : bf.nodes) nf.verts.push(node_vertex.get(nid));
    nf.orig_face_id = 0;
    nf.edge_key = bf.edge_key;
    nf.result = nullptr;
    new_faces.push(std::move(nf));
  }

  for (NewFace& nf : new_faces) {
    Face fn = create_face(nf.verts);
    if (nf.orig_face_id) {
      string fs = nf.result->face_string;
      if (!fs.empty()) fs.push_back(' ');
      fs += sform("source_face=%d", nf.orig_face_id);
      set_string(fn, fs.c_str());
      if (nf.result->has_uv) {
        const Vec3<Point>& tri = nf.result->tri;
        const Vec3<Uv>& uvs = nf.result->uvs;
        for_int(i, nf.verts.num()) {
          const int nid = nf.result->nodes[i];
          const Bary bary = bary_coords(nodes[nid].point, tri[0], tri[1], tri[2]);
          const Uv uv = interp(uvs[0], uvs[1], uvs[2], Vec3<float>(bary));
          string uvs_str;
          update_string(corner(nf.verts[i], fn), "uv", csform_vec(uvs_str, uv));
        }
      }
    } else {
      const int a = int(uint32_t(nf.edge_key >> 32)), b = int(uint32_t(nf.edge_key));
      set_string(fn, sform("source_edge=(%d %d)", a, b).c_str());
    }
  }

  // Restore strings and flags of edges recreated with their original endpoints.
  for (auto& [key, info] : edge_info) {
    const Vertex u = id_retrieve_vertex(int(uint32_t(key >> 32)));
    const Vertex v = id_retrieve_vertex(int(uint32_t(key)));
    if (!u || !v) continue;
    if (Edge e = query_edge(u, v)) {
      if (info.string) set_string(e, info.string.get());
      flags(e) = info.flags;
    }
  }
  ok();

  // Record the whole edit as one replayable line referencing the mesh state at call start.
  if (os) {
    _os = os;
    *_os << sform("Bevl %.9g", width);
    for (int64_t key : sel_keys) *_os << ' ' << int(uint32_t(key >> 32)) << ' ' << int(uint32_t(key));
    *_os << '\n';
  }
}

}  // namespace hh

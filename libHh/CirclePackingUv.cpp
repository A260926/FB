// -*- C++ -*-  Copyright (c) Microsoft Corporation; see LICENSE.
#include "libHh/CirclePackingUv.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>
#include <queue>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace hh {

namespace {

[[noreturn]] void development_error(const std::string& what) {
  throw std::runtime_error("make_circle_packing_uv: " + what);
}

// Indexed mesh topology (local indices ordered by increasing original vertex id).
struct UvTopology {
  std::vector<int> ids;                          // local -> original id
  std::map<int, int> local_of;                   // original id -> local
  std::vector<std::array<int, 3>> triangles;     // local indices in face (CCW) order
  std::vector<std::array<int, 3>> triangle_faces;  // original face ids
  struct EdgeRec {
    int l0, l1;                    // local index, l0 < l1
    std::array<int, 2> faces;      // triangle indices; faces[1] = -1 if boundary
  };
  std::vector<EdgeRec> edges;
  std::vector<int> edge_of_triangle_corner;  // triangle*3 + k -> edge index opposite? (store edge between k and k+1)
  std::vector<std::vector<int>> triangles_of_edge;
};

UvTopology build_topology(const GMesh& mesh) {
  UvTopology topo;
  for (Vertex v : mesh.vertices()) topo.ids.push_back(mesh.vertex_id(v));
  std::sort(topo.ids.begin(), topo.ids.end());
  for (size_t i = 0; i < topo.ids.size(); ++i) topo.local_of.emplace(topo.ids[i], int(i));
  std::map<std::pair<int, int>, int> edge_index;
  for (Face f : mesh.faces()) {
    Array<Vertex> va;
    mesh.get_vertices(f, va);
    std::array<int, 3> t;
    for (int k = 0; k < 3; ++k) t[k] = topo.local_of.at(mesh.vertex_id(va[k]));
    topo.triangles.push_back(t);
    topo.triangle_faces.push_back({mesh.face_id(f), 0, 0});
    topo.edge_of_triangle_corner.resize(topo.triangles.size() * 3);
    for (int k = 0; k < 3; ++k) {
      int a = t[k], b = t[(k + 1) % 3];
      std::pair<int, int> key = a < b ? std::make_pair(a, b) : std::make_pair(b, a);
      auto it = edge_index.find(key);
      int ei;
      if (it == edge_index.end()) {
        ei = int(topo.edges.size());
        topo.edges.push_back({key.first, key.second, {-1, -1}});
        edge_index.emplace(key, ei);
      } else {
        ei = it->second;
      }
      topo.edge_of_triangle_corner[size_t(topo.triangles.size() - 1) * 3 + k] = ei;
      auto& fr = topo.edges[ei].faces;
      if (fr[0] < 0) {
        fr[0] = int(topo.triangles.size() - 1);
      } else if (fr[1] < 0) {
        fr[1] = int(topo.triangles.size() - 1);
      } else {
        development_error("edge with more than two incident faces");
      }
    }
  }
  topo.triangles_of_edge.resize(topo.edges.size());
  for (size_t ei = 0; ei < topo.edges.size(); ++ei)
    for (int k = 0; k < 2; ++k)
      if (topo.edges[ei].faces[k] >= 0) topo.triangles_of_edge[ei].push_back(topo.edges[ei].faces[k]);
  return topo;
}

std::string vec2_string(double x, double y) {
  char buffer[128];
  std::snprintf(buffer, sizeof buffer, "(%.17g %.17g)", x, y);
  return buffer;
}

}  // namespace

PackingUvReport make_circle_packing_uv(const GMesh& source, const PackingInput& input, GMesh& output,
                                       const PackingOptions& options) {
  if (&source == &output) throw std::invalid_argument("make_circle_packing_uv: source and output must differ");
  // The metric constructor performs all input validation and snapshots the topology and data; a bad input throws
  // std::invalid_argument before anything is modified.
  CirclePackingMetric metric(source, input);
  const PackingSolution solution = metric.solve(options);
  if (!solution.converged) throw std::runtime_error("make_circle_packing_uv: circle packing did not converge");
  const std::vector<int>& ids = metric.vertex_ids();
  const int nv = int(ids.size());
  std::vector<double> r(nv);
  for (int i = 0; i < nv; ++i) r[i] = std::exp(solution.log_radii[i]);
  // Intrinsic edge lengths from the committed solution, recomputed here from the published radii.  Each undirected
  // edge uses the cosine stored in the input (looked up by ascending original ids).
  std::map<std::pair<int, int>, double> metric_length;
  for (Edge e : source.edges()) {
    const int id0 = source.vertex_id(source.vertex1(e));
    const int id1 = source.vertex_id(source.vertex2(e));
    const int lo = std::min(id0, id1), hi = std::max(id0, id1);
    const double ri = std::exp(solution.log_radii[size_t(std::lower_bound(ids.begin(), ids.end(), lo) - ids.begin())]);
    const double rj = std::exp(solution.log_radii[size_t(std::lower_bound(ids.begin(), ids.end(), hi) - ids.begin())]);
    const auto cit = input.edge_cosines.find({lo, hi});
    if (cit == input.edge_cosines.end()) development_error("missing edge cosine");
    const double c = cit->second;
    metric_length[{lo, hi}] = std::sqrt(ri * ri + rj * rj + 2.0 * c * ri * rj);
  }
  const UvTopology topo = build_topology(source);
  if (int(topo.triangles.size()) != source.num_faces() || int(topo.ids.size()) != nv)
    development_error("topology changed under the metric");
  // Boundary half-edges: a directed edge (v, w) that appears in a face and whose reverse does not.
  std::map<std::pair<int, int>, int> directed_face;
  for (size_t t = 0; t < topo.triangles.size(); ++t)
    for (int k = 0; k < 3; ++k) directed_face[{topo.triangles[t][k], topo.triangles[t][(k + 1) % 3]}] = int(t);
  int anchor = -1;
  int anchor_next = -1;
  int anchor_face = -1;
  for (size_t t = 0; t < topo.triangles.size(); ++t) {
    for (int k = 0; k < 3; ++k) {
      int a = topo.triangles[t][k], b = topo.triangles[t][(k + 1) % 3];
      if (directed_face.count({b, a})) continue;  // interior half-edge (has an opposite)
      // Boundary half-edge a -> b; prefer the one whose tail has the smallest original id.
      if (anchor < 0 || ids[a] < ids[anchor] || (ids[a] == ids[anchor] && ids[b] < ids[anchor_next])) {
        anchor = a;
        anchor_next = b;
        anchor_face = int(t);
      }
    }
  }
  if (anchor < 0) development_error("no boundary edge found");
  auto edge_len = [&](int a, int b) {
    int ia = ids[a], ib = ids[b];
    auto it = metric_length.find({std::min(ia, ib), std::max(ia, ib)});
    if (it == metric_length.end()) development_error("missing metric edge length");
    return it->second;
  };
  std::vector<std::array<double, 2>> uv(nv, {std::numeric_limits<double>::quiet_NaN(), 0.0});
  std::vector<char> placed(nv, 0);
  auto place_from_edge = [&](int a, int b, int c) {
    // Place c given placed a, b, with triangle (a, b, c) in CCW face order (positive orientation).
    const double dab = edge_len(a, b), dac = edge_len(a, c), dbc = edge_len(b, c);
    if (!(dab > 0.0) || !(dac > 0.0) || !(dbc > 0.0)) development_error("non-positive edge length");
    const double ux = (uv[b][0] - uv[a][0]) / dab, uy = (uv[b][1] - uv[a][1]) / dab;
    const double x = (dab * dab + dac * dac - dbc * dbc) / (2.0 * dab);
    double y2 = dac * dac - x * x;
    if (y2 < 0.0 && y2 > -1e-9 * std::max(1.0, dac * dac)) y2 = 0.0;
    if (!(y2 >= 0.0) || !std::isfinite(y2)) development_error("triangle inequality violated in development");
    const double y = std::sqrt(y2);
    uv[c][0] = uv[a][0] + x * ux - y * uy;  // left normal (-uy, ux)
    uv[c][1] = uv[a][1] + x * uy + y * ux;
    placed[c] = 1;
  };
  auto verify_face = [&](int t) -> bool {
    // For every corner, recompute it from the other two along the CCW path and require agreement with the stored uv;
    // this checks closure around cycles, not just a spanning tree.
    const auto& tri = topo.triangles[t];
    const double tol = 1e-5 * std::max(1.0, [&] {
      double m = 0.0;
      for (int k = 0; k < 3; ++k) m = std::max(m, std::abs(uv[tri[k]][0]) + std::abs(uv[tri[k]][1]));
      return m;
    }());
    for (int k = 0; k < 3; ++k) {
      int a = tri[k], b = tri[(k + 1) % 3], c = tri[(k + 2) % 3];
      const double dab = edge_len(a, b), dac = edge_len(a, c), dbc = edge_len(b, c);
      const double ux = (uv[b][0] - uv[a][0]) / dab, uy = (uv[b][1] - uv[a][1]) / dab;
      const double x = (dab * dab + dac * dac - dbc * dbc) / (2.0 * dab);
      double y2 = dac * dac - x * x;
      if (y2 < 0.0 && y2 > -1e-9 * std::max(1.0, dac * dac)) y2 = 0.0;
      if (!(y2 >= 0.0)) return false;
      const double y = std::sqrt(y2);
      const double cx = uv[a][0] + x * ux - y * uy;
      const double cy = uv[a][1] + x * uy + y * ux;
      if (std::abs(cx - uv[c][0]) > tol || std::abs(cy - uv[c][1]) > tol) return false;
    }
    return true;
  };
  // Seed with the anchor boundary edge on the positive X axis (interior to the left of anchor -> next).
  uv[anchor] = {0.0, 0.0};
  placed[anchor] = 1;
  uv[anchor_next] = {edge_len(anchor, anchor_next), 0.0};
  placed[anchor_next] = 1;
  {
    const auto& tri = topo.triangles[anchor_face];
    int third = -1;
    for (int k = 0; k < 3; ++k)
      if (tri[k] != anchor && tri[k] != anchor_next) third = tri[k];
    if (third < 0) development_error("degenerate seed face");
    // (anchor, anchor_next) is a directed face edge, so (anchor, anchor_next, third) is the CCW face order and the
    // third vertex belongs to the left of the positive X axis.
    place_from_edge(anchor, anchor_next, third);
  }
  // Breadth-first development across all faces; already placed vertices are verified, never silently discarded.
  std::vector<char> done(topo.triangles.size(), 0);
  std::queue<int> queue;
  auto enqueue_neighbors = [&](int t) {
    for (int k = 0; k < 3; ++k) {
      int ei = topo.edge_of_triangle_corner[size_t(t) * 3 + k];
      for (int nt : topo.triangles_of_edge[ei])
        if (nt != t && !done[nt]) {
          done[nt] = 1;
          queue.push(nt);
        }
    }
  };
  done[anchor_face] = 1;
  enqueue_neighbors(anchor_face);
  while (!queue.empty()) {
    int t = queue.front();
    queue.pop();
    const auto& tri = topo.triangles[t];
    int nplaced = 0, unplaced = -1, first_placed = -1, second_placed = -1;
    for (int k = 0; k < 3; ++k) {
      if (placed[tri[k]]) {
        ++nplaced;
        if (first_placed < 0)
          first_placed = k;
        else
          second_placed = k;
      } else {
        unplaced = k;
      }
    }
    if (nplaced == 3) {
      if (!verify_face(t)) development_error("development does not close around an already-placed vertex");
    } else if (nplaced == 2) {
      // Order the two placed corners along the face's CCW direction so the third goes to its left.
      int k0 = first_placed, k1 = second_placed;
      int a = tri[k0], b = tri[k1];
      if ((k0 + 1) % 3 != k1 && (k1 + 1) % 3 != k0) development_error("inconsistent face during development");
      // If the unplaced corner follows a in CCW order, then in triangle (a, b, c) with c the third, place c from (a,b).
      int c = tri[unplaced];
      // Determine whether the face order has a -> b -> c or a -> c -> b.
      int idx_a = k0;
      int next_of_a = tri[(idx_a + 1) % 3];
      if (next_of_a == b) {
        place_from_edge(a, b, c);
      } else {
        place_from_edge(b, a, c);
      }
    } else if (nplaced == 1) {
      // Should not happen in a connected triangulated mesh that started from a face; guard anyway.
      development_error("disconnected development frontier");
    }
    enqueue_neighbors(t);
  }
  // All faces must have been developed.
  for (size_t t = 0; t < topo.triangles.size(); ++t)
    if (!done[t]) development_error("face not reached during development");
  for (int v = 0; v < nv; ++v)
    if (!placed[v]) development_error("vertex not placed during development");
  // Independent checks over every edge and every face using the final coordinates.
  double max_err = 0.0;
  for (const auto& e : topo.edges) {
    const double du = uv[e.l0][0] - uv[e.l1][0], dv = uv[e.l0][1] - uv[e.l1][1];
    const double l_uv = std::sqrt(du * du + dv * dv);
    const double l_m = edge_len(e.l0, e.l1);
    max_err = std::max(max_err, std::abs(l_uv - l_m) / std::max(1.0, l_m));
  }
  if (!(max_err <= 1e-5)) development_error("developed edge lengths do not match the metric");
  for (size_t t = 0; t < topo.triangles.size(); ++t) {
    const auto& tri = topo.triangles[t];
    const double ax = uv[tri[0]][0], ay = uv[tri[0]][1];
    const double bx = uv[tri[1]][0], by = uv[tri[1]][1];
    const double cx = uv[tri[2]][0], cy = uv[tri[2]][1];
    const double area2 = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
    if (!(area2 > 0.0) || !std::isfinite(area2)) development_error("face with non-positive oriented area");
    if (!verify_face(int(t))) development_error("development does not close");
  }
  for (int v = 0; v < nv; ++v)
    if (!std::isfinite(uv[v][0]) || !std::isfinite(uv[v][1])) development_error("non-finite uv");
  // Everything verified: publish an independent copy, then overwrite uv and add cp_radius.
  GMesh result;
  result.copy(source);
  for (int i = 0; i < nv; ++i) {
    Vertex v = result.id_vertex(ids[i]);
    result.update_string(v, "uv", vec2_string(uv[i][0], uv[i][1]).c_str());
  }
  for (Face f : result.faces())
    for (Corner c : result.corners(f)) {
      int id = result.vertex_id(result.corner_vertex(c));
      auto it = topo.local_of.find(id);
      if (it == topo.local_of.end()) development_error("output vertex outside the input");
      result.update_string(c, "uv", vec2_string(uv[it->second][0], uv[it->second][1]).c_str());
    }
  for (int i = 0; i < nv; ++i) {
    char buffer[64];
    std::snprintf(buffer, sizeof buffer, "(%.17g)", r[i]);
    result.update_string(result.id_vertex(ids[i]), "cp_radius", buffer);
  }
  output = std::move(result);
  PackingUvReport report;
  report.metric = solution;
  report.uv.resize(nv);
  for (int i = 0; i < nv; ++i) report.uv[i] = uv[i];
  report.max_relative_edge_error = max_err;
  return report;
}

}  // namespace hh

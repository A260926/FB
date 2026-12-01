// -*- C++ -*-  Copyright (c) Microsoft Corporation; see LICENSE.
#include "libHh/CirclePackingMetric.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace hh {

namespace {

constexpr double k_pi = 3.141592653589793238462643383279502884;
constexpr double k_two_pi = 2.0 * k_pi;
constexpr double k_u_limit = 25.0;
constexpr double k_r_min = 1e-4;
constexpr double k_r_max = 1e4;

[[noreturn]] void bad_input(const std::string& what) { throw std::invalid_argument("CirclePackingMetric: " + what); }

}  // namespace

// Evaluate the curvature vector K(u) for local-indexed log radii u.  Each triangle contributes its three corner
// angles computed from its three side lengths; no cached lengths or angles are ever reused across a radius update.
void CirclePackingMetric::curvatures_into(const std::vector<double>& u, std::vector<double>& curvature) const {
  const int nv = int(_vertex_ids.size());
  const int nt = int(_triangles.size());
  const int ne = int(_edges.size());
  curvature.assign(nv, 0.0);
  std::vector<double> len(ne);
  for (int ei = 0; ei < ne; ++ei) {
    const EdgeInfo& e = _edges[ei];
    const double ri = std::exp(u[e.v0]), rj = std::exp(u[e.v1]);
    double l2 = ri * ri + rj * rj + 2.0 * e.cosine * ri * rj;
    if (!(l2 > 0.0)) l2 = std::numeric_limits<double>::min();
    len[ei] = std::sqrt(l2);
  }
  for (int t = 0; t < nt; ++t) {
    const std::array<int, 3>& tv = _triangles[t];
    const std::array<int, 3>& te = _triangle_edges[t];
    const double la = len[te[0]], lb = len[te[1]], lc = len[te[2]];
    const double ll[3] = {la, lb, lc};
    for (int k = 0; k < 3; ++k) {
      // Corner k of the triangle; te[k] is its opposite side, te[(k+1)%3] and te[(k+2)%3] are the adjacent sides.
      const double a = ll[k];
      const double b = ll[(k + 1) % 3];
      const double c = ll[(k + 2) % 3];
      double cosang = (b * b + c * c - a * a) / (2.0 * b * c);
      cosang = cosang < -1.0 ? -1.0 : (cosang > 1.0 ? 1.0 : cosang);
      curvature[tv[k]] += std::acos(cosang);
    }
  }
  for (int v = 0; v < nv; ++v) curvature[v] = (_is_boundary[v] ? k_pi : k_two_pi) - curvature[v];
}

CirclePackingMetric::CirclePackingMetric(const GMesh& mesh, const PackingInput& input) {
  // --- Topology validation and local indexing (increasing original vertex id).
  if (mesh.num_vertices() == 0 || mesh.num_faces() == 0) bad_input("empty mesh");
  std::vector<int> ids;
  ids.reserve(mesh.num_vertices());
  for (Vertex v : mesh.vertices()) ids.push_back(mesh.vertex_id(v));
  std::sort(ids.begin(), ids.end());
  for (size_t i = 1; i < ids.size(); ++i)
    if (ids[i] == ids[i - 1]) bad_input("duplicate vertex id");
  _vertex_ids = ids;
  _id_to_local.clear();
  for (size_t i = 0; i < ids.size(); ++i) _id_to_local.emplace(ids[i], int(i));
  const int nv = int(ids.size());
  // A topological disk has V - E + F = 1, hence E = 3V - 3 and F = 2V - 4.  Check for a one-hole triangulated disk
  // after the face and edge tables are built; here only bound the face count so that the sparse structures remain
  // O(V) even for adversarial input.
  if (mesh.num_faces() > 2 * nv - 4) bad_input("too many faces for a triangulated disk");
  if (!mesh.is_nice()) bad_input("non-manifold or non-nice mesh");
  std::vector<std::array<int, 3>> tris;
  tris.reserve(mesh.num_faces());
  for (Face f : mesh.faces()) {
    if (!mesh.is_triangle(f)) bad_input("non-triangular face");
    Array<Vertex> va;
    mesh.get_vertices(f, va);
    std::array<int, 3> t;
    for (int k = 0; k < 3; ++k) {
      auto lit = _id_to_local.find(mesh.vertex_id(va[k]));
      if (lit == _id_to_local.end()) bad_input("face vertex outside mesh");
      t[k] = lit->second;
    }
    if (t[0] == t[1] || t[1] == t[2] || t[2] == t[0]) bad_input("degenerate face");
    const Point& p0 = mesh.point(va[0]);
    const Point& p1 = mesh.point(va[1]);
    const Point& p2 = mesh.point(va[2]);
    for (const Point* p : {&p0, &p1, &p2})
      if (!std::isfinite((*p)[0]) || !std::isfinite((*p)[1]) || !std::isfinite((*p)[2]))
        bad_input("non-finite vertex position");
    const Vector e1 = p1 - p0, e2 = p2 - p0;
    const Vector cr = cross(e1, e2);
    const double area2 = double(cr[0]) * double(cr[0]) + double(cr[1]) * double(cr[1]) + double(cr[2]) * double(cr[2]);
    if (!(area2 > 0.0)) bad_input("degenerate (zero-area) triangle");
    tris.push_back(t);
  }
  const int nt = int(tris.size());
  // Build the undirected edge table from the triangles, with a sparse local-pair hash.
  std::map<std::pair<int, int>, int> edge_index;
  std::vector<EdgeInfo> edges;
  std::vector<std::array<int, 3>> tri_edges;
  tri_edges.reserve(tris.size());
  std::map<std::pair<int, int>, int> directed_count;
  for (const auto& t : tris)
    for (int k = 0; k < 3; ++k) ++directed_count[{t[k], t[(k + 1) % 3]}];
  for (const auto& kv : directed_count) {
    // Each directed edge bounds at most one face; two faces on the same side is non-manifold or misoriented.  A
    // directed edge with no reverse is a boundary edge (valid).
    if (kv.second != 1) bad_input("inconsistent face orientation");
    auto rit = directed_count.find({kv.first.second, kv.first.first});
    if (rit != directed_count.end() && rit->second != 1) bad_input("inconsistent face orientation");
  }
  for (const auto& t : tris) {
    std::array<int, 3> eids;
    for (int k = 0; k < 3; ++k) {
      int a = t[k], b = t[(k + 1) % 3];
      std::pair<int, int> key = a < b ? std::make_pair(a, b) : std::make_pair(b, a);
      auto it = edge_index.find(key);
      int ei;
      if (it == edge_index.end()) {
        if (int(edges.size()) >= 3 * nv - 3) bad_input("too many edges for a disk");
        ei = int(edges.size());
        edges.push_back({key.first, key.second, 0.0});
        edge_index.emplace(key, ei);
      } else {
        ei = it->second;
      }
      eids[k] = ei;
    }
    // eids[k] is the edge (t[k], t[k+1]); the edge opposite corner k is eids[(k+1)%3].
    tri_edges.push_back({eids[1], eids[2], eids[0]});
  }
  const int ne = int(edges.size());
  // Euler characteristic of the triangulated surface: V - E + F must be 1 for a one-boundary disk.
  if (nv - ne + nt != 1) bad_input("topology is not a triangulated disk");
  _triangles = std::move(tris);
  _triangle_edges = std::move(tri_edges);
  _edges = std::move(edges);
  // Per-vertex edge adjacency (sparse; O(V) total).
  _edge_by_vertex.assign(nv, {});
  for (int ei = 0; ei < ne; ++ei) {
    _edge_by_vertex[_edges[ei].v0].push_back(ei);
    _edge_by_vertex[_edges[ei].v1].push_back(ei);
  }
  for (int v = 0; v < nv; ++v) {
    // Every vertex belongs to a face (no isolated vertices).  This is implied by the Euler check plus single-loop
    // boundary verification below only for connected input, so check the degree explicitly.
    if (_edge_by_vertex[v].empty()) bad_input("isolated vertex");
  }
  // Boundary: edges with one incident face.  They must form a single simple loop.
  std::vector<char> is_boundary_edge(ne, 0);
  _is_boundary.assign(nv, 0);
  for (int ei = 0; ei < ne; ++ei) {
    const auto& e = _edges[ei];
    const auto key = std::make_pair(e.v0, e.v1);
    // An edge appears once in the directed counts per direction when interior, and once total when boundary.
    const int dirs = int(directed_count.count({e.v0, e.v1})) + int(directed_count.count({e.v1, e.v0}));
    if (dirs != 1 && dirs != 2) bad_input("edge with wrong number of incident faces");
    if (dirs == 1) {
      is_boundary_edge[ei] = 1;
      _is_boundary[e.v0] = 1;
      _is_boundary[e.v1] = 1;
    }
    (void)key;
  }
  int bnd_edges = 0, bnd_vertices = 0;
  std::vector<int> bcount(nv, 0);
  for (int ei = 0; ei < ne; ++ei)
    if (is_boundary_edge[ei]) {
      ++bnd_edges;
      ++bcount[_edges[ei].v0];
      ++bcount[_edges[ei].v1];
    }
  if (bnd_edges == 0) bad_input("closed mesh (no boundary)");
  for (int v = 0; v < nv; ++v) {
    if (!bcount[v]) continue;
    ++bnd_vertices;
    if (bcount[v] != 2) bad_input("boundary vertex not on a single simple loop");
  }
  if (bnd_edges != bnd_vertices) bad_input("not a simple boundary loop");
  {
    int start = -1;
    for (int v = 0; v < nv; ++v)
      if (bcount[v]) {
        start = v;
        break;
      }
    int prev = -1, cur = start, steps = 0;
    for (;;) {
      int nxt = -1;
      for (int ei : _edge_by_vertex[cur]) {
        if (!is_boundary_edge[ei]) continue;
        int w = _edges[ei].v0 == cur ? _edges[ei].v1 : _edges[ei].v0;
        if (w == prev) continue;
        if (nxt != -1 && prev != -1) bad_input("boundary branch");
        if (nxt == -1) nxt = w;
      }
      if (nxt == -1) bad_input("broken boundary loop");
      prev = cur;
      cur = nxt;
      ++steps;
      if (cur == start) break;
      if (steps > bnd_vertices + 1) bad_input("boundary loop does not close");
    }
    if (steps != bnd_vertices) bad_input("boundary loop does not visit every boundary vertex");
  }
  // Snapshot and validate radii in [1e-4, 1e4].
  if (int(input.radii.size()) != nv) bad_input("radii do not cover exactly every vertex");
  _u0.assign(nv, 0.0);
  for (int v = 0; v < nv; ++v) {
    auto it = input.radii.find(ids[v]);
    if (it == input.radii.end()) bad_input("missing radius for vertex");
    const double r = it->second;
    if (!std::isfinite(r) || r < k_r_min || r > k_r_max) bad_input("radius out of range [1e-4,1e4]");
    _u0[v] = std::log(r);
  }
  {
    double mean = 0.0;
    for (double x : _u0) mean += x;
    mean /= nv;
    for (double& x : _u0) x -= mean;
  }
  // Snapshot and validate edge cosines in [0, 1].
  if (int(input.edge_cosines.size()) != ne) bad_input("edge_cosines do not cover exactly every edge");
  for (int ei = 0; ei < ne; ++ei) {
    const int id0 = ids[_edges[ei].v0], id1 = ids[_edges[ei].v1];
    auto it = input.edge_cosines.find({std::min(id0, id1), std::max(id0, id1)});
    if (it == input.edge_cosines.end()) bad_input("missing edge cosine");
    const double c = it->second;
    if (!std::isfinite(c) || c < 0.0 || c > 1.0) bad_input("edge cosine out of range [0,1]");
    _edges[ei].cosine = c;
  }
  // Snapshot boundary targets (each in (0, pi), sum 2*pi) and zero interior targets.
  _target.assign(nv, 0.0);
  if (int(input.boundary_curvatures.size()) != bnd_vertices)
    bad_input("boundary_curvatures do not cover exactly every boundary vertex");
  double sum_boundary = 0.0;
  for (int v = 0; v < nv; ++v) {
    if (!_is_boundary[v]) continue;
    auto it = input.boundary_curvatures.find(ids[v]);
    if (it == input.boundary_curvatures.end()) bad_input("missing boundary curvature");
    const double k = it->second;
    if (!std::isfinite(k) || !(k > 0.0) || !(k < k_pi)) bad_input("boundary curvature not strictly in (0, pi)");
    _target[v] = k;
    sum_boundary += k;
  }
  if (std::abs(sum_boundary - k_two_pi) > 1e-10) bad_input("boundary target curvatures do not sum to 2*pi");
}

void CirclePackingMetric::validate_log_radii(const std::vector<double>& u) const {
  if (u.size() != _vertex_ids.size()) bad_input("log-radii vector has wrong length");
  for (double x : u)
    if (!std::isfinite(x) || x < -k_u_limit || x > k_u_limit) bad_input("log radius outside [-25, 25]");
}

std::vector<double> CirclePackingMetric::curvatures(const std::vector<double>& log_radii) const {
  validate_log_radii(log_radii);
  std::vector<double> curvature;
  curvatures_into(log_radii, curvature);
  return curvature;
}

std::vector<double> CirclePackingMetric::jacobian_action(const std::vector<double>& log_radii,
                                                         const std::vector<double>& direction) const {
  validate_log_radii(log_radii);
  if (direction.size() != _vertex_ids.size()) bad_input("direction vector has wrong length");
  for (double x : direction)
    if (!std::isfinite(x) || std::abs(x) > 1e6) bad_input("direction entry non-finite or too large");
  return jacobian_into(log_radii, direction);
}

std::vector<double> CirclePackingMetric::jacobian_into(const std::vector<double>& log_radii,
                                                       const std::vector<double>& direction) const {
  // The Jacobian annihilates the constant direction (a common scaling of all radii leaves every angle unchanged), so
  // adding a constant to the direction does not change the result.  Removing the mean keeps the solver's iterates
  // from drifting in that null direction.
  std::vector<double> dir(direction);
  double dmean = 0.0;
  for (double x : dir) dmean += x;
  dmean /= double(dir.size());
  for (double& x : dir) x -= dmean;
  // Forward-mode analytic differentiation of the exact same primal evaluation used by curvatures(): propagate the
  // perturbation through each edge length, then through each triangle angle (all three side lengths may depend on the
  // triangle's three vertices), and finally negate and sum into the curvature.
  const int nv = int(_vertex_ids.size());
  const int nt = int(_triangles.size());
  const int ne = int(_edges.size());
  std::vector<double> len(ne, 0.0), dlen(ne, 0.0);
  for (int ei = 0; ei < ne; ++ei) {
    const EdgeInfo& e = _edges[ei];
    const double ri = std::exp(log_radii[e.v0]), rj = std::exp(log_radii[e.v1]);
    const double l2 = ri * ri + rj * rj + 2.0 * e.cosine * ri * rj;
    const double l = std::sqrt(std::max(l2, std::numeric_limits<double>::min()));
    len[ei] = l;
    const double d0 = (ri * ri + e.cosine * ri * rj) / l;
    const double d1 = (rj * rj + e.cosine * ri * rj) / l;
    dlen[ei] = d0 * dir[e.v0] + d1 * dir[e.v1];
  }
  std::vector<double> result(nv, 0.0);
  for (int t = 0; t < nt; ++t) {
    const std::array<int, 3>& tv = _triangles[t];
    const std::array<int, 3>& te = _triangle_edges[t];
    for (int k = 0; k < 3; ++k) {
      // a = side opposite corner k (te[k]); b, c = adjacent sides.
      const int ea = te[k], eb = te[(k + 1) % 3], ec = te[(k + 2) % 3];
      const double a = len[ea], b = len[eb], c = len[ec];
      const double da = dlen[ea], db = dlen[eb], dc = dlen[ec];
      const double num = b * b + c * c - a * a;
      const double den = 2.0 * b * c;
      double cosang = num / den;
      cosang = cosang < -1.0 ? -1.0 : (cosang > 1.0 ? 1.0 : cosang);
      const double dnum = 2.0 * b * db + 2.0 * c * dc - 2.0 * a * da;
      const double dden = 2.0 * (db * c + b * dc);
      const double dcos = dnum / den - num * dden / (den * den);
      const double s = std::sqrt(std::max(0.0, 1.0 - cosang * cosang));
      const double dang = s > 1e-15 ? -dcos / s : 0.0;
      result[tv[k]] -= dang;
    }
  }
  return result;
}

PackingSolution CirclePackingMetric::solve(const PackingOptions& options) const {
  if (!(options.tolerance >= 1e-10 && options.tolerance <= 1e-5))
    bad_input("tolerance out of range [1e-10, 1e-5]");
  if (options.max_iterations > 1000) bad_input("max_iterations out of range [0, 1000]");
  const int nv = int(_vertex_ids.size());
  PackingSolution sol;
  sol.vertex_ids = _vertex_ids;
  std::vector<double> u = _u0;
  std::vector<double> curvature;
  auto residual_of = [&](const std::vector<double>& kk) {
    double r = 0.0;
    for (int i = 0; i < nv; ++i) r = std::max(r, std::abs(kk[i] - _target[i]));
    return r;
  };
  curvatures_into(u, curvature);
  double res = residual_of(curvature);
  sol.residuals.push_back(res);
  unsigned accepted = 0;
  for (unsigned it = 0; it < options.max_iterations && res > options.tolerance; ++it) {
    // Right-hand side: target - K, with its (roundoff) mean removed because the constant direction is a null space of
    // the Jacobian (a common scaling of all radii leaves every angle unchanged).
    std::vector<double> r(nv);
    double rmean = 0.0;
    for (int i = 0; i < nv; ++i) {
      r[i] = _target[i] - curvature[i];
      rmean += r[i];
    }
    rmean /= nv;
    for (double& x : r) x -= rmean;
    // Solve J du = r on the mean-zero subspace.  J has the constant vector as an exact null space; we remove it by
    // projecting every matrix-vector product and constraining the correction to mean zero.  GMRES (restarted) is used
    // because the curvature Jacobian is not symmetric when the edge cosines differ; only sparse Jacobian actions and
    // dot products are needed.
    auto renormalise = [&](std::vector<double>& vec) {
      double mean = 0.0;
      for (double x : vec) mean += x;
      mean /= nv;
      for (double& x : vec) x -= mean;
    };
    constexpr int k_gmres_restart = 30;
    constexpr int k_gmres_max = 300;
    std::vector<double> du(nv, 0.0);
    {
      std::vector<double> x(nv, 0.0);
      bool ok = false;
      int total_iter = 0;
      while (total_iter < k_gmres_max) {
        std::vector<double> resid = r;
        std::vector<double> jx = jacobian_into(u, x);
        renormalise(jx);
        for (int i = 0; i < nv; ++i) resid[i] -= jx[i];
        renormalise(resid);
        double beta = 0.0;
        for (double v : resid) beta += v * v;
        beta = std::sqrt(beta);
        if (!std::isfinite(beta)) break;
        if (beta <= 1e-14 * std::max(1.0, [&] {
              double s2 = 0.0;
              for (double v : r) s2 += v * v;
              return std::sqrt(s2);
            }())) {
          ok = true;
          break;
        }
        const int m = std::min(k_gmres_restart, k_gmres_max - total_iter);
        std::vector<std::vector<double>> basis(size_t(m) + 1, std::vector<double>(nv, 0.0));
        for (int i = 0; i < nv; ++i) basis[0][i] = resid[i] / beta;
        std::vector<std::vector<double>> H(size_t(m) + 1, std::vector<double>(size_t(m), 0.0));
        std::vector<double> cs(std::size_t(m), 0.0), sn(std::size_t(m), 0.0), g(std::size_t(m) + 1, 0.0);
        g[0] = beta;
        int used = 0;
        for (int j = 0; j < m; ++j) {
          std::vector<double> w = jacobian_into(u, basis[j]);
          renormalise(w);
          for (int i = 0; i <= j; ++i) {
            double h = 0.0;
            for (int k = 0; k < nv; ++k) h += w[k] * basis[i][k];
            H[i][j] = h;
            for (int k = 0; k < nv; ++k) w[k] -= h * basis[i][k];
          }
          double wn = 0.0;
          for (double v : w) wn += v * v;
          wn = std::sqrt(wn);
          if (!std::isfinite(wn)) break;
          H[j + 1][j] = wn;
          if (wn > 0.0)
            for (int k = 0; k < nv; ++k) basis[j + 1][k] = w[k] / wn;
          // Apply previous Givens rotations.
          for (int i = 0; i < j; ++i) {
            const double t = cs[i] * H[i][j] + sn[i] * H[i + 1][j];
            H[i + 1][j] = -sn[i] * H[i][j] + cs[i] * H[i + 1][j];
            H[i][j] = t;
          }
          const double h0 = H[j][j], h1 = H[j + 1][j];
          const double rr = std::hypot(h0, h1);
          if (!(rr > 0.0)) break;
          cs[j] = h0 / rr;
          sn[j] = h1 / rr;
          H[j][j] = rr;
          H[j + 1][j] = 0.0;
          const double t = cs[j] * g[j];
          g[j + 1] = -sn[j] * g[j];
          g[j] = t;
          ++used;
          if (std::abs(g[j + 1]) <= 1e-13 * std::max(1.0, beta)) break;
        }
        if (used == 0) break;
        // Back substitution for the least-squares solution in the Krylov basis.
        std::vector<double> y(size_t(used), 0.0);
        for (int i = used - 1; i >= 0; --i) {
          double sum = g[i];
          for (int k = i + 1; k < used; ++k) sum -= H[i][k] * y[k];
          if (std::abs(H[i][i]) < 1e-300) {
            used = i;
            break;
          }
          y[i] = sum / H[i][i];
        }
        for (int j = 0; j < used; ++j)
          for (int k = 0; k < nv; ++k) x[k] += y[j] * basis[j][k];
        renormalise(x);
        total_iter += used;
        double gnorm = 0.0;
        for (int i = 0; i <= used; ++i) gnorm = std::max(gnorm, std::abs(g[i]));
        if (gnorm <= 1e-13) {
          ok = true;
          break;
        }
      }
      if (!ok && total_iter == 0) {
        // GMRES failed immediately: fall back to a scaled steepest-descent direction.
        std::vector<double> jr = jacobian_into(u, r);
        renormalise(jr);
        double jmax = 0.0;
        for (double v : jr) jmax = std::max(jmax, std::abs(v));
        if (!(jmax > 0.0) || !std::isfinite(jmax)) break;
        for (int i = 0; i < nv; ++i) jr[i] /= jmax;
        x.swap(jr);
      }
      du = x;
    }
    double dm = 0.0;
    for (double x : du) dm += x;
    dm /= nv;
    for (double& x : du) x -= dm;
    bool accepted_this = false;
    double step = 1.0;
    for (int ls = 0; ls < 60; ++ls) {
      std::vector<double> trial(nv);
      bool feasible = true;
      for (int i = 0; i < nv; ++i) {
        trial[i] = u[i] + step * du[i];
        if (!std::isfinite(trial[i]) || std::abs(trial[i]) > k_u_limit) {
          feasible = false;
          break;
        }
      }
      if (feasible) {
        // Recentre exactly first (mean(u) = 0 is the scale gauge; the metric is invariant to it), then evaluate K
        // once for the trial.  The accepted state, curvature, and residual therefore all come from this one u.
        double um = 0.0;
        for (double x : trial) um += x;
        um /= nv;
        for (double& x : trial) x -= um;
        bool finite_trial = true;
        for (double x : trial)
          if (!std::isfinite(x) || std::abs(x) > k_u_limit) finite_trial = false;
        if (finite_trial) {
          std::vector<double> tc;
          curvatures_into(trial, tc);
          const double tres = residual_of(tc);
          if (std::isfinite(tres) && tres < res - 1e-15) {
            u.swap(trial);
            curvature.swap(tc);
            res = tres;
            sol.residuals.push_back(res);
            ++accepted;
            accepted_this = true;
            break;
          }
        }
      }
      step *= 0.5;
    }
    if (!accepted_this) break;
  }
  sol.log_radii = u;
  sol.curvatures = curvature;
  sol.accepted_steps = accepted;
  sol.converged = res <= options.tolerance;
  return sol;
}

}  // namespace hh

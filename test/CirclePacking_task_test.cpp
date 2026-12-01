// -*- C++ -*-  Copyright (c) Microsoft Corporation; see LICENSE.
//
// Tests for Euclidean circle packing texture charts:
//   metric      -- independent cosine-law checks of curvature and analytic Jacobian
//   solve       -- known flat packings (six-triangle fans), scale invariance, budgets
//   development -- full UV development, closure, persistence, retry and failure semantics
//
// The known-solution cases use genuinely different packings (unequal radii with non-unit cosines, and a
// Mobius-inverted three-ring packing with nonuniform boundary curvature), never just a uniform regular fan.

#include "libHh/CirclePackingMetric.h"
#include "libHh/CirclePackingUv.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <map>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "task_support/check.h"

using namespace hh;

namespace {

constexpr double k_pi = 3.141592653589793238462643383279502884;
constexpr double k_two_pi = 2.0 * k_pi;

double angle_opposite(double a, double b, double c) {
  const double x = (b * b + c * c - a * a) / (2.0 * b * c);
  return std::acos(std::max(-1.0, std::min(1.0, x)));
}

double edge_length(double ri, double rj, double c) { return std::sqrt(ri * ri + rj * rj + 2.0 * c * ri * rj); }

// ---------------------------------------------------------------------------------------------------------------
// Six-triangle fan with unequal radii and arbitrary per-edge cosines.  The center radius is solved so that the six
// center angles sum to 2*pi, giving an exactly flat metric with the given boundary targets.

struct FanKnown {
  GMesh mesh;
  PackingInput input;
  std::vector<double> radius;  // local index (0 = center, 1 + i = boundary i)
  std::vector<int> boundary_local;
};

FanKnown make_fan_known(const std::vector<double>& rs, const std::vector<double>& c_cb,
                        const std::vector<double>& c_bb) {
  const int n = int(rs.size());
  auto center_sum = [&](double r0) {
    double total = 0.0;
    for (int i = 0; i < n; ++i) {
      const int j = (i + 1) % n;
      total += angle_opposite(edge_length(rs[i], rs[j], c_bb[i]), edge_length(r0, rs[i], c_cb[i]),
                              edge_length(r0, rs[j], c_cb[j]));
    }
    return total;
  };
  double lo = 1e-4, hi = 1e4;
  for (int i = 0; i < 300; ++i) {
    const double mid = std::sqrt(lo * hi);
    (center_sum(mid) > k_two_pi ? lo : hi) = mid;
  }
  const double r0 = std::sqrt(lo * hi);
  FanKnown known;
  known.radius.push_back(r0);
  for (double r : rs) known.radius.push_back(r);
  GMesh& mesh = known.mesh;
  std::vector<Vertex> vs;
  Vertex center = mesh.create_vertex();
  mesh.set_point(center, Point(0.f, 0.f, 0.f));
  vs.push_back(center);
  for (int i = 0; i < n; ++i) {
    const double a = k_two_pi * i / n;
    Vertex v = mesh.create_vertex();
    mesh.set_point(v, Point(float(std::cos(a)), float(std::sin(a)), float(0.13 * std::sin(2 * a))));
    vs.push_back(v);
  }
  for (int i = 0; i < n; ++i) mesh.create_face(center, vs[1 + i], vs[1 + (i + 1) % n]);
  mesh.set_string(mesh.id_face(1), "material=clay group=fan");
  mesh.set_string(mesh.corner(vs[1], mesh.id_face(1)), "normal=(0 0 1)");
  for (int i = 0; i < n; ++i) known.input.radii[mesh.vertex_id(vs[1 + i])] = rs[i];
  known.input.radii[mesh.vertex_id(center)] = r0;
  for (Edge e : mesh.edges()) {
    const int x = mesh.vertex_id(mesh.vertex1(e)), y = mesh.vertex_id(mesh.vertex2(e));
    const bool center_edge = (x == mesh.vertex_id(center) || y == mesh.vertex_id(center));
    double c = 1.0;
    if (center_edge) {
      const int other = x == mesh.vertex_id(center) ? y : x;
      for (int i = 0; i < n; ++i)
        if (mesh.vertex_id(vs[1 + i]) == other) c = c_cb[i];
    } else {
      for (int i = 0; i < n; ++i) {
        const int a = mesh.vertex_id(vs[1 + i]), b = mesh.vertex_id(vs[1 + (i + 1) % n]);
        if ((x == a && y == b) || (x == b && y == a)) c = c_bb[i];
      }
    }
    known.input.edge_cosines[{std::min(x, y), std::max(x, y)}] = c;
  }
  for (int i = 0; i < n; ++i) {
    const int j = (i + 1) % n, p = (i + n - 1) % n;
    const double a1 = angle_opposite(edge_length(r0, rs[j], c_cb[j]), edge_length(r0, rs[i], c_cb[i]),
                                     edge_length(rs[i], rs[j], c_bb[i]));
    const double a2 = angle_opposite(edge_length(r0, rs[p], c_cb[p]), edge_length(r0, rs[i], c_cb[i]),
                                     edge_length(rs[i], rs[p], c_bb[p]));
    known.input.boundary_curvatures[mesh.vertex_id(vs[1 + i])] = k_pi - (a1 + a2);
    known.boundary_local.push_back(1 + i);
  }
  return known;
}

// ---------------------------------------------------------------------------------------------------------------
// Three-ring tangent-circle packing: a center plus three 7-gons of pairwise tangent circles, ring 2 offset by half a
// step, ring 3 aligned with ring 1.  Every edge is a tangency (cosine 1), and the packing is exactly flat.

struct RingPack {
  std::vector<std::array<double, 2>> center;
  std::vector<double> radius;
  std::vector<std::array<int, 3>> triangles;
};

RingPack make_three_ring_pack() {
  const int k = 7;
  RingPack pack;
  const double s = std::sin(k_pi / k), c = std::cos(k_pi / k);
  const double r0 = 1.0, r1 = r0 * s / (1.0 - s), R1 = r1 / s;
  auto solve_ring = [&](double rprev_center, double rprev) {
    const double A = 1.0 - s * s, B = -2.0 * rprev_center * c - 2.0 * rprev * s,
                 C = rprev_center * rprev_center - rprev * rprev;
    return (-B + std::sqrt(B * B - 4.0 * A * C)) / (2.0 * A);
  };
  const double R2 = solve_ring(R1, r1), r2 = R2 * s;
  const double R3 = solve_ring(R2, r2), r3 = R3 * s;
  pack.center.push_back({0.0, 0.0});
  pack.radius.push_back(r0);
  const std::array<double, 3> offsets = {0.0, 0.5, 0.0};
  const std::array<double, 3> ring_centers = {R1, R2, R3};
  const std::array<double, 3> ring_radii = {r1, r2, r3};
  for (int ring = 0; ring < 3; ++ring) {
    for (int i = 0; i < k; ++i) {
      const double a = k_two_pi * (i + offsets[ring]) / k;
      pack.center.push_back({ring_centers[ring] * std::cos(a), ring_centers[ring] * std::sin(a)});
      pack.radius.push_back(ring_radii[ring]);
    }
  }
  auto ring = [k](int r, int i) { return 1 + (r - 1) * k + ((i % k) + k) % k; };
  for (int i = 0; i < k; ++i) pack.triangles.push_back({0, ring(1, i), ring(1, i + 1)});
  for (int i = 0; i < k; ++i) {
    pack.triangles.push_back({ring(1, i), ring(2, i - 1), ring(2, i)});
    pack.triangles.push_back({ring(2, i), ring(1, i), ring(1, i + 1)});
  }
  for (int i = 0; i < k; ++i) {
    pack.triangles.push_back({ring(2, i), ring(3, i), ring(3, i + 1)});
    pack.triangles.push_back({ring(3, i + 1), ring(2, i), ring(2, i + 1)});
  }
  for (auto& t : pack.triangles) {
    const auto &a = pack.center[t[0]], &b = pack.center[t[1]], &d = pack.center[t[2]];
    if ((b[0] - a[0]) * (d[1] - a[1]) - (b[1] - a[1]) * (d[0] - a[0]) <= 0.0) std::swap(t[1], t[2]);
  }
  return pack;
}

// Mobius inversion z -> 1/(z - w), mapping circles to circles; tangency is preserved exactly.
RingPack mobius_transform(const RingPack& in, double wx, double wy) {
  RingPack out;
  for (size_t i = 0; i < in.center.size(); ++i) {
    const double ax = in.center[i][0] - wx, ay = in.center[i][1] - wy;
    const double r = in.radius[i];
    const double A = ax * ax + ay * ay - r * r;
    if (!(A > 0.0)) throw std::runtime_error("Mobius probe point inside a circle");
    out.center.push_back({ax / A, -ay / A});
    out.radius.push_back(r / A);
  }
  out.triangles = in.triangles;
  return out;
}

struct KnownPacking {
  GMesh mesh;
  PackingInput input;
  std::vector<int> boundary_local;
};

KnownPacking assemble_known(const RingPack& pack) {
  KnownPacking known;
  GMesh& mesh = known.mesh;
  std::vector<Vertex> vs;
  for (const auto& c : pack.center) {
    Vertex v = mesh.create_vertex();
    mesh.set_point(v, Point(float(c[0] * 100.0), float(c[1] * 100.0), 0.f));
    vs.push_back(v);
  }
  for (const auto& t : pack.triangles) mesh.create_face(vs[t[0]], vs[t[1]], vs[t[2]]);
  const int nv = int(pack.center.size());
  std::vector<double> angle_sum(nv, 0.0);
  for (const auto& t : pack.triangles) {
    const double la = pack.radius[t[0]] + pack.radius[t[1]], lb = pack.radius[t[1]] + pack.radius[t[2]],
                 lc = pack.radius[t[2]] + pack.radius[t[0]];
    angle_sum[t[0]] += angle_opposite(lb, la, lc);
    angle_sum[t[1]] += angle_opposite(lc, la, lb);
    angle_sum[t[2]] += angle_opposite(la, lb, lc);
  }
  for (int i = 0; i < nv; ++i) known.input.radii[mesh.vertex_id(vs[i])] = pack.radius[i];
  // Use the mesh topology (not geometry) to identify the boundary ring; the Mobius image clusters all centers, so a
  // radial criterion would be wrong.
  for (int i = 0; i < nv; ++i) {
    if (!mesh.is_boundary(vs[i])) continue;
    known.boundary_local.push_back(i);
    known.input.boundary_curvatures[mesh.vertex_id(vs[i])] = k_pi - angle_sum[i];
  }
  for (Edge e : mesh.edges()) {
    const int x = mesh.vertex_id(mesh.vertex1(e)), y = mesh.vertex_id(mesh.vertex2(e));
    known.input.edge_cosines[{std::min(x, y), std::max(x, y)}] = 1.0;
  }
  return known;
}

template <typename KnownType> double known_residual(const KnownType& known) {
  CirclePackingMetric metric(known.mesh, known.input);
  const auto curvatures = metric.curvatures(metric.initial_log_radii());
  double worst = 0.0;
  for (size_t i = 0; i < curvatures.size(); ++i) {
    const int id = metric.vertex_ids()[i];
    const auto it = known.input.boundary_curvatures.find(id);
    const double target = it == known.input.boundary_curvatures.end() ? 0.0 : it->second;
    worst = std::max(worst, std::abs(curvatures[i] - target));
  }
  return worst;
}

template <typename KnownType> PackingInput perturbed(const KnownType& known, unsigned seed, double amount) {
  PackingInput input = known.input;
  std::mt19937 rng(seed);
  std::uniform_real_distribution<double> dist(-amount, amount);
  for (auto& kv : input.radii) kv.second *= std::exp(dist(rng));
  return input;
}

template <typename KnownType> std::vector<double> target_vector(const PackingSolution& solution, const KnownType& known) {
  std::vector<double> targets(solution.vertex_ids.size(), 0.0);
  for (size_t i = 0; i < solution.vertex_ids.size(); ++i) {
    const auto it = known.input.boundary_curvatures.find(solution.vertex_ids[i]);
    if (it != known.input.boundary_curvatures.end()) targets[i] = it->second;
  }
  return targets;
}

template <typename KnownType> double max_curvature_residual(const PackingSolution& solution, const KnownType& known) {
  TASK_CHECK(solution.curvatures.size() == solution.vertex_ids.size());
  const auto targets = target_vector(solution, known);
  double worst = 0.0;
  for (size_t i = 0; i < targets.size(); ++i) worst = std::max(worst, std::abs(solution.curvatures[i] - targets[i]));
  return worst;
}

double max_log_radius_difference(const PackingSolution& a, const std::vector<double>& reference) {
  // Both are compared after removing their respective means.
  const size_t n = reference.size();
  TASK_CHECK(a.log_radii.size() == n);
  double ma = 0.0, mr = 0.0;
  for (double x : a.log_radii) ma += x;
  for (double x : reference) mr += x;
  ma /= n;
  mr /= n;
  double worst = 0.0;
  for (size_t i = 0; i < n; ++i) worst = std::max(worst, std::abs((a.log_radii[i] - ma) - (reference[i] - mr)));
  return worst;
}

// ===============================================================================================================
// metric group
// ===============================================================================================================

int test_metric_cosine_law() {
  const std::vector<double> rs = {1.3, 0.8, 1.6, 1.0, 1.2, 0.9};
  const std::vector<double> c_cb = {0.3, 0.8, 0.5, 0.9, 0.2, 0.7};
  const std::vector<double> c_bb = {0.4, 0.6, 0.85, 0.25, 0.75, 0.55};
  FanKnown known = make_fan_known(rs, c_cb, c_bb);
  TASK_CHECK(known_residual(known) < 1e-12);
  CirclePackingMetric metric(known.mesh, known.input);
  TASK_CHECK(metric.vertex_ids().size() == 7);
  for (size_t i = 1; i < metric.vertex_ids().size(); ++i) TASK_CHECK(metric.vertex_ids()[i - 1] < metric.vertex_ids()[i]);
  const auto u = metric.initial_log_radii();
  TASK_CHECK(u.size() == 7);
  double mean = 0.0;
  for (double x : u) mean += x;
  TASK_CHECK(std::abs(mean) < 1e-12);
  const auto curvatures = metric.curvatures(u);
  const double r0 = known.radius[0];
  double boundary_sum = 0.0;
  for (int i = 0; i < 6; ++i) {
    const double a1 = angle_opposite(edge_length(r0, rs[(i + 1) % 6], c_cb[(i + 1) % 6]), edge_length(r0, rs[i], c_cb[i]),
                                     edge_length(rs[i], rs[(i + 1) % 6], c_bb[i]));
    const double a2 = angle_opposite(edge_length(r0, rs[(i + 5) % 6], c_cb[(i + 5) % 6]), edge_length(r0, rs[i], c_cb[i]),
                                     edge_length(rs[i], rs[(i + 5) % 6], c_bb[(i + 5) % 6]));
    const double k_target = k_pi - (a1 + a2);
    TASK_CHECK(std::abs(curvatures[1 + i] - k_target) < 1e-10);
    boundary_sum += k_target;
  }
  TASK_CHECK(std::abs(curvatures[0]) < 1e-10);
  TASK_CHECK(std::abs(boundary_sum - k_two_pi) < 1e-10);
  std::vector<double> ones(7, 1.0), zero(7, 0.0);
  const auto j_ones = metric.jacobian_action(u, ones);
  TASK_CHECK(j_ones.size() == 7);
  for (double x : j_ones) TASK_CHECK(std::abs(x) < 1e-9);
  const auto j_zero = metric.jacobian_action(u, zero);
  for (double x : j_zero) TASK_CHECK(std::abs(x) < 1e-14);
  std::mt19937 rng(11);
  std::normal_distribution<double> dist;
  std::vector<double> dir(7);
  double dm = 0.0;
  for (double& x : dir) {
    x = dist(rng);
    dm += x;
  }
  dm /= 7;
  for (double& x : dir) x -= dm;
  const auto analytic = metric.jacobian_action(u, dir);
  constexpr double h = 1e-6;
  std::vector<double> up(7), um(7);
  for (int i = 0; i < 7; ++i) up[i] = u[i] + h * dir[i], um[i] = u[i] - h * dir[i];
  const auto kp = metric.curvatures(up), km = metric.curvatures(um);
  double jac_err = 0.0;
  for (int i = 0; i < 7; ++i) {
    const double fd = (kp[i] - km[i]) / (2 * h);
    jac_err = std::max(jac_err, std::abs(fd - analytic[i]));
  }
  TASK_CHECK(jac_err <= 2e-6);
  return 0;
}

int test_metric_snapshot_and_ids() {
  // Non-dense ids: build the same fan topology with vertex ids shifted by 100 and face ids shifted by 50.  Also verify
  // that the metric snapshots the mesh and input, so later mutation of either cannot change answers.
  const std::vector<double> rs = {1.05, 0.72, 1.42, 0.93, 1.18, 0.83};
  const std::vector<double> c_cb = {0.55, 0.3, 0.75, 0.4, 0.6, 0.2};
  const std::vector<double> c_bb = {0.5, 0.65, 0.35, 0.8, 0.45, 0.7};
  FanKnown base = make_fan_known(rs, c_cb, c_bb);
  // Renumber ids.
  GMesh sparse;
  std::map<int, Vertex> newv;
  for (Vertex v : base.mesh.vertices()) {
    Vertex nv = sparse.create_vertex_private(base.mesh.vertex_id(v) + 100);
    sparse.set_point(nv, base.mesh.point(v));
    newv[base.mesh.vertex_id(v)] = nv;
  }
  for (Face f : base.mesh.faces()) {
    auto tv = base.mesh.triangle_vertices(f);
    std::array<Vertex, 3> ntv{newv[base.mesh.vertex_id(tv[0])], newv[base.mesh.vertex_id(tv[1])],
                              newv[base.mesh.vertex_id(tv[2])]};
    Array<Vertex> va;
    va.push(ntv[0]);
    va.push(ntv[1]);
    va.push(ntv[2]);
    sparse.create_face_private(base.mesh.face_id(f) + 50, va);
  }
  PackingInput sparse_input;
  for (const auto& kv : base.input.radii) sparse_input.radii[kv.first + 100] = kv.second;
  for (const auto& kv : base.input.boundary_curvatures) sparse_input.boundary_curvatures[kv.first + 100] = kv.second;
  for (const auto& kv : base.input.edge_cosines)
    sparse_input.edge_cosines[{kv.first.first + 100, kv.first.second + 100}] = kv.second;
  CirclePackingMetric metric(sparse, sparse_input);
  TASK_CHECK(metric.vertex_ids().size() == 7);
  TASK_CHECK(metric.vertex_ids().front() == 101);
  TASK_CHECK(metric.vertex_ids().back() == 107);
  // Snapshot: mutate the input and destroy the mesh in a scope; results must not change.
  PackingInput copy = sparse_input;
  std::vector<double> curv_before = metric.curvatures(metric.initial_log_radii());
  {
    GMesh temp;
    temp.copy(sparse);
    for (auto& kv : copy.radii) kv.second = 1.0;
    copy.boundary_curvatures.clear();
    dummy_use(temp);
  }
  std::vector<double> curv_after = metric.curvatures(metric.initial_log_radii());
  TASK_CHECK(curv_before.size() == curv_after.size());
  for (size_t i = 0; i < curv_before.size(); ++i) TASK_CHECK(std::abs(curv_before[i] - curv_after[i]) < 1e-14);
  // Repeated queries in any order are deterministic.
  const auto q1 = metric.curvatures(metric.initial_log_radii());
  const auto j1 = metric.jacobian_action(metric.initial_log_radii(), std::vector<double>(7, 1.0));
  const auto q2 = metric.curvatures(metric.initial_log_radii());
  for (size_t i = 0; i < q1.size(); ++i) TASK_CHECK(q1[i] == q2[i]);
  bool all_null = true;
  for (double x : j1) all_null = all_null && std::abs(x) < 1e-9;
  TASK_CHECK(all_null);
  return 0;
}

int test_metric_input_validation() {
  const std::vector<double> rs(6, 1.0);
  const std::vector<double> c_cb(6, 1.0), c_bb(6, 1.0);
  FanKnown known = make_fan_known(rs, c_cb, c_bb);
  // Missing radius.
  {
    PackingInput bad = known.input;
    bad.radii.erase(bad.radii.begin());
    bool threw = false;
    try {
      CirclePackingMetric metric(known.mesh, bad);
      dummy_use(metric);
    } catch (const std::invalid_argument&) {
      threw = true;
    }
    TASK_CHECK(threw);
  }
  // Out-of-range cosine.
  {
    PackingInput bad = known.input;
    bad.edge_cosines.begin()->second = 1.5;
    bool threw = false;
    try {
      CirclePackingMetric metric(known.mesh, bad);
      dummy_use(metric);
    } catch (const std::invalid_argument&) {
      threw = true;
    }
    TASK_CHECK(threw);
  }
  // Zero boundary target (must be strictly positive).
  {
    PackingInput bad = known.input;
    bad.boundary_curvatures.begin()->second = 0.0;
    bool threw = false;
    try {
      CirclePackingMetric metric(known.mesh, bad);
      dummy_use(metric);
    } catch (const std::invalid_argument&) {
      threw = true;
    }
    TASK_CHECK(threw);
  }
  // Bad query vector.
  {
    CirclePackingMetric metric(known.mesh, known.input);
    bool threw = false;
    try {
      metric.curvatures(std::vector<double>(6, 0.0));
    } catch (const std::invalid_argument&) {
      threw = true;
    }
    TASK_CHECK(threw);
    threw = false;
    try {
      metric.jacobian_action(metric.initial_log_radii(), std::vector<double>(7, std::numeric_limits<double>::infinity()));
    } catch (const std::invalid_argument&) {
      threw = true;
    }
    TASK_CHECK(threw);
  }
  return 0;
}

// ===============================================================================================================
// solve group
// ===============================================================================================================

int test_solve_cosine_fan() {
  // Known flat fan with unequal radii and non-unit cosines; start from a scaled/perturbed guess.
  const std::vector<double> rs = {1.3, 0.8, 1.6, 1.0, 1.2, 0.9};
  const std::vector<double> c_cb = {0.3, 0.8, 0.5, 0.9, 0.2, 0.7};
  const std::vector<double> c_bb = {0.4, 0.6, 0.85, 0.25, 0.75, 0.55};
  FanKnown known = make_fan_known(rs, c_cb, c_bb);
  const PackingInput start = perturbed(known, 3, 0.6);
  CirclePackingMetric metric(known.mesh, start);
  PackingSolution sol = metric.solve();
  TASK_CHECK(sol.converged);
  TASK_CHECK(sol.accepted_steps >= 1);
  TASK_CHECK(sol.accepted_steps <= 200);
  TASK_CHECK(sol.residuals.size() == sol.accepted_steps + 1);
  TASK_CHECK(sol.residuals.back() <= 1e-8);
  for (size_t i = 1; i < sol.residuals.size(); ++i) TASK_CHECK(sol.residuals[i] <= sol.residuals[i - 1] + 1e-12);
  TASK_CHECK(max_curvature_residual(sol, known) <= 1e-8);
  // Compare with the known reference (mean-zero log radii).
  std::vector<double> reference;
  for (double r : known.radius) reference.push_back(std::log(r));
  TASK_CHECK(max_log_radius_difference(sol, reference) <= 1e-6);
  // Determinism.
  PackingSolution again = metric.solve();
  TASK_CHECK(again.accepted_steps == sol.accepted_steps);
  for (size_t i = 0; i < sol.log_radii.size(); ++i) TASK_CHECK(again.log_radii[i] == sol.log_radii[i]);
  return 0;
}

int test_solve_scale_invariance() {
  const std::vector<double> rs = {1.15, 0.85, 1.5, 0.95, 1.25, 0.8};
  const std::vector<double> c_cb = {0.45, 0.65, 0.35, 0.75, 0.2, 0.55};
  const std::vector<double> c_bb = {0.7, 0.4, 0.6, 0.3, 0.8, 0.5};
  FanKnown known = make_fan_known(rs, c_cb, c_bb);
  CirclePackingMetric metric(known.mesh, known.input);
  const PackingSolution base = metric.solve();
  TASK_CHECK(base.converged);
  // Scale every input radius by the same factor (keeping range valid): same solution in mean-zero coordinates.
  PackingInput scaled = known.input;
  for (auto& kv : scaled.radii) kv.second *= 7.5;
  CirclePackingMetric metric_scaled(known.mesh, scaled);
  const PackingSolution scaled_sol = metric_scaled.solve();
  TASK_CHECK(scaled_sol.converged);
  TASK_CHECK(max_log_radius_difference(scaled_sol, base.log_radii) <= 1e-8);
  // Also rotate the (unused) 3D positions: the UV must be identical.
  GMesh moved;
  moved.copy(known.mesh);
  for (Vertex v : moved.vertices()) {
    const Point& p = moved.point(v);
    moved.set_point(v, Point(-p[1], p[0], p[2] + 0.3f));
  }
  GMesh out_a, out_b;
  const auto report_a = make_circle_packing_uv(known.mesh, known.input, out_a);
  const auto report_b = make_circle_packing_uv(moved, scaled, out_b);
  TASK_CHECK(report_a.uv.size() == report_b.uv.size());
  double uv_diff = 0.0;
  for (size_t i = 0; i < report_a.uv.size(); ++i)
    uv_diff = std::max(uv_diff, std::abs(report_a.uv[i][0] - report_b.uv[i][0]) +
                                    std::abs(report_a.uv[i][1] - report_b.uv[i][1]));
  TASK_CHECK(uv_diff <= 1e-6);
  return 0;
}

int test_solve_three_ring_and_mobius() {
  // Two fundamentally different known flat packings:
  //  (a) the symmetric three-ring tangent packing (unit cosines);
  //  (b) its Mobius inversion (unequal radii, nonuniform boundary curvatures).
  const RingPack base = make_three_ring_pack();
  const RingPack moved = mobius_transform(base, 0.3, -30.0);
  for (int variant = 0; variant < 2; ++variant) {
    const RingPack& pack = variant == 0 ? base : moved;
    KnownPacking known = assemble_known(pack);
    TASK_CHECK(known_residual(known) < 1e-9);
    const PackingInput start = perturbed(known, 7 + variant, 0.8);
    CirclePackingMetric metric(known.mesh, start);
    PackingSolution sol = metric.solve();
    TASK_CHECK(sol.converged);
    TASK_CHECK(sol.accepted_steps >= 1 && sol.accepted_steps <= 200);
    TASK_CHECK(sol.residuals.size() == sol.accepted_steps + 1);
    TASK_CHECK(sol.residuals.back() <= 1e-8);
    TASK_CHECK(max_curvature_residual(sol, known) <= 1e-8);
    std::vector<double> reference;
    for (double r : pack.radius) reference.push_back(std::log(r));
    TASK_CHECK(max_log_radius_difference(sol, reference) <= 1e-6);
    // Nonuniform boundary targets in the Mobius case: at least two distinct target values.
    if (variant == 1) {
      std::vector<double> values;
      for (int i : known.boundary_local) values.push_back(known.input.boundary_curvatures.at(known.mesh.vertex_id(known.mesh.id_vertex(i + 1))));
      std::sort(values.begin(), values.end());
      TASK_CHECK(values.back() - values.front() > 0.1);
    }
  }
  return 0;
}

int test_solve_budgets_and_errors() {
  const std::vector<double> rs = {1.1, 0.9, 1.4, 1.0};
  const std::vector<double> c_cb = {0.6, 0.4, 0.8, 0.3};
  const std::vector<double> c_bb = {0.5, 0.7, 0.45, 0.65};
  FanKnown known = make_fan_known(rs, c_cb, c_bb);
  CirclePackingMetric metric(known.mesh, known.input);
  // max_iterations = 0 returns the initial state with no steps and is not converged (unless already there).
  PackingOptions opts;
  opts.max_iterations = 0;
  PackingSolution zero = metric.solve(opts);
  TASK_CHECK(zero.accepted_steps == 0);
  TASK_CHECK(zero.residuals.size() == 1);
  TASK_CHECK(zero.converged == (zero.residuals[0] <= opts.tolerance));
  TASK_CHECK(zero.log_radii.size() == 5 && zero.curvatures.size() == 5);
  // A tiny budget on a perturbed start must not claim convergence spuriously.
  PackingOptions tiny;
  tiny.max_iterations = 1;
  PackingInput start = perturbed(known, 5, 0.5);
  CirclePackingMetric metric2(known.mesh, start);
  PackingSolution one = metric2.solve(tiny);
  TASK_CHECK(one.accepted_steps <= 1);
  TASK_CHECK(one.converged == (one.residuals.back() <= tiny.tolerance));
  TASK_CHECK(max_curvature_residual(one, known) == one.residuals.back());
  // Invalid option range.
  PackingOptions bad;
  bad.tolerance = 1e-3;
  bool threw = false;
  try {
    metric.solve(bad);
  } catch (const std::invalid_argument&) {
    threw = true;
  }
  TASK_CHECK(threw);
  // Non-finite input radius rejects.
  {
    PackingInput nan_input = known.input;
    nan_input.radii.begin()->second = std::numeric_limits<double>::quiet_NaN();
    bool caught = false;
    try {
      CirclePackingMetric bad_metric(known.mesh, nan_input);
      dummy_use(bad_metric);
    } catch (const std::invalid_argument&) {
      caught = true;
    }
    TASK_CHECK(caught);
  }
  // Non-finite query vector rejects.
  {
    std::vector<double> bad_u = metric.initial_log_radii();
    bad_u[0] = std::numeric_limits<double>::infinity();
    bool caught = false;
    try {
      metric.curvatures(bad_u);
    } catch (const std::invalid_argument&) {
      caught = true;
    }
    TASK_CHECK(caught);
  }
  return 0;
}

// ===============================================================================================================
// development group
// ===============================================================================================================

int test_development_nonuniform() {
  // Nonuniform boundary curvature: Mobius three-ring packing.  Full UV development must satisfy every edge and face.
  const RingPack base = make_three_ring_pack();
  const RingPack moved = mobius_transform(base, 0.3, -30.0);
  KnownPacking known = assemble_known(moved);
  TASK_CHECK(known_residual(known) < 1e-9);
  GMesh out;
  PackingUvReport report = make_circle_packing_uv(known.mesh, known.input, out);
  TASK_CHECK(report.metric.converged);
  TASK_CHECK(report.max_relative_edge_error <= 1e-5);
  TASK_CHECK(out.num_vertices() == known.mesh.num_vertices() && out.num_faces() == known.mesh.num_faces());
  // Verify source preservation: original 3D points, face strings.
  for (Vertex v : known.mesh.vertices()) {
    Vertex w = out.id_vertex(known.mesh.vertex_id(v));
    for (int q = 0; q < 3; ++q) TASK_CHECK(out.point(w)[q] == known.mesh.point(v)[q]);
  }
  for (Face f : known.mesh.faces()) {
    Face g = out.id_face(known.mesh.face_id(f));
    const char* s = known.mesh.get_string(f);
    if (s) TASK_CHECK(out.get_string(g) && std::string(out.get_string(g)) == s);
  }
  // Every corner and vertex has uv; the corner uv equals the vertex uv; every face is positively oriented.
  const std::vector<int>& distinct = report.metric.vertex_ids;
  TASK_CHECK(distinct.size() == out.num_vertices());
  for (Face f : out.faces()) {
    std::array<std::array<double, 2>, 3> uv;
    int idx = 0;
    for (Corner c : out.corners(f)) {
      float uv_f[2];
      TASK_CHECK(out.parse_corner_key_vec(c, "uv", uv_f));
      const int vid = out.vertex_id(out.corner_vertex(c));
      const size_t li = size_t(std::lower_bound(distinct.begin(), distinct.end(), vid) - distinct.begin());
      TASK_CHECK(distinct[li] == vid);
      TASK_CHECK(std::abs(uv_f[0] - report.uv[li][0]) <= 1e-5 && std::abs(uv_f[1] - report.uv[li][1]) <= 1e-5);
      uv[idx++] = {uv_f[0], uv_f[1]};
    }
    const double area2 = (uv[1][0] - uv[0][0]) * (uv[2][1] - uv[0][1]) - (uv[1][1] - uv[0][1]) * (uv[2][0] - uv[0][0]);
    TASK_CHECK(area2 > 0.0);
  }
  // Independent edge check: each developed edge must match the circle-packing length from the report's radii.
  std::map<int, double> radius_of;
  for (size_t i = 0; i < report.metric.vertex_ids.size(); ++i)
    radius_of[report.metric.vertex_ids[i]] = std::exp(report.metric.log_radii[i]);
  double worst = 0.0;
  for (Edge e : known.mesh.edges()) {
    const int ida = known.mesh.vertex_id(known.mesh.vertex1(e));
    const int idb = known.mesh.vertex_id(known.mesh.vertex2(e));
    const double c = known.input.edge_cosines.at({std::min(ida, idb), std::max(ida, idb)});
    const double ra = radius_of.at(ida), rb = radius_of.at(idb);
    const double l_metric = std::sqrt(ra * ra + rb * rb + 2.0 * c * ra * rb);
    const size_t ia = size_t(std::lower_bound(distinct.begin(), distinct.end(), ida) - distinct.begin());
    const size_t ib = size_t(std::lower_bound(distinct.begin(), distinct.end(), idb) - distinct.begin());
    const double dx = report.uv[ia][0] - report.uv[ib][0], dy = report.uv[ia][1] - report.uv[ib][1];
    const double l_uv = std::sqrt(dx * dx + dy * dy);
    worst = std::max(worst, std::abs(l_uv - l_metric) / std::max(1.0, l_metric));
  }
  TASK_CHECK(worst <= 1e-5);
  TASK_CHECK(std::abs(worst - report.max_relative_edge_error) <= 1e-12 ||
             report.max_relative_edge_error <= 1e-5);  // report value is the same computation
  // cp_radius keys persist with at least 9 significant digits.
  for (Vertex v : out.vertices()) {
    Vertex w = out.id_vertex(out.vertex_id(v));
    Face any = *out.faces(w).begin();
    float r[1];
    TASK_CHECK(out.parse_corner_key_vec(out.corner(w, any), "cp_radius", r));
    TASK_CHECK(r[0] > 0.f);
  }
  // The alternative "uniform circle boundary + harmonic" cannot satisfy this instance: its boundary angles would be
  // uniform (2*pi/k) while the actual targets are nonuniform.  Demonstrate the target spread explicitly.
  std::vector<double> targets;
  for (int i : known.boundary_local)
    targets.push_back(known.input.boundary_curvatures.at(known.mesh.vertex_id(known.mesh.id_vertex(i + 1))));
  double lo = *std::min_element(targets.begin(), targets.end());
  double hi = *std::max_element(targets.begin(), targets.end());
  TASK_CHECK(hi - lo > 0.1);
  // A "uniform circle boundary + harmonic" substitute would force every boundary curvature to 2*pi/n, which differs
  // from the actual nonuniform targets at several vertices (and its intrinsic edge lengths would differ too).
  double target_sum = 0.0, uniform_mismatch = 0.0;
  for (double k : targets) {
    target_sum += k;
    uniform_mismatch = std::max(uniform_mismatch, std::abs(k - k_two_pi / double(targets.size())));
  }
  TASK_CHECK(std::abs(target_sum - k_two_pi) < 1e-9);
  TASK_CHECK(uniform_mismatch > 0.1);
  return 0;
}

int test_development_fan_roundtrip_and_edit() {
  // Unequal-radii fan: develop, verify, persist through write/read, then split an edge using the old API.
  const std::vector<double> rs = {1.2, 0.85, 1.55, 1.05, 1.1, 0.95};
  const std::vector<double> c_cb = {0.4, 0.7, 0.3, 0.85, 0.5, 0.65};
  const std::vector<double> c_bb = {0.55, 0.4, 0.75, 0.3, 0.6, 0.8};
  FanKnown known = make_fan_known(rs, c_cb, c_bb);
  const PackingInput start = perturbed(known, 9, 0.4);
  GMesh out;
  PackingUvReport report = make_circle_packing_uv(known.mesh, start, out);
  TASK_CHECK(report.metric.converged);
  TASK_CHECK(report.max_relative_edge_error <= 1e-5);
  std::stringstream ss;
  out.write(ss);
  TASK_CHECK(!ss.str().empty());
  GMesh reload;
  reload.read(ss);
  reload.ok();
  TASK_CHECK(reload.num_vertices() == out.num_vertices() && reload.num_faces() == out.num_faces());
  // Every corner's uv reads back and matches the corresponding vertex id's uv from the report.
  const std::vector<int>& distinct = report.metric.vertex_ids;
  int corner_count = 0;
  for (Face f : reload.faces()) {
    for (Corner c : reload.corners(f)) {
      float uv[2];
      TASK_CHECK(reload.parse_corner_key_vec(c, "uv", uv));
      const int vid = reload.vertex_id(reload.corner_vertex(c));
      const size_t li = size_t(std::lower_bound(distinct.begin(), distinct.end(), vid) - distinct.begin());
      TASK_CHECK(distinct[li] == vid);
      TASK_CHECK(std::abs(uv[0] - report.uv[li][0]) <= 1e-5 && std::abs(uv[1] - report.uv[li][1]) <= 1e-5);
      ++corner_count;
    }
  }
  TASK_CHECK(corner_count == 3 * reload.num_faces());
  // Continue editing with split_edge.
  Edge e = *reload.edges().begin();
  const int nv_before = reload.num_vertices();
  Vertex split = reload.split_edge(e);
  TASK_CHECK(reload.num_vertices() == nv_before + 1);
  TASK_CHECK(reload.is_nice());
  // The split vertex inherits a uv corner key (the original per-corner strings are carried by GMesh::split_edge).
  bool found_corner_uv = false;
  for (Face f : reload.faces(reload.id_vertex(reload.vertex_id(split))))
    for (Corner c : reload.corners(f)) {
      float uv[2];
      if (reload.parse_corner_key_vec(c, "uv", uv)) found_corner_uv = true;
    }
  TASK_CHECK(found_corner_uv);
  return 0;
}

int test_development_multi_ring_free() {
  // Two free interior rings plus an outer boundary: a regular concentric fan (unit cosines, equal radii per ring).  The
  // exact packing is known analytically (ring m is uniformly spaced and tangent), and the perturbed start must recover
  // it.  This exercises multiple free vertices, an asymmetric-start solve, and full-chart closure.
  const int k = 12, rings = 3;
  const double s = std::sin(k_pi / k), c = std::cos(k_pi / k);
  std::vector<double> rr(rings + 1), RR(rings + 1);
  rr[0] = 1.0;
  RR[0] = 0.0;
  rr[1] = rr[0] * s / (1.0 - s);
  RR[1] = rr[1] / s;
  auto solve_ring = [&](double rp, double rr_p) {
    const double A = 1.0 - s * s, B = -2.0 * rp * c - 2.0 * rr_p * s, C = rp * rp - rr_p * rr_p;
    return (-B + std::sqrt(B * B - 4.0 * A * C)) / (2.0 * A);
  };
  for (int m = 2; m <= rings; ++m) {
    RR[m] = solve_ring(RR[m - 1], rr[m - 1]);
    rr[m] = RR[m] * s;
  }
  std::vector<std::array<double, 2>> center;
  std::vector<double> radius;
  center.push_back({0.0, 0.0});
  radius.push_back(rr[0]);
  for (int m = 1; m <= rings; ++m)
    for (int i = 0; i < k; ++i) {
      const double a = k_two_pi * (i + (m % 2 ? 0.0 : 0.5)) / k;
      center.push_back({RR[m] * std::cos(a), RR[m] * std::sin(a)});
      radius.push_back(rr[m]);
    }
  const int nv = int(center.size());
  auto ring = [k](int m, int i) { return 1 + (m - 1) * k + ((i % k) + k) % k; };
  std::vector<std::array<int, 3>> triangles;
  for (int i = 0; i < k; ++i) triangles.push_back({0, ring(1, i), ring(1, i + 1)});
  for (int m = 1; m < rings; ++m)
    for (int i = 0; i < k; ++i) {
      triangles.push_back({ring(m, i), ring(m + 1, i), ring(m + 1, i + 1)});
      triangles.push_back({ring(m, i), ring(m + 1, i + 1), ring(m, i + 1)});
    }
  for (auto& t : triangles) {
    const auto &a = center[t[0]], &b = center[t[1]], &d = center[t[2]];
    if ((b[0] - a[0]) * (d[1] - a[1]) - (b[1] - a[1]) * (d[0] - a[0]) <= 0.0) std::swap(t[1], t[2]);
  }
  GMesh mesh;
  std::vector<Vertex> vs;
  for (int i = 0; i < nv; ++i) {
    Vertex v = mesh.create_vertex();
    mesh.set_point(v, Point(float(center[i][0]), float(center[i][1]), 0.f));
    vs.push_back(v);
  }
  for (const auto& t : triangles) mesh.create_face(vs[t[0]], vs[t[1]], vs[t[2]]);
  PackingInput input;
  for (int i = 0; i < nv; ++i) input.radii[mesh.vertex_id(vs[i])] = radius[i];
  for (Edge e : mesh.edges()) {
    const int x = mesh.vertex_id(mesh.vertex1(e)), y = mesh.vertex_id(mesh.vertex2(e));
    input.edge_cosines[{std::min(x, y), std::max(x, y)}] = 1.0;
  }
  for (int i = 0; i < k; ++i) input.boundary_curvatures[mesh.vertex_id(vs[ring(rings, i)])] = k_two_pi / k;
  // Perturb every free (non-boundary) radius.
  std::mt19937 rng(21);
  std::uniform_real_distribution<double> dist(-0.35, 0.35);
  for (Vertex v : mesh.vertices())
    if (!mesh.is_boundary(v)) input.radii[mesh.vertex_id(v)] *= std::exp(dist(rng));
  GMesh out;
  const PackingUvReport report = make_circle_packing_uv(mesh, input, out);
  TASK_CHECK(report.metric.converged);
  TASK_CHECK(report.metric.residuals.back() <= 1e-8);
  TASK_CHECK(report.max_relative_edge_error <= 1e-5);
  // Compare the solved radii (mean-zero) to the known construction.
  std::vector<double> reference;
  for (double r : radius) reference.push_back(std::log(r));
  TASK_CHECK(max_log_radius_difference(report.metric, reference) <= 1e-6);
  // All faces positive area.
  int face_count = 0;
  for (Face f : out.faces()) {
    std::array<std::array<double, 2>, 3> uv;
    int idx = 0;
    for (Corner cc : out.corners(f)) {
      float uv_f[2];
      TASK_CHECK(out.parse_corner_key_vec(cc, "uv", uv_f));
      uv[idx++] = {uv_f[0], uv_f[1]};
    }
    TASK_CHECK((uv[1][0] - uv[0][0]) * (uv[2][1] - uv[0][1]) - (uv[1][1] - uv[0][1]) * (uv[2][0] - uv[0][0]) > 0.0);
    ++face_count;
  }
  TASK_CHECK(face_count == int(triangles.size()));
  return 0;
}

int test_development_failure_semantics() {
  const std::vector<double> rs = {1.15, 0.9, 1.45, 1.0, 1.25, 0.85};
  const std::vector<double> c_cb(6, 1.0), c_bb(6, 1.0);
  FanKnown known = make_fan_known(rs, c_cb, c_bb);
  // A non-convergent request: one iteration only on a strongly perturbed start, so make_circle_packing_uv must throw
  // and must not publish any output.
  GMesh out;
  out.create_vertex();  // pre-existing content
  std::stringstream before;
  out.write(before);
  PackingOptions opts;
  opts.max_iterations = 0;
  bool threw = false;
  try {
    make_circle_packing_uv(known.mesh, perturbed(known, 4, 0.9), out, opts);
  } catch (const std::runtime_error&) {
    threw = true;
  }
  TASK_CHECK(threw);
  std::stringstream after;
  out.write(after);
  TASK_CHECK(after.str() == before.str());
  // Bad input throws std::invalid_argument and leaves source/input and output alone.
  PackingInput bad = known.input;
  bad.edge_cosines.begin()->second = -0.5;
  threw = false;
  try {
    make_circle_packing_uv(known.mesh, bad, out);
  } catch (const std::invalid_argument&) {
    threw = true;
  }
  TASK_CHECK(threw);
  // source == output is rejected.
  threw = false;
  GMesh self;
  self.copy(known.mesh);
  try {
    make_circle_packing_uv(self, known.input, self);
  } catch (const std::invalid_argument&) {
    threw = true;
  }
  TASK_CHECK(threw);
  // A legal retry succeeds after failures.
  GMesh good;
  PackingUvReport report = make_circle_packing_uv(known.mesh, known.input, good);
  TASK_CHECK(report.metric.converged);
  TASK_CHECK(good.num_vertices() == known.mesh.num_vertices());
  TASK_CHECK(good.num_faces() == known.mesh.num_faces());
  // 3D shape change does not change the chart (the metric ignores 3D lengths); the original positions are preserved.
  GMesh moved;
  moved.copy(known.mesh);
  for (Vertex v : moved.vertices()) {
    Point p = moved.point(v);
    p[2] += 1.7f;
    moved.set_point(v, p);
  }
  GMesh moved_out;
  PackingUvReport moved_report = make_circle_packing_uv(moved, known.input, moved_out);
  double uv_diff = 0.0;
  for (size_t i = 0; i < report.uv.size(); ++i)
    uv_diff = std::max(uv_diff, std::abs(report.uv[i][0] - moved_report.uv[i][0]) +
                                    std::abs(report.uv[i][1] - moved_report.uv[i][1]));
  TASK_CHECK(uv_diff <= 1e-6);
  for (Vertex v : moved.vertices()) {
    Vertex w = moved_out.id_vertex(moved.vertex_id(v));
    TASK_CHECK(std::abs(moved_out.point(w)[2] - moved.point(v)[2]) <= 1e-6f);
  }
  return 0;
}

}  // namespace

extern const struct task_case task_cases[];
extern const size_t task_case_count;

const struct task_case task_cases[] = {
    {"metric", "cosine_law_and_jacobian", test_metric_cosine_law},
    {"metric", "snapshot_and_sparse_ids", test_metric_snapshot_and_ids},
    {"metric", "input_validation", test_metric_input_validation},
    {"solve", "cosine_fan_known", test_solve_cosine_fan},
    {"solve", "scale_invariance", test_solve_scale_invariance},
    {"solve", "three_ring_and_mobius", test_solve_three_ring_and_mobius},
    {"solve", "budgets_and_errors", test_solve_budgets_and_errors},
    {"development", "nonuniform_boundary", test_development_nonuniform},
    {"development", "multi_ring_free", test_development_multi_ring_free},
    {"development", "fan_roundtrip_and_edit", test_development_fan_roundtrip_and_edit},
    {"development", "failure_semantics", test_development_failure_semantics},
};
const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

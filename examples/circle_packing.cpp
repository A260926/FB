// -*- C++ -*-  Copyright (c) Microsoft Corporation; see LICENSE.
//
// Solve a Euclidean circle packing on an asymmetric mesh disk and write the resulting planar texture chart as a .m
// file with per-corner uv values and per-vertex cp_radius values.  Usage: circle_packing output.m

#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "libHh/CirclePackingUv.h"
#include "libHh/GMesh.h"

using namespace hh;

namespace {

constexpr double k_pi = 3.141592653589793238462643383279502884;

double angle_opposite(double a, double b, double c) {
  const double x = (b * b + c * c - a * a) / (2.0 * b * c);
  return std::acos(std::max(-1.0, std::min(1.0, x)));
}

// Build a non-symmetric disk: a center fan with 9 unequal boundary radii and mildly non-planar positions.  The center
// radius is chosen so the center angles close exactly; the boundary curvatures are then the packing's own targets.
GMesh build_disk(PackingInput& input) {
  const int n = 9;
  const std::vector<double> boundary_radii = {1.10, 0.63, 1.47, 0.88, 1.31, 0.71, 1.22, 0.94, 1.58};
  std::vector<double> c_center(n, 0.9), c_ring(n, 0.75);  // nonzero intersection cosines, not all equal
  for (int i = 0; i < n; ++i) {
    c_center[i] = 0.55 + 0.04 * ((i * 3) % 5);
    c_ring[i] = 0.35 + 0.05 * ((i * 2) % 6);
  }
  auto center_angle_sum = [&](double r0) {
    double total = 0.0;
    for (int i = 0; i < n; ++i) {
      const int j = (i + 1) % n;
      const double li = std::sqrt(r0 * r0 + boundary_radii[i] * boundary_radii[i] +
                                  2.0 * c_center[i] * r0 * boundary_radii[i]);
      const double lj = std::sqrt(r0 * r0 + boundary_radii[j] * boundary_radii[j] +
                                  2.0 * c_center[j] * r0 * boundary_radii[j]);
      const double lk = std::sqrt(boundary_radii[i] * boundary_radii[i] + boundary_radii[j] * boundary_radii[j] +
                                  2.0 * c_ring[i] * boundary_radii[i] * boundary_radii[j]);
      total += angle_opposite(lk, li, lj);
    }
    return total;
  };
  double lo = 1e-4, hi = 1e4;
  for (int it = 0; it < 300; ++it) {
    const double mid = std::sqrt(lo * hi);
    (center_angle_sum(mid) > 2.0 * k_pi ? lo : hi) = mid;
  }
  const double r0 = std::sqrt(lo * hi);

  GMesh mesh;
  Vertex center = mesh.create_vertex();
  mesh.set_point(center, Point(0.f, 0.f, 0.35f));
  std::vector<Vertex> ring;
  for (int i = 0; i < n; ++i) {
    const double a = 2.0 * k_pi * i / n + 0.11 * std::sin(3.0 * i);
    Vertex v = mesh.create_vertex();
    mesh.set_point(v, Point(float(1.4 * std::cos(a)), float(0.85 * std::sin(a)), float(0.2 * std::sin(2 * a))));
    ring.push_back(v);
  }
  for (int i = 0; i < n; ++i) {
    Face f = mesh.create_face(center, ring[i], ring[(i + 1) % n]);
    mesh.set_string(f, "material=packing");
  }
  mesh.set_string(mesh.corner(ring[0], mesh.id_face(1)), "normal=(0 0 1)");
  input.radii[mesh.vertex_id(center)] = r0;
  for (int i = 0; i < n; ++i) input.radii[mesh.vertex_id(ring[i])] = boundary_radii[i];
  for (Edge e : mesh.edges()) {
    const int x = mesh.vertex_id(mesh.vertex1(e)), y = mesh.vertex_id(mesh.vertex2(e));
    const bool center_edge = x == mesh.vertex_id(center) || y == mesh.vertex_id(center);
    double cosine = 1.0;
    if (center_edge) {
      const int other = x == mesh.vertex_id(center) ? y : x;
      for (int i = 0; i < n; ++i)
        if (mesh.vertex_id(ring[i]) == other) cosine = c_center[i];
    } else {
      for (int i = 0; i < n; ++i) {
        const int a = mesh.vertex_id(ring[i]), b = mesh.vertex_id(ring[(i + 1) % n]);
        if ((x == a && y == b) || (x == b && y == a)) cosine = c_ring[i];
      }
    }
    input.edge_cosines[{std::min(x, y), std::max(x, y)}] = cosine;
  }
  for (int i = 0; i < n; ++i) {
    const int j = (i + 1) % n, p = (i + n - 1) % n;
    const double li = std::sqrt(r0 * r0 + boundary_radii[i] * boundary_radii[i] +
                                2.0 * c_center[i] * r0 * boundary_radii[i]);
    const double lj = std::sqrt(r0 * r0 + boundary_radii[j] * boundary_radii[j] +
                                2.0 * c_center[j] * r0 * boundary_radii[j]);
    const double lp = std::sqrt(r0 * r0 + boundary_radii[p] * boundary_radii[p] +
                                2.0 * c_center[p] * r0 * boundary_radii[p]);
    const double lk = std::sqrt(boundary_radii[i] * boundary_radii[i] + boundary_radii[j] * boundary_radii[j] +
                                2.0 * c_ring[i] * boundary_radii[i] * boundary_radii[j]);
    const double lq = std::sqrt(boundary_radii[i] * boundary_radii[i] + boundary_radii[p] * boundary_radii[p] +
                                2.0 * c_ring[p] * boundary_radii[i] * boundary_radii[p]);
    const double a1 = angle_opposite(lj, li, lk);
    const double a2 = angle_opposite(lp, li, lq);
    input.boundary_curvatures[mesh.vertex_id(ring[i])] = k_pi - (a1 + a2);
  }
  return mesh;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: circle_packing output.m\n";
    return 2;
  }
  try {
    PackingInput input;
    GMesh source = build_disk(input);
    // Perturb the starting radii so the example exercises the solver rather than starting from the exact answer.
    for (auto& kv : input.radii) kv.second *= 1.0 + 0.35 * std::sin(0.7 * double(kv.first));
    GMesh output;
    const PackingUvReport report = make_circle_packing_uv(source, input, output);
    if (!report.metric.converged) {
      std::cerr << "circle packing did not converge\n";
      return 1;
    }
    std::ofstream stream(argv[1]);
    if (!stream) {
      std::cerr << "cannot open output file: " << argv[1] << "\n";
      return 1;
    }
    output.write(stream);
    stream.close();
    if (!stream) {
      std::cerr << "failed to write output file: " << argv[1] << "\n";
      return 1;
    }
    // Re-read and verify the persistence of the chart.
    std::ifstream check(argv[1]);
    if (!check) {
      std::cerr << "cannot reopen output file: " << argv[1] << "\n";
      return 1;
    }
    GMesh reload;
    reload.read(check);
    reload.ok();
    int corners = 0;
    for (Face f : reload.faces())
      for (Corner c : reload.corners(f)) {
        float uv[2];
        if (!reload.parse_corner_key_vec(c, "uv", uv) || !std::isfinite(uv[0]) || !std::isfinite(uv[1])) {
          std::cerr << "reloaded mesh has a missing or non-finite corner uv\n";
          return 1;
        }
        ++corners;
      }
    if (reload.num_vertices() == 0 || reload.num_faces() == 0 || corners != 3 * reload.num_faces()) {
      std::cerr << "reloaded chart is empty or inconsistent\n";
      return 1;
    }
    std::printf("CIRCLE_PACKING_OK vertices=%d faces=%d accepted_steps=%u residual=%.3e max_relative_edge_error=%.3e\n",
                reload.num_vertices(), reload.num_faces(), report.metric.accepted_steps, report.metric.residuals.back(),
                report.max_relative_edge_error);
    return 0;
  } catch (const std::exception& e) {
    std::cerr << "circle_packing failed: " << e.what() << "\n";
    return 1;
  }
}

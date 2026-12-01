// -*- C++ -*-  Copyright (c) Microsoft Corporation; see LICENSE.
#ifndef MESH_PROCESSING_LIBHH_CIRCLEPACKINGMETRIC_H_
#define MESH_PROCESSING_LIBHH_CIRCLEPACKINGMETRIC_H_

// Euclidean circle packing metric on a triangulated topological disk.
//
// Each vertex i carries a radius r_i.  Each undirected edge (i, j) carries a fixed intersection-angle cosine c_ij, and
// the edge length is determined by the two radii:  l_ij = sqrt(r_i^2 + r_j^2 + 2 c_ij r_i r_j).  With c_ij = 1 the
// two circles are tangent and the edge length is r_i + r_j; with c_ij = 0 the circles cross orthogonally.  Every
// triangle gets the three Euclidean angles implied by its three such lengths (law of cosines).
//
// The combinatorial curvature at a vertex is  K_i = 2 pi - (sum of incident triangle angles)  for an interior vertex
// and  K_i = pi - (sum of incident triangle angles)  for a boundary vertex.  Following Thurston, given prescribed
// targets, one solves for log radii u_i = log(r_i) with the scale fixed by mean(u) = 0, using the analytic Jacobian
// of K with respect to u and a sparse (matrix-free) damped Newton iteration.
//
// All per-vertex arrays here and in CirclePackingUv are indexed by increasing original vertex id.

#include <array>
#include <map>
#include <utility>
#include <vector>

#include "libHh/GMesh.h"

namespace hh {

struct PackingInput {
  std::map<int, double> radii;                         // exactly every vertex
  std::map<std::pair<int, int>, double> edge_cosines;  // exactly every undirected edge, key (min, max)
  std::map<int, double> boundary_curvatures;           // exactly every boundary vertex
};

struct PackingOptions {
  double tolerance = 1e-9;        // in [1e-10, 1e-5]
  unsigned max_iterations = 200;  // in [0, 1000]
};

struct PackingSolution {
  std::vector<int> vertex_ids;     // increasing original ids
  std::vector<double> log_radii;   // solution u with mean(u) = 0 (last legal state on failure)
  std::vector<double> curvatures;  // actual K(u) for log_radii, never mixed from an earlier u
  std::vector<double> residuals;   // initial and each accepted max_i |K_i - target_i|; nonincreasing
  unsigned accepted_steps = 0;
  bool converged = false;
};

class CirclePackingMetric {
 public:
  // Validates the mesh topology and the input data, and snapshots both; throws std::invalid_argument on bad data.
  CirclePackingMetric(const GMesh& mesh, const PackingInput& input);

  const std::vector<int>& vertex_ids() const { return _vertex_ids; }
  std::vector<double> initial_log_radii() const { return _u0; }
  std::vector<double> curvatures(const std::vector<double>& log_radii) const;
  std::vector<double> jacobian_action(const std::vector<double>& log_radii,
                                      const std::vector<double>& direction) const;
  PackingSolution solve(const PackingOptions& options = {}) const;

 private:
  void validate_log_radii(const std::vector<double>& u) const;
  void curvatures_into(const std::vector<double>& u, std::vector<double>& curvature) const;
  std::vector<double> jacobian_into(const std::vector<double>& u, const std::vector<double>& dir) const;

  std::vector<int> _vertex_ids;  // local index -> original id, increasing
  std::map<int, int> _id_to_local;  // original id -> local index
  std::vector<std::array<int, 3>> _triangles;  // local vertex indices, oriented
  struct EdgeInfo {
    int v0, v1;  // local indices, v0 < v1
    double cosine;
  };
  std::vector<EdgeInfo> _edges;
  std::vector<std::array<int, 3>> _triangle_edges;  // edge index opposite each triangle corner
  std::vector<std::vector<int>> _edge_by_vertex;    // incident edge indices per vertex
  std::vector<char> _is_boundary;
  std::vector<double> _target;  // target curvature per local vertex
  std::vector<double> _u0;      // snapshot of initial mean-zero log radii
};

}  // namespace hh

#endif  // MESH_PROCESSING_LIBHH_CIRCLEPACKINGMETRIC_H_

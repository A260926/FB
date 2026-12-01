// -*- C++ -*-  Copyright (c) Microsoft Corporation; see LICENSE.
#ifndef MESH_PROCESSING_LIBHH_CIRCLEPACKINGUV_H_
#define MESH_PROCESSING_LIBHH_CIRCLEPACKINGUV_H_

// Develop a converged Euclidean circle packing metric into a planar texture chart.
//
// make_circle_packing_uv() solves for the radii with CirclePackingMetric, then lays out the triangles face by face in
// the plane from the resulting intrinsic edge lengths: the smallest-id boundary vertex is anchored at the origin and
// its outgoing boundary edge (with the face interior on its left) is put on the positive X axis.  Every triangle is
// developed with positive orientation, and *all* edges -- including the ones that close already-placed vertices -- are
// checked against the metric before any result is published.

#include <array>
#include <vector>

#include "libHh/CirclePackingMetric.h"

namespace hh {

struct PackingUvReport {
  PackingSolution metric;
  std::vector<std::array<double, 2>> uv;  // by increasing original vertex id
  double max_relative_edge_error = 0;
};

// On success, output is an independent copy of source with new uv values on every vertex and every face corner, and
// a cp_radius key on every vertex.  On any failure, throws (std::invalid_argument for bad input, std::runtime_error
// for non-convergence or a chart that does not develop/close) and leaves output untouched.
PackingUvReport make_circle_packing_uv(const GMesh& source, const PackingInput& input, GMesh& output,
                                       const PackingOptions& options = {});

}  // namespace hh

#endif  // MESH_PROCESSING_LIBHH_CIRCLEPACKINGUV_H_

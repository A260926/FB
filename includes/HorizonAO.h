#ifndef HORIZON_AO_H
#define HORIZON_AO_H

#include <cstddef>
#include <vector>

#include "Point3D.h"
#include "Vector3D.h"

class Camera;

// Horizon-based ambient occlusion.
//
// The sampling frame is a 2D grid that mirrors the rasterizer output: every
// cell stores the world position and material normal of the surface that won
// the depth test, plus a validity flag for background cells. evaluate() never
// mutates the frame it receives.
namespace horizon {

struct Settings {
  double radius;       // Search radius R around each sample (world units).
  double bias;         // Height bias subtracted before measuring elevation.
  unsigned directions; // Number K of tangent directions, K >= 4.
};

struct Sample {
  Point3D position;
  Vector3D normal;
  bool valid;
};

struct Frame {
  unsigned width = 0;
  unsigned height = 0;
  std::vector<Sample> samples; // width * height entries, row major.
};

struct Result {
  std::vector<double> ao;       // One occlusion factor per frame cell.
  std::vector<Vector3D> bent;   // One bent normal per frame cell.
  std::size_t visited_leaves = 0;
  std::size_t skipped_nodes = 0;
};

// Computes horizon AO for every valid sample. The accelerated path uses a
// non-power-of-two world-position AABB pyramid and returns the same AO and
// bent normals as the per-cell reference path within 1e-9. Throws
// std::invalid_argument when the settings, frame or camera are invalid.
Result evaluate(const Frame& frame, const Camera& camera,
                const Settings& settings, bool accelerated = true);

} // namespace horizon

#endif // HORIZON_AO_H

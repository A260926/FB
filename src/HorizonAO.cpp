#include "HorizonAO.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

#include "Camera.h"
#include "PERSPECTIVECAMERA.H"
#include "Point2D.h"

namespace horizon {

namespace {

constexpr double PI = 3.14159265358979323846;
constexpr double HALF_PI = PI / 2.0;
const double INF = std::numeric_limits<double>::infinity();

// -----------------------------------------------------------------------
// Camera helpers
// -----------------------------------------------------------------------

Point2D projectWorld(const Camera& camera, const Point3D& world) {
  const Point3D camera_space = camera.viewTransform(world);
  const Point2D ndc = camera.projectTransform(camera_space);
  return camera.viewportTransform(ndc);
}

// Clips the world segment P0 + t * (P1 - P0), t in [0, 1], against the
// camera near/far planes in camera space. Returns false when nothing
// remains. The near clip guarantees every retained point is strictly in
// front of the camera, so the perspective divide is always well defined.
// Side frustum planes are handled implicitly: the raster traversal
// discards every cell outside the viewport.
bool clipSegmentRange(const Camera& camera, const Point3D& p0,
                      const Point3D& p1, double& t0, double& t1) {
  const double z0 = camera.viewTransform(p0).z;
  const double z1 = camera.viewTransform(p1).z;
  const double near = camera.get_near_plane();
  const double far = camera.get_far_plane();

  t0 = 0.0;
  t1 = 1.0;
  const double dz = z1 - z0;

  if (dz == 0.0) {
    // Parallel to the depth planes: must lie inside both of them.
    return z0 >= near && z0 <= far;
  }

  // Lower bound z >= near.
  double t_near = (near - z0) / dz;
  if (dz > 0.0) {
    t0 = std::max(t0, t_near);
  } else {
    t1 = std::min(t1, t_near);
  }
  // Upper bound z <= far.
  double t_far = (far - z0) / dz;
  if (dz > 0.0) {
    t1 = std::min(t1, t_far);
  } else {
    t0 = std::max(t0, t_far);
  }
  return t0 <= t1;
}

// Half-open 2D DDA over the unit grid. Ties on a grid corner step in y
// only, so the diagonal neighbour cell is never visited.
template <typename Fn>
void traverseCells(const Point2D& a, const Point2D& b, int width,
                   int height, Fn&& visit) {
  const double dx = b.x - a.x;
  const double dy = b.y - a.y;

  int x = static_cast<int>(std::floor(a.x));
  int y = static_cast<int>(std::floor(a.y));
  const int x_end = static_cast<int>(std::floor(b.x));
  const int y_end = static_cast<int>(std::floor(b.y));

  const int step_x = (dx > 0.0) - (dx < 0.0);
  const int step_y = (dy > 0.0) - (dy < 0.0);

  double t_max_x = INF;
  double t_max_y = INF;
  if (dx > 0.0) {
    t_max_x = (std::floor(a.x) + 1.0 - a.x) / dx;
  } else if (dx < 0.0) {
    t_max_x = (a.x - std::floor(a.x)) / -dx;
  }
  if (dy > 0.0) {
    t_max_y = (std::floor(a.y) + 1.0 - a.y) / dy;
  } else if (dy < 0.0) {
    t_max_y = (a.y - std::floor(a.y)) / -dy;
  }
  const double t_delta_x = (dx != 0.0) ? std::abs(1.0 / dx) : INF;
  const double t_delta_y = (dy != 0.0) ? std::abs(1.0 / dy) : INF;

  while (true) {
    if (x >= 0 && x < width && y >= 0 && y < height) {
      visit(x, y);
    }
    if (x == x_end && y == y_end) {
      break;
    }
    if (t_max_x < t_max_y) {
      x += step_x;
      t_max_x += t_delta_x;
    } else {
      y += step_y;
      t_max_y += t_delta_y;
    }
  }
}

// Closed Liang-Barsky segment/rectangle intersection in raster space.
// Used only as a conservative subtree test: exact half-open cell
// membership is re-checked at leaf level against the DDA stamp.
bool segmentHitsRect(const Point2D& a, const Point2D& b, int x0, int y0,
                     int x1, int y1) {
  double t0 = 0.0;
  double t1 = 1.0;
  const double dx = b.x - a.x;
  const double dy = b.y - a.y;

  const auto slab = [&](double p, double d, double lo, double hi) -> bool {
    if (d == 0.0) {
      return p >= lo && p <= hi;
    }
    double tl = (lo - p) / d;
    double th = (hi - p) / d;
    if (tl > th) {
      std::swap(tl, th);
    }
    t0 = std::max(t0, tl);
    t1 = std::min(t1, th);
    return t0 <= t1;
  };

  return slab(a.x, dx, static_cast<double>(x0), static_cast<double>(x1)) &&
         slab(a.y, dy, static_cast<double>(y0), static_cast<double>(y1));
}

// -----------------------------------------------------------------------
// World-position AABB pyramid (non-power-of-two)
// -----------------------------------------------------------------------

struct Node {
  int x0, y0, x1, y1; // Cell rectangle [x0, x1) x [y0, y1).
  std::size_t begin = 0;
  std::size_t end = 0; // Range into the ordered sample index array.
  std::array<int, 4> children{-1, -1, -1, -1};
  bool leaf = true;
  Point3D wmin;
  Point3D wmax;
};

class Pyramid {
public:
  std::vector<Node> nodes;
  std::vector<int> order; // In-view valid sample indices, grouped per node.

  Pyramid(const Frame& frame, const std::vector<int>& in_view,
          const std::vector<int>& cell_x, const std::vector<int>& cell_y) {
    const int width = static_cast<int>(frame.width);
    const int height = static_cast<int>(frame.height);

    order = in_view;
    nodes.reserve(order.size() * 2 + 1);
    if (!order.empty()) {
      build(frame, cell_x, cell_y, 0, 0, width, height, 0, order.size());
    }
  }

  int root() const { return 0; }

  // Bounds of the node relative to centre P and normal N:
  //  dist_min: lower bound of |Q - P| for Q inside the world AABB;
  //  vert_lo/hi: bounds of (Q - P) . N.
  void relativeBounds(const Node& node, const Point3D& p, const Vector3D& n,
                      double& dist_min, double& vert_lo,
                      double& vert_hi) const {
    const double rx0 = node.wmin.x - p.x;
    const double ry0 = node.wmin.y - p.y;
    const double rz0 = node.wmin.z - p.z;
    const double rx1 = node.wmax.x - p.x;
    const double ry1 = node.wmax.y - p.y;
    const double rz1 = node.wmax.z - p.z;

    const auto axis_pen = [](double lo, double hi) {
      if (hi < 0.0) {
        return hi * hi;
      }
      if (lo > 0.0) {
        return lo * lo;
      }
      return 0.0;
    };
    dist_min = std::sqrt(axis_pen(rx0, rx1) + axis_pen(ry0, ry1) +
                         axis_pen(rz0, rz1));

    vert_lo = 0.0;
    vert_hi = 0.0;
    const auto axis_vert = [](double n_axis, double lo, double hi,
                              double& vlow, double& vhigh) {
      if (n_axis >= 0.0) {
        vlow += n_axis * lo;
        vhigh += n_axis * hi;
      } else {
        vlow += n_axis * hi;
        vhigh += n_axis * lo;
      }
    };
    axis_vert(n.x, rx0, rx1, vert_lo, vert_hi);
    axis_vert(n.y, ry0, ry1, vert_lo, vert_hi);
    axis_vert(n.z, rz0, rz1, vert_lo, vert_hi);
  }

private:
  void build(const Frame& frame, const std::vector<int>& cell_x,
             const std::vector<int>& cell_y, int x0, int y0, int x1, int y1,
             std::size_t begin, std::size_t end) {
    Node node;
    node.x0 = x0;
    node.y0 = y0;
    node.x1 = x1;
    node.y1 = y1;
    node.begin = begin;
    node.end = end;

    const Sample& first = frame.samples[order[begin]];
    node.wmin = Point3D(first.position.x, first.position.y, first.position.z);
    node.wmax = node.wmin;
    for (std::size_t k = begin; k < end; ++k) {
      const Point3D& q = frame.samples[order[k]].position;
      node.wmin.x = std::min(node.wmin.x, q.x);
      node.wmin.y = std::min(node.wmin.y, q.y);
      node.wmin.z = std::min(node.wmin.z, q.z);
      node.wmax.x = std::max(node.wmax.x, q.x);
      node.wmax.y = std::max(node.wmax.y, q.y);
      node.wmax.z = std::max(node.wmax.z, q.z);
    }

    const int node_id = static_cast<int>(nodes.size());
    nodes.push_back(node);

    const bool single_cell = (x1 - x0 <= 1) && (y1 - y0 <= 1);
    if (single_cell || end - begin <= 1) {
      return; // Leaf.
    }

    const int mx = x0 + (x1 - x0) / 2;
    const int my = y0 + (y1 - y0) / 2;
    std::array<std::vector<int>, 4> buckets;
    for (std::size_t k = begin; k < end; ++k) {
      const int idx = order[k];
      const int right = cell_x[idx] >= mx;
      const int upper = cell_y[idx] >= my;
      buckets[upper * 2 + right].push_back(idx);
    }

    const std::array<std::array<int, 4>, 4> rects = {{
      {{x0, y0, mx, my}},
      {{mx, y0, x1, my}},
      {{x0, my, mx, y1}},
      {{mx, my, x1, y1}},
    }};

    std::size_t cursor = begin;
    for (int b = 0; b < 4; ++b) {
      if (buckets[b].empty()) {
        continue;
      }
      for (int idx : buckets[b]) {
        order[cursor++] = idx;
      }
      const std::size_t child_begin = cursor - buckets[b].size();
      const std::size_t child_end = cursor;
      nodes[node_id].leaf = false;
      nodes[node_id].children[b] = static_cast<int>(nodes.size());
      build(frame, cell_x, cell_y, rects[b][0], rects[b][1], rects[b][2],
            rects[b][3], child_begin, child_end);
    }
  }
};

void validateSettings(const Settings& settings) {
  if (!std::isfinite(settings.radius) || settings.radius <= 0.0) {
    throw std::invalid_argument(
        "horizon: radius must be a finite positive number");
  }
  if (!std::isfinite(settings.bias) || settings.bias < 0.0) {
    throw std::invalid_argument(
        "horizon: bias must be finite and non-negative");
  }
  if (settings.directions < 4) {
    throw std::invalid_argument("horizon: directions must be at least 4");
  }
}

void validateFrame(const Frame& frame) {
  if (frame.width == 0 || frame.height == 0) {
    throw std::invalid_argument("horizon: frame dimensions must be non-zero");
  }
  const std::size_t expected =
      static_cast<std::size_t>(frame.width) * frame.height;
  if (frame.samples.size() != expected) {
    throw std::invalid_argument(
        "horizon: sample count does not match frame dimensions");
  }
  for (const Sample& sample : frame.samples) {
    if (!sample.valid) {
      continue;
    }
    if (!std::isfinite(sample.position.x) ||
        !std::isfinite(sample.position.y) ||
        !std::isfinite(sample.position.z)) {
      throw std::invalid_argument(
          "horizon: valid sample position must be finite");
    }
    const double normal_len_sq = sample.normal * sample.normal;
    if (!std::isfinite(normal_len_sq) || normal_len_sq == 0.0) {
      throw std::invalid_argument(
          "horizon: valid sample normal must be finite and non-zero");
    }
  }
}

// Elevation of a single candidate sample above the centre tangent plane.
// Returns -1 when the candidate fails the forward/distance gates.
double candidateElevation(const Point3D& p, const Vector3D& n,
                          const Vector3D& tangent, const Point3D& q,
                          double radius, double bias) {
  const Vector3D delta = q - p;
  const double along = delta * tangent;
  if (along <= 0.0) {
    return -1.0;
  }
  const double distance = std::sqrt(delta * delta);
  if (distance > radius) {
    return -1.0;
  }
  const double vertical = delta * n;
  const Vector3D horizontal = delta - n * vertical;
  const double h = std::atan2(std::max(0.0, vertical - bias),
                              std::sqrt(horizontal * horizontal));
  return std::min(h, HALF_PI);
}

} // namespace

Result evaluate(const Frame& frame, const Camera& camera,
                const Settings& settings, bool accelerated) {
  validateSettings(settings);
  validateFrame(frame);
  if (dynamic_cast<const PerspectiveCamera*>(&camera) == nullptr) {
    throw std::invalid_argument(
        "horizon: evaluate requires a perspective camera");
  }

  const int width = static_cast<int>(frame.width);
  const int height = static_cast<int>(frame.height);
  const std::size_t count = frame.samples.size();
  const double radius = settings.radius;
  const double bias = settings.bias;
  const unsigned directions = settings.directions;

  // Project every valid sample once and bucket it into its raster cell.
  // A valid sample that projects outside the viewport can never be reached
  // by an in-frustum segment, so it stays a valid centre but is excluded
  // from the search structures (production frames are always in viewport).
  std::vector<int> cell_x(count, -1);
  std::vector<int> cell_y(count, -1);
  std::vector<std::vector<int>> cell_contents(
      static_cast<std::size_t>(width) * height);
  for (std::size_t i = 0; i < count; ++i) {
    if (!frame.samples[i].valid) {
      continue;
    }
    const Point2D raster = projectWorld(camera, frame.samples[i].position);
    if (!std::isfinite(raster.x) || !std::isfinite(raster.y)) {
      continue;
    }
    const int cx = static_cast<int>(std::floor(raster.x));
    const int cy = static_cast<int>(std::floor(raster.y));
    if (cx < 0 || cx >= width || cy < 0 || cy >= height) {
      continue;
    }
    cell_x[i] = cx;
    cell_y[i] = cy;
    cell_contents[cy * width + cx].push_back(static_cast<int>(i));
  }

  // Flat ordered index list shared by the pyramid and reference buckets.
  std::vector<int> in_view;
  in_view.reserve(count);
  for (const auto& bucket : cell_contents) {
    in_view.insert(in_view.end(), bucket.begin(), bucket.end());
  }
  const bool has_samples = !in_view.empty();
  // DDA stamp: a cell holds the unique token of the centre/direction whose
  // segment crosses it, so both execution paths see the exact same cell
  // set under the half-open rule. Tokens are unique across every centre
  // and direction, so stale values from earlier centres never match.
  std::vector<std::size_t> cell_stamp(
      static_cast<std::size_t>(width) * height, 0);
  Pyramid* pyramid = nullptr;
  if (accelerated && has_samples) {
    pyramid = new Pyramid(frame, in_view, cell_x, cell_y);
  }

  Result result;
  result.ao.assign(count, 1.0);
  result.bent.assign(count, Vector3D(0.0, 0.0, 0.0));

  for (std::size_t centre_index = 0; centre_index < count; ++centre_index) {
    const Sample& centre_sample = frame.samples[centre_index];
    if (!centre_sample.valid) {
      continue; // Background: AO 1 and a zero bent normal.
    }

    const Point3D p = centre_sample.position;
    Vector3D n = centre_sample.normal;
    n.normalize();

    // Axis with the smallest absolute dot product, ties resolved x, y, z.
    const double adx = std::abs(n.x);
    const double ady = std::abs(n.y);
    const double adz = std::abs(n.z);
    Vector3D axis(1.0, 0.0, 0.0);
    if (ady < adx && ady <= adz) {
      axis = Vector3D(0.0, 1.0, 0.0);
    } else if (adz < adx && adz < ady) {
      axis = Vector3D(0.0, 0.0, 1.0);
    }

    Vector3D t0 = axis ^ n;
    t0.normalize();
    const Vector3D b = n ^ t0;

    double ao_sum = 0.0;
    Vector3D bent_sum(0.0, 0.0, 0.0);

    for (unsigned k = 0; k < directions; ++k) {
      const double angle =
          2.0 * PI * static_cast<double>(k) / static_cast<double>(directions);
      const Vector3D tangent = t0 * std::cos(angle) + b * std::sin(angle);
      const Point3D endpoint = p + tangent * radius;

      double horizon = 0.0;

      double t_lo, t_hi;
      if (!clipSegmentRange(camera, p, endpoint, t_lo, t_hi)) {
        // Whole direction leaves the frustum: horizon stays zero, so the
        // unoccluded contribution T*cos^3(0) + N*(1-sin^3(0)) = T + N.
        ao_sum += 1.0;
        bent_sum += tangent + n;
        continue;
      }

      const Point3D world_a = p + tangent * (radius * t_lo);
      const Point3D world_b = p + tangent * (radius * t_hi);
      const Point2D raster_a = projectWorld(camera, world_a);
      const Point2D raster_b = projectWorld(camera, world_b);
      const std::size_t stamp =
          centre_index * static_cast<std::size_t>(directions) + k + 1;

      traverseCells(raster_a, raster_b, width, height,
                    [&](int cx, int cy) {
                      cell_stamp[cy * width + cx] = stamp;
                    });

      if (!accelerated || pyramid == nullptr) {
        // Reference path: test every valid sample in each crossed cell.
        // Each crossed non-empty cell is one leaf; it counts once when at
        // least one candidate actually reaches the elevation formula.
        traverseCells(raster_a, raster_b, width, height,
                      [&](int cx, int cy) {
                        const auto& bucket = cell_contents[cy * width + cx];
                        if (bucket.empty()) {
                          return;
                        }
                        bool computed = false;
                        for (int idx : bucket) {
                          if (static_cast<std::size_t>(idx) == centre_index) {
                            continue;
                          }
                          const double h = candidateElevation(
                              p, n, tangent, frame.samples[idx].position,
                              radius, bias);
                          if (h >= 0.0) {
                            horizon = std::max(horizon, h);
                            computed = true;
                          }
                        }
                        if (computed) {
                          ++result.visited_leaves;
                        }
                      });
      } else {
        // Accelerated path: prune pyramid nodes with a conservative
        // elevation upper bound and a distance lower bound.
        struct Ctx {
          const Pyramid* pyramid;
          const Frame* frame;
          const std::vector<std::size_t>* stamps;
          const std::vector<int>* cell_x;
          const std::vector<int>* cell_y;
          Point3D p;
          Vector3D n;
          Vector3D tangent;
          Point2D raster_a;
          Point2D raster_b;
          std::size_t centre_index;
          std::size_t stamp;
          int width;
          double radius;
          double bias;
          double horizon;
          std::size_t visited;
          std::size_t skipped;
        };
        Ctx ctx{pyramid,
                &frame,
                &cell_stamp,
                &cell_x,
                &cell_y,
                p,
                n,
                tangent,
                raster_a,
                raster_b,
                centre_index,
                stamp,
                width,
                radius,
                bias,
                0.0,
                0,
                0};

        auto descend = [&](auto&& self, int node_id) -> void {
          const Node& node = ctx.pyramid->nodes[node_id];
          if (!segmentHitsRect(ctx.raster_a, ctx.raster_b, node.x0, node.y0,
                               node.x1, node.y1)) {
            if (!node.leaf) {
              ++ctx.skipped;
            }
            return;
          }

          double dist_min, vert_lo, vert_hi;
          ctx.pyramid->relativeBounds(node, ctx.p, ctx.n, dist_min, vert_lo,
                                      vert_hi);

          if (dist_min > ctx.radius) {
            if (!node.leaf) {
              ++ctx.skipped;
            }
            return;
          }

          // |horizontal|^2 = |delta|^2 - (delta.N)^2, and both terms are
          // bounded independently, giving a conservative lower bound.
          const double vertical_span =
              std::max(std::abs(vert_lo), std::abs(vert_hi));
          const double horizontal_min = std::sqrt(std::max(
              0.0, dist_min * dist_min - vertical_span * vertical_span));
          const double elevation_bound =
              horizontal_min > 0.0
                  ? std::atan2(std::max(0.0, vert_hi - ctx.bias),
                               horizontal_min)
                  : HALF_PI;
          if (elevation_bound <= ctx.horizon) {
            if (!node.leaf) {
              ++ctx.skipped;
            }
            return;
          }

          if (node.leaf) {
            // Exact half-open membership: only cells the DDA actually
            // crosses may contribute, keeping both paths identical. A leaf
            // can hold one sample over a wide rectangle, so test each
            // sample's own cell rather than the node origin cell.
            bool computed = false;
            for (std::size_t kk = node.begin; kk < node.end; ++kk) {
              const int idx = pyramid->order[kk];
              if (static_cast<std::size_t>(idx) == ctx.centre_index) {
                continue;
              }
              const int scx = (*ctx.cell_x)[idx];
              const int scy = (*ctx.cell_y)[idx];
              if (scx < 0 || scx >= ctx.width ||
                  (*ctx.stamps)[scy * ctx.width + scx] != ctx.stamp) {
                continue;
              }
              const double h = candidateElevation(
                  ctx.p, ctx.n, ctx.tangent,
                  ctx.frame->samples[idx].position, ctx.radius, ctx.bias);
              if (h >= 0.0) {
                ctx.horizon = std::max(ctx.horizon, h);
                computed = true;
              }
            }
            if (computed) {
              ++ctx.visited;
            }
            return;
          }

          for (int child : node.children) {
            if (child >= 0) {
              self(self, child);
            }
          }
        };
        descend(descend, pyramid->root());
        horizon = ctx.horizon;
        result.visited_leaves += ctx.visited;
        result.skipped_nodes += ctx.skipped;
      }

      const double cos_h = std::cos(horizon);
      const double sin_h = std::sin(horizon);
      ao_sum += cos_h * cos_h;
      bent_sum += tangent * (cos_h * cos_h * cos_h) +
                  n * (1.0 - sin_h * sin_h * sin_h);
    }

    result.ao[centre_index] = ao_sum / static_cast<double>(directions);
    const double bent_len = std::sqrt(bent_sum * bent_sum);
    if (bent_len == 0.0) {
      result.bent[centre_index] = n;
    } else {
      result.bent[centre_index] = bent_sum / bent_len;
    }
  }

  delete pyramid;
  return result;
}

} // namespace horizon

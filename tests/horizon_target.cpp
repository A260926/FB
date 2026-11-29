// Horizon AO target tests. Every check runs against the production
// horizon::evaluate implementation and the real forward/deferred renderers.
#include "../task_support/check.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <utility>
#include <vector>

#include "HorizonAO.h"
#include "ForwardRasterizer.h"
#include "DeferredRasterizer.h"
#include "PERSPECTIVECAMERA.H"
#include "Material.h"
#include "DIRECTIONALLIGHT.H"
#include "GeometryObject.h"

namespace {

constexpr double PI = 3.14159265358979323846;

bool close(double a, double b, double eps = 1e-9) {
  return std::abs(a - b) <= eps;
}

// Independent half-open grid traversal used only by the tests to predict
// which raster cells a segment crosses (kept separate from production code).
std::vector<std::pair<int, int>> cellsCrossed(Point2D a, Point2D b,
                                              int width, int height) {
  std::vector<std::pair<int, int>> out;
  const double dx = b.x - a.x;
  const double dy = b.y - a.y;
  int x = static_cast<int>(std::floor(a.x));
  int y = static_cast<int>(std::floor(a.y));
  const int xe = static_cast<int>(std::floor(b.x));
  const int ye = static_cast<int>(std::floor(b.y));
  const int sx = (dx > 0) - (dx < 0);
  const int sy = (dy > 0) - (dy < 0);
  const double inf = 1.0 / 0.0;
  double tmx = inf, tmy = inf;
  if (dx > 0) tmx = (std::floor(a.x) + 1 - a.x) / dx;
  else if (dx < 0) tmx = (a.x - std::floor(a.x)) / -dx;
  if (dy > 0) tmy = (std::floor(a.y) + 1 - a.y) / dy;
  else if (dy < 0) tmy = (a.y - std::floor(a.y)) / -dy;
  const double tdx = dx ? std::abs(1 / dx) : inf;
  const double tdy = dy ? std::abs(1 / dy) : inf;
  for (;;) {
    if (x >= 0 && x < width && y >= 0 && y < height) {
      out.emplace_back(x, y);
    }
    if (x == xe && y == ye) {
      break;
    }
    if (tmx < tmy) {
      x += sx;
      tmx += tdx;
    } else {
      y += sy;
      tmy += tdy;
    }
  }
  return out;
}

Point2D project(const Camera& cam, const Point3D& p) {
  return cam.viewportTransform(cam.projectTransform(cam.viewTransform(p)));
}

// A renderer probe that exposes the protected pixel buffer.
struct FwdProbe : ForwardRasterizer {
  using ForwardRasterizer::ForwardRasterizer;
  const std::vector<RGBColor>& pixels() const { return m_pixels; }
};
struct DefProbe : DeferredRasterizer {
  using DeferredRasterizer::DeferredRasterizer;
  const std::vector<RGBColor>& pixels() const { return m_pixels; }
};

// Builds a camera-space plane (normal towards the camera) spanning the
// given world half-extents at depth z, as two triangles in one object.
GeometryObject* makePlane(FlatMaterial* mat, double hx, double hy, double z,
                          const RGBColor& color = RGBColor(1, 1, 1)) {
  std::vector<Point3D> verts{
      Point3D(-hx, -hy, z), Point3D(hx, -hy, z),
      Point3D(hx, hy, z), Point3D(-hx, hy, z)};
  std::vector<RGBColor> colors(4, color);
  std::vector<uint32_t> indices{0, 1, 2, 0, 2, 3};
  return new GeometryObject(mat, verts, colors, {}, indices);
}

// A thin, tall board facing the camera.
GeometryObject* makeBoard(FlatMaterial* mat, double x0, double x1,
                          double y0, double y1, double z) {
  std::vector<Point3D> verts{
      Point3D(x0, y0, z), Point3D(x1, y0, z),
      Point3D(x1, y1, z), Point3D(x0, y1, z)};
  std::vector<RGBColor> colors(4, RGBColor(1, 1, 1));
  std::vector<uint32_t> indices{0, 1, 2, 0, 2, 3};
  return new GeometryObject(mat, verts, colors, {}, indices);
}

} // namespace

// =========================================================================
// capture group: frame contents, validity, background and buffer ownership
// =========================================================================

static int capture_background_and_validity() {
  World world;
  FwdProbe renderer(&world);
  PerspectiveCamera cam({0, 0, 0}, {0, 0, 1}, 4, 4, &renderer, 1, 100, 90);
  world.m_camera = &cam;

  horizon::Frame frame;
  frame.width = 2;
  frame.height = 2;
  frame.samples = {
      {Point3D(0, 0, 5), Vector3D(0, 0, -1), true},
      {Point3D(1, 0, 5), Vector3D(0, 0, -1), false},
      {Point3D(0, 1, 5), Vector3D(0, 0, -1), false},
      {Point3D(1, 1, 5), Vector3D(0, 0, -1), true},
  };
  horizon::Settings settings{3.0, 0.0, 4};
  horizon::Result out = horizon::evaluate(frame, cam, settings, true);

  TASK_CHECK(out.ao.size() == 4);
  TASK_CHECK(out.bent.size() == 4);
  // Background cells keep full ambient and a zero bent normal.
  TASK_CHECK(close(out.ao[1], 1.0));
  TASK_CHECK(close(out.ao[2], 1.0));
  TASK_CHECK(close(out.bent[1].x, 0.0) && close(out.bent[1].y, 0.0) &&
             close(out.bent[1].z, 0.0));
  // Valid cells always produce a unit bent normal.
  for (std::size_t i : {std::size_t(0), std::size_t(3)}) {
    const double len = std::sqrt(out.bent[i] * out.bent[i]);
    TASK_CHECK(close(len, 1.0, 1e-12));
    TASK_CHECK(out.ao[i] > 0.0 && out.ao[i] <= 1.0 + 1e-12);
  }
  return 0;
}

static int capture_frame_is_immutable() {
  World world;
  FwdProbe renderer(&world);
  PerspectiveCamera cam({0, 0, 0}, {0, 0, 1}, 8, 8, &renderer, 1, 100, 90);
  world.m_camera = &cam;

  horizon::Frame frame;
  frame.width = 2;
  frame.height = 1;
  frame.samples = {
      {Point3D(0.3, -0.2, 5), Vector3D(0.1, 0.2, -1), true},
      {Point3D(-0.7, 0.4, 6), Vector3D(-0.3, 0.0, -1), true},
  };
  const horizon::Frame snapshot = frame;
  horizon::Settings settings{2.5, 0.1, 6};
  (void)horizon::evaluate(frame, cam, settings, true);
  (void)horizon::evaluate(frame, cam, settings, false);

  TASK_CHECK(frame.width == snapshot.width && frame.height == snapshot.height);
  TASK_CHECK(frame.samples.size() == snapshot.samples.size());
  for (std::size_t i = 0; i < frame.samples.size(); ++i) {
    TASK_CHECK(close(frame.samples[i].position.x, snapshot.samples[i].position.x));
    TASK_CHECK(close(frame.samples[i].position.y, snapshot.samples[i].position.y));
    TASK_CHECK(close(frame.samples[i].position.z, snapshot.samples[i].position.z));
    TASK_CHECK(close(frame.samples[i].normal.x, snapshot.samples[i].normal.x));
    TASK_CHECK(close(frame.samples[i].normal.y, snapshot.samples[i].normal.y));
    TASK_CHECK(close(frame.samples[i].normal.z, snapshot.samples[i].normal.z));
    TASK_CHECK(frame.samples[i].valid == snapshot.samples[i].valid);
  }
  return 0;
}

static int capture_renderer_lifecycle() {
  World world;
  FwdProbe renderer(&world);
  PerspectiveCamera cam({0, 0, 0}, {0, 0, 1}, 8, 8, &renderer, 1, 100, 90);
  world.m_camera = &cam;
  FlatMaterial mat(RGBColor(0.4f), RGBColor(0.0f), 1.0f);
  GeometryObject* plane = makePlane(&mat, 6.0, 6.0, 8.0);
  world.m_objects = {plane};

  // Default off: no horizon result before configuration.
  renderer.render(true, false);
  TASK_CHECK(renderer.horizonResult().ao.empty());

  horizon::Settings settings{4.0, 0.0, 8};
  renderer.setHorizon(&settings);
  renderer.render(true, false);
  TASK_CHECK(renderer.horizonResult().ao.size() == 64);
  horizon::Result kept = renderer.horizonResult(); // caller-owned copy

  // Shadows enabled must suppress the horizon path and clear the result.
  renderer.render(true, true);
  TASK_CHECK(renderer.horizonResult().ao.empty());

  // Disabling with nullptr also clears on the next render.
  renderer.setHorizon(&settings);
  renderer.render(true, false);
  TASK_CHECK(renderer.horizonResult().ao.size() == 64);
  renderer.setHorizon(nullptr);
  renderer.render(true, false);
  TASK_CHECK(renderer.horizonResult().ao.empty());

  // The historical copy survives later renders.
  TASK_CHECK(kept.ao.size() == 64);
  TASK_CHECK(kept.bent.size() == 64);
  return 0;
}

static int capture_no_cross_frame_or_renderer() {
  World world;
  FwdProbe fwd(&world);
  DefProbe def(&world);
  PerspectiveCamera cam({0, 0, 0}, {0, 0, 1}, 8, 8, &fwd, 1, 100, 90);
  world.m_camera = &cam;
  def.set_camera(&cam);
  FlatMaterial mat(RGBColor(0.4f), RGBColor(0.0f), 1.0f);

  GeometryObject* small = makePlane(&mat, 1.0, 1.0, 8.0);
  world.m_objects = {small};
  horizon::Settings settings{3.0, 0.0, 6};
  fwd.setHorizon(&settings);
  def.setHorizon(&settings);
  fwd.render(true, false);
  const auto small_depth = fwd.get_depth_buffer();
  const std::size_t small_covered =
      std::count_if(small_depth.begin(), small_depth.end(),
                    [&](double d) { return d < cam.get_far_plane(); });

  GeometryObject* big = makePlane(&mat, 8.0, 8.0, 8.0);
  world.m_objects = {big};
  // Interleave the two renderers; each must consume the current geometry.
  def.render(true, false);
  fwd.render(true, false);
  TASK_CHECK(fwd.horizonResult().ao.size() == 64);
  TASK_CHECK(def.horizonResult().ao.size() == 64);
  // The larger plane covers strictly more pixels in the fresh result.
  const auto big_depth = fwd.get_depth_buffer();
  const std::size_t big_covered =
      std::count_if(big_depth.begin(), big_depth.end(),
                    [&](double d) { return d < cam.get_far_plane(); });
  TASK_CHECK(big_covered > small_covered);
  // Both renderers share one AO definition for the same geometry.
  for (std::size_t i = 0; i < 64; ++i) {
    TASK_CHECK(close(fwd.horizonResult().ao[i], def.horizonResult().ao[i], 1e-12));
  }
  return 0;
}

// =========================================================================
// horizon group: hand-computed h / AO / bent, traversal and boundaries
// =========================================================================

static int horizon_single_occluder_hand_values() {
  World world;
  FwdProbe renderer(&world);
  PerspectiveCamera cam({0, 0, 0}, {0, 0, 1}, 8, 8, &renderer, 1, 100, 90);
  world.m_camera = &cam;

  horizon::Frame frame;
  frame.width = 8;
  frame.height = 8;
  for (int i = 0; i < 64; ++i) {
    frame.samples.push_back({Point3D(), Vector3D(0, 0, 1), false});
  }
  const int centre = 4 * 8 + 4;
  const int occluder = 6 * 8 + 4;
  frame.samples[centre] = {Point3D(0, 0, 5), Vector3D(0, 0, -1), true};
  frame.samples[occluder] = {Point3D(0, 2, 4), Vector3D(0, 0, -1), true};

  // Hand geometry: delta = (0,2,-1), vertical (delta.N) = 1, horizontal
  // length = 2, h = atan2(1, 2), cos^2 h = 0.8,
  // AO = (3 + cos^2 h) / 4 = 0.95 for K = 4.
  const double h = std::atan2(1.0, 2.0);
  const double expected_ao = (3.0 + std::cos(h) * std::cos(h)) / 4.0;
  TASK_CHECK(close(expected_ao, 0.95, 1e-12));

  horizon::Settings settings{4.0, 0.0, 4};
  horizon::Result ref = horizon::evaluate(frame, cam, settings, false);
  horizon::Result acc = horizon::evaluate(frame, cam, settings, true);
  TASK_CHECK(close(ref.ao[centre], expected_ao));
  TASK_CHECK(close(acc.ao[centre], expected_ao));
  // Bent normal stays unit length and tilts away from the occluder (-y).
  const double bent_len = std::sqrt(ref.bent[centre] * ref.bent[centre]);
  TASK_CHECK(close(bent_len, 1.0, 1e-12));
  TASK_CHECK(ref.bent[centre].y < 0.0);
  return 0;
}

static int horizon_cell_traversal_independent() {
  World world;
  FwdProbe renderer(&world);
  PerspectiveCamera cam({0, 0, 0}, {0, 0, 1}, 8, 8, &renderer, 1, 100, 90);
  world.m_camera = &cam;

  const Point3D centre_pos(0, 0, 5);
  const Vector3D normal(0, 0, -1);
  // For N=(0,0,-1): T0=(0,1,0), B=N^T0=(1,0,0). The four tangents are the
  // +/- world axes, so a k=0 segment runs straight along +y.
  const Vector3D t0(0, 1, 0);
  const Vector3D b(1, 0, 0);
  const double radius = 4.0;

  // Independent prediction of the cells crossed by each of the four rays.
  std::vector<std::vector<std::pair<int, int>>> per_dir;
  for (int k = 0; k < 4; ++k) {
    const double angle = PI * k / 2.0;
    const Vector3D tangent = t0 * std::cos(angle) + b * std::sin(angle);
    const Point2D ra = project(cam, centre_pos);
    const Point2D rb = project(cam, centre_pos + tangent * radius);
    per_dir.push_back(cellsCrossed(ra, rb, 8, 8));
  }

  auto cell_of = [&](const Point3D& q) {
    const Point2D qr = project(cam, q);
    return std::make_pair(static_cast<int>(std::floor(qr.x)),
                          static_cast<int>(std::floor(qr.y)));
  };
  auto crossed_by_any = [&](std::pair<int, int> cell) {
    for (const auto& cells : per_dir) {
      if (std::find(cells.begin(), cells.end(), cell) != cells.end()) {
        return true;
      }
    }
    return false;
  };

  // Occluder along the +y tangent: its cell must be crossed by the k=0 ray.
  const Point3D in_point = centre_pos + t0 * 2.0 + normal * 0.5;
  const auto in_cell = cell_of(in_point);
  TASK_CHECK(std::find(per_dir[0].begin(), per_dir[0].end(), in_cell) !=
             per_dir[0].end());

  // Diagonal occluder: its cell is crossed by none of the four axis rays.
  const Point3D out_point =
      centre_pos + b * 1.5 + t0 * 1.5 + normal * 0.5;
  const auto out_cell = cell_of(out_point);
  TASK_CHECK(!crossed_by_any(out_cell));

  auto frame_with = [&](const Point3D& q) {
    horizon::Frame frame;
    frame.width = 8;
    frame.height = 8;
    for (int i = 0; i < 64; ++i) {
      frame.samples.push_back({Point3D(), normal, false});
    }
    frame.samples[4 * 8 + 4] = {centre_pos, normal, true};
    const auto cell = cell_of(q);
    frame.samples[cell.second * 8 + cell.first] = {q, normal, true};
    return frame;
  };

  horizon::Settings settings{radius, 0.0, 4};
  const horizon::Result r_in =
      horizon::evaluate(frame_with(in_point), cam, settings, false);
  const horizon::Result r_out =
      horizon::evaluate(frame_with(out_point), cam, settings, false);
  // Only the occluder in a traversed cell can lower the ambient term.
  TASK_CHECK(r_in.ao[4 * 8 + 4] < 0.9999);
  TASK_CHECK(close(r_out.ao[4 * 8 + 4], 1.0, 1e-12));
  return 0;
}

static int horizon_tilted_normal_hand_values() {
  World world;
  FwdProbe renderer(&world);
  PerspectiveCamera cam({0, 0, 0}, {0, 0, 1}, 12, 12, &renderer, 1, 100, 90);
  world.m_camera = &cam;

  const Vector3D n_raw(0, 3, -4);
  Vector3D n = n_raw;
  n.normalize(); // (0, 0.6, -0.8)
  Vector3D axis(1, 0, 0); // smallest |dot| axis is x
  Vector3D t0 = axis ^ n;
  t0.normalize();
  const Point3D p(0, 0, 10);
  const double d = 2.5;
  const double v = 0.8;
  const Point3D q = p + t0 * d + n * v;

  horizon::Frame frame;
  frame.width = 12;
  frame.height = 12;
  for (int i = 0; i < 144; ++i) {
    frame.samples.push_back({Point3D(), Vector3D(0, 0, 1), false});
  }
  const int centre = 6 * 12 + 6;
  frame.samples[centre] = {p, n, true};
  const Point2D qr = project(cam, q);
  const int qi = static_cast<int>(std::floor(qr.y)) * 12 +
                 static_cast<int>(std::floor(qr.x));
  TASK_CHECK(qi >= 0 && qi < 144 && qi != centre);
  frame.samples[qi] = {q, n, true};

  const double h = std::atan2(v, d); // bias = 0
  horizon::Settings settings{3.0, 0.0, 4};
  const horizon::Result ref = horizon::evaluate(frame, cam, settings, false);
  const horizon::Result acc = horizon::evaluate(frame, cam, settings, true);
  const double expected = (3.0 + std::cos(h) * std::cos(h)) / 4.0;
  TASK_CHECK(close(ref.ao[centre], expected, 1e-9));
  TASK_CHECK(close(acc.ao[centre], expected, 1e-9));
  return 0;
}

static int horizon_radius_and_bias_boundaries() {
  World world;
  FwdProbe renderer(&world);
  PerspectiveCamera cam({0, 0, 0}, {0, 0, 1}, 8, 8, &renderer, 1, 100, 90);
  world.m_camera = &cam;

  auto build = [&](const Point3D& q) {
    horizon::Frame frame;
    frame.width = 8;
    frame.height = 8;
    for (int i = 0; i < 64; ++i) {
      frame.samples.push_back({Point3D(), Vector3D(0, 0, 1), false});
    }
    frame.samples[4 * 8 + 4] = {Point3D(0, 0, 5), Vector3D(0, 0, -1), true};
    const Point2D qr = project(cam, q);
    const int qi = static_cast<int>(std::floor(qr.y)) * 8 +
                   static_cast<int>(std::floor(qr.x));
    frame.samples[qi] = {q, Vector3D(0, 0, -1), true};
    return frame;
  };

  // Occluder with positive elevation; distance is measured exactly.
  const Point3D q = Point3D(0, 0, 5) + Vector3D(0, 1.6, 0) +
                    Vector3D(0, 0, -1) * 0.6; // (0, 1.6, 4.4)
  const double distance = Point3D(0, 0, 5).distance(q); // sqrt(2.92)
  TASK_CHECK(distance > 1.7 && distance < 1.72);
  horizon::Frame frame_r = build(q);

  // Radius exactly at the distance: included (the exclusion gate is > R).
  horizon::Settings exact{distance, 0.0, 4};
  horizon::Result r_exact = horizon::evaluate(frame_r, cam, exact, false);
  TASK_CHECK(r_exact.ao[4 * 8 + 4] < 0.9999);

  // Radius just below the distance: the candidate is excluded.
  horizon::Settings smaller{distance - 0.01, 0.0, 4};
  horizon::Result r_small = horizon::evaluate(frame_r, cam, smaller, false);
  TASK_CHECK(close(r_small.ao[4 * 8 + 4], 1.0, 1e-12));

  // A bias above the 0.6 height forces h = 0, so AO returns to 1.
  horizon::Settings biased{distance + 0.5, 0.61, 4};
  horizon::Result r_bias = horizon::evaluate(frame_r, cam, biased, false);
  TASK_CHECK(close(r_bias.ao[4 * 8 + 4], 1.0, 1e-12));
  horizon::Settings unbiased{distance + 0.5, 0.0, 4};
  horizon::Result r_nobias = horizon::evaluate(frame_r, cam, unbiased, false);
  TASK_CHECK(r_nobias.ao[4 * 8 + 4] < 0.9999);
  return 0;
}

static int horizon_rotated_camera_symmetry() {
  // Reference arrangement looking down +z.
  World world_a;
  FwdProbe renderer_a(&world_a);
  PerspectiveCamera cam_a({0, 0, 0}, {0, 0, 1}, 8, 8, &renderer_a, 1, 100, 90);
  world_a.m_camera = &cam_a;

  // Rotated arrangement looking down +x; every world point is the same
  // rigid rotation of the reference scene.
  World world_b;
  FwdProbe renderer_b(&world_b);
  PerspectiveCamera cam_b({0, 0, 0}, {1, 0, 0}, 8, 8, &renderer_b, 1, 100, 90);
  world_b.m_camera = &cam_b;

  horizon::Frame fa;
  fa.width = fa.height = 8;
  horizon::Frame fb;
  fb.width = fb.height = 8;
  for (int i = 0; i < 64; ++i) {
    fa.samples.push_back({Point3D(), Vector3D(0, 0, 1), false});
    fb.samples.push_back({Point3D(), Vector3D(0, 0, 1), false});
  }
  const int centre = 4 * 8 + 4;
  const int occ = 6 * 8 + 4;
  fa.samples[centre] = {Point3D(0, 0, 5), Vector3D(0, 0, -1), true};
  fa.samples[occ] = {Point3D(0, 2, 4), Vector3D(0, 0, -1), true};
  // Rotate +z -> +x, +y -> +y, and the normal -z -> -x.
  fb.samples[centre] = {Point3D(5, 0, 0), Vector3D(-1, 0, 0), true};
  fb.samples[occ] = {Point3D(4, 2, 0), Vector3D(-1, 0, 0), true};

  horizon::Settings settings{4.0, 0.0, 4};
  const horizon::Result ra = horizon::evaluate(fa, cam_a, settings, true);
  const horizon::Result rb = horizon::evaluate(fb, cam_b, settings, true);
  TASK_CHECK(close(ra.ao[centre], rb.ao[centre], 1e-12));
  TASK_CHECK(close(ra.ao[centre], 0.95, 1e-9));
  return 0;
}

static int horizon_near_plane_clipping() {
  World world;
  FwdProbe renderer(&world);
  // Near plane at z=2; the centre sits just in front of it.
  PerspectiveCamera cam({0, 0, 0}, {0, 0, 1}, 16, 16, &renderer, 2, 100, 90);
  world.m_camera = &cam;

  horizon::Frame frame;
  frame.width = 16;
  frame.height = 16;
  for (int i = 0; i < 256; ++i) {
    frame.samples.push_back({Point3D(), Vector3D(0, 0, 1), false});
  }
  const int centre = 8 * 16 + 8;
  frame.samples[centre] = {Point3D(0, 0, 2.2), Vector3D(0, 0, -1), true};
  // Occluder still inside the frustum; full-radius rays cross the near
  // plane and must be clipped without producing NaNs.
  frame.samples[8 * 16 + 10] = {Point3D(0, 1.0, 2.1), Vector3D(0, 0, -1), true};

  horizon::Settings settings{5.0, 0.0, 8};
  horizon::Result ref = horizon::evaluate(frame, cam, settings, false);
  horizon::Result acc = horizon::evaluate(frame, cam, settings, true);
  for (std::size_t i = 0; i < frame.samples.size(); ++i) {
    TASK_CHECK(std::isfinite(ref.ao[i]) && std::isfinite(acc.ao[i]));
    TASK_CHECK(close(ref.ao[i], acc.ao[i], 1e-9));
    TASK_CHECK(std::isfinite(acc.bent[i].x) && std::isfinite(acc.bent[i].y) &&
               std::isfinite(acc.bent[i].z));
  }
  TASK_CHECK(ref.ao[centre] < 0.9999);
  return 0;
}

static int horizon_validation_throws() {
  World world;
  FwdProbe renderer(&world);
  PerspectiveCamera cam({0, 0, 0}, {0, 0, 1}, 4, 4, &renderer, 1, 100, 90);
  world.m_camera = &cam;
  horizon::Frame frame;
  frame.width = 2;
  frame.height = 2;
  frame.samples.resize(4);
  frame.samples[0] = {Point3D(0, 0, 5), Vector3D(0, 0, -1), true};

  auto throws = [&](const horizon::Settings& s, const horizon::Frame& f) {
    try {
      (void)horizon::evaluate(f, cam, s, true);
      return false;
    } catch (const std::invalid_argument&) {
      return true;
    }
  };
  TASK_CHECK(throws(horizon::Settings{0.0, 0.0, 4}, frame));
  TASK_CHECK(throws(horizon::Settings{-1.0, 0.0, 4}, frame));
  TASK_CHECK(throws(horizon::Settings{std::nan(""), 0.0, 4}, frame));
  TASK_CHECK(throws(horizon::Settings{2.0, -0.1, 4}, frame));
  TASK_CHECK(throws(horizon::Settings{2.0, std::nan(""), 4}, frame));
  TASK_CHECK(throws(horizon::Settings{2.0, 0.0, 3}, frame));

  horizon::Settings good{2.0, 0.0, 4};
  horizon::Frame bad_size = frame;
  bad_size.samples.resize(3);
  TASK_CHECK(throws(good, bad_size));
  horizon::Frame zero_dim;
  zero_dim.width = 0;
  zero_dim.height = 2;
  zero_dim.samples.clear();
  TASK_CHECK(throws(good, zero_dim));
  horizon::Frame zero_normal = frame;
  zero_normal.samples[0].normal = Vector3D(0, 0, 0);
  TASK_CHECK(throws(good, zero_normal));
  return 0;
}

// =========================================================================
// hierarchy group: pyramid agreement, statistics and the leaf budget
// =========================================================================

static horizon::Frame makeDenseFrame(int width, int height, double spacing,
                                     double depth) {
  horizon::Frame frame;
  frame.width = width;
  frame.height = height;
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      const Point3D p((x - width / 2.0) * spacing,
                      (y - height / 2.0) * spacing,
                      depth + 0.3 * std::sin(x * 1.3 + y * 0.7));
      const Vector3D n(0.2 * std::sin(x), 0.2 * std::cos(y), -1.0);
      frame.samples.push_back({p, n, true});
    }
  }
  return frame;
}

static int hierarchy_matches_reference() {
  World world;
  FwdProbe renderer(&world);
  PerspectiveCamera cam({0, 0, 0}, {0, 0, 1}, 24, 24, &renderer, 1, 200, 90);
  world.m_camera = &cam;

  const horizon::Frame dense = makeDenseFrame(24, 18, 0.7, 12.0);
  const horizon::Settings settings{3.0, 0.05, 8};
  const horizon::Result ref = horizon::evaluate(dense, cam, settings, false);
  const horizon::Result acc = horizon::evaluate(dense, cam, settings, true);
  TASK_CHECK(ref.ao.size() == acc.ao.size());
  for (std::size_t i = 0; i < dense.samples.size(); ++i) {
    TASK_CHECK(close(ref.ao[i], acc.ao[i], 1e-9));
    TASK_CHECK(close(ref.bent[i].x, acc.bent[i].x, 1e-9));
    TASK_CHECK(close(ref.bent[i].y, acc.bent[i].y, 1e-9));
    TASK_CHECK(close(ref.bent[i].z, acc.bent[i].z, 1e-9));
  }
  // The reference walk has no pyramid nodes, so it never skips any.
  TASK_CHECK(ref.skipped_nodes == 0);
  TASK_CHECK(acc.skipped_nodes > 0);
  return 0;
}

static int hierarchy_non_power_of_two() {
  World world;
  FwdProbe renderer(&world);
  PerspectiveCamera cam({0, 0, 0}, {0, 0, 1}, 23, 17, &renderer, 1, 200, 90);
  world.m_camera = &cam;

  const horizon::Frame frame = makeDenseFrame(23, 17, 0.9, 14.0);
  const horizon::Settings settings{4.0, 0.02, 6};
  const horizon::Result ref = horizon::evaluate(frame, cam, settings, false);
  const horizon::Result acc = horizon::evaluate(frame, cam, settings, true);
  for (std::size_t i = 0; i < frame.samples.size(); ++i) {
    TASK_CHECK(close(ref.ao[i], acc.ao[i], 1e-9));
    TASK_CHECK(close(ref.bent[i].z, acc.bent[i].z, 1e-9));
  }
  return 0;
}

static int hierarchy_leaf_budget_with_empty_space() {
  World world;
  FwdProbe renderer(&world);
  PerspectiveCamera cam({0, 0, 0}, {0, 0, 1}, 48, 64, &renderer, 1, 200, 90);
  world.m_camera = &cam;

  // Ground samples occupy only the left half; the right half is a large
  // empty region. A close tall wall establishes a high horizon for the
  // nearby ground, so interior pyramid nodes prune aggressively.
  horizon::Frame frame;
  frame.width = 64;
  frame.height = 48;
  for (int y = 0; y < 48; ++y) {
    for (int x = 0; x < 64; ++x) {
      const bool valid = x < 32;
      const double z = (valid && x >= 26 && x <= 30) ? 14.0 : 20.0;
      const Point3D p((x - 32.0) * 0.5, (y - 24.0) * 0.5, z);
      frame.samples.push_back({p, Vector3D(0, 0, -1), valid});
    }
  }
  const horizon::Settings settings{8.0, 0.0, 12};
  const horizon::Result ref = horizon::evaluate(frame, cam, settings, false);
  const horizon::Result acc = horizon::evaluate(frame, cam, settings, true);

  for (std::size_t i = 0; i < frame.samples.size(); ++i) {
    TASK_CHECK(close(ref.ao[i], acc.ao[i], 1e-9));
  }
  TASK_CHECK(ref.visited_leaves > 0);
  TASK_CHECK(acc.visited_leaves * 2 < ref.visited_leaves);
  TASK_CHECK(acc.skipped_nodes > 0);
  // Every visited leaf really produced a candidate elevation.
  TASK_CHECK(acc.visited_leaves <= ref.visited_leaves);
  return 0;
}

// =========================================================================
// lighting group: real geometry through both production renderers
// =========================================================================

namespace {

struct LightingScene {
  World world;
  FlatMaterial ground_mat;
  FlatMaterial board_mat;
  DirectionalLight light;
  LightingScene()
      : ground_mat(RGBColor(0.4f), RGBColor(0.0f), 1.0f),
        board_mat(RGBColor(0.4f), RGBColor(0.0f), 1.0f),
        light(RGBColor(1, 1, 1), Vector3D(0, 0, 1)) {}
};

} // namespace

static int lighting_ambient_scaled_direct_preserved() {
  LightingScene scene;
  FwdProbe renderer(&scene.world);
  PerspectiveCamera cam({0, 0, 0}, {0, 0, 1}, 24, 32, &renderer, 1, 100, 90);
  scene.world.m_camera = &cam;
  scene.world.m_lights = {&scene.light};
  GeometryObject* plane = makePlane(&scene.ground_mat, 12.0, 12.0, 10.0);
  scene.world.m_objects = {plane};

  renderer.render(true, false);
  const std::vector<RGBColor> off = renderer.pixels();

  horizon::Settings settings{4.0, 0.0, 8};
  renderer.setHorizon(&settings);
  renderer.render(true, false);
  const std::vector<RGBColor> on = renderer.pixels();
  const horizon::Result& ao = renderer.horizonResult();
  TASK_CHECK(ao.ao.size() == 24 * 32);

  const std::size_t pixel = 12 * 32 + 16; // central ground pixel
  TASK_CHECK(ao.ao[pixel] > 0.0 && ao.ao[pixel] <= 1.0 + 1e-12);
  // Shaded model: direct 0.4 + ambient 0.1. Horizon replaces 0.1 by 0.1*ao.
  const double expected_delta = 0.1 * (1.0 - ao.ao[pixel]);
  TASK_CHECK(std::abs((off[pixel].r - on[pixel].r) - expected_delta) < 1e-5);
  // The direct term (color minus the scaled ambient) is unchanged.
  TASK_CHECK(std::abs((on[pixel].r - 0.1 * ao.ao[pixel]) - 0.4) < 1e-5);
  TASK_CHECK(std::abs(off[pixel].r - 0.5) < 1e-5);
  return 0;
}

static int lighting_forward_deferred_depth_and_color() {
  LightingScene scene;
  FwdProbe fwd(&scene.world);
  DefProbe def(&scene.world);
  PerspectiveCamera cam({0, 0, 0}, {0, 0, 1}, 24, 32, &fwd, 1, 100, 90);
  scene.world.m_camera = &cam;
  def.set_camera(&cam);
  scene.world.m_lights = {&scene.light};
  GeometryObject* plane = makePlane(&scene.ground_mat, 12.0, 12.0, 10.0);
  GeometryObject* board = makeBoard(&scene.board_mat, -0.4, 0.4, -6.0, 6.0, 9.5);
  scene.world.m_objects = {plane, board};

  horizon::Settings settings{4.0, 0.0, 8};
  fwd.setHorizon(&settings);
  def.setHorizon(&settings);
  fwd.render(true, false);
  def.render(true, false);

  const auto df = fwd.get_depth_buffer();
  const auto dd = def.get_depth_buffer();
  TASK_CHECK(df.size() == dd.size());
  for (std::size_t i = 0; i < df.size(); ++i) {
    TASK_CHECK(close(df[i], dd[i], 1e-9));
    TASK_CHECK(std::abs(fwd.pixels()[i].r - def.pixels()[i].r) < 1e-5);
    TASK_CHECK(std::abs(fwd.pixels()[i].g - def.pixels()[i].g) < 1e-5);
    TASK_CHECK(std::abs(fwd.pixels()[i].b - def.pixels()[i].b) < 1e-5);
  }
  // Some pixels actually see the closer board.
  const bool board_visible =
      std::any_of(df.begin(), df.end(), [](double d) { return d < 9.9; });
  TASK_CHECK(board_visible);
  return 0;
}

static int lighting_thin_board_contact_darkening() {
  LightingScene scene;
  FwdProbe renderer(&scene.world);
  PerspectiveCamera cam({0, 0, 0}, {0, 0, 1}, 32, 32, &renderer, 1, 100, 90);
  scene.world.m_camera = &cam;
  scene.world.m_lights = {&scene.light};
  GeometryObject* plane = makePlane(&scene.ground_mat, 16.0, 16.0, 10.0);
  // Narrow board (0.6 world units wide) standing just in front of the plane.
  GeometryObject* board = makeBoard(&scene.board_mat, -0.3, 0.3, -8.0, 8.0, 9.0);
  scene.world.m_objects = {plane, board};

  horizon::Settings settings{3.0, 0.0, 12};
  renderer.setHorizon(&settings);
  renderer.render(true, false);
  const horizon::Result& ao = renderer.horizonResult();

  double contact_ao = 1.0;
  std::size_t contact = 0;
  double far_ao = 1.0;
  for (std::size_t i = 0; i < ao.ao.size(); ++i) {
    const int x = static_cast<int>(i % 32);
    if (x >= 13 && x <= 19) {
      if (ao.ao[i] < contact_ao) {
        contact_ao = ao.ao[i];
        contact = i;
      }
    } else if (x <= 4 || x >= 28) {
      far_ao = std::min(far_ao, ao.ao[i]);
    }
  }
  TASK_CHECK(contact_ao < 0.97);
  TASK_CHECK(close(far_ao, 1.0, 1e-9));
  // Darkening touches the ambient term only; direct 0.4 is still present.
  TASK_CHECK(std::abs((renderer.pixels()[contact].r -
                       0.1 * ao.ao[contact]) - 0.4) < 1e-5);
  return 0;
}

static int lighting_two_layers_depth_winner() {
  LightingScene scene;
  FwdProbe renderer(&scene.world);
  PerspectiveCamera cam({0, 0, 0}, {0, 0, 1}, 16, 16, &renderer, 1, 100, 90);
  scene.world.m_camera = &cam;
  scene.world.m_lights = {&scene.light};
  GeometryObject* back = makePlane(&scene.ground_mat, 10.0, 10.0, 12.0);
  GeometryObject* front = makePlane(&scene.board_mat, 3.0, 3.0, 8.0);
  scene.world.m_objects = {back, front};

  horizon::Settings settings{3.0, 0.0, 8};
  renderer.setHorizon(&settings);
  renderer.render(true, false);
  const auto depth = renderer.get_depth_buffer();
  const std::size_t centre = 8 * 16 + 8;
  // The centre is covered by the front layer, which must win the depth test.
  TASK_CHECK(close(depth[centre], 8.0, 1e-6));
  TASK_CHECK(renderer.horizonResult().ao[centre] > 0.0);
  // A pixel covered by the back layer but outside the smaller front layer.
  const std::size_t ring = 3 * 16 + 3;
  TASK_CHECK(close(depth[ring], 12.0, 1e-6));
  return 0;
}

static int lighting_switches_and_default_off() {
  LightingScene scene;
  FwdProbe renderer(&scene.world);
  PerspectiveCamera cam({0, 0, 0}, {0, 0, 1}, 16, 16, &renderer, 1, 100, 90);
  scene.world.m_camera = &cam;
  scene.world.m_lights = {&scene.light};
  scene.world.m_objects = {makePlane(&scene.ground_mat, 8.0, 8.0, 10.0)};

  // Feature is off until explicitly enabled.
  renderer.render(true, false);
  TASK_CHECK(renderer.horizonResult().ao.empty());

  // Unshaded render still works and never produces an AO result.
  horizon::Settings settings{3.0, 0.0, 8};
  renderer.setHorizon(&settings);
  renderer.render(false, false);
  TASK_CHECK(renderer.horizonResult().ao.empty());

  // Shaded + shadows off runs the path.
  renderer.render(true, false);
  TASK_CHECK(renderer.horizonResult().ao.size() == 256);

  // Shadows on keeps legacy behavior and disables AO.
  renderer.render(true, true);
  TASK_CHECK(renderer.horizonResult().ao.empty());

  // Invalid settings are rejected at configuration time.
  bool threw = false;
  try {
    horizon::Settings bad{1.0, 0.0, 2};
    renderer.setHorizon(&bad);
  } catch (const std::invalid_argument&) {
    threw = true;
  }
  TASK_CHECK(threw);
  return 0;
}

// =========================================================================
// Registration
// =========================================================================

const struct task_case task_cases[] = {
    // capture
    {"capture", "background_and_validity", capture_background_and_validity},
    {"capture", "frame_is_immutable", capture_frame_is_immutable},
    {"capture", "renderer_lifecycle", capture_renderer_lifecycle},
    {"capture", "no_cross_frame_or_renderer", capture_no_cross_frame_or_renderer},
    // horizon
    {"horizon", "single_occluder_hand_values", horizon_single_occluder_hand_values},
    {"horizon", "cell_traversal_independent", horizon_cell_traversal_independent},
    {"horizon", "tilted_normal_hand_values", horizon_tilted_normal_hand_values},
    {"horizon", "radius_and_bias_boundaries", horizon_radius_and_bias_boundaries},
    {"horizon", "rotated_camera_symmetry", horizon_rotated_camera_symmetry},
    {"horizon", "near_plane_clipping", horizon_near_plane_clipping},
    {"horizon", "validation_throws", horizon_validation_throws},
    // hierarchy
    {"hierarchy", "matches_reference", hierarchy_matches_reference},
    {"hierarchy", "non_power_of_two", hierarchy_non_power_of_two},
    {"hierarchy", "leaf_budget_with_empty_space", hierarchy_leaf_budget_with_empty_space},
    // lighting
    {"lighting", "ambient_scaled_direct_preserved", lighting_ambient_scaled_direct_preserved},
    {"lighting", "forward_deferred_depth_and_color", lighting_forward_deferred_depth_and_color},
    {"lighting", "thin_board_contact_darkening", lighting_thin_board_contact_darkening},
    {"lighting", "two_layers_depth_winner", lighting_two_layers_depth_winner},
    {"lighting", "switches_and_default_off", lighting_switches_and_default_off},
};

const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);

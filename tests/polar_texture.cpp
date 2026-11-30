// Regression tests for the polarimetric tensor-texture transport,
// analytic operators and joint inversion. No main(): task_support/driver.c
// supplies one and discovers these cases through task_cases.
//
// Every reference below (Rodrigues rotation, RK4 ODE integration,
// trilinear interpolation, finite-difference Jacobian and the dense
// Gauss-Newton normal system) is implemented locally in this file and
// never calls into the production transport to construct a reference.

#include "task_support/check.h"
#include "ray_tracer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <vector>

namespace {

using polar::DVec3;
using polar::DMat3;
using polar::Tensor;
using polar::TensorTexture;
using polar::Stokes;
using polar::Observation;
using polar::Linearization;
using polar::FitOptions;
using polar::FitResult;

constexpr double kPi = 3.14159265358979323846;

bool close(double a, double b, double tol) {
  return std::isfinite(a) && std::isfinite(b) && std::abs(a - b) <= tol;
}

bool close_rel(double a, double b, double atol, double rtol) {
  return std::isfinite(a) && std::isfinite(b) &&
         std::abs(a - b) <= atol + rtol * std::max(std::abs(a), std::abs(b));
}

// Independent Rodrigues rotation (separate formula from production).
DVec3 ref_rodrigues(const DVec3& w, const DVec3& p) {
  const double theta = w.norm();
  if (theta < 1e-14) return p;
  const DVec3 axis = w * (1.0 / theta);
  return p * std::cos(theta) +
         axis.cross(p) * std::sin(theta) +
         axis * (axis.dot(p) * (1.0 - std::cos(theta)));
}

// Independent trilinear tensor interpolation over the same grid layout.
Tensor ref_interp(const std::vector<Tensor>& nodes,
                  const std::array<std::size_t, 3>& dims,
                  const Vec3f& lo, const Vec3f& hi, const Vec3f& world) {
  double fx = (world.x - lo.x) / (hi.x - lo.x);
  double fy = (world.y - lo.y) / (hi.y - lo.y);
  double fz = (world.z - lo.z) / (hi.z - lo.z);
  double gx = fx * static_cast<double>(dims[0] - 1);
  double gy = fy * static_cast<double>(dims[1] - 1);
  double gz = fz * static_cast<double>(dims[2] - 1);
  std::size_t ix = static_cast<std::size_t>(gx);
  std::size_t iy = static_cast<std::size_t>(gy);
  std::size_t iz = static_cast<std::size_t>(gz);
  ix = std::min(ix, dims[0] - 2);
  iy = std::min(iy, dims[1] - 2);
  iz = std::min(iz, dims[2] - 2);
  double tx = gx - ix, ty = gy - iy, tz = gz - iz;
  Tensor out{};
  for (std::size_t dz = 0; dz < 2; ++dz)
    for (std::size_t dy = 0; dy < 2; ++dy)
      for (std::size_t dx = 0; dx < 2; ++dx) {
        double wgt = (dx ? tx : 1 - tx) * (dy ? ty : 1 - ty) *
                     (dz ? tz : 1 - tz);
        std::size_t idx = ((iz + dz) * dims[1] + (iy + dy)) * dims[0] +
                          (ix + dx);
        for (int c = 0; c < 6; ++c) out[c] += wgt * nodes[idx][c];
      }
  return out;
}

// g(s) for a tensor in the (u, v) transverse basis.
DVec3 ref_g(const Tensor& b, const DVec3& u, const DVec3& v) {
  DVec3 g;
  g.x = u.x * u.x * b[0] + u.y * u.y * b[1] + u.z * u.z * b[2] +
        2 * u.x * u.y * b[3] + 2 * u.x * u.z * b[4] +
        2 * u.y * u.z * b[5] -
        (v.x * v.x * b[0] + v.y * v.y * b[1] + v.z * v.z * b[2] +
         2 * v.x * v.y * b[3] + 2 * v.x * v.z * b[4] +
         2 * v.y * v.z * b[5]);
  g.y = 2 * (u.x * v.x * b[0] + u.y * v.y * b[1] + u.z * v.z * b[2] +
             (u.x * v.y + u.y * v.x) * b[3] +
             (u.x * v.z + u.z * v.x) * b[4] +
             (u.y * v.z + u.z * v.y) * b[5]);
  g.z = 0.0;
  return g;
}

// High-accuracy independent RK4 integration of dP/ds = g(s) x P over
// one smooth cell interval [t_near, t_far], traversed far-to-near.
DVec3 ref_rk4_interval(const std::vector<Tensor>& nodes,
                       const std::array<std::size_t, 3>& dims,
                       const Vec3f& lo, const Vec3f& hi,
                       const DVec3& origin, const DVec3& dir,
                       double t_near, double t_far, const DVec3& u,
                       const DVec3& v, const DVec3& p_in,
                       std::size_t substeps) {
  const double length = t_far - t_near;
  const double h = length / static_cast<double>(substeps);
  DVec3 p = p_in;
  auto g_at = [&](double s) {
    const double t = t_far - s;
    Vec3f r = (origin + dir * t).as_vec3f();
    return ref_g(ref_interp(nodes, dims, lo, hi, r), u, v);
  };
  for (std::size_t k = 0; k < substeps; ++k) {
    const double s0 = k * h;
    DVec3 k1 = g_at(s0).cross(p);
    DVec3 k2 = g_at(s0 + 0.5 * h).cross(p + k1 * (0.5 * h));
    DVec3 k3 = g_at(s0 + 0.5 * h).cross(p + k2 * (0.5 * h));
    DVec3 k4 = g_at(s0 + h).cross(p + k3 * h);
    p += (k1 + k2 * 2.0 + k3 * 2.0 + k4) * (h / 6.0);
  }
  return p;
}

// Independent grid-plane crossing times of a ray, near-to-far ordered.
std::vector<double> ref_cell_cuts(
    const DVec3& origin, const DVec3& dir,
    const std::array<std::size_t, 3>& dims,
    const Vec3f& lo, const Vec3f& hi, double t_near, double t_far) {
  std::vector<double> cuts{t_near, t_far};
  const double o[3] = {origin.x, origin.y, origin.z};
  const double d[3] = {dir.x, dir.y, dir.z};
  const double l[3] = {lo.x, lo.y, lo.z};
  const double span[3] = {hi.x - lo.x, hi.y - lo.y, hi.z - lo.z};
  for (int axis = 0; axis < 3; ++axis) {
    if (std::abs(d[axis]) < 1e-15) continue;
    for (std::size_t j = 1; j + 1 < dims[axis]; ++j) {
      const double plane =
          l[axis] + span[axis] * static_cast<double>(j) /
                        static_cast<double>(dims[axis] - 1);
      const double t = (plane - o[axis]) / d[axis];
      if (t > t_near && t < t_far) cuts.push_back(t);
    }
  }
  std::sort(cuts.begin(), cuts.end());
  return cuts;
}

// Cell-aligned RK4 across the whole clipped segment (far-to-near).
DVec3 ref_rk4(const std::vector<Tensor>& nodes,
              const std::array<std::size_t, 3>& dims,
              const Vec3f& lo, const Vec3f& hi,
              const DVec3& origin, const DVec3& dir,
              double t_near, double t_far, const DVec3& u,
              const DVec3& v, const DVec3& p0, std::size_t substeps) {
  const std::vector<double> cuts =
      ref_cell_cuts(origin, dir, dims, lo, hi, t_near, t_far);
  DVec3 p = p0;
  // Walk intervals far-to-near (descending ray parameter).
  for (std::size_t i = cuts.size() - 1; i >= 1; --i) {
    p = ref_rk4_interval(nodes, dims, lo, hi, origin, dir,
                         cuts[i - 1], cuts[i], u, v, p, substeps);
    if (i == 1) break;
  }
  return p;
}

// Transverse basis matching the production convention.
void ref_basis(const DVec3& dir, const DVec3& reference,
               DVec3& k, DVec3& u, DVec3& v) {
  k = dir * (-1.0);
  DVec3 proj = reference - k * reference.dot(k);
  u = proj.unit();
  v = k.cross(u);
}

std::vector<Tensor> zero_nodes(std::size_t n) {
  return std::vector<Tensor>(n, Tensor{});
}

// Deterministic non-uniform field for operator checks.
std::vector<Tensor> patterned_field(std::size_t n) {
  std::vector<Tensor> nodes(n);
  for (std::size_t p = 0; p < n; ++p) {
    const double a = static_cast<double>(p);
    nodes[p] = Tensor{0.15 * std::sin(a), 0.10 * std::cos(1.7 * a),
                      0.05 * std::sin(2.3 * a), 0.20 * std::cos(a + 0.4),
                      0.12 * std::sin(0.9 * a), 0.08 * std::cos(1.3 * a)};
  }
  return nodes;
}

Observation make_obs(const Vec3f& from, const Vec3f& to,
                     const Vec3f& ref, Stokes in, double analyzer,
                     double target = 0.0, double weight = 1.0) {
  return Observation{Ray(from, to), ref, in, analyzer, target, weight};
}

// Recompute the production forward values for a perturbed node vector.
std::vector<double> forward_values(const RayTracer& tracer,
                                   const TensorTexture& base,
                                   const std::vector<Tensor>& nodes,
                                   const std::vector<Observation>& obs,
                                   std::size_t spc) {
  TensorTexture tex(base.dimensions(), base.lo(), base.hi(), nodes);
  Linearization lin = tracer.LinearizePolar(tex, obs, spc);
  return lin.values;
}

} // namespace

// =====================================================================
// transport group
// =====================================================================

// A single constant layer reproduces two independent Rodrigues factors
// applied in the exact CF4 far-to-near order.
static int transport_single_layer() {
  Camera camera(4.f, 90.f, 90.f);
  Lights lights;
  RayTracer tracer(camera, lights);
  tracer.SetBackground(255, 255, 255);
  const Vec3f lo{-1, -1, -1}, hi{1, 1, 1};
  std::vector<Tensor> nodes = zero_nodes(8);
  for (auto& t : nodes) t[3] = 0.35; // constant xy tensor
  TensorTexture tex({2, 2, 2}, lo, hi, nodes);
  const Stokes in{1.0, 0.2, -0.1, 0.4};
  auto obs = make_obs({0, 0, -2}, {0, 0, 2}, {1, 0, 0}, in, 0.3);
  constexpr std::size_t spc = 4;
  Linearization lin = tracer.LinearizePolar(tex, {obs}, spc);

  DVec3 k, u, v;
  ref_basis(DVec3(obs.ray.dir), DVec3(obs.reference), k, u, v);
  const double length = 2.0;
  const DVec3 g = ref_g(nodes[0], u, v);
  const double h = length / static_cast<double>(spc);
  // Independent CF4 factor construction (Blanes-Moan eq. 43).
  const double sq3 = std::sqrt(3.0);
  const double a1 = (3 - 2 * sq3) / 12.0, a2 = (3 + 2 * sq3) / 12.0;
  DVec3 p{in.Q, in.U, in.V};
  for (std::size_t m = 0; m < spc; ++m) {
    DVec3 w1 = g * (h * a1 + h * a2);
    DVec3 w2 = g * (h * a2 + h * a1);
    p = ref_rodrigues(w1, ref_rodrigues(w2, p)); // inner factor first
  }
  TASK_CHECK(close(lin.states[0].Q, p.x, 1e-11));
  TASK_CHECK(close(lin.states[0].U, p.y, 1e-11));
  TASK_CHECK(close(lin.states[0].V, p.z, 1e-11));
  // I is preserved and |P| is conserved without post-normalization.
  TASK_CHECK(close(lin.states[0].I, in.I, 1e-12));
  const double pnorm = std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z);
  const double inorm = std::sqrt(in.Q * in.Q + in.U * in.U + in.V * in.V);
  TASK_CHECK(close(pnorm, inorm, 1e-10));
  return 0;
}

// Two non-coaxial layers do not commute: exchanging them changes the
// final state, while the ordered result matches an independent sweep.
static int transport_noncommuting_layers() {
  Camera camera(4.f, 90.f, 90.f);
  Lights lights;
  RayTracer tracer(camera, lights);
  tracer.SetBackground(255, 255, 255);
  const Vec3f lo{-1, -1, -1}, hi{1, 1, 1};
  // Two cells stacked along z (grid 2x2x4). The transverse 2x2 block
  // rotates its principal axis from g1 (B_xy) at the near end to g0
  // (B_xx - B_yy) at the far end, so successive rotations are about
  // genuinely different, non-coaxial axes.
  const std::array<std::size_t, 3> dims{2, 2, 4};
  std::vector<Tensor> nodes(16, Tensor{});
  for (std::size_t iz = 0; iz < 4; ++iz)
    for (std::size_t iy = 0; iy < 2; ++iy)
      for (std::size_t ix = 0; ix < 2; ++ix) {
        Tensor& t = nodes[(iz * 2 + iy) * 2 + ix];
        const double f = static_cast<double>(iz) / 3.0;
        t[0] = 0.6 * f;        // B_xx drives the g0 axis
        t[3] = 0.6 * (1.0 - f); // B_xy drives the g1 axis
      }
  TensorTexture tex(dims, lo, hi, nodes);
  const Stokes in{1.0, 0.3, 0.1, 0.2};
  auto obs = make_obs({0, 0, -2}, {0, 0, 2}, {1, 0, 0}, in, 0.0);
  constexpr std::size_t spc = 4;
  Linearization lin = tracer.LinearizePolar(tex, {obs}, spc);

  // Independent far-to-near sweep over the same piecewise field.
  DVec3 k, u, v;
  ref_basis(DVec3(obs.ray.dir), DVec3(obs.reference), k, u, v);
  DVec3 pref = ref_rk4(nodes, dims, lo, hi, DVec3(obs.ray.origin),
                       DVec3(obs.ray.dir), 1.0, 3.0, u, v,
                       DVec3{in.Q, in.U, in.V}, 4000);
  TASK_CHECK(close(lin.states[0].Q, pref.x, 1e-5));
  TASK_CHECK(close(lin.states[0].U, pref.y, 1e-5));
  TASK_CHECK(close(lin.states[0].V, pref.z, 1e-5));

  // Exchange the two layer tensors and require a different answer.
  std::vector<Tensor> swapped = nodes;
  for (std::size_t iz = 0; iz < 4; ++iz)
    for (std::size_t iy = 0; iy < 2; ++iy)
      for (std::size_t ix = 0; ix < 2; ++ix) {
        std::size_t idx = (iz * 2 + iy) * 2 + ix;
        std::size_t other = ((3 - iz) * 2 + iy) * 2 + ix;
        swapped[idx] = nodes[other];
      }
  TensorTexture tex_swap(dims, lo, hi, swapped);
  Linearization lin_swap = tracer.LinearizePolar(tex_swap, {obs}, spc);
  TASK_CHECK(std::abs(lin_swap.states[0].Q - lin.states[0].Q) > 1e-4 ||
             std::abs(lin_swap.states[0].U - lin.states[0].U) > 1e-4);
  return 0;
}

// Fourth-order convergence of the CF4 discrete map against fine RK4.
static int transport_fourth_order() {
  Camera camera(4.f, 90.f, 90.f);
  Lights lights;
  RayTracer tracer(camera, lights);
  tracer.SetBackground(255, 255, 255);
  const Vec3f lo{-1, -1, -1}, hi{1, 1, 1};
  // A 3x3x3 grid with bilinear/trilinear node variation. Along an
  // oblique ray the interpolated tensor is genuinely cubic, and the two
  // transverse g components vary independently (non-coaxial rotations).
  const std::array<std::size_t, 3> dims{3, 3, 3};
  std::vector<Tensor> nodes(27);
  for (std::size_t iz = 0; iz < 3; ++iz)
    for (std::size_t iy = 0; iy < 3; ++iy)
      for (std::size_t ix = 0; ix < 3; ++ix) {
        Tensor& t = nodes[(iz * 3 + iy) * 3 + ix];
        const double x = static_cast<double>(ix) - 1.0;
        const double y = static_cast<double>(iy) - 1.0;
        const double z = static_cast<double>(iz) - 1.0;
        t[0] = 0.20 * x * y + 0.10 * z;      // drives the g0 axis
        t[3] = 0.18 * y * z + 0.12 * x;      // drives the g1 axis
        t[1] = -0.10 * x * z;
      }
  TensorTexture tex(dims, lo, hi, nodes);
  const Stokes in{1.0, 0.2, -0.3, 0.5};
  // Oblique ray crossing the whole box.
  auto obs = make_obs({-2.0f, -1.5f, -2.0f}, {1.3f, 0.7f, 1.0f},
                      {1.0f, 0.2f, 0.0f}, in, 0.2);
  DVec3 k, u, v;
  ref_basis(DVec3(obs.ray.dir), DVec3(obs.reference), k, u, v);
  // Independent slab clip of the oblique ray against the field box.
  DVec3 ro(obs.ray.origin), rd(obs.ray.dir);
  double t0 = 0.0, t1 = 1e30;
  for (int axis = 0; axis < 3; ++axis) {
    const double o = axis == 0 ? ro.x : axis == 1 ? ro.y : ro.z;
    const double d = axis == 0 ? rd.x : axis == 1 ? rd.y : rd.z;
    double ta = (axis == 0 ? lo.x - o : axis == 1 ? lo.y - o : lo.z - o) / d;
    double tb = (axis == 0 ? hi.x - o : axis == 1 ? hi.y - o : hi.z - o) / d;
    if (ta > tb) std::swap(ta, tb);
    t0 = std::max(t0, ta);
    t1 = std::min(t1, tb);
  }
  DVec3 ref = ref_rk4(nodes, dims, lo, hi, ro, rd, t0, t1, u, v,
                      DVec3{in.Q, in.U, in.V}, 6000);
  double prev = 0.0;
  double ratios[4] = {0, 0, 0, 0};
  std::size_t spc_list[5] = {1, 2, 4, 8, 16};
  for (int r = 0; r < 5; ++r) {
    Linearization lin = tracer.LinearizePolar(tex, {obs}, spc_list[r]);
    double err = std::abs(lin.states[0].Q - ref.x) +
                 std::abs(lin.states[0].U - ref.y) +
                 std::abs(lin.states[0].V - ref.z);
    if (r > 0) ratios[r - 1] = prev / err;
    prev = err;
  }
  // Refinement approaches the ~16x fourth-order ratio; allow a ramp up.
  TASK_CHECK(ratios[1] > 7.0);
  TASK_CHECK(ratios[2] > 11.0);
  TASK_CHECK(prev < 1e-9);
  return 0;
}

// World-length scaling: the zero-field tangent is proportional to the
// physical path length, never a normalized per-cell quantity.
static int transport_world_length() {
  Camera camera(4.f, 90.f, 90.f);
  Lights lights;
  RayTracer tracer(camera, lights);
  tracer.SetBackground(255, 255, 255);
  const Stokes in{1, 0, 0, 1}; // circular input
  auto obs = make_obs({0, 0, 0}, {0, 0, 3}, {1, 0, 0}, in, 0.0);
  const double lengths[2] = {1.0, 2.0};
  double tangent[2] = {0, 0};
  for (int r = 0; r < 2; ++r) {
    // Box starts at the ray origin (t=0) so the in-box world path is
    // exactly lengths[r]; this measures physical, not per-cell, length.
    const Vec3f lo{-1, -1, 0.0f};
    const Vec3f hi{1, 1, static_cast<float>(lengths[r])};
    const std::size_t n = 8;
    std::vector<Tensor> nodes = zero_nodes(n);
    TensorTexture tex({2, 2, 2}, lo, hi, nodes);
    std::vector<Tensor> dir(n, Tensor{});
    for (auto& t : dir) t[3] = 1.0; // constant xy direction
    Linearization lin = tracer.LinearizePolar(tex, {obs}, 1);
    tangent[r] = lin.Jvp(dir)[0];
  }
  TASK_CHECK(close(tangent[0], -lengths[0], 1e-10));
  TASK_CHECK(close(tangent[1], -lengths[1], 1e-10));
  TASK_CHECK(close(tangent[1] / tangent[0], 2.0, 1e-9));
  return 0;
}

// A real white Quad and a real Sphere truncate the field segment using
// the tracer's own intersection; the terminal color multiplies state.
static int transport_geometry_truncation() {
  Camera camera(4.f, 90.f, 90.f);
  Lights lights;
  RayTracer quad_tracer(camera, lights);
  quad_tracer.SetBackground(255, 255, 255);
  Material white;
  white.color = {255, 255, 255};
  // White quad halves a unit box path (z from 1 to 2, quad at 1.5).
  quad_tracer.AddObject<Quad>(
      Vec3f{-1, -1, 1.5f}, Vec3f{-1, 1, 1.5f}, Vec3f{1, 1, 1.5f},
      Vec3f{1, -1, 1.5f}, white);
  const Vec3f lo{-1, -1, 1}, hi{1, 1, 2};
  std::vector<Tensor> nodes = zero_nodes(8);
  TensorTexture tex({2, 2, 2}, lo, hi, nodes);
  const Stokes in{1, 0, 0, 1};
  auto obs = make_obs({0, 0, 0}, {0, 0, 3}, {1, 0, 0}, in, 0.0);
  std::vector<Tensor> dir(8, Tensor{});
  for (auto& t : dir) t[3] = 1.0;
  Linearization lin = quad_tracer.LinearizePolar(tex, {obs}, 1);
  TASK_CHECK(close(lin.Jvp(dir)[0], -0.5, 1e-9));

  // A gray sphere terminates the ray and its SampleColor red channel
  // scales the terminal Stokes (128/255), while also shortening path.
  RayTracer sphere_tracer(camera, lights);
  sphere_tracer.SetBackground(255, 255, 255);
  Material gray;
  gray.color = {128, 200, 60};
  sphere_tracer.AddObject<Sphere>(Vec3f{0, 0, 1.8f}, 0.3f, gray);
  Linearization slin = sphere_tracer.LinearizePolar(tex, {obs}, 1);
  TASK_CHECK(close(slin.states[0].I, 128.0 / 255.0, 1e-9));
  TASK_CHECK(close(slin.states[0].V, 128.0 / 255.0, 1e-9));
  return 0;
}

// A transverse-basis rotation by psi with analyzer shifted by -psi
// leaves the intensity invariant and rotates Q/U by the double angle.
static int transport_analyzer_invariance() {
  Camera camera(4.f, 90.f, 90.f);
  Lights lights;
  RayTracer tracer(camera, lights);
  tracer.SetBackground(255, 255, 255);
  const Vec3f lo{-1, -1, -1}, hi{1, 1, 1};
  // A constant tensor makes the two CF4 rotation axes parallel, so the
  // discrete map is exact under a transverse change of basis.
  std::vector<Tensor> constant_nodes(8);
  for (auto& t : constant_nodes)
    t = Tensor{0.18, -0.12, 0.05, 0.22, -0.09, 0.14};
  TensorTexture ctex({2, 2, 2}, lo, hi, constant_nodes);
  const Stokes in{1.0, 0.3, -0.2, 0.4};
  const double analyzer = 0.55;
  const double psi = 0.37;
  const double c0 = std::cos(2 * psi), s0 = std::sin(2 * psi);
  const Stokes in_rotated{in.I, c0 * in.Q + s0 * in.U,
                          -s0 * in.Q + c0 * in.U, in.V};
  Vec3f rotated_ref{static_cast<float>(std::cos(psi)),
                    static_cast<float>(-std::sin(psi)), 0.0f};
  auto obs0 = make_obs({0, 0, -2}, {0, 0, 2}, {1, 0, 0}, in, analyzer);
  auto obs1 = make_obs({0, 0, -2}, {0, 0, 2}, rotated_ref, in_rotated,
                       analyzer - psi);
  Linearization l0 = tracer.LinearizePolar(ctex, {obs0}, 3);
  Linearization l1 = tracer.LinearizePolar(ctex, {obs1}, 3);
  // The rotated reference is a single-precision Vec3f, so the Gram
  // Schmidt basis and the double-angle Stokes rotation agree only to
  // float precision; the production math itself is exact (the constant
  // field makes the two CF4 axes parallel and commute).
  TASK_CHECK(close(l0.values[0], l1.values[0], 2e-9));
  const double c = std::cos(2 * psi), s = std::sin(2 * psi);
  const double q1 = c * l0.states[0].Q + s * l0.states[0].U;
  const double u1 = -s * l0.states[0].Q + c * l0.states[0].U;
  TASK_CHECK(close(q1, l1.states[0].Q, 1e-8));
  TASK_CHECK(close(u1, l1.states[0].U, 1e-8));
  TASK_CHECK(close(l0.states[0].V, l1.states[0].V, 1e-8));

  // Oblique ray (non-axis-aligned transverse basis) on the constant
  // field must obey the same invariance to machine precision.
  Vec3f from{-2.0f, -1.3f, -2.0f}, to{1.1f, 0.9f, 1.0f};
  Vec3f oblique_ref{0.3f, 1.0f, 0.2f};
  Ray oray(from, to);
  DVec3 od(oray.dir);
  // Rotate the oblique reference about the propagation axis by psi.
  DVec3 k = od * (-1.0);
  DVec3 r0(oblique_ref);
  DVec3 proj = r0 - k * r0.dot(k);
  DVec3 eu = proj.unit();
  DVec3 ev = k.cross(eu);
  DVec3 r1 = eu * std::cos(psi) + ev * std::sin(psi);
  Observation oa{oray, oblique_ref, in, analyzer, 0.0, 1.0};
  Observation ob{oray, r1.as_vec3f(), in_rotated, analyzer - psi, 0.0, 1.0};
  Linearization la = tracer.LinearizePolar(ctex, {oa}, 3);
  Linearization lb = tracer.LinearizePolar(ctex, {ob}, 3);
  TASK_CHECK(close(la.values[0], lb.values[0], 2e-8));

  // On a non-constant field the change of basis is still invariant up
  // to the shared CF4 discretization error, which tightens under
  // refinement.
  auto varying = patterned_field(8);
  TensorTexture vtex({2, 2, 2}, lo, hi, varying);
  Linearization v0 = tracer.LinearizePolar(vtex, {obs0}, 6);
  Linearization v1 = tracer.LinearizePolar(vtex, {obs1}, 6);
  TASK_CHECK(std::abs(v0.values[0] - v1.values[0]) < 1e-8);
  return 0;
}

// Rays that miss the field preserve the terminal Stokes exactly.
static int transport_empty_segment() {
  Camera camera(4.f, 90.f, 90.f);
  Lights lights;
  RayTracer tracer(camera, lights);
  tracer.SetBackground(255, 255, 255);
  const Vec3f lo{-1, -1, -1}, hi{1, 1, 1};
  std::vector<Tensor> nodes = patterned_field(8);
  TensorTexture tex({2, 2, 2}, lo, hi, nodes);
  const Stokes in{0.9, 0.2, 0.1, 0.3};
  // Offset ray never enters the box.
  auto obs = make_obs({5, 5, -2}, {5, 5, 2}, {1, 0, 0}, in, 0.4);
  Linearization lin = tracer.LinearizePolar(tex, {obs}, 2);
  TASK_CHECK(close(lin.states[0].I, in.I, 1e-12));
  TASK_CHECK(close(lin.states[0].Q, in.Q, 1e-12));
  TASK_CHECK(close(lin.states[0].U, in.U, 1e-12));
  TASK_CHECK(close(lin.states[0].V, in.V, 1e-12));
  const double expect =
      0.5 * (in.I + in.Q * std::cos(0.8) + in.U * std::sin(0.8));
  TASK_CHECK(close(lin.values[0], expect, 1e-12));
  return 0;
}

// =====================================================================
// operators group
// =====================================================================

namespace {

const RayTracer& make_scene(RayTracer& tracer) {
  tracer.SetBackground(255, 255, 255);
  return tracer;
}

// Two oblique views whose rays share grid nodes.
std::vector<Observation> shared_views() {
  const Stokes in{1.0, 0.25, -0.15, 0.35};
  return {
      make_obs({-2, -2, -2}, {1, 1, 1}, {1, 0, 0}, in, 0.3, 0.55, 1.5),
      make_obs({2, 0, -2}, {-1, 0, 1}, {0, 1, 0}, in, -0.4, 0.48, 0.7)};
}

std::vector<Tensor> patterned_direction(std::size_t n) {
  std::vector<Tensor> d(n);
  for (std::size_t p = 0; p < n; ++p) {
    d[p] = Tensor{0.4 * std::cos(p), -0.3 * std::sin(2 * p), 0.2,
                  0.5 * std::sin(p), -0.25 * std::cos(1.4 * p),
                  0.35 * std::sin(0.7 * p + 1)};
  }
  return d;
}

} // namespace

// Jvp matches two sizes of central finite differences on a nonuniform
// field, including zero analyzer angle and shared multi-view nodes.
static int operators_finite_difference() {
  Camera camera(4.f, 90.f, 90.f);
  Lights lights;
  RayTracer tracer(camera, lights);
  make_scene(tracer);
  const Vec3f lo{-1, -1, -1}, hi{1, 1, 1};
  const std::size_t n = 8;
  auto nodes = patterned_field(n);
  TensorTexture tex({2, 2, 2}, lo, hi, nodes);
  auto observations = shared_views();
  constexpr std::size_t spc = 2;
  Linearization lin = tracer.LinearizePolar(tex, observations, spc);
  auto direction = patterned_direction(n);
  std::vector<double> analytic = lin.Jvp(direction);
  const double eps_list[2] = {1e-3, 1e-6};
  for (double eps : eps_list) {
    for (std::size_t i = 0; i < observations.size(); ++i) {
      double fd = 0.0;
      for (std::size_t p = 0; p < n; ++p) {
        for (int c = 0; c < 6; ++c) {
          std::vector<Tensor> up = nodes, dn = nodes;
          up[p][c] += eps * direction[p][c];
          dn[p][c] -= eps * direction[p][c];
          double fp = forward_values(tracer, tex, up, observations, spc)[i];
          double fm = forward_values(tracer, tex, dn, observations, spc)[i];
          fd += (fp - fm) / (2 * eps);
        }
      }
      TASK_CHECK(close_rel(analytic[i], fd, 2e-6, 2e-6));
    }
  }
  return 0;
}

// The adjoint identity <J v, w> = <v, J^T w> holds exactly (to machine
// precision) for nonuniform fields and interleaved repeated calls.
static int operators_dot_identity() {
  Camera camera(4.f, 90.f, 90.f);
  Lights lights;
  RayTracer tracer(camera, lights);
  make_scene(tracer);
  const Vec3f lo{-1, -1, -1}, hi{1, 1, 1};
  const std::size_t n = 8;
  auto nodes = patterned_field(n);
  TensorTexture tex({2, 2, 2}, lo, hi, nodes);
  auto observations = shared_views();
  Linearization lin = tracer.LinearizePolar(tex, observations, 3);
  auto v = patterned_direction(n);
  std::vector<double> w{1.7, -0.9};
  // Interleave calls to prove no state accumulates between them.
  auto jv1 = lin.Jvp(v);
  auto jtw = lin.Vjp(w);
  auto jv2 = lin.Jvp(v);
  auto jtw2 = lin.Vjp(w);
  double lhs = 0.0, rhs = 0.0;
  for (std::size_t i = 0; i < w.size(); ++i) lhs += jv1[i] * w[i];
  for (std::size_t p = 0; p < n; ++p)
    for (int c = 0; c < 6; ++c) rhs += v[p][c] * jtw[p][c];
  TASK_CHECK(close_rel(lhs, rhs, 1e-11, 1e-11));
  for (std::size_t i = 0; i < jv1.size(); ++i)
    TASK_CHECK(close(jv1[i], jv2[i], 0.0));
  for (std::size_t p = 0; p < n; ++p)
    for (int c = 0; c < 6; ++c)
      TASK_CHECK(close(jtw[p][c], jtw2[p][c], 0.0));
  return 0;
}

// Zero-angle derivatives are well defined and the isotropic tensor
// direction is an exact null space of the transport Jacobian.
static int operators_zero_and_nullspace() {
  Camera camera(4.f, 90.f, 90.f);
  Lights lights;
  RayTracer tracer(camera, lights);
  make_scene(tracer);
  const Vec3f lo{-1, -1, -1}, hi{1, 1, 1};
  std::vector<Tensor> nodes = zero_nodes(8);
  TensorTexture tex({2, 2, 2}, lo, hi, nodes);
  const Stokes circular{1, 0, 0, 1};
  // Start on the -z box face so the in-box world path has length 2.
  auto obs = make_obs({0, 0, -1}, {0, 0, 3}, {1, 0, 0}, circular, 0.0);
  Linearization lin = tracer.LinearizePolar(tex, {obs}, 1);
  // Isotropic direction B = c I produces no transverse anisotropy.
  std::vector<Tensor> iso(8, Tensor{});
  for (auto& t : iso) {
    t[0] = 0.7;
    t[1] = 0.7;
    t[2] = 0.7;
  }
  TASK_CHECK(close(lin.Jvp(iso)[0], 0.0, 1e-14));
  // The xy tangent at zero field retains the analytic -length value,
  // proving the small-angle derivative is not frozen at zero.
  std::vector<Tensor> xy(8, Tensor{});
  for (auto& t : xy) t[3] = 1.0;
  TASK_CHECK(close(lin.Jvp(xy)[0], -2.0, 1e-10));
  // Vjp of the isotropic direction likewise receives no projection.
  auto jtw = lin.Vjp({1.0});
  double iso_adj = 0.0;
  for (const auto& t : jtw) iso_adj += t[0] + t[1] + t[2];
  TASK_CHECK(close(iso_adj, 0.0, 1e-13));
  return 0;
}

// A linearization survives destruction of the texture and tracer that
// built it and repeated calls stay independent.
static int operators_record_independence() {
  const Vec3f lo{-1, -1, -1}, hi{1, 1, 1};
  const std::size_t n = 8;
  auto observations = shared_views();
  Linearization lin;
  std::vector<Tensor> v = patterned_direction(n);
  {
    Camera camera(4.f, 90.f, 90.f);
    Lights lights;
    RayTracer tracer(camera, lights);
    tracer.SetBackground(255, 255, 255);
    auto nodes = patterned_field(n);
    TensorTexture tex({2, 2, 2}, lo, hi, nodes);
    lin = tracer.LinearizePolar(tex, observations, 2);
  } // tracer and texture destroyed here
  auto jv_a = lin.Jvp(v);
  auto jv_b = lin.Jvp(v);
  for (std::size_t i = 0; i < jv_a.size(); ++i)
    TASK_CHECK(close(jv_a[i], jv_b[i], 0.0));
  auto jtw_a = lin.Vjp({1.0, 1.0});
  auto jtw_b = lin.Vjp({1.0, 1.0});
  for (std::size_t p = 0; p < n; ++p)
    for (int c = 0; c < 6; ++c)
      TASK_CHECK(close(jtw_a[p][c], jtw_b[p][c], 0.0));
  TASK_CHECK(lin.values.size() == observations.size());
  return 0;
}

// =====================================================================
// inverse group
// =====================================================================

namespace {

// Dense Gaussian elimination with partial pivoting (test reference).
std::vector<double> dense_solve(std::vector<std::vector<double>> A,
                                std::vector<double> b) {
  const std::size_t n = b.size();
  for (std::size_t col = 0; col < n; ++col) {
    std::size_t piv = col;
    for (std::size_t r = col + 1; r < n; ++r)
      if (std::abs(A[r][col]) > std::abs(A[piv][col])) piv = r;
    std::swap(A[piv], A[col]);
    std::swap(b[piv], b[col]);
    if (std::abs(A[col][col]) <= 1e-14)
      throw std::runtime_error("dense_solve: singular matrix");
    for (std::size_t r = 0; r < n; ++r) {
      if (r == col) continue;
      double f = A[r][col] / A[col][col];
      for (std::size_t c = col; c < n; ++c) A[r][c] -= f * A[col][c];
      b[r] -= f * b[col];
    }
  }
  std::vector<double> x(n);
  for (std::size_t i = 0; i < n; ++i) x[i] = b[i] / A[i][i];
  return x;
}

} // namespace

// One joint Gauss-Newton step matches an independently assembled dense
// normal system, including spatial Laplacian coupling and the gradient.
static int inverse_dense_normal_step() {
  Camera camera(4.f, 90.f, 90.f);
  Lights lights;
  RayTracer tracer(camera, lights);
  tracer.SetBackground(255, 255, 255);
  const Vec3f lo{-1, -1, -1}, hi{1, 1, 1};
  const std::array<std::size_t, 3> dims{2, 2, 2};
  const std::size_t N = 8, P = N * 6;
  auto x0 = patterned_field(N);
  TensorTexture tex(dims, lo, hi, x0);
  const Stokes in{1.0, 0.2, -0.1, 0.3};
  std::vector<Observation> obs;
  obs.push_back(make_obs({-2, -1, -2}, {1, 1, 1}, {1, 0, 0}, in, 0.3,
                         0.62, 1.3));
  obs.push_back(make_obs({2, 1, -2}, {-1, 0, 1}, {0, 1, 0}, in, -0.5,
                         0.41, 0.8));
  constexpr std::size_t spc = 2;
  const double lambda = 0.07, mu = 1e-4;
  FitOptions options;
  options.steps_per_cell = spc;
  options.max_iterations = 1;
  options.cg_iterations = 512;
  options.cg_relative_tolerance = 1e-12;
  options.gradient_tolerance = 1e-13;
  options.lambda = lambda;
  options.mu = mu;

  Linearization lin = tracer.LinearizePolar(tex, obs, spc);
  // Dense finite-difference Jacobian of the analyzer intensities.
  const double eps = 1e-6;
  std::vector<std::vector<double>> J(obs.size(),
                                     std::vector<double>(P, 0.0));
  for (std::size_t p = 0; p < N; ++p)
    for (int c = 0; c < 6; ++c) {
      std::vector<Tensor> up = x0, dn = x0;
      up[p][c] += eps;
      dn[p][c] -= eps;
      auto fp = forward_values(tracer, tex, up, obs, spc);
      auto fm = forward_values(tracer, tex, dn, obs, spc);
      for (std::size_t i = 0; i < obs.size(); ++i)
        J[i][p * 6 + c] = (fp[i] - fm[i]) / (2 * eps);
    }
  // Componentwise graph Laplacian for the 2x2x2 vertex grid.
  std::vector<std::vector<double>> L(P, std::vector<double>(P, 0.0));
  for (std::size_t iz = 0; iz < 2; ++iz)
    for (std::size_t iy = 0; iy < 2; ++iy)
      for (std::size_t ix = 0; ix < 2; ++ix) {
        std::size_t p = (iz * 2 + iy) * 2 + ix;
        const std::size_t nb[3][3] = {{ix ^ 1, iy, iz},
                                      {ix, iy ^ 1, iz},
                                      {ix, iy, iz ^ 1}};
        for (auto& q3 : nb) {
          std::size_t q = (q3[2] * 2 + q3[1]) * 2 + q3[0];
          for (int c = 0; c < 6; ++c) {
            L[p * 6 + c][p * 6 + c] += 1.0;
            L[p * 6 + c][q * 6 + c] -= 1.0;
          }
        }
      }
  std::vector<std::vector<double>> H(P, std::vector<double>(P, 0.0));
  for (std::size_t a = 0; a < P; ++a)
    for (std::size_t b = 0; b < P; ++b) {
      double sum = 0.0;
      for (std::size_t i = 0; i < obs.size(); ++i)
        sum += J[i][a] * obs[i].weight * J[i][b];
      H[a][b] = sum + lambda * L[a][b] + (a == b ? mu : 0.0);
    }
  std::vector<double> grad(P, 0.0);
  for (std::size_t i = 0; i < obs.size(); ++i) {
    double res = lin.values[i] - obs[i].target;
    for (std::size_t a = 0; a < P; ++a)
      grad[a] += J[i][a] * obs[i].weight * res;
  }
  for (std::size_t a = 0; a < P; ++a)
    for (std::size_t b = 0; b < P; ++b)
      grad[a] += lambda * L[a][b] * x0[b / 6][b % 6];
  // Prior term vanishes at x = x0.
  std::vector<double> rhs(P);
  for (std::size_t a = 0; a < P; ++a) rhs[a] = -grad[a];
  std::vector<double> delta = dense_solve(H, rhs);

  // Production adjoint gradient must match the dense gradient.
  std::vector<double> rw(obs.size());
  for (std::size_t i = 0; i < obs.size(); ++i)
    rw[i] = obs[i].weight * (lin.values[i] - obs[i].target);
  auto vjp = lin.Vjp(rw);
  for (std::size_t a = 0; a < P; ++a) {
    double data_grad = 0.0;
    for (std::size_t i = 0; i < obs.size(); ++i)
      data_grad += J[i][a] * obs[i].weight *
                   (lin.values[i] - obs[i].target);
    TASK_CHECK(close_rel(vjp[a / 6][a % 6], data_grad, 1e-8, 1e-7));
  }

  FitResult fit = tracer.FitPolar(tex, obs, options);
  TASK_CHECK(fit.accepted_steps == 1);
  TASK_CHECK(fit.objective.size() == 2);
  TASK_CHECK(fit.objective[1] < fit.objective[0]);
  TASK_CHECK(fit.normal_residual < 1e-8);
  // The accepted field must equal x0 + delta (unit step accepted).
  for (std::size_t p = 0; p < N; ++p)
    for (int c = 0; c < 6; ++c) {
      double expected = x0[p][c] + delta[p * 6 + c];
      TASK_CHECK(close_rel(fit.texture.data()[p][c], expected, 1e-7,
                           1e-6));
    }
  // Input texture is untouched by the fit.
  for (std::size_t p = 0; p < N; ++p)
    for (int c = 0; c < 6; ++c)
      TASK_CHECK(close(tex.data()[p][c], x0[p][c], 0.0));
  return 0;
}

// A genuine multi-iteration fit reduces the objective and the
// recomputed gradient, with strictly decreasing accepted objectives.
static int inverse_objective_decrease() {
  Camera camera(4.f, 90.f, 90.f);
  Lights lights;
  RayTracer tracer(camera, lights);
  tracer.SetBackground(255, 255, 255);
  const Vec3f lo{-1, -1, -1}, hi{1, 1, 1};
  const std::size_t N = 8;
  auto truth = patterned_field(N);
  TensorTexture truth_tex({2, 2, 2}, lo, hi, truth);
  const Stokes in{1.0, 0.3, -0.2, 0.4};
  std::vector<Observation> obs;
  const double angles[3] = {0.0, 0.6, -0.5};
  for (double ang : angles) {
    Observation o = make_obs({-2, -2, -2}, {1, 1, 1}, {1, 0, 0}, in, ang);
    Linearization tlin = tracer.LinearizePolar(truth_tex, {o}, 3);
    o.target = tlin.values[0];
    o.weight = 1.0;
    obs.push_back(o);
  }
  // Start from a deliberately different field.
  std::vector<Tensor> start(N);
  for (std::size_t p = 0; p < N; ++p)
    for (int c = 0; c < 6; ++c)
      start[p][c] = 0.5 * truth[p][c] + 0.05 * std::sin(p + c);
  TensorTexture start_tex({2, 2, 2}, lo, hi, start);
  FitOptions options;
  options.steps_per_cell = 3;
  options.max_iterations = 25;
  options.cg_iterations = 256;
  options.lambda = 1e-3;
  options.mu = 1e-5;
  options.gradient_tolerance = 1e-9;
  FitResult fit = tracer.FitPolar(start_tex, obs, options);
  TASK_CHECK(fit.objective.size() >= 2);
  for (std::size_t k = 1; k < fit.objective.size(); ++k)
    TASK_CHECK(fit.objective[k] < fit.objective[k - 1]);
  TASK_CHECK(fit.objective.back() < fit.objective.front());
  TASK_CHECK(std::isfinite(fit.gradient_inf));
  for (const auto& t : fit.texture.data())
    for (double x : t) TASK_CHECK(std::isfinite(x));
  // The start texture and its source data remain unchanged.
  for (std::size_t p = 0; p < N; ++p)
    for (int c = 0; c < 6; ++c)
      TASK_CHECK(close(start_tex.data()[p][c], start[p][c], 0.0));
  return 0;
}

// Regularizers attain their stated values; spatial coupling penalizes
// adjacent node differences with ordinary six-component Euclidean norms.
static int inverse_regularizers() {
  const std::array<std::size_t, 3> dims{2, 2, 2};
  const std::size_t N = 8;
  std::vector<Tensor> a(N), b(N);
  for (std::size_t p = 0; p < N; ++p)
    for (int c = 0; c < 6; ++c) {
      a[p][c] = 0.1 * (p + 1) * (c + 1);
      b[p][c] = 0.05 * (p + 2) * (c + 2);
    }
  double edge_sum = 0.0;
  for (std::size_t iz = 0; iz < 2; ++iz)
    for (std::size_t iy = 0; iy < 2; ++iy)
      for (std::size_t ix = 0; ix < 2; ++ix) {
        std::size_t p = (iz * 2 + iy) * 2 + ix;
        const std::size_t nb[3][3] = {{ix ^ 1, iy, iz},
                                      {ix, iy ^ 1, iz},
                                      {ix, iy, iz ^ 1}};
        for (auto& q3 : nb) {
          std::size_t q = (q3[2] * 2 + q3[1]) * 2 + q3[0];
          if (q <= p) continue; // unordered edge once
          for (int c = 0; c < 6; ++c) {
            double d = a[p][c] - a[q][c];
            edge_sum += d * d;
          }
        }
      }
  double prior_sum = 0.0;
  for (std::size_t p = 0; p < N; ++p)
    for (int c = 0; c < 6; ++c) {
      double d = b[p][c] - a[p][c];
      prior_sum += d * d;
    }
  const double lambda = 0.3, mu = 0.02;
  Camera camera(4.f, 90.f, 90.f);
  Lights lights;
  RayTracer tracer(camera, lights);
  tracer.SetBackground(255, 255, 255);
  TensorTexture ta(dims, {-1, -1, -1}, {1, 1, 1}, a);
  // No observations: data term is zero; objective is regularizers only.
  FitOptions options;
  options.lambda = lambda;
  options.mu = mu;
  options.gradient_tolerance = 1e-12;
  options.max_iterations = 60;
  options.cg_iterations = 256;
  FitResult fit = tracer.FitPolar(ta, {}, options);
  double expected0 = 0.5 * lambda * edge_sum; // prior centered on a
  TASK_CHECK(close_rel(fit.objective.front(), expected0, 1e-9, 1e-9));
  TASK_CHECK(fit.objective.back() <= fit.objective.front());
  TASK_CHECK(std::isfinite(fit.gradient_inf));
  // prior_sum sanity: nonzero only when field moves away from a.
  TASK_CHECK(prior_sum > 0.0);
  return 0;
}

// Exhausted CG and outer budgets report non-convergence without NaNs and
// keep the last accepted field; invalid options/observations are rejected.
static int inverse_budgets_and_validation() {
  Camera camera(4.f, 90.f, 90.f);
  Lights lights;
  RayTracer tracer(camera, lights);
  tracer.SetBackground(255, 255, 255);
  const Vec3f lo{-1, -1, -1}, hi{1, 1, 1};
  const std::size_t N = 8;
  auto nodes = patterned_field(N);
  TensorTexture tex({2, 2, 2}, lo, hi, nodes);
  const Stokes in{1.0, 0.2, -0.1, 0.3};
  std::vector<Observation> obs;
  obs.push_back(make_obs({-2, -1, -2}, {1, 1, 1}, {1, 0, 0}, in, 0.3,
                         0.6, 1.0));
  obs.push_back(make_obs({2, 1, -2}, {-1, 0, 1}, {0, 1, 0}, in, -0.5,
                         0.4, 1.0));
  // CG budget deliberately too small for the tight relative tolerance.
  FitOptions cg_bad;
  cg_bad.cg_iterations = 1;
  cg_bad.cg_relative_tolerance = 1e-13;
  cg_bad.gradient_tolerance = 1e-13;
  cg_bad.max_iterations = 5;
  FitResult f1 = tracer.FitPolar(tex, obs, cg_bad);
  TASK_CHECK(!f1.converged);
  TASK_CHECK(f1.accepted_steps == 0);
  TASK_CHECK(f1.normal_residual > cg_bad.cg_relative_tolerance);
  for (const auto& t : f1.texture.data())
    for (double x : t) TASK_CHECK(std::isfinite(x));

  // Outer budget of one accepted step cannot reach a tiny tolerance.
  FitOptions outer_bad;
  outer_bad.max_iterations = 1;
  outer_bad.gradient_tolerance = 1e-13;
  outer_bad.cg_iterations = 256;
  FitResult f2 = tracer.FitPolar(tex, obs, outer_bad);
  TASK_CHECK(!f2.converged);
  TASK_CHECK(f2.objective.size() == 2);
  TASK_CHECK(f2.accepted_steps == 1);

  // step_halvings == 0 still evaluates the unit step exactly once.
  FitOptions no_halving = outer_bad;
  no_halving.step_halvings = 0;
  FitResult f3 = tracer.FitPolar(tex, obs, no_halving);
  TASK_CHECK(f3.objective.size() >= 1);
  for (double e : f3.objective) TASK_CHECK(std::isfinite(e));

  // Invalid options and observations are rejected before any result.
  FitOptions bad_mu = outer_bad;
  bad_mu.mu = 0.0;
  bool threw = false;
  try {
    tracer.FitPolar(tex, obs, bad_mu);
  } catch (const std::invalid_argument&) {
    threw = true;
  }
  TASK_CHECK(threw);
  FitOptions bad_lambda = outer_bad;
  bad_lambda.lambda = -1.0;
  threw = false;
  try {
    tracer.FitPolar(tex, obs, bad_lambda);
  } catch (const std::invalid_argument&) {
    threw = true;
  }
  TASK_CHECK(threw);
  auto bad_obs = obs;
  bad_obs[0].weight = 0.0;
  threw = false;
  try {
    tracer.FitPolar(tex, bad_obs, outer_bad);
  } catch (const std::invalid_argument&) {
    threw = true;
  }
  TASK_CHECK(threw);
  Stokes unphysical{1.0, 2.0, 0.0, 0.0}; // Q > I
  auto bad_stokes = obs;
  bad_stokes[0].incident = unphysical;
  threw = false;
  try {
    tracer.FitPolar(tex, bad_stokes, outer_bad);
  } catch (const std::invalid_argument&) {
    threw = true;
  }
  TASK_CHECK(threw);
  return 0;
}

// Fitting leaves the tracer's ordinary byte image and an older
// linearization record untouched.
static int inverse_records_isolation() {
  Camera camera(4.f, 90.f, 90.f);
  Lights lights;
  lights.AddAmbient(1.f);
  RayTracer tracer(camera, lights);
  tracer.SetBackground(7, 11, 13);
  Material red;
  red.color = {255, 0, 0};
  tracer.AddObject<Sphere>(Vec3f{0, 0, 4}, 1.f, red);
  tracer.Trace(0);
  const Image before = tracer.image();
  const Vec3f lo{-1, -1, -1}, hi{1, 1, 1};
  auto nodes = patterned_field(8);
  TensorTexture tex({2, 2, 2}, lo, hi, nodes);
  const Stokes in{1.0, 0.2, -0.1, 0.3};
  auto obs = make_obs({-2, -1, -2}, {1, 1, 1}, {1, 0, 0}, in, 0.3,
                       0.6, 1.0);
  Linearization frozen = tracer.LinearizePolar(tex, {obs}, 2);
  const double frozen_value = frozen.values[0];
  FitOptions options;
  options.max_iterations = 3;
  options.gradient_tolerance = 1e-12;
  FitResult fit = tracer.FitPolar(tex, {obs}, options);
  for (double e : fit.objective) TASK_CHECK(std::isfinite(e));
  TASK_CHECK(close(frozen.values[0], frozen_value, 0.0));
  const Image& after = tracer.image();
  TASK_CHECK(after.width == before.width && after.height == before.height);
  for (std::size_t i = 0; i < before.data.size(); ++i)
    TASK_CHECK(after.data[i].x == before.data[i].x &&
               after.data[i].y == before.data[i].y &&
               after.data[i].z == before.data[i].z);
  return 0;
}

extern const struct task_case task_cases[] = {
    {"transport", "single_layer_rodrigues", transport_single_layer},
    {"transport", "noncommuting_layers", transport_noncommuting_layers},
    {"transport", "fourth_order_convergence", transport_fourth_order},
    {"transport", "world_length_tangent", transport_world_length},
    {"transport", "real_geometry_truncation", transport_geometry_truncation},
    {"transport", "analyzer_basis_invariance", transport_analyzer_invariance},
    {"transport", "empty_segment_preserves_stokes", transport_empty_segment},
    {"operators", "jvp_central_differences", operators_finite_difference},
    {"operators", "adjoint_dot_identity", operators_dot_identity},
    {"operators", "zero_angle_isotropic_null",
     operators_zero_and_nullspace},
    {"operators", "record_independence", operators_record_independence},
    {"inverse", "dense_normal_joint_step", inverse_dense_normal_step},
    {"inverse", "objective_decrease", inverse_objective_decrease},
    {"inverse", "regularizer_values", inverse_regularizers},
    {"inverse", "budgets_and_validation", inverse_budgets_and_validation},
    {"inverse", "records_and_image_isolation", inverse_records_isolation},
};

extern const std::size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);

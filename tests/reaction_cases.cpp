//
// # Reaction tests
//
// Registration of the reaction-diffusion production tests. The expected values
// come from an independent dense finite-element reference implemented in this
// file; the reference never calls the production solver.
//

#include "../task_support/check.h"

#include "yocto_reaction.h"
#include "yocto_reaction_bake.h"
#include "yocto_scene.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <functional>
#include <stdexcept>
#include <vector>

using namespace yocto;

namespace {

// -----------------------------------------------------------------------------
// small double-precision helpers used by the independent reference
// -----------------------------------------------------------------------------

struct ref_vec3 {
  double x = 0, y = 0, z = 0;
};
inline ref_vec3 operator+(const ref_vec3& a, const ref_vec3& b) {
  return {a.x + b.x, a.y + b.y, a.z + b.z};
}
inline ref_vec3 operator-(const ref_vec3& a, const ref_vec3& b) {
  return {a.x - b.x, a.y - b.y, a.z - b.z};
}
inline ref_vec3 operator*(const ref_vec3& a, double s) {
  return {a.x * s, a.y * s, a.z * s};
}
inline double ref_dot(const ref_vec3& a, const ref_vec3& b) {
  return a.x * b.x + a.y * b.y + a.z * b.z;
}
inline ref_vec3 ref_cross(const ref_vec3& a, const ref_vec3& b) {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z,
      a.x * b.y - a.y * b.x};
}
inline double ref_length(const ref_vec3& a) {
  return std::sqrt(ref_dot(a, a));
}
inline ref_vec3 ref_normalize(const ref_vec3& a) {
  auto l = ref_length(a);
  return l > 0 ? a * (1.0 / l) : a;
}
inline ref_vec3 to_ref(const vec3f& p) {
  return {(double)p.x, (double)p.y, (double)p.z};
}

// Dense reference model: lumped mass and dense cotangent stiffness built with a
// local 2D coordinate derivation, independent of the production assembly.
struct dense_model {
  int                   n = 0;
  std::vector<double>   mass;
  std::vector<double>   stiffness;  // row-major n*n
  std::vector<ref_vec3> gradient;   // per face, 3 gradients
  std::vector<int>      face_vertex;  // 3 per face
};

dense_model build_dense_model(const reaction_mesh& mesh) {
  auto model = dense_model{};
  auto n     = (int)mesh.positions.size();
  model.n    = n;
  model.mass.assign((size_t)n, 0.0);
  model.stiffness.assign((size_t)n * (size_t)n, 0.0);

  for (auto& t : mesh.triangles) {
    auto p0 = to_ref(mesh.positions[(size_t)t.x]);
    auto p1 = to_ref(mesh.positions[(size_t)t.y]);
    auto p2 = to_ref(mesh.positions[(size_t)t.z]);
    auto nrm = ref_cross(p1 - p0, p2 - p0);
    auto len = ref_length(nrm);
    auto area = 0.5 * len;

    // Local orthonormal frame in the triangle plane.
    auto q1 = ref_normalize(p1 - p0);
    auto q2 = ref_normalize(ref_cross(nrm, q1));
    auto x1 = ref_dot(p1 - p0, q1);
    auto y1 = ref_dot(p1 - p0, q2);
    auto x2 = ref_dot(p2 - p0, q1);
    auto y2 = ref_dot(p2 - p0, q2);
    auto det = x1 * y2 - x2 * y1;
    // inverse of [[x1,x2],[y1,y2]]
    auto b1x = y2 / det, b1y = -x2 / det;
    auto b2x = -y1 / det, b2y = x1 / det;
    // gradients of barycentric coordinates in the local frame
    auto g1 = q1 * b1x + q2 * b1y;
    auto g2 = q1 * b2x + q2 * b2y;
    auto g0 = (g1 + g2) * -1.0;

    auto vi = std::array<int, 3>{t.x, t.y, t.z};
    auto g  = std::array<ref_vec3, 3>{g0, g1, g2};
    for (auto i = 0; i < 3; i++) {
      model.mass[(size_t)vi[i]] += area / 3.0;
      model.gradient.push_back(g[i]);
      model.face_vertex.push_back(vi[i]);
    }
    for (auto i = 0; i < 3; i++) {
      for (auto j = 0; j < 3; j++) {
        model.stiffness[(size_t)vi[i] * (size_t)n + (size_t)vi[j]] +=
            area * ref_dot(g[i], g[j]);
      }
    }
  }
  return model;
}

// Dense Gaussian elimination with partial pivoting.
std::vector<double> dense_solve(std::vector<double> a, std::vector<double> b,
    int n) {
  for (auto col = 0; col < n; col++) {
    auto pivot = col;
    for (auto row = col + 1; row < n; row++) {
      if (std::abs(a[(size_t)row * (size_t)n + col]) >
          std::abs(a[(size_t)pivot * (size_t)n + col]))
        pivot = row;
    }
    if (pivot != col) {
      for (auto k = 0; k < n; k++)
        std::swap(a[(size_t)col * (size_t)n + k],
            a[(size_t)pivot * (size_t)n + k]);
      std::swap(b[(size_t)col], b[(size_t)pivot]);
    }
    auto d = a[(size_t)col * (size_t)n + col];
    for (auto row = col + 1; row < n; row++) {
      auto factor = a[(size_t)row * (size_t)n + col] / d;
      if (factor == 0) continue;
      for (auto k = col; k < n; k++)
        a[(size_t)row * (size_t)n + k] -=
            factor * a[(size_t)col * (size_t)n + k];
      b[(size_t)row] -= factor * b[(size_t)col];
    }
  }
  auto x = std::vector<double>((size_t)n, 0.0);
  for (auto row = n - 1; row >= 0; row--) {
    auto sum = b[(size_t)row];
    for (auto k = row + 1; k < n; k++)
      sum -= a[(size_t)row * (size_t)n + k] * x[(size_t)k];
    x[(size_t)row] = sum / a[(size_t)row * (size_t)n + row];
  }
  return x;
}

void dense_advance(const dense_model& model, std::vector<double>& u,
    std::vector<double>& v, const reaction_params& params, int steps) {
  auto n = model.n;
  for (auto step = 0; step < steps; step++) {
    auto rU = std::vector<double>((size_t)n);
    auto rV = std::vector<double>((size_t)n);
    for (auto i = 0; i < n; i++) {
      auto uvv = u[(size_t)i] * v[(size_t)i] * v[(size_t)i];
      rU[(size_t)i] =
          u[(size_t)i] +
          params.dt * (-uvv + params.feed * (1.0 - u[(size_t)i]));
      rV[(size_t)i] =
          v[(size_t)i] +
          params.dt * (uvv - (params.feed + params.kill) * v[(size_t)i]);
    }
    auto du_rhs     = std::vector<double>((size_t)n);
    auto dv_rhs     = std::vector<double>((size_t)n);
    for (auto i = 0; i < n; i++) {
      du_rhs[(size_t)i] = model.mass[(size_t)i] * rU[(size_t)i];
      dv_rhs[(size_t)i] = model.mass[(size_t)i] * rV[(size_t)i];
    }
    auto a_u = std::vector<double>((size_t)n * (size_t)n, 0.0);
    auto a_v = std::vector<double>((size_t)n * (size_t)n, 0.0);
    for (auto i = 0; i < n; i++) {
      for (auto j = 0; j < n; j++) {
        auto k = model.stiffness[(size_t)i * (size_t)n + (size_t)j];
        a_u[(size_t)i * (size_t)n + (size_t)j] = params.dt * params.du * k;
        a_v[(size_t)i * (size_t)n + (size_t)j] = params.dt * params.dv * k;
      }
      a_u[(size_t)i * (size_t)n + i] += model.mass[(size_t)i];
      a_v[(size_t)i * (size_t)n + i] += model.mass[(size_t)i];
    }
    u = dense_solve(a_u, du_rhs, n);
    v = dense_solve(a_v, dv_rhs, n);
  }
}

double component_mass(
    const dense_model& model, const std::vector<double>& x) {
  auto sum = 0.0;
  for (auto i = 0; i < model.n; i++) sum += model.mass[(size_t)i] * x[(size_t)i];
  return sum;
}

double max_difference(
    const std::vector<double>& a, const std::vector<double>& b) {
  auto d = 0.0;
  for (auto i = 0; i < (int)std::min(a.size(), b.size()); i++)
    d = std::max(d, std::abs(a[(size_t)i] - b[(size_t)i]));
  return d;
}

// -----------------------------------------------------------------------------
// mesh generators
// -----------------------------------------------------------------------------

// A non-regular folded grid patch with per-vertex UVs.
reaction_mesh make_folded_grid(int nx, int ny) {
  auto mesh = reaction_mesh{};
  for (auto j = 0; j <= ny; j++) {
    for (auto i = 0; i <= nx; i++) {
      auto x = (float)i / (float)nx;
      auto y = (float)j / (float)ny;
      auto jitter_x = 0.02f * std::sin(3.7f * x + 1.3f * y);
      auto jitter_y = 0.02f * std::cos(2.1f * x - 4.1f * y);
      auto z = 0.22f * std::sin(5.0f * x) * std::cos(3.4f * y) +
               0.10f * std::sin(9.0f * x + 2.0f * y);
      mesh.positions.push_back(
          {x + jitter_x, y + jitter_y, z});
      mesh.texcoords.push_back({x, y});
    }
  }
  auto index = [&](int i, int j) { return j * (nx + 1) + i; };
  for (auto j = 0; j < ny; j++) {
    for (auto i = 0; i < nx; i++) {
      auto a = index(i, j);
      auto b = index(i + 1, j);
      auto c = index(i, j + 1);
      auto d = index(i + 1, j + 1);
      mesh.triangles.push_back({a, b, c});
      mesh.triangles.push_back({b, d, c});
    }
  }
  mesh.triangles_texcoords = mesh.triangles;
  return mesh;
}

// Two disconnected copies of the same three-vertex patch. Both shells sit at
// the same world positions.
reaction_mesh make_two_shells() {
  auto mesh = reaction_mesh{};
  auto base = std::array<vec3f, 3>{{{0, 0, 0}, {0.4f, 0, 0}, {0, 0.4f, 0}}};
  // Disjoint UV islands (the two shells share world positions but not UVs).
  auto offsets = std::array<vec2f, 2>{{{0.02f, 0.02f}, {0.55f, 0.55f}}};
  for (auto copy = 0; copy < 2; copy++) {
    for (auto& p : base) mesh.positions.push_back(p);
    auto o = offsets[(size_t)copy];
    mesh.texcoords.push_back({o.x, o.y});
    mesh.texcoords.push_back({o.x + 0.35f, o.y});
    mesh.texcoords.push_back({o.x, o.y + 0.35f});
    auto v = copy * 3;
    mesh.triangles.push_back({v + 0, v + 1, v + 2});
    mesh.triangles_texcoords.push_back({v + 0, v + 1, v + 2});
  }
  return mesh;
}

// A folded, two-triangle crease with a UV seam along x = 3/8. The seam is
// placed so that column x == 1 of a 4-wide bake falls exactly on it.
reaction_mesh make_crease_mesh() {
  auto mesh = reaction_mesh{};
  mesh.positions = {{0, 0, 0}, {1, 0, 0}, {1, 0, 1}, {0, 1, 1}};
  mesh.texcoords = {{0, 0}, {0.375f, 0}, {0.375f, 1}, {1, 0}};
  mesh.triangles = {{0, 1, 2}, {1, 3, 2}};
  mesh.triangles_texcoords = {{0, 1, 2}, {1, 3, 2}};
  return mesh;
}

// Two mirrored UV islands over the same folded patch. Vertices 0..3 and 4..7
// share positions, and island 1 is the point-mirror of island 0.
reaction_mesh make_mirrored_islands() {
  auto mesh = reaction_mesh{};
  auto base = std::array<vec3f, 4>{{{0, 0, 0}, {1, 0, 0}, {0, 1, 0.4f},
      {1, 1, 0.1f}}};
  for (auto copy = 0; copy < 2; copy++) {
    for (auto& p : base) mesh.positions.push_back(p);
  }
  auto base_uv = std::array<vec2f, 4>{
      {{0.02f, 0.02f}, {0.46f, 0.02f}, {0.02f, 0.46f}, {0.46f, 0.46f}}};
  for (auto& uv : base_uv) mesh.texcoords.push_back(uv);
  // Point reflection about the texture center (1-x, 1-y). With an even texture
  // size this maps pixel centers to pixel centers exactly.
  for (auto& uv : base_uv) mesh.texcoords.push_back({1 - uv.x, 1 - uv.y});
  mesh.triangles = {{0, 1, 2}, {1, 3, 2}, {4, 5, 6}, {5, 7, 6}};
  mesh.triangles_texcoords = {{0, 1, 2}, {1, 3, 2}, {4, 5, 6}, {5, 7, 6}};
  return mesh;
}

// Two shells with UVs that actually overlap with positive area.
reaction_mesh make_overlapping_uv_mesh() {
  auto mesh = reaction_mesh{};
  mesh.positions = {{0, 0, 0}, {0.4f, 0, 0}, {0, 0.4f, 0},
      {0, 0, 0.1f}, {0.4f, 0, 0.1f}, {0, 0.4f, 0.1f}};
  // same UV triangle twice, slightly shifted so the overlap is interior
  mesh.texcoords = {{0.1f, 0.1f}, {0.5f, 0.1f}, {0.1f, 0.5f},
      {0.2f, 0.2f}, {0.6f, 0.2f}, {0.2f, 0.6f}};
  mesh.triangles = {{0, 1, 2}, {3, 4, 5}};
  mesh.triangles_texcoords = {{0, 1, 2}, {3, 4, 5}};
  return mesh;
}

// -----------------------------------------------------------------------------
// scene helpers
// -----------------------------------------------------------------------------

// Split per-corner data into a shape_data with matching position/UV indices so
// that eval_normalmap sees exactly the UVs used by the baker.
scene_data make_scene(const reaction_mesh& mesh, const reaction_textures* tex) {
  auto scene = scene_data{};
  scene.shapes.resize(1);
  scene.materials.resize(1);
  scene.instances.resize(1);
  if (tex) scene.textures.resize(2);

  auto& shape = scene.shapes[0];
  for (auto f = 0; f < (int)mesh.triangles.size(); f++) {
    auto t  = mesh.triangles[(size_t)f];
    auto uv = mesh.triangles_texcoords[(size_t)f];
    auto o  = (int)shape.positions.size();
    shape.positions.push_back(mesh.positions[(size_t)t.x]);
    shape.positions.push_back(mesh.positions[(size_t)t.y]);
    shape.positions.push_back(mesh.positions[(size_t)t.z]);
    shape.texcoords.push_back(mesh.texcoords[(size_t)uv.x]);
    shape.texcoords.push_back(mesh.texcoords[(size_t)uv.y]);
    shape.texcoords.push_back(mesh.texcoords[(size_t)uv.z]);
    shape.triangles.push_back({o, o + 1, o + 2});
  }
  scene.instances[0].shape    = 0;
  scene.instances[0].material = 0;
  if (tex) {
    scene.textures[0] = tex->concentration;
    scene.textures[1] = tex->normal;
    scene.materials[0].normal_tex = 1;
  }
  return scene;
}

// World normal expected from the baked definition, computed from the
// independent reference gradient of v.
ref_vec3 expected_world_normal(const dense_model& model, int face,
    const reaction_mesh& mesh, const std::vector<double>& v,
    double height_scale) {
  auto t = mesh.triangles[(size_t)face];
  auto n = ref_normalize(ref_cross(
      to_ref(mesh.positions[(size_t)t.y]) - to_ref(mesh.positions[(size_t)t.x]),
      to_ref(mesh.positions[(size_t)t.z]) - to_ref(mesh.positions[(size_t)t.x])));
  auto g = ref_vec3{};
  auto vi = std::array<int, 3>{t.x, t.y, t.z};
  for (auto i = 0; i < 3; i++)
    g = g + model.gradient[(size_t)face * 3 + i] * v[(size_t)vi[i]];
  return ref_normalize(n + g * (-height_scale));
}

vec3f to_vec3f(const ref_vec3& a) {
  return {(float)a.x, (float)a.y, (float)a.z};
}

bool throws_invalid_argument(const std::function<void()>& fn) {
  try {
    fn();
  } catch (const std::invalid_argument&) {
    return true;
  } catch (...) {
    return false;
  }
  return false;
}

bool throws_runtime_error(const std::function<void()>& fn) {
  try {
    fn();
  } catch (const std::runtime_error&) {
    return true;
  } catch (...) {
    return false;
  }
  return false;
}

bool no_throw(const std::function<void()>& fn) {
  try {
    fn();
  } catch (...) {
    return false;
  }
  return true;
}

// -----------------------------------------------------------------------------
// diffusion
// -----------------------------------------------------------------------------

int case_diffusion_u() {
  auto mesh = make_folded_grid(3, 2);
  auto model = build_dense_model(mesh);
  auto n = model.n;
  auto u0 = std::vector<double>((size_t)n);
  auto v0 = std::vector<double>((size_t)n, 0.0);
  for (auto i = 0; i < n; i++)
    u0[(size_t)i] = 0.3 + 0.4 * std::sin(0.9 * i + 0.5);

  auto params = reaction_params{};
  params.dt = 0.1;
  params.du = 0.2;
  params.dv = 0.1;
  params.feed = 0;
  params.kill = 0;

  auto expected_u = u0;
  auto expected_v = v0;
  dense_advance(model, expected_u, expected_v, params, 5);

  auto surface = reaction_surface(mesh, u0, v0);
  surface.advance(params, 5);

  TASK_CHECK(max_difference(surface.u(), expected_u) <= 1e-8);
  TASK_CHECK(max_difference(surface.v(), expected_v) <= 1e-8);

  auto mass_before = component_mass(model, u0);
  auto mass_after  = component_mass(model, surface.u());
  TASK_CHECK(std::abs(mass_after - mass_before) <=
             1e-9 * std::max(1.0, std::abs(mass_before)));
  TASK_CHECK(max_difference(u0, surface.u()) > 1e-3);
  return 0;
}

int case_diffusion_v() {
  auto mesh = make_folded_grid(2, 2);
  auto model = build_dense_model(mesh);
  auto n = model.n;
  auto u0 = std::vector<double>((size_t)n, 0.0);
  auto v0 = std::vector<double>((size_t)n);
  for (auto i = 0; i < n; i++)
    v0[(size_t)i] = 0.2 + 0.3 * std::cos(1.4 * i + 0.2);

  auto params = reaction_params{};
  params.dt = 0.05;
  params.du = 0.1;
  params.dv = 0.25;
  params.feed = 0;
  params.kill = 0;

  auto expected_u = u0;
  auto expected_v = v0;
  dense_advance(model, expected_u, expected_v, params, 4);

  auto surface = reaction_surface(mesh, u0, v0);
  surface.advance(params, 4);

  TASK_CHECK(max_difference(surface.u(), expected_u) <= 1e-8);
  TASK_CHECK(max_difference(surface.v(), expected_v) <= 1e-8);

  auto mass_before = component_mass(model, v0);
  auto mass_after  = component_mass(model, surface.v());
  TASK_CHECK(std::abs(mass_after - mass_before) <=
             1e-9 * std::max(1.0, std::abs(mass_before)));
  TASK_CHECK(max_difference(v0, surface.v()) > 1e-3);
  return 0;
}

// -----------------------------------------------------------------------------
// reaction
// -----------------------------------------------------------------------------

int case_reaction_dense() {
  auto mesh = make_folded_grid(3, 2);
  auto model = build_dense_model(mesh);
  auto n = model.n;
  auto u0 = std::vector<double>((size_t)n);
  auto v0 = std::vector<double>((size_t)n);
  for (auto i = 0; i < n; i++) {
    u0[(size_t)i] = 0.45 + 0.2 * std::sin(1.1 * i + 0.3);
    v0[(size_t)i] = 0.22 + 0.1 * std::cos(0.7 * i + 1.0);
  }

  auto params = reaction_params{};
  params.dt = 0.08;
  params.du = 0.16;
  params.dv = 0.08;
  params.feed = 0.037;
  params.kill = 0.060;

  auto expected_u = u0;
  auto expected_v = v0;
  dense_advance(model, expected_u, expected_v, params, 6);

  auto surface = reaction_surface(mesh, u0, v0);
  surface.advance(params, 6);

  TASK_CHECK(max_difference(surface.u(), expected_u) <= 1e-8);
  TASK_CHECK(max_difference(surface.v(), expected_v) <= 1e-8);
  // the reaction must have changed both components
  TASK_CHECK(max_difference(u0, surface.u()) > 1e-3);
  TASK_CHECK(max_difference(v0, surface.v()) > 1e-4);
  return 0;
}

int case_reaction_multistep_split() {
  auto mesh = make_folded_grid(3, 2);
  auto n = (int)mesh.positions.size();
  auto u0 = std::vector<double>((size_t)n);
  auto v0 = std::vector<double>((size_t)n);
  for (auto i = 0; i < n; i++) {
    u0[(size_t)i] = 0.5 + 0.1 * std::sin(0.8 * i);
    v0[(size_t)i] = 0.25 + 0.05 * std::cos(1.3 * i);
  }
  auto params = reaction_params{};
  params.dt = 0.07;
  params.feed = 0.04;
  params.kill = 0.062;

  auto one_shot    = reaction_surface(mesh, u0, v0);
  auto split_shot  = reaction_surface(mesh, u0, v0);
  one_shot.advance(params, 6);
  split_shot.advance(params, 1);
  split_shot.advance(params, 2);
  split_shot.advance(params, 3);

  TASK_CHECK(max_difference(one_shot.u(), split_shot.u()) <= 1e-12);
  TASK_CHECK(max_difference(one_shot.v(), split_shot.v()) <= 1e-12);
  return 0;
}

// -----------------------------------------------------------------------------
// baking
// -----------------------------------------------------------------------------

int case_bake_concentration_and_flags() {
  auto mesh = make_folded_grid(3, 2);
  auto n = (int)mesh.positions.size();
  auto u0 = std::vector<double>((size_t)n);
  auto v0 = std::vector<double>((size_t)n);
  for (auto i = 0; i < n; i++) {
    u0[(size_t)i] = 0.1 + 0.8 * (double)i / (double)n;
    v0[(size_t)i] = 0.3 + 0.1 * std::sin((double)i);
  }
  auto surface = reaction_surface(mesh, u0, v0);
  auto textures = bake_reaction(surface, 48, 32, 0.5);

  TASK_CHECK(textures.concentration.width == 48);
  TASK_CHECK(textures.concentration.height == 32);
  TASK_CHECK(textures.normal.width == 48 && textures.normal.height == 32);
  TASK_CHECK(textures.concentration.linear);
  TASK_CHECK(textures.normal.linear);
  TASK_CHECK(textures.concentration.nearest);
  TASK_CHECK(textures.normal.nearest);
  TASK_CHECK(textures.concentration.clamp);
  TASK_CHECK(textures.normal.clamp);
  TASK_CHECK(textures.concentration.pixelsf.size() == 48u * 32u);
  TASK_CHECK(textures.normal.pixelsf.size() == 48u * 32u);

  // Independently compute, for every pixel center, which face owns it (lowest
  // index on ties) and the barycentric concentration.
  auto owned = 0;
  for (auto y = 0; y < 32; y++) {
    for (auto x = 0; x < 48; x++) {
      auto px = ((double)x + 0.5) / 48.0;
      auto py = ((double)y + 0.5) / 32.0;
      auto expected = 0.0;
      auto found    = false;
      for (auto f = 0; f < (int)mesh.triangles.size() && !found; f++) {
        auto uv = mesh.triangles_texcoords[(size_t)f];
        auto a = mesh.texcoords[(size_t)uv.x];
        auto b = mesh.texcoords[(size_t)uv.y];
        auto c = mesh.texcoords[(size_t)uv.z];
        auto area = ((double)b.x - a.x) * ((double)c.y - a.y) -
                    ((double)b.y - a.y) * ((double)c.x - a.x);
        if (area == 0) continue;
        auto w0 = (((double)b.x - px) * ((double)c.y - py) -
                      ((double)b.y - py) * ((double)c.x - px)) /
                  area;
        auto w1 = (((double)c.x - px) * ((double)a.y - py) -
                      ((double)c.y - py) * ((double)a.x - px)) /
                  area;
        auto w2 = 1 - w0 - w1;
        if (w0 < -1e-12 || w1 < -1e-12 || w2 < -1e-12) continue;
        auto t = mesh.triangles[(size_t)f];
        expected = w0 * u0[(size_t)t.x] + w1 * u0[(size_t)t.y] +
                   w2 * u0[(size_t)t.z];
        found = true;
      }
      auto& pixel = textures.concentration.pixelsf[(size_t)y * 48 + (size_t)x];
      if (found) {
        owned++;
        TASK_CHECK(pixel.w == 1);
        TASK_CHECK(std::abs((double)pixel.x - expected) <= 1e-5);
        TASK_CHECK(pixel.x == pixel.y && pixel.y == pixel.z);
      } else {
        TASK_CHECK(pixel.w == 0 && pixel.x == 0 && pixel.y == 0 &&
                   pixel.z == 0);
      }
    }
  }
  // the grid UV covers the whole unit square here, so nothing is blank
  TASK_CHECK(owned == 48 * 32);
  return 0;
}

int case_bake_blank_pixels() {
  // The two-shell mesh only covers part of the unit square; the rest is blank.
  auto mesh = make_two_shells();
  auto n = (int)mesh.positions.size();
  auto u0 = std::vector<double>((size_t)n, 0.7);
  auto v0 = std::vector<double>((size_t)n, 0.2);
  auto surface = reaction_surface(mesh, u0, v0);
  auto textures = bake_reaction(surface, 16, 16, 0.0);

  auto blank = 0;
  for (auto& pixel : textures.concentration.pixelsf) {
    if (pixel.w == 0) {
      blank++;
      TASK_CHECK(pixel.x == 0 && pixel.y == 0 && pixel.z == 0);
      TASK_CHECK(std::abs(pixel.x - 0.7f) > 0.1f);
    } else {
      TASK_CHECK(std::abs((double)pixel.x - 0.7) <= 1e-6);
      TASK_CHECK(pixel.w == 1);
    }
  }
  TASK_CHECK(blank > 0);
  return 0;
}

int case_bake_scene_normals_and_concentration() {
  auto mesh = make_folded_grid(2, 2);
  auto model = build_dense_model(mesh);
  auto n = model.n;
  auto u0 = std::vector<double>((size_t)n);
  auto v0 = std::vector<double>((size_t)n);
  for (auto i = 0; i < n; i++) {
    u0[(size_t)i] = 0.2 + 0.6 * (double)i / (double)n;
    v0[(size_t)i] = 0.15 + 0.25 * std::sin(1.7 * i + 0.4);
  }
  auto height_scale = 0.75;
  auto surface = reaction_surface(mesh, u0, v0);
  auto textures = bake_reaction(surface, 64, 64, height_scale);
  auto scene = make_scene(mesh, &textures);

  // Sample the center of each face through the real scene API.
  for (auto f = 0; f < (int)mesh.triangles.size(); f++) {
    auto bary = vec2f{0.31f, 0.27f};
    auto got = eval_normalmap(scene, scene.instances[0], f, bary);
    auto expected = expected_world_normal(
        model, f, mesh, v0, height_scale);
    TASK_CHECK(dot(got, to_vec3f(expected)) > 0.9999f);
    TASK_CHECK(length(got - to_vec3f(expected)) <= 1e-4f);
  }

  // Concentration read back through the scene at exact pixel centers.
  auto sampled = 0;
  for (auto y = 0; y < 64; y++) {
    for (auto x = 0; x < 64; x++) {
      auto center = vec2f{(float)(x + 0.5) / 64.0f,
          (float)(y + 0.5) / 64.0f};
      auto got = eval_texture(scene, 0, center, true);
      auto& pixel = textures.concentration.pixelsf[(size_t)y * 64 + (size_t)x];
      if (pixel.w != 0) {
        sampled++;
        TASK_CHECK(std::abs(got.x - pixel.x) <= 1e-6f);
        TASK_CHECK(std::abs(got.y - pixel.y) <= 1e-6f);
        TASK_CHECK(std::abs(got.z - pixel.z) <= 1e-6f);
        TASK_CHECK(std::abs(got.w - 1) <= 1e-6f);
      }
    }
  }
  TASK_CHECK(sampled > 0);
  return 0;
}

int case_bake_mirrored_islands() {
  auto mesh = make_mirrored_islands();
  auto model = build_dense_model(mesh);
  auto n = model.n;
  auto u0 = std::vector<double>((size_t)n, 0.0);
  auto v0 = std::vector<double>((size_t)n, 0.0);
  // both islands carry the same per-vertex state
  for (auto i = 0; i < 4; i++) {
    auto value_u = 0.35 + 0.15 * std::sin(1.1 * i + 0.2);
    auto value_v = 0.20 + 0.30 * std::cos(0.9 * i + 0.7);
    u0[(size_t)i]      = value_u;
    u0[(size_t)(i + 4)] = value_u;
    v0[(size_t)i]      = value_v;
    v0[(size_t)(i + 4)] = value_v;
  }
  auto height_scale = 0.9;
  auto surface = reaction_surface(mesh, u0, v0);
  auto textures = bake_reaction(surface, 64, 64, height_scale);
  auto scene = make_scene(mesh, &textures);

  // Face f in island 0 and face f+2 in island 1 cover the same geometry.
  for (auto f = 0; f < 2; f++) {
    auto g = f + 2;
    auto uv0 = mesh.triangles_texcoords[(size_t)f];
    auto uv1 = mesh.triangles_texcoords[(size_t)g];
    auto bary = vec2f{0.29f, 0.33f};
    auto tc0 = interpolate_triangle(mesh.texcoords[(size_t)uv0.x],
        mesh.texcoords[(size_t)uv0.y], mesh.texcoords[(size_t)uv0.z], bary);
    auto tc1 = interpolate_triangle(mesh.texcoords[(size_t)uv1.x],
        mesh.texcoords[(size_t)uv1.y], mesh.texcoords[(size_t)uv1.z], bary);
    auto got0 = eval_normalmap(scene, scene.instances[0], f, bary);
    auto got1 = eval_normalmap(scene, scene.instances[0], g, bary);
    TASK_CHECK(length(got0 - got1) <= 1e-4f);
    // and both match the expected world normal
    auto expected = expected_world_normal(model, f, mesh, v0, height_scale);
    TASK_CHECK(length(got0 - to_vec3f(expected)) <= 1e-4f);
    // concentration is also mirrored consistently at matching samples
    auto c0 = eval_texture(scene, 0, tc0, true);
    auto c1 = eval_texture(scene, 0, tc1, true);
    TASK_CHECK(std::abs(c0.x - c1.x) <= 1e-6f);
  }
  return 0;
}

int case_bake_shared_edge_and_tie_break() {
  auto mesh = make_crease_mesh();
  auto n = (int)mesh.positions.size();
  auto u0 = std::vector<double>((size_t)n, 0.25);
  auto v0 = std::vector<double>((size_t)n, 0.1);
  v0[2]   = 0.55;  // non-constant v so the two crease faces differ
  auto surface = reaction_surface(mesh, u0, v0);
  // A shared UV edge is not an overlap; baking must succeed.
  auto textures = reaction_textures{};
  TASK_CHECK(no_throw([&]() { textures = bake_reaction(surface, 4, 4, 0.5); }));
  TASK_CHECK(textures.concentration.width == 4);

  // Column x == 1 has center u = 1.5/4 = 0.375, exactly the shared edge. It
  // must be claimed by face 0, the lowest index. Pixel (0,0) is inside face 0
  // and pixel (3,0) is inside face 1, so their normals characterize the faces.
  auto& normals = textures.normal.pixelsf;
  auto edge   = normals[(size_t)0 * 4 + 1];
  auto face0  = normals[(size_t)0 * 4 + 0];
  auto face1  = normals[(size_t)0 * 4 + 3];
  TASK_CHECK(edge.x == face0.x && edge.y == face0.y && edge.z == face0.z);
  TASK_CHECK(face0.x != face1.x || face0.y != face1.y || face0.z != face1.z);
  // The tie-break normal belongs to face 0 and must decode through the scene
  // with no dependence on the shared-edge sample position.
  auto scene    = make_scene(mesh, &textures);
  auto bary     = vec2f{0.125f, 0.125f};
  auto got_edge = eval_normalmap(scene, scene.instances[0], 0, bary);
  TASK_CHECK(length(got_edge) > 0.5f);
  return 0;
}

int case_bake_rejects_overlap() {
  auto mesh = make_overlapping_uv_mesh();
  auto n = (int)mesh.positions.size();
  auto u0 = std::vector<double>((size_t)n, 0.4);
  auto v0 = std::vector<double>((size_t)n, 0.2);
  auto surface = reaction_surface(mesh, u0, v0);
  TASK_CHECK(throws_invalid_argument(
      [&]() { bake_reaction(surface, 32, 32, 0.5); }));

  // self-overlap within a single chart: two triangles are connected along an
  // edge, but the second folds back in UV exactly onto the first. The geometry
  // is a valid oriented manifold; only the UV image overlaps.
  auto self_overlap = reaction_mesh{};
  self_overlap.positions = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {0, 0, -0.5f}};
  self_overlap.texcoords = {{0, 0}, {0.8f, 0.05f}, {0.05f, 0.8f},
      {0.05f, 0.8f}};
  self_overlap.triangles = {{0, 1, 2}, {1, 0, 3}};
  self_overlap.triangles_texcoords = {{0, 1, 2}, {1, 0, 3}};
  auto m = (int)self_overlap.positions.size();
  auto du = std::vector<double>((size_t)m, 0.4);
  auto dv = std::vector<double>((size_t)m, 0.2);
  auto self_surface = reaction_surface(self_overlap, du, dv);
  TASK_CHECK(throws_invalid_argument(
      [&]() { bake_reaction(self_surface, 16, 16, 0.5); }));
  return 0;
}

int case_bake_invalid_and_state_preserved() {
  auto mesh = make_folded_grid(2, 2);
  auto n = (int)mesh.positions.size();
  auto u0 = std::vector<double>((size_t)n, 0.4);
  auto v0 = std::vector<double>((size_t)n, 0.2);
  auto surface = reaction_surface(mesh, u0, v0);
  auto u_before = surface.u();
  auto v_before = surface.v();

  TASK_CHECK(throws_invalid_argument(
      [&]() { bake_reaction(surface, 0, 8, 1.0); }));
  TASK_CHECK(throws_invalid_argument(
      [&]() { bake_reaction(surface, 8, -1, 1.0); }));
  TASK_CHECK(throws_invalid_argument(
      [&]() { bake_reaction(surface, 8, 8, std::nan("")); }));

  // baking must not modify the simulation state, and a legal bake still works
  TASK_CHECK(max_difference(u_before, surface.u()) == 0);
  TASK_CHECK(max_difference(v_before, surface.v()) == 0);
  auto textures = reaction_textures{};
  TASK_CHECK(no_throw([&]() { textures = bake_reaction(surface, 12, 9, 0.3); }));
  TASK_CHECK(textures.concentration.width == 12);
  TASK_CHECK(max_difference(u_before, surface.u()) == 0);

  // a failed bake does not prevent a later valid advance
  TASK_CHECK(throws_invalid_argument(
      [&]() { bake_reaction(surface, 8, 8, std::nan("")); }));
  auto params = reaction_params{};
  params.feed = 0.03;
  params.kill = 0.06;
  TASK_CHECK(no_throw([&]() { surface.advance(params, 2); }));
  return 0;
}

// -----------------------------------------------------------------------------
// state
// -----------------------------------------------------------------------------

int case_state_disconnected_shells() {
  auto mesh = make_two_shells();
  auto n = (int)mesh.positions.size();
  auto u0 = std::vector<double>((size_t)n, 0.0);
  auto v0 = std::vector<double>((size_t)n, 0.0);
  for (auto i = 0; i < 3; i++) u0[(size_t)i] = 0.8;

  auto params = reaction_params{};
  params.dt    = 0.1;
  params.du    = 0.2;
  params.dv    = 0.1;
  params.feed  = 0.0;
  params.kill  = 0.0;

  auto model   = build_dense_model(mesh);
  auto surface = reaction_surface(mesh, u0, v0);
  surface.advance(params, 8);

  // The second shell has no concentration and must have received none.
  for (auto i = 3; i < 6; i++) {
    TASK_CHECK(surface.u()[(size_t)i] == 0.0);
    TASK_CHECK(surface.v()[(size_t)i] == 0.0);
  }
  // The first shell conserves its own mass.
  auto mass0 = model.mass[0] * 0.8 + model.mass[1] * 0.8 + model.mass[2] * 0.8;
  auto mass1 = model.mass[0] * surface.u()[0] + model.mass[1] * surface.u()[1] +
               model.mass[2] * surface.u()[2];
  TASK_CHECK(std::abs(mass1 - mass0) <= 1e-9 * std::max(1.0, mass0));
  // and no state was created on the second shell by a symmetry violation
  TASK_CHECK(max_difference(
                 std::vector<double>(surface.u().begin() + 3, surface.u().end()),
                 std::vector<double>(3, 0.0)) == 0);

  // A standalone copy of the first shell must evolve identically.
  auto single_mesh = make_two_shells();
  single_mesh.positions.resize(3);
  single_mesh.texcoords.resize(3);
  single_mesh.triangles = {{0, 1, 2}};
  single_mesh.triangles_texcoords = {{0, 1, 2}};
  auto single = reaction_surface(single_mesh,
      std::vector<double>(u0.begin(), u0.begin() + 3),
      std::vector<double>(v0.begin(), v0.begin() + 3));
  single.advance(params, 8);
  for (auto i = 0; i < 3; i++)
    TASK_CHECK(std::abs(surface.u()[(size_t)i] - single.u()[(size_t)i]) <=
               1e-12);
  return 0;
}

int case_state_invalid_construction() {
  auto good = make_folded_grid(2, 2);
  auto n    = (int)good.positions.size();
  auto u0   = std::vector<double>((size_t)n, 0.5);
  auto v0   = std::vector<double>((size_t)n, 0.25);
  TASK_CHECK(no_throw([&]() { reaction_surface(good, u0, v0); }));

  // wrong concentration size
  TASK_CHECK(throws_invalid_argument(
      [&]() { reaction_surface(good, std::vector<double>(u0.begin(), u0.end() - 1), v0); }));
  // non-finite concentration
  auto bad_u = u0;
  bad_u[0] = std::nan("");
  TASK_CHECK(throws_invalid_argument([&]() { reaction_surface(good, bad_u, v0); }));

  // texcoord out of the unit square
  auto bad_uv = make_folded_grid(2, 2);
  bad_uv.texcoords[0] = {1.2f, 0.5f};
  TASK_CHECK(throws_invalid_argument(
      [&]() { reaction_surface(bad_uv, u0, v0); }));

  // unreferenced vertex
  auto unreferenced = make_folded_grid(2, 2);
  unreferenced.positions.push_back({0.5f, 0.5f, 0.0f});
  unreferenced.texcoords.push_back({0.5f, 0.5f});
  auto un = (int)unreferenced.positions.size();
  TASK_CHECK(throws_invalid_argument([&]() {
    reaction_surface(unreferenced, std::vector<double>((size_t)un, 0.5),
        std::vector<double>((size_t)un, 0.25));
  }));

  // inconsistent winding: reverse the second triangle
  auto flipped = make_folded_grid(2, 2);
  auto& t      = flipped.triangles[1];
  std::swap(t.y, t.z);
  TASK_CHECK(throws_invalid_argument([&]() { reaction_surface(flipped, u0, v0); }));

  // two triangles sharing only a vertex (bowtie vertex)
  auto bowtie = reaction_mesh{};
  bowtie.positions = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {-1, 0, 0},
      {0, -1, 0}};
  bowtie.texcoords = {{0.1f, 0.1f}, {0.4f, 0.1f}, {0.1f, 0.4f}, {0.6f, 0.6f},
      {0.9f, 0.9f}};
  bowtie.triangles = {{0, 1, 2}, {0, 3, 4}};
  bowtie.triangles_texcoords = {{0, 1, 2}, {0, 3, 4}};
  TASK_CHECK(throws_invalid_argument([&]() {
    reaction_surface(
        bowtie, std::vector<double>(5, 0.5), std::vector<double>(5, 0.2));
  }));
  return 0;
}

int case_state_invalid_params_and_transaction() {
  auto mesh = make_folded_grid(2, 2);
  auto n    = (int)mesh.positions.size();
  auto u0   = std::vector<double>((size_t)n);
  auto v0   = std::vector<double>((size_t)n);
  for (auto i = 0; i < n; i++) {
    u0[(size_t)i] = 0.5 + 0.05 * i;
    v0[(size_t)i] = 0.25 - 0.02 * i;
  }
  auto surface  = reaction_surface(mesh, u0, v0);
  auto u_before = surface.u();
  auto v_before = surface.v();

  auto bad_dt = reaction_params{};
  bad_dt.dt   = 0.0;
  TASK_CHECK(throws_invalid_argument([&]() { surface.advance(bad_dt, 3); }));
  auto bad_du = reaction_params{};
  bad_du.du   = -0.1;
  TASK_CHECK(throws_invalid_argument([&]() { surface.advance(bad_du, 0); }));
  auto bad_feed = reaction_params{};
  bad_feed.feed = -1.0;
  TASK_CHECK(throws_invalid_argument([&]() { surface.advance(bad_feed, 1); }));
  TASK_CHECK(throws_invalid_argument(
      [&]() { surface.advance(reaction_params{}, -1); }));
  // zero steps still validates parameters but otherwise does nothing
  TASK_CHECK(no_throw([&]() { surface.advance(reaction_params{}, 0); }));
  TASK_CHECK(max_difference(u_before, surface.u()) == 0);
  TASK_CHECK(max_difference(v_before, surface.v()) == 0);

  // A failure that happens after at least one successful internal step must
  // leave the pre-call state untouched.
  auto huge_u = std::vector<double>((size_t)n, 1e20);
  auto huge_v = std::vector<double>((size_t)n, 1e20);
  auto huge   = reaction_surface(mesh, huge_u, huge_v);
  auto params = reaction_params{};
  params.dt   = 1e-6;
  params.feed = 0.0;
  params.kill = 0.0;
  TASK_CHECK(throws_runtime_error([&]() { huge.advance(params, 3); }));
  TASK_CHECK(max_difference(huge.u(), huge_u) == 0);
  TASK_CHECK(max_difference(huge.v(), huge_v) == 0);
  // and the surface remains usable afterwards
  auto safe = reaction_params{};
  safe.feed = 0.03;
  safe.kill = 0.06;
  TASK_CHECK(no_throw([&]() { surface.advance(safe, 2); }));
  TASK_CHECK(max_difference(u_before, surface.u()) > 1e-6);
  return 0;
}

int case_state_copy_independence() {
  auto mesh = make_folded_grid(2, 2);
  auto n    = (int)mesh.positions.size();
  auto u0   = std::vector<double>((size_t)n, 0.4);
  auto v0   = std::vector<double>((size_t)n, 0.2);
  auto a    = reaction_surface(mesh, u0, v0);
  auto b    = reaction_surface(mesh, u0, v0);
  auto params = reaction_params{};
  params.feed = 0.035;
  params.kill = 0.065;
  a.advance(params, 3);
  TASK_CHECK(max_difference(b.u(), u0) == 0);
  TASK_CHECK(max_difference(a.u(), b.u()) > 1e-6);
  // the mesh passed in can be destroyed; state is owned
  mesh.positions.clear();
  TASK_CHECK(a.u().size() == (size_t)n);
  return 0;
}

}  // namespace

const struct task_case task_cases[] = {
    {"diffusion", "u_component_dense", case_diffusion_u},
    {"diffusion", "v_component_dense", case_diffusion_v},
    {"reaction", "dense_nonregular", case_reaction_dense},
    {"reaction", "multistep_split", case_reaction_multistep_split},
    {"baking", "concentration_flags", case_bake_concentration_and_flags},
    {"baking", "blank_pixels", case_bake_blank_pixels},
    {"baking", "scene_normals_concentration",
        case_bake_scene_normals_and_concentration},
    {"baking", "mirrored_islands", case_bake_mirrored_islands},
    {"baking", "shared_edge_tie_break", case_bake_shared_edge_and_tie_break},
    {"baking", "reject_overlap", case_bake_rejects_overlap},
    {"baking", "invalid_and_state", case_bake_invalid_and_state_preserved},
    {"state", "disconnected_shells", case_state_disconnected_shells},
    {"state", "invalid_construction", case_state_invalid_construction},
    {"state", "invalid_params_transaction",
        case_state_invalid_params_and_transaction},
    {"state", "copy_independence", case_state_copy_independence},
};

const size_t task_case_count =
    sizeof(task_cases) / sizeof(task_cases[0]);

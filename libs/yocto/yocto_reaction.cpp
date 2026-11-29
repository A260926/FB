//
// # Yocto/Reaction: Surface reaction-diffusion state
//
// Implementation of the persistent surface state and its finite-element
// operators. See `yocto_reaction.h` for the interface contract.
//

//
// LICENSE:
//
// Copyright (c) 2016 -- 2022 Fabio Pellacini
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.
//

#include "yocto_reaction.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>
#include <utility>

namespace yocto {

namespace {

// Small helpers kept local to this translation unit.
inline double cross2(const vec2f& a, const vec2f& b, const vec2f& c) {
  return ((double)b.x - a.x) * ((double)c.y - a.y) -
         ((double)b.y - a.y) * ((double)c.x - a.x);
}
inline bool is_finite(const vec3f& v) {
  return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
inline bool is_finite(const vec2f& v) {
  return std::isfinite(v.x) && std::isfinite(v.y);
}

// Minimal double-precision vector used for the geometric operators. Positions
// are stored as float, so the operators are derived from those exact values in
// double to avoid amplifying round-off in the gradients.
struct dvec3 {
  double x = 0, y = 0, z = 0;
};
inline dvec3 operator-(const dvec3& a, const dvec3& b) {
  return {a.x - b.x, a.y - b.y, a.z - b.z};
}
inline dvec3 operator*(const dvec3& a, double s) {
  return {a.x * s, a.y * s, a.z * s};
}
inline dvec3 cross_d(const dvec3& a, const dvec3& b) {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z,
      a.x * b.y - a.y * b.x};
}
inline double dot_d(const dvec3& a, const dvec3& b) {
  return a.x * b.x + a.y * b.y + a.z * b.z;
}

void check_mesh(const reaction_mesh& mesh) {
  auto& positions = mesh.positions;
  auto& triangles = mesh.triangles;
  auto& texcoords = mesh.texcoords;
  auto& tri_uvs   = mesh.triangles_texcoords;

  for (auto& p : positions) {
    if (!is_finite(p)) throw std::invalid_argument{"invalid position"};
  }
  for (auto& uv : texcoords) {
    if (!is_finite(uv) || uv.x < 0 || uv.x > 1 || uv.y < 0 || uv.y > 1)
      throw std::invalid_argument{"invalid texcoord"};
  }

  auto vertex_count = (int)positions.size();
  auto tex_count    = (int)texcoords.size();
  auto face_count   = (int)triangles.size();
  if ((int)tri_uvs.size() != face_count)
    throw std::invalid_argument{"missing texcoord indices"};

  auto referenced = std::vector<bool>((size_t)vertex_count, false);

  // Edge manifoldness and orientation. Directed edges are stored with the
  // count of each direction so that a shared edge must be traversed once in
  // each direction, while boundary edges appear once.
  struct edge_info {
    int face[2] = {-1, -1};
    int dir[2]  = {0, 0};
    int count   = 0;
  };
  auto edges = std::map<std::pair<int, int>, edge_info>{};

  for (auto f = 0; f < face_count; f++) {
    auto t = triangles[f];
    auto uv = tri_uvs[f];
    if (t.x < 0 || t.x >= vertex_count || t.y < 0 || t.y >= vertex_count ||
        t.z < 0 || t.z >= vertex_count)
      throw std::invalid_argument{"triangle index out of bounds"};
    if (t.x == t.y || t.y == t.z || t.z == t.x)
      throw std::invalid_argument{"degenerate triangle indices"};
    if (uv.x < 0 || uv.x >= tex_count || uv.y < 0 || uv.y >= tex_count ||
        uv.z < 0 || uv.z >= tex_count)
      throw std::invalid_argument{"texcoord index out of bounds"};

    referenced[(size_t)t.x] = true;
    referenced[(size_t)t.y] = true;
    referenced[(size_t)t.z] = true;

    auto& p0 = positions[t.x];
    auto& p1 = positions[t.y];
    auto& p2 = positions[t.z];
    auto  n  = cross(p1 - p0, p2 - p0);
    if (!is_finite(n) || length_squared(n) <= 0)
      throw std::invalid_argument{"degenerate triangle geometry"};

    // per-face uv triangle must be non-degenerate
    auto& a = texcoords[uv.x];
    auto& b = texcoords[uv.y];
    auto& c = texcoords[uv.z];
    auto  area2 = cross2(a, b, c);
    if (!std::isfinite(area2) || area2 == 0)
      throw std::invalid_argument{"degenerate triangle uv"};

    auto vids = std::array<int, 3>{t.x, t.y, t.z};
    for (auto k = 0; k < 3; k++) {
      auto ea = vids[k];
      auto eb = vids[(k + 1) % 3];
      auto key = std::make_pair(std::min(ea, eb), std::max(ea, eb));
      auto& info = edges[key];
      if (info.count >= 2)
        throw std::invalid_argument{"non-manifold edge"};
      auto dfirst = ea == key.first ? 0 : 1;
      info.face[info.count] = f;
      info.dir[dfirst] += 1;
      info.count += 1;
    }
  }

  for (auto& [key, info] : edges) {
    if (info.count > 2) throw std::invalid_argument{"non-manifold edge"};
    if (info.count == 2 && (info.dir[0] != 1 || info.dir[1] != 1))
      throw std::invalid_argument{"inconsistent triangle orientation"};
  }

  for (auto v = 0; v < vertex_count; v++) {
    if (!referenced[(size_t)v])
      throw std::invalid_argument{"unreferenced vertex"};
  }

  // Vertex-manifoldness: the faces incident to a vertex must form a single
  // fan, otherwise two shells touch only at a vertex (a bowtie).
  if (face_count > 0) {
    auto incident = std::vector<std::vector<int>>((size_t)vertex_count);
    for (auto f = 0; f < face_count; f++) {
      auto t = triangles[f];
      incident[(size_t)t.x].push_back(f);
      incident[(size_t)t.y].push_back(f);
      incident[(size_t)t.z].push_back(f);
    }
    for (auto v = 0; v < vertex_count; v++) {
      auto& faces = incident[(size_t)v];
      if (faces.size() <= 1) continue;
      // Local union-find over incident faces.
      auto local = std::map<int, int>{};
      for (auto i = 0; i < (int)faces.size(); i++) local[faces[i]] = i;
      auto parent = std::vector<int>((size_t)faces.size());
      for (auto i = 0; i < (int)parent.size(); i++) parent[i] = i;
      auto find = [&](int x) {
        while (parent[x] != x) {
          parent[x] = parent[parent[x]];
          x         = parent[x];
        }
        return x;
      };
      auto unite = [&](int a, int b) {
        a = find(a);
        b = find(b);
        if (a != b) parent[a] = b;
      };
      // For each edge around v with two incident faces, connect those faces.
      for (auto f : faces) {
        auto t = triangles[f];
        auto vids = std::array<int, 3>{t.x, t.y, t.z};
        for (auto k = 0; k < 3; k++) {
          if (vids[k] != v) continue;
          auto other = vids[(k + 1) % 3];
          auto key   = std::make_pair(std::min(v, other),
                std::max(v, other));
          auto it = edges.find(key);
          if (it == edges.end() || it->second.count != 2) continue;
          auto f0 = it->second.face[0], f1 = it->second.face[1];
          if (local.count(f0) && local.count(f1))
            unite(local[f0], local[f1]);
        }
      }
      auto root = find(0);
      for (auto i = 1; i < (int)parent.size(); i++) {
        if (find(i) != root)
          throw std::invalid_argument{"non-manifold vertex"};
      }
    }
  }
}

}  // namespace

reaction_surface::reaction_surface(const reaction_mesh& mesh,
    const vector<double>& u, const vector<double>& v) {
  check_mesh(mesh);

  _positions           = mesh.positions;
  _triangles           = mesh.triangles;
  _texcoords           = mesh.texcoords;
  _triangles_texcoords = mesh.triangles_texcoords;

  auto vertex_count = (int)_positions.size();
  auto face_count   = (int)_triangles.size();

  if ((int)u.size() != vertex_count || (int)v.size() != vertex_count)
    throw std::invalid_argument{"concentration size mismatch"};
  for (auto x : u) {
    if (!std::isfinite(x))
      throw std::invalid_argument{"non-finite concentration"};
  }
  for (auto x : v) {
    if (!std::isfinite(x))
      throw std::invalid_argument{"non-finite concentration"};
  }
  _u = u;
  _v = v;

  // Per-vertex lumped mass and per-triangle P1 gradients.
  _mass.assign((size_t)vertex_count, 0.0);
  _triangle_gradients.assign((size_t)face_count * 9, 0.0);

  using row_entry = std::pair<int, double>;
  auto rows = std::vector<std::vector<row_entry>>((size_t)vertex_count);

  for (auto f = 0; f < face_count; f++) {
    auto t   = _triangles[f];
    auto& p0 = _positions[t.x];
    auto& p1 = _positions[t.y];
    auto& p2 = _positions[t.z];

    auto  d0 = dvec3{(double)p0.x, (double)p0.y, (double)p0.z};
    auto  d1 = dvec3{(double)p1.x, (double)p1.y, (double)p1.z};
    auto  d2 = dvec3{(double)p2.x, (double)p2.y, (double)p2.z};
    auto  cross_p = cross_d(d1 - d0, d2 - d0);
    auto  crl     = std::sqrt(dot_d(cross_p, cross_p));
    auto  area    = 0.5 * crl;
    if (!(area > 0) || !std::isfinite(area))
      throw std::invalid_argument{"degenerate triangle geometry"};

    // Unit face normal and the three P1 basis gradients, computed in double
    // precision from the (float) rest positions.
    auto n = dvec3{cross_p.x / crl, cross_p.y / crl, cross_p.z / crl};
    auto g = std::array<dvec3, 3>{};
    g[0]   = cross_d(n, d2 - d1) * (1.0 / (2.0 * area));
    g[1]   = cross_d(n, d0 - d2) * (1.0 / (2.0 * area));
    g[2]   = cross_d(n, d1 - d0) * (1.0 / (2.0 * area));

    auto vi = std::array<int, 3>{t.x, t.y, t.z};
    for (auto i = 0; i < 3; i++) {
      _triangle_gradients[(size_t)f * 9 + i * 3 + 0] = g[i].x;
      _triangle_gradients[(size_t)f * 9 + i * 3 + 1] = g[i].y;
      _triangle_gradients[(size_t)f * 9 + i * 3 + 2] = g[i].z;
      _mass[(size_t)vi[i]] += area / 3.0;
    }

    auto& row0 = rows[(size_t)vi[0]];
    auto& row1 = rows[(size_t)vi[1]];
    auto& row2 = rows[(size_t)vi[2]];
    auto  va   = std::array<std::vector<row_entry>*, 3>{&row0, &row1, &row2};
    for (auto i = 0; i < 3; i++) {
      for (auto j = 0; j < 3; j++) {
        auto value = area * dot_d(g[i], g[j]);
        va[i]->emplace_back(vi[j], value);
      }
    }
  }

  // Compress rows into CSR, merging duplicate column entries. Negative
  // cotangent weights are preserved as assembled.
  _row_offsets.assign((size_t)vertex_count + 1, 0);
  _col_indices.clear();
  _stiffness.clear();
  _stiffness_diag.assign((size_t)vertex_count, 0.0);
  for (auto i = 0; i < vertex_count; i++) {
    auto& row = rows[(size_t)i];
    std::sort(row.begin(), row.end(),
        [](const row_entry& a, const row_entry& b) {
          return a.first < b.first;
        });
    _row_offsets[(size_t)i] = (int)_col_indices.size();
    for (auto k = 0; k < (int)row.size();) {
      auto col   = row[(size_t)k].first;
      auto value = 0.0;
      while (k < (int)row.size() && row[(size_t)k].first == col) {
        value += row[(size_t)k].second;
        k++;
      }
      _col_indices.push_back(col);
      _stiffness.push_back(value);
      if (col == i) _stiffness_diag[(size_t)i] = value;
    }
  }
  _row_offsets[(size_t)vertex_count] = (int)_col_indices.size();

  // Pre-size reusable solver scratch.
  _diag_inv.assign((size_t)vertex_count, 0.0);
  _scratch_r.assign((size_t)vertex_count, 0.0);
  _scratch_z.assign((size_t)vertex_count, 0.0);
  _scratch_p.assign((size_t)vertex_count, 0.0);
  _scratch_ap.assign((size_t)vertex_count, 0.0);
}

void reaction_surface::multiply(
    double coeff, const vector<double>& x, vector<double>& y) const {
  auto n = (int)_mass.size();
  for (auto i = 0; i < n; i++) {
    auto sum  = _mass[(size_t)i] * x[(size_t)i];
    auto beg  = _row_offsets[(size_t)i];
    auto end  = _row_offsets[(size_t)i + 1];
    for (auto k = beg; k < end; k++) {
      sum += coeff * _stiffness[(size_t)k] * x[(size_t)_col_indices[(size_t)k]];
    }
    y[(size_t)i] = sum;
  }
}

double reaction_surface::dot_product(
    const vector<double>& a, const vector<double>& b) const {
  auto sum = 0.0;
  for (auto i = 0; i < (int)a.size(); i++) sum += a[(size_t)i] * b[(size_t)i];
  return sum;
}

void reaction_surface::solve_implicit(double coeff,
    const vector<double>& rhs, const vector<double>& guess,
    vector<double>& result) {
  auto n = (int)rhs.size();
  result.resize((size_t)n);

  auto bnorm2 = 0.0;
  for (auto i = 0; i < n; i++) bnorm2 += rhs[(size_t)i] * rhs[(size_t)i];
  auto bnorm = std::sqrt(bnorm2);
  if (!std::isfinite(bnorm))
    throw std::runtime_error{"non-finite right hand side"};
  if (bnorm == 0) {
    std::fill(result.begin(), result.end(), 0.0);
    return;
  }

  // Jacobi preconditioner: inverse of the diagonal of M + coeff * K.
  for (auto i = 0; i < n; i++) {
    auto diag = _mass[(size_t)i] + coeff * _stiffness_diag[(size_t)i];
    if (!(diag > 0) || !std::isfinite(diag))
      throw std::runtime_error{"singular diffusion system"};
    _diag_inv[(size_t)i] = 1.0 / diag;
  }

  // Start from the caller's guess (the previous concentration), falling back
  // to zero when the vector has the wrong size or is not finite.
  auto valid_guess = (int)guess.size() == n;
  if (valid_guess) {
    for (auto i = 0; i < n; i++) {
      if (!std::isfinite(guess[(size_t)i])) {
        valid_guess = false;
        break;
      }
    }
  }
  for (auto i = 0; i < n; i++)
    result[(size_t)i] = valid_guess ? guess[(size_t)i] : 0.0;

  // r = b - A x
  multiply(coeff, result, _scratch_ap);
  for (auto i = 0; i < n; i++)
    _scratch_r[(size_t)i] = rhs[(size_t)i] - _scratch_ap[(size_t)i];

  auto rnorm = std::sqrt(dot_product(_scratch_r, _scratch_r));
  if (!std::isfinite(rnorm))
    throw std::runtime_error{"non-finite diffusion residual"};
  if (rnorm / bnorm <= 1e-14) return;
  for (auto i = 0; i < n; i++)
    _scratch_z[(size_t)i] = _diag_inv[(size_t)i] * _scratch_r[(size_t)i];
  _scratch_p = _scratch_z;
  auto rho   = dot_product(_scratch_r, _scratch_z);
  if (!(rho > 0) || !std::isfinite(rho))
    throw std::runtime_error{"failed diffusion solve"};

  const auto target_tolerance = 1e-12;
  const auto accept_tolerance = 1e-10;
  auto max_iterations = std::max(2000, 5 * n);
  if (max_iterations > 100000) max_iterations = 100000;

  for (auto iteration = 0; iteration < max_iterations; iteration++) {
    multiply(coeff, _scratch_p, _scratch_ap);
    auto pap = dot_product(_scratch_p, _scratch_ap);
    if (!(pap > 0) || !std::isfinite(pap))
      throw std::runtime_error{"failed diffusion solve"};
    auto alpha = rho / pap;
    if (!std::isfinite(alpha))
      throw std::runtime_error{"failed diffusion solve"};
    for (auto i = 0; i < n; i++) {
      result[(size_t)i] += alpha * _scratch_p[(size_t)i];
      _scratch_r[(size_t)i] -= alpha * _scratch_ap[(size_t)i];
    }
    rnorm = std::sqrt(dot_product(_scratch_r, _scratch_r));
    if (!std::isfinite(rnorm))
      throw std::runtime_error{"failed diffusion solve"};
    if (rnorm / bnorm <= target_tolerance) return;
    for (auto i = 0; i < n; i++)
      _scratch_z[(size_t)i] = _diag_inv[(size_t)i] * _scratch_r[(size_t)i];
    auto rho_new = dot_product(_scratch_r, _scratch_z);
    if (!(rho_new > 0) || !std::isfinite(rho_new))
      throw std::runtime_error{"failed diffusion solve"};
    auto beta = rho_new / rho;
    if (!std::isfinite(beta))
      throw std::runtime_error{"failed diffusion solve"};
    for (auto i = 0; i < n; i++)
      _scratch_p[(size_t)i] = _scratch_z[(size_t)i] +
                              beta * _scratch_p[(size_t)i];
    rho = rho_new;
  }

  if (rnorm / bnorm <= accept_tolerance) return;
  throw std::runtime_error{"diffusion solve did not converge"};
}

void reaction_surface::advance(const reaction_params& params, int steps) {
  if (!(params.dt > 0) || !std::isfinite(params.dt))
    throw std::invalid_argument{"invalid time step"};
  if (!std::isfinite(params.du) || params.du < 0 ||
      !std::isfinite(params.dv) || params.dv < 0 ||
      !std::isfinite(params.feed) || params.feed < 0 ||
      !std::isfinite(params.kill) || params.kill < 0)
    throw std::invalid_argument{"invalid reaction parameters"};
  if (steps < 0) throw std::invalid_argument{"invalid step count"};
  if (steps == 0) return;

  auto n = (int)_u.size();
  auto current_u = _u;
  auto current_v = _v;
  auto next_u    = vector<double>((size_t)n, 0.0);
  auto next_v    = vector<double>((size_t)n, 0.0);
  auto rU        = vector<double>((size_t)n, 0.0);
  auto rV        = vector<double>((size_t)n, 0.0);
  auto mR        = vector<double>((size_t)n, 0.0);

  const auto dt   = params.dt;
  const auto du   = params.du;
  const auto dv   = params.dv;
  const auto feed = params.feed;
  const auto kill = params.kill;

  for (auto step = 0; step < steps; step++) {
    // Explicit reaction with the old state, then implicit diffusion. All
    // intermediates are checked before any state is published.
    for (auto i = 0; i < n; i++) {
      auto ui = current_u[(size_t)i];
      auto vi = current_v[(size_t)i];
      auto uvv = ui * vi * vi;
      auto ru  = ui + dt * (-uvv + feed * (1.0 - ui));
      auto rv  = vi + dt * (uvv - (feed + kill) * vi);
      if (!std::isfinite(ru) || !std::isfinite(rv))
        throw std::runtime_error{"non-finite reaction value"};
      rU[(size_t)i] = ru;
      rV[(size_t)i] = rv;
    }
    for (auto i = 0; i < n; i++) {
      mR[(size_t)i] = _mass[(size_t)i] * rU[(size_t)i];
    }
    solve_implicit(dt * du, mR, current_u, next_u);
    for (auto i = 0; i < n; i++) {
      mR[(size_t)i] = _mass[(size_t)i] * rV[(size_t)i];
    }
    solve_implicit(dt * dv, mR, current_v, next_v);

    for (auto i = 0; i < n; i++) {
      if (!std::isfinite(next_u[(size_t)i]) ||
          !std::isfinite(next_v[(size_t)i]))
        throw std::runtime_error{"non-finite diffusion value"};
    }
    std::swap(current_u, next_u);
    std::swap(current_v, next_v);
  }

  // Publish the fully successful batch atomically.
  _u = std::move(current_u);
  _v = std::move(current_v);
}

}  // namespace yocto

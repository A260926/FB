//
// # Yocto/Reaction-Bake: Texture baking for surface reactions
//
// Implementation of the concentration and tangent-space normal bake. See
// `yocto_reaction_bake.h` for the interface contract.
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

#include "yocto_reaction_bake.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace yocto {

namespace {

struct dvec2 {
  double x = 0, y = 0;
};
inline dvec2 operator-(const dvec2& a, const dvec2& b) {
  return {a.x - b.x, a.y - b.y};
}
inline double cross2(const dvec2& a, const dvec2& b) {
  return a.x * b.y - a.y * b.x;
}
inline double signed_area(const dvec2& a, const dvec2& b, const dvec2& c) {
  return 0.5 * cross2(b - a, c - a);
}
inline bool is_finite(const vec3f& v) {
  return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

// Clip a convex subject polygon against a CCW clip triangle, returning the
// area of the intersection. Nearby shared edges produce a zero-area result.
double clipped_area(const std::array<dvec2, 3>& subject,
    const std::array<dvec2, 3>& clip) {
  auto polygon = std::vector<dvec2>(subject.begin(), subject.end());
  auto buffer  = std::vector<dvec2>{};
  const auto eps = 1e-12;
  for (auto e = 0; e < 3; e++) {
    auto a = clip[e];
    auto b = clip[(e + 1) % 3];
    buffer.clear();
    auto count = (int)polygon.size();
    for (auto i = 0; i < count; i++) {
      auto p = polygon[(size_t)i];
      auto q = polygon[(size_t)((i + 1) % count)];
      auto sp = cross2(b - a, p - a);
      auto sq = cross2(b - a, q - a);
      auto pin  = sp >= -eps;
      auto qin  = sq >= -eps;
      if (pin) buffer.push_back(p);
      if (pin != qin) {
        auto denom = sp - sq;
        if (std::isfinite(denom) && denom != 0) {
          auto t = sp / denom;
          buffer.push_back({p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t});
        }
      }
    }
    polygon.swap(buffer);
    if (polygon.size() < 3) return 0;
  }
  auto area = 0.0;
  auto count = (int)polygon.size();
  for (auto i = 1; i + 1 < count; i++) {
    area += signed_area(polygon[0], polygon[(size_t)i],
        polygon[(size_t)(i + 1)]);
  }
  return std::abs(area);
}

struct uv_triangle {
  std::array<dvec2, 3> p = {};
  dvec2                lo = {0, 0};
  dvec2                hi = {0, 0};
  double               area = 0;
};

uv_triangle make_uv_triangle(const vec2f& a, const vec2f& b, const vec2f& c) {
  auto tri = uv_triangle{};
  tri.p    = {dvec2{(double)a.x, (double)a.y}, dvec2{(double)b.x, (double)b.y},
      dvec2{(double)c.x, (double)c.y}};
  auto area = signed_area(tri.p[0], tri.p[1], tri.p[2]);
  if (area < 0) {
    std::swap(tri.p[1], tri.p[2]);
    area = -area;
  }
  tri.area = area;
  tri.lo   = {std::min({tri.p[0].x, tri.p[1].x, tri.p[2].x}),
      std::min({tri.p[0].y, tri.p[1].y, tri.p[2].y})};
  tri.hi   = {std::max({tri.p[0].x, tri.p[1].x, tri.p[2].x}),
      std::max({tri.p[0].y, tri.p[1].y, tri.p[2].y})};
  return tri;
}

// Reject any pair of distinct triangles whose UV images share positive area.
// Pairs that only touch along an edge or at a vertex are accepted.
void check_no_uv_overlap(const std::vector<uv_triangle>& triangles) {
  auto count = (int)triangles.size();
  for (auto i = 0; i < count; i++) {
    auto& a = triangles[(size_t)i];
    for (auto j = i + 1; j < count; j++) {
      auto& b = triangles[(size_t)j];
      const auto eps = 1e-12;
      if (a.hi.x < b.lo.x - eps || b.hi.x < a.lo.x - eps ||
          a.hi.y < b.lo.y - eps || b.hi.y < a.lo.y - eps)
        continue;
      auto overlap = clipped_area(a.p, b.p);
      auto tol     = 1e-10 * std::min(a.area, b.area);
      if (overlap > tol)
        throw std::invalid_argument{"overlapping UV triangles"};
    }
  }
}

// Replicates `triangle_tangents_fromuv` from Yocto's geometry library using the
// same float arithmetic, so the baked encoding matches `eval_normalmap`.
pair<vec3f, vec3f> corner_tangents(const vec3f& p0, const vec3f& p1,
    const vec3f& p2, const vec2f& uv0, const vec2f& uv1, const vec2f& uv2) {
  return triangle_tangents_fromuv(p0, p1, p2, uv0, uv1, uv2);
}

// Encode a world normal into the tangent-space normal texture value that
// `eval_normalmap` decodes back to the same world direction. The solver of the
// encoding is the inverse of the decode frame built by `eval_normalmap`:
//   world = normalize(x_hat * m.x + y_hat * my + z * m.z),
//   x_hat = orthonormalize(tu, z), y_hat = normalize(cross(z, x_hat)),
//   m.y   = flip_v ? a.y : -a.y,  flip_v = dot(y_hat, tv) < 0,
// where m = -1 + 2 * texel. Since the frame is orthonormal the encode is a
// plain dot product.
vec3f encode_normal(const vec3f& world, const vec3f& face_normal,
    const vec3f& tangent_u, const vec3f& tangent_v) {
  auto frame_z = face_normal;
  auto frame_x = orthonormalize(tangent_u, frame_z);
  auto frame_y = normalize(cross(frame_z, frame_x));
  auto flip_v  = dot(frame_y, tangent_v) < 0;

  auto a = (double)dot(world, frame_x);
  auto b = (double)dot(world, frame_y);
  auto c = (double)dot(world, frame_z);
  auto my = flip_v ? b : -b;

  return vec3f{(float)((1 + a) * 0.5), (float)((1 + my) * 0.5),
      (float)((1 + c) * 0.5)};
}

}  // namespace

reaction_textures bake_reaction(
    const reaction_surface& surface, int width, int height,
    double height_scale) {
  if (width <= 0 || height <= 0)
    throw std::invalid_argument{"invalid texture size"};
  if (!std::isfinite(height_scale))
    throw std::invalid_argument{"invalid height scale"};

  auto& positions  = surface.positions();
  auto& triangles  = surface.triangles();
  auto& texcoords  = surface.texcoords();
  auto& tri_uvs    = surface.triangles_texcoords();
  auto& gradients  = surface.triangle_gradients();
  auto& u          = surface.u();
  auto& v          = surface.v();

  auto face_count = (int)triangles.size();

  // Validate the UV layout before producing any output.
  auto uvs = std::vector<uv_triangle>((size_t)face_count);
  for (auto f = 0; f < face_count; f++) {
    auto uv = tri_uvs[(size_t)f];
    uvs[(size_t)f] = make_uv_triangle(
        texcoords[(size_t)uv.x], texcoords[(size_t)uv.y],
        texcoords[(size_t)uv.z]);
  }
  check_no_uv_overlap(uvs);

  auto result = reaction_textures{};
  result.concentration.width   = width;
  result.concentration.height  = height;
  result.concentration.linear  = true;
  result.concentration.nearest = true;
  result.concentration.clamp   = true;
  result.concentration.pixelsf.assign(
      (size_t)width * (size_t)height, vec4f{0, 0, 0, 0});
  result.normal = result.concentration;

  // Per-face constant normals from the concentration gradient.
  auto face_normals = std::vector<vec4f>((size_t)face_count);
  auto face_frames  = std::vector<vec3f>((size_t)face_count);
  for (auto f = 0; f < face_count; f++) {
    auto t   = triangles[(size_t)f];
    auto& p0 = positions[(size_t)t.x];
    auto& p1 = positions[(size_t)t.y];
    auto& p2 = positions[(size_t)t.z];

    auto face_normal = triangle_normal(p0, p1, p2);

    auto g = vec3f{0, 0, 0};
    for (auto i = 0; i < 3; i++) {
      auto vid = i == 0 ? t.x : (i == 1 ? t.y : t.z);
      auto gx   = gradients[(size_t)f * 9 + i * 3 + 0];
      auto gy   = gradients[(size_t)f * 9 + i * 3 + 1];
      auto gz   = gradients[(size_t)f * 9 + i * 3 + 2];
      g += (float)v[(size_t)vid] * vec3f{(float)gx, (float)gy, (float)gz};
    }

    auto bumpy = normalize(face_normal - (float)height_scale * g);
    if (!is_finite(bumpy)) throw std::runtime_error{"invalid normal"};

    auto uv  = tri_uvs[(size_t)f];
    auto [tu, tv] = corner_tangents(p0, p1, p2,
        texcoords[(size_t)uv.x], texcoords[(size_t)uv.y],
        texcoords[(size_t)uv.z]);
    auto encoded = encode_normal(bumpy, face_normal, tu, tv);
    if (!is_finite(encoded)) throw std::runtime_error{"invalid normal"};
    face_normals[(size_t)f] = vec4f{encoded.x, encoded.y, encoded.z, 1};
    face_frames[(size_t)f]  = bumpy;
  }

  // Rasterize in ascending face order so that a pixel lying exactly on a
  // shared edge or vertex is claimed by the lowest original face index.
  const auto bary_eps = 1e-9;
  for (auto f = 0; f < face_count; f++) {
    auto t   = triangles[(size_t)f];
    auto uv  = tri_uvs[(size_t)f];
    auto& a  = texcoords[(size_t)uv.x];
    auto& b  = texcoords[(size_t)uv.y];
    auto& c  = texcoords[(size_t)uv.z];

    auto p0 = dvec2{(double)a.x, (double)a.y};
    auto p1 = dvec2{(double)b.x, (double)b.y};
    auto p2 = dvec2{(double)c.x, (double)c.y};
    auto area = signed_area(p0, p1, p2);
    if (area == 0) continue;  // construction guarantees this does not happen

    auto minx = std::min({p0.x, p1.x, p2.x});
    auto maxx = std::max({p0.x, p1.x, p2.x});
    auto miny = std::min({p0.y, p1.y, p2.y});
    auto maxy = std::max({p0.y, p1.y, p2.y});

    auto x0 = std::max(0, (int)std::floor(minx * width - 0.5) - 1);
    auto x1 = std::min(width - 1, (int)std::ceil(maxx * width - 0.5) + 1);
    auto y0 = std::max(0, (int)std::floor(miny * height - 0.5) - 1);
    auto y1 = std::min(height - 1, (int)std::ceil(maxy * height - 0.5) + 1);

    auto u0 = u[(size_t)t.x], u1 = u[(size_t)t.y], u2 = u[(size_t)t.z];

    for (auto y = y0; y <= y1; y++) {
      for (auto x = x0; x <= x1; x++) {
        auto index = (size_t)y * (size_t)width + (size_t)x;
        if (result.concentration.pixelsf[index].w != 0) continue;

        auto px = (double)(x + 0.5) / width;
        auto py = (double)(y + 0.5) / height;
        auto q  = dvec2{px, py};

        // Barycentric coordinates of q with respect to the UV triangle.
        auto w0 = signed_area(p1, p2, q) / area;
        auto w1 = signed_area(p2, p0, q) / area;
        auto w2 = 1.0 - w0 - w1;
        if (w0 < -bary_eps || w1 < -bary_eps) continue;
        if (w2 < -bary_eps) continue;

        // Clamp small negative barycentrics from the tolerance.
        w0 = std::max(w0, 0.0);
        w1 = std::max(w1, 0.0);
        w2 = std::max(w2, 0.0);
        auto wsum = w0 + w1 + w2;
        if (!(wsum > 0)) continue;
        w0 /= wsum;
        w1 /= wsum;
        w2 /= wsum;

        auto concentration = w0 * u0 + w1 * u1 + w2 * u2;
        if (!std::isfinite(concentration))
          throw std::runtime_error{"invalid concentration"};
        result.concentration.pixelsf[index] = vec4f{(float)concentration,
            (float)concentration, (float)concentration, 1};
        result.normal.pixelsf[index] = face_normals[(size_t)f];
      }
    }
  }

  return result;
}

}  // namespace yocto

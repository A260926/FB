//
// # Reaction texture example
//
// Builds a folded surface with a UV seam, runs a short Gray-Scott simulation
// on the shared geometry, bakes a linear concentration texture in UV space and
// writes a P3 PPM preview of the pattern.
//
// Usage: reaction_texture <output.ppm>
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
#include "yocto_reaction_bake.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace yocto;

namespace {

// A wavy grid whose UV layout uses two islands: the left half is mapped to the
// left part of the unit square and the right half is mirrored into the right
// part. The seam runs along the middle column of the surface.
reaction_mesh make_folded_surface(int nx, int ny) {
  auto mesh = reaction_mesh{};
  auto& positions = mesh.positions;
  auto& texcoords = mesh.texcoords;

  for (auto j = 0; j <= ny; j++) {
    for (auto i = 0; i <= nx; i++) {
      auto x = (float)i / (float)nx;
      auto y = (float)j / (float)ny;
      auto z = 0.30f * std::sin(4.0f * x) * std::cos(3.0f * y) +
               0.08f * std::sin(10.0f * x + 5.0f * y);
      positions.push_back({x - 0.5f, y - 0.5f, z});
    }
  }

  // Per-corner UVs with a seam at the middle column. Columns on the left of
  // the seam map onto the left island u in [0.02, 0.415]; columns on the right
  // map mirrored onto the right island u in [0.585, 0.98]. The middle column
  // gets two different UVs, one per side, which is exactly the seam. Both
  // islands share v in [0.02, 0.98].
  auto half = nx / 2;
  auto corner_uv = [&](int i, int j, bool right_side) {
    auto fy = (float)j / (float)ny;
    if (!right_side) {
      auto s = (float)i / (float)half;
      return vec2f{0.02f + 0.395f * s, 0.02f + 0.96f * fy};
    } else {
      auto s = (float)(i - half) / (float)half;
      return vec2f{0.98f - 0.395f * s, 0.02f + 0.96f * fy};
    }
  };

  auto index = [&](int i, int j) { return j * (nx + 1) + i; };
  for (auto j = 0; j < ny; j++) {
    for (auto i = 0; i < nx; i++) {
      auto a = index(i, j);
      auto b = index(i + 1, j);
      auto c = index(i, j + 1);
      auto d = index(i + 1, j + 1);
      auto right_side = i >= half;
      auto tris = std::array<std::array<int, 3>, 2>{{{a, b, c}, {b, d, c}}};
      for (auto& tri : tris) {
        auto ou = (int)texcoords.size();
        for (auto k = 0; k < 3; k++) {
          auto vi = tri[(size_t)k];
          texcoords.push_back(
              corner_uv(vi % (nx + 1), vi / (nx + 1), right_side));
        }
        mesh.triangles.push_back({tri[0], tri[1], tri[2]});
        mesh.triangles_texcoords.push_back({ou, ou + 1, ou + 2});
      }
    }
  }
  return mesh;
}

// Write an 8-bit P3 PPM. Concentration is linear data, so the preview maps it
// through a simple sRGB-like encoding only for display.
void write_ppm(const std::string& path, const texture_data& texture) {
  auto to_preview = [](float value) {
    auto v = std::sqrt(std::max(value, 0.0f));  // rough gamma 2.0
    return (int)std::lround(std::min(1.0f, std::max(0.0f, v)) * 255.0f);
  };

  auto out = std::ofstream{path};
  if (!out) throw std::runtime_error{"cannot open output file"};
  out << "P3\n" << texture.width << " " << texture.height << "\n255\n";
  for (auto y = 0; y < texture.height; y++) {
    for (auto x = 0; x < texture.width; x++) {
      auto& pixel = texture.pixelsf[(size_t)y * (size_t)texture.width +
                                    (size_t)x];
      auto r = 0, g = 0, b = 0;
      if (pixel.w > 0) {
        // map concentration [0,1] to a blue-to-red ramp
        auto t = std::min(1.0f, std::max(0.0f, pixel.x));
        r      = to_preview(t);
        g      = to_preview(0.35f * t + 0.1f * (1 - t));
        b      = to_preview(1.0f - t);
      }
      out << r << " " << g << " " << b;
      out << ((x + 1 == texture.width) ? "\n" : " ");
    }
  }
  if (!out) throw std::runtime_error{"cannot write output file"};
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    std::fprintf(stderr, "usage: %s <output.ppm>\n",
        argc > 0 ? argv[0] : "reaction_texture");
    return 1;
  }

  try {
    auto mesh = make_folded_surface(48, 32);
    auto n    = (int)mesh.positions.size();

    // A few seeded blobs so the reaction produces a visible pattern quickly.
    auto u = std::vector<double>((size_t)n, 1.0);
    auto v = std::vector<double>((size_t)n, 0.0);
    for (auto i = 0; i < n; i++) {
      auto& p = mesh.positions[(size_t)i];
      auto  blob = std::exp(-60.0 * (p.x * p.x + p.y * p.y)) +
                  0.7 * std::exp(-70.0 * ((p.x - 0.3) * (p.x - 0.3) +
                                             (p.y + 0.2) * (p.y + 0.2)));
      if (blob > 0.1) {
        v[(size_t)i] = std::min(0.9, blob);
        u[(size_t)i] = 0.5;
      }
    }

    auto params = reaction_params{};
    params.dt   = 0.16;
    params.feed = 0.037;
    params.kill = 0.060;

    auto surface = reaction_surface(mesh, u, v);
    surface.advance(params, 400);

    auto textures = bake_reaction(surface, 512, 512, 0.5);
    write_ppm(argv[1], textures.concentration);

    std::printf(
        "reaction_texture: vertices=%d steps=400 size=%dx%d\n", n,
        textures.concentration.width, textures.concentration.height);
    return 0;

  } catch (const std::exception& e) {
    std::fprintf(stderr, "reaction_texture: %s\n", e.what());
    return 2;
  }
}

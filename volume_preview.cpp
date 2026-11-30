// Adaptive leaf medium and camera preview built on the six-direction
// transport field. The scene functions (FBM, signed distance, fire palette)
// are shared with the original surface renderer through fire_media.hpp.
#include "preview_bridge.hpp"
#include "task_support/transport.hpp"
#include "fire_media.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace transport {
namespace {

constexpr unsigned kPreviewMaxLevel = 5;
constexpr unsigned kPreviewMinLevel = 2;  // at least two levels of refinement

struct Sample {
  int mode;  // 0 vacuum, 1 scattering halo, 2 emission
  double extinction;
  RGB emission;
};

// The noise-shaped implicit explosion defines the emitting region; a
// scattering halo extends around it. sd is the same signed distance used by
// the surface renderer.
Sample classify(const Vec3f& p, double albedo) {
  // Reuse the same implicit explosion surface the original renderer traces.
  double sd = signed_distance(p);
  double r = std::sqrt(double(p.x) * p.x + double(p.y) * p.y + double(p.z) * p.z);
  Sample s;
  if (sd < 0.0) {
    double level = std::max(0.f, std::min(1.f, float((-.2 + (sphere_radius - r)) * 2.0)));
    Vec3f c = palette_fire(level);
    s.mode = 2;
    s.extinction = 0.9;
    s.emission = RGB{std::max(0.0, double(c.x)) * 1.6,
                     std::max(0.0, double(c.y)) * 1.6,
                     std::max(0.0, double(c.z)) * 1.6};
  } else if (sd < 1.35) {
    // Scattering halo: cold, unlit, extends well around the fireball.
    s.mode = 1;
    s.extinction = 0.22;
    s.emission = RGB{0.0, 0.0, 0.0};
  } else {
    s.mode = 0;
    s.extinction = 0.0;
    s.emission = RGB{0.0, 0.0, 0.0};
  }
  (void)albedo;
  return s;
}

struct Builder {
  Vec3 origin;
  double side;
  double albedo;
  std::vector<Cell> cells;

  Vec3f centerOf(unsigned x, unsigned y, unsigned z, double h) const {
    return Vec3f(float(origin[0] + (x + 0.5) * h),
                 float(origin[1] + (y + 0.5) * h),
                 float(origin[2] + (z + 0.5) * h));
  }

  bool sameMode(unsigned x, unsigned y, unsigned z, unsigned level) const {
    double h = std::ldexp(side, -int(level));
    Vec3f c = centerOf(x, y, z, h);
    Sample base = classify(c, albedo);
    for (int corner = 0; corner < 8; ++corner) {
      Vec3f p(float(origin[0] + (x + (corner & 1)) * h),
              float(origin[1] + (y + ((corner >> 1) & 1)) * h),
              float(origin[2] + (z + ((corner >> 2) & 1)) * h));
      if (classify(p, albedo).mode != base.mode) return false;
    }
    return true;
  }

  void recurse(unsigned x, unsigned y, unsigned z, unsigned level) {
    bool split = false;
    if (level < kPreviewMinLevel) {
      split = true;
    } else if (level < kPreviewMaxLevel) {
      double h = std::ldexp(side, -int(level));
      if (!sameMode(x, y, z, level)) {
        split = true;
      } else if (classify(centerOf(x, y, z, h), albedo).mode != 0) {
        // Refine active regions further so the noise shape is resolved.
        split = true;
      }
    }
    if (!split) {
      double h = std::ldexp(side, -int(level));
      Vec3f c = centerOf(x, y, z, h);
      Sample s = classify(c, albedo);
      Cell cell;
      cell.level = level;
      cell.x = x;
      cell.y = y;
      cell.z = z;
      cell.extinction = s.extinction;
      cell.albedo = s.mode == 0 ? 0.0 : albedo;
      cell.emission = s.emission;
      cells.push_back(cell);
      return;
    }
    for (unsigned dz = 0; dz < 2; ++dz)
      for (unsigned dy = 0; dy < 2; ++dy)
        for (unsigned dx = 0; dx < 2; ++dx)
          recurse(x * 2 + dx, y * 2 + dy, z * 2 + dz, level + 1);
  }
};

std::vector<Cell> buildCells(Vec3 origin, double side, double albedo) {
  Builder b;
  b.origin = origin;
  b.side = side;
  b.albedo = albedo;
  b.recurse(0, 0, 0, 0);
  return b.cells;
}

inline double clamp01(double v) { return std::max(0.0, std::min(1.0, v)); }

}  // namespace

void write_transport_preview(const std::string& path, double albedo) {
  if (!std::isfinite(albedo) || albedo < 0.0 || albedo > 1.0)
    throw std::invalid_argument("transport: invalid preview albedo");

  const double side = 3.6;
  Vec3 origin{-1.8, -1.8, -1.8};
  std::vector<Cell> cells = buildCells(origin, side, albedo);
  if (cells.empty()) throw std::runtime_error("transport: empty preview medium");

  Medium medium(origin, side, cells);

  Boundary boundary;
  // Dim ambient illumination from the six root faces; only multiple
  // scattering makes it visible, which is exactly what separates the
  // albedo=0 and albedo=0.85 previews.
  const RGB ambient{0.30, 0.34, 0.40};
  for (int d = 0; d < 6; ++d) boundary[d] = ambient;

  Options options;
  options.tolerance = 1e-7;
  options.max_applications = 8000;
  Field field = medium.solve(boundary, options);

  const int width = 320;
  const int height = 240;
  const double fov = M_PI / 3.0;
  const Vec3 camera{0.0, 0.0, 3.0};
  const RGB background{0.2, 0.7, 0.8};  // same background as the surface renderer

  std::vector<unsigned char> pixels(size_t(width) * height * 3);
  for (int j = 0; j < height; ++j) {
    for (int i = 0; i < width; ++i) {
      Vec3 dir;
      dir[0] = (i + 0.5) - width / 2.0;
      dir[1] = -(j + 0.5) + height / 2.0;
      dir[2] = -height / (2.0 * std::tan(fov / 2.0));
      double len = std::sqrt(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
      for (int c = 0; c < 3; ++c) dir[c] /= len;

      Ray ray{camera, dir, 0.0, 1e9};
      TraceStats stats;
      RGB rad = field.integrate(ray, background, &stats);

      size_t base = (size_t(j) * width + i) * 3;
      for (int c = 0; c < 3; ++c) {
        double v = std::isfinite(rad[c]) ? rad[c] : 0.0;
        double tone = 1.0 - std::exp(-std::max(0.0, v));  // display tone map
        pixels[base + c] = static_cast<unsigned char>(
            std::max(0, std::min(255, int(255.0 * clamp01(tone) + 0.5))));
      }
    }
  }

  std::ofstream ofs(path, std::ios::binary);
  if (!ofs) throw std::runtime_error("transport: cannot open preview output");
  ofs << "P6\n" << width << " " << height << "\n255\n";
  ofs.write(reinterpret_cast<const char*>(pixels.data()),
            std::streamsize(pixels.size()));
  if (!ofs) throw std::runtime_error("transport: failed to write preview output");
}

namespace {
// Register the preview entry point at static-initialization time. The pointer
// itself is the inline variable from preview_bridge.hpp, so a build that links
// only tinykaboom.cpp simply leaves it null.
struct PreviewRegistration {
  PreviewRegistration() { write_transport_preview_ptr = &write_transport_preview; }
};
const PreviewRegistration kPreviewRegistration;
}  // namespace

}  // namespace transport

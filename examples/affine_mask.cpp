// affine_mask.cpp - demonstrates the transformed (affine / fractional) BLContext::fill_mask support.
//
// The A8 mask is generated entirely in code (no image files, no Python): a soft star/disc mask is
// rasterized into a BLImage of format BL_FORMAT_A8, then placed with a fractional origin and a
// rotation + non-uniform scale through the context's final transform. A gradient brush (with its
// own transform) fills the mask, and the resulting PRGB32 canvas is written as a binary PPM (P6).
//
// Build against the static no-JIT library produced by task_support/build.sh:
//
//   c++ -std=c++17 -O2 -DBL_STATIC -I. \
//       examples/affine_mask.cpp <build-dir>/lib/libblend2d.a -lpthread \
//       -o affine_mask
//   ./affine_mask affine_mask.ppm
//
// The output PPM can be opened by most image viewers (or converted with any PNM tool).

#include <blend2d/blend2d.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

namespace {

constexpr int kCanvasW = 256;
constexpr int kCanvasH = 256;
constexpr int kMaskW = 128;
constexpr int kMaskH = 128;

// Creates an A8 image and fills every pixel with `fn(x, y)` coverage.
BLImage makeA8Mask(int w, int h, const std::function<uint8_t(int, int)>& fn) {
  BLImage mask(w, h, BL_FORMAT_A8);
  BLImageData md{};
  if (mask.make_mutable(&md) != BL_SUCCESS)
    return BLImage();
  auto* pixels = static_cast<uint8_t*>(md.pixel_data);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x)
      pixels[size_t(y) * md.stride + x] = fn(x, y);
  return mask;
}

// Generates an A8 mask containing a soft five-point star over a radial glow. Pixel values are
// coverage in [0,255]; the mask is a normal A8 BLImage so it can also carry a mask_area
// selection when passed to fill_mask().
BLImage generate_star_mask() {
  BLImage mask(kMaskW, kMaskH, BL_FORMAT_A8);
  BLImageData md{};
  if (mask.make_mutable(&md) != BL_SUCCESS)
    return BLImage();

  uint8_t* pixels = static_cast<uint8_t*>(md.pixel_data);
  const int stride = int(md.stride);
  const double cx = kMaskW * 0.5;
  const double cy = kMaskH * 0.5;
  const double outerR = 52.0;
  const double innerR = 22.0;

  // Star polygon vertices (five outer / five inner points), in mask pixel coordinates.
  double starX[10], starY[10];
  for (int k = 0; k < 10; ++k) {
    const double radius = (k % 2 == 0) ? outerR : innerR;
    const double angle = -0.5 * 3.14159265358979323846 + k * 3.14159265358979323846 / 5.0;
    starX[k] = cx + radius * std::cos(angle);
    starY[k] = cy + radius * std::sin(angle);
  }

  auto point_in_star = [&](double x, double y) -> bool {
    bool inside = false;
    for (int i = 0, j = 9; i < 10; j = i++) {
      const double xi = starX[i], yi = starY[i];
      const double xj = starX[j], yj = starY[j];
      const bool intersect = ((yi > y) != (yj > y)) &&
                             (x < (xj - xi) * (y - yi) / (yj - yi + 1e-12) + xi);
      if (intersect)
        inside = !inside;
    }
    return inside;
  };

  for (int y = 0; y < kMaskH; ++y) {
    for (int x = 0; x < kMaskW; ++x) {
      const double px = x + 0.5;  // source pixel center
      const double py = y + 0.5;
      const double dist = std::hypot(px - cx, py - cy);

      // Soft radial glow outside the star.
      double glow = 0.0;
      if (dist < outerR + 18.0) {
        double t = 1.0 - (dist - outerR) / 18.0;
        glow = 90.0 * std::max(0.0, std::min(1.0, t));
      }

      // Crisp-ish star body with a one-pixel soft edge.
      double star = 0.0;
      if (point_in_star(px, py)) {
        star = 235.0;
      } else {
        // Distance to the nearest star edge gives a small anti-aliased fringe.
        double best = 1e9;
        for (int k = 0; k < 10; ++k) {
          const double ax = starX[k], ay = starY[k];
          const double bx = starX[(k + 1) % 10], by = starY[(k + 1) % 10];
          const double vx = bx - ax, vy = by - ay;
          const double len2 = vx * vx + vy * vy + 1e-12;
          double t = ((px - ax) * vx + (py - ay) * vy) / len2;
          t = std::max(0.0, std::min(1.0, t));
          const double qx = ax + t * vx, qy = ay + t * vy;
          best = std::min(best, std::hypot(px - qx, py - qy));
        }
        if (best < 1.0)
          star = 235.0 * (1.0 - best);
      }

      const double coverage = std::max(star, glow);
      pixels[size_t(y) * stride + x] =
          static_cast<uint8_t>(std::max(0.0, std::min(255.0, std::round(coverage))));
    }
  }
  return mask;
}

// Reads the PRGB32 canvas and writes a P6 PPM file. The scene is composited over an opaque
// background, so every pixel is opaque; the unpremultiply path is kept for correctness anyway.
bool write_ppm(const BLImage& image, const std::string& path) {
  BLImageData d{};
  if (image.get_data(&d) != BL_SUCCESS) {
    std::fprintf(stderr, "affine_mask: cannot read image pixels\n");
    return false;
  }
  const int w = d.size.w;
  const int h = d.size.h;
  const auto* base = static_cast<const uint8_t*>(d.pixel_data);

  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out) {
    std::fprintf(stderr, "affine_mask: cannot open '%s' for writing\n", path.c_str());
    return false;
  }
  out << "P6\n" << w << ' ' << h << "\n255\n";

  std::vector<uint8_t> rgb(size_t(w) * 3);
  for (int y = 0; y < h; ++y) {
    const auto* row = reinterpret_cast<const uint32_t*>(base + intptr_t(y) * d.stride);
    for (int x = 0; x < w; ++x) {
      const uint32_t px = row[x];
      const uint8_t a = uint8_t((px >> 24) & 0xFFu);
      const uint8_t pr = uint8_t((px >> 16) & 0xFFu);
      const uint8_t pg = uint8_t((px >> 8) & 0xFFu);
      const uint8_t pb = uint8_t(px & 0xFFu);
      uint8_t r = pr, g = pg, b = pb;
      if (a != 0 && a != 255) {
        r = uint8_t(std::min(255, int(pr) * 255 / int(a)));
        g = uint8_t(std::min(255, int(pg) * 255 / int(a)));
        b = uint8_t(std::min(255, int(pb) * 255 / int(a)));
      }
      rgb[size_t(x) * 3 + 0] = r;
      rgb[size_t(x) * 3 + 1] = g;
      rgb[size_t(x) * 3 + 2] = b;
    }
    out.write(reinterpret_cast<const char*>(rgb.data()), std::streamsize(rgb.size()));
  }
  out.close();
  return bool(out);
}

}  // namespace

int main(int argc, char** argv) {
  const std::string outPath = (argc >= 2) ? std::string(argv[1]) : std::string("affine_mask.ppm");

  BLImage canvas(kCanvasW, kCanvasH, BL_FORMAT_PRGB32);
  BLImage mask = generate_star_mask();
  if (!mask) {
    std::fprintf(stderr, "affine_mask: failed to generate A8 mask\n");
    return 1;
  }

  BLContext ctx(canvas);

  // Opaque backdrop so the PPM has no alpha channel ambiguity.
  ctx.set_comp_op(BL_COMP_OP_SRC_OVER);
  ctx.fill_all(BLRgba32(0xFF10182E));

  // The mask follows the context's full final transform. Build an explicit rotation + uniform
  // scale about the canvas center (the matrix field order matches BLMatrix2D), and choose the
  // origin so the 128x128 selection's center (64,64) lands on the canvas center.
  const double theta = 0.42;
  const double scale = 0.9;
  const double cs = std::cos(theta), sn = std::sin(theta);
  const double ccx = kCanvasW * 0.5, ccy = kCanvasH * 0.5;
  BLMatrix2D maskTransform(
      scale * cs,  scale * sn,
      -scale * sn, scale * cs,
      ccx - (scale * cs * ccx + -scale * sn * ccy),
      ccy - (scale * sn * ccx +  scale * cs * ccy));
  if (ctx.set_transform(maskTransform) != BL_SUCCESS) {
    std::fprintf(stderr, "affine_mask: set_transform failed\n");
    return 1;
  }

  // The brush is a gradient with its OWN matrix, independent of the mask placement above.
  BLGradient gradient(BLLinearGradientValues(0.0, 0.0, 180.0, 120.0), BL_EXTEND_MODE_PAD);
  gradient.add_stop(0.0, BLRgba32(0xFFFF5A3C));  // warm orange
  gradient.add_stop(0.5, BLRgba32(0xFFFFD23F));  // gold
  gradient.add_stop(1.0, BLRgba32(0xFF3FA9FF));  // cool blue
  gradient.set_transform(BLMatrix2D(1.0, 0.12, -0.18, 1.0, 20.0, 24.0));
  ctx.set_fill_style(gradient);

  // Map the selection's top-left corner to origin (64,64); together with the transform above the
  // mask center stays at the canvas center while the affine transform rotates/scales it.
  const BLPoint origin(64.0, 64.0);
  BLResult result = ctx.fill_mask(origin, mask, BLRectI(0, 0, kMaskW, kMaskH));
  if (result != BL_SUCCESS) {
    std::fprintf(stderr, "affine_mask: fill_mask failed with BLResult=%u\n", unsigned(result));
    return 1;
  }

  // A second, smaller solid disc mask in the top-left corner demonstrates another transform.
  BLImage badge = makeA8Mask(40, 40, [](int x, int y) -> uint8_t {
    const double d = std::hypot(x + 0.5 - 20.0, y + 0.5 - 20.0);
    return static_cast<uint8_t>(255.0 * std::max(0.0, std::min(1.0, 1.0 - d / 20.0)));
  });
  ctx.set_transform(BLMatrix2D::make_translation(26.0, 28.0));
  ctx.set_fill_style(BLRgba32(0xFF7CFFB2));
  if (ctx.fill_mask(BLPoint(0.0, 0.0), badge) != BL_SUCCESS) {
    std::fprintf(stderr, "affine_mask: badge fill_mask failed\n");
    return 1;
  }

  if (ctx.flush(BL_CONTEXT_FLUSH_SYNC) != BL_SUCCESS) {
    std::fprintf(stderr, "affine_mask: flush failed\n");
    return 1;
  }
  if (ctx.end() != BL_SUCCESS) {
    std::fprintf(stderr, "affine_mask: context end failed\n");
    return 1;
  }

  if (!write_ppm(canvas, outPath))
    return 1;

  std::printf("affine_mask: wrote %dx%d PPM to %s\n", kCanvasW, kCanvasH, outPath.c_str());
  return 0;
}

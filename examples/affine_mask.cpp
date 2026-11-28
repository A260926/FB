// Affine A8 mask rendering example.
//
// This program generates an A8 mask entirely in code, then renders it through an arbitrary affine transformation
// (fractional translation + rotation) using BLContext::fill_mask(). The result is written as a binary PPM (P6) image,
// so no image resources or downloads are required.
//
// Build (static, no-JIT Blend2D, matching task_support/build.sh):
//
//   c++ -std=c++17 -O1 -DBL_STATIC -I. examples/affine_mask.cpp build/libblend2d.a -lpthread -o affine_mask
//   ./affine_mask affine_mask.ppm
//
// The mask follows the rules implemented by the raster engine:
//   - the selection rectangle's top-left corner is placed at the fill origin;
//   - mask pixel centers are at (i + 0.5, j + 0.5) and coverage is bilinearly interpolated;
//   - taps outside the selection contribute zero (transparent boundary, no edge clamping).

#include <blend2d/blend2d.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

static int write_ppm(const char* path, const BLImage& image) {
  BLImageData d{};
  if (image.get_data(&d) != BL_SUCCESS)
    return 1;

  std::FILE* f = std::fopen(path, "wb");
  if (!f)
    return 1;

  std::fprintf(f, "P6\n%d %d\n255\n", d.size.w, d.size.h);
  for (int y = 0; y < d.size.h; y++) {
    const uint8_t* row = static_cast<const uint8_t*>(d.pixel_data) + intptr_t(y) * d.stride;
    for (int x = 0; x < d.size.w; x++) {
      // Blend2D stores 0xAARRGGBB in native byte order; PPM needs plain RGB. Composite onto a white page so the
      // premultiplied alpha is visible when viewed without an alpha channel.
      uint32_t argb = reinterpret_cast<const uint32_t*>(row)[x];
      uint32_t a = (argb >> 24) & 0xFFu;
      uint32_t r = (argb >> 16) & 0xFFu;
      uint32_t g = (argb >> 8) & 0xFFu;
      uint32_t b = argb & 0xFFu;
      auto over_white = [](uint32_t c, uint32_t alpha) {
        return uint8_t(c + ((255u - alpha) * (255u - c)) / 255u);
      };
      uint8_t rgb[3] = { over_white(r, a), over_white(g, a), over_white(b, a) };
      std::fwrite(rgb, 1, 3, f);
    }
  }
  std::fclose(f);
  return 0;
}

int main(int argc, char** argv) {
  const char* out_path = argc > 1 ? argv[1] : "affine_mask.ppm";
  const int W = 128;
  const int H = 128;
  const int MW = 48;
  const int MH = 48;

  // Generate a soft radial A8 mask: full coverage in the center fading to a transparent boundary.
  BLImage mask(MW, MH, BL_FORMAT_A8);
  {
    BLImageData md{};
    if (mask.make_mutable(&md) != BL_SUCCESS)
      return 1;

    const double cx = (MW - 1) / 2.0;
    const double cy = (MH - 1) / 2.0;
    const double radius = MW / 2.0;
    for (int y = 0; y < MH; y++) {
      uint8_t* row = static_cast<uint8_t*>(md.pixel_data) + intptr_t(y) * md.stride;
      for (int x = 0; x < MW; x++) {
        double dx = double(x) - cx;
        double dy = double(y) - cy;
        double dist = (dx * dx + dy * dy) / (radius * radius);
        double cov = dist >= 1.0 ? 0.0 : 1.0 - dist;
        row[x] = uint8_t(cov * 255.0 + 0.5);
      }
    }
  }

  BLImage canvas(W, H, BL_FORMAT_PRGB32);
  BLContext ctx(canvas);

  // Paint an opaque gray page first so the result is easy to inspect.
  ctx.set_comp_op(BL_COMP_OP_SRC_COPY);
  ctx.fill_all(BLRgba32(0xFF202830));

  // Rotate around the canvas center and place the mask with a fractional origin, exercising the bilinear path.
  ctx.set_comp_op(BL_COMP_OP_SRC_OVER);
  ctx.translate(W / 2.0, H / 2.0);
  ctx.rotate(0.6);
  ctx.set_fill_style(BLRgba32(0xFFE04050));
  BLResult result = ctx.fill_mask(BLPoint(-MW / 2.0 + 0.37, -MH / 2.0 - 0.61), mask);
  if (result != BL_SUCCESS) {
    std::fprintf(stderr, "fill_mask failed: %u\n", unsigned(result));
    return 1;
  }

  ctx.end();

  if (write_ppm(out_path, canvas) != 0) {
    std::fprintf(stderr, "failed to write %s\n", out_path);
    return 1;
  }

  std::printf("wrote %s (%dx%d PPM)\n", out_path, W, H);
  return 0;
}

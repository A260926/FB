// Affine A8 mask fill example.
//
// Generates a small A8 mask procedurally, selects a sub-region of it, and paints it through fill_mask with a
// fractional origin and a rotated/scaled context transform. The result is written as a binary PPM (P6) image.
//
// Build (no JIT, static Blend2D) and run:
//   c++ -std=c++17 -O1 -DBL_STATIC -I. examples/affine_mask.cpp libblend2d.a -lpthread -o affine_mask
//   ./affine_mask affine_mask.ppm

#include <blend2d/blend2d.h>

#include <cstdint>
#include <cstdio>
#include <cstring>

namespace {

constexpr int kCanvasW = 120;
constexpr int kCanvasH = 100;
constexpr int kMaskW = 9;
constexpr int kMaskH = 9;

// Builds a procedural A8 mask: a soft radial falloff with a bright center.
BLImage make_mask() {
  BLImage mask(kMaskW, kMaskH, BL_FORMAT_A8);
  BLImageData md{};
  mask.make_mutable(&md);

  const double cx = (kMaskW - 1) * 0.5;
  const double cy = (kMaskH - 1) * 0.5;
  for (int y = 0; y < kMaskH; y++) {
    uint8_t* row = static_cast<uint8_t*>(md.pixel_data) + y * md.stride;
    for (int x = 0; x < kMaskW; x++) {
      double dx = (x - cx) / cx;
      double dy = (y - cy) / cy;
      double r = dx * dx + dy * dy;
      double v = 255.0 * (1.0 - r);
      if (v < 0.0) v = 0.0;
      row[x] = uint8_t(v);
    }
  }
  return mask;
}

bool write_ppm(const char* path, const BLImage& img) {
  BLImageData d{};
  if (img.get_data(&d) != BL_SUCCESS)
    return false;

  std::FILE* f = std::fopen(path, "wb");
  if (!f)
    return false;

  std::fprintf(f, "P6\n%d %d\n255\n", d.size.w, d.size.h);
  for (int y = 0; y < d.size.h; y++) {
    const uint8_t* src = static_cast<const uint8_t*>(d.pixel_data) + y * d.stride;
    for (int x = 0; x < d.size.w; x++) {
      // Blend2D stores premultiplied ARGB; PPM wants un-premultiplied RGB.
      uint32_t p = reinterpret_cast<const uint32_t*>(src)[x];
      uint8_t a = uint8_t(p >> 24);
      uint8_t rgb[3];
      if (a == 0) {
        rgb[0] = rgb[1] = rgb[2] = 0;
      }
      else {
        rgb[0] = uint8_t((p >> 16) & 0xFF) * 255u / a;
        rgb[1] = uint8_t((p >> 8) & 0xFF) * 255u / a;
        rgb[2] = uint8_t(p & 0xFF) * 255u / a;
      }
      std::fwrite(rgb, 1, 3, f);
    }
  }
  std::fclose(f);
  return true;
}

} // namespace

int main(int argc, char** argv) {
  const char* out_path = argc > 1 ? argv[1] : "affine_mask.ppm";

  BLImage canvas(kCanvasW, kCanvasH, BL_FORMAT_PRGB32);
  BLContext ctx(canvas);

  // Opaque dark background so masked coverage is easy to see.
  ctx.set_comp_op(BL_COMP_OP_SRC_COPY);
  ctx.fill_all(BLRgba32(0xff101418));

  BLImage mask = make_mask();

  // Use only an inner selection of the mask; pixels just outside it are non-zero but must never be sampled.
  BLRectI mask_area(2, 2, 5, 5);

  // A brush with an asymmetric color so rotation is visible.
  ctx.set_comp_op(BL_COMP_OP_SRC_OVER);
  ctx.set_fill_style(BLRgba32(0xffe07020));

  // Fractional origin combined with rotation and non-uniform scale exercises the bilinear resampling path.
  BLMatrix2D transform;
  transform.reset();
  transform.rotate(0.6);
  transform.scale(1.4, 0.9);
  ctx.set_transform(transform);

  BLResult rc = ctx.fill_mask(BLPoint(20.5, 18.25), mask, mask_area);
  if (rc != BL_SUCCESS) {
    std::fprintf(stderr, "fill_mask failed: %u\n", rc);
    return 1;
  }

  // A second, reflected fill demonstrates negative-scale handling.
  BLMatrix2D reflected(-1.0, 0.0, 0.0, -1.0, 80.0, 70.0);
  ctx.set_transform(reflected);
  ctx.set_fill_style(BLRgba32(0xff30a0c0));
  rc = ctx.fill_mask(BLPoint(0, 0), mask, mask_area);
  if (rc != BL_SUCCESS) {
    std::fprintf(stderr, "reflected fill_mask failed: %u\n", rc);
    return 1;
  }

  ctx.flush(BL_CONTEXT_FLUSH_SYNC);
  ctx.end();

  if (!write_ppm(out_path, canvas)) {
    std::fprintf(stderr, "failed to write %s\n", out_path);
    return 1;
  }

  std::printf("wrote %s (%dx%d PPM)\n", out_path, kCanvasW, kCanvasH);
  return 0;
}

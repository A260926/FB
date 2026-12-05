// Task tests for the transformed (affine / fractional) fill_mask support.
//
// This file is built by task_support/build.sh together with task_support/main.cpp, which provides
// the registry runner. It must not define main().
//
// The assertions are split into four registered groups:
//   sampling      - independent inverse-matrix + bilinear reference for mask coverage
//   styles        - gradient / pattern coordinate separation and SRC_COPY / transparent source
//   deferred      - async queue ownership, copy-on-write and sync/async byte parity
//   compatibility - legacy integer mask bytes, invalid areas, clip/save/restore, row sentinels

#include "registry.hpp"

#include <blend2d/blend2d.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

namespace {

// ---------------------------------------------------------------------------
// Pixel / image helpers
// ---------------------------------------------------------------------------

struct PixImage {
  int w = 0;
  int h = 0;
  std::vector<uint32_t> px;  // ARGB-packed PRGB32 words (0xAARRGGBB)
};

PixImage grabPixels(const BLImage& img) noexcept {
  PixImage out;
  BLImageData d{};
  if (img.get_data(&d) != BL_SUCCESS)
    return out;
  out.w = d.size.w;
  out.h = d.size.h;
  out.px.resize(size_t(out.w) * size_t(out.h));
  const uint8_t* base = static_cast<const uint8_t*>(d.pixel_data);
  for (int y = 0; y < out.h; ++y) {
    std::memcpy(out.px.data() + size_t(y) * out.w,
                base + intptr_t(y) * d.stride,
                size_t(out.w) * sizeof(uint32_t));
  }
  return out;
}

uint32_t pixAt(const PixImage& p, int x, int y) noexcept {
  return p.px[size_t(y) * p.w + x];
}

int channel(uint32_t v, int shift) noexcept {
  return int((v >> shift) & 0xFFu);
}

BLImage makeA8Mask(int w, int h, const std::function<uint8_t(int, int)>& fn) {
  BLImage mask(w, h, BL_FORMAT_A8);
  BLImageData md{};
  if (mask.make_mutable(&md) != BL_SUCCESS)
    return BLImage();
  uint8_t* data = static_cast<uint8_t*>(md.pixel_data);
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x)
      data[size_t(y) * md.stride + x] = fn(x, y);
  }
  return mask;
}

std::string hex8(uint32_t v) {
  char buf[16];
  std::snprintf(buf, sizeof(buf), "0x%08X", unsigned(v));
  return std::string(buf);
}

// ---------------------------------------------------------------------------
// Independent mask-coverage reference
//
// Forward placement matrix M maps mask-local continuous coordinates to device pixels:
//   M = context_final_transform * Translate(origin)
// with the selection top-left corner at mask-local (0,0) and source pixel (i,j) center at
// (i+0.5, j+0.5). The inverse is hand-written here (no Blend2D matrix inversion) and the
// bilinear taps outside the selection are exactly zero.
// ---------------------------------------------------------------------------

struct RefMask {
  double m00, m01, m10, m11, m20, m21;  // forward M, BLMatrix2D field order
  int rx, ry, rw, rh;
  const uint8_t* data = nullptr;
  intptr_t stride = 0;
};

double refCoverage(const RefMask& rm, int x, int y) noexcept {
  const double dx = double(x) + 0.5;
  const double dy = double(y) + 0.5;

  // Invert the 2x2 affine part manually.
  const double det = rm.m00 * rm.m11 - rm.m10 * rm.m01;
  const double ex = dx - rm.m20;
  const double ey = dy - rm.m21;
  const double px = (rm.m11 * ex - rm.m10 * ey) / det;
  const double py = (-rm.m01 * ex + rm.m00 * ey) / det;

  // Corner-based -> pixel-index coordinates (pixel i center is at integer i here).
  const double qx = px - 0.5;
  const double qy = py - 0.5;
  const int i0 = int(std::floor(qx));
  const int j0 = int(std::floor(qy));
  const int j1 = j0 + 1;
  const double fx = qx - double(i0);
  const double fy = qy - double(j0);

  auto tap = [&](int i, int j) -> double {
    if (uint32_t(i) >= uint32_t(rm.rw) || uint32_t(j) >= uint32_t(rm.rh))
      return 0.0;  // outside the selected area: transparent, never read neighbors
    return double(rm.data[intptr_t(rm.ry + j) * rm.stride + intptr_t(rm.rx + i)]);
  };

  const double c00 = tap(i0, j0);
  const double c10 = tap(i0 + 1, j0);
  const double c01 = tap(i0, j1);
  const double c11 = tap(i0 + 1, j1);

  return c00 * (1.0 - fx) * (1.0 - fy) +
         c10 * fx * (1.0 - fy) +
         c01 * (1.0 - fx) * fy +
         c11 * fx * fy;
}

RefMask makeRefMask(const BLMatrix2D& contextT, const BLPoint& origin,
                    const BLRectI& sel, const BLImage& mask) {
  RefMask rm;
  rm.m00 = contextT.m00;
  rm.m01 = contextT.m01;
  rm.m10 = contextT.m10;
  rm.m11 = contextT.m11;
  rm.m20 = contextT.m20 + contextT.m00 * origin.x + contextT.m10 * origin.y;
  rm.m21 = contextT.m21 + contextT.m01 * origin.x + contextT.m11 * origin.y;
  rm.rx = sel.x;
  rm.ry = sel.y;
  rm.rw = sel.w;
  rm.rh = sel.h;

  BLImageData md{};
  mask.get_data(&md);
  rm.data = static_cast<const uint8_t*>(md.pixel_data);
  rm.stride = md.stride;
  return rm;
}

// Renders one red-opaque SRC_COPY scenario and compares every device pixel against the float
// reference (per-channel tolerance 3, as agreed for float-reference vs library quantization).
void checkSamplingScenario(Case& tc, const char* tag, int W, int H,
                          const BLMatrix2D& contextT, const BLPoint& origin,
                          const BLImage& mask, const BLRectI& sel,
                          int tolerance = 3) {
  BLImage img(W, H, BL_FORMAT_PRGB32);
  BLContext c(img);
  tc.check(c.set_comp_op(BL_COMP_OP_SRC_COPY) == BL_SUCCESS, "set SRC_COPY");
  tc.check(c.fill_all(BLRgba32(0x00000000)) == BL_SUCCESS, "clear target");
  tc.check(c.set_fill_style(BLRgba32(0xFFFF0000)) == BL_SUCCESS, "red solid style");
  tc.check(c.set_transform(contextT) == BL_SUCCESS, "set context transform");

  BLResult fr = c.fill_mask(origin, mask, sel);
  tc.check(fr == BL_SUCCESS, std::string(tag) + ": fill_mask returned success");
  tc.check(c.flush(BL_CONTEXT_FLUSH_SYNC) == BL_SUCCESS, "flush");

  const PixImage pix = grabPixels(img);
  tc.check(pix.w == W && pix.h == H, "pixel buffer dimensions");

  const RefMask rm = makeRefMask(contextT, origin, sel, mask);

  int nonzero = 0;
  for (int y = 0; y < H; ++y) {
    for (int x = 0; x < W; ++x) {
      const uint32_t v = pixAt(pix, x, y);
      if (v != 0)
        ++nonzero;

      const double cov = refCoverage(rm, x, y);
      const int refCov = int(std::lround(cov));
      const int a = channel(v, 24);
      const int r = channel(v, 16);
      const int g = channel(v, 8);
      const int b = channel(v, 0);

      if (std::abs(a - refCov) > tolerance || std::abs(r - refCov) > tolerance) {
        tc.check(false, std::string(tag) + " coverage mismatch at (" +
                 std::to_string(x) + "," + std::to_string(y) + ") actual=" + hex8(v) +
                 " refCov=" + std::to_string(refCov));
      }
      tc.check(g == 0 && b == 0, std::string(tag) + " red-only source channels at (" +
               std::to_string(x) + "," + std::to_string(y) + ")");

      // Where the independent reference sees no coverage the library must leave the cleared
      // transparent pixel untouched (no edge clamp / last-pixel repeat / box overrun).
      if (refCov == 0)
        tc.check(v == 0, std::string(tag) + " zero-coverage pixel must stay empty at (" +
                 std::to_string(x) + "," + std::to_string(y) + ") actual=" + hex8(v));
    }
  }
  tc.check(nonzero > 0, std::string(tag) + " scenario actually produced coverage");
}

// Runs the same masked draw on a synchronous and a thread_count=2 asynchronous context and
// requires byte-identical pixels.
PixImage renderMaskedSyncAsync(Case& tc, int W, int H, bool async,
                               const std::function<void(BLContext&)>& configure,
                               const std::function<BLResult(BLContext&)>& draw) {
  BLImage img(W, H, BL_FORMAT_PRGB32);
  BLContextCreateInfo ci{};
  ci.thread_count = async ? 2u : 0u;
  BLContext c(img, ci);
  configure(c);
  BLResult r = draw(c);
  tc.check(r == BL_SUCCESS, async ? "async draw success" : "sync draw success");
  tc.check(c.flush(BL_CONTEXT_FLUSH_SYNC) == BL_SUCCESS, "flush");
  return grabPixels(img);
}

}  // namespace

// ---------------------------------------------------------------------------
// Registration
// ---------------------------------------------------------------------------

void register_task_tests(Registry& r) {
  // =========================================================================
  // sampling group
  // =========================================================================

  r.add("sampling", "subselection_with_nonzero_periphery_and_fractional_origin",
        [](Case& tc) {
          // 9x7 mask where the selected 4x3 area keeps a varied pattern but every pixel outside
          // the selection is a loud 255 trap. A correct implementation never reads those neighbors
          // and treats out-of-selection taps as zero.
          BLImage mask = makeA8Mask(9, 7, [](int x, int y) -> uint8_t {
            return uint8_t(30 + ((x * 53 + y * 97 + x * y * 11) % 200));
          });
          BLImageData md{};
          mask.make_mutable(&md);
          uint8_t* data = static_cast<uint8_t*>(md.pixel_data);
          const BLRectI sel(2, 1, 4, 3);
          for (int y = 0; y < 7; ++y) {
            for (int x = 0; x < 9; ++x) {
              const bool inside = x >= sel.x && x < sel.x + sel.w &&
                                  y >= sel.y && y < sel.y + sel.h;
              if (!inside)
                data[size_t(y) * md.stride + x] = 255;
            }
          }

          checkSamplingScenario(tc, "subsel-frac", 24, 20,
                                BLMatrix2D::make_identity(), BLPoint(5.25, 3.75),
                                mask, sel);

          // The trap ring must be provably nonzero in the source.
          tc.check(data[size_t(0) * md.stride + 0] == 255, "peripheral trap pixel is 255");
          tc.check(data[size_t(6) * md.stride + 8] == 255, "peripheral trap pixel is 255");
        });

  r.add("sampling", "fractional_translation_pixel_center_convention",
        [](Case& tc) {
          // Exact reconstruction of the original 3x2 witness (values 50,100,150 per row).
          BLImage mask = makeA8Mask(3, 2, [](int x, int) -> uint8_t {
            return uint8_t(50 + x * 50);
          });

          checkSamplingScenario(tc, "frac625", 16, 16,
                                BLMatrix2D::make_identity(), BLPoint(6.25, 2.5),
                                mask, BLRectI(0, 0, 3, 2), 3);

          // Exact half-pixel convention locked against the library result for this deterministic
          // case (see the task's pixel-center / bilinear contract).
          BLImage img(16, 16, BL_FORMAT_PRGB32);
          BLContext c(img);
          c.set_comp_op(BL_COMP_OP_SRC_COPY);
          c.fill_all(BLRgba32(0));
          c.set_fill_style(BLRgba32(0xFFFF0000));
          BLResult fr = c.fill_mask(BLPoint(6.25, 2.5), mask);
          tc.check(fr == BL_SUCCESS, "fractional fill now succeeds (was NOT_IMPLEMENTED)");
          c.flush(BL_CONTEXT_FLUSH_SYNC);
          const PixImage pix = grabPixels(img);

          const uint32_t expectedY2[4] = {0x13130000u, 0x2C2C0000u, 0x45450000u, 0x13130000u};
          const uint32_t expectedY3[4] = {0x26260000u, 0x58580000u, 0x8A8A0000u, 0x26260000u};
          for (int k = 0; k < 4; ++k) {
            tc.check(pixAt(pix, 6 + k, 2) == expectedY2[k],
                     "fractional boundary row y=2 x=" + std::to_string(6 + k) +
                     " got " + hex8(pixAt(pix, 6 + k, 2)) + " expected " + hex8(expectedY2[k]));
            tc.check(pixAt(pix, 6 + k, 3) == expectedY3[k],
                     "fractional interior row y=3 x=" + std::to_string(6 + k) +
                     " got " + hex8(pixAt(pix, 6 + k, 3)) + " expected " + hex8(expectedY3[k]));
          }
        });

  r.add("sampling", "rotation",
        [](Case& tc) {
          BLImage mask = makeA8Mask(8, 6, [](int x, int y) -> uint8_t {
            return uint8_t(20 + ((x * 17 + y * 31 + x * y * 3) % 236));
          });
          const double angle = 0.5;
          BLMatrix2D rot = BLMatrix2D::make_rotation(angle);
          checkSamplingScenario(tc, "rotate", 64, 64, rot, BLPoint(20.0, 24.0),
                                mask, BLRectI(0, 0, 8, 6), 3);
        });

  r.add("sampling", "reflection_shear_and_nonuniform_scale",
        [](Case& tc) {
          BLImage mask = makeA8Mask(8, 6, [](int x, int y) -> uint8_t {
            return uint8_t(12 + ((x * 41 + y * 73) % 240));
          });

          // Pure reflection (det < 0) plus translation.
          checkSamplingScenario(tc, "reflect-x", 48, 32,
                                BLMatrix2D(-1.0, 0.0, 0.0, 1.0, 30.0, 10.0),
                                BLPoint(0.0, 0.0), mask, BLRectI(0, 0, 8, 6), 3);

          // Reflection + non-uniform scale + shear in one invertible matrix.
          checkSamplingScenario(tc, "affine-combo", 64, 48,
                                BLMatrix2D(-1.2, 0.0, 0.25, 0.8, 40.0, 8.0),
                                BLPoint(0.0, 0.0), mask, BLRectI(0, 0, 8, 6), 3);

          // Positive shear only.
          checkSamplingScenario(tc, "shear", 48, 32,
                                BLMatrix2D(1.0, 0.0, 0.35, 1.0, 8.0, 8.0),
                                BLPoint(0.0, 0.0), mask, BLRectI(0, 0, 8, 6), 3);
        });

  r.add("sampling", "filter_footprint_crossing_edges_under_scale",
        [](Case& tc) {
          // Magnification: the bilinear footprint spans several device pixels across the edge.
          BLImage zoomIn = makeA8Mask(4, 3, [](int x, int y) -> uint8_t {
            static const uint8_t v[3][4] = {
              {10, 80, 160, 240},
              {40, 120, 200, 250},
              {10, 80, 160, 240},
            };
            return v[y][x];
          });
          checkSamplingScenario(tc, "zoom-in", 48, 40,
                                BLMatrix2D(2.5, 0.0, 0.0, 2.5, 10.0, 10.0),
                                BLPoint(0.0, 0.0), zoomIn, BLRectI(0, 0, 4, 3), 3);

          // Minification: many mask pixels contribute around one device center; the contract is
          // still inverse-map + bilinear (no area filter), so the independent reference matches.
          BLImage zoomOut = makeA8Mask(12, 10, [](int x, int y) -> uint8_t {
            return uint8_t((x * 21 + y * 37) % 256);
          });
          checkSamplingScenario(tc, "zoom-out", 64, 48,
                                BLMatrix2D(0.4, 0.0, 0.0, 0.4, 20.0, 20.0),
                                BLPoint(0.0, 0.0), zoomOut, BLRectI(0, 0, 12, 10), 3);
        });

  // =========================================================================
  // styles group
  // =========================================================================

  r.add("styles", "asymmetric_gradient_keeps_brush_coordinates_separate",
        [](Case& tc) {
          const int W = 96, H = 96;
          auto makeGradient = []() {
            BLGradient g(BLLinearGradientValues(0.0, 0.0, 90.0, 30.0), BL_EXTEND_MODE_PAD);
            g.add_stop(0.0, BLRgba32(0xFFFF0000));
            g.add_stop(0.45, BLRgba32(0xFF00C000));
            g.add_stop(1.0, BLRgba32(0xFF0000FF));
            // The brush has its own non-identity matrix, deliberately unrelated to the mask place.
            g.set_transform(BLMatrix2D(1.0, 0.15, -0.2, 1.0, 12.0, 18.0));
            return g;
          };
          const BLMatrix2D ctxT = BLMatrix2D::make_rotation(0.33, 48.0, 48.0);
          const BLPoint origin(30.0, 30.0);
          BLImage uniformMask = makeA8Mask(18, 14, [](int, int) { return uint8_t(255); });
          const BLRectI whole(0, 0, 18, 14);

          auto configureMasked = [&](BLContext& c) {
            c.fill_all(BLRgba32(0xFF303030));
            c.set_transform(ctxT);
          };
          auto drawMasked = [&](BLContext& c) {
            BLGradient g = makeGradient();
            c.set_fill_style(g);
            return c.fill_mask(origin, uniformMask, whole);
          };

          PixImage syncPix = renderMaskedSyncAsync(tc, W, H, false, configureMasked, drawMasked);
          PixImage asyncPix = renderMaskedSyncAsync(tc, W, H, true, configureMasked, drawMasked);
          tc.check(syncPix.px == asyncPix.px, "gradient masked sync and thread_count=2 async are byte-identical");

          // Reference: same context transform and gradient, but fill the whole target with the
          // style. Where the uniform mask reaches full coverage the masked pixels must equal the
          // plain brush output at the same device coordinates (mask origin/area never leaks into
          // the brush matrix).
          BLImage refImg(W, H, BL_FORMAT_PRGB32);
          {
            BLContext c(refImg);
            c.fill_all(BLRgba32(0xFF303030));
            c.set_transform(ctxT);
            BLGradient g = makeGradient();
            c.set_fill_style(g);
            tc.check(c.fill_all(g) == BL_SUCCESS, "reference gradient fill_all");
            c.flush(BL_CONTEXT_FLUSH_SYNC);
          }
          const PixImage refPix = grabPixels(refImg);
          const RefMask rm = makeRefMask(ctxT, origin, whole, uniformMask);

          int fullCover = 0, matched = 0;
          bool hasRed = false, hasBlue = false;
          for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
              const uint32_t rv = pixAt(refPix, x, y);
              if (channel(rv, 16) > 180 && channel(rv, 8) < 80) hasRed = true;
              if (channel(rv, 24) > 200 && channel(rv, 16) < 80) hasBlue = true;

              const double cov = refCoverage(rm, x, y);
              if (cov >= 254.5) {
                ++fullCover;
                if (pixAt(syncPix, x, y) == rv)
                  ++matched;
                else
                  tc.check(false, "gradient brush coordinate mismatch at (" +
                           std::to_string(x) + "," + std::to_string(y) + ") masked=" +
                           hex8(pixAt(syncPix, x, y)) + " ref=" + hex8(rv));
              }
            }
          }
          tc.check(hasRed && hasBlue, "asymmetric gradient contains distinct red and blue regions");
          tc.check(fullCover > 100, "uniform mask provides a large full-coverage interior");
          tc.check(matched == fullCover, "every full-coverage masked pixel matches the plain gradient brush");
        });

  r.add("styles", "asymmetric_pattern_keeps_brush_coordinates_separate",
        [](Case& tc) {
          const int W = 96, H = 96;

          // Asymmetric source pattern with loud, position-dependent colors.
          BLImage patImg(8, 8, BL_FORMAT_PRGB32);
          {
            BLImageData pd{};
            patImg.make_mutable(&pd);
            auto* rows = static_cast<uint32_t*>(pd.pixel_data);
            for (int y = 0; y < 8; ++y) {
              for (int x = 0; x < 8; ++x) {
                uint32_t a = 0xFF000000u;
                uint32_t r = uint32_t((x * 31 + y * 17) % 256) << 16;
                uint32_t g = uint32_t((x * 13 + y * 47) % 256) << 8;
                uint32_t b = uint32_t((x * 53 + y * 29) % 256);
                rows[size_t(y) * (pd.stride / 4) + x] = a | r | g | b;
              }
            }
          }

          auto makePattern = [&]() {
            return BLPattern(patImg, BLRectI(0, 0, 8, 8), BL_EXTEND_MODE_REPEAT,
                             BLMatrix2D(1.5, 0.0, 0.0, 1.5, 5.0, 7.0));
          };

          const BLMatrix2D ctxT = BLMatrix2D::make_rotation(-0.27, 48.0, 48.0);
          const BLPoint origin(28.0, 32.0);
          BLImage uniformMask = makeA8Mask(20, 16, [](int, int) { return uint8_t(255); });
          const BLRectI whole(0, 0, 20, 16);

          auto configureMasked = [&](BLContext& c) {
            c.fill_all(BLRgba32(0xFF202020));
            c.set_transform(ctxT);
          };
          auto drawMasked = [&](BLContext& c) {
            BLPattern p = makePattern();
            c.set_fill_style(p);
            return c.fill_mask(origin, uniformMask, whole);
          };

          PixImage syncPix = renderMaskedSyncAsync(tc, W, H, false, configureMasked, drawMasked);
          PixImage asyncPix = renderMaskedSyncAsync(tc, W, H, true, configureMasked, drawMasked);
          tc.check(syncPix.px == asyncPix.px, "pattern masked sync and async are byte-identical");

          BLImage refImg(W, H, BL_FORMAT_PRGB32);
          {
            BLContext c(refImg);
            c.fill_all(BLRgba32(0xFF202020));
            c.set_transform(ctxT);
            BLPattern p = makePattern();
            c.set_fill_style(p);
            tc.check(c.fill_all(p) == BL_SUCCESS, "reference pattern fill_all");
            c.flush(BL_CONTEXT_FLUSH_SYNC);
          }
          const PixImage refPix = grabPixels(refImg);
          const RefMask rm = makeRefMask(ctxT, origin, whole, uniformMask);

          int fullCover = 0, matched = 0;
          bool varied = false;
          uint32_t first = pixAt(refPix, 10, 10);
          for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
              const uint32_t rv = pixAt(refPix, x, y);
              if (rv != first) varied = true;
              const double cov = refCoverage(rm, x, y);
              if (cov >= 254.5) {
                ++fullCover;
                if (pixAt(syncPix, x, y) == rv)
                  ++matched;
                else
                  tc.check(false, "pattern brush coordinate mismatch at (" +
                           std::to_string(x) + "," + std::to_string(y) + ") masked=" +
                           hex8(pixAt(syncPix, x, y)) + " ref=" + hex8(rv));
              }
            }
          }
          tc.check(varied, "asymmetric pattern produces varied device pixels");
          tc.check(fullCover > 120, "uniform mask provides a large full-coverage interior");
          tc.check(matched == fullCover, "every full-coverage masked pixel matches the plain pattern brush");
        });

  r.add("styles", "src_copy_partial_mask_over_background_and_transparent_source",
        [](Case& tc) {
          // Opaque green background; partial coverage SRC_COPY must interpolate old target and
          // source by coverage instead of writing a translucent source over the rest.
          const int W = 40, H = 40;
          BLImage uniform128 = makeA8Mask(6, 6, [](int, int) { return uint8_t(128); });

          auto run = [&](bool async, uint32_t srcColor, uint32_t expectedInterior) {
            BLImage img(W, H, BL_FORMAT_PRGB32);
            BLContextCreateInfo ci{};
            ci.thread_count = async ? 2u : 0u;
            BLContext c(img, ci);
            tc.check(c.set_comp_op(BL_COMP_OP_SRC_COPY) == BL_SUCCESS, "SRC_COPY");
            tc.check(c.fill_all(BLRgba32(0xFF00FF00)) == BL_SUCCESS, "green background");
            // Fractional origin + uniform mask keeps interior coverage exactly 128 through the
            // new affine bilinear path (all four taps are the same value).
            BLResult r = c.fill_mask(BLPoint(3.5, 3.5), uniform128, BLRgba32(srcColor));
            tc.check(r == BL_SUCCESS, "affine SRC_COPY fill_mask");
            tc.check(c.flush(BL_CONTEXT_FLUSH_SYNC) == BL_SUCCESS, "flush");
            return grabPixels(img);
          };

          const PixImage redSync = run(false, 0xFFFF0000u, 0xFF807F00u);
          const PixImage redAsync = run(true, 0xFFFF0000u, 0xFF807F00u);
          tc.check(pixAt(redSync, 6, 6) == 0xFF807F00u,
                   "partial SRC_COPY red over green at coverage 128 got " + hex8(pixAt(redSync, 6, 6)));
          tc.check(pixAt(redAsync, 6, 6) == 0xFF807F00u,
                   "partial SRC_COPY red over green async got " + hex8(pixAt(redAsync, 6, 6)));
          tc.check(redSync.px == redAsync.px, "SRC_COPY partial sync/async byte-identical");
          tc.check(pixAt(redSync, 0, 0) == 0xFF00FF00u, "background outside mask untouched");
          tc.check(pixAt(redSync, 39, 39) == 0xFF00FF00u, "background corner untouched");

          // Transparent source (alpha 0): SRC_COPY still interpolates the OLD destination by
          // coverage; it must not erase the background to transparent.
          const PixImage trSync = run(false, 0x00FF0000u, 0x7F007F00u);
          const PixImage trAsync = run(true, 0x00FF0000u, 0x7F007F00u);
          tc.check(pixAt(trSync, 6, 6) == 0x7F007F00u,
                   "transparent source SRC_COPY interpolates background got " +
                   hex8(pixAt(trSync, 6, 6)));
          tc.check(pixAt(trAsync, 6, 6) == 0x7F007F00u,
                   "transparent source SRC_COPY async interpolates background got " +
                   hex8(pixAt(trAsync, 6, 6)));
          tc.check(trSync.px == trAsync.px, "transparent-source sync/async byte-identical");
          tc.check(channel(pixAt(trSync, 6, 6), 24) == 127, "destination alpha preserved-ish (127)");
          tc.check(pixAt(trSync, 0, 0) == 0xFF00FF00u, "transparent source leaves outside untouched");

          // Current fill style (implicit overload) with global alpha on the new affine path.
          BLImage img(W, H, BL_FORMAT_PRGB32);
          {
            BLContext c(img);
            c.set_comp_op(BL_COMP_OP_SRC_OVER);
            c.fill_all(BLRgba32(0xFF0000FF));  // opaque blue backdrop
            c.set_global_alpha(0.5);
            c.set_fill_style(BLRgba32(0xFFFF0000));
            tc.check(c.fill_mask(BLPoint(4.25, 4.75), uniform128) == BL_SUCCESS,
                     "implicit style affine fill_mask");
            c.flush(BL_CONTEXT_FLUSH_SYNC);
          }
          const PixImage implicitPix = grabPixels(img);
          bool changed = false;
          for (uint32_t v : implicitPix.px)
            if (v != 0xFF0000FFu) changed = true;
          tc.check(changed, "implicit current style + global alpha produced blended pixels");
        });

  // =========================================================================
  // deferred group
  // =========================================================================

  r.add("deferred", "queued_calls_snapshot_source_cow_styles_and_state_across_bands",
        [](Case& tc) {
          // Tall canvas -> several rendering bands (band height auto-selected to 64).
          const int W = 88, H = 200;

          BLImage mask = makeA8Mask(12, 10, [](int x, int y) -> uint8_t {
            return uint8_t(10 + ((x * 67 + y * 131 + x * y * 7) % 240));
          });
          BLImageData mdFill{};
          tc.check(mask.make_mutable(&mdFill) == BL_SUCCESS, "mask mutable for fill");
          const void* originalMaskPixels = mdFill.pixel_data;

          const BLRectI areas[4] = {
            BLRectI(0, 0, 12, 10),
            BLRectI(1, 1, 8, 6),
            BLRectI(2, 0, 7, 9),
            BLRectI(0, 2, 10, 7),
          };
          const uint32_t colors[10] = {
            0xFFFF0000u, 0xFF00FF00u, 0xFF0000FFu, 0xFFFFFF00u, 0xFFFF00FFu,
            0xFF00FFFFu, 0xFFFF8000u, 0xFF8000FFu, 0xFF008000u, 0xFFFFFFFFu,
          };
          auto seqMatrix = [](int i) -> BLMatrix2D {
            switch (i % 5) {
              case 0: return BLMatrix2D(1.0, 0.0, 0.0, 1.0, 3.25 + i * 0.7, 4.5 + i * 11.0);
              case 1: {
                const double a = 0.13 * double(i + 1);
                const double cs = std::cos(a), sn = std::sin(a);
                return BLMatrix2D(cs, sn, -sn, cs, 12.0 + i, 20.0 + i * 9.0);
              }
              case 2: return BLMatrix2D(1.15 + 0.03 * i, 0.0, 0.18, 0.9 - 0.02 * i,
                                        6.0, 10.0 + i * 8.0);
              case 3: return BLMatrix2D(-1.0 - 0.05 * i, 0.0, 0.12, 1.0,
                                        70.0 - i * 2.0, 30.0 + i * 10.0);
              default: return BLMatrix2D(0.9, 0.2, -0.15, 1.1, 8.0 + i * 1.5, 12.0 + i * 7.0);
            }
          };
          auto originFor = [](int i) -> BLPoint {
            return BLPoint(6.0 + double(i % 3) * 3.5, 8.0 + double(i) * 17.0);
          };

          // The exact same deterministic sequence is rendered synchronously first; its pixels are
          // the reference for the deferred async run.
          BLImage syncImg(W, H, BL_FORMAT_PRGB32);
          {
            BLContext c(syncImg);
            c.set_comp_op(BL_COMP_OP_SRC_OVER);
            tc.check(c.fill_all(BLRgba32(0xFF101820)) == BL_SUCCESS, "sync backdrop");
            for (int i = 0; i < 10; ++i) {
              const BLRectI area = areas[i % 4];
              const BLPoint o = originFor(i);
              tc.check(c.set_transform(seqMatrix(i)) == BL_SUCCESS, "sync set_transform");
              if (i % 4 == 0) {
                tc.check(c.set_fill_style(BLRgba32(colors[i])) == BL_SUCCESS, "sync implicit style");
                tc.check(c.fill_mask(o, mask, area) == BL_SUCCESS, "sync implicit mask");
              } else if (i % 4 == 1) {
                tc.check(c.fill_mask(o, mask, area, BLRgba32(colors[i])) == BL_SUCCESS,
                         "sync explicit rgba32 mask");
              } else if (i % 4 == 2) {
                BLGradient g(BLLinearGradientValues(0.0, 0.0, 60.0 + i * 4.0, 40.0),
                             BL_EXTEND_MODE_PAD);
                g.add_stop(0.0, BLRgba32(colors[i]));
                g.add_stop(1.0, BLRgba32(0xFF000000));
                g.set_transform(BLMatrix2D(1.0, 0.1 * i, -0.1 * i, 1.0, i * 2.0, i * 3.0));
                tc.check(c.fill_mask(o, mask, area, g) == BL_SUCCESS, "sync explicit gradient mask");
              } else {
                BLImage patSrc(6, 6, BL_FORMAT_PRGB32);
                BLImageData pd{};
                patSrc.make_mutable(&pd);
                for (int y = 0; y < 6; ++y)
                  for (int x = 0; x < 6; ++x)
                    reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(pd.pixel_data) +
                                                 y * pd.stride)[x] =
                        uint32_t(0xFF000000u | ((x * 40 + i * 10) % 256) << 16 |
                                 ((y * 40 + i * 20) % 256) << 8 |
                                 ((x + y * 3 + i) % 256));
                BLPattern p(patSrc, BLRectI(0, 0, 6, 6), BL_EXTEND_MODE_REPEAT,
                            BLMatrix2D(1.0 + 0.1 * (i % 3), 0.0, 0.0, 1.0, 2.0, 2.0));
                tc.check(c.fill_mask(o, mask, area, p) == BL_SUCCESS, "sync explicit pattern mask");
              }
            }
            tc.check(c.flush(BL_CONTEXT_FLUSH_SYNC) == BL_SUCCESS, "sync flush");
          }
          const PixImage syncPix = grabPixels(syncImg);

          // Now queue the identical sequence on a thread_count=2 asynchronous context.
          BLImage asyncImg(W, H, BL_FORMAT_PRGB32);
          {
            BLContextCreateInfo ci{};
            ci.thread_count = 2;
            BLContext c(asyncImg, ci);
            c.set_comp_op(BL_COMP_OP_SRC_OVER);
            tc.check(c.fill_all(BLRgba32(0xFF101820)) == BL_SUCCESS, "async backdrop");
            for (int i = 0; i < 10; ++i) {
              const BLRectI area = areas[i % 4];
              const BLPoint o = originFor(i);
              tc.check(c.set_transform(seqMatrix(i)) == BL_SUCCESS, "async set_transform");
              if (i % 4 == 0) {
                tc.check(c.set_fill_style(BLRgba32(colors[i])) == BL_SUCCESS, "async implicit style");
                tc.check(c.fill_mask(o, mask, area) == BL_SUCCESS, "async implicit mask queued");
              } else if (i % 4 == 1) {
                tc.check(c.fill_mask(o, mask, area, BLRgba32(colors[i])) == BL_SUCCESS,
                         "async explicit rgba32 mask queued");
              } else if (i % 4 == 2) {
                // Temporary style released at end of this iteration; the queued command owns its
                // retained fetch data / style reference.
                BLGradient g(BLLinearGradientValues(0.0, 0.0, 60.0 + i * 4.0, 40.0),
                             BL_EXTEND_MODE_PAD);
                g.add_stop(0.0, BLRgba32(colors[i]));
                g.add_stop(1.0, BLRgba32(0xFF000000));
                g.set_transform(BLMatrix2D(1.0, 0.1 * i, -0.1 * i, 1.0, i * 2.0, i * 3.0));
                tc.check(c.fill_mask(o, mask, area, g) == BL_SUCCESS, "async gradient mask queued");
              } else {
                BLImage patSrc(6, 6, BL_FORMAT_PRGB32);
                BLImageData pd{};
                patSrc.make_mutable(&pd);
                for (int y = 0; y < 6; ++y)
                  for (int x = 0; x < 6; ++x)
                    reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(pd.pixel_data) +
                                                 y * pd.stride)[x] =
                        uint32_t(0xFF000000u | ((x * 40 + i * 10) % 256) << 16 |
                                 ((y * 40 + i * 20) % 256) << 8 |
                                 ((x + y * 3 + i) % 256));
                BLPattern p(patSrc, BLRectI(0, 0, 6, 6), BL_EXTEND_MODE_REPEAT,
                            BLMatrix2D(1.0 + 0.1 * (i % 3), 0.0, 0.0, 1.0, 2.0, 2.0));
                tc.check(c.fill_mask(o, mask, area, p) == BL_SUCCESS, "async pattern mask queued");
              }
            }

            // Queue is complete but not flushed. Trigger the source image copy-on-write: the
            // queued commands retained the original impl, so make_mutable must hand back a fresh
            // buffer and mutating it must not change what the flush renders.
            BLImageData mdCOW{};
            tc.check(mask.make_mutable(&mdCOW) == BL_SUCCESS, "post-queue mask make_mutable");
            tc.check(mdCOW.pixel_data != originalMaskPixels,
                     "copy-on-write gave the caller a fresh mask buffer after queue retention");
            uint8_t* cowData = static_cast<uint8_t*>(mdCOW.pixel_data);
            for (int y = 0; y < 10; ++y)
              for (int x = 0; x < 12; ++x)
                cowData[size_t(y) * mdCOW.stride + x] = uint8_t(0x10 + ((x + y * 12) % 240));
            mask.reset();  // release the caller's reference (and the mutated COW copy)

            // Replace the brush and transform after queueing; queued commands snapshotted theirs.
            tc.check(c.set_fill_style(BLRgba32(0x00FFFFFF)) == BL_SUCCESS, "post-queue style replace");
            tc.check(c.set_transform(BLMatrix2D::make_identity()) == BL_SUCCESS, "post-queue transform change");
            tc.check(c.set_global_alpha(0.25) == BL_SUCCESS, "post-queue alpha change");

            tc.check(c.flush(BL_CONTEXT_FLUSH_SYNC) == BL_SUCCESS, "deferred async flush");
          }
          const PixImage asyncPix = grabPixels(asyncImg);

          tc.check(syncPix.px.size() == asyncPix.px.size(), "same pixel count");
          int diffs = 0;
          for (size_t i = 0; i < syncPix.px.size(); ++i) {
            if (syncPix.px[i] != asyncPix.px[i]) {
              if (diffs < 8) {
                const int x = int(i % W), y = int(i / W);
                tc.check(false, "deferred sync/async differ at (" + std::to_string(x) + "," +
                         std::to_string(y) + ") sync=" + hex8(syncPix.px[i]) +
                         " async=" + hex8(asyncPix.px[i]));
              }
              ++diffs;
            }
          }
          tc.check(diffs == 0, "deferred queued sequence matches synchronous pixels byte-for-byte (diffs=" +
                   std::to_string(diffs) + ")");
        });

  r.add("deferred", "small_cross_band_overlapping_draws_keep_order",
        [](Case& tc) {
          // Small canvas with several bands; overlapping opaque masks must composite in queue
          // order identically on sync and thread_count=2 async even when bands split the draws.
          const int W = 48, H = 128;  // band height 64 -> two bands
          BLImage mask = makeA8Mask(5, 5, [](int x, int y) -> uint8_t {
            return uint8_t(60 + x * 30 + y * 10);
          });

          auto drawSeries = [&](BLContext& c) -> BLResult {
            c.set_comp_op(BL_COMP_OP_SRC_OVER);
            c.fill_all(BLRgba32(0xFF000000));
            for (int i = 0; i < 12; ++i) {
              const double y = 2.0 + i * 10.0;  // walk across both bands and overlap neighbors
              const BLPoint o(4.0 + (i % 3) * 6.0, y);
              const uint32_t col = (i & 1) ? 0xFFFF0000u : 0xFF00FF00u;
              c.set_global_alpha(0.85);
              tc.check(c.fill_mask(o, mask, BLRgba32(col)) == BL_SUCCESS, "overlapping mask draw");
            }
            c.set_global_alpha(1.0);
            return BL_SUCCESS;
          };

          PixImage syncPix = renderMaskedSyncAsync(tc, W, H, false,
              [](BLContext& c) {}, drawSeries);
          PixImage asyncPix = renderMaskedSyncAsync(tc, W, H, true,
              [](BLContext& c) {}, drawSeries);
          tc.check(syncPix.px == asyncPix.px, "cross-band overlapping sequence sync==async exactly");

          // The sequence must actually have painted something beyond the backdrop.
          bool painted = false;
          for (uint32_t v : syncPix.px)
            if (v != 0xFF000000u) painted = true;
          tc.check(painted, "cross-band sequence painted");
        });

  // =========================================================================
  // compatibility group
  // =========================================================================

  r.add("compatibility", "legacy_integer_mask_bytes_and_required_alpha_pixel",
        [](Case& tc) {
          // Exact reproduction of task_support/baseline.cpp --legacy aligned expectation.
          BLImage image(16, 16, BL_FORMAT_PRGB32);
          BLImage mask(3, 2, BL_FORMAT_A8);
          BLImageData md{};
          tc.check(mask.make_mutable(&md) == BL_SUCCESS, "legacy mask storage");
          for (int y = 0; y < 2; ++y)
            for (int x = 0; x < 3; ++x)
              static_cast<uint8_t*>(md.pixel_data)[y * md.stride + x] = uint8_t(50 + x * 50);

          {
            BLContext c(image);
            tc.check(c.set_comp_op(BL_COMP_OP_SRC_COPY) == BL_SUCCESS, "comp op");
            tc.check(c.fill_all(BLRgba32(0)) == BL_SUCCESS, "clear");
            tc.check(c.set_fill_style(BLRgba32(0xFFFF0000)) == BL_SUCCESS, "style");
            tc.check(c.fill_mask(BLPointI(2, 2), mask) == BL_SUCCESS, "aligned mask");
            tc.check(c.flush(BL_CONTEXT_FLUSH_SYNC) == BL_SUCCESS, "flush");
            BLImageData d{};
            tc.check(image.get_data(&d) == BL_SUCCESS, "pixels");
            auto* row = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(d.pixel_data) + 2 * d.stride);
            tc.check(row[2] == 0x32320000u, "legacy aligned pixel row2[2] got " + hex8(row[2]));
            tc.check(row[4] == 0x96960000u, "legacy aligned pixel row2[4] got " + hex8(row[4]));
          }

          // Required regression pixel: A8=200, SRC_COPY red, global alpha 0.5 on transparent
          // background -> 0x64640000. Must hold on BOTH sync and the fixed async alpha path.
          auto requiredCase = [&](bool async) {
            BLImage img(8, 8, BL_FORMAT_PRGB32);
            BLImage one(1, 1, BL_FORMAT_A8);
            BLImageData om{};
            one.make_mutable(&om);
            *static_cast<uint8_t*>(om.pixel_data) = 200;
            BLContextCreateInfo ci{};
            ci.thread_count = async ? 2u : 0u;
            BLContext c(img, ci);
            c.set_comp_op(BL_COMP_OP_SRC_COPY);
            c.fill_all(BLRgba32(0));
            c.set_global_alpha(0.5);
            BLResult r = c.fill_mask(BLPointI(2, 2), one, BLRgba32(0xFFFF0000));
            tc.check(r == BL_SUCCESS, "required case fill");
            c.flush(BL_CONTEXT_FLUSH_SYNC);
            BLImageData d{};
            img.get_data(&d);
            auto* row = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(d.pixel_data) + 2 * d.stride);
            tc.check(row[2] == 0x64640000u,
                     std::string(async ? "async" : "sync") + " required 0x64640000 got " + hex8(row[2]));
          };
          requiredCase(false);
          requiredCase(true);
        });

  r.add("compatibility", "invalid_areas_empty_selection_and_fully_clipped",
        [](Case& tc) {
          BLImage mask(3, 2, BL_FORMAT_A8);
          BLImageData md{};
          mask.make_mutable(&md);
          for (int y = 0; y < 2; ++y)
            for (int x = 0; x < 3; ++x)
              static_cast<uint8_t*>(md.pixel_data)[y * md.stride + x] = uint8_t(100 + x * 40);

          // Illegal selections keep returning BL_ERROR_INVALID_VALUE through all entry variants.
          const BLRectI badAreas[] = {
            BLRectI(0, 0, 100, 100),  // exceeds image
            BLRectI(2, 0, 3, 2),      // x + w overflow
            BLRectI(0, 1, 3, 2),      // y + h overflow
            BLRectI(-1, 0, 2, 2),     // negative origin
          };
          for (const BLRectI& area : badAreas) {
            BLImage img(16, 16, BL_FORMAT_PRGB32);
            BLContext c(img);
            c.fill_all(BLRgba32(0xFF112233));
            BLResult ri = c.fill_mask(BLPointI(2, 2), mask, area);
            tc.check(ri == BL_ERROR_INVALID_VALUE, "invalid i area rejected");
            BLResult rd = c.fill_mask(BLPoint(2.5, 2.5), mask, area);
            tc.check(rd == BL_ERROR_INVALID_VALUE, "invalid d area rejected");
            BLResult re = c.fill_mask(BLPointI(2, 2), mask, area, BLRgba32(0xFFFF0000));
            tc.check(re == BL_ERROR_INVALID_VALUE, "invalid ext area rejected");
          }

          // Empty selection is a successful no-op that writes no pixels.
          {
            BLImage img(16, 16, BL_FORMAT_PRGB32);
            BLContext c(img);
            c.fill_all(BLRgba32(0xFFAABBCC));
            const uint32_t before = grabPixels(img).px[0];
            BLResult r = c.fill_mask(BLPointI(2, 2), mask, BLRectI(0, 0, 0, 0));
            tc.check(r == BL_SUCCESS, "empty area succeeds");
            c.flush(BL_CONTEXT_FLUSH_SYNC);
            const PixImage after = grabPixels(img);
            tc.check(after.px[0] == before && after.px[10 * 16 + 10] == 0xFFAABBCCu,
                     "empty area writes nothing");
          }

          // Fully clipped mask (far outside the target / clip) succeeds and leaves pixels alone.
          {
            BLImage img(16, 16, BL_FORMAT_PRGB32);
            BLContext c(img);
            c.fill_all(BLRgba32(0xFF123456));
            c.clip_to_rect(BLRectI(2, 2, 4, 4));
            BLResult r = c.fill_mask(BLPoint(100.0, 100.0), mask);
            tc.check(r == BL_SUCCESS, "fully clipped mask succeeds");
            c.flush(BL_CONTEXT_FLUSH_SYNC);
            const PixImage p = grabPixels(img);
            int outsideChanged = 0;
            for (int y = 0; y < 16; ++y)
              for (int x = 0; x < 16; ++x)
                if (!(x >= 2 && x < 6 && y >= 2 && y < 6) && pixAt(p, x, y) != 0xFF123456u)
                  ++outsideChanged;
            tc.check(outsideChanged == 0, "clipped-away mask touches no outside pixels");
          }
        });

  r.add("compatibility", "clip_save_restore_and_canvas_row_tail_sentinels",
        [](Case& tc) {
          // Canvas has 4 extra columns per row used as row-tail sentinels. The drawable region is
          // the first W=20 columns; every sentinel word is pre-filled with a marker and must stay.
          const int W = 20, H = 12, TAIL = 4;
          const uint32_t SENTINEL = 0xDEADBEEFu;
          BLImage canvas(W + TAIL, H, BL_FORMAT_PRGB32);
          {
            BLImageData cd{};
            canvas.make_mutable(&cd);
            auto* base = static_cast<uint8_t*>(cd.pixel_data);
            for (int y = 0; y < H; ++y) {
              auto* row = reinterpret_cast<uint32_t*>(base + intptr_t(y) * cd.stride);
              for (int x = 0; x < W + TAIL; ++x)
                row[x] = SENTINEL;
              // The drawable region starts transparent so the SRC_COPY legacy bytes are exact;
              // only the TAIL columns retain the sentinel markers.
              for (int x = 0; x < W; ++x)
                row[x] = 0;
            }
          }

          BLImage mask3x2 = makeA8Mask(3, 2, [](int x, int) -> uint8_t {
            return uint8_t(50 + x * 50);
          });
          BLImage mask5x3 = makeA8Mask(5, 3, [](int x, int y) -> uint8_t {
            return uint8_t(40 + x * 30 + y * 20);
          });
          BLImage small = makeA8Mask(2, 2, [](int x, int y) -> uint8_t {
            return uint8_t(120 + x * 60 + y * 30);
          });

          {
            BLContext c(canvas);
            c.set_comp_op(BL_COMP_OP_SRC_COPY);

            // Legacy integer mask at (2,2): exact compatible bytes inside the drawable region.
            c.set_fill_style(BLRgba32(0xFFFF0000));
            tc.check(c.fill_mask(BLPointI(2, 2), mask3x2) == BL_SUCCESS, "legacy draw");

            // save / clip / draw / restore: the clipped green mask is confined to the clip rect.
            tc.check(c.save() == BL_SUCCESS, "save");
            tc.check(c.clip_to_rect(BLRectI(2, 6, 12, 4)) == BL_SUCCESS, "clip rect");
            tc.check(c.fill_mask(BLPointI(4, 7), mask5x3, BLRgba32(0xFF00FF00)) == BL_SUCCESS,
                     "clipped explicit-style draw");
            tc.check(c.restore() == BL_SUCCESS, "restore");

            // After restore the clip is back to the whole drawable region; a fractional draw near
            // the right edge must still stay within column W (never touch the tail sentinels).
            tc.check(c.fill_mask(BLPoint(15.25, 2.5), small) == BL_SUCCESS, "post-restore fractional draw");
            tc.check(c.flush(BL_CONTEXT_FLUSH_SYNC) == BL_SUCCESS, "flush");
          }

          BLImageData d{};
          tc.check(canvas.get_data(&d) == BL_SUCCESS, "canvas data");
          const auto* base = static_cast<const uint8_t*>(d.pixel_data);
          int sentinelHits = 0;
          for (int y = 0; y < H; ++y) {
            const auto* row = reinterpret_cast<const uint32_t*>(base + intptr_t(y) * d.stride);
            for (int k = 0; k < TAIL; ++k) {
              if (row[W + k] == SENTINEL)
                ++sentinelHits;
              else
                tc.check(false, "row-tail sentinel overwritten at y=" + std::to_string(y) +
                         " tail+" + std::to_string(k) + " got " + hex8(row[W + k]));
            }
          }
          tc.check(sentinelHits == H * TAIL, "all " + std::to_string(H * TAIL) +
                   " row-tail sentinels intact");

          // The legacy aligned pixels are still the compatible bytes.
          const auto* row2 = reinterpret_cast<const uint32_t*>(base + 2 * d.stride);
          tc.check(row2[2] == 0x32320000u, "sentinel canvas legacy pixel row2[2]");
          tc.check(row2[4] == 0x96960000u, "sentinel canvas legacy pixel row2[4]");

          // The clipped draw must not appear outside its clip rectangle (rows 6..9, cols 2..13).
          // It is the only green brush in this scenario, so any green-dominant pixel outside the
          // clip is a leak (partial coverage yields G == A and R == 0).
          int clipLeaks = 0;
          for (int y = 0; y < H; ++y) {
            const auto* row = reinterpret_cast<const uint32_t*>(base + intptr_t(y) * d.stride);
            for (int x = 0; x < W; ++x) {
              const bool inClip = x >= 2 && x < 14 && y >= 6 && y < 10;
              const uint32_t v = row[x];
              const bool greenish = (v != 0) && channel(v, 8) > channel(v, 16) &&
                                    channel(v, 8) > channel(v, 0);
              if (!inClip && greenish)
                ++clipLeaks;
            }
          }
          tc.check(clipLeaks == 0, "clipped mask did not leak outside clip rect (leaks=" +
                   std::to_string(clipLeaks) + ")");
        });
}

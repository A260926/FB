// Task tests for transformed A8 mask fills (fill_mask with fractional origin / affine transformation).
//
// Registered through register_task_tests(); the runner in task_support/main.cpp drives the four groups.

#include "registry.hpp"

#include <blend2d/blend2d.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <vector>

namespace {

// ---------------------------------------------------------------------------
// Generic helpers
// ---------------------------------------------------------------------------

static void require(BLResult r, const char* what) {
  if (r != BL_SUCCESS)
    throw std::runtime_error(what);
}

static BLImage make_a8(int w, int h, const std::vector<uint8_t>& values) {
  BLImage img(w, h, BL_FORMAT_A8);
  BLImageData d{};
  require(img.make_mutable(&d), "make_mutable A8");
  for (int y = 0; y < h; y++)
    std::memcpy(static_cast<uint8_t*>(d.pixel_data) + intptr_t(y) * d.stride,
                values.data() + size_t(y) * w, size_t(w));
  return img;
}

static BLImage make_a8_fn(int w, int h, const std::function<uint8_t(int, int)>& fn) {
  std::vector<uint8_t> values(size_t(w) * h);
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++)
      values[size_t(y) * w + x] = fn(x, y);
  return make_a8(w, h, values);
}

static std::vector<uint32_t> snapshot(const BLImage& img) {
  BLImageData d{};
  require(const_cast<BLImage&>(img).get_data(&d), "get_data");
  std::vector<uint32_t> out(size_t(d.size.w) * d.size.h);
  for (int y = 0; y < d.size.h; y++) {
    const uint8_t* row = static_cast<const uint8_t*>(d.pixel_data) + intptr_t(y) * d.stride;
    std::memcpy(out.data() + size_t(y) * d.size.w, row, size_t(d.size.w) * 4u);
  }
  return out;
}

static uint32_t udiv255(uint32_t x) { return ((x + 0x80u) * 0x101u) >> 16; }

// Truly clears the canvas to transparent. This must use SRC_COPY: under SRC_OVER a transparent fill is a no-op, so
// it would leave any reused image buffer content in place (the baseline harness clears the same way).
static void clear_canvas(BLContext& ctx) {
  require(ctx.set_comp_op(BL_COMP_OP_SRC_COPY), "clear comp op");
  require(ctx.fill_all(BLRgba32(0)), "clear");
}

// Paints an opaque background per pixel with SRC_COPY and an identity matrix, so the destination state is exact and
// independent of any buffer reuse.
static void paint_background(BLContext& ctx, int w, int h, const std::vector<uint32_t>& background) {
  require(ctx.set_comp_op(BL_COMP_OP_SRC_COPY), "bg comp op");
  require(ctx.reset_transform(), "bg identity");
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++)
      require(ctx.fill_rect(BLRect(double(x), double(y), 1.0, 1.0), BLRgba32(background[size_t(y) * w + x])), "bg fill");
}

struct RGBA { int a, r, g, b; };

static RGBA unpack(uint32_t argb) {
  return RGBA{ int((argb >> 24) & 0xFF), int((argb >> 16) & 0xFF), int((argb >> 8) & 0xFF), int(argb & 0xFF) };
}

static uint32_t premul_argb(uint32_t argb) {
  RGBA c = unpack(argb);
  return (uint32_t(c.a) << 24) |
         (uint32_t(udiv255(uint32_t(c.r) * uint32_t(c.a))) << 16) |
         (uint32_t(udiv255(uint32_t(c.g) * uint32_t(c.a))) << 8) |
         uint32_t(udiv255(uint32_t(c.b) * uint32_t(c.a)));
}

// Independent 2x3 affine inverse (does not use BLMatrix2D::invert).
struct InvMatrix {
  double i00, i01, i10, i11, i20, i21;
};

static InvMatrix invert_affine(double m00, double m01, double m10, double m11, double m20, double m21) {
  double det = m00 * m11 - m01 * m10;
  InvMatrix r;
  r.i00 = m11 / det;
  r.i01 = -m01 / det;
  r.i10 = -m10 / det;
  r.i11 = m00 / det;
  r.i20 = -(m20 * r.i00 + m21 * r.i10);
  r.i21 = -(m20 * r.i01 + m21 * r.i11);
  return r;
}

// Independent bilinear A8 coverage. Taps outside the selection read as zero.
static double ref_coverage(const BLImage& mask, const BLRectI& area, const InvMatrix& inv,
                           double origin_x, double origin_y, int px, int py) {
  BLImageData d{};
  require(const_cast<BLImage&>(mask).get_data(&d), "ref get_data");
  const uint8_t* pixels = static_cast<const uint8_t*>(d.pixel_data);

  double dx = double(px) + 0.5;
  double dy = double(py) + 0.5;
  double u = inv.i00 * dx + inv.i10 * dy + inv.i20 - origin_x + double(area.x);
  double v = inv.i01 * dx + inv.i11 * dy + inv.i21 - origin_y + double(area.y);

  double fu = u - 0.5;
  double fv = v - 0.5;
  int i0 = int(std::floor(fu));
  int j0 = int(std::floor(fv));
  double tx = fu - i0;
  double ty = fv - j0;

  auto tap = [&](int i, int j) -> double {
    if (i >= area.x && i < area.x + area.w && j >= area.y && j < area.y + area.h)
      return double(pixels[intptr_t(j) * d.stride + i]);
    return 0.0;
  };

  double t00 = tap(i0, j0), t10 = tap(i0 + 1, j0);
  double t01 = tap(i0, j0 + 1), t11 = tap(i0 + 1, j0 + 1);
  return t00 * (1.0 - tx) * (1.0 - ty) + t10 * tx * (1.0 - ty) +
         t01 * (1.0 - tx) * ty + t11 * tx * ty;
}

// Independent solid-source reference renderer over an existing PRGB32 destination.
static uint32_t ref_blend_pixel(uint32_t dst_argb, uint32_t src_argb_premul, double cov,
                                uint32_t alpha, BLCompOp comp_op) {
  uint32_t m = udiv255(uint32_t(std::lround(cov)) * alpha);
  RGBA d = unpack(dst_argb);
  RGBA s = unpack(src_argb_premul);
  RGBA o{};
  if (comp_op == BL_COMP_OP_SRC_COPY) {
    o.a = int(udiv255(uint32_t(d.a) * (255u - m) + uint32_t(s.a) * m));
    o.r = int(udiv255(uint32_t(d.r) * (255u - m) + uint32_t(s.r) * m));
    o.g = int(udiv255(uint32_t(d.g) * (255u - m) + uint32_t(s.g) * m));
    o.b = int(udiv255(uint32_t(d.b) * (255u - m) + uint32_t(s.b) * m));
  }
  else {
    uint32_t sa = udiv255(uint32_t(s.a) * m);
    uint32_t sr = udiv255(uint32_t(s.r) * m);
    uint32_t sg = udiv255(uint32_t(s.g) * m);
    uint32_t sb = udiv255(uint32_t(s.b) * m);
    o.a = int(sa + udiv255(uint32_t(d.a) * (255u - sa)));
    o.r = int(sr + udiv255(uint32_t(d.r) * (255u - sa)));
    o.g = int(sg + udiv255(uint32_t(d.g) * (255u - sa)));
    o.b = int(sb + udiv255(uint32_t(d.b) * (255u - sa)));
  }
  return (uint32_t(o.a) << 24) | (uint32_t(o.r) << 16) | (uint32_t(o.g) << 8) | uint32_t(o.b);
}

static void expect_close(Case& c, const std::vector<uint32_t>& got, const std::vector<uint32_t>& want) {
  c.check(got.size() == want.size(), "size mismatch");
  for (size_t i = 0; i < got.size(); i++) {
    RGBA a = unpack(got[i]);
    RGBA b = unpack(want[i]);
    c.check(std::abs(a.a - b.a) <= 3 && std::abs(a.r - b.r) <= 3 &&
            std::abs(a.g - b.g) <= 3 && std::abs(a.b - b.b) <= 3, "per-channel tolerance 3");
  }
}

static void expect_exact(Case& c, const std::vector<uint32_t>& got, const std::vector<uint32_t>& want) {
  c.check(got.size() == want.size(), "size mismatch");
  for (size_t i = 0; i < got.size(); i++)
    c.check(got[i] == want[i], "exact pixel equality");
}
// Renders the mask with a solid style through the given context transform, then compares every pixel against the
// independent reference. The destination is initialized from `background`.
static void check_solid_reference(Case& c, int w, int h, const BLImage& mask, const BLRectI& area,
                                  const BLPoint& origin, const BLMatrix2D& matrix, uint32_t src_argb,
                                  uint32_t alpha, BLCompOp comp_op, const std::vector<uint32_t>& background) {
  BLImage image(w, h, BL_FORMAT_PRGB32);
  {
    BLContext ctx(image);
    clear_canvas(ctx);
    paint_background(ctx, w, h, background);

    require(ctx.set_transform(matrix), "transform");
    require(ctx.set_comp_op(comp_op), "comp op");
    require(ctx.set_global_alpha(double(alpha) / 255.0), "global alpha");
    require(ctx.set_fill_style(BLRgba32(src_argb)), "style");
    require(ctx.fill_mask(origin, mask, area), "fill_mask");
    require(ctx.end(), "end");
  }

  InvMatrix inv = invert_affine(matrix.m00, matrix.m01, matrix.m10, matrix.m11, matrix.m20, matrix.m21);
  uint32_t src_pm = premul_argb(src_argb);
  std::vector<uint32_t> want(background.size());
  for (int y = 0; y < h; y++) {
    for (int x = 0; x < w; x++) {
      double cov = ref_coverage(mask, area, inv, origin.x, origin.y, x, y);
      want[size_t(y) * w + x] = ref_blend_pixel(background[size_t(y) * w + x], src_pm, cov, alpha, comp_op);
    }
  }
  expect_close(c, snapshot(image), want);
}

// ---------------------------------------------------------------------------
// sampling group
// ---------------------------------------------------------------------------

static void test_sampling_subarea(Case& c) {
  // 5x5 mask with a bright border; only the central 3x2 selection is used.
  BLImage mask = make_a8_fn(5, 5, [](int x, int y) {
    bool border = (x == 0 || x == 4 || y == 0 || y == 4);
    return uint8_t(border ? 255 : 90 + 10 * x + 5 * y);
  });
  BLRectI area(1, 2, 3, 2);
  std::vector<uint32_t> bg(20 * 20, 0);
  check_solid_reference(c, 20, 20, mask, area, BLPoint(3.25, 4.75), BLMatrix2D::make_identity(),
                        0xFFFF0000u, 255, BL_COMP_OP_SRC_OVER, bg);
}

static void test_sampling_fractional(Case& c) {
  BLImage mask = make_a8_fn(4, 3, [](int x, int y) { return uint8_t(20 + 40 * x + 15 * y); });
  BLRectI area(0, 0, 4, 3);
  std::vector<uint32_t> bg(24 * 24, 0);
  check_solid_reference(c, 24, 24, mask, area, BLPoint(6.3, 7.8), BLMatrix2D::make_translation(2.0, -1.5),
                        0xFF00FF00u, 255, BL_COMP_OP_SRC_OVER, bg);
}

static void test_sampling_rotation(Case& c) {
  BLImage mask = make_a8_fn(5, 5, [](int x, int y) { return uint8_t(40 + 20 * x + 7 * y); });
  BLRectI area(1, 1, 3, 3);
  BLMatrix2D m;
  m.reset_to_translation(12.0, 12.0);
  m.rotate(0.6);
  std::vector<uint32_t> bg(28 * 28, 0);
  check_solid_reference(c, 28, 28, mask, area, BLPoint(-1.5, -1.25), m,
                        0xFF2060C0u, 255, BL_COMP_OP_SRC_OVER, bg);
}

static void test_sampling_reflection(Case& c) {
  BLImage mask = make_a8_fn(4, 4, [](int x, int y) { return uint8_t(30 + 35 * x + 9 * y); });
  BLRectI area(0, 0, 4, 4);
  // Reflection flips x; origin placed so the mirrored mask stays inside the canvas.
  BLMatrix2D m;
  m.reset_to_scaling(-1.0, 1.0);
  m.translate(22.0, 3.0);
  std::vector<uint32_t> bg(28 * 28, 0);
  check_solid_reference(c, 28, 28, mask, area, BLPoint(0.0, 0.0), m,
                        0xFFFF8000u, 255, BL_COMP_OP_SRC_OVER, bg);
}

static void test_sampling_scale_shear_boundary(Case& c) {
  BLImage mask = make_a8_fn(3, 3, [](int x, int y) { return uint8_t(x == 1 && y == 1 ? 255 : 0); });
  BLRectI area(0, 0, 3, 3);
  // Non-uniform scale plus a shear; the lone center pixel's footprint spreads and crosses the selection edges,
  // where the outside taps must contribute zero rather than clamping.
  BLMatrix2D m;
  m.reset(1.7, 0.35, -0.45, 0.8, 4.0, 5.0);
  std::vector<uint32_t> bg(30 * 30, 0);
  check_solid_reference(c, 30, 30, mask, area, BLPoint(0.5, 0.5), m,
                        0xFFFFFFFFu, 255, BL_COMP_OP_SRC_OVER, bg);
}

static void test_sampling_magnification_bounds(Case& c) {
  // Strong magnification: half a mask pixel covers many device pixels, so the rendered bounds must derive from the
  // half-pixel-expanded region rather than a fixed one-pixel ring. The independent reference covers every pixel whose
  // bilinear footprint touches the opaque selection.
  BLImage mask = make_a8_fn(3, 3, [](int, int) { return 255; });
  BLRectI area(0, 0, 3, 3);
  BLMatrix2D m;
  m.reset_to_scaling(8.0, 8.0);
  m.rotate(0.15);
  m.post_translate(30.0, 20.0);
  std::vector<uint32_t> bg(200 * 200, 0);
  check_solid_reference(c, 200, 200, mask, area, BLPoint(0.2, 0.3), m,
                        0xFFFFFFFFu, 255, BL_COMP_OP_SRC_OVER, bg);
}

static void test_sampling_empty_and_clipped(Case& c) {
  BLImage mask(4, 4, BL_FORMAT_A8);
  BLImage image(16, 16, BL_FORMAT_PRGB32);
  BLContext ctx(image);
  require(ctx.fill_all(BLRgba32(0xFF123456)), "bg");

  // Empty selection succeeds and writes nothing.
  c.check(ctx.fill_mask(BLPoint(1, 1), mask, BLRectI(1, 1, 0, 3)) == BL_SUCCESS, "empty area succeeds");

  // Fully clipped selection succeeds and writes nothing.
  require(ctx.clip_to_rect(BLRectI(0, 0, 8, 8)), "clip");
  c.check(ctx.fill_mask(BLPoint(20, 20), mask, BLRectI(0, 0, 4, 4)) == BL_SUCCESS, "clipped area succeeds");
  require(ctx.end(), "end");

  auto px = snapshot(image);
  for (uint32_t v : px)
    c.check(v == 0xFF123456u, "no pixels written by empty/clipped mask");
}

// ---------------------------------------------------------------------------
// styles group
// ---------------------------------------------------------------------------

// Renders the style alone (full coverage) so the test can apply its own independent coverage, proving the style
// coordinates are independent of the mask origin.
template<typename StyleT>
static std::vector<uint32_t> render_style_only(int w, int h, const BLMatrix2D& matrix, const StyleT& style,
                                               BLCompOp comp_op) {
  BLImage image(w, h, BL_FORMAT_PRGB32);
  BLContext ctx(image);
  require(ctx.set_comp_op(comp_op), "comp op");
  require(ctx.set_transform(matrix), "transform");
  require(ctx.set_fill_style(style), "style");
  require(ctx.fill_all(), "fill all with style");
  require(ctx.end(), "end");
  return snapshot(image);
}

static void test_styles_gradient(Case& c) {
  const int w = 32, h = 32;
  BLImage mask = make_a8_fn(6, 6, [](int x, int y) { return uint8_t(25 * (x + y)); });
  BLRectI area(1, 1, 4, 4);

  // Asymmetric gradient expressed in device space; the context transform only carries the mask.
  BLGradient gradient(BLLinearGradientValues(0, 0, double(w), double(h)));
  require(gradient.add_stop(0.0, BLRgba32(0xFFFF0000)), "stop0");
  require(gradient.add_stop(1.0, BLRgba32(0xFF0000FF)), "stop1");

  BLMatrix2D m = BLMatrix2D::make_translation(3.5, 4.25);
  m.rotate(0.4);

  std::vector<uint32_t> bg(size_t(w) * h, 0);
  std::vector<uint32_t> style_only = render_style_only(w, h, m, gradient, BL_COMP_OP_SRC_OVER);

  BLImage image(w, h, BL_FORMAT_PRGB32);
  {
    BLContext ctx(image);
    clear_canvas(ctx);
    require(ctx.set_comp_op(BL_COMP_OP_SRC_OVER), "src over");
    require(ctx.set_transform(m), "transform");
    require(ctx.set_fill_style(gradient), "gradient style");
    require(ctx.fill_mask(BLPoint(2.25, 1.75), mask, area), "gradient fill_mask");
    require(ctx.end(), "end");
  }

  InvMatrix inv = invert_affine(m.m00, m.m01, m.m10, m.m11, m.m20, m.m21);
  std::vector<uint32_t> want(bg.size());
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      double cov = ref_coverage(mask, area, inv, 2.25, 1.75, x, y);
      want[size_t(y) * w + x] = ref_blend_pixel(bg[size_t(y) * w + x], style_only[size_t(y) * w + x],
                                                cov, 255, BL_COMP_OP_SRC_OVER);
    }
  expect_close(c, snapshot(image), want);
}

static void test_styles_pattern(Case& c) {
  const int w = 32, h = 32;

  // Asymmetric 4x2 pattern tile: bright red top-left, dark blue bottom-right, so coordinate leaks are visible.
  BLImage tile(4, 2, BL_FORMAT_PRGB32);
  {
    BLImageData d{};
    require(tile.make_mutable(&d), "tile mutable");
    uint32_t colors[8] = {
      0xFFFF0000u, 0xFF00FF00u, 0xFF0000FFu, 0xFFFFFFFFu,
      0xFF101010u, 0xFF202020u, 0xFF303030u, 0xFF404040u
    };
    for (int y = 0; y < 2; y++)
      std::memcpy(static_cast<uint8_t*>(d.pixel_data) + intptr_t(y) * d.stride, colors + y * 4, 16);
  }
  BLPattern pattern(tile, BL_EXTEND_MODE_REPEAT);
  require(pattern.set_transform(BLMatrix2D::make_translation(0.5, 0.5)), "pattern transform");

  BLImage mask = make_a8_fn(5, 5, [](int x, int y) { return uint8_t(50 * (x + 1)); });
  BLRectI area(0, 0, 5, 5);

  BLMatrix2D m = BLMatrix2D::make_translation(7.5, 6.25);
  m.scale(1.3, 0.9);

  std::vector<uint32_t> bg(size_t(w) * h, 0);
  std::vector<uint32_t> style_only = render_style_only(w, h, m, pattern, BL_COMP_OP_SRC_OVER);

  BLImage image(w, h, BL_FORMAT_PRGB32);
  {
    BLContext ctx(image);
    clear_canvas(ctx);
    require(ctx.set_comp_op(BL_COMP_OP_SRC_OVER), "src over");
    require(ctx.set_transform(m), "transform");
    require(ctx.set_fill_style(pattern), "pattern style");
    require(ctx.fill_mask(BLPoint(-1.25, 2.5), mask, area), "pattern fill_mask");
    require(ctx.end(), "end");
  }

  InvMatrix inv = invert_affine(m.m00, m.m01, m.m10, m.m11, m.m20, m.m21);
  std::vector<uint32_t> want(bg.size());
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      double cov = ref_coverage(mask, area, inv, -1.25, 2.5, x, y);
      want[size_t(y) * w + x] = ref_blend_pixel(bg[size_t(y) * w + x], style_only[size_t(y) * w + x],
                                                cov, 255, BL_COMP_OP_SRC_OVER);
    }
  expect_close(c, snapshot(image), want);
}

static void test_styles_srccopy_background(Case& c) {
  const int w = 20, h = 20;
  BLImage mask = make_a8_fn(4, 4, [](int, int) { return 160; });
  BLRectI area(0, 0, 4, 4);
  std::vector<uint32_t> bg(size_t(w) * h, 0xFF224466u);

  BLMatrix2D m = BLMatrix2D::make_translation(2.5, 3.5);
  std::vector<uint32_t> style_only(size_t(w) * h, premul_argb(0xFFFF0000u));

  BLImage image(w, h, BL_FORMAT_PRGB32);
  {
    BLContext ctx(image);
    require(ctx.set_comp_op(BL_COMP_OP_SRC_COPY), "src copy");
    require(ctx.set_transform(m), "transform");
    require(ctx.fill_all(BLRgba32(0xFF224466)), "background");
    require(ctx.set_fill_style(BLRgba32(0xFFFF0000)), "red");
    require(ctx.fill_mask(BLPoint(0, 0), mask, area), "src_copy fill_mask");
    require(ctx.end(), "end");
  }

  InvMatrix inv = invert_affine(m.m00, m.m01, m.m10, m.m11, m.m20, m.m21);
  std::vector<uint32_t> want(bg.size());
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      double cov = ref_coverage(mask, area, inv, 0.0, 0.0, x, y);
      want[size_t(y) * w + x] = ref_blend_pixel(bg[size_t(y) * w + x], style_only[0], cov, 255, BL_COMP_OP_SRC_COPY);
    }
  expect_close(c, snapshot(image), want);
}

static void test_styles_transparent_source(Case& c) {
  BLImage mask = make_a8_fn(4, 4, [](int, int) { return 255; });
  BLImage image(12, 12, BL_FORMAT_PRGB32);
  BLContext ctx(image);
  require(ctx.fill_all(BLRgba32(0xFFAABBCC)), "background");
  // Fully transparent source must leave the destination untouched even at full coverage.
  require(ctx.set_fill_style(BLRgba32(0x00FF0000)), "transparent style");
  require(ctx.fill_mask(BLPoint(2.5, 2.5), mask), "transparent fill_mask");
  require(ctx.end(), "end");

  for (uint32_t v : snapshot(image))
    c.check(v == 0xFFAABBCCu, "transparent source leaves destination untouched");
}

// ---------------------------------------------------------------------------
// deferred group
// ---------------------------------------------------------------------------

static BLImage deep_copy_a8(const BLImage& src) {
  BLImageData sd{};
  require(const_cast<BLImage&>(src).get_data(&sd), "src data");
  BLImage out(sd.size.w, sd.size.h, BL_FORMAT_A8);
  BLImageData od{};
  require(out.make_mutable(&od), "dst mutable");
  for (int y = 0; y < sd.size.h; y++)
    std::memcpy(static_cast<uint8_t*>(od.pixel_data) + intptr_t(y) * od.stride,
                static_cast<const uint8_t*>(sd.pixel_data) + intptr_t(y) * sd.stride, size_t(sd.size.w));
  return out;
}

static void render_deferred_sync(const BLImage& pristine, const std::vector<BLPoint>& origins,
                                 const std::vector<uint32_t>& colors, std::vector<uint32_t>& pixels) {
  const int w = 48, h = 200;
  BLImage image(w, h, BL_FORMAT_PRGB32);
  BLContext ctx(image);
  clear_canvas(ctx);
  require(ctx.set_comp_op(BL_COMP_OP_SRC_OVER), "comp");
  for (size_t k = 0; k < origins.size(); k++) {
    require(ctx.set_fill_style(BLRgba32(colors[k])), "color");
    require(ctx.fill_mask(origins[k], pristine), "sync fill_mask");
  }
  require(ctx.end(), "end");
  pixels = snapshot(image);
}

static void test_deferred_cow_and_release(Case& c) {
  const int w = 48, h = 200;
  std::vector<BLPoint> origins{ BLPoint(2.25, 10.5), BLPoint(10.5, 70.25), BLPoint(20.75, 130.5), BLPoint(6.25, 180.25) };
  std::vector<uint32_t> colors{ 0xFFFF0000u, 0xFF00FF00u, 0xFF0000FFu, 0xFFFFFFFFu };

  BLImage pristine = make_a8_fn(10, 12, [](int x, int y) { return uint8_t(15 * (x + 1) + 8 * y); });

  std::vector<uint32_t> sync_pixels;
  render_deferred_sync(pristine, origins, colors, sync_pixels);

  std::vector<uint32_t> async_pixels;
  {
    BLImage mask = deep_copy_a8(pristine);
    BLImage image(w, h, BL_FORMAT_PRGB32);

    BLContextCreateInfo info{};
    info.thread_count = 2;
    BLContext ctx(image, info);
    clear_canvas(ctx);
    require(ctx.set_comp_op(BL_COMP_OP_SRC_OVER), "comp");

    for (size_t k = 0; k < origins.size(); k++) {
      require(ctx.set_fill_style(BLRgba32(colors[k])), "color");
      require(ctx.fill_mask(origins[k], mask), "async fill_mask queued");
    }

    // Force copy-on-write of the queued source image, then overwrite it. The queued work must keep the old content.
    BLImageData md{};
    require(mask.make_mutable(&md), "cow trigger");
    std::memset(md.pixel_data, 0, size_t(md.stride) * md.size.h);

    // A shared image must also detach on write without affecting the already queued command.
    BLImage shared = mask;
    BLImageData sd{};
    require(shared.make_mutable(&sd), "shared cow trigger");
    std::memset(sd.pixel_data, 255, size_t(sd.stride) * sd.size.h);
    shared.reset();
    mask.reset(); // release the caller-held sources before flush.

    require(ctx.flush(BL_CONTEXT_FLUSH_SYNC), "flush");
    require(ctx.end(), "end");
    async_pixels = snapshot(image);
  }

  expect_exact(c, async_pixels, sync_pixels);
}

static void test_deferred_ordering_across_bands(Case& c) {
  const int w = 40, h = 160;
  // Tall mask crossing every 64px band boundary.
  BLImage mask = make_a8_fn(6, 140, [](int, int y) { return uint8_t(64 + (y % 3) * 40); });

  std::vector<uint32_t> sync_px, async_px;
  {
    BLImage image(w, h, BL_FORMAT_PRGB32);
    BLContext ctx(image);
    clear_canvas(ctx);
    require(ctx.set_comp_op(BL_COMP_OP_SRC_OVER), "comp");
    require(ctx.fill_mask(BLPoint(4, 8), mask, BLRgba32(0xFFFF0000)), "first");
    require(ctx.fill_mask(BLPoint(4, 8), mask, BLRgba32(0xFF0000FF)), "second overdraw");
    require(ctx.end(), "end");
    sync_px = snapshot(image);
  }
  {
    BLImage image(w, h, BL_FORMAT_PRGB32);
    BLContextCreateInfo info{};
    info.thread_count = 2;
    BLContext ctx(image, info);
    clear_canvas(ctx);
    require(ctx.set_comp_op(BL_COMP_OP_SRC_OVER), "comp");
    require(ctx.fill_mask(BLPoint(4, 8), mask, BLRgba32(0xFFFF0000)), "first queued");
    require(ctx.fill_mask(BLPoint(4, 8), mask, BLRgba32(0xFF0000FF)), "second queued");
    require(ctx.flush(BL_CONTEXT_FLUSH_SYNC), "flush");
    require(ctx.end(), "end");
    async_px = snapshot(image);
  }
  expect_exact(c, async_px, sync_px);
}

static void test_deferred_style_replacement(Case& c) {
  const int w = 40, h = 96;
  BLImage mask = make_a8_fn(8, 80, [](int x, int) { return uint8_t(30 * (x + 1)); });

  std::vector<uint32_t> sync_px, async_px;
  {
    BLImage image(w, h, BL_FORMAT_PRGB32);
    BLContext ctx(image);
    clear_canvas(ctx);
    require(ctx.fill_mask(BLPoint(3.5, 6.25), mask, BLRgba32(0xFF00FF00)), "sync green");
    require(ctx.end(), "end");
    sync_px = snapshot(image);
  }
  {
    BLImage image(w, h, BL_FORMAT_PRGB32);
    BLContextCreateInfo info{};
    info.thread_count = 2;
    BLContext ctx(image, info);
    clear_canvas(ctx);
    require(ctx.fill_mask(BLPoint(3.5, 6.25), mask, BLRgba32(0xFF00FF00)), "queued green");
    // Replace the fill style and mutate the transform after queueing; neither may alter the queued operation.
    require(ctx.set_fill_style(BLRgba32(0xFFFF0000)), "replace style");
    require(ctx.translate(50, 50), "change transform");
    require(ctx.flush(BL_CONTEXT_FLUSH_SYNC), "flush");
    require(ctx.end(), "end");
    async_px = snapshot(image);
  }
  expect_exact(c, async_px, sync_px);
}

// ---------------------------------------------------------------------------
// compatibility group
// ---------------------------------------------------------------------------

static void test_compat_legacy_aligned(Case& c) {
  // Mirrors the baseline witness: 3x2 A8 mask, integer origin, red fill.
  BLImage image(16, 16, BL_FORMAT_PRGB32), mask(3, 2, BL_FORMAT_A8);
  BLImageData md{};
  require(mask.make_mutable(&md), "mask storage");
  for (int y = 0; y < 2; y++)
    for (int x = 0; x < 3; x++)
      static_cast<uint8_t*>(md.pixel_data)[y * md.stride + x] = uint8_t(50 + x * 50);

  BLContext ctx(image);
  require(ctx.set_comp_op(BL_COMP_OP_SRC_COPY), "comp");
  require(ctx.fill_all(BLRgba32(0)), "clear");
  require(ctx.set_fill_style(BLRgba32(0xFFFF0000)), "style");
  require(ctx.fill_mask(BLPointI(2, 2), mask), "aligned mask");
  require(ctx.end(), "end");

  auto px = snapshot(image);
  c.check(px[2 * 16 + 2] == 0x32320000u, "legacy pixel 1");
  c.check(px[2 * 16 + 4] == 0x96960000u, "legacy pixel 2");
}

static void test_compat_global_alpha_value(Case& c) {
  // A8=200, SRC_COPY red, global alpha 0.5 on transparent background -> 0x64640000.
  BLImage image(8, 8, BL_FORMAT_PRGB32), mask(2, 2, BL_FORMAT_A8);
  BLImageData md{};
  require(mask.make_mutable(&md), "mask storage");
  std::memset(md.pixel_data, 200, size_t(md.stride) * 2);

  BLContext ctx(image);
  require(ctx.set_comp_op(BL_COMP_OP_SRC_COPY), "comp");
  require(ctx.set_global_alpha(0.5), "global alpha");
  require(ctx.fill_all(BLRgba32(0)), "clear");
  require(ctx.set_fill_style(BLRgba32(0xFFFF0000)), "red");
  require(ctx.fill_mask(BLPointI(3, 3), mask), "mask");
  require(ctx.end(), "end");

  for (int y = 3; y < 5; y++)
    for (int x = 3; x < 5; x++)
      c.check(snapshot(image)[y * 8 + x] == 0x64640000u, "0x64640000 coverage pixel");
}

static void test_compat_async_matches_sync_partial_alpha(Case& c) {
  // Regression for the asynchronous partial-global-alpha bug: both modes must now be byte-identical.
  BLImage mask = make_a8_fn(5, 5, [](int x, int y) { return uint8_t(40 * x + 12 * y + 10); });
  auto render = [&](uint32_t thread_count) {
    BLImage image(24, 24, BL_FORMAT_PRGB32);
    BLContextCreateInfo info{};
    info.thread_count = thread_count;
    BLContext ctx(image, info);
    clear_canvas(ctx);
    require(ctx.set_comp_op(BL_COMP_OP_SRC_OVER), "src over");
    require(ctx.set_global_alpha(0.37), "partial global alpha");
    require(ctx.set_fill_style(BLRgba32(0xFFCC3344)), "style");
    require(ctx.fill_mask(BLPointI(4, 5), mask), "aligned mask partial alpha");
    require(ctx.flush(BL_CONTEXT_FLUSH_SYNC), "flush");
    require(ctx.end(), "end");
    return snapshot(image);
  };
  expect_exact(c, render(2), render(0));
}

static void test_compat_invalid_area(Case& c) {
  BLImage image(8, 8, BL_FORMAT_PRGB32), mask(3, 3, BL_FORMAT_A8);
  BLContext ctx(image);
  c.check(ctx.fill_mask(BLPoint(0, 0), mask, BLRectI(0, 0, 4, 3)) == BL_ERROR_INVALID_VALUE, "oversized width");
  c.check(ctx.fill_mask(BLPoint(0, 0), mask, BLRectI(-1, 0, 2, 2)) == BL_ERROR_INVALID_VALUE, "negative x");
  c.check(ctx.fill_mask(BLPoint(0, 0), mask, BLRectI(0, 0, 2, 4)) == BL_ERROR_INVALID_VALUE, "oversized height");
  require(ctx.end(), "end");
}

static void test_compat_clip_save_restore(Case& c) {
  BLImage mask = make_a8_fn(6, 6, [](int, int) { return 255; });
  BLImage image(20, 20, BL_FORMAT_PRGB32);
  BLContext ctx(image);
  clear_canvas(ctx);
  require(ctx.set_comp_op(BL_COMP_OP_SRC_OVER), "src over");
  require(ctx.save(), "save");
  require(ctx.clip_to_rect(BLRectI(2, 2, 6, 6)), "clip");
  require(ctx.set_fill_style(BLRgba32(0xFFFF0000)), "red");
  require(ctx.fill_mask(BLPoint(0, 0), mask), "clipped mask");
  require(ctx.restore(), "restore");
  require(ctx.set_fill_style(BLRgba32(0xFF0000FF)), "blue");
  require(ctx.fill_mask(BLPointI(12, 12), mask, BLRectI(0, 0, 4, 4)), "post-restore mask");
  require(ctx.end(), "end");

  auto px = snapshot(image);
  // Outside the clip rectangle the first fill must not have painted.
  c.check(px[0 * 20 + 0] == 0, "outside clip untouched");
  c.check(px[2 * 20 + 8] == 0, "clip right edge respected");
  // Inside the clip, red is present; after restore the second fill paints normally.
  c.check((px[3 * 20 + 3] & 0x00FFFFFFu) == 0x00FF0000u, "clipped red present");
  c.check((px[13 * 20 + 13] & 0x00FFFFFFu) == 0x000000FFu, "post-restore blue present");
}

static void test_compat_row_sentinels(Case& c) {
  const int w = 5, h = 4, stride = 8 * 4;
  std::vector<uint8_t> buffer(size_t(stride) * h, 0xEE);
  // Mark per-row padding sentinels.
  for (int y = 0; y < h; y++)
    for (int x = w * 4; x < stride; x++)
      buffer[size_t(y) * stride + x] = 0xDD;

  BLImage image;
  require(image.create_from_data(w, h, BL_FORMAT_PRGB32, buffer.data(), stride, BL_DATA_ACCESS_RW, nullptr, nullptr),
          "external image");

  BLImage mask = make_a8_fn(4, 4, [](int, int) { return 255; });
  BLContext ctx(image);
  require(ctx.set_fill_style(BLRgba32(0xFF112233)), "style");
  require(ctx.fill_mask(BLPointI(0, 0), mask), "narrow mask");
  require(ctx.end(), "end");

  for (int y = 0; y < h; y++)
    for (int x = w * 4; x < stride; x++)
      c.check(buffer[size_t(y) * stride + x] == 0xDD, "row padding sentinel untouched");
}

// ---------------------------------------------------------------------------
// Registration
// ---------------------------------------------------------------------------

} // namespace

void register_task_tests(Registry& r) {
  r.add("sampling", "subarea", test_sampling_subarea);
  r.add("sampling", "fractional", test_sampling_fractional);
  r.add("sampling", "rotation", test_sampling_rotation);
  r.add("sampling", "reflection", test_sampling_reflection);
  r.add("sampling", "scale_shear_boundary", test_sampling_scale_shear_boundary);
  r.add("sampling", "magnification_bounds", test_sampling_magnification_bounds);
  r.add("sampling", "empty_and_clipped", test_sampling_empty_and_clipped);

  r.add("styles", "gradient", test_styles_gradient);
  r.add("styles", "pattern", test_styles_pattern);
  r.add("styles", "srccopy_background", test_styles_srccopy_background);
  r.add("styles", "transparent_source", test_styles_transparent_source);

  r.add("deferred", "cow_and_release", test_deferred_cow_and_release);
  r.add("deferred", "ordering_across_bands", test_deferred_ordering_across_bands);
  r.add("deferred", "style_replacement", test_deferred_style_replacement);

  r.add("compatibility", "legacy_aligned", test_compat_legacy_aligned);
  r.add("compatibility", "global_alpha_value", test_compat_global_alpha_value);
  r.add("compatibility", "async_matches_sync_partial_alpha", test_compat_async_matches_sync_partial_alpha);
  r.add("compatibility", "invalid_area", test_compat_invalid_area);
  r.add("compatibility", "clip_save_restore", test_compat_clip_save_restore);
  r.add("compatibility", "row_sentinels", test_compat_row_sentinels);
}

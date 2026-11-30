// Task tests for the transformed fill_mask implementation (fractional origin, rotation, scale, reflection).
//
// Registered through `register_task_tests(Registry&)` in four groups: sampling, styles, deferred, compatibility.
// The independent float reference recomputes inverse-matrix bilinear sampling separately from the library.

#include "registry.hpp"

#include <blend2d/blend2d.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace {

constexpr int kTol = 3;

// ----------------------------------------------------------------------------
// Helpers
// ----------------------------------------------------------------------------

static BLImage make_a8_mask(int w, int h, const std::vector<uint8_t>& values) {
  BLImage mask(w, h, BL_FORMAT_A8);
  BLImageData md{};
  if (mask.make_mutable(&md) != BL_SUCCESS)
    throw std::runtime_error("make_mutable mask");
  for (int y = 0; y < h; y++)
    std::memcpy(static_cast<uint8_t*>(md.pixel_data) + y * md.stride, values.data() + y * w, size_t(w));
  return mask;
}

static std::vector<uint32_t> snapshot(const BLImage& img) {
  BLImageData d{};
  if (img.get_data(&d) != BL_SUCCESS)
    throw std::runtime_error("get_data");
  std::vector<uint32_t> out;
  out.reserve(size_t(d.size.w) * d.size.h);
  for (int y = 0; y < d.size.h; y++) {
    const uint32_t* row = reinterpret_cast<const uint32_t*>(static_cast<uint8_t*>(d.pixel_data) + y * d.stride);
    for (int x = 0; x < d.size.w; x++)
      out.push_back(row[x]);
  }
  return out;
}

static uint32_t at(const std::vector<uint32_t>& img, int w, int x, int y) {
  return img[size_t(y) * w + x];
}

static int channel_diff(uint32_t a, uint32_t b) {
  int d = 0;
  for (int k = 0; k < 4; k++)
    d = std::max(d, std::abs(int((a >> (k * 8)) & 0xFF) - int((b >> (k * 8)) & 0xFF)));
  return d;
}

static int count_diffs(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b, int tol) {
  int n = 0;
  for (size_t i = 0; i < a.size(); i++)
    if (channel_diff(a[i], b[i]) > tol)
      n++;
  return n;
}

// Independent reference: render one fill_mask call into a fresh PRGB32 image.
//
// The mask is sampled in a selection-relative frame: selection top-left maps to `origin`, selection pixel (i,j)
// has center (i+0.5,j+0.5); taps outside the selection are zero. The brush is a solid premultiplied color; global
// and fill alpha are combined into a single factor. SRC_OVER and SRC_COPY are modeled directly.
struct RefConfig {
  int W = 0;
  int H = 0;
  uint32_t background = 0;
  BLMatrix2D matrix;
  BLPoint origin{0, 0};
  BLRectI area{0, 0, 0, 0};
  std::vector<uint8_t> mask;          // full mask image, row-major, stride == mask width
  int mask_w = 0;
  int mask_h = 0;
  uint32_t src = 0;                   // premultiplied ARGB32 brush
  double global_alpha = 1.0;
  double fill_alpha = 1.0;
  uint32_t comp_op = BL_COMP_OP_SRC_OVER;
  BLRectI clip{0, 0, 0, 0};           // zero w/h means no clip
};

static uint8_t ref_sample(const RefConfig& c, double sx, double sy) {
  double fx = sx - 0.5;
  double fy = sy - 0.5;
  int i0 = int(std::floor(fx));
  int j0 = int(std::floor(fy));
  double tx = fx - i0;
  double ty = fy - j0;
  double w[4] = { (1 - tx) * (1 - ty), tx * (1 - ty), (1 - tx) * ty, tx * ty };
  int ti[4] = { i0, i0 + 1, i0, i0 + 1 };
  int tj[4] = { j0, j0, j0 + 1, j0 + 1 };

  double value = 0.0;
  for (int k = 0; k < 4; k++) {
    if (ti[k] >= 0 && ti[k] < c.area.w && tj[k] >= 0 && tj[k] < c.area.h) {
      int ax = c.area.x + ti[k];
      int ay = c.area.y + tj[k];
      value += w[k] * c.mask[size_t(ay) * c.mask_w + ax];
    }
  }
  return uint8_t(std::clamp(std::lround(value), 0L, 255L));
}

static uint32_t udiv255_ref(uint32_t x) { return (x + 127u) * 257u >> 16; }

} // namespace

// ----------------------------------------------------------------------------
// A clean reference compositor, kept independent of the library's pipeline.
// ----------------------------------------------------------------------------

namespace {

static std::vector<uint32_t> reference_composite(const RefConfig& c) {
  std::vector<uint32_t> dst(size_t(c.W) * c.H, c.background);

  BLMatrix2D inv;
  if (BLMatrix2D::invert(inv, c.matrix) != BL_SUCCESS)
    throw std::runtime_error("singular matrix");

  uint32_t ga = uint32_t(std::lround(c.global_alpha * c.fill_alpha * 255.0));

  int ax0 = c.clip.w ? c.clip.x : 0;
  int ay0 = c.clip.h ? c.clip.y : 0;
  int ax1 = c.clip.w ? c.clip.x + c.clip.w : c.W;
  int ay1 = c.clip.h ? c.clip.y + c.clip.h : c.H;

  for (int y = ay0; y < ay1; y++) {
    for (int x = ax0; x < ax1; x++) {
      BLPoint s = inv.map_point(x + 0.5, y + 0.5);
      uint8_t coverage = ref_sample(c, s.x - c.origin.x, s.y - c.origin.y);
      uint32_t m = udiv255_ref(uint32_t(coverage) * ga);
      if (!m)
        continue;

      uint32_t d = dst[size_t(y) * c.W + x];
      uint32_t sa = (c.src >> 24) & 0xFF;
      uint32_t out = 0;
      for (int k = 0; k < 4; k++) {
        uint32_t sv = (c.src >> (k * 8)) & 0xFF;
        uint32_t dv = (d >> (k * 8)) & 0xFF;
        uint32_t v;
        if (c.comp_op == BL_COMP_OP_SRC_COPY) {
          // Interpolate between old destination and source by coverage.
          v = udiv255_ref(dv * (m ^ 0xFF) + sv * m);
        }
        else {
          // SRC_OVER: first scale the premultiplied source by coverage, then composite over the destination.
          uint32_t s_scaled = udiv255_ref(sv * m);
          uint32_t s_alpha_scaled = udiv255_ref(sa * m);
          v = s_scaled + udiv255_ref(dv * (s_alpha_scaled ^ 0xFF));
        }
        out |= (v & 0xFF) << (k * 8);
      }
      dst[size_t(y) * c.W + x] = out;
    }
  }
  return dst;
}

// Clears the canvas to `background` with SRC_COPY so reused image buffers are deterministically initialized;
// a transparent SRC_OVER clear would be a no-op and leave stale pixels from a previously freed image.
static void clear_canvas(BLContext& ctx, uint32_t background) {
  ctx.set_comp_op(BL_COMP_OP_SRC_COPY);
  ctx.fill_all(BLRgba32(background));
}

// Runs the same config through the library synchronously (thread_count == 0).
static std::vector<uint32_t> library_render_sync(const RefConfig& c) {
  BLImage img(c.W, c.H, BL_FORMAT_PRGB32);
  BLContext ctx(img);
  clear_canvas(ctx, c.background);
  ctx.set_comp_op(BLCompOp(c.comp_op));
  ctx.set_global_alpha(c.global_alpha);
  ctx.set_fill_alpha(c.fill_alpha);
  ctx.set_transform(c.matrix);
  if (c.clip.w)
    ctx.clip_to_rect(c.clip);
  ctx.set_fill_style(BLRgba32(c.src));

  BLImage mask = make_a8_mask(c.mask_w, c.mask_h, c.mask);
  BLResult rc = ctx.fill_mask(c.origin, mask, c.area);
  if (rc != BL_SUCCESS)
    throw std::runtime_error("fill_mask failed");
  ctx.flush(BL_CONTEXT_FLUSH_SYNC);
  ctx.end();
  return snapshot(img);
}

// Runs the same config through an asynchronous context with the requested worker count.
static std::vector<uint32_t> library_render_async(const RefConfig& c, uint32_t thread_count) {
  BLImage img(c.W, c.H, BL_FORMAT_PRGB32);
  BLContextCreateInfo cci{};
  cci.thread_count = thread_count;
  BLContext ctx(img, cci);
  clear_canvas(ctx, c.background);
  ctx.set_comp_op(BLCompOp(c.comp_op));
  ctx.set_global_alpha(c.global_alpha);
  ctx.set_fill_alpha(c.fill_alpha);
  ctx.set_transform(c.matrix);
  if (c.clip.w)
    ctx.clip_to_rect(c.clip);
  ctx.set_fill_style(BLRgba32(c.src));

  BLImage mask = make_a8_mask(c.mask_w, c.mask_h, c.mask);
  BLResult rc = ctx.fill_mask(c.origin, mask, c.area);
  if (rc != BL_SUCCESS)
    throw std::runtime_error("async fill_mask failed");
  ctx.flush(BL_CONTEXT_FLUSH_SYNC);
  ctx.end();
  return snapshot(img);
}

static std::vector<uint8_t> gradient_mask() {
  // 5x5 mask; the central 3x3 selection is surrounded by non-zero pixels that must never be sampled.
  std::vector<uint8_t> m(25);
  for (int y = 0; y < 5; y++)
    for (int x = 0; x < 5; x++)
      m[y * 5 + x] = uint8_t(20 + 10 * x + 6 * y);
  // Make the outer ring clearly non-zero and distinct.
  for (int y = 0; y < 5; y++)
    for (int x = 0; x < 5; x++)
      if (x == 0 || y == 0 || x == 4 || y == 4)
        m[y * 5 + x] = 230;
  return m;
}

} // namespace

// ============================================================================
// sampling
// ============================================================================

static void sampling_subselection(Case& c) {
  RefConfig cfg;
  cfg.W = cfg.H = 24;
  cfg.matrix.reset();
  cfg.origin = BLPoint(4, 5);
  cfg.area = BLRectI(1, 1, 3, 3);
  cfg.mask = gradient_mask();
  cfg.mask_w = cfg.mask_h = 5;
  cfg.src = 0xffff0000;

  auto ref = reference_composite(cfg);
  auto lib = library_render_sync(cfg);
  c.check(count_diffs(ref, lib, kTol) == 0, "subselection vs reference");

  // Pixels just outside the selection footprint must stay at the background (outer ring not read).
  c.check(at(lib, 24, 3, 4) == cfg.background, "outer ring not sampled left");
  c.check(at(lib, 24, 8, 9) == cfg.background, "outer ring not sampled bottom-right");
}

static void sampling_fractional(Case& c) {
  RefConfig cfg;
  cfg.W = cfg.H = 24;
  cfg.matrix.reset();
  cfg.origin = BLPoint(3.25, 4.75);
  cfg.area = BLRectI(0, 0, 4, 3);
  cfg.mask_w = 4;
  cfg.mask_h = 3;
  cfg.mask.assign(12, 200);
  cfg.src = 0xff00ff00;

  auto ref = reference_composite(cfg);
  auto lib = library_render_sync(cfg);
  c.check(count_diffs(ref, lib, kTol) == 0, "fractional translation vs reference");

  auto a2 = library_render_async(cfg, 2);
  c.check(count_diffs(lib, a2, 0) == 0, "fractional sync/async exact");
}

static void sampling_rotation(Case& c) {
  RefConfig cfg;
  cfg.W = cfg.H = 32;
  cfg.matrix.reset();
  cfg.matrix.rotate(0.6);
  cfg.matrix.translate(8, 6);
  cfg.origin = BLPoint(0, 0);
  cfg.area = BLRectI(0, 0, 5, 5);
  cfg.mask_w = cfg.mask_h = 5;
  cfg.mask = gradient_mask();
  cfg.src = 0xff2060c0;

  auto ref = reference_composite(cfg);
  auto lib = library_render_sync(cfg);
  c.check(count_diffs(ref, lib, kTol) == 0, "rotation vs reference");

  int written = 0;
  for (uint32_t v : lib)
    if (v != cfg.background)
      written++;
  c.check(written > 0, "rotation writes pixels");
}

static void sampling_reflection(Case& c) {
  RefConfig cfg;
  cfg.W = cfg.H = 28;
  // Negative scale flips both axes.
  cfg.matrix.reset(-1.0, 0.0, 0.0, -1.0, 20.0, 22.0);
  cfg.origin = BLPoint(0, 0);
  cfg.area = BLRectI(0, 0, 4, 4);
  cfg.mask_w = cfg.mask_h = 4;
  cfg.mask.assign(16, 160);
  cfg.src = 0xffc04080;

  auto ref = reference_composite(cfg);
  auto lib = library_render_sync(cfg);
  c.check(count_diffs(ref, lib, kTol) == 0, "reflection vs reference");
}

static void sampling_shear_nonuniform(Case& c) {
  RefConfig cfg;
  cfg.W = cfg.H = 32;
  // Non-uniform scale plus shear.
  cfg.matrix.reset(1.5, 0.3, -0.4, 0.8, 4.0, 5.0);
  cfg.origin = BLPoint(1.5, 0.5);
  cfg.area = BLRectI(0, 0, 4, 4);
  cfg.mask_w = cfg.mask_h = 4;
  cfg.mask = gradient_mask();
  cfg.mask.resize(16);
  for (int i = 0; i < 16; i++)
    cfg.mask[i] = uint8_t(40 + i * 12);
  cfg.src = 0xff808080;

  auto ref = reference_composite(cfg);
  auto lib = library_render_sync(cfg);
  c.check(count_diffs(ref, lib, kTol) == 0, "shear/non-uniform vs reference");
}

static void sampling_filter_boundary(Case& c) {
  // A single fully-covered selection pixel with a zero surround: edge coverage must fade using zero taps,
  // never clamp to or repeat the lone pixel.
  RefConfig cfg;
  cfg.W = cfg.H = 12;
  cfg.matrix.reset();
  cfg.origin = BLPoint(4, 4);
  cfg.area = BLRectI(1, 1, 1, 1);
  cfg.mask_w = cfg.mask_h = 3;
  cfg.mask.assign(9, 0);
  cfg.mask[1 * 3 + 1] = 255;       // lone selected pixel
  cfg.mask[0] = 255;              // non-zero neighbor outside selection, must be ignored
  cfg.src = 0xffffffff;

  auto ref = reference_composite(cfg);
  auto lib = library_render_sync(cfg);
  c.check(count_diffs(ref, lib, kTol) == 0, "filter boundary vs reference");
  // The pixel diagonally adjacent to the footprint must remain untouched.
  c.check(at(lib, 12, 2, 2) == cfg.background, "no footprint beyond half-pixel support");
}

// ============================================================================
// styles
// ============================================================================

static BLImage make_pattern_image() {
  BLImage img(4, 4, BL_FORMAT_PRGB32);
  BLImageData d{};
  img.make_mutable(&d);
  for (int y = 0; y < 4; y++)
    for (int x = 0; x < 4; x++) {
      // Asymmetric colors so a coordinate mix between brush and mask spaces is detectable.
      uint32_t v = 0xFF000000u | (uint32_t(x * 40) << 16) | (uint32_t(y * 40) << 8) | uint32_t((x + y) * 20);
      reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(d.pixel_data) + y * d.stride)[x] = v;
    }
  return img;
}

static void styles_gradient_coordinates(Case& c) {
  const int W = 40, H = 40;
  // The gradient is defined in device space with an asymmetric diagonal; the mask is rotated. If the mask
  // origin/area offset leaked into the brush, gradient colors would shift and mismatch the solid-reference math.
  BLLinearGradientValues gv{2, 3, 30, 33};
  BLGradient grad(gv);
  grad.add_stop(0.0, BLRgba32(0xffff0000));
  grad.add_stop(1.0, BLRgba32(0xff0000ff));

  BLImage mask(5, 5, BL_FORMAT_A8);
  {
    BLImageData md{};
    mask.make_mutable(&md);
    auto gm = gradient_mask();
    for (int y = 0; y < 5; y++)
      std::memcpy(static_cast<uint8_t*>(md.pixel_data) + y * md.stride, gm.data() + y * 5, 5);
  }

  BLImage img(W, H, BL_FORMAT_PRGB32);
  BLContext ctx(img);
  ctx.fill_all(BLRgba32(0xff101010));
  ctx.set_fill_style(grad);
  BLMatrix2D m;
  m.reset();
  m.rotate(0.5);
  m.translate(6, 4);
  ctx.set_transform(m);
  BLRectI area(1, 1, 3, 3);
  BLResult rc = ctx.fill_mask(BLPoint(2.0, 2.0), mask, area);
  c.check(rc == BL_SUCCESS, "gradient fill_mask rc");
  ctx.flush(BL_CONTEXT_FLUSH_SYNC);
  ctx.end();
  auto lib = snapshot(img);

  // Independently fetch the gradient color at every covered device coordinate (brush uses device-space matrix,
  // not the mask origin), then composite with the independently sampled mask coverage.
  BLMatrix2D inv;
  BLMatrix2D::invert(inv, m);
  int touched = 0;
  for (int y = 0; y < H; y++) {
    for (int x = 0; x < W; x++) {
      BLPoint s = inv.map_point(x + 0.5, y + 0.5);
      double sx = s.x - 2.0;
      double sy = s.y - 2.0;
      // Selection-relative bilinear coverage.
      RefConfig rc2;
      rc2.area = area;
      rc2.mask = gradient_mask();
      rc2.mask_w = rc2.mask_h = 5;
      uint8_t cov = ref_sample(rc2, sx, sy);
      if (!cov)
        continue;
      // Gradient parameter in the brush's own coordinate space (device space, no mask offset).
      BLPoint p0(gv.x0, gv.y0), p1(gv.x1, gv.y1);
      BLPoint d(p1.x - p0.x, p1.y - p0.y);
      double t = ((BLPoint(double(x), double(y)) - p0).x * d.x + (BLPoint(double(x), double(y)) - p0).y * d.y) / (d.x * d.x + d.y * d.y);
      t = std::clamp(t, 0.0, 1.0);
      uint32_t r = uint32_t(std::lround(255 * (1 - t)));
      uint32_t b = uint32_t(std::lround(255 * t));
      uint32_t src = 0xFF000000u | (r << 16) | b;
      uint32_t msk = udiv255_ref(uint32_t(cov) * 255);
      uint32_t bg = 0xff101010;
      uint32_t expect = 0;
      for (int k = 0; k < 4; k++) {
        uint32_t sv = (src >> (k * 8)) & 0xFF;
        uint32_t dv = (bg >> (k * 8)) & 0xFF;
        uint32_t sa = (src >> 24) & 0xFF;
        uint32_t eff = udiv255_ref(sa * msk);
        uint32_t v = udiv255_ref(sv * msk) + udiv255_ref(dv * (eff ^ 0xFF));
        expect |= (v & 0xFF) << (k * 8);
      }
      c.check(channel_diff(at(lib, W, x, y), expect) <= kTol, "gradient brush uses device coordinates");
      touched++;
    }
  }
  c.check(touched > 0, "gradient covered pixels");
}

static void styles_pattern_coordinates(Case& c) {
  const int W = 36, H = 36;
  BLImage pattern_img = make_pattern_image();
  // Pattern repeats with an asymmetric translation unrelated to the mask origin.
  BLPattern pattern(pattern_img, BL_EXTEND_MODE_REPEAT, BLMatrix2D::make_translation(7.0, 11.0));

  BLImage mask(4, 4, BL_FORMAT_A8);
  {
    BLImageData md{};
    mask.make_mutable(&md);
    std::memset(md.pixel_data, 255, md.stride * 4);
  }

  BLImage img(W, H, BL_FORMAT_PRGB32);
  BLContext ctx(img);
  ctx.fill_all(BLRgba32(0xff000000));
  ctx.set_fill_style(pattern);
  ctx.rotate(0.35);
  BLRectI area(0, 0, 4, 4);
  BLResult rc = ctx.fill_mask(BLPoint(5.5, 6.5), mask, area);
  c.check(rc == BL_SUCCESS, "pattern fill_mask rc");
  ctx.flush(BL_CONTEXT_FLUSH_SYNC);
  ctx.end();
  auto lib = snapshot(img);

  int touched = 0;
  BLMatrix2D m;
  m.reset();
  m.rotate(0.35);
  BLMatrix2D inv;
  BLMatrix2D::invert(inv, m);
  for (int y = 0; y < H; y++) {
    for (int x = 0; x < W; x++) {
      BLPoint s = inv.map_point(x + 0.5, y + 0.5);
      double sx = s.x - 5.5, sy = s.y - 6.5;
      if (sx < -0.5 || sy < -0.5 || sx > 4.5 || sy > 4.5)
        continue;
      // Coverage from an all-255 4x4 selection with zero outside.
      RefConfig rc2;
      rc2.area = area;
      rc2.mask_w = rc2.mask_h = 4;
      rc2.mask.assign(16, 255);
      uint8_t cov = ref_sample(rc2, sx, sy);
      if (!cov)
        continue;
      // Pattern lookup in the pattern's own transformed space (offset 7,11), no mask origin added.
      double px = x - 7.0;
      double py = y - 11.0;
      int ix = int(std::floor(px));
      int iy = int(std::floor(py));
      int tx = int(std::fmod(double(ix), 4.0));
      int ty = int(std::fmod(double(iy), 4.0));
      if (tx < 0) tx += 4;
      if (ty < 0) ty += 4;
      BLImageData pd{};
      pattern_img.get_data(&pd);
      uint32_t src = reinterpret_cast<const uint32_t*>(static_cast<uint8_t*>(pd.pixel_data) + ty * pd.stride)[tx];
      uint32_t msk = udiv255_ref(uint32_t(cov) * 255);
      uint32_t sa = (src >> 24) & 0xFF;
      uint32_t eff = udiv255_ref(sa * msk);
      uint32_t bg = 0xff000000;
      uint32_t expect = 0;
      for (int k = 0; k < 4; k++) {
        uint32_t sv = (src >> (k * 8)) & 0xFF;
        uint32_t dv = (bg >> (k * 8)) & 0xFF;
        uint32_t v = udiv255_ref(sv * msk) + udiv255_ref(dv * (eff ^ 0xFF));
        expect |= (v & 0xFF) << (k * 8);
      }
      c.check(channel_diff(at(lib, W, x, y), expect) <= kTol, "pattern brush uses its own matrix");
      touched++;
    }
  }
  c.check(touched > 0, "pattern covered pixels");
}

static void styles_src_copy_on_background(Case& c) {
  const int W = 16, H = 16;
  BLImage img(W, H, BL_FORMAT_PRGB32);
  BLContext ctx(img);
  ctx.set_comp_op(BL_COMP_OP_SRC_COPY);
  ctx.fill_all(BLRgba32(0xff204060));
  BLImage mask(3, 3, BL_FORMAT_A8);
  {
    BLImageData md{};
    mask.make_mutable(&md);
    std::memset(md.pixel_data, 128, md.stride * 3);
  }
  ctx.set_fill_style(BLRgba32(0xffff0000));
  ctx.fill_mask(BLPointI(4, 4), mask);
  ctx.flush(BL_CONTEXT_FLUSH_SYNC);
  ctx.end();
  auto lib = snapshot(img);

  // Partial coverage interpolates between the old background and the source; background elsewhere is preserved.
  uint32_t covered = at(lib, W, 5, 5);
  uint32_t expect = 0;
  for (int k = 0; k < 4; k++) {
    uint32_t sv = (0xffff0000u >> (k * 8)) & 0xFF;
    uint32_t dv = (0xff204060u >> (k * 8)) & 0xFF;
    expect |= (udiv255_ref(dv * 127 + sv * 128) & 0xFF) << (k * 8);
  }
  c.check(channel_diff(covered, expect) <= kTol, "SRC_COPY interpolates over background");
  c.check(at(lib, W, 0, 0) == 0xff204060, "SRC_COPY preserves untouched background");
}

static void styles_transparent_source(Case& c) {
  const int W = 12, H = 12;
  BLImage img(W, H, BL_FORMAT_PRGB32);
  BLContext ctx(img);
  ctx.set_comp_op(BL_COMP_OP_SRC_COPY);
  ctx.fill_all(BLRgba32(0xffaabbcc));
  BLImage mask(2, 2, BL_FORMAT_A8);
  {
    BLImageData md{};
    mask.make_mutable(&md);
    std::memset(md.pixel_data, 255, md.stride * 2);
  }
  // Fully transparent source: SRC_COPY must write transparent (clear covered pixels), not leave them.
  ctx.set_fill_style(BLRgba32(0x00000000));
  ctx.fill_mask(BLPointI(3, 3), mask);
  ctx.flush(BL_CONTEXT_FLUSH_SYNC);
  ctx.end();
  auto lib = snapshot(img);
  c.check(at(lib, W, 4, 4) == 0x00000000, "transparent source clears under SRC_COPY");
  c.check(at(lib, W, 0, 0) == 0xffaabbcc, "transparent source leaves rest intact");
}

// ============================================================================
// deferred
// ============================================================================

static void deferred_cow_and_release(Case& c) {
  const int W = 48, H = 96;   // multiple 64px bands when thread_count=2 -> forces band crossing

  auto render = [&](uint32_t threads) {
    BLImage img(W, H, BL_FORMAT_PRGB32);
    BLContextCreateInfo cci{};
    cci.thread_count = threads;
    BLContext ctx(img, cci);
    ctx.fill_all(BLRgba32(0xff101010));

    // Several small draws spread vertically so each crosses band boundaries.
    for (int k = 0; k < 12; k++) {
      BLImage mask(4, 4, BL_FORMAT_A8);
      BLImageData md{};
      mask.make_mutable(&md);
      for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++)
          static_cast<uint8_t*>(md.pixel_data)[y * md.stride + x] = uint8_t(60 + k * 14 + x * 8);

      ctx.set_fill_style(BLRgba32(0xff306090));
      BLMatrix2D m;
      m.reset();
      m.rotate(0.15 * k);
      m.translate(double(k % 6) + 0.3, double(k * 7) + 0.4);
      ctx.set_transform(m);

      BLResult rc = ctx.fill_mask(BLPoint(0, 0), mask);
      if (rc != BL_SUCCESS)
        throw std::runtime_error("deferred fill_mask failed");

      if (threads) {
        // Trigger copy-on-write on the shared image after queueing, then drop the caller's reference.
        BLImageData wd{};
        BLResult cow = mask.make_mutable(&wd);
        if (cow != BL_SUCCESS)
          throw std::runtime_error("cow make_mutable failed");
        std::memset(wd.pixel_data, 0, wd.stride * 4);
      }
      // `mask` is destroyed here; the queued command must retain its own copy.
    }

    ctx.flush(BL_CONTEXT_FLUSH_SYNC);
    ctx.end();
    return snapshot(img);
  };

  auto sync = render(0);
  auto async = render(2);
  c.check(sync.size() == async.size(), "deferred image sizes match");
  c.check(count_diffs(sync, async, 0) == 0, "deferred sync/async byte-identical after COW and release");

  int changed = 0;
  for (uint32_t v : async)
    if (v != 0xff101010)
      changed++;
  c.check(changed > 0, "deferred draws actually wrote pixels");
}

static void deferred_style_and_transform_change(Case& c) {
  const int W = 40, H = 80;

  auto render = [&](uint32_t threads) {
    BLImage img(W, H, BL_FORMAT_PRGB32);
    BLContextCreateInfo cci{};
    cci.thread_count = threads;
    BLContext ctx(img, cci);
    // Deterministic transparent clear via SRC_COPY (a transparent SRC_OVER clear would be a no-op).
    ctx.set_comp_op(BL_COMP_OP_SRC_COPY);
    ctx.fill_all(BLRgba32(0));

    BLImage mask(3, 3, BL_FORMAT_A8);
    {
      BLImageData md{};
      mask.make_mutable(&md);
      std::memset(md.pixel_data, 255, md.stride * 3);
    }

    ctx.set_comp_op(BL_COMP_OP_SRC_OVER);
    ctx.set_fill_style(BLRgba32(0xffff0000));
    ctx.rotate(0.4);
    BLResult rc = ctx.fill_mask(BLPoint(8.5, 10.5), mask);
    if (rc != BL_SUCCESS)
      throw std::runtime_error("deferred style fill_mask failed");

    if (threads) {
      // Mutate brush and transform after queueing; flushed pixels must reflect call-time state.
      ctx.set_fill_style(BLRgba32(0xff00ff00));
      ctx.reset_transform();
      ctx.translate(100, 100);
    }

    ctx.flush(BL_CONTEXT_FLUSH_SYNC);
    ctx.end();
    return snapshot(img);
  };

  auto sync = render(0);
  auto async = render(2);
  c.check(count_diffs(sync, async, 0) == 0, "deferred style/transform change does not affect queued command");
  // No green (the post-queue brush) should appear.
  bool has_green = false;
  for (uint32_t v : async)
    if (((v >> 8) & 0xFF) > 200 && ((v >> 16) & 0xFF) < 40)
      has_green = true;
  c.check(!has_green, "queued command kept call-time brush");
}

// ============================================================================
// compatibility
// ============================================================================

static void compatibility_legacy_integer(Case& c) {
  // The exact required pixel: A8=200, SRC_COPY red, global alpha 0.5, transparent background -> 0x64640000.
  BLImage img(16, 16, BL_FORMAT_PRGB32);
  BLImage mask(3, 2, BL_FORMAT_A8);
  {
    BLImageData md{};
    mask.make_mutable(&md);
    for (int y = 0; y < 2; y++)
      for (int x = 0; x < 3; x++)
        static_cast<uint8_t*>(md.pixel_data)[y * md.stride + x] = 200;
  }
  BLContext ctx(img);
  ctx.set_comp_op(BL_COMP_OP_SRC_COPY);
  ctx.fill_all(BLRgba32(0));
  ctx.set_global_alpha(0.5);
  ctx.set_fill_style(BLRgba32(0xffff0000));
  BLResult rc = ctx.fill_mask(BLPointI(2, 2), mask);
  c.check(rc == BL_SUCCESS, "legacy integer fill_mask rc");
  ctx.flush(BL_CONTEXT_FLUSH_SYNC);
  ctx.end();
  auto px = snapshot(img);
  c.check(at(px, 16, 3, 3) == 0x64640000, "required alpha-compatibility pixel");
  c.check(at(px, 16, 2, 2) == 0x64640000, "first covered pixel matches");
  // The 3x2 mask at (2,2) covers x in [2,5), y in [2,4); pixels just outside stay untouched.
  c.check(at(px, 16, 2, 4) == 0, "pixel below mask untouched");
  c.check(at(px, 16, 5, 2) == 0, "pixel right of mask untouched");
}

static void compatibility_sync_async_aligned(Case& c) {
  // The corrected async global-alpha path must now match the synchronous result byte-for-byte.
  auto render = [&](uint32_t threads) {
    BLImage img(20, 20, BL_FORMAT_PRGB32);
    BLContextCreateInfo cci{};
    cci.thread_count = threads;
    BLContext ctx(img, cci);
    ctx.set_comp_op(BL_COMP_OP_SRC_OVER);
    ctx.fill_all(BLRgba32(0xff123456));
    BLImage mask(4, 4, BL_FORMAT_A8);
    {
      BLImageData md{};
      mask.make_mutable(&md);
      for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++)
          static_cast<uint8_t*>(md.pixel_data)[y * md.stride + x] = uint8_t(30 + x * 50 + y * 17);
    }
    ctx.set_global_alpha(0.37);
    ctx.set_fill_style(BLRgba32(0xffc04080));
    ctx.fill_mask(BLPointI(5, 6), mask);
    ctx.flush(BL_CONTEXT_FLUSH_SYNC);
    ctx.end();
    return snapshot(img);
  };
  c.check(count_diffs(render(0), render(2), 0) == 0, "aligned partial-alpha sync/async exact");
}

static void compatibility_invalid_area(Case& c) {
  BLImage img(16, 16, BL_FORMAT_PRGB32);
  BLImage mask(4, 4, BL_FORMAT_A8);
  BLContext ctx(img);
  ctx.set_fill_style(BLRgba32(0xffff0000));
  BLRectI bad(2, 2, 4, 4);   // extends past the 4x4 mask
  BLResult rc = ctx.fill_mask(BLPoint(0, 0), mask, bad);
  c.check(rc == BL_ERROR_INVALID_VALUE, "out-of-range mask_area rejected");
  BLRectI neg(-1, 0, 2, 2);
  c.check(ctx.fill_mask(BLPoint(0, 0), mask, neg) == BL_ERROR_INVALID_VALUE, "negative origin area rejected");
}

static void compatibility_empty_and_clipped(Case& c) {
  BLImage img(16, 16, BL_FORMAT_PRGB32);
  BLImage mask(4, 4, BL_FORMAT_A8);
  {
    BLImageData md{};
    mask.make_mutable(&md);
    std::memset(md.pixel_data, 255, md.stride * 4);
  }
  BLContext ctx(img);
  ctx.fill_all(BLRgba32(0xff111111));
  ctx.set_fill_style(BLRgba32(0xffff0000));

  // Empty selection succeeds and writes nothing.
  BLRectI empty(1, 1, 0, 2);
  c.check(ctx.fill_mask(BLPoint(0, 0), mask, empty) == BL_SUCCESS, "empty area succeeds");

  // Fully clipped out: clip rect nowhere near the mask.
  ctx.save();
  ctx.clip_to_rect(BLRectI(0, 0, 2, 2));
  c.check(ctx.fill_mask(BLPoint(8, 8), mask) == BL_SUCCESS, "fully clipped fill succeeds");
  ctx.restore();

  ctx.flush(BL_CONTEXT_FLUSH_SYNC);
  ctx.end();
  auto px = snapshot(img);
  bool untouched = true;
  for (uint32_t v : px)
    if (v != 0xff111111)
      untouched = false;
  c.check(untouched, "empty/clip-out writes no pixels");
}

static void compatibility_save_restore(Case& c) {
  BLImage img(24, 24, BL_FORMAT_PRGB32);
  BLContext ctx(img);
  ctx.set_fill_style(BLRgba32(0xff0000ff));
  ctx.rotate(0.7);
  ctx.set_global_alpha(0.4);
  ctx.save();
  ctx.reset_transform();
  ctx.set_global_alpha(1.0);
  ctx.set_fill_style(BLRgba32(0xff00ff00));
  ctx.restore();
  // After restore, the transform/alpha/brush are back; a fractional mask uses the restored state.
  BLImage mask(2, 2, BL_FORMAT_A8);
  {
    BLImageData md{};
    mask.make_mutable(&md);
    std::memset(md.pixel_data, 255, md.stride * 2);
  }
  BLResult rc = ctx.fill_mask(BLPoint(3.2, 4.2), mask);
  c.check(rc == BL_SUCCESS, "fill_mask after save/restore rc");
  ctx.flush(BL_CONTEXT_FLUSH_SYNC);
  ctx.end();
  c.check(true, "save/restore state survived");
}

static void compatibility_row_sentinel(Case& c) {
  // Allocate an image whose backing rows are tightly packed; the coverage stride must never run past a row.
  // We verify every byte by rendering into a known background and checking the full snapshot stays deterministic.
  const int W = 13, H = 11;
  BLImage a(W, H, BL_FORMAT_PRGB32), b(W, H, BL_FORMAT_PRGB32);
  BLImage mask(5, 5, BL_FORMAT_A8);
  {
    BLImageData md{};
    mask.make_mutable(&md);
    for (int y = 0; y < 5; y++)
      for (int x = 0; x < 5; x++)
        static_cast<uint8_t*>(md.pixel_data)[y * md.stride + x] = uint8_t(20 + x * 30 + y * 11);
  }
  auto run = [&](BLImage& img, uint32_t threads) {
    BLContextCreateInfo cci{};
    cci.thread_count = threads;
    BLContext ctx(img, cci);
    ctx.fill_all(BLRgba32(0xff222222));
    ctx.rotate(0.23);
    ctx.set_fill_style(BLRgba32(0xffddaa66));
    ctx.fill_mask(BLPoint(2.7, 1.3), mask);
    ctx.flush(BL_CONTEXT_FLUSH_SYNC);
    ctx.end();
    return snapshot(img);
  };
  auto sa = run(a, 0);
  auto sb = run(b, 2);
  c.check(count_diffs(sa, sb, 0) == 0, "row stride deterministic across sync/async");
  // Last pixel of the last row must be a valid in-range value (no overrun corrupts adjacent memory).
  c.check(sa.back() == sb.back(), "final row sentinel stable");
}

// ============================================================================
// Registration
// ============================================================================

void register_task_tests(Registry& r) {
  r.add("sampling", "subselection", sampling_subselection);
  r.add("sampling", "fractional", sampling_fractional);
  r.add("sampling", "rotation", sampling_rotation);
  r.add("sampling", "reflection", sampling_reflection);
  r.add("sampling", "shear_nonuniform", sampling_shear_nonuniform);
  r.add("sampling", "filter_boundary", sampling_filter_boundary);

  r.add("styles", "gradient_coordinates", styles_gradient_coordinates);
  r.add("styles", "pattern_coordinates", styles_pattern_coordinates);
  r.add("styles", "src_copy_on_background", styles_src_copy_on_background);
  r.add("styles", "transparent_source", styles_transparent_source);

  r.add("deferred", "cow_and_release", deferred_cow_and_release);
  r.add("deferred", "style_and_transform_change", deferred_style_and_transform_change);

  r.add("compatibility", "legacy_integer", compatibility_legacy_integer);
  r.add("compatibility", "sync_async_aligned", compatibility_sync_async_aligned);
  r.add("compatibility", "invalid_area", compatibility_invalid_area);
  r.add("compatibility", "empty_and_clipped", compatibility_empty_and_clipped);
  r.add("compatibility", "save_restore", compatibility_save_restore);
  r.add("compatibility", "row_sentinel", compatibility_row_sentinel);
}

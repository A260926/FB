// This file is part of Blend2D project <https://blend2d.com>
//
// See blend2d.h or LICENSE.md for license and copyright information
// SPDX-License-Identifier: Zlib

#ifndef BLEND2D_RASTER_AFFINEMASK_P_H_INCLUDED
#define BLEND2D_RASTER_AFFINEMASK_P_H_INCLUDED

#include <blend2d/core/image_p.h>
#include <blend2d/pipeline/pipedefs_p.h>
#include <blend2d/pixelops/scalar_p.h>
#include <blend2d/support/arenaallocator_p.h>
#include <blend2d/support/math_p.h>

//! \cond INTERNAL
//! \addtogroup blend2d_raster_engine_impl
//! \{

namespace bl::RasterEngine {
namespace AffineMask {

//! Parameters of a transformed A8 mask fill, independent of the rendering mode.
//!
//! The selection rectangle describes a sub-area of the source A8 image. The selection's top-left corner is placed
//! at `origin` in user space. Device pixel centers are mapped back to mask coordinates through the inverse of the
//! context's final transformation matrix.
struct AffineMaskParams {
  //! Selection rectangle in the mask image's pixel coordinates.
  int32_t area_x;
  int32_t area_y;
  int32_t area_w;
  int32_t area_h;

  //! User-space position of the selection rectangle's top-left corner.
  double origin_x;
  double origin_y;

  //! Inverse final transformation (device coordinates -> user coordinates).
  double inv_m00;
  double inv_m01;
  double inv_m10;
  double inv_m11;
  double inv_m20;
  double inv_m21;
};

//! Maximum number of scanlines rendered in a single pipeline invocation. This keeps the temporary coverage buffer
//! small even when a synchronous context renders a mask spanning the whole canvas.
static constexpr uint32_t kStripeHeight = 32;

//! Samples the A8 mask for a single device pixel center using bilinear interpolation.
//!
//! Mask pixel centers are at `(i + 0.5, j + 0.5)`. Taps outside the selection rectangle contribute zero - the data
//! is neither clamped to the edge nor repeated, so a filtering footprint may safely cross the selection boundary.
static BL_INLINE uint32_t sample_bilinear(
    const uint8_t* mask_pixels, intptr_t mask_stride,
    const AffineMaskParams& p, double u, double v) noexcept {

  const int32_t ax0 = p.area_x;
  const int32_t ay0 = p.area_y;
  const int32_t ax1 = p.area_x + p.area_w;
  const int32_t ay1 = p.area_y + p.area_h;

  double fu = u - 0.5;
  double fv = v - 0.5;

  int32_t i0 = Math::floor_to_int(fu);
  int32_t j0 = Math::floor_to_int(fv);
  double tx = fu - double(i0);
  double ty = fv - double(j0);
  int32_t i1 = i0 + 1;
  int32_t j1 = j0 + 1;

  auto read_tap = [&](int32_t i, int32_t j) noexcept -> uint32_t {
    if (i >= ax0 && i < ax1 && j >= ay0 && j < ay1)
      return uint32_t(mask_pixels[intptr_t(j) * mask_stride + intptr_t(i)]);
    return 0u;
  };

  uint32_t t00 = read_tap(i0, j0);
  uint32_t t10 = read_tap(i1, j0);
  uint32_t t01 = read_tap(i0, j1);
  uint32_t t11 = read_tap(i1, j1);

  double w00 = (1.0 - tx) * (1.0 - ty);
  double w10 = tx * (1.0 - ty);
  double w01 = (1.0 - tx) * ty;
  double w11 = tx * ty;

  return uint32_t(t00 * w00 + t10 * w10 + t01 * w01 + t11 * w11 + 0.5);
}

//! Renders the transformed mask into the device pixel box `box`, which must already be clipped to the destination
//! bounds and the current clip rectangle. `alpha` is the combined global and fill alpha in [0, 255]; it is baked
//! into the generated coverage exactly once.
//!
//! The generated coverage is fed to the existing `FillType::kMask` pipeline, so solid colors, gradients, patterns,
//! SRC_OVER, and SRC_COPY all keep their regular fetch and composition semantics.
static BL_INLINE BLResult render(
    Pipeline::ContextData& ctx_data,
    const Pipeline::DispatchData& dispatch_data,
    const void* fetch_data,
    uint32_t alpha,
    const BLImageImpl* mask_impl,
    const AffineMaskParams& p,
    const BLBoxI& box,
    ArenaAllocator& zone) noexcept {

  const int32_t box_w = box.x1 - box.x0;
  const int32_t box_h = box.y1 - box.y0;
  if (box_w <= 0 || box_h <= 0)
    return BL_SUCCESS;

  const uint8_t* mask_pixels = static_cast<const uint8_t*>(mask_impl->pixel_data);
  const intptr_t mask_stride = mask_impl->stride;

  // Constant terms of the inverse mapping, see `sample_bilinear()`:
  //
  //   u = inv_m00 * dx + inv_m10 * dy + (inv_m20 - origin_x + area_x)
  //   v = inv_m01 * dx + inv_m11 * dy + (inv_m21 - origin_y + area_y)
  const double base_u = p.inv_m20 - p.origin_x + double(p.area_x);
  const double base_v = p.inv_m21 - p.origin_y + double(p.area_y);

  const size_t stripe_h = bl_min<uint32_t>(kStripeHeight, uint32_t(box_h));

  // Coverage is consumed by the pipeline inside this call, so the scratch allocations do not have to survive. Save
  // and restore the zone cursor to keep the per-call memory from accumulating across fills (the synchronous
  // work zone is otherwise reused for the whole lifetime of the context).
  ArenaAllocator::StatePtr zone_state = zone.save_state();

  uint8_t* coverage = static_cast<uint8_t*>(zone.alloc(size_t(box_w) * stripe_h, 1));
  Pipeline::MaskCommand* mask_commands = zone.allocT<Pipeline::MaskCommand>(sizeof(Pipeline::MaskCommand) * 2u);
  if (BL_UNLIKELY(!coverage || !mask_commands)) {
    zone.restore_state(zone_state);
    return bl_make_error(BL_ERROR_OUT_OF_MEMORY);
  }

  Pipeline::FillData fill_data;

  for (int32_t stripe_y0 = box.y0; stripe_y0 < box.y1; stripe_y0 += int32_t(stripe_h)) {
    int32_t stripe_y1 = bl_min(stripe_y0 + int32_t(stripe_h), box.y1);
    int32_t rows = stripe_y1 - stripe_y0;

    for (int32_t ry = 0; ry < rows; ry++) {
      int32_t y = stripe_y0 + ry;
      double dy = double(y) + 0.5;
      uint8_t* row = coverage + size_t(ry) * size_t(box_w);

      for (int32_t rx = 0; rx < box_w; rx++) {
        int32_t x = box.x0 + rx;
        double dx = double(x) + 0.5;

        double u = p.inv_m00 * dx + p.inv_m10 * dy + base_u;
        double v = p.inv_m01 * dx + p.inv_m11 * dy + base_v;

        // Bake the combined global/fill alpha into the coverage using the same integer quantization the pipeline
        // uses for `kVMaskA8WithoutGA`, so the WithGA pipeline run only sees the final coverage.
        uint32_t cov = sample_bilinear(mask_pixels, mask_stride, p, u, v);
        row[rx] = uint8_t(PixelOps::Scalar::udiv255(cov * alpha));
      }
    }

    // Coverage already contains the global/fill alpha, so the pipeline runs the WithGA variant with full alpha.
    mask_commands[0].init_vmask_a8_with_ga(uint32_t(box.x0), uint32_t(box.x1), coverage, intptr_t(box_w));
    mask_commands[1].init_repeat();

    fill_data.init_mask_a(255u, box.x0, stripe_y0, box.x1, stripe_y1, mask_commands);
    dispatch_data.fill_func(&ctx_data, &fill_data, fetch_data);
  }

  zone.restore_state(zone_state);
  return BL_SUCCESS;
}

} // {AffineMask}
} // {bl::RasterEngine}

//! \}
//! \endcond

#endif // BLEND2D_RASTER_AFFINEMASK_P_H_INCLUDED

// This file is part of Blend2D project <https://blend2d.com>
//
// See blend2d.h or LICENSE.md for license and copyright information
// SPDX-License-Identifier: Zlib

#ifndef BLEND2D_RASTER_AFFINEMASK_P_H_INCLUDED
#define BLEND2D_RASTER_AFFINEMASK_P_H_INCLUDED

#include <blend2d/core/image_p.h>
#include <blend2d/core/matrix_p.h>
#include <blend2d/pipeline/pipedefs_p.h>
#include <blend2d/raster/workdata_p.h>
#include <blend2d/support/arenaallocator_p.h>
#include <blend2d/support/math_p.h>

//! \cond INTERNAL
//! \addtogroup blend2d_raster_engine_impl
//! \{

namespace bl::RasterEngine {

//! Snapshot of everything a queued affine-mask command needs to resample the mask independently of any later
//! context state change. The matrix is the inverse final transform captured at call time; `origin` locates the
//! top-left corner of the selection within the (untransformed) mask coordinate space.
struct AffineMaskCommandParams {
  BLMatrix2D inv_final_transform;
  BLPoint origin;
  BLRectI area;
};

namespace AffineMask {

//! Describes the device-space pixel box touched by a transformed A8 mask fill.
struct DeviceBox {
  BLBoxI box;
  bool visible;
};

//! Calculates the device pixel box covered by a transformed mask selection and intersects it with the clip box.
//!
//! The selection has its own coordinate frame: its top-left corner is source coordinate `(0, 0)`, which maps to
//! the call `origin` through the context final transform. Bilinear interpolation can only produce non-zero
//! coverage within half a source pixel around the selection, so the support region in selection coordinates is
//! `[-0.5, area.w + 0.5]` (and the same on Y). Taps outside the selection contribute zero, the footprint is never
//! clamped to the edge and the last pixel is never repeated.
static BL_INLINE DeviceBox calc_device_box(
    const BLMatrix2D& m, const BLPoint& origin, const BLRectI& area, const BLBox& clip_box_d) noexcept {

  double qx0 = -0.5;
  double qy0 = -0.5;
  double qx1 = double(area.w) + 0.5;
  double qy1 = double(area.h) + 0.5;

  double min_x = Math::inf<double>();
  double min_y = Math::inf<double>();
  double max_x = -Math::inf<double>();
  double max_y = -Math::inf<double>();

  const double qxs[4] = { qx0, qx1, qx0, qx1 };
  const double qys[4] = { qy0, qy0, qy1, qy1 };

  for (uint32_t k = 0; k < 4; k++) {
    BLPoint p = m.map_point(qxs[k] + origin.x, qys[k] + origin.y);
    min_x = bl_min(min_x, p.x);
    min_y = bl_min(min_y, p.y);
    max_x = bl_max(max_x, p.x);
    max_y = bl_max(max_y, p.y);
  }

  if (!Math::is_finite(min_x, min_y, max_x, max_y))
    return DeviceBox{BLBoxI(), false};

  // Device pixels whose centers fall into the support region: a pixel center is at `x + 0.5`, so the smallest
  // covered pixel index is `ceil(min - 0.5)` and the exclusive upper bound is `ceil(max - 0.5)`.
  int ix0 = Math::ceil_to_int(min_x - 0.5);
  int iy0 = Math::ceil_to_int(min_y - 0.5);
  int ix1 = Math::ceil_to_int(max_x - 0.5);
  int iy1 = Math::ceil_to_int(max_y - 0.5);

  // Intersect with the clip rectangle, expressed as a device-pixel range as well. Aligned clip boxes have
  // integral coordinates, so `ceil(c - 0.5)` reproduces the integer clip box exactly.
  int cx0 = Math::ceil_to_int(clip_box_d.x0 - 0.5);
  int cy0 = Math::ceil_to_int(clip_box_d.y0 - 0.5);
  int cx1 = Math::ceil_to_int(clip_box_d.x1 - 0.5);
  int cy1 = Math::ceil_to_int(clip_box_d.y1 - 0.5);

  ix0 = bl_max(ix0, cx0);
  iy0 = bl_max(iy0, cy0);
  ix1 = bl_min(ix1, cx1);
  iy1 = bl_min(iy1, cy1);

  if (ix0 >= ix1 || iy0 >= iy1)
    return DeviceBox{BLBoxI(), false};

  return DeviceBox{BLBoxI(ix0, iy0, ix1, iy1), true};
}

//! Samples one A8 coverage value with bilinear interpolation at selection-relative coordinate `(sx, sy)`.
//!
//! Selection pixel `(i, j)` has its center at `(i + 0.5, j + 0.5)` and stores the mask image pixel at absolute
//! position `(area.x + i, area.y + j)`. Taps that fall outside the selection read as zero even when the adjacent
//! mask image pixels are non-zero; the filter footprint is never clamped to the selection edge.
static BL_INLINE uint8_t sample_bilinear_a8(
    const uint8_t* mask_pixels, intptr_t mask_stride,
    const BLRectI& area, double sx, double sy) noexcept {

  double fx = sx - 0.5;
  double fy = sy - 0.5;

  int i0 = Math::floor_to_int(fx);
  int j0 = Math::floor_to_int(fy);

  double tx = fx - double(i0);
  double ty = fy - double(j0);
  double w00 = (1.0 - tx) * (1.0 - ty);
  double w10 = tx * (1.0 - ty);
  double w01 = (1.0 - tx) * ty;
  double w11 = tx * ty;

  double value = 0.0;

  // Reads a selection-relative tap `(ti, tj)` as zero when it is outside the selection.
  #define BL_AFFINE_MASK_TAP(ti, tj, weight)                                                      \
    do {                                                                                          \
      if ((ti) >= 0 && (ti) < area.w && (tj) >= 0 && (tj) < area.h) {                            \
        int ax = area.x + (ti);                                                                   \
        int ay = area.y + (tj);                                                                   \
        value += (weight) * double(mask_pixels[intptr_t(ay) * mask_stride + ax]);               \
      }                                                                                           \
    } while (0)

  BL_AFFINE_MASK_TAP(i0,     j0,     w00);
  BL_AFFINE_MASK_TAP(i0 + 1, j0,     w10);
  BL_AFFINE_MASK_TAP(i0,     j0 + 1, w01);
  BL_AFFINE_MASK_TAP(i0 + 1, j0 + 1, w11);

  #undef BL_AFFINE_MASK_TAP

  int rounded = Math::round_to_int(value);
  return uint8_t(bl_clamp(rounded, 0, 255));
}

//! Builds the box-sized A8 coverage buffer for `box`.
//!
//! For every device pixel center `p = (x + 0.5, y + 0.5)` the selection-relative source coordinate is:
//!
//!   s = inv_final_transform.map_point(p) - origin
//!
//! The returned buffer is allocated from `zone` (caller owns its lifetime) and has one byte per device pixel,
//! row-major, with stride equal to the box width. Returns `nullptr` on allocation failure.
static BL_INLINE uint8_t* build_coverage(
    ArenaAllocator& zone, const BLImageImpl* mask_impl, const BLRectI& area,
    const BLPoint& origin, const BLMatrix2D& inv_final_transform, const BLBoxI& box) noexcept {

  uint32_t width = uint32_t(box.x1 - box.x0);
  uint32_t height = uint32_t(box.y1 - box.y0);

  uint8_t* coverage = static_cast<uint8_t*>(zone.alloc(size_t(width) * size_t(height)));
  if (BL_UNLIKELY(!coverage))
    return nullptr;

  const uint8_t* mask_pixels = static_cast<const uint8_t*>(mask_impl->pixel_data);
  intptr_t mask_stride = mask_impl->stride;

  // Inverse matrix first row, used as per-pixel increments along X.
  double dxqx = inv_final_transform.m00;
  double dxqy = inv_final_transform.m01;

  for (int y = box.y0; y < box.y1; y++) {
    // Row base is derived from the absolute device coordinates, so every pixel value depends only on its
    // coordinates, which makes synchronous and banded asynchronous evaluation bit-identical.
    BLPoint row_base = inv_final_transform.map_point(double(box.x0) + 0.5, double(y) + 0.5);
    double sx = row_base.x - origin.x;
    double sy = row_base.y - origin.y;

    uint8_t* dst = coverage + intptr_t(y - box.y0) * intptr_t(width);

    for (uint32_t x = 0; x < width; x++) {
      dst[x] = sample_bilinear_a8(mask_pixels, mask_stride, area, sx, sy);
      sx += dxqx;
      sy += dxqy;
    }
  }

  return coverage;
}

//! Composites a precomputed coverage buffer through the existing Mask fill pipeline.
//!
//! Global/fill alpha is applied exactly once: when `alpha >= 255` the coverage is handed over as a mask with
//! global alpha already folded in, otherwise the pipeline multiplies it with `alpha`. SRC_COPY interpolates
//! between the old destination and the source by coverage, it never writes a translucent source over the
//! remaining destination pixels.
static BL_INLINE BLResult fill_coverage(
    WorkData& work_data, const Pipeline::DispatchData& dispatch_data, uint32_t alpha,
    const BLBoxI& box, const uint8_t* coverage, const void* fetch_data) noexcept {

  uint32_t width = uint32_t(box.x1 - box.x0);

  Pipeline::MaskCommand mask_commands[2];
  Pipeline::MaskCommandType v_mask_cmd = alpha >= 255
    ? Pipeline::MaskCommandType::kVMaskA8WithGA
    : Pipeline::MaskCommandType::kVMaskA8WithoutGA;

  mask_commands[0].init_vmask(v_mask_cmd, uint32_t(box.x0), uint32_t(box.x1), coverage, intptr_t(width));
  mask_commands[1].init_repeat();

  Pipeline::FillData fill_data;
  fill_data.init_mask_a(alpha, box.x0, box.y0, box.x1, box.y1, mask_commands);

  dispatch_data.fill_func(&work_data.ctx_data, &fill_data, fetch_data);
  return BL_SUCCESS;
}

} // {AffineMask}
} // {bl::RasterEngine}

//! \}
//! \endcond

#endif // BLEND2D_RASTER_AFFINEMASK_P_H_INCLUDED

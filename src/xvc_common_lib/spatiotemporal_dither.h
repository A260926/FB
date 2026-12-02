/******************************************************************************
* Copyright (C) 2018, Divideon.
*
* This library is free software; you can redistribute it and/or
* modify it under the terms of the GNU Lesser General Public
* License as published by the Free Software Foundation; either
* version 2.1 of the License, or (at your option) any later version.
*
* This library is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty of
* MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
* Lesser General Public License for more details.
*
* You should have received a copy of the GNU Lesser General Public
* License along with this library; if not, write to the Free Software
* Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
*
* This library is also available under a commercial license.
* Please visit https://xvc.io/license/ for more information.
******************************************************************************/

#ifndef XVC_COMMON_LIB_SPATIOTEMPORAL_DITHER_H_
#define XVC_COMMON_LIB_SPATIOTEMPORAL_DITHER_H_

#include <cstdint>

#include "xvc_common_lib/common.h"

namespace xvc {

// Stateless ordered dithering with a small, finite and fixed pattern.
//
// Spatial pattern: the classic 4x4 Bayer matrix
//
//      0  8  2 10
//     12  4 14  6
//      3 11  1  9
//     15  7 13  5
//
// The temporal dimension uses a 4x4 "magic square" offset of that matrix per
// picture. The combined space-time pattern therefore has period
//
//      P = 16 pictures
//
// and, at any fixed sample position, the selected thresholds over the P
// phases are exactly { 0, 1, ..., P-1 } (all distinct).
//
// Sample phase selection:
//   * The picture phase is the presentation picture number (poc) of the
//     picture in the decoded bitstream sequence, reduced modulo P. It is
//     independent of how many times a picture is requested by the application
//     and of the order in which decoding workers finish.
//   * The spatial position is the sample coordinate inside the final output
//     plane that is being quantized. Sub-sampled chroma planes therefore use
//     their own plane width/height, never luma coordinates.
//
// Quantization:
//   The reference value is the sample value after resampling and color
//     conversion but before final integerization, expressed in final output
//     units, clipped to the legal range of that channel. For a reference r
//     (real valued) the output for phase p is
//
//         out_p = floor(r + (2*threshold_p + 1) / (2*P))
//
//   With the P thresholds at a fixed sample position covering {0..P-1}, the
//   sum of the P outputs equals round(P * r) exactly, hence the point-wise
//   mean over the P phases satisfies
//
//         | (1/P) * sum_p out_p - r | <= 1/(2P) < 1/P
//
//   and endpoints are preserved (r = 0 yields 0 and r = max yields max for
//   every phase), because the reference is clipped to [0, max] first and
//   (2*threshold_p + 1) < 2*P.
class SpatiotemporalDither {
public:
  // Pattern repeats after this many pictures (16 = 4x4 spatial x 4 temporal).
  static const int kPeriod = 16;
  static const int kMatrixSize = 4;
  // Number of fractional bits used when carrying the reference value (the
  // value after scaling and color conversion but before final integerization)
  // into Quantize().
  static const int kReferenceBits = 8;

  // Threshold for one sample, in [0, kPeriod). picture_phase must be in
  // [0, kPeriod). x and y are coordinates inside the final output plane.
  static int GetThreshold(int picture_phase, int x, int y) {
    const int base = kMatrix[(y & 3) * kMatrixSize + (x & 3)];
    // Write phase = 4 * a + b (a, b in [0, 3]) and use the transposed offset
    // 4 * b + a. Over p = 0..15 that is a bijection onto [0, 15], so adding it
    // to the base threshold visits every value exactly once per period.
    const int shift = ((picture_phase & 3) << 2) | (picture_phase >> 2);
    return (base + shift) & (kPeriod - 1);
  }

  // Quantize a reference value that carries `shift` fractional bits
  // relative to the final output unit. `reference` is the value after
  // resampling and color conversion but before final integerization (it may
  // be negative or above max). It is clipped to [0, max] before
  // quantization. Returns a value in [0, max].
  static int Quantize(int64_t reference, int shift, int max,
                      int picture_phase, int x, int y) {
    const int64_t unity = static_cast<int64_t>(1) << shift;
    const int64_t cap = static_cast<int64_t>(max) * unity;
    int64_t clipped = reference;
    if (clipped < 0) {
      clipped = 0;
    } else if (clipped > cap) {
      clipped = cap;
    }
    const int64_t threshold = GetThreshold(picture_phase, x, y);
    // floor( clipped / unity + (2 * threshold + 1) / (2 * P) )
    return static_cast<int>(
      (2 * kPeriod * clipped + (2 * threshold + 1) * unity) /
      (2 * kPeriod * unity));
  }

  // Map a presentation picture number to a pattern phase in [0, kPeriod).
  static int PhaseFromPictureNumber(uint64_t picture_number) {
    return static_cast<int>(picture_number % kPeriod);
  }

  static const int kMatrix[kPeriod];
};

}  // namespace xvc

#endif  // XVC_COMMON_LIB_SPATIOTEMPORAL_DITHER_H_

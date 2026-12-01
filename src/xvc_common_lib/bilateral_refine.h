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

#ifndef XVC_COMMON_LIB_BILATERAL_REFINE_H_
#define XVC_COMMON_LIB_BILATERAL_REFINE_H_

#include <cstddef>
#include <cstdint>

#include "xvc_enc_lib/xvcenc.h"
#include "xvc_dec_lib/xvcdec.h"

namespace xvc {

struct BilateralOffset {
  int dx;
  int dy;
  uint64_t sad;
};

// Selects one of nine symmetric bilateral displacements.
// Inputs are nine pairs of already unidirectionally rounded/clipped luma
// candidate blocks (one pair per displacement). Candidate index is
// (dy + 1) * 3 + dx + 1, with dx and dy in {-1, 0, 1}. Stride is expressed in
// uint16_t samples and width/height are between 1 and 8.
// Tie order: zero displacement first, then smallest dy, then smallest dx.
BilateralOffset SelectBilateralOffset(const uint16_t *const l0[9],
                                      const uint16_t *const l1[9],
                                      ptrdiff_t stride, int width, int height);

}  // namespace xvc

// Per encoder/decoder instance counters. All fields start at zero and only
// describe committed final blocks, never rejected RDO trials.
struct xvc_bilateral_stats {
  uint64_t eligible_blocks;
  uint64_t refined_blocks;
  uint64_t nonzero_offsets;
  uint64_t residual_blocks;
  uint64_t base_mv_changes;
};

extern "C" int xvc_encoder_get_bilateral_stats(const xvc_encoder *encoder,
                                               xvc_bilateral_stats *stats);
extern "C" int xvc_decoder_get_bilateral_stats(const xvc_decoder *decoder,
                                               xvc_bilateral_stats *stats);

#endif  // XVC_COMMON_LIB_BILATERAL_REFINE_H_

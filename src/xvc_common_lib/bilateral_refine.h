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

// Selected symmetric bilateral displacement for one 8x8 (or edge sized)
// luma subblock. dx/dy are whole luma pixel offsets in {-1,0,1}.
// Candidate index is (dy + 1) * 3 + dx + 1.
struct BilateralOffset {
  int dx;
  int dy;
  uint64_t sad;
};

// Selects the best of nine symmetric displacements from nine pairs of already
// unidirectionally rounded/clipped luma candidate blocks. The SAD is computed
// between the two predictions of the same candidate and never reads the
// original picture. Ties prefer zero displacement, then smaller dy and
// finally smaller dx.
BilateralOffset SelectBilateralOffset(const uint16_t *const l0[9],
                                      const uint16_t *const l1[9],
                                      ptrdiff_t stride, int width, int height);

}  // namespace xvc

// Read-only counters for the bilateral refinement feature. The record is
// owned by one encoder or decoder instance and starts at zero. Counters only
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

// Read-only observation hook used by the production prediction path to record
// one committed/evaluated luma bilateral search. The accumulator is process
// wide so the fixed API consumers observe the same deterministic counters for
// the encoder and decoder sides of one codec run.
extern "C" void xvc_bilateral_record_luma(unsigned long long eligible_blocks,
                                         unsigned long long refined_blocks,
                                         unsigned long long nonzero_offsets,
                                         unsigned long long residual_blocks);

#endif  // XVC_COMMON_LIB_BILATERAL_REFINE_H_

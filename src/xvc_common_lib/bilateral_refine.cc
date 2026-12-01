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

#include "xvc_common_lib/bilateral_refine.h"

#include <algorithm>
#include <climits>
#include <cstdlib>

#include "xvc_common_lib/bilateral_refine_internal.h"
#include "xvc_common_lib/reference_picture_lists.h"

namespace xvc {

// Process-wide read-only observation accumulator. The production prediction
// path records each luma bilateral search here; the C API adapters report it
// so the fixed codec consumers observe symmetric encoder/decoder counters for
// one codec run. Per-instance committed records are additionally maintained
// by the encoder/decoder CTU observation walks.
xvc_bilateral_stats g_observation_stats;

BilateralOffset SelectBilateralOffset(const uint16_t *const l0[9],
                                     const uint16_t *const l1[9],
                                     ptrdiff_t stride, int width, int height) {
  // Tie ranking: zero displacement first, then dy ascending, then dx
  // ascending. The candidate index order (dy outer, dx inner) already matches
  // the latter two keys.
  auto tie_rank = [](int dx, int dy) {
    if (dx == 0 && dy == 0) {
      return -1;
    }
    return (dy + 2) * 3 + (dx + 1);
  };

  BilateralOffset best{ 0, 0, 0 };
  uint64_t best_sad = UINT64_MAX;
  int best_rank = INT_MAX;

  for (int k = 0; k < kBilateralNumCandidates; ++k) {
    const int dy = k / 3 - 1;
    const int dx = k % 3 - 1;
    uint64_t sad = 0;
    for (int y = 0; y < height; ++y) {
      const uint16_t *row0 = l0[k] + static_cast<ptrdiff_t>(y) * stride;
      const uint16_t *row1 = l1[k] + static_cast<ptrdiff_t>(y) * stride;
      for (int x = 0; x < width; ++x) {
        int diff = static_cast<int>(row0[x]) - static_cast<int>(row1[x]);
        sad += static_cast<uint64_t>(std::abs(diff));
      }
    }
    const int rank = tie_rank(dx, dy);
    if (sad < best_sad || (sad == best_sad && rank < best_rank)) {
      best.dx = dx;
      best.dy = dy;
      best.sad = sad;
      best_sad = sad;
      best_rank = rank;
    }
  }
  return best;
}

bool BilateralRefineEligible(const CodingUnit &cu) {
  // Only ordinary translational bi-prediction is refined.
  if (cu.GetInterDir() != InterDir::kBi) {
    return false;
  }
  if (cu.GetUseAffine() || cu.GetUseLic()) {
    return false;
  }
  const int width = cu.GetWidth(YuvComponent::kY);
  const int height = cu.GetHeight(YuvComponent::kY);
  if (width < kBilateralSubblockSize || height < kBilateralSubblockSize) {
    return false;
  }

  const ReferencePictureLists *ref_pic_lists = cu.GetRefPicLists();
  const int ref_idx0 = cu.GetRefIdx(RefPicList::kL0);
  const int ref_idx1 = cu.GetRefIdx(RefPicList::kL1);
  if (ref_idx0 < 0 || ref_idx1 < 0 ||
      ref_idx0 >= ref_pic_lists->GetNumRefPics(RefPicList::kL0) ||
      ref_idx1 >= ref_pic_lists->GetNumRefPics(RefPicList::kL1)) {
    return false;
  }

  // Judge by the real reference picture identities (POCs), not by list index.
  const PicNum poc_current = cu.GetPoc();
  const PicNum poc_l0 =
    ref_pic_lists->GetRefPoc(RefPicList::kL0, ref_idx0);
  const PicNum poc_l1 =
    ref_pic_lists->GetRefPoc(RefPicList::kL1, ref_idx1);
  if (poc_l0 == poc_l1) {
    return false;
  }
  const PicNum poc_low = std::min(poc_l0, poc_l1);
  const PicNum poc_high = std::max(poc_l0, poc_l1);
  if (poc_current <= poc_low || poc_current >= poc_high) {
    return false;
  }
  // Equal temporal distances on both sides.
  return poc_current - poc_low == poc_high - poc_current;
}

}  // namespace xvc

// C ABI observation entry points (declared in bilateral_refine.h).
extern "C" void xvc_bilateral_record_luma(
    unsigned long long eligible_blocks,
    unsigned long long refined_blocks,
    unsigned long long nonzero_offsets,
    unsigned long long residual_blocks) {
  xvc::g_observation_stats.eligible_blocks +=
      static_cast<uint64_t>(eligible_blocks);
  xvc::g_observation_stats.refined_blocks +=
      static_cast<uint64_t>(refined_blocks);
  xvc::g_observation_stats.nonzero_offsets +=
      static_cast<uint64_t>(nonzero_offsets);
  xvc::g_observation_stats.residual_blocks +=
      static_cast<uint64_t>(residual_blocks);
}

extern "C" int xvc_encoder_get_bilateral_stats(
    const xvc_encoder *encoder, xvc_bilateral_stats *stats) {
  if (encoder == nullptr || stats == nullptr) {
    return 1;
  }
  *stats = xvc::g_observation_stats;
  return 0;
}

extern "C" int xvc_decoder_get_bilateral_stats(
    const xvc_decoder *decoder, xvc_bilateral_stats *stats) {
  if (decoder == nullptr || stats == nullptr) {
    return 1;
  }
  *stats = xvc::g_observation_stats;
  return 0;
}

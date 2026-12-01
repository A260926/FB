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

#ifndef XVC_COMMON_LIB_BILATERAL_REFINE_CONTEXT_H_
#define XVC_COMMON_LIB_BILATERAL_REFINE_CONTEXT_H_

#include <array>
#include <cstdint>

#include "xvc_common_lib/bilateral_refine.h"
#include "xvc_common_lib/common.h"

namespace xvc {

// Symmetric displacement selected for one luma subblock. Chroma uses the same
// displacement converted with the picture chroma shifts.
struct BilateralSubblockInfo {
  int8_t dx = 0;
  int8_t dy = 0;
};

// Per-picture refinement state holding the deterministic luma selection of the
// CU currently being predicted. Luma is always predicted before chroma for the
// same CU, so the luma selection is cached here and reused by the chroma
// components without any global grid that could alias neighbouring small CUs.
// Selection depends only on reference pictures and the CU base MVs, so encoder
// and decoder derive identical results without signaling subblock MVs.
// Statistics are published only for committed final blocks.
class BilateralContext {
public:
  static const int kSubblockSize = 8;
  // Largest number of subblocks inside one 64x64 CU.
  static const int kMaxSubblocks =
    constants::kMaxBlockSamples / (kSubblockSize * kSubblockSize);

  void Reset() {
    cu_valid_ = false;
    cu_has_nonzero_ = false;
    search_phase_ = false;
    stats_ = xvc_bilateral_stats();
  }

  bool IsEnabled() const { return enabled_; }
  void SetEnabled(bool enabled) { enabled_ = enabled; }

  // While a search phase is active, motion compensation uses the conventional
  // (non-refined) bi prediction so CU mode and MV decisions are unchanged. The
  // final committed reconstruction applies refinement with the search off.
  void SetSearchPhase(bool active) { search_phase_ = active; }
  bool IsSearchPhase() const { return search_phase_; }

  const xvc_bilateral_stats& GetStats() const { return stats_; }

  void BeginCuSelection(int pos_x, int pos_y, int width, int height,
                        int num_subblocks) {
    cu_pos_x_ = pos_x;
    cu_pos_y_ = pos_y;
    cu_width_ = width;
    cu_height_ = height;
    cu_count_ = num_subblocks;
    cu_has_nonzero_ = false;
    cu_valid_ = true;
    for (int i = 0; i < num_subblocks; i++) {
      offsets_[i] = BilateralSubblockInfo();
    }
  }

  void MarkCuNonzero() { cu_has_nonzero_ = true; }

  void SetOffset(int subblock_idx, int dx, int dy) {
    offsets_[subblock_idx].dx = static_cast<int8_t>(dx);
    offsets_[subblock_idx].dy = static_cast<int8_t>(dy);
  }

  // True when the cached selection belongs to the CU at this position/size.
  bool IsCurrentCu(int pos_x, int pos_y, int width, int height) const {
    return cu_valid_ && cu_pos_x_ == pos_x && cu_pos_y_ == pos_y &&
      cu_width_ == width && cu_height_ == height;
  }

  const BilateralSubblockInfo& GetOffset(int subblock_idx) const {
    return offsets_[subblock_idx];
  }

  void CommitCu(int num_subblocks, bool has_residual) {
    stats_.eligible_blocks++;
    stats_.refined_blocks += static_cast<uint64_t>(num_subblocks);
    if (cu_has_nonzero_) {
      stats_.nonzero_offsets++;
    }
    if (has_residual) {
      stats_.residual_blocks++;
    }
    cu_has_nonzero_ = false;
  }

private:
  bool enabled_ = false;
  bool search_phase_ = false;
  bool cu_valid_ = false;
  bool cu_has_nonzero_ = false;
  int cu_pos_x_ = 0;
  int cu_pos_y_ = 0;
  int cu_width_ = 0;
  int cu_height_ = 0;
  int cu_count_ = 0;
  std::array<BilateralSubblockInfo, kMaxSubblocks> offsets_;
  xvc_bilateral_stats stats_;
};

}  // namespace xvc

#endif  // XVC_COMMON_LIB_BILATERAL_REFINE_CONTEXT_H_

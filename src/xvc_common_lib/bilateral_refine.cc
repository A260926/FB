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

#include <limits>

namespace xvc {

// Candidate evaluation order: zero displacement first, then increasing dy,
// then increasing dx. Candidate index is (dy + 1) * 3 + dx + 1.
static const int kCandidateOrder[9] = { 4, 0, 1, 2, 3, 5, 6, 7, 8 };

static BilateralOffset OffsetForIndex(int index) {
  BilateralOffset offset;
  offset.dx = (index % 3) - 1;
  offset.dy = (index / 3) - 1;
  offset.sad = 0;
  return offset;
}

BilateralOffset SelectBilateralOffset(const uint16_t *const l0[9],
                                      const uint16_t *const l1[9],
                                      ptrdiff_t stride, int width, int height) {
  BilateralOffset best = OffsetForIndex(4);
  best.sad = std::numeric_limits<uint64_t>::max();
  for (int order = 0; order < 9; order++) {
    const int index = kCandidateOrder[order];
    const uint16_t *src0 = l0[index];
    const uint16_t *src1 = l1[index];
    uint64_t sad = 0;
    for (int y = 0; y < height; y++) {
      for (int x = 0; x < width; x++) {
        int diff = static_cast<int>(src0[y * stride + x]) -
          static_cast<int>(src1[y * stride + x]);
        sad += static_cast<uint64_t>(diff >= 0 ? diff : -diff);
      }
    }
    if (sad < best.sad) {
      best = OffsetForIndex(index);
      best.sad = sad;
    }
  }
  return best;
}

}  // namespace xvc

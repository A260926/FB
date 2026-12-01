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

#ifndef XVC_COMMON_LIB_JOINT_CHROMA_H_
#define XVC_COMMON_LIB_JOINT_CHROMA_H_

#include <stdint.h>

#include "xvc_common_lib/common.h"

namespace xvc {

// Integer lifting used for joint chroma residual coding.
//
// Forward:
//   a = u - v
//   b = v + floor(a / 2)      (floor rounds towards negative infinity)
//
// Inverse:
//   v = b - floor(a / 2)
//   u = a + v
//
// The intermediate values are kept in signed integer range and are never
// clipped to the sample range.
void JointChromaForward(int u, int v, int *a, int *b);
void JointChromaInverse(int a, int b, int *u, int *v);

// Rdo cost for one complete chroma candidate. The bit count is the actual
// rdo bit cost of the chroma pair and it includes the joint mode bit.
struct JointChromaCost {
  uint64_t distortion;   // sum of clipped U/V sample sse
  uint32_t bits;
  double lambda;
};

// Returns 0 for independent coding and 1 for joint coding. The independent
// mode is selected when the two costs are equal (or joint is not smaller).
int JointChromaSelectMode(const JointChromaCost &independent,
                          const JointChromaCost &joint);

// Inverse lifting followed by prediction add and sample range clipping.
void JointChromaReconstructPair(int a, int b, int pred_u, int pred_v,
                                int max_value, int *rec_u, int *rec_v);

// Statistics used by the reference tests to observe actual encoder choices.
struct JointChromaStatistics {
  uint64_t joint_blocks;
  uint64_t independent_blocks;
};

void JointChromaStatisticsReset();
JointChromaStatistics JointChromaStatisticsGet();
void JointChromaStatisticsRecord(bool joint);

}   // namespace xvc

#endif  // XVC_COMMON_LIB_JOINT_CHROMA_H_

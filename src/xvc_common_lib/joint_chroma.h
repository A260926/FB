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

namespace xvc {

// Integer joint-chroma lifting core, shared by the encoder and the decoder.
//
// The encoder takes the predicted signed chroma residuals u (U plane) and
// v (V plane) and produces the two lifting-domain residuals:
//   a = u - v
//   b = v + floor(a / 2)
// The decoder inverts the pair:
//   v = b - floor(a / 2)
//   u = a + v
// floor() is the mathematical floor, i.e. it rounds negative odd values
// towards negative infinity (e.g. floor(-7 / 2) == -4).
//
// The intermediate lifting values are kept in the signed integer range; no
// clipping to the sample range happens inside the core. Clipping is applied
// only after adding the prediction to the reconstructed residuals.
void JointChromaForward(int u, int v, int *a, int *b);
void JointChromaInverse(int a, int b, int *u, int *v);

// Floor division by two with rounding towards negative infinity.
int JointChromaFloorDiv2(int value);

// RDO choice between the independent (mode 0) and joint lifting (mode 1)
// candidate. Equal costs select the independent candidate.
int JointChromaChooseMode(uint64_t independent_cost, uint64_t joint_cost);

// Lightweight per-process counters used by the task tests to prove that
// real leaf CUs select both coding modes. The codec itself does not depend
// on the counters for any decision.
struct JointChromaStats {
  uint64_t encoder_decisions[2];  // [0] independent, [1] joint
  uint64_t decoder_modes[2];      // [0] independent, [1] joint
};

const JointChromaStats &JointChromaGetStats();
void JointChromaResetStats();
void JointChromaRecordEncoderChoice(int joint_mode);
void JointChromaRecordDecoderMode(int joint_mode);

}  // namespace xvc

#endif  // XVC_COMMON_LIB_JOINT_CHROMA_H_

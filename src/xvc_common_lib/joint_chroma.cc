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

#include "xvc_common_lib/joint_chroma.h"

namespace xvc {

int JointChromaFloorDiv2(int value) {
  if (value >= 0) {
    return value / 2;
  }
  // Integer division in C++ truncates towards zero. For a negative odd
  // value (e.g. -7) the mathematical floor of value / 2 is one less than
  // the truncated quotient, and (value - 1) / 2 produces it:
  //   floor(-7 / 2) = -4 == (-8) / 2
  // For negative even values the same expression gives the exact half.
  return (value - 1) / 2;
}

void JointChromaForward(int u, int v, int *a, int *b) {
  const int lifted_a = u - v;
  const int lifted_b = v + JointChromaFloorDiv2(lifted_a);
  *a = lifted_a;
  *b = lifted_b;
}

void JointChromaInverse(int a, int b, int *u, int *v) {
  const int recovered_v = b - JointChromaFloorDiv2(a);
  const int recovered_u = a + recovered_v;
  *v = recovered_v;
  *u = recovered_u;
}

int JointChromaChooseMode(uint64_t independent_cost, uint64_t joint_cost) {
  // On an exact tie the independent coding is preferred.
  return joint_cost < independent_cost ? 1 : 0;
}

namespace {

JointChromaStats g_joint_chroma_stats = { { 0, 0 }, { 0, 0 } };

}  // namespace

const JointChromaStats &JointChromaGetStats() {
  return g_joint_chroma_stats;
}

void JointChromaResetStats() {
  g_joint_chroma_stats.encoder_decisions[0] = 0;
  g_joint_chroma_stats.encoder_decisions[1] = 0;
  g_joint_chroma_stats.decoder_modes[0] = 0;
  g_joint_chroma_stats.decoder_modes[1] = 0;
}

void JointChromaRecordEncoderChoice(int joint_mode) {
  if (joint_mode == 1) {
    ++g_joint_chroma_stats.encoder_decisions[1];
  } else {
    ++g_joint_chroma_stats.encoder_decisions[0];
  }
}

void JointChromaRecordDecoderMode(int joint_mode) {
  if (joint_mode == 1) {
    ++g_joint_chroma_stats.decoder_modes[1];
  } else {
    ++g_joint_chroma_stats.decoder_modes[0];
  }
}

}  // namespace xvc

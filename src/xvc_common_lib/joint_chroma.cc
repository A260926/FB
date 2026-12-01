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

#include <atomic>

namespace xvc {

static std::atomic<uint64_t> g_joint_blocks(0);
static std::atomic<uint64_t> g_independent_blocks(0);

// Floor division by two, rounding towards negative infinity. C++ integer
// division truncates towards zero, so negative odd values need special care.
static int FloorDiv2(int value) {
  return value >= 0 ? (value >> 1) : -((-value + 1) >> 1);
}

void JointChromaForward(int u, int v, int *a, int *b) {
  const int diff = u - v;
  *a = diff;
  *b = v + FloorDiv2(diff);
}

void JointChromaInverse(int a, int b, int *u, int *v) {
  const int v_value = b - FloorDiv2(a);
  *v = v_value;
  *u = a + v_value;
}

int JointChromaSelectMode(const JointChromaCost &independent,
                          const JointChromaCost &joint) {
  const double independent_cost = static_cast<double>(independent.distortion) +
    independent.lambda * independent.bits;
  const double joint_cost = static_cast<double>(joint.distortion) +
    joint.lambda * joint.bits;
  // A tie, or a more expensive joint candidate, keeps independent coding.
  return joint_cost < independent_cost ? 1 : 0;
}

void JointChromaReconstructPair(int a, int b, int pred_u, int pred_v,
                                int max_value, int *rec_u, int *rec_v) {
  int u, v;
  JointChromaInverse(a, b, &u, &v);
  int u_sample = pred_u + u;
  int v_sample = pred_v + v;
  if (u_sample < 0) {
    u_sample = 0;
  } else if (u_sample > max_value) {
    u_sample = max_value;
  }
  if (v_sample < 0) {
    v_sample = 0;
  } else if (v_sample > max_value) {
    v_sample = max_value;
  }
  *rec_u = u_sample;
  *rec_v = v_sample;
}

void JointChromaStatisticsReset() {
  g_joint_blocks.store(0, std::memory_order_relaxed);
  g_independent_blocks.store(0, std::memory_order_relaxed);
}

JointChromaStatistics JointChromaStatisticsGet() {
  JointChromaStatistics stats;
  stats.joint_blocks = g_joint_blocks.load(std::memory_order_relaxed);
  stats.independent_blocks =
    g_independent_blocks.load(std::memory_order_relaxed);
  return stats;
}

void JointChromaStatisticsRecord(bool joint) {
  if (joint) {
    g_joint_blocks.fetch_add(1, std::memory_order_relaxed);
  } else {
    g_independent_blocks.fetch_add(1, std::memory_order_relaxed);
  }
}

}   // namespace xvc

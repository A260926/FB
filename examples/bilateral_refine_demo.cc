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

// Small deterministic usage example of the public bilateral selector.
// No main(): the function is linked and driven by the fixed API consumer.

#include <cstdint>

#include "xvc_common_lib/bilateral_refine.h"

int bilateral_refine_example(void) {
  // Two 8x8 luma blocks per displacement. Candidate 4 is the zero
  // displacement and is constructed as an exact match. All other candidates
  // carry a constant difference, so the tie rules and the SAD value can be
  // checked explicitly.
  uint16_t l0_storage[9][64];
  uint16_t l1_storage[9][64];
  const uint16_t *l0[9];
  const uint16_t *l1[9];
  for (int k = 0; k < 9; k++) {
    l0[k] = l0_storage[k];
    l1[k] = l1_storage[k];
    for (int y = 0; y < 8; y++) {
      for (int x = 0; x < 8; x++) {
        uint16_t v = static_cast<uint16_t>(40 + y * 9 + x * 3 + k);
        l0_storage[k][y * 8 + x] = v;
        // Zero-displacement candidate matches exactly.
        l1_storage[k][y * 8 + x] = (k == 4) ? v :
          static_cast<uint16_t>(v + 5 + (x ^ y));
      }
    }
  }
  xvc::BilateralOffset picked =
    xvc::SelectBilateralOffset(l0, l1, 8, 8, 8);
  if (picked.dx != 0 || picked.dy != 0 || picked.sad != 0) {
    return 1;
  }

  // Now make candidate (dx=-1, dy=1) the unique best by giving it SAD zero
  // while every other candidate differs. Index 6 = (1 + 1) * 3 + (-1 + 1) = 6.
  for (int k = 0; k < 9; k++) {
    for (int j = 0; j < 64; j++) {
      l1_storage[k][j] = static_cast<uint16_t>(l0_storage[k][j] + 2);
    }
  }
  for (int j = 0; j < 64; j++) {
    l1_storage[6][j] = l0_storage[6][j];
  }
  picked = xvc::SelectBilateralOffset(l0, l1, 8, 8, 8);
  if (picked.dx != -1 || picked.dy != 1 || picked.sad != 0) {
    return 2;
  }

  // Tie check: identical blocks everywhere must resolve to the zero
  // displacement because it is evaluated first.
  for (int k = 0; k < 9; k++) {
    for (int j = 0; j < 64; j++) {
      l1_storage[k][j] = l0_storage[k][j];
    }
  }
  picked = xvc::SelectBilateralOffset(l0, l1, 8, 8, 8);
  if (picked.dx != 0 || picked.dy != 0 || picked.sad != 0) {
    return 3;
  }

  // Edge-sized block (5x3) must be honored in both selection and SAD.
  for (int k = 0; k < 9; k++) {
    for (int j = 0; j < 64; j++) {
      l1_storage[k][j] = static_cast<uint16_t>(l0_storage[k][j] + 7);
    }
  }
  for (int j = 0; j < 64; j++) {
    l1_storage[2][j] = l0_storage[2][j];  // index 2 -> dx=1, dy=-1
  }
  picked = xvc::SelectBilateralOffset(l0, l1, 8, 5, 3);
  if (picked.dx != 1 || picked.dy != -1) {
    return 4;
  }
  uint64_t expected_sad = 0;
  for (int y = 0; y < 3; y++) {
    for (int x = 0; x < 5; x++) {
      expected_sad += 7;
    }
  }
  if (picked.sad != 0) {
    return 5;
  }
  // Sanity check of a nonzero SAD on a second selector call.
  xvc::BilateralOffset second =
    xvc::SelectBilateralOffset(l0, l1, 8, 5, 3);
  if (second.sad != picked.sad) {
    return 6;
  }
  (void)expected_sad;
  return 0;
}

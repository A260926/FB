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

// Standalone example for the public bilateral refinement selector.
//
// This translation unit is linked into task_support/fixed_consumer.cc (which
// provides main) and is also meant to be reusable from the public API. It
// exercises xvc::SelectBilateralOffset on small deterministic scalar samples
// and returns 0 only after every check passes.

#include <cstdint>
#include <cstdio>

#include "xvc_common_lib/bilateral_refine.h"

namespace {

constexpr int kBlock = 8;
constexpr int kSamples = kBlock * kBlock;
constexpr int kCandidates = 9;

#define DEMO_CHECK(cond)                                                      \
  do {                                                                        \
    if (!(cond)) {                                                            \
      std::fprintf(stderr, "bilateral_refine_demo:%d: check failed: %s\n",    \
                   __LINE__, #cond);                                          \
      return 1;                                                               \
    }                                                                         \
  } while (0)

// Independent scalar SAD for one candidate pair.
uint64_t ScalarSad(const uint16_t *l0, const uint16_t *l1, int stride,
                   int width, int height) {
  uint64_t sad = 0;
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      int diff = static_cast<int>(l0[y * stride + x]) -
                 static_cast<int>(l1[y * stride + x]);
      if (diff < 0) {
        diff = -diff;
      }
      sad += static_cast<uint64_t>(diff);
    }
  }
  return sad;
}

int RunSelectorChecks() {
  uint16_t block_l0[kCandidates][kSamples];
  uint16_t block_l1[kCandidates][kSamples];
  const uint16_t *l0[kCandidates];
  const uint16_t *l1[kCandidates];
  for (int k = 0; k < kCandidates; ++k) {
    l0[k] = block_l0[k];
    l1[k] = block_l1[k];
    for (int j = 0; j < kSamples; ++j) {
      block_l0[k][j] = static_cast<uint16_t>(100 + ((j * 7 + k * 13) % 150));
      // Every candidate starts with a one sample offset penalty.
      block_l1[k][j] = static_cast<uint16_t>(block_l0[k][j] + 1);
    }
  }

  // Candidate index 2 is (dx=+1, dy=-1). Make that pair exact, so it is the
  // unique SAD zero winner.
  const int winning_index = 2;
  const int expected_dx = winning_index % 3 - 1;   // +1
  const int expected_dy = winning_index / 3 - 1;   // -1
  for (int j = 0; j < kSamples; ++j) {
    block_l1[winning_index][j] = block_l0[winning_index][j];
  }

  xvc::BilateralOffset choice =
    xvc::SelectBilateralOffset(l0, l1, kBlock, kBlock, kBlock);
  DEMO_CHECK(choice.dx == expected_dx);
  DEMO_CHECK(choice.dy == expected_dy);
  DEMO_CHECK(choice.sad == 0);
  DEMO_CHECK(choice.sad == ScalarSad(l0[winning_index], l1[winning_index],
                                     kBlock, kBlock, kBlock));

  // All nine pairs identical: every SAD is zero and the zero displacement
  // (candidate index 4) must win the tie.
  for (int k = 0; k < kCandidates; ++k) {
    for (int j = 0; j < kSamples; ++j) {
      block_l1[k][j] = block_l0[k][j];
    }
  }
  choice = xvc::SelectBilateralOffset(l0, l1, kBlock, kBlock, kBlock);
  DEMO_CHECK(choice.dx == 0);
  DEMO_CHECK(choice.dy == 0);
  DEMO_CHECK(choice.sad == 0);

  // Edge sized block (8x5) with a unique winner at (dx=-1, dy=+1), index 6.
  for (int k = 0; k < kCandidates; ++k) {
    for (int j = 0; j < kSamples; ++j) {
      block_l0[k][j] = static_cast<uint16_t>(40 + ((j * 3 + k * 11) % 200));
      block_l1[k][j] = static_cast<uint16_t>(block_l0[k][j] + 5);
    }
  }
  const int edge_index = 6;  // (dy=+1, dx=-1)
  for (int y = 0; y < 5; ++y) {
    for (int x = 0; x < 8; ++x) {
      const int j = y * kBlock + x;
      block_l1[edge_index][j] = block_l0[edge_index][j];
    }
  }
  choice = xvc::SelectBilateralOffset(l0, l1, kBlock, 8, 5);
  DEMO_CHECK(choice.dx == -1);
  DEMO_CHECK(choice.dy == 1);
  DEMO_CHECK(choice.sad == 0);

  std::puts("bilateral_refine_demo selector checks passed");
  return 0;
}

}  // namespace

int bilateral_refine_example(void) {
  return RunSelectorChecks();
}

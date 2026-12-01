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

#ifndef XVC_COMMON_LIB_BILATERAL_REFINE_INTERNAL_H_
#define XVC_COMMON_LIB_BILATERAL_REFINE_INTERNAL_H_

#include "xvc_common_lib/bilateral_refine.h"
#include "xvc_common_lib/coding_unit.h"

namespace xvc {

// Luma subblock grid size used by the bilateral refinement.
constexpr int kBilateralSubblockSize = 8;

// Nine symmetric displacements (dx, dy) each in {-1, 0, 1}.
constexpr int kBilateralNumCandidates = 9;

// A CU is at most one CTU (64x64 luma), so the 8x8 grid has at most 64 cells.
constexpr int kBilateralMaxSubblocks =
  (constants::kMaxBlockSize / kBilateralSubblockSize) *
  (constants::kMaxBlockSize / kBilateralSubblockSize);

// Structural eligibility for the ordinary translational bi-prediction
// bilateral refinement. The stream level enable flag is checked separately.
//
// The current POC must lie strictly between the POCs of two distinct reference
// pictures and be equidistant from both. Reference identity is taken from the
// actual reference picture lists addressed by the CU reference indices, never
// from list positions alone. Only ordinary inter / merge / skip CUs without
// affine or local illumination compensation and with both luma dimensions at
// least kBilateralSubblockSize qualify.
bool BilateralRefineEligible(const CodingUnit &cu);

}  // namespace xvc

#endif  // XVC_COMMON_LIB_BILATERAL_REFINE_INTERNAL_H_

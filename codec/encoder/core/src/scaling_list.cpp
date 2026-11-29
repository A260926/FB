/*!
 * \copy
 *     Copyright (c)  2024, Cisco Systems
 *     All rights reserved.
 *
 *     Redistribution and use in source and binary forms, with or without
 *     modification, are permitted provided that the following conditions
 *     are met:
 *
 *        * Redistributions of source code must retain the above copyright
 *          notice, this list of conditions and the following disclaimer.
 *
 *        * Redistributions in binary form must reproduce the above copyright
 *          notice, this list of conditions and the following disclaimer in
 *          the documentation and/or other materials provided with the
 *          distribution.
 *
 *     THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 *     "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 *     LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS
 *     FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
 *     COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,
 *     INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,
 *     BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 *     LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
 *     CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 *     LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN
 *     ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 *     POSSIBILITY OF SUCH DAMAGE.
 *
 *
 * \file    scaling_list.cpp
 *
 * \brief   Custom H.264 scaling list table construction and SPS writing.
 *
 *************************************************************************************
 */

#include "scaling_list.h"

#include "encode_mb_aux.h"
#include "decode_mb_aux.h"
#include "wels_common_defs.h"
#include "golomb_common.h"
#include "macros.h"
#include "ls_defines.h"

namespace WelsEnc {

// Weighted integer quantization. The flat reference rule is
//   level = sign * ((FF + |c|) * MF >> 16);
// the decoder undoes a scaling list with
//   c' = (level * Weight * V) >> 4   with V = DequantCoeff,
// so folding the weight in requires MF' = MF * 16 / Weight (rounded). The
// inverse rule then gives (level * Weight * MF' * 2^q/6) >> 4, which matches
// the flat dequantization within one rounding unit. int64 intermediates keep
// the worst case (w small, |c| ~ 4080) inside range.
static inline int32_t WelsWeightedQuant (int32_t iCoeff, int16_t iFF, int16_t iMF, int16_t iWeight) {
  const int32_t iSign = WELS_SIGN (iCoeff);
  const int32_t iAbs = (iSign ^ iCoeff) - iSign;
  const int32_t iWeightedMF = (iMF * 16 + (iWeight >> 1)) / iWeight;
  const int64_t iLevel = (static_cast<int64_t> (iFF + iAbs) * iWeightedMF) >> 16;
  return static_cast<int32_t> ((iSign ^ iLevel) - iSign);
}

void WelsQuant4x4Scaled (int16_t* pDct, const int16_t* pFF, const int16_t* pMF,
                         const int16_t* pWeight) {
  for (int32_t i = 0; i < 16; ++i) {
    const int32_t j = i & 7;
    pDct[i] = static_cast<int16_t> (WelsWeightedQuant (pDct[i], pFF[j], pMF[j], pWeight[i]));
  }
}

void WelsQuantFour4x4Scaled (int16_t* pDct, const int16_t* pFF, const int16_t* pMF,
                             const int16_t* pWeight) {
  for (int32_t k = 0; k < 4; ++k) {
    for (int32_t i = 0; i < 16; ++i) {
      const int32_t j = i & 7;
      pDct[i] = static_cast<int16_t> (WelsWeightedQuant (pDct[i], pFF[j], pMF[j], pWeight[i]));
    }
    pDct += 16;
  }
}

void WelsQuantFour4x4MaxScaled (int16_t* pDct, const int16_t* pFF, const int16_t* pMF,
                                const int16_t* pWeight, int16_t* pMax) {
  for (int32_t k = 0; k < 4; ++k) {
    int16_t iMaxAbs = 0;
    for (int32_t i = 0; i < 16; ++i) {
      const int32_t j = i & 7;
      const int32_t iLevel = WelsWeightedQuant (pDct[i], pFF[j], pMF[j], pWeight[i]);
      if (iMaxAbs < WELS_ABS (iLevel))
        iMaxAbs = static_cast<int16_t> (WELS_ABS (iLevel));
      pDct[i] = static_cast<int16_t> (iLevel);
    }
    pMax[k] = iMaxAbs;
    pDct += 16;
  }
}

void WelsQuant4x4DcScaled (int16_t* pDct, int16_t iFF, int16_t iMF, int16_t iWeightDc) {
  for (int32_t i = 0; i < 16; ++i) {
    pDct[i] = static_cast<int16_t> (WelsWeightedQuant (pDct[i], iFF, iMF, iWeightDc));
  }
}

int32_t WelsHadamardQuant2x2Scaled (int16_t* pRs, int16_t iFF, int16_t iMF, int16_t iWeightDc,
                                    int16_t* pDct, int16_t* pBlock) {
  int16_t s[4];
  int32_t iDcNzc = 0;

  s[0] = pRs[0]  + pRs[32];
  s[1] = pRs[0]  - pRs[32];
  s[2] = pRs[16] + pRs[48];
  s[3] = pRs[16] - pRs[48];

  pRs[0] = 0;
  pRs[16] = 0;
  pRs[32] = 0;
  pRs[48] = 0;

  pDct[0] = s[0] + s[2];
  pDct[1] = s[0] - s[2];
  pDct[2] = s[1] + s[3];
  pDct[3] = s[1] - s[3];

  for (int32_t i = 0; i < 4; ++i) {
    pDct[i] = static_cast<int16_t> (WelsWeightedQuant (pDct[i], iFF, iMF, iWeightDc));
  }

  ST64 (pBlock, LD64 (pDct));

  for (int32_t i = 0; i < 4; ++i)
    iDcNzc += (pBlock[i] != 0);
  return iDcNzc;
}

int32_t WelsHadamardQuant2x2SkipScaled (int16_t* pRs, int16_t iFF, int16_t iMF, int16_t iWeightDc) {
  int16_t pDct[4], s[4];

  s[0] = pRs[0]  + pRs[32];
  s[1] = pRs[0]  - pRs[32];
  s[2] = pRs[16] + pRs[48];
  s[3] = pRs[16] - pRs[48];

  pDct[0] = s[0] + s[2];
  pDct[1] = s[0] - s[2];
  pDct[2] = s[1] + s[3];
  pDct[3] = s[1] - s[3];

  for (int32_t i = 0; i < 4; ++i) {
    if (WelsWeightedQuant (pDct[i], iFF, iMF, iWeightDc) != 0)
      return 1;
  }
  return 0;
}

void WelsDequant4x4Scaled (int16_t* pRes, const SScalingListTables* pTables, int32_t iList, int32_t iQp) {
  // decoder AC rule: (level * (Weight*V >> 4) + 8) >> 4, where the stored
  // multiplier already carries the Weight*V/16 scaling-list factor.
  const int32_t* pMul = pTables->iDequantAC[iList][iQp];
  for (int32_t i = 0; i < 16; ++i) {
    pRes[i] = static_cast<int16_t> ((pRes[i] * pMul[i] + 8) >> 4);
  }
}

void WelsDequantFour4x4Scaled (int16_t* pRes, const SScalingListTables* pTables, int32_t iList, int32_t iQp) {
  const int32_t* pMul = pTables->iDequantAC[iList][iQp];
  for (int32_t k = 0; k < 4; ++k) {
    for (int32_t i = 0; i < 16; ++i) {
      pRes[i] = static_cast<int16_t> ((pRes[i] * pMul[i] + 8) >> 4);
    }
    pRes += 16;
  }
}

void WelsDequantLumaDc4x4Scaled (int16_t* pRes, const SScalingListTables* pTables, int32_t iQp) {
  // inverse 4x4 Hadamard first, then the decoder DC rule
  // (H * (Weight*V >> 4) + 32) >> 6
  WelsIHadamard4x4Dc (pRes);
  const int32_t iMul = pTables->iDequantLumaDc[iQp];
  for (int32_t i = 0; i < 16; ++i) {
    pRes[i] = static_cast<int16_t> ((pRes[i] * iMul + 32) >> 6);
  }
}

void WelsDequantChromaDc2x2Scaled (int16_t* pDct, const SScalingListTables* pTables, int32_t iList, int32_t iQp) {
  // Mirror the decoder exactly: inverse 2x2 Hadamard then
  // (H * (Weight*V >> 4)) >> 5.
  // The four DC levels are stored contiguously and later placed at the block
  // positions [0, 16, 32, 48], so the output follows the decoder's
  // WelsChromaDcIdct ordering [H0, H1, H2, H3].
  const int32_t iMul = pTables->iDequantChromaDc[iList][iQp];
  const int32_t l0 = pDct[0];
  const int32_t l1 = pDct[1];
  const int32_t l2 = pDct[2];
  const int32_t l3 = pDct[3];

  pDct[0] = static_cast<int16_t> (((l0 + l1 + l2 + l3) * iMul) >> 5);
  pDct[1] = static_cast<int16_t> (((l0 - l1 + l2 - l3) * iMul) >> 5);
  pDct[2] = static_cast<int16_t> (((l0 + l1 - l2 - l3) * iMul) >> 5);
  pDct[3] = static_cast<int16_t> (((l0 - l1 - l2 + l3) * iMul) >> 5);
}



// 4x4 residual zig-zag scan order (H.264 Table 7-3)
static const uint8_t kuiZigzagScan4x4[16] = {
  0,  1,  4,  8,
  5,  2,  3,  6,
  9, 12, 13, 10,
  7, 11, 14, 15
};

void WelsInitScalingListTables (const uint8_t kuiScalingLists[SCALING_LIST_NUM_4X4][16],
                                SScalingListTables* pTables) {
  pTables->bEnabled = true;
  for (int32_t iList = 0; iList < SCALING_LIST_NUM_4X4; ++iList) {
    for (int32_t i = 0; i < 16; ++i) {
      const uint8_t kuiWeight = kuiScalingLists[iList][i];
      pTables->uiScalingList4x4[iList][i] = kuiWeight;
      // The weighted coefficient (coeff * weight) is fed into plain scalar
      // quantization; keep the 16-bit weight next to it for dequantization.
      pTables->iQuantWeight[iList][i] = static_cast<int16_t> (kuiWeight);
    }
  }

  // Inverse quantization tables mirroring the decoder's scaling-list formulas:
  //   AC:        (level * Weight * V + 8) >> 4
  //   luma DC:   (Hadamard * Weight * V + 32) >> 6
  //   chroma DC: (Hadamard * Weight * V) >> 5
  // The decoder keeps Weight*V in a uint16 table, so products above 65535 are
  // truncated; reproduce that truncation here to stay sample-exact.
  for (int32_t iList = 0; iList < SCALING_LIST_NUM_4X4; ++iList) {
    for (int32_t iQp = 0; iQp <= SCALING_LIST_QP_MAX; ++iQp) {
      for (int32_t i = 0; i < 16; ++i) {
        pTables->iDequantAC[iList][iQp][i] =
          (static_cast<int32_t> (pTables->uiScalingList4x4[iList][i]) * g_kuiDequantCoeff[iQp][i & 7]) & 0xFFFF;
      }
      pTables->iDequantLumaDc[iQp] =
        (static_cast<int32_t> (pTables->uiScalingList4x4[SCALING_LIST_INTRA_Y][0]) * g_kuiDequantCoeff[iQp][0]) & 0xFFFF;
      pTables->iDequantChromaDc[iList][iQp] =
        (static_cast<int32_t> (pTables->uiScalingList4x4[iList][0]) * g_kuiDequantCoeff[iQp][0]) & 0xFFFF;
    }
  }
}

// Emit one 4x4 list following 7.4.2.1.2: delta_scale values walk the list in
// scan order, nextScale = (lastScale + deltaScale + 256) % 256.
static void WelsWriteScalingList4x4 (const uint8_t kuiScalingList[16], SBitStringAux* pBs) {
  int32_t iLastScale = 8;
  int32_t iNextScale = 8;
  for (int32_t j = 0; j < 16; ++j) {
    if (iNextScale != 0) {
      iNextScale = kuiScalingList[kuiZigzagScan4x4[j]];
      int32_t iDeltaScale = iNextScale - iLastScale;
      if (iDeltaScale > 127)
        iDeltaScale -= 256;
      else if (iDeltaScale < -128)
        iDeltaScale += 256;
      BsWriteSE (pBs, iDeltaScale);
      iLastScale = iNextScale;
    }
  }
}

void WelsWriteSpsScalingLists (const uint8_t kuiScalingLists[SCALING_LIST_NUM_4X4][16],
                               SBitStringAux* pBs) {
  SBitStringAux* pLocalBs = pBs;
  // seq_scaling_matrix_present_flag
  BsWriteOneBit (pLocalBs, 1);
  // 4:2:0 carries eight lists: six 4x4 and two (unused) 8x8. Every list is
  // explicitly present; the 8x8 entries keep the default flat lists.
  for (int32_t i = 0; i < SCALING_LIST_NUM_4X4; ++i) {
    BsWriteOneBit (pLocalBs, 1); // seq_scaling_list_present_flag[i]
    WelsWriteScalingList4x4 (kuiScalingLists[i], pLocalBs);
  }
  for (int32_t i = 0; i < 2; ++i) {
    BsWriteOneBit (pLocalBs, 0); // 8x8 lists not supported by this encoder
  }
}

} // namespace WelsEnc

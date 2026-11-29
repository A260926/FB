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
 * \file    scaling_list.h
 *
 * \brief   Custom H.264 scaling list support: per-QP/per-list quantization and
 *          inverse quantization tables plus SPS scaling list writing. The tables
 *          reproduce the arithmetic of the H.264 reference decoder so that the
 *          encoder reconstruction matches the decoder output sample by sample.
 *
 *************************************************************************************
 */

#ifndef WELS_SCALING_LIST_H__
#define WELS_SCALING_LIST_H__

#include "typedefs.h"
#include "wels_common_defs.h"

using namespace WelsCommon;

namespace WelsEnc {

// list ordering, matching SEncParamExt::uiScalingLists4x4
enum {
  SCALING_LIST_INTRA_Y = 0,
  SCALING_LIST_INTRA_U = 1,
  SCALING_LIST_INTRA_V = 2,
  SCALING_LIST_INTER_Y = 3,
  SCALING_LIST_INTER_U = 4,
  SCALING_LIST_INTER_V = 5,
  SCALING_LIST_NUM_4X4 = 6
};

#define SCALING_LIST_QP_MAX 51

/*
 * Tables derived from the six user scaling lists.
 *
 * Quantization is scalar: each transform coefficient (in raster order) is
 * weighted by the matching list entry and run through the plain FF/MF integer
 * quantization with a flat weight. Inverse quantization mirrors the decoder
 * formulas (including the chroma DC / I16x16 luma DC special cases).
 */
typedef struct TagScalingListTables {
  bool bEnabled;
  // user lists, raster order, values in [1, 255]
  uint8_t uiScalingList4x4[SCALING_LIST_NUM_4X4][16];
  // 16-bit quantization weights in raster order (the plain FF/MF scalar
  // quantizer is driven with MF*16/weight per coefficient)
  int16_t iQuantWeight[SCALING_LIST_NUM_4X4][16];
  // AC inverse quantization multipliers in raster order
  int32_t iDequantAC[SCALING_LIST_NUM_4X4][SCALING_LIST_QP_MAX + 1][16];
  // I16x16 luma DC inverse multiplier (list 0)
  int32_t iDequantLumaDc[SCALING_LIST_QP_MAX + 1];
  // 2x2 chroma DC inverse multiplier (lists 1/2 and 4/5)
  int32_t iDequantChromaDc[SCALING_LIST_NUM_4X4][SCALING_LIST_QP_MAX + 1];
} SScalingListTables;

// Build every table from the six raster-order user lists.
void WelsInitScalingListTables (const uint8_t kuiScalingLists[SCALING_LIST_NUM_4X4][16],
                                SScalingListTables* pTables);

// Write seq_scaling_matrix_present_flag and the six 4x4 lists (4:2:0, no 8x8).
// Lists are emitted in H.264 scan order using delta_scale rules.
void WelsWriteSpsScalingLists (const uint8_t kuiScalingLists[SCALING_LIST_NUM_4X4][16],
                               SBitStringAux* pBs);

/*
 * Scalar quantization for one 4x4 block (16 coefficients in raster order).
 * The per-coefficient weight is folded into MF/FF as MF*16/weight, which keeps
 * the int16 transform coefficients untouched and is equivalent to the H.264
 * reference scaling list quantization.
 */
void WelsQuant4x4Scaled (int16_t* pDct, const int16_t* pFF, const int16_t* pMF,
                         const int16_t* pWeight);
void WelsQuantFour4x4Scaled (int16_t* pDct, const int16_t* pFF, const int16_t* pMF,
                             const int16_t* pWeight);
void WelsQuantFour4x4MaxScaled (int16_t* pDct, const int16_t* pFF, const int16_t* pMF,
                                const int16_t* pWeight, int16_t* pMax);
void WelsQuant4x4DcScaled (int16_t* pDct, int16_t iFF, int16_t iMF, int16_t iWeightDc);
int32_t WelsHadamardQuant2x2Scaled (int16_t* pRes, int16_t iFF, int16_t iMF, int16_t iWeightDc,
                                    int16_t* pDct, int16_t* pBlock);
int32_t WelsHadamardQuant2x2SkipScaled (int16_t* pRes, int16_t iFF, int16_t iMF, int16_t iWeightDc);

/*
 * Inverse quantization matching the decoder scaling-list formulas exactly:
 *   AC:        (level * Weight * DequantCoeff + 8) >> 4
 *   luma DC:   (level * Weight * DequantCoeff + 32) >> 6 after the 4x4 Hadamard
 *   chroma DC: (level * Weight * DequantCoeff) >> 5 after the 2x2 Hadamard
 */
void WelsDequant4x4Scaled (int16_t* pRes, const SScalingListTables* pTables, int32_t iList, int32_t iQp);
void WelsDequantFour4x4Scaled (int16_t* pRes, const SScalingListTables* pTables, int32_t iList, int32_t iQp);
void WelsDequantLumaDc4x4Scaled (int16_t* pRes, const SScalingListTables* pTables, int32_t iQp);
void WelsDequantChromaDc2x2Scaled (int16_t* pDct, const SScalingListTables* pTables, int32_t iList, int32_t iQp);

} // namespace WelsEnc

#endif // WELS_SCALING_LIST_H__

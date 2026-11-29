#ifndef RATE_CONTROL_H_
#define RATE_CONTROL_H_
/*****************************************************************************
 * This file is part of Kvazaar HEVC encoder.
 *
 * Copyright (c) 2021, Tampere University, ITU/ISO/IEC, project contributors
 * All rights reserved.
 * 
 * Redistribution and use in source and binary forms, with or without modification,
 * are permitted provided that the following conditions are met:
 * 
 * * Redistributions of source code must retain the above copyright notice, this
 *   list of conditions and the following disclaimer.
 * 
 * * Redistributions in binary form must reproduce the above copyright notice, this
 *   list of conditions and the following disclaimer in the documentation and/or
 *   other materials provided with the distribution.
 * 
 * * Neither the name of the Tampere University or ITU/ISO/IEC nor the names of its
 *   contributors may be used to endorse or promote products derived from
 *   this software without specific prior written permission.
 * 
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
 * ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION HOWEVER CAUSED AND ON
 * ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 * INCLUDING NEGLIGENCE OR OTHERWISE ARISING IN ANY WAY OUT OF THE USE OF THIS
 ****************************************************************************/

/**
 * \ingroup Control
 * \file
 * \brief Functions related to rate control.
 */

#include "global.h" // IWYU pragma: keep

#include "encoderstate.h"
#include "pthread.h"

typedef struct kvz_rc_data {
  double *c_para[KVZ_MAX_GOP_LAYERS];
  double *k_para[KVZ_MAX_GOP_LAYERS];
  double pic_c_para[KVZ_MAX_GOP_LAYERS];
  double pic_k_para[KVZ_MAX_GOP_LAYERS];
  double previous_lambdas[KVZ_MAX_GOP_LAYERS + 1];
  double previous_frame_lambda;
  double *intra_bpp;
  double *intra_dis;
  double intra_pic_distortion;
  double intra_pic_bpp;

  double intra_alpha;
  double intra_beta;

  pthread_rwlock_t ck_ctu_lock[KVZ_MAX_GOP_LAYERS];
  pthread_mutex_t ck_frame_lock;
  pthread_mutex_t lambda_lock;
  pthread_mutex_t intra_lock;

  int smoothing_window;

  FILE* dist_file;
  FILE* bits_file;
  FILE* qp_file;
  FILE* lambda_file;
} kvz_rc_data;

kvz_rc_data * kvz_get_rc_data(const encoder_control_t * const encoder);
void kvz_free_rc_data(kvz_rc_data* data);

void kvz_set_picture_lambda_and_qp(encoder_state_t * const state);

void kvz_set_lcu_lambda_and_qp(encoder_state_t * const state,
                               vector2d_t pos);

void kvz_set_ctu_qp_lambda(encoder_state_t * const state, vector2d_t pos);
void kvz_update_after_picture(encoder_state_t * const state);
void kvz_estimate_pic_lambda(encoder_state_t * const state);

/**
 * \brief Form the per-picture ROI spatial bit budget.
 *
 * Must be called on the main encoder state after the frame-level rate
 * control allocation and before any CTU is encoded. The budget is stored
 * in state->frame->roi_target_bits and is immutable for the rest of the
 * picture.
 *
 * \return 1 when a non-zero ROI map was found and the budget is active,
 *         0 when the normal non-ROI rate control path must be used.
 */
int kvz_roi_rc_build_picture_budget(encoder_state_t * const state);

/**
 * \brief Set lambda and QP of one CTU from the ROI spatial budget.
 *
 * Uses the per-CTU alpha/beta model and only the global legal lambda/QP
 * ranges as limits. VAQ is applied afterwards with the existing rules.
 *
 * \return 1 when the ROI path handled the CTU, 0 when the caller must
 *         fall back to the regular rate control path.
 */
int kvz_roi_rc_set_lcu_lambda_and_qp(encoder_state_t * const state,
                                     vector2d_t pos);

/**
 * \brief Solve the clamped water-filling budget for one picture.
 *
 * t_i = clamp(c * b_i * r_i, B*p_i/(4P), 4B*p_i/P) with a single shared
 * c >= 0 chosen so that sum(t_i) = B. The b_i weights are floored to
 * 1e-12*p_i/P and renormalized; if every input weight is zero or
 * non-finite, area proportions p_i/P are used instead.
 *
 * \param b_in         spatial weights before the one-bit floor
 * \param r            ROI factors 2^(-d_i/6)
 * \param pixels       effective CTU pixel counts p_i
 * \param total_pixels P = sum(p_i)
 * \param B            picture target bits
 * \param num_ctu      number of CTUs
 * \param targets_out  solved per-CTU targets
 * \return the chosen c, or a negative value when B is not positive and
 *         finite (the caller must use the normal rate control path).
 */
double kvz_roi_rc_solve_budget(const double *b_in,
                               const double *r,
                               const double *pixels,
                               double total_pixels,
                               double B,
                               int num_ctu,
                               double *targets_out);

/**
 * \brief Map a (tile-local) CTU to a ROI array index.
 *
 * The mapping is floor((x+off_x)*roi_w/ctu_columns) and likewise for y,
 * matching the scaling used by the legacy delta QP ROI path.
 */
int kvz_roi_rc_map_index(const int8_t *roi_array,
                         int roi_width,
                         int roi_height,
                         int ctu_x,
                         int ctu_y,
                         int ctu_columns,
                         int ctu_rows,
                         int tile_offset_x,
                         int tile_offset_y);

#endif // RATE_CONTROL_H_

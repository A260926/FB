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

  /**
   * \brief Number of complete frame-level ROI budgets formed.
   *
   * Used as an internal observation point: it must increase exactly once
   * per frame that uses the roi-rc budget path, regardless of tiles, WPP
   * or overlapped frame encoding.
   */
  uint64_t roi_rc_budget_frames;

  /**
   * \brief Number of formed budgets that failed the conservation check.
   */
  uint64_t roi_rc_budget_failures;

  /** \brief Sum of the most recently formed frame budget. */
  double roi_rc_budget_sum;

  /** \brief Number of CTUs in the most recently formed frame budget. */
  int roi_rc_budget_ctu_count;

  /** \brief Frame number of the most recently formed frame budget. */
  int roi_rc_budget_frame_num;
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
 * \brief Form the per-frame ROI-aware bit budget for the current frame.
 *
 * Must be called once per frame before any CTU starts encoding, on the main
 * encoder state. The result is stored in frame->lcu_stats[i].roi_target_bits.
 *
 * \param state               main encoder state
 * \param frame_target_bits   frame-level rate control target B
 */
void kvz_roi_rc_prepare_frame(encoder_state_t * const state,
                              double frame_target_bits);

double kvz_roi_rc_ctu_pixels(int frame_width, int frame_height, int ctu_x, int ctu_y);
int kvz_roi_rc_map_dqp(const int8_t *roi_array,
                       int roi_width, int roi_height,
                       int ctu_x, int ctu_y,
                       int ctu_columns, int ctu_rows);
int kvz_roi_rc_allocate_bits(int count,
                             const double *weights,
                             const double *areas,
                             const int *roi_dqp,
                             double total_bits,
                             double *targets);

/**
 * \brief Internal observation of the shared roi-rc budget state.
 *
 * Used by the internal tests to check that exactly one complete budget is
 * formed per frame regardless of tiles, WPP or overlapped frame encoding.
 */
typedef struct kvz_roi_rc_stats {
  uint64_t budget_frames;
  uint64_t budget_failures;
  double last_budget_sum;
  int last_budget_ctu_count;
  int last_budget_frame_num;
} kvz_roi_rc_stats;

void kvz_roi_rc_get_stats(const struct kvz_rc_data *rc,
                          kvz_roi_rc_stats *stats);

/**
 * \brief Internal observation of one CTU in roi-rc mode.
 *
 * \param state   encoder state (leaf or main) of the frame of interest
 * \param index   index in frame->lcu_stats (global raster order)
 */
typedef struct kvz_roi_rc_ctu_observation {
  int frame_num;
  bool roi_rc_active;
  int ctu_count;
  double budget_bits;
  double target_bits;
  int roi_dqp;
  double model_lambda;
  double final_lambda;
  int final_qp;
  uint32_t actual_bits;
  uint32_t train_bits;
  double train_lambda;
  double rc_alpha;
  double rc_beta;
} kvz_roi_rc_ctu_observation;

int kvz_roi_rc_get_ctu_observation(const encoder_state_t *state,
                                   int index,
                                   kvz_roi_rc_ctu_observation *out);

#endif // RATE_CONTROL_H_

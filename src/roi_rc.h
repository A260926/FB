#ifndef ROI_RC_H_
#define ROI_RC_H_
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
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
 * ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 * INCLUDING NEGLIGENCE OR OTHERWISE ARISING IN ANY WAY OUT OF THE USE OF THIS
 ****************************************************************************/

/**
 * \ingroup Control
 * \file
 * \brief Optional ROI-driven spatial bit budget (--roi-rc).
 *
 * When enabled with a positive bitrate and the lambda rate-control algorithm,
 * a non-zero per-frame ROI delta-QP map first reshapes the frame-level bit
 * budget B into per-CTU target bits.  The ordinary alpha/beta CTU rate model
 * then converts each t_i / p_i into lambda and QP; the ROI offsets are never
 * added back to QP.  Real CABAC bits and the actual post-VAQ lambda are fed
 * back into the existing model training.
 *
 * The budget is computed once per frame and stored in the per-frame encoder
 * state; it is never global state and is never normalized more than once.
 */

#include "kvazaar.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * \brief Per-CTU runtime observation captured after a frame is written.
 *
 * These fields are internal observation points for the roi_rate_control
 * test binary; they are not part of the public API.
 */
typedef struct kvz_roi_rc_ctu_obs {
  double target_bits;   //!< Planned roi_target_bits[t_i] used for this CTU
  double pixels;        //!< Effective luma pixel area p_i
  double lambda;        //!< Model lambda used before VAQ (lcu_stats.lambda)
  double adjust_lambda; //!< Actual lambda after VAQ, 0 when VAQ disabled
  double rc_alpha;      //!< Per-CTU alpha used for this frame's model
  double rc_beta;       //!< Per-CTU beta used for this frame's model
  uint32_t bits;        //!< Real CABAC bits measured at the CTU write point
  int qp;               //!< Model QP before VAQ
  int adjust_qp;        //!< QP after VAQ
} kvz_roi_rc_ctu_obs;

/**
 * \brief One immutable-per-frame ROI-RC budget record.
 *
 * A record is created by kvz_roi_rc_prepare_frame exactly once per encoded
 * frame and owned by the encoder control's trace.  The test binary enumerates
 * records to check that every frame received exactly one complete budget.
 */
typedef struct kvz_roi_rc_frame_record {
  int frame_num;          //!< Global encoder frame number (state->frame->num)
  int poc;                //!< Picture order count of the encoded frame
  int num_ctus;           //!< ctu_columns * ctu_rows
  int ctu_columns;        //!< Global CTU grid width
  int ctu_rows;           //!< Global CTU grid height
  int roi_width;          //!< ROI map width (0 when no map)
  int roi_height;         //!< ROI map height (0 when no map)
  int map_present;        //!< An ROI array was attached to the frame
  int map_nonzero;        //!< At least one mapped offset was non-zero
  int active;             //!< A non-zero ROI budget was solved and used
  double B;               //!< Original frame-level target bits
  double solve_c;         //!< Common non-negative multiplier chosen by the solver

  int *roi_d;                       //!< Mapped ROI offset d_i per global CTU
  double *roi_target_bits;          //!< Final per-CTU budget t_i (the source-level roi_target_bits)
  kvz_roi_rc_ctu_obs *ctu;          //!< Runtime observation, filled at bitstream write
} kvz_roi_rc_frame_record;

typedef struct kvz_roi_rc_trace {
  kvz_roi_rc_frame_record **records;
  int count;
  int capacity;
} kvz_roi_rc_trace;

/**
 * \brief Solve the ROI spatial budget allocation.
 *
 * Implements the specified procedure:
 *   - raw_b[i] is the spatial weight used by the original lcu_allocate_bits
 *     before its one-bit floor (1/CTU count on the first frames, otherwise
 *     the normalized complexity weights);
 *   - each b_i is raised to at least 1e-12 * p_i / P and renormalized; if
 *     every raw weight is zero, area proportions p_i / P are used instead;
 *   - r_i = 2^(-d_i / 6);
 *   - t_i = clamp(c * b_i * r_i, B * p_i / (4 P), 4 B * p_i / P);
 *   - the single non-negative c is chosen so that sum(t_i) == B.
 *
 * All arithmetic is double precision; outputs are neither rounded per CTU
 * nor forced to one bit.  Blocks hitting either bound simultaneously are
 * handled by the bracketed solve.
 *
 * \param B       Frame target bits; must be positive and finite
 * \param raw_b   Input weights, length n (zero entries are allowed)
 * \param d       ROI delta offsets per CTU, length n
 * \param p       Effective luma pixel areas per CTU, length n (positive)
 * \param n       Number of CTUs
 * \param out_t   Output budgets, length n
 * \param out_c   If non-NULL, receives the solved multiplier c
 * \return 1 on success, 0 when B or the geometry is invalid (caller then
 *         uses the original rate-control path)
 */
int kvz_roi_rc_solve(double B,
                     const double *raw_b,
                     const int *d,
                     const int *p,
                     int n,
                     double *out_t,
                     double *out_c);

/**
 * \brief Build the per-frame ROI budget and record for the current frame.
 *
 * Called once from encoder_state_init_new_frame after the frame-level rate
 * control has produced B and before any CTU starts encoding.  No-op when
 * cfg->roi_rc is disabled.  The record pointer is stored in
 * state->frame->roi_rc_record for the CTU setter and the observation hook.
 */
struct encoder_state_t;
void kvz_roi_rc_prepare_frame(struct encoder_state_t *state);

/**
 * \brief Snapshot per-CTU runtime stats into the frame record.
 *
 * Called from the main bitstream write path after all CTUs of the frame have
 * been encoded and written.  No-op when the frame has no record.
 */
void kvz_roi_rc_capture_observation(struct encoder_state_t *state);

/**
 * \brief Free a trace and all of its records.
 */
void kvz_roi_rc_trace_free(struct kvz_roi_rc_trace *trace);

/* Observation accessors used by tests/roi_rate_control.c.  The encoder
 * pointer is the opaque kvz_encoder returned by kvz_api.encoder_open. */
int kvz_roi_rc_trace_count(const kvz_encoder *encoder);
const kvz_roi_rc_frame_record *kvz_roi_rc_trace_record(const kvz_encoder *encoder, int index);

/**
 * \brief Copy per-CTU lcu_stats of encoder state 0 (owf=0 test runs).
 *
 * Internal observation point for the compatibility group so that the
 * roi-rc-off reference path can be compared at CTU granularity.
 * \return 1 if the CTU index exists, 0 otherwise.
 */
int kvz_roi_rc_test_ctu_stats(const kvz_encoder *encoder, int ctu,
                               double *weight, double *lambda,
                               double *adjust_lambda, int *qp, int *adjust_qp,
                               uint32_t *bits, double *rc_alpha, double *rc_beta,
                               double *pixels);

#ifdef __cplusplus
}
#endif

#endif // ROI_RC_H_

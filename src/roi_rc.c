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
 * \brief ROI-driven spatial bit budget allocation (optional --roi-rc).
 */

#include "roi_rc.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "encoder.h"
#include "encoderstate.h"
#include "kvazaar_internal.h"

#define ROI_RC_WEIGHT_FLOOR 1e-12

static double roi_rc_clamp(double v, double lo, double hi)
{
  if (isnan(v)) return hi;
  return v < lo ? lo : (v > hi ? hi : v);
}

/**
 * \brief Sum of the clamped allocations for a given common multiplier c.
 */
static double roi_rc_allocated_sum(double c,
                                   const double *a,
                                   const double *lo,
                                   const double *hi,
                                   int n)
{
  double sum = 0.0;
  for (int i = 0; i < n; ++i) {
    double v = c * a[i];
    sum += roi_rc_clamp(v, lo[i], hi[i]);
  }
  return sum;
}

int kvz_roi_rc_solve(double B,
                     const double *raw_b,
                     const int *d,
                     const int *p,
                     int n,
                     double *out_t,
                     double *out_c)
{
  if (n <= 0 || !raw_b || !d || !p || !out_t) return 0;
  if (!isfinite(B) || B <= 0.0) return 0;

  double P = 0.0;
  for (int i = 0; i < n; ++i) {
    if (p[i] <= 0) return 0;
    P += (double)p[i];
  }
  if (!isfinite(P) || P <= 0.0) return 0;

  double *b  = MALLOC(double, n);
  double *a  = MALLOC(double, n);
  double *lo = MALLOC(double, n);
  double *hi = MALLOC(double, n);
  if (!b || !a || !lo || !hi) {
    FREE_POINTER(b);
    FREE_POINTER(a);
    FREE_POINTER(lo);
    FREE_POINTER(hi);
    return 0;
  }

  // The original spatial weights are normalized complexity weights (sum ~ 1)
  // or uniform 1/N on the first frames.  If every weight is zero (or
  // non-finite), fall back to area proportions.
  int has_positive_weight = 0;
  for (int i = 0; i < n; ++i) {
    if (isfinite(raw_b[i]) && raw_b[i] > 0.0) {
      has_positive_weight = 1;
      break;
    }
  }

  double sum_b = 0.0;
  for (int i = 0; i < n; ++i) {
    const double area_frac = (double)p[i] / P;
    if (!has_positive_weight) {
      b[i] = area_frac;
    } else {
      double bi = (isfinite(raw_b[i]) && raw_b[i] > 0.0) ? raw_b[i] : 0.0;
      // Raise every weight to at least the tiny area-relative floor and
      // renormalize so that zero weights still take part in the solve.
      b[i] = MAX(bi, ROI_RC_WEIGHT_FLOOR * area_frac);
    }
    sum_b += b[i];
  }
  if (!(sum_b > 0.0) || !isfinite(sum_b)) {
    // Defensive: should be unreachable because the floor is positive.
    for (int i = 0; i < n; ++i) b[i] = (double)p[i] / P;
    sum_b = 1.0;
  }
  for (int i = 0; i < n; ++i) b[i] /= sum_b;

  for (int i = 0; i < n; ++i) {
    const double r = pow(2.0, -(double)d[i] / 6.0);
    a[i] = b[i] * r;
    if (!(a[i] > 0.0) || !isfinite(a[i])) a[i] = b[i];

    const double area_frac = (double)p[i] / P;
    lo[i] = B * area_frac / 4.0;
    hi[i] = 4.0 * B * area_frac;
    if (!(lo[i] > 0.0) || !isfinite(lo[i])) lo[i] = 0.0;
    if (!(hi[i] >= lo[i]) || !isfinite(hi[i])) hi[i] = lo[i];
  }

  // F(0) = sum(lo) = B/4 < B and F(infinity) = sum(hi) = 4B > B, so a
  // non-negative solution always exists.  Bracketing handles blocks that
  // simultaneously sit at the lower or upper bound.
  double c_lo = 0.0;
  double c_hi = 1.0;
  double f_hi = roi_rc_allocated_sum(c_hi, a, lo, hi, n);
  int bracket_guard = 0;
  while (f_hi < B && c_hi < 1e290 && bracket_guard < 200) {
    c_hi *= 2.0;
    f_hi = roi_rc_allocated_sum(c_hi, a, lo, hi, n);
    ++bracket_guard;
  }
  if (!(f_hi >= B) || !isfinite(c_hi)) {
    FREE_POINTER(b); FREE_POINTER(a); FREE_POINTER(lo); FREE_POINTER(hi);
    return 0;
  }

  // Bisection on the monotone continuous F(c).  The stall check must happen
  // before the endpoint update, otherwise the just-updated endpoint always
  // compares equal to the midpoint and the loop would stop after one step.
  double c = 0.0;
  for (int iter = 0; iter < 160; ++iter) {
    double c_mid = 0.5 * (c_lo + c_hi);
    if (c_mid == c_lo || c_mid == c_hi) break;  // double precision exhausted
    double f_mid = roi_rc_allocated_sum(c_mid, a, lo, hi, n);
    if (f_mid < B) {
      c_lo = c_mid;
    } else {
      c_hi = c_mid;
    }
    c = 0.5 * (c_lo + c_hi);
  }

  // Newton polish using the derivative of the active (linear) blocks.  This
  // tightens sum(t_i) to round-off when blocks are in the linear region; if
  // the solution sits on a fully saturated plateau there is no derivative and
  // the bisection result is kept.
  for (int iter = 0; iter < 12; ++iter) {
    double F = 0.0;
    double dF = 0.0;
    for (int i = 0; i < n; ++i) {
      double v = c * a[i];
      double t = roi_rc_clamp(v, lo[i], hi[i]);
      F += t;
      if (v > lo[i] && v < hi[i]) dF += a[i];
    }
    double residual = B - F;
    if (fabs(residual) <= 1e-12 * B) break;
    if (!(dF > 0.0) || !isfinite(dF)) break;
    double c_new = c + residual / dF;
    if (!isfinite(c_new) || c_new < 0.0) break;
    c = c_new;
  }

  for (int i = 0; i < n; ++i) {
    double v = c * a[i];
    out_t[i] = roi_rc_clamp(v, lo[i], hi[i]);
  }
  if (out_c) *out_c = c;

  FREE_POINTER(b);
  FREE_POINTER(a);
  FREE_POINTER(lo);
  FREE_POINTER(hi);
  return 1;
}

static kvz_roi_rc_trace *roi_rc_trace_create(void)
{
  kvz_roi_rc_trace *trace = calloc(1, sizeof(kvz_roi_rc_trace));
  return trace;
}

void kvz_roi_rc_trace_free(kvz_roi_rc_trace *trace)
{
  if (!trace) return;
  for (int i = 0; i < trace->count; ++i) {
    kvz_roi_rc_frame_record *rec = trace->records[i];
    if (rec) {
      FREE_POINTER(rec->roi_d);
      FREE_POINTER(rec->roi_target_bits);
      FREE_POINTER(rec->ctu);
      free(rec);
    }
  }
  FREE_POINTER(trace->records);
  free(trace);
}

static kvz_roi_rc_frame_record *roi_rc_trace_append(kvz_roi_rc_trace *trace)
{
  if (trace->count == trace->capacity) {
    int new_cap = trace->capacity ? trace->capacity * 2 : 16;
    kvz_roi_rc_frame_record **new_records =
      realloc(trace->records, (size_t)new_cap * sizeof(*trace->records));
    if (!new_records) return NULL;
    trace->records = new_records;
    trace->capacity = new_cap;
  }
  kvz_roi_rc_frame_record *rec = calloc(1, sizeof(*rec));
  if (!rec) return NULL;
  trace->records[trace->count++] = rec;
  return rec;
}

void kvz_roi_rc_prepare_frame(encoder_state_t *state)
{
  const encoder_control_t *ctrl = state->encoder_control;
  if (!ctrl || !ctrl->cfg.roi_rc) return;

  encoder_control_t *ctrl_mut = (encoder_control_t *)ctrl;
  if (!ctrl_mut->roi_rc_trace) {
    ctrl_mut->roi_rc_trace = roi_rc_trace_create();
    if (!ctrl_mut->roi_rc_trace) return;
  }
  kvz_roi_rc_trace *trace = ctrl_mut->roi_rc_trace;

  const int ctu_columns = ctrl->in.width_in_lcu;
  const int ctu_rows = ctrl->in.height_in_lcu;
  const int n = ctu_columns * ctu_rows;
  if (n <= 0) return;

  kvz_roi_rc_frame_record *rec = roi_rc_trace_append(trace);
  if (!rec) return;

  rec->frame_num = state->frame->num;
  rec->poc = state->frame->poc;
  rec->num_ctus = n;
  rec->ctu_columns = ctu_columns;
  rec->ctu_rows = ctu_rows;
  rec->roi_target_bits = calloc((size_t)n, sizeof(double));
  rec->roi_d = calloc((size_t)n, sizeof(int));
  rec->ctu = calloc((size_t)n, sizeof(kvz_roi_rc_ctu_obs));
  if (!rec->roi_target_bits || !rec->roi_d || !rec->ctu) {
    // Leave the record in the trace; the CTU path treats a missing budget as
    // the ordinary rate-control path because active stays zero.
    state->frame->roi_rc_record = rec;
    return;
  }

  const kvz_picture *src = state->tile->frame->source;
  const int map_present = src && src->roi.roi_array &&
                          src->roi.width > 0 && src->roi.height > 0;
  rec->map_present = map_present ? 1 : 0;
  if (map_present) {
    rec->roi_width = src->roi.width;
    rec->roi_height = src->roi.height;
  }

  int *d = MALLOC(int, n);
  int *p = MALLOC(int, n);
  double *b = MALLOC(double, n);
  if (!d || !p || !b) {
    FREE_POINTER(d); FREE_POINTER(p); FREE_POINTER(b);
    state->frame->roi_rc_record = rec;
    return;
  }

  int map_nonzero = 0;
  for (int gy = 0; gy < ctu_rows; ++gy) {
    for (int gx = 0; gx < ctu_columns; ++gx) {
      const int idx = gx + gy * ctu_columns;

      // Same mapping as the legacy ROI branch: global CTU coordinates map into
      // the ROI grid with floor scaling; tile-local coordinates already have
      // the tile offset added by the caller in the CTU setter.  Here we walk
      // global coordinates directly.
      int roi_x = 0, roi_y = 0, dv = 0;
      if (map_present) {
        roi_x = (int)((int64_t)gx * src->roi.width / ctu_columns);
        roi_y = (int)((int64_t)gy * src->roi.height / ctu_rows);
        if (roi_x >= src->roi.width) roi_x = src->roi.width - 1;
        if (roi_y >= src->roi.height) roi_y = src->roi.height - 1;
        const int roi_index = roi_x + roi_y * src->roi.width;
        dv = src->roi.roi_array[roi_index];
        if (dv != 0) map_nonzero = 1;
      }
      d[idx] = dv;

      // Effective picture pixels of this CTU (edge CTUs are clipped to the
      // real frame dimensions, matching lcu_stats[].pixels).
      p[idx] = state->frame->lcu_stats[idx].pixels;
      if (p[idx] <= 0) {
        const int pw = MIN(LCU_WIDTH, ctrl->cfg.width - gx * LCU_WIDTH);
        const int ph = MIN(LCU_WIDTH, ctrl->cfg.height - gy * LCU_WIDTH);
        p[idx] = MAX(1, pw * ph);
      }

      // The exact weight lcu_allocate_bits uses before its one-bit floor:
      // uniform 1/N for the frames before the OWF window, otherwise the
      // normalized complexity weights prepared by normalize_lcu_weights.
      if (state->frame->num > ctrl->cfg.owf) {
        b[idx] = state->frame->lcu_stats[idx].weight;
      } else {
        b[idx] = 1.0 / (double)n;
      }
    }
  }
  rec->map_nonzero = map_nonzero ? 1 : 0;

  const double B = state->frame->cur_pic_target_bits;
  rec->B = B;

  // Only a non-zero map with a valid positive frame budget activates the new
  // path.  No ROI or an all-zero map falls through to the original lambda RC
  // path, exactly as if the ROI array were not present.
  if (map_present && map_nonzero &&
      ctrl->cfg.target_bitrate > 0 &&
      isfinite(B) && B > 0.0) {
    double c = 0.0;
    if (kvz_roi_rc_solve(B, b, d, p, n, rec->roi_target_bits, &c)) {
      rec->active = 1;
      rec->solve_c = c;
    }
  }

  memcpy(rec->roi_d, d, (size_t)n * sizeof(int));

  FREE_POINTER(d);
  FREE_POINTER(p);
  FREE_POINTER(b);

  // Published only after the budget is complete and immutable for the frame.
  state->frame->roi_rc_record = rec;
}

void kvz_roi_rc_capture_observation(encoder_state_t *state)
{
  kvz_roi_rc_frame_record *rec = state->frame->roi_rc_record;
  if (!rec || !rec->ctu) return;

  const int n = rec->num_ctus;
  for (int i = 0; i < n; ++i) {
    const lcu_stats_t *s = &state->frame->lcu_stats[i];
    kvz_roi_rc_ctu_obs *o = &rec->ctu[i];
    o->target_bits = rec->roi_target_bits ? rec->roi_target_bits[i] : 0.0;
    o->pixels = (double)s->pixels;
    o->lambda = s->lambda;
    o->adjust_lambda = s->adjust_lambda;
    o->rc_alpha = s->rc_alpha;
    o->rc_beta = s->rc_beta;
    o->bits = s->bits;
    o->qp = s->qp;
    o->adjust_qp = s->adjust_qp;
  }
}

int kvz_roi_rc_trace_count(const kvz_encoder *encoder)
{
  const struct kvz_encoder *e = (const struct kvz_encoder *)encoder;
  if (!e || !e->control || !e->control->roi_rc_trace) return 0;
  return e->control->roi_rc_trace->count;
}

const kvz_roi_rc_frame_record *kvz_roi_rc_trace_record(const kvz_encoder *encoder, int index)
{
  const struct kvz_encoder *e = (const struct kvz_encoder *)encoder;
  if (!e || !e->control || !e->control->roi_rc_trace) return NULL;
  const kvz_roi_rc_trace *trace = e->control->roi_rc_trace;
  if (index < 0 || index >= trace->count) return NULL;
  return trace->records[index];
}

int kvz_roi_rc_test_ctu_stats(const kvz_encoder *encoder, int ctu,
                               double *weight, double *lambda,
                               double *adjust_lambda, int *qp, int *adjust_qp,
                               uint32_t *bits, double *rc_alpha, double *rc_beta,
                               double *pixels)
{
  const struct kvz_encoder *e = (const struct kvz_encoder *)encoder;
  if (!e || !e->states || e->num_encoder_states == 0) return 0;
  const encoder_state_t *state = &e->states[0];
  const int n = e->control->in.width_in_lcu * e->control->in.height_in_lcu;
  if (ctu < 0 || ctu >= n || !state->frame || !state->frame->lcu_stats) return 0;

  const lcu_stats_t *s = &state->frame->lcu_stats[ctu];
  if (weight) *weight = s->weight;
  if (lambda) *lambda = s->lambda;
  if (adjust_lambda) *adjust_lambda = s->adjust_lambda;
  if (qp) *qp = s->qp;
  if (adjust_qp) *adjust_qp = s->adjust_qp;
  if (bits) *bits = s->bits;
  if (rc_alpha) *rc_alpha = s->rc_alpha;
  if (rc_beta) *rc_beta = s->rc_beta;
  if (pixels) *pixels = (double)s->pixels;
  return 1;
}

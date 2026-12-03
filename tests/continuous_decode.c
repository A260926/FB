/*
 *  Copyright (c) 2012 The WebRTC project authors. All Rights Reserved.
 *
 *  Use of this source code is governed by a BSD-style license
 *  that can be found in the LICENSE file in the root of the source
 *  tree. An additional intellectual property rights grant can be found
 *  in the file PATENTS.  All contributing project authors may
 *  be found in the AUTHORS file in the root of the source tree.
 */

/*
 * tests/continuous_decode.c
 *
 * Regression tests for the continuous (frame-size switching) iLBC decode
 * path.
 *
 * The reference model is built from the same signal processing primitives, but
 * on genuinely separate history: it owns an absolute-source-sample residual
 * queue and an absolute-40-sample-subframe LPC queue.  It is never refreshed
 * from the instance being checked.  Under -DILBC_CONTINUOUS_TEST the
 * instance exposes the real residual it feeds the enhancer, the LPC used by
 * every 40 sample synthesis subframe together with its source coordinate, and
 * the PLC base gain; those are compared with the independent reference.
 *
 * The file defines task_cases / task_case_count (groups timeline, loss,
 * compatibility) and no main(); task_support/driver.c supplies main().
 */

#include "task_support/check.h"
#include "ilbc/interface/ilbc.h"

#include "../ilbc/defines.h"
#include "../ilbc/constants.h"
#include "../ilbc/unpack_bits.h"
#ifndef WEBRTC_ARCH_BIG_ENDIAN
#include "../ilbc/swap_bytes.h"
#endif
#include "../ilbc/simple_lsf_dequant.h"
#include "../ilbc/lsf_check.h"
#include "../ilbc/index_conv_dec.h"
#include "../ilbc/decoder_interpolate_lsf.h"
#include "../ilbc/decode_residual.h"
#include "../ilbc/decode_continuous.h"
#include "../ilbc/comp_corr.h"
#include "../ilbc/hp_output.h"
#include "../ilbc/state_construct.h"
#include "../ilbc/cb_construct.h"
#include "../ilbc/interpolate.h"
#include "../ilbc/lsf_to_poly.h"
#include "../ilbc/bw_expand.h"
#include "../ilbc/smooth_out_data.h"
#include "../ilbc/enh_upsample.h"
#include "../ilbc/nearest_neighbor.h"
#include "../ilbc/enhancer.h"
#include "../ilbc/refiner.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* deterministic non-silent speech                                      */
/* ------------------------------------------------------------------ */

static const int16_t kSine[64] = {
  0, 3212, 6393, 9512, 12539, 15446, 18204, 20787,
  23170, 25329, 27245, 28898, 30273, 31356, 32137, 32609,
  32767, 32609, 32137, 31356, 30273, 28898, 27245, 25329,
  23170, 20787, 18204, 15446, 12539, 9512, 6393, 3212,
  0, -3212, -6393, -9512, -12539, -15446, -18204, -20787,
  -23170, -25329, -27245, -28898, -30273, -31356, -32137, -32609,
  -32767, -32609, -32137, -31356, -30273, -28898, -27245, -25329,
  -23170, -20787, -18204, -15446, -12539, -9512, -6393, -3212
};

static void GenSpeech(int16_t *out, int n, int offset) {
  int i;
  for (i = 0; i < n; i++) {
    int k = offset + i;
    int32_t s1 = ((int32_t)kSine[k & 63] * 9000) >> 15;
    int32_t s2 = ((int32_t)kSine[(3 * k + 11) & 63] * 1200) >> 15;
    out[i] = (int16_t)(s1 + s2 / 3);
  }
}

/* A richer, sign-changing waveform: the intended speech generator is too
   self-similar for PLC history checks because a short and a long history
   window correlate almost equally.  This one alternates sign every 3 samples
   so residual history position matters. */
static void GenSpeechRich(int16_t *out, int n, int offset) {
  int i;
  for (i = 0; i < n; i++) {
    int k = offset + i;
    int32_t s1 = ((int32_t)kSine[(k * 7 + 3) & 63] * 7000) >> 15;
    int32_t s2 = ((int32_t)kSine[(k * 13 + 25) & 63] * 2000) >> 15;
    int32_t s3 = ((k % 6) < 3) ? 900 : -900;
    out[i] = (int16_t)(s1 + s2 / 2 + s3);
  }
}

/* ------------------------------------------------------------------ */
/* absolute residual queue: independent reference history              */
/* ------------------------------------------------------------------ */

#define REF_CAP 8192

typedef struct {
  int32_t tail;
  int16_t samples[REF_CAP];
} RefResidual;

static void RefResidualInit(RefResidual *q) {
  int i;
  q->tail = 0;
  for (i = 0; i < REF_CAP; i++) q->samples[i] = 0;
}

static int16_t RefResidualAt(const RefResidual *q, int32_t pos) {
  if (pos < 0 || pos >= q->tail) return 0;
  return q->samples[pos % REF_CAP];
}

static int16_t RefResidualRecent(const RefResidual *q, int32_t pos) {
  int32_t back = q->tail - 1 - pos;
  if (pos < 0 || back < 0 || back >= CONT_HIST_LEN) return 0;
  return RefResidualAt(q, pos);
}

static void RefResidualPush(RefResidual *q, const int16_t *v, int n) {
  int i;
  for (i = 0; i < n; i++) q->samples[(q->tail + i) % REF_CAP] = v[i];
  q->tail += n;
}

/* ------------------------------------------------------------------ */
/* absolute subframe keyed LPC queue                                   */
/* ------------------------------------------------------------------ */

#define REF_LPC_CAP 2048

typedef struct {
  int32_t keys[REF_LPC_CAP];
  int16_t lpc[REF_LPC_CAP][LPC_FILTERORDER + 1];
  int used;
} RefLpcQueue;

static void RefLpcInit(RefLpcQueue *q) {
  int i, j;
  for (i = 0; i < REF_LPC_CAP; i++) {
    q->keys[i] = -0x7fffffff;
    q->lpc[i][0] = 4096;
    for (j = 1; j <= LPC_FILTERORDER; j++) q->lpc[i][j] = 0;
  }
  q->used = 0;
}

static void RefLpcPut(RefLpcQueue *q, int32_t key, const int16_t *lpc) {
  int i;
  for (i = 0; i < q->used; i++) {
    if (q->keys[i] == key) {
      memcpy(q->lpc[i], lpc, sizeof(q->lpc[0]));
      return;
    }
  }
  if (q->used >= REF_LPC_CAP) return;
  q->keys[q->used] = key;
  memcpy(q->lpc[q->used], lpc, sizeof(q->lpc[0]));
  q->used++;
}

static void RefLpcGet(const RefLpcQueue *q, int32_t key, int16_t *out) {
  int i;
  for (i = 0; i < q->used; i++) {
    if (q->keys[i] == key) {
      memcpy(out, q->lpc[i], sizeof(q->lpc[0]));
      return;
    }
  }
  out[0] = 4096;
  for (i = 1; i <= LPC_FILTERORDER; i++) out[i] = 0;
}

static int32_t RefSubframeOf(int32_t sample) {
  if (sample >= 0) return sample / SUBL;
  return -(((-sample) + SUBL - 1) / SUBL);
}

/* ------------------------------------------------------------------ */
/* observation capture                                                  */
/* ------------------------------------------------------------------ */

#define TRACE_CAP 64

typedef struct {
  int res_count;
  int32_t res_pos;
  int16_t res[BLOCKL_MAX];
  int lpc_count;
  int32_t lpc_pos[TRACE_CAP];
  int32_t lpc_key[TRACE_CAP];
  int16_t lpc[TRACE_CAP][LPC_FILTERORDER + 1];
  int gain_count;
  int32_t gain_pos[TRACE_CAP];
  int32_t gain[TRACE_CAP];
} Trace;

static void TraceReset(Trace *t) {
  memset(t, 0, sizeof(*t));
  t->res_pos = -1;
}

static void TraceCb(void *user, int kind, int32_t pos, int32_t aux,
                    int16_t count, const int16_t *samples) {
  Trace *t = (Trace *)user;
  if (kind == ILBC_TRACE_RESIDUAL) {
    int i;
    t->res_count = count;
    t->res_pos = pos;
    for (i = 0; i < count && i < BLOCKL_MAX; i++) t->res[i] = samples[i];
  } else if (kind == ILBC_TRACE_LPC) {
    if (t->lpc_count < TRACE_CAP) {
      int i;
      t->lpc_pos[t->lpc_count] = pos;
      t->lpc_key[t->lpc_count] = aux;
      for (i = 0; i <= LPC_FILTERORDER; i++)
        t->lpc[t->lpc_count][i] = samples[i];
      t->lpc_count++;
    }
  } else if (kind == ILBC_TRACE_PLC_GAIN) {
    if (t->gain_count < TRACE_CAP) {
      t->gain_pos[t->gain_count] = pos;
      t->gain[t->gain_count] = aux;
      t->gain_count++;
    }
  }
}

/* ------------------------------------------------------------------ */
/* reference model                                                      */
/* ------------------------------------------------------------------ */

typedef struct {
  RefResidual res;             /* absolute residual, includes PLC residual */
  RefLpcQueue lpcq;            /* absolute subframe -> synthesis filter */
  int16_t enh_buf[ENH_BUFL + ENH_BUFL_FILTEROVERHEAD];
  int16_t enh_period[ENH_NBLOCKS_TOT];
  int16_t synth_mem[LPC_FILTERORDER];
  int16_t hp_y[4];
  int16_t hp_x[2];
  int16_t old_syntdenum[(LPC_FILTERORDER + 1) * NSUB_MAX];
  int16_t syntdenum[NSUB_MAX * (LPC_FILTERORDER + 1)];
  int16_t decresidual[BLOCKL_MAX];
  int16_t enh_in[BLOCKL_MAX + 2 * CONT_DELAY];
  int16_t enhanced[BLOCKL_MAX];
  int16_t lsfdeqold[LPC_FILTERORDER];
  int32_t history_end;
  int loss_total;
  int16_t prev_lpc[LPC_FILTERORDER + 1];
  int32_t prev_lag;
  int16_t prev_perSquare;
  int16_t prev_scale;
  int16_t prev_pli;
  int32_t seed;
  int last_lag;
  int16_t mode;
  int16_t blockl;
  int16_t nsub;
  int16_t state_short_len;
  int16_t lpc_n;
  int16_t nasub;
  int dummy_cons;
  int prev_enh_pl;
} Reference;

static int16_t RefGainForLoss(int total) {
  if (total <= 320) return 32767;
  if (total <= 640) return 29491;
  if (total <= 960) return 22938;
  if (total <= 1280) return 16384;
  return 0;
}

#include "_refmodel_continuous.c"

static void RefInit(Reference *r) {
  int i, j;
  RefResidualInit(&r->res);
  RefLpcInit(&r->lpcq);
  memset(r->enh_buf, 0, sizeof(r->enh_buf));
  for (i = 0; i < ENH_NBLOCKS_TOT; i++) r->enh_period[i] = 160;
  memset(r->synth_mem, 0, sizeof(r->synth_mem));
  memset(r->hp_y, 0, sizeof(r->hp_y));
  memset(r->hp_x, 0, sizeof(r->hp_x));
  memset(r->old_syntdenum, 0, sizeof(r->old_syntdenum));
  for (i = 0; i < NSUB_MAX; i++)
    r->old_syntdenum[i * (LPC_FILTERORDER + 1)] = 4096;
  memset(r->syntdenum, 0, sizeof(r->syntdenum));
  memset(r->decresidual, 0, sizeof(r->decresidual));
  memset(r->enhanced, 0, sizeof(r->enhanced));
  memcpy(r->lsfdeqold, WebRtcIlbcfix_kLsfMean, sizeof(r->lsfdeqold));
  r->history_end = 0;
  r->loss_total = 0;
  r->prev_lpc[0] = 4096;
  for (j = 1; j <= LPC_FILTERORDER; j++) r->prev_lpc[j] = 0;
  r->prev_lag = 120;
  r->prev_perSquare = 0;
  r->prev_scale = 0;
  r->prev_pli = 0;
  r->seed = 777;
  r->last_lag = 20;
  r->mode = 20;
  r->blockl = BLOCKL_20MS;
  r->nsub = NSUB_20MS;
  r->state_short_len = STATE_SHORT_LEN_20MS;
  r->lpc_n = LPC_N_20MS;
  r->nasub = NASUB_20MS;
  r->dummy_cons = 0;
  r->prev_enh_pl = 0;
}

static void RefSetMode(Reference *r, int16_t mode) {
  r->mode = mode;
  if (mode == 30) {
    r->blockl = BLOCKL_30MS;
    r->nsub = NSUB_30MS;
    r->nasub = NASUB_30MS;
    r->lpc_n = LPC_N_30MS;
    r->state_short_len = STATE_SHORT_LEN_30MS;
  } else {
    r->blockl = BLOCKL_20MS;
    r->nsub = NSUB_20MS;
    r->nasub = NASUB_20MS;
    r->lpc_n = LPC_N_20MS;
    r->state_short_len = STATE_SHORT_LEN_20MS;
  }
}

/* Reference synthesis on absolute source samples. */
static void RefSynthesize(Reference *r, int32_t T, const int16_t *enhanced,
                          int16_t *decoded) {
  int s;
  int32_t base = T - CONT_DELAY;
  int nsub = r->blockl / SUBL;
  int16_t work[LPC_FILTERORDER + SUBL];
  int16_t lpc[LPC_FILTERORDER + 1];

  for (s = 0; s < nsub; s++) {
    int32_t pos = base + s * SUBL;
    int32_t key = RefSubframeOf(pos);
    RefLpcGet(&r->lpcq, key, lpc);
    memcpy(work, r->synth_mem, sizeof(int16_t) * LPC_FILTERORDER);
    WebRtcSpl_FilterARFastQ12(&enhanced[s * SUBL], &work[LPC_FILTERORDER],
                              lpc, LPC_FILTERORDER + 1, SUBL);
    memcpy(&decoded[s * SUBL], &work[LPC_FILTERORDER],
           sizeof(int16_t) * SUBL);
    memcpy(r->synth_mem, &work[LPC_FILTERORDER + SUBL - LPC_FILTERORDER],
           sizeof(int16_t) * LPC_FILTERORDER);
  }
  WebRtcIlbcfix_HpOutput(decoded, (int16_t *)WebRtcIlbcfix_kHpOutCoefs,
                         r->hp_y, r->hp_x, r->blockl);
}

/*
 * Reference good frame.  DecodeResidual() and DecoderInterpolateLsp() need an
 * instance-like scratch with the right sizes and LSF history; a private
 * scratch instance per reference guarantees that no state is shared with
 * the instance under test.
 */
static int RefGood(Reference *r, const int16_t *packet, int16_t mode,
                   int16_t *out) {
  iLBC_bits bits;
  int16_t last_bit;
  int16_t lsfdeq[LPC_FILTERORDER * LPC_N_MAX];
  int16_t weightdenum[(LPC_FILTERORDER + 1) * NSUB_MAX];
  int16_t saved_enh[ENH_BUFL + ENH_BUFL_FILTEROVERHEAD];
  iLBC_Dec_Inst_t scratch;
  int32_t T;
  int i, nsub;

  RefSetMode(r, mode);
  T = r->history_end;
  nsub = r->nsub;

#ifndef WEBRTC_ARCH_BIG_ENDIAN
  {
    uint16_t swapped[NO_OF_WORDS_30MS];
    WebRtcIlbcfix_SwapBytes((const uint16_t *)packet,
                            (mode == 20) ? NO_OF_WORDS_20MS : NO_OF_WORDS_30MS,
                            swapped);
    last_bit = WebRtcIlbcfix_UnpackBits(swapped, &bits, mode);
  }
#else
  last_bit = WebRtcIlbcfix_UnpackBits((const uint16_t *)packet, &bits, mode);
#endif
  if (last_bit) return -1;
  WebRtcIlbcfix_IndexConvDec(bits.cb_index);
  WebRtcIlbcfix_SimpleLsfDeQ(lsfdeq, bits.lsf, r->lpc_n);
  WebRtcIlbcfix_LsfCheck(lsfdeq, LPC_FILTERORDER, r->lpc_n);

  memset(&scratch, 0, sizeof(scratch));
  scratch.mode = mode;
  scratch.blockl = r->blockl;
  scratch.nsub = r->nsub;
  scratch.nasub = r->nasub;
  scratch.lpc_n = r->lpc_n;
  scratch.state_short_len = r->state_short_len;
  memcpy(scratch.lsfdeqold, r->lsfdeqold, sizeof(r->lsfdeqold));
  WebRtcIlbcfix_DecoderInterpolateLsp(r->syntdenum, weightdenum, lsfdeq,
                                      LPC_FILTERORDER, &scratch);
  memcpy(r->lsfdeqold, scratch.lsfdeqold, sizeof(r->lsfdeqold));

  memcpy(saved_enh, r->enh_buf, sizeof(saved_enh));
  memset(&scratch, 0, sizeof(scratch));
  scratch.mode = mode;
  scratch.blockl = r->blockl;
  scratch.nsub = r->nsub;
  scratch.nasub = r->nasub;
  scratch.lpc_n = r->lpc_n;
  scratch.state_short_len = r->state_short_len;
  memcpy(scratch.enh_buf, r->enh_buf, sizeof(r->enh_buf));
  WebRtcIlbcfix_DecodeResidual(&scratch, &bits, r->decresidual,
                               r->syntdenum);
  memcpy(r->enh_buf, saved_enh, sizeof(saved_enh));

  for (i = 0; i < nsub; i++)
    RefLpcPut(&r->lpcq, RefSubframeOf(T) + i,
              r->syntdenum + i * (LPC_FILTERORDER + 1));

  r->loss_total = 0;
  r->prev_pli = 0;
  memcpy(r->prev_lpc, r->syntdenum + (nsub - 1) * (LPC_FILTERORDER + 1),
         sizeof(int16_t) * (LPC_FILTERORDER + 1));

  RefResidualPush(&r->res, r->decresidual, r->blockl);
  WebRtcSpl_MemSetW16(r->enh_in, 0, BLOCKL_MAX + 2 * CONT_DELAY);
  memcpy(r->enh_in, r->decresidual, sizeof(int16_t) * r->blockl);
  r->last_lag = RefEnhancer(r->enhanced, r->enh_in, r, r->blockl);
  RefSynthesize(r, T, r->enhanced, out);
  r->history_end = T + r->blockl;
  memcpy(r->old_syntdenum, r->syntdenum,
         sizeof(int16_t) * nsub * (LPC_FILTERORDER + 1));
  r->prev_enh_pl = 0;
  return r->blockl;
}

static int RefLost(Reference *r, int16_t mode, int16_t *out,
                   int16_t *gain_out) {
  int16_t hist[CONT_HIST_LEN];
  int16_t plc_res[BLOCKL_MAX], plc_lpc[LPC_FILTERORDER + 1];
  int32_t T;
  int i;

  RefSetMode(r, mode);
  T = r->history_end;

  for (i = 0; i < CONT_HIST_LEN; i++)
    hist[i] = RefResidualRecent(&r->res, T - CONT_HIST_LEN + i);

  r->loss_total += r->blockl;
  RefPlc(plc_res, plc_lpc, 1, (int16_t)r->last_lag, r->loss_total,
         r->blockl, hist, r, gain_out);
  for (i = 0; i < r->nsub; i++)
    RefLpcPut(&r->lpcq, RefSubframeOf(T) + i, plc_lpc);

  RefResidualPush(&r->res, plc_res, r->blockl);
  WebRtcSpl_MemSetW16(r->enh_in, 0, BLOCKL_MAX + 2 * CONT_DELAY);
  memcpy(r->enh_in, plc_res, sizeof(int16_t) * r->blockl);
  r->last_lag = RefEnhancer(r->enhanced, r->enh_in, r, r->blockl);
  RefSynthesize(r, T, r->enhanced, out);
  r->history_end = T + r->blockl;
  for (i = 0; i < r->nsub; i++)
    memcpy(r->old_syntdenum + i * (LPC_FILTERORDER + 1), plc_lpc,
           sizeof(int16_t) * (LPC_FILTERORDER + 1));
  r->prev_enh_pl = 1;

  return r->blockl;
}

/* ------------------------------------------------------------------ */
/* encoder driver                                                       */
/* ------------------------------------------------------------------ */

typedef struct {
  iLBC_encinst_t *e20;
  iLBC_encinst_t *e30;
  int offset;
} Encoder;

static int EncInit(Encoder *enc) {
  enc->e20 = NULL;
  enc->e30 = NULL;
  enc->offset = 0;
  if (WebRtcIlbcfix_EncoderCreate(&enc->e20) ||
      WebRtcIlbcfix_EncoderCreate(&enc->e30)) {
    return -1;
  }
  if (WebRtcIlbcfix_EncoderInit(enc->e20, 20) ||
      WebRtcIlbcfix_EncoderInit(enc->e30, 30)) {
    return -1;
  }
  return 0;
}

static void EncFree(Encoder *enc) {
  if (enc->e20) WebRtcIlbcfix_EncoderFree(enc->e20);
  if (enc->e30) WebRtcIlbcfix_EncoderFree(enc->e30);
  enc->e20 = enc->e30 = NULL;
}

static void (*g_speech)(int16_t *, int, int) = GenSpeech;

static int EncFrame(Encoder *enc, int16_t mode, int16_t *packet) {
  int16_t speech[BLOCKL_MAX];
  int n = (mode == 20) ? BLOCKL_20MS : BLOCKL_30MS;
  g_speech(speech, n, enc->offset);
  enc->offset += n;
  return WebRtcIlbcfix_Encode((mode == 20) ? enc->e20 : enc->e30, speech, n,
                              packet);
}

static int16_t LenOf(int16_t mode) { return (mode == 20) ? 160 : 240; }
static int16_t BytesOf(int16_t mode) { return (mode == 20) ? 38 : 50; }

static uint32_t HashBytes(uint32_t h, const int16_t *v, int n) {
  int i;
  for (i = 0; i < n; i++) h = (h * 16777619u) ^ (uint32_t)(uint16_t)v[i];
  return h;
}

/* ------------------------------------------------------------------ */
/* stepping helpers                                                     */
/* ------------------------------------------------------------------ */

/* Decode a good frame on the instance and the reference, verify the contract
   and, optionally, the observation trace.  `instance_out` and `ref_out`
   receive the produced blocks. */
static int StepGood(iLBC_decinst_t *dec, Encoder *enc, Reference *ref,
                    int16_t mode, Trace *trace, int16_t *instance_out,
                    int16_t *ref_out) {
  int16_t packet[NO_OF_WORDS_30MS * 4];
  int16_t type = 0;
  int i, n;
  n = LenOf(mode);
  if (EncFrame(enc, mode, packet) != BytesOf(mode)) return 1;

  if (trace) TraceReset(trace);
  if (WebRtcIlbcfix_DecodeContinuous(dec, packet, BytesOf(mode), mode, 0,
                                     instance_out, &type) != n) {
    return 1;
  }
  if (type != 1) return 1;
  if (RefGood(ref, packet, mode, ref_out) != n) return 1;
  for (i = 0; i < n; i++) {
    if (instance_out[i] != ref_out[i]) {
      return 1;
    }
  }

  if (trace) {
    int32_t frame_T = ref->history_end - n;
    if (trace->res_pos != frame_T || trace->res_count != n) return 1;
    for (i = 0; i < n; i++) {
      if (trace->res[i] != RefResidualAt(&ref->res, frame_T + i)) {
        return 1;
      }
    }
    if (trace->lpc_count != n / SUBL) return 1;
    for (i = 0; i < n / SUBL; i++) {
      int16_t expected[LPC_FILTERORDER + 1];
      int32_t pos = frame_T - CONT_DELAY + i * SUBL;
      RefLpcGet(&ref->lpcq, RefSubframeOf(pos), expected);
      if (trace->lpc_pos[i] != pos) return 1;
      if (trace->lpc_key[i] != RefSubframeOf(pos)) return 1;
      if (memcmp(trace->lpc[i], expected,
                 sizeof(int16_t) * (LPC_FILTERORDER + 1)) != 0) {
        return 1;
      }
    }
  }
  return 0;
}

static int StepLost(iLBC_decinst_t *dec, Reference *ref, int16_t mode,
                    Trace *trace, int16_t *instance_out, int16_t *ref_out,
                    int16_t *gain_out) {

  int16_t type = 0;
  int n = LenOf(mode);
  if (trace) TraceReset(trace);
  if (WebRtcIlbcfix_DecodeContinuous(dec, NULL, 0, mode, 1, instance_out,
                                     &type) != n) {
    return 1;
  }
  if (type != 1) return 1;
  if (RefLost(ref, mode, ref_out, gain_out) != n) return 1;
  if (memcmp(instance_out, ref_out, sizeof(int16_t) * n) != 0) return 1;
  if (trace) {
    if (trace->gain_count != 1) return 1;
    if (trace->gain[0] != *gain_out) return 1;
  }
  return 0;
}

/* ------------------------------------------------------------------ */
/* timeline                                                             */
/* ------------------------------------------------------------------ */

static int CaseTimeline20To30To20(void) {
  iLBC_decinst_t *dec = NULL;
  Encoder enc;
  Reference ref;
  Trace trace;
  int16_t out[BLOCKL_MAX], ref_out[BLOCKL_MAX];
  int16_t seq[3] = {20, 30, 20};
  int i;

  TASK_CHECK(WebRtcIlbcfix_DecoderCreate(&dec) == 0);
  TASK_CHECK(WebRtcIlbcfix_DecoderInitContinuous(dec, 20) == 0);
  TASK_CHECK(EncInit(&enc) == 0);
  RefInit(&ref);
  memset(&trace, 0, sizeof(trace));
  WebRtcIlbcfix_ContinuousSetTrace((iLBC_Dec_Inst_t *)dec, TraceCb, &trace);

  for (i = 0; i < 3; i++)
    TASK_CHECK(StepGood(dec, &enc, &ref, seq[i], &trace, out, ref_out) == 0);

  /* Each call produced exactly the requested number of samples and they are
     not silently truncated: a following 30 ms frame is a full 240 samples
     block. */
  TASK_CHECK(WebRtcIlbcfix_DecoderFree(dec) == 0);
  EncFree(&enc);
  return 0;
}

static int CaseTimeline30Only(void) {
  iLBC_decinst_t *dec = NULL;
  Encoder enc;
  Reference ref;
  Trace trace;
  int16_t out[BLOCKL_MAX], ref_out[BLOCKL_MAX];
  int i;

  TASK_CHECK(WebRtcIlbcfix_DecoderCreate(&dec) == 0);
  TASK_CHECK(WebRtcIlbcfix_DecoderInitContinuous(dec, 30) == 0);
  TASK_CHECK(EncInit(&enc) == 0);
  RefInit(&ref);
  memset(&trace, 0, sizeof(trace));
  WebRtcIlbcfix_ContinuousSetTrace((iLBC_Dec_Inst_t *)dec, TraceCb, &trace);

  for (i = 0; i < 10; i++)
    TASK_CHECK(StepGood(dec, &enc, &ref, 30, &trace, out, ref_out) == 0);

  TASK_CHECK(WebRtcIlbcfix_DecoderFree(dec) == 0);
  EncFree(&enc);
  return 0;
}

static int CaseTimelineLongRun(void) {
  iLBC_decinst_t *dec = NULL;
  Encoder enc;
  Reference ref;
  Trace trace;
  int16_t out[BLOCKL_MAX], ref_out[BLOCKL_MAX];
  static const int16_t modes[] = {20, 30, 30, 20, 30, 20, 20, 30,
                                  30, 20, 30, 20, 20, 30, 20, 30};
  int i;

  TASK_CHECK(WebRtcIlbcfix_DecoderCreate(&dec) == 0);
  TASK_CHECK(WebRtcIlbcfix_DecoderInitContinuous(dec, modes[0]) == 0);
  TASK_CHECK(EncInit(&enc) == 0);
  RefInit(&ref);
  memset(&trace, 0, sizeof(trace));
  WebRtcIlbcfix_ContinuousSetTrace((iLBC_Dec_Inst_t *)dec, TraceCb, &trace);

  for (i = 0; i < (int)(sizeof(modes) / sizeof(modes[0])); i++)
    TASK_CHECK(StepGood(dec, &enc, &ref, modes[i], &trace, out, ref_out) == 0);

  TASK_CHECK(WebRtcIlbcfix_DecoderFree(dec) == 0);
  EncFree(&enc);
  return 0;
}

/* ------------------------------------------------------------------ */
/* loss                                                                 */
/* ------------------------------------------------------------------ */

static int CaseLossBoundaries(void) {
  iLBC_decinst_t *dec = NULL;
  Reference ref;
  Trace trace;
  int16_t out[BLOCKL_MAX], ref_out[BLOCKL_MAX], gain_want, gain_got;
  int16_t modes[] = {20, 30, 20, 30, 20, 30, 30, 30, 20, 20, 20, 30};
  int32_t expect[5] = {32767, 29491, 22938, 16384, 0};
  int total = 0, i;
  int stage;

  TASK_CHECK(WebRtcIlbcfix_DecoderCreate(&dec) == 0);
  TASK_CHECK(WebRtcIlbcfix_DecoderInitContinuous(dec, 20) == 0);
  RefInit(&ref);
  memset(&trace, 0, sizeof(trace));
  WebRtcIlbcfix_ContinuousSetTrace((iLBC_Dec_Inst_t *)dec, TraceCb, &trace);

  for (i = 0; i < (int)(sizeof(modes) / sizeof(modes[0])); i++) {
    int n = LenOf(modes[i]);
    TASK_CHECK(StepLost(dec, &ref, modes[i], &trace, out, ref_out, &gain_got) == 0);
    total += n;
    stage = 0;
    if (total > 320) stage = 1;
    if (total > 640) stage = 2;
    if (total > 960) stage = 3;
    if (total > 1280) stage = 4;
    gain_want = (int16_t)expect[stage];
    TASK_CHECK(gain_got == gain_want);
  }
  TASK_CHECK(WebRtcIlbcfix_DecoderFree(dec) == 0);
  return 0;
}

static int CaseLossThenRecover(void) {
  iLBC_decinst_t *dec = NULL;
  Encoder enc;
  Reference ref;
  Trace trace;
  int16_t out[BLOCKL_MAX], ref_out[BLOCKL_MAX], gain = 0;
  int16_t packet[NO_OF_WORDS_30MS * 4];
  int16_t type = 0;
  int i;

  TASK_CHECK(WebRtcIlbcfix_DecoderCreate(&dec) == 0);
  TASK_CHECK(WebRtcIlbcfix_DecoderInitContinuous(dec, 20) == 0);
  TASK_CHECK(EncInit(&enc) == 0);
  RefInit(&ref);
  memset(&trace, 0, sizeof(trace));
  WebRtcIlbcfix_ContinuousSetTrace((iLBC_Dec_Inst_t *)dec, TraceCb, &trace);

  TASK_CHECK(StepGood(dec, &enc, &ref, 20, &trace, out, ref_out) == 0);
  for (i = 0; i < 4; i++)
    TASK_CHECK(StepLost(dec, &ref, 30, &trace, out, ref_out, &gain) == 0);

  /* Recovery frame resets the cumulative loss; it must also not clear the
     synthesis history or the random chain.  Compare against the reference
     which naturally keeps them. */
  if (EncFrame(&enc, 30, packet) != 50) return 1;
  if (WebRtcIlbcfix_DecodeContinuous(dec, packet, 50, 30, 0, out, &type) !=
      240) {
    return 1;
  }
  if (type != 1) return 1;
  if (RefGood(&ref, packet, 30, ref_out) != 240) return 1;
  TASK_CHECK(memcmp(out, ref_out, 480) == 0);

  /* The next loss after a good frame starts a fresh cumulative count. */
  TASK_CHECK(StepLost(dec, &ref, 20, &trace, out, ref_out, &gain) == 0);
  TASK_CHECK(gain == 32767);

  TASK_CHECK(WebRtcIlbcfix_DecoderFree(dec) == 0);
  EncFree(&enc);
  return 0;
}

static int CaseLossWarmHistory(void) {
  iLBC_decinst_t *dec = NULL;
  Encoder enc;
  Reference ref;
  Trace trace;
  int16_t out[BLOCKL_MAX], ref_out[BLOCKL_MAX], gain;
  int i;

  /* Rich speech so that the most recent 240 samples and the most recent
     blockl samples contain different content: a PLC that pretends the
     previous frame is all the history cannot pass. */
  g_speech = GenSpeechRich;
  TASK_CHECK(WebRtcIlbcfix_DecoderCreate(&dec) == 0);
  TASK_CHECK(WebRtcIlbcfix_DecoderInitContinuous(dec, 30) == 0);
  TASK_CHECK(EncInit(&enc) == 0);
  RefInit(&ref);
  memset(&trace, 0, sizeof(trace));
  WebRtcIlbcfix_ContinuousSetTrace((iLBC_Dec_Inst_t *)dec, TraceCb, &trace);
  for (i = 0; i < 4; i++)
    TASK_CHECK(StepGood(dec, &enc, &ref, 30, &trace, out, ref_out) == 0);
  /* Several consecutive 20 ms losses keep the PLC-generated residual in the
     recent history; a PLC that only keeps one frame of history diverges here
     because the second loss reads the first loss' residual. */
  TASK_CHECK(StepLost(dec, &ref, 20, &trace, out, ref_out, &gain) == 0);
  TASK_CHECK(gain == 32767);
  TASK_CHECK(StepLost(dec, &ref, 20, &trace, out, ref_out, &gain) == 0);
  TASK_CHECK(gain == 32767);
  TASK_CHECK(StepLost(dec, &ref, 20, &trace, out, ref_out, &gain) == 0);
  TASK_CHECK(gain == 29491); /* 160+160+160=480, >320 */
  /* a 30 ms loss right after the 20 ms run: history mixes PLC residual of
     two different frame sizes. */
  TASK_CHECK(StepLost(dec, &ref, 30, &trace, out, ref_out, &gain) == 0);
  TASK_CHECK(gain == 22938); /* 160+160+160+240 = 720 > 640 */
  TASK_CHECK(WebRtcIlbcfix_DecoderFree(dec) == 0);
  EncFree(&enc);
  g_speech = GenSpeech;
  return 0;
}

static int CaseLossCrossEveryBoundary(void) {
  iLBC_decinst_t *dec = NULL;
  Reference ref;
  int16_t out[BLOCKL_MAX], ref_out[BLOCKL_MAX], gain;
  int32_t expect[5] = {32767, 29491, 22938, 16384, 0};
  int total = 0, i, stage;

  /* 30 ms frames: cumulative 240, 480, 720, 960, 1200, 1440, 1680, 1920 ->
     every decay boundary is crossed in the middle of a frame. */
  TASK_CHECK(WebRtcIlbcfix_DecoderCreate(&dec) == 0);
  TASK_CHECK(WebRtcIlbcfix_DecoderInitContinuous(dec, 30) == 0);
  RefInit(&ref);
  for (i = 0; i < 8; i++) {
    TASK_CHECK(StepLost(dec, &ref, 30, NULL, out, ref_out, &gain) == 0);
    total += 240;
    stage = 0;
    if (total > 320) stage = 1;
    if (total > 640) stage = 2;
    if (total > 960) stage = 3;
    if (total > 1280) stage = 4;
    TASK_CHECK(gain == (int16_t)expect[stage]);
  }
  TASK_CHECK(WebRtcIlbcfix_DecoderFree(dec) == 0);
  return 0;
}

/* ------------------------------------------------------------------ */
/* compatibility                                                        */
/* ------------------------------------------------------------------ */

static int CaseCompatOldPathUnchanged(void) {
  static const uint32_t expected20 = 0xd37080ceu;
  static const uint32_t expected30 = 0xcf0d007eu;
  iLBC_encinst_t *e = NULL;
  iLBC_decinst_t *d = NULL;
  int16_t x[BLOCKL_MAX], packet[NO_OF_WORDS_30MS * 2], y[BLOCKL_MAX], type;
  uint32_t h;
  int mode, f;

  for (mode = 20; mode <= 30; mode += 10) {
    int n = LenOf((int16_t)mode);
    TASK_CHECK(WebRtcIlbcfix_EncoderCreate(&e) == 0);
    TASK_CHECK(WebRtcIlbcfix_DecoderCreate(&d) == 0);
    TASK_CHECK(WebRtcIlbcfix_EncoderInit(e, (int16_t)mode) == 0);
    TASK_CHECK(WebRtcIlbcfix_DecoderInit(d, (int16_t)mode) == 0);
    h = 2166136261u;
    for (f = 0; f < 10; f++) {
      int r;
      GenSpeech(x, n, f * n);
      TASK_CHECK(WebRtcIlbcfix_Encode(e, x, (int16_t)n, packet) ==
                 BytesOf((int16_t)mode));
      r = WebRtcIlbcfix_Decode(d, packet, BytesOf((int16_t)mode), y, &type);
      TASK_CHECK(r == n && type == 1);
      h = HashBytes(h, y, r);
    }
    for (f = 0; f < 6; f++) {
      int r = WebRtcIlbcfix_DecodePlc(d, y, 1);
      TASK_CHECK(r == n);
      h = HashBytes(h, y, r);
    }
    TASK_CHECK(h == ((mode == 20) ? expected20 : expected30));
    TASK_CHECK(WebRtcIlbcfix_EncoderFree(e) == 0);
    TASK_CHECK(WebRtcIlbcfix_DecoderFree(d) == 0);
    e = NULL;
    d = NULL;
  }
  return 0;
}

static int CaseCompat30EqualsLegacy(void) {
  iLBC_encinst_t *e = NULL;
  iLBC_decinst_t *cont = NULL, *legacy = NULL;
  int16_t x[BLOCKL_MAX], packet[NO_OF_WORDS_30MS * 2], yc[BLOCKL_MAX],
      yl[BLOCKL_MAX], type;
  int f, i;

  TASK_CHECK(WebRtcIlbcfix_EncoderCreate(&e) == 0);
  TASK_CHECK(WebRtcIlbcfix_DecoderCreate(&cont) == 0);
  TASK_CHECK(WebRtcIlbcfix_DecoderCreate(&legacy) == 0);
  TASK_CHECK(WebRtcIlbcfix_EncoderInit(e, 30) == 0);
  TASK_CHECK(WebRtcIlbcfix_DecoderInitContinuous(cont, 30) == 0);
  TASK_CHECK(WebRtcIlbcfix_DecoderInit(legacy, 30) == 0);

  for (f = 0; f < 12; f++) {
    GenSpeech(x, 240, f * 240);
    TASK_CHECK(WebRtcIlbcfix_Encode(e, x, 240, packet) == 50);
    TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(cont, packet, 50, 30, 0, yc,
                                              &type) == 240);
    TASK_CHECK(WebRtcIlbcfix_Decode(legacy, packet, 50, yl, &type) == 240);
    for (i = 0; i < 240; i++) TASK_CHECK(yc[i] == yl[i]);
  }
  TASK_CHECK(WebRtcIlbcfix_EncoderFree(e) == 0);
  TASK_CHECK(WebRtcIlbcfix_DecoderFree(cont) == 0);
  TASK_CHECK(WebRtcIlbcfix_DecoderFree(legacy) == 0);
  return 0;
}

static int CaseCompatSwitchNotColdStart(void) {
  iLBC_encinst_t *e20 = NULL, *e30 = NULL;
  iLBC_decinst_t *cont = NULL, *cold = NULL;
  int16_t x[BLOCKL_MAX], packet[NO_OF_WORDS_30MS * 2], yc[BLOCKL_MAX],
      yl[BLOCKL_MAX], type;
  int f, i, diff;

  TASK_CHECK(WebRtcIlbcfix_EncoderCreate(&e20) == 0);
  TASK_CHECK(WebRtcIlbcfix_EncoderCreate(&e30) == 0);
  TASK_CHECK(WebRtcIlbcfix_DecoderCreate(&cont) == 0);
  TASK_CHECK(WebRtcIlbcfix_DecoderCreate(&cold) == 0);
  TASK_CHECK(WebRtcIlbcfix_EncoderInit(e20, 20) == 0);
  TASK_CHECK(WebRtcIlbcfix_EncoderInit(e30, 30) == 0);
  TASK_CHECK(WebRtcIlbcfix_DecoderInitContinuous(cont, 20) == 0);

  for (f = 0; f < 5; f++) {
    GenSpeech(x, 160, f * 160);
    TASK_CHECK(WebRtcIlbcfix_Encode(e20, x, 160, packet) == 38);
    TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(cont, packet, 38, 20, 0, yc,
                                              &type) == 160);
  }
  GenSpeech(x, 240, 5 * 160);
  TASK_CHECK(WebRtcIlbcfix_Encode(e30, x, 240, packet) == 50);
  TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(cont, packet, 50, 30, 0, yc,
                                            &type) == 240);

  /* A cold 30 ms decoder fed the same last packet must not match: switching
     keeps the history instead of re-initializing. */
  TASK_CHECK(WebRtcIlbcfix_DecoderInit(cold, 30) == 0);
  TASK_CHECK(WebRtcIlbcfix_Decode(cold, packet, 50, yl, &type) == 240);
  diff = 0;
  for (i = 0; i < 240; i++) if (yc[i] != yl[i]) diff++;
  TASK_CHECK(diff > 50);

  /* But the continuous 30 ms path alone equals the legacy path. */
  TASK_CHECK(WebRtcIlbcfix_EncoderFree(e20) == 0);
  TASK_CHECK(WebRtcIlbcfix_EncoderFree(e30) == 0);
  TASK_CHECK(WebRtcIlbcfix_DecoderFree(cont) == 0);
  TASK_CHECK(WebRtcIlbcfix_DecoderFree(cold) == 0);
  return 0;
}

static int CaseCompatInterleavedInstances(void) {
  iLBC_encinst_t *e20 = NULL, *e30 = NULL;
  iLBC_decinst_t *a = NULL, *b = NULL, *clone = NULL;
  int16_t x[BLOCKL_MAX], xb[BLOCKL_MAX];
  int16_t packet[NO_OF_WORDS_30MS * 2], packet_b[NO_OF_WORDS_30MS * 2];
  int16_t ya[BLOCKL_MAX], yb[BLOCKL_MAX], yc[BLOCKL_MAX], type;
  int f, i, n;

  TASK_CHECK(WebRtcIlbcfix_EncoderCreate(&e20) == 0);
  TASK_CHECK(WebRtcIlbcfix_EncoderCreate(&e30) == 0);
    TASK_CHECK(WebRtcIlbcfix_DecoderCreate(&a) == 0);
  TASK_CHECK(WebRtcIlbcfix_DecoderCreate(&b) == 0);
  TASK_CHECK(WebRtcIlbcfix_DecoderCreate(&clone) == 0);
  TASK_CHECK(WebRtcIlbcfix_EncoderInit(e20, 20) == 0);
  TASK_CHECK(WebRtcIlbcfix_EncoderInit(e30, 30) == 0);
    TASK_CHECK(WebRtcIlbcfix_DecoderInitContinuous(a, 20) == 0);
  TASK_CHECK(WebRtcIlbcfix_DecoderInitContinuous(b, 30) == 0);
  TASK_CHECK(WebRtcIlbcfix_DecoderInitContinuous(clone, 20) == 0);

  /* `a` and `clone` see the same interleaved 20/30 stream.  `b` (initialized
     with a different mode) sees a completely different, always-30ms stream
     interleaved between a's calls; it must not perturb a or clone. */
  for (f = 0; f < 8; f++) {
    int16_t mode = (f % 2 == 0) ? 20 : 30;
    n = LenOf(mode);
    GenSpeech(x, n, f * n);
    TASK_CHECK(WebRtcIlbcfix_Encode((mode == 20) ? e20 : e30, x, (int16_t)n,
                                    packet) == BytesOf(mode));
    TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(a, packet, BytesOf(mode), mode,
                                              0, ya, &type) == n);
    TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(clone, packet, BytesOf(mode),
                                              mode, 0, yc, &type) == n);

    GenSpeech(xb, 240, 9000 + f * 240);
    TASK_CHECK(WebRtcIlbcfix_Encode(e30, xb, 240, packet_b) == 50);
    TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(b, packet_b, 50, 30, 0, yb,
                                              &type) == 240);

    for (i = 0; i < n; i++) TASK_CHECK(ya[i] == yc[i]);
    /* b's unrelated output is non-silent and differs from a. */
    {
      int diff = 0;
      for (i = 0; i < n && i < 240; i++)
        if (mode == 30 && ya[i] != yb[i]) diff++;
      if (mode == 30) TASK_CHECK(diff > 0);
    }
  }
  /* A loss in b while a keeps decoding must not leak state. */
  TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(b, NULL, 0, 30, 1, yb, &type) ==
             240);
  GenSpeech(x, 240, 8 * 240);
  TASK_CHECK(WebRtcIlbcfix_Encode(e30, x, 240, packet) == 50);
  TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(a, packet, 50, 30, 0, ya, &type) ==
             240);
  TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(clone, packet, 50, 30, 0, yc,
                                            &type) == 240);
  TASK_CHECK(memcmp(ya, yc, 480) == 0);

  TASK_CHECK(WebRtcIlbcfix_DecoderFree(a) == 0);
  TASK_CHECK(WebRtcIlbcfix_DecoderFree(b) == 0);
  TASK_CHECK(WebRtcIlbcfix_DecoderFree(clone) == 0);
  TASK_CHECK(WebRtcIlbcfix_EncoderFree(e20) == 0);
  TASK_CHECK(WebRtcIlbcfix_EncoderFree(e30) == 0);
  return 0;
}

static int CaseCompatRejectAndRetry(void) {
  iLBC_decinst_t *dec = NULL, *legacy = NULL;
  iLBC_encinst_t *e = NULL;
  int16_t packet[NO_OF_WORDS_30MS * 2], next[NO_OF_WORDS_30MS * 2];
  int16_t out[BLOCKL_MAX], y1[BLOCKL_MAX], y2[BLOCKL_MAX];
  int16_t type = 1;
  int i;

  TASK_CHECK(WebRtcIlbcfix_DecoderCreate(&dec) == 0);
  TASK_CHECK(WebRtcIlbcfix_DecoderCreate(&legacy) == 0);
  TASK_CHECK(WebRtcIlbcfix_DecoderInitContinuous(dec, 20) == 0);
  TASK_CHECK(WebRtcIlbcfix_DecoderInit(legacy, 20) == 0);
  TASK_CHECK(WebRtcIlbcfix_EncoderCreate(&e) == 0);
  TASK_CHECK(WebRtcIlbcfix_EncoderInit(e, 20) == 0);

  /* One warm-up frame, then the "reference next" frame. */
  {
    int16_t speech[BLOCKL_MAX];
    GenSpeech(speech, 160, 0);
    TASK_CHECK(WebRtcIlbcfix_Encode(e, speech, 160, packet) == 38);
    TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(dec, packet, 38, 20, 0, out,
                                              &type) == 160);
    GenSpeech(speech, 160, 160);
    TASK_CHECK(WebRtcIlbcfix_Encode(e, speech, 160, next) == 38);
  }

  TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(dec, next, 38, 20, 0, y1,
                                            &type) == 160);

  /* Every bad call must return -1 and leave both state and output untouched. */
  memset(out, 0x5a, sizeof(out));
  for (i = 0; i < 6; i++) {
    int16_t junk[BLOCKL_MAX];
    int j;
    for (j = 0; j < BLOCKL_MAX; j++) junk[j] = out[j];
    TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(dec, NULL, 0, 20, 0, junk,
                                              &type) == -1);
    TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(dec, next, 0, 20, 1, junk,
                                              &type) == -1);
    TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(dec, next, 38, 31, 0, junk,
                                              &type) == -1);
    TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(dec, next, 50, 20, 0, junk,
                                              &type) == -1);
    TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(dec, next, 38, 30, 0, junk,
                                              &type) == -1);
    TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(dec, next, 38, 20, 1, junk,
                                              &type) == -1);
    TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(dec, next, 38, 20, 0, NULL,
                                              &type) == -1);
    TASK_CHECK(memcmp(junk, out, sizeof(junk)) == 0);
    TASK_CHECK(type == 1);
    /* The legacy entry points are rejected on a continuous instance. */
    TASK_CHECK(WebRtcIlbcfix_Decode(dec, next, 38, junk, &type) == -1);
    TASK_CHECK(WebRtcIlbcfix_DecodePlc(dec, junk, 1) == -1);
    TASK_CHECK(WebRtcIlbcfix_Decode20Ms(dec, next, 38, junk, &type) == -1);
    /* ... and a continuous call is rejected on the legacy instance. */
    TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(legacy, next, 38, 20, 0, junk,
                                              &type) == -1);
  }

  /* Retry after the rejected calls must produce exactly the same samples as
     the uninterrupted retry.  (y1 above already consumed the frame, so feed
     a fresh one to both runs.) */
  {
    int16_t speech[BLOCKL_MAX];
    int16_t fresh[NO_OF_WORDS_30MS * 2];
    int16_t yA[BLOCKL_MAX];
    iLBC_decinst_t *plain = NULL;
    GenSpeech(speech, 160, 320);
    TASK_CHECK(WebRtcIlbcfix_Encode(e, speech, 160, fresh) == 38);
    TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(dec, fresh, 38, 20, 0, y2,
                                              &type) == 160);
    /* A second, identically driven instance without rejected calls. */
    TASK_CHECK(WebRtcIlbcfix_DecoderCreate(&plain) == 0);
    TASK_CHECK(WebRtcIlbcfix_DecoderInitContinuous(plain, 20) == 0);
    {
      iLBC_encinst_t *e2 = NULL;
      int16_t sp[BLOCKL_MAX];
      int16_t pk[NO_OF_WORDS_30MS * 2];
      TASK_CHECK(WebRtcIlbcfix_EncoderCreate(&e2) == 0);
      TASK_CHECK(WebRtcIlbcfix_EncoderInit(e2, 20) == 0);
      GenSpeech(sp, 160, 0);
      TASK_CHECK(WebRtcIlbcfix_Encode(e2, sp, 160, pk) == 38);
      TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(plain, pk, 38, 20, 0, yA,
                                                &type) == 160);
      GenSpeech(sp, 160, 160);
      TASK_CHECK(WebRtcIlbcfix_Encode(e2, sp, 160, pk) == 38);
      TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(plain, pk, 38, 20, 0, yA,
                                                &type) == 160);
      GenSpeech(sp, 160, 320);
      TASK_CHECK(WebRtcIlbcfix_Encode(e2, sp, 160, pk) == 38);
      TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(plain, pk, 38, 20, 0, yA,
                                                &type) == 160);
      /* dec has now seen warm-up, next, then fresh with junk calls between;
         plain sees warm-up, next, then fresh.  Their last blocks must agree. */
      TASK_CHECK(memcmp(y2, yA, 320) == 0);
      TASK_CHECK(WebRtcIlbcfix_EncoderFree(e2) == 0);
    }
    TASK_CHECK(WebRtcIlbcfix_DecoderFree(plain) == 0);
  }


  /* Re-initializing switches entry points. */
  TASK_CHECK(WebRtcIlbcfix_DecoderInit(dec, 20) == 0);
  TASK_CHECK(WebRtcIlbcfix_Decode(dec, next, 38, out, &type) != -1);
  TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(dec, next, 38, 20, 0, out,
                                            &type) == -1);
  TASK_CHECK(WebRtcIlbcfix_DecoderInitContinuous(dec, 30) == 0);
  TASK_CHECK(WebRtcIlbcfix_DecodeContinuous(dec, NULL, 0, 30, 1, out, &type) ==
             240);
  TASK_CHECK(WebRtcIlbcfix_Decode(dec, next, 38, out, &type) == -1);

  TASK_CHECK(WebRtcIlbcfix_DecoderFree(dec) == 0);
  TASK_CHECK(WebRtcIlbcfix_DecoderFree(legacy) == 0);
  TASK_CHECK(WebRtcIlbcfix_EncoderFree(e) == 0);
  return 0;
}

/* ------------------------------------------------------------------ */
/* registration                                                         */
/* ------------------------------------------------------------------ */

const struct task_case task_cases[] = {
  {"timeline", "20to30to20", CaseTimeline20To30To20},
  {"timeline", "30only", CaseTimeline30Only},
  {"timeline", "long_run", CaseTimelineLongRun},
  {"loss", "boundaries", CaseLossBoundaries},
  {"loss", "loss_then_recover", CaseLossThenRecover},
  {"loss", "cross_every_boundary", CaseLossCrossEveryBoundary},
  {"loss", "warm_history", CaseLossWarmHistory},
  {"compatibility", "old_path_unchanged", CaseCompatOldPathUnchanged},
  {"compatibility", "cont30_equals_legacy", CaseCompat30EqualsLegacy},
  {"compatibility", "switch_not_cold", CaseCompatSwitchNotColdStart},
  {"compatibility", "interleaved_instances", CaseCompatInterleavedInstances},
  {"compatibility", "reject_and_retry", CaseCompatRejectAndRetry},
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

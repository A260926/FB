/*
 *  Copyright (c) 2012 The WebRTC project authors. All Rights Reserved.
 *
 *  Use of this source code is governed by a BSD-style license
 *  that can be found in the LICENSE file in the root of the source
 *  tree. An additional intellectual property rights grant can be found
 *  in the file PATENTS.  All contributing project authors may
 *  be found in the AUTHORS file in the root of the source tree.
 */

/******************************************************************

 iLBC Speech Coder ANSI-C Source Code

 decode_continuous.c

 Decoder entry point that keeps a single instance running while the frame
 length alternates between 20 and 30 ms.  Unlike WebRtcIlbcfix_DecodeImpl()
 this path does not re-initialize the decoder on a mode change, and it
 defines its playback delay in samples instead of in frames: one call
 produces exactly the samples of the source interval
 [T - CONT_DELAY, T + n - CONT_DELAY), where T is the number of samples
 decoded before the call and n is this frame's length.

******************************************************************/

#include "defines.h"
#include "constants.h"
#include "decode_continuous.h"
#include "unpack_bits.h"
#ifndef WEBRTC_ARCH_BIG_ENDIAN
#include "swap_bytes.h"
#endif
#include "simple_lsf_dequant.h"
#include "lsf_check.h"
#include "index_conv_dec.h"
#include "decoder_interpolate_lsf.h"
#include "decode_residual.h"
#include "comp_corr.h"
#include "hp_output.h"
#include "enhancer.h"
#include "xcorr_coef.h"

/*----------------------------------------------------------------*
 *  observation hook (only compiled for the task test build)
 *---------------------------------------------------------------*/

#ifdef ILBC_CONTINUOUS_TEST
void WebRtcIlbcfix_ContinuousSetTrace(iLBC_Dec_Inst_t *d,
                                      void (*cb)(void *user, int kind,
                                                 int32_t pos, int32_t aux,
                                                 int16_t count,
                                                 const int16_t *samples),
                                      void *user) {
  d->cont_trace_callback = cb;
  d->cont_trace_user = user;
}

static void ContTrace(iLBC_Dec_Inst_t *d, int kind, int32_t pos, int32_t aux,
                      int16_t count, const int16_t *samples) {
  if (d->cont_trace_callback != NULL) {
    d->cont_trace_callback(d->cont_trace_user, kind, pos, aux, count, samples);
  }
}
#else
static void ContTrace(iLBC_Dec_Inst_t *d, int kind, int32_t pos, int32_t aux,
                      int16_t count, const int16_t *samples) {
  (void)d; (void)kind; (void)pos; (void)aux; (void)count; (void)samples;
}
#endif

/*----------------------------------------------------------------*
 *  frame-size dependent parameters
 *---------------------------------------------------------------*/

static void ContSetMode(iLBC_Dec_Inst_t *d, int16_t mode) {
  d->mode = mode;
  if (mode == 30) {
    d->blockl = BLOCKL_30MS;
    d->nsub = NSUB_30MS;
    d->nasub = NASUB_30MS;
    d->lpc_n = LPC_N_30MS;
    d->no_of_bytes = NO_OF_BYTES_30MS;
    d->no_of_words = NO_OF_WORDS_30MS;
    d->state_short_len = STATE_SHORT_LEN_30MS;
  } else {
    d->blockl = BLOCKL_20MS;
    d->nsub = NSUB_20MS;
    d->nasub = NASUB_20MS;
    d->lpc_n = LPC_N_20MS;
    d->no_of_bytes = NO_OF_BYTES_20MS;
    d->no_of_words = NO_OF_WORDS_20MS;
    d->state_short_len = STATE_SHORT_LEN_20MS;
  }
}

/*----------------------------------------------------------------*
 *  absolute residual history (ring buffer, sample keyed)
 *---------------------------------------------------------------*/

static int16_t ContResidualAt(const iLBC_Dec_Inst_t *d, int32_t pos) {
  int32_t last = d->cont_total - 1;
  if (pos < 0 || pos > last) {
    return 0;
  }
  if ((int32_t)(last - pos) >= (int32_t)d->cont_res_valid) {
    return 0; /* outside the retained history: zero pad */
  }
  return d->cont_res_hist[(uint32_t)pos & (CONT_HIST_RING - 1)];
}

static void ContPushResidual(iLBC_Dec_Inst_t *d, const int16_t *res,
                             int16_t n) {
  int i;
  int32_t base = d->cont_total;
  for (i = 0; i < n; i++) {
    d->cont_res_hist[(uint32_t)(base + i) & (CONT_HIST_RING - 1)] = res[i];
  }
  d->cont_total = base + n;
  if (d->cont_res_valid + n > CONT_HIST_LEN) {
    d->cont_res_valid = CONT_HIST_LEN;
  } else {
    d->cont_res_valid = (int16_t)(d->cont_res_valid + n);
  }
}

/*----------------------------------------------------------------*
 *  absolute-subframe keyed synthesis filter storage
 *---------------------------------------------------------------*/

int32_t WebRtcIlbcfix_ContinuousSubframeOf(int32_t sample) {
  if (sample >= 0) {
    return sample / SUBL;
  }
  return -(((-sample) + SUBL - 1) / SUBL);
}

void WebRtcIlbcfix_ContinuousLpcPut(iLBC_Dec_Inst_t *d, int32_t subframe,
                                    const int16_t *lpc) {
  int i, slot = -1, oldest = -1;
  for (i = 0; i < CONT_LPC_SLOTS; i++) {
    if (d->cont_lpc_index[i] == subframe) {
      slot = i;
      break;
    }
  }
  if (slot < 0) {
    /* Track the oldest used slot, then prefer an unused slot. */
    for (i = 0; i < CONT_LPC_SLOTS; i++) {
      if (d->cont_lpc_index[i] >= 0 &&
          (oldest < 0 || d->cont_lpc_index[i] < d->cont_lpc_index[oldest])) {
        oldest = i;
      }
    }
    slot = -1;
    for (i = 0; i < CONT_LPC_SLOTS; i++) {
      if (d->cont_lpc_index[i] < 0) {
        slot = i;
        break;
      }
    }
    if (slot < 0) {
      slot = (oldest < 0) ? 0 : oldest;
    }
  }
  d->cont_lpc_index[slot] = subframe;
  WEBRTC_SPL_MEMCPY_W16(d->cont_lpc[slot], lpc, LPC_FILTERORDER + 1);
}

void WebRtcIlbcfix_ContinuousLpcGet(const iLBC_Dec_Inst_t *d, int32_t subframe,
                                    int16_t *lpc) {
  int i, best = -1;
  for (i = 0; i < CONT_LPC_SLOTS; i++) {
    if (d->cont_lpc_index[i] == subframe) {
      best = i;
      break;
    }
    if (d->cont_lpc_index[i] >= 0 &&
        d->cont_lpc_index[i] <= subframe &&
        (best < 0 || d->cont_lpc_index[i] > d->cont_lpc_index[best])) {
      best = i;
    }
  }
  if (best < 0) {
    /* Before the start of the stream: unit filter. */
    WEBRTC_SPL_MEMCPY_W16(lpc, d->cont_zero, LPC_FILTERORDER + 1);
    return;
  }
  WEBRTC_SPL_MEMCPY_W16(lpc, d->cont_lpc[best], LPC_FILTERORDER + 1);
}

/*----------------------------------------------------------------*
 *  initialization (cold start, like WebRtcIlbcfix_InitDecode)
 *---------------------------------------------------------------*/

void WebRtcIlbcfix_InitContinuousState(iLBC_Dec_Inst_t *d, int16_t mode) {
  int i;

  WebRtcSpl_Init();
  ContSetMode(d, mode);

  WEBRTC_SPL_MEMCPY_W16(d->lsfdeqold, WebRtcIlbcfix_kLsfMean, LPC_FILTERORDER);
  WebRtcSpl_MemSetW16(d->syntMem, 0, LPC_FILTERORDER);
  WebRtcSpl_MemSetW16(d->old_syntdenum, 0, (LPC_FILTERORDER + 1) * NSUB_MAX);
  for (i = 0; i < NSUB_MAX; i++) {
    d->old_syntdenum[i * (LPC_FILTERORDER + 1)] = 4096;
  }

  d->last_lag = 20;
  d->consPLICount = 0;
  d->prevPLI = 0;
  d->perSquare = 0;
  d->prevLag = 120;
  d->prevLpc[0] = 4096;
  WebRtcSpl_MemSetW16(d->prevLpc + 1, 0, LPC_FILTERORDER);
  WebRtcSpl_MemSetW16(d->prevResidual, 0, NSUB_MAX * SUBL);
  d->seed = 777;

  WebRtcSpl_MemSetW16(d->hpimemx, 0, 2);
  WebRtcSpl_MemSetW16(d->hpimemy, 0, 4);
  d->use_enhancer = 1;
  WebRtcSpl_MemSetW16(d->enh_buf, 0, ENH_BUFL + ENH_BUFL_FILTEROVERHEAD);
  for (i = 0; i < ENH_NBLOCKS_TOT; i++) {
    d->enh_period[i] = 160;
  }
  d->prev_enh_pl = 0;

  /* Continuous path state. */
  d->cont_loss_total = 0;
  d->cont_total = 0;
  d->cont_prev_lag = 120;
  d->cont_prev_perSquare = 0;
  d->cont_prev_scale = 0;
  d->cont_seed = 777;
  d->cont_prev_lpc[0] = 4096;
  WebRtcSpl_MemSetW16(d->cont_prev_lpc + 1, 0, LPC_FILTERORDER);
  d->cont_res_valid = 0;
  WebRtcSpl_MemSetW16(d->cont_res_hist, 0, CONT_HIST_RING);
  WebRtcSpl_MemSetW16(d->cont_synth_mem, 0, LPC_FILTERORDER);
  WebRtcSpl_MemSetW16(d->cont_zero, 0, LPC_FILTERORDER + 1);
  d->cont_zero[0] = 4096;
  for (i = 0; i < CONT_LPC_SLOTS; i++) {
    d->cont_lpc_index[i] = -1;
    WEBRTC_SPL_MEMCPY_W16(d->cont_lpc[i], d->cont_zero,
                          LPC_FILTERORDER + 1);
  }

#ifdef ILBC_CONTINUOUS_TEST
  /* A freshly created instance holds uninitialized memory; never keep a
     stale observation hook across initialization. */
  d->cont_trace_callback = NULL;
  d->cont_trace_user = NULL;
#endif
  d->entry_continuous = 1;
}

/*----------------------------------------------------------------*
 *  continuous packet loss concealment
 *
 *  Operates on the last CONT_HIST_LEN reconstructed residual samples
 *  (zero padded at the start of the stream) rather than on the previous
 *  frame only, so a 20 ms tail is never treated as 30 ms of history.
 *---------------------------------------------------------------*/

static int16_t ContGainForLoss(int total) {
  if (total <= 320) return 32767;
  if (total <= 640) return 29491;
  if (total <= 960) return 22938;
  if (total <= 1280) return 16384;
  return 0;
}

static void ContPlc(int16_t *PLCresidual, int16_t *PLClpc, int16_t PLI,
                    int16_t inlag, int total_loss, int16_t blockl,
                    const int16_t *hist, iLBC_Dec_Inst_t *d) {
  int16_t i, pick, j, lag, tmp1, tmp2, randlag;
  int16_t shift1, shift2, shift3, shiftMax, scale3;
  int16_t corrLen;
  int16_t use_gain, tot_gain;
  int16_t max_perSquare;
  int16_t scale1, scale2, totscale;
  int32_t nom;
  int16_t denom;
  int16_t pitchfact;
  int16_t use_lag;
  int ind;
  int16_t randvec[BLOCKL_MAX];
  int32_t cross, ener, cross_comp, ener_comp = 0;
  int32_t measure, maxMeasure;
  int32_t tmpW32;
  int32_t tmp2W32;
  int16_t max;
  int32_t energy;
  int16_t crossSquareMax, crossSquare;
  int16_t bLen = CONT_HIST_LEN;
  const int16_t *buf = hist; /* most recent CONT_HIST_LEN residual samples */

  if (PLI != 1) {
    return;
  }

  /* If the previous frame was not lost, determine pitch prediction gain
     from the recent history. */
  if (d->prevPLI != 1) {
    max = WebRtcSpl_MaxAbsValueW16(buf, bLen);
    scale3 = (int16_t)((WebRtcSpl_GetSizeInBits(max) << 1) - 25);
    if (scale3 < 0) scale3 = 0;
    d->cont_prev_scale = scale3;

    lag = inlag - 3;
    corrLen = (int16_t)WEBRTC_SPL_MIN(60, bLen - (inlag + 3));
    if (corrLen < 1) corrLen = 1;

    WebRtcIlbcfix_CompCorr(&cross, &ener, (int16_t *)buf, lag, bLen, corrLen,
                           scale3);

    shiftMax = WebRtcSpl_GetSizeInBits(WEBRTC_SPL_ABS_W32(cross)) - 15;
    crossSquareMax = (int16_t)WEBRTC_SPL_MUL_16_16_RSFT(
        WEBRTC_SPL_SHIFT_W32(cross, -shiftMax),
        WEBRTC_SPL_SHIFT_W32(cross, -shiftMax), 15);

    for (j = (int16_t)(inlag - 2); j <= inlag + 3; j++) {
      WebRtcIlbcfix_CompCorr(&cross_comp, &ener_comp, (int16_t *)buf, j, bLen,
                             corrLen, scale3);

      shift1 = WebRtcSpl_GetSizeInBits(WEBRTC_SPL_ABS_W32(cross_comp)) - 15;
      crossSquare = (int16_t)WEBRTC_SPL_MUL_16_16_RSFT(
          WEBRTC_SPL_SHIFT_W32(cross_comp, -shift1),
          WEBRTC_SPL_SHIFT_W32(cross_comp, -shift1), 15);

      shift2 = WebRtcSpl_GetSizeInBits(ener) - 15;
      measure = WEBRTC_SPL_MUL_16_16(WEBRTC_SPL_SHIFT_W32(ener, -shift2),
                                     crossSquare);

      shift3 = WebRtcSpl_GetSizeInBits(ener_comp) - 15;
      maxMeasure = WEBRTC_SPL_MUL_16_16(WEBRTC_SPL_SHIFT_W32(ener_comp, -shift3),
                                        crossSquareMax);

      if (((shiftMax << 1) + shift3) > ((shift1 << 1) + shift2)) {
        tmp1 = (int16_t)WEBRTC_SPL_MIN(
            31, (shiftMax << 1) + shift3 - (shift1 << 1) - shift2);
        tmp2 = 0;
      } else {
        tmp1 = 0;
        tmp2 = (int16_t)WEBRTC_SPL_MIN(
            31, (shift1 << 1) + shift2 - (shiftMax << 1) - shift3);
      }

      if ((measure >> tmp1) > (maxMeasure >> tmp2)) {
        lag = j;
        crossSquareMax = crossSquare;
        cross = cross_comp;
        shiftMax = shift1;
        ener = ener_comp;
      }
    }

    tmp2W32 = WebRtcSpl_DotProductWithScale(&buf[bLen - corrLen],
                                            &buf[bLen - corrLen], corrLen,
                                            scale3);
    if ((tmp2W32 > 0) && (ener_comp > 0)) {
      scale1 = (int16_t)(WebRtcSpl_NormW32(tmp2W32) - 16);
      tmp1 = (int16_t)WEBRTC_SPL_SHIFT_W32(tmp2W32, scale1);
      scale2 = (int16_t)(WebRtcSpl_NormW32(ener) - 16);
      tmp2 = (int16_t)WEBRTC_SPL_SHIFT_W32(ener, scale2);
      denom = (int16_t)WEBRTC_SPL_MUL_16_16_RSFT(tmp1, tmp2, 16);

      totscale = (int16_t)(scale1 + scale2 - 1);
      tmp1 = (int16_t)WEBRTC_SPL_SHIFT_W32(cross, (totscale >> 1));
      tmp2 = (int16_t)WEBRTC_SPL_SHIFT_W32(cross, totscale - (totscale >> 1));
      nom = WEBRTC_SPL_MUL_16_16(tmp1, tmp2);
      max_perSquare = (int16_t)WebRtcSpl_DivW32W16(nom, denom);
    } else {
      max_perSquare = 0;
    }
  } else {
    lag = d->cont_prev_lag;
    max_perSquare = d->cont_prev_perSquare;
  }

  /* Attenuate according to the number of samples lost in this run,
     including the current frame. */
  use_gain = ContGainForLoss(total_loss);
  ContTrace(d, ILBC_TRACE_PLC_GAIN, d->cont_total, use_gain, 0, NULL);

  if (max_perSquare > 7868) {
    pitchfact = 32767;
  } else if (max_perSquare > 839) {
    ind = 5;
    while ((max_perSquare < WebRtcIlbcfix_kPlcPerSqr[ind]) && (ind > 0)) {
      ind--;
    }
    tmpW32 = (int32_t)WebRtcIlbcfix_kPlcPitchFact[ind] +
             WEBRTC_SPL_MUL_16_16_RSFT(
                 WebRtcIlbcfix_kPlcPfSlope[ind],
                 (max_perSquare - WebRtcIlbcfix_kPlcPerSqr[ind]), 11);
    pitchfact = (int16_t)WEBRTC_SPL_MIN(tmpW32, 32767);
  } else {
    pitchfact = 0;
  }

  use_lag = lag;
  if (lag < 80) {
    use_lag = 2 * lag;
  }

  energy = 0;
  for (i = 0; i < blockl; i++) {
    d->cont_seed = (int16_t)(WEBRTC_SPL_MUL_16_16(d->cont_seed, 31821) + 13849);
    randlag = 53 + (int16_t)(d->cont_seed & 63);

    pick = i - randlag;
    if (pick < 0) {
      randvec[i] = buf[bLen + pick];
    } else {
      randvec[i] = buf[pick];
    }

    pick = i - use_lag;
    if (pick < 0) {
      PLCresidual[i] = buf[bLen + pick];
    } else {
      PLCresidual[i] = PLCresidual[pick];
    }

    if (i < 80) {
      tot_gain = use_gain;
    } else if (i < 160) {
      tot_gain = (int16_t)WEBRTC_SPL_MUL_16_16_RSFT(31130, use_gain, 15);
    } else {
      tot_gain = (int16_t)WEBRTC_SPL_MUL_16_16_RSFT(29491, use_gain, 15);
    }

    PLCresidual[i] = (int16_t)WEBRTC_SPL_MUL_16_16_RSFT(
        tot_gain,
        (pitchfact * PLCresidual[i] + (32767 - pitchfact) * randvec[i] +
         16384) >> 15,
        15);

    energy += WEBRTC_SPL_MUL_16_16_RSFT(PLCresidual[i], PLCresidual[i],
                                        (d->cont_prev_scale + 1));
  }

  /* Less than 30 dB: use only noise. */
  if (energy < (WEBRTC_SPL_SHIFT_W32(((int32_t)blockl * 900),
                                     -(d->cont_prev_scale + 1)))) {
    energy = 0;
    for (i = 0; i < blockl; i++) {
      PLCresidual[i] = randvec[i];
    }
  }

  WEBRTC_SPL_MEMCPY_W16(PLClpc, d->cont_prev_lpc, LPC_FILTERORDER + 1);
  d->cont_prev_lag = lag;
  d->cont_prev_perSquare = max_perSquare;
  d->prevPLI = 1;
  d->consPLICount += 1;
}

/*----------------------------------------------------------------*
 *  enhancer interface with a frame-size independent delay
 *---------------------------------------------------------------*/

int WebRtcIlbcfix_EnhancerInterfaceContinuous(int16_t *out, int16_t *in,
                                              iLBC_Dec_Inst_t *d,
                                              int16_t blockl) {
  int iblock;
  int lag = 20, tlag = 20;
  int inLen = blockl + 120;
  int16_t plc_blockl;
  int16_t *enh_buf, *enh_period;
  int32_t tmp1, tmp2, max, new_blocks;
  int16_t *enh_bufPtr1;
  int i, k;
  int16_t EnChange;
  int16_t SqrtEnChange;
  int16_t scale1;
  int16_t inc;
  int16_t win;
  int16_t *tmpW16ptr;
  int16_t startPos;
  int16_t *plc_pred;
  int16_t *target, *regressor;
  int16_t max16;
  int shifts;
  int32_t ener;
  int16_t enerSh;
  int16_t corrSh;
  int16_t ind, sh;
  int16_t start, stop;
  int16_t totsh[3];
  int16_t downsampled[(BLOCKL_MAX + 120) >> 1];
  int32_t corr32[50];
  int32_t corrmax[3];
  int16_t corr16[3];
  int16_t en16[3];
  int16_t lagmax[3];

  plc_pred = downsampled;
  enh_buf = d->enh_buf;
  enh_period = d->enh_period;

  memmove(enh_buf, &enh_buf[blockl],
          (ENH_BUFL - blockl) * sizeof(*enh_buf));
  WEBRTC_SPL_MEMCPY_W16(&enh_buf[ENH_BUFL - blockl], in, blockl);

  /* The playback window always ends CONT_DELAY samples before the end of the
     just-decoded frame, independent of the frame size. */
  plc_blockl = CONT_DELAY;
  new_blocks = blockl / ENH_BLOCKL;
  startPos = (int16_t)(ENH_BUFL - blockl - CONT_DELAY);

  memmove(enh_period, &enh_period[new_blocks],
          (ENH_NBLOCKS_TOT - new_blocks) * sizeof(*enh_period));

  k = WebRtcSpl_DownsampleFast(
      enh_buf + ENH_BUFL - inLen,
      (int16_t)(inLen + ENH_BUFL_FILTEROVERHEAD),
      downsampled,
      (int16_t)(inLen / 2),
      (int16_t *)WebRtcIlbcfix_kLpFiltCoefs,
      FILTERORDER_DS_PLUS1,
      FACTOR_DS,
      DELAY_DS);

  for (iblock = 0; iblock < new_blocks; iblock++) {
    i = 60 + WEBRTC_SPL_MUL_16_16(iblock, ENH_BLOCKL_HALF);
    target = downsampled + i;
    regressor = downsampled + i - 10;

    max16 = WebRtcSpl_MaxAbsValueW16(&regressor[-50],
                                     (int16_t)(ENH_BLOCKL_HALF + 50 - 1));
    shifts = WebRtcSpl_GetSizeInBits(WEBRTC_SPL_MUL_16_16(max16, max16)) - 25;
    shifts = WEBRTC_SPL_MAX(0, shifts);

    WebRtcSpl_CrossCorrelation(corr32, target, regressor, ENH_BLOCKL_HALF, 50,
                               (int16_t)shifts, -1);

    for (i = 0; i < 2; i++) {
      lagmax[i] = WebRtcSpl_MaxIndexW32(corr32, 50);
      corrmax[i] = corr32[lagmax[i]];
      start = (int16_t)(lagmax[i] - 2);
      stop = (int16_t)(lagmax[i] + 2);
      start = WEBRTC_SPL_MAX(0, start);
      stop = WEBRTC_SPL_MIN(49, stop);
      for (k = start; k <= stop; k++) {
        corr32[k] = 0;
      }
    }
    lagmax[2] = WebRtcSpl_MaxIndexW32(corr32, 50);
    corrmax[2] = corr32[lagmax[2]];

    for (i = 0; i < 3; i++) {
      corrSh = (int16_t)(15 - WebRtcSpl_GetSizeInBits(corrmax[i]));
      ener = WebRtcSpl_DotProductWithScale(
          &regressor[-lagmax[i]], &regressor[-lagmax[i]], ENH_BLOCKL_HALF,
          shifts);
      enerSh = (int16_t)(15 - WebRtcSpl_GetSizeInBits(ener));
      corr16[i] = (int16_t)WEBRTC_SPL_SHIFT_W32(corrmax[i], corrSh);
      corr16[i] = (int16_t)WEBRTC_SPL_MUL_16_16_RSFT(corr16[i], corr16[i], 16);
      en16[i] = (int16_t)WEBRTC_SPL_SHIFT_W32(ener, enerSh);
      totsh[i] = (int16_t)(enerSh - WEBRTC_SPL_LSHIFT_W32(corrSh, 1));
    }

    ind = 0;
    for (i = 1; i < 3; i++) {
      if (totsh[ind] > totsh[i]) {
        sh = (int16_t)WEBRTC_SPL_MIN(31, totsh[ind] - totsh[i]);
        if (WEBRTC_SPL_MUL_16_16(corr16[ind], en16[i]) <
            WEBRTC_SPL_MUL_16_16_RSFT(corr16[i], en16[ind], sh)) {
          ind = (int16_t)i;
        }
      } else {
        sh = (int16_t)WEBRTC_SPL_MIN(31, totsh[i] - totsh[ind]);
        if (WEBRTC_SPL_MUL_16_16_RSFT(corr16[ind], en16[i], sh) <
            WEBRTC_SPL_MUL_16_16(corr16[i], en16[ind])) {
          ind = (int16_t)i;
        }
      }
    }

    lag = lagmax[ind] + 10;
    enh_period[ENH_NBLOCKS_TOT - new_blocks + iblock] =
        (int16_t)WEBRTC_SPL_MUL_16_16(lag, 8);

    if (d->prev_enh_pl == 1) {
      if (!iblock) {
        tlag = WEBRTC_SPL_MUL_16_16(lag, 2);
      }
    } else {
      if (iblock == 1) {
        tlag = WEBRTC_SPL_MUL_16_16(lag, 2);
      }
    }

    lag = WEBRTC_SPL_MUL_16_16(lag, 2);
  }

  if ((d->prev_enh_pl == 1) || (d->prev_enh_pl == 2)) {
    target = in;
    regressor = in + tlag - 1;

    max16 = WebRtcSpl_MaxAbsValueW16(regressor,
                                     (int16_t)(plc_blockl + 3 - 1));
    if (max16 > 5000)
      shifts = 2;
    else
      shifts = 0;

    WebRtcSpl_CrossCorrelation(corr32, target, regressor, plc_blockl, 3,
                               (int16_t)shifts, 1);

    lag = WebRtcSpl_MaxIndexW32(corr32, 3);
    lag += tlag - 1;

    if (d->prev_enh_pl == 1) {
      if (lag > plc_blockl) {
        WEBRTC_SPL_MEMCPY_W16(plc_pred, &in[lag - plc_blockl], plc_blockl);
      } else {
        WEBRTC_SPL_MEMCPY_W16(&plc_pred[plc_blockl - lag], in, lag);
        WEBRTC_SPL_MEMCPY_W16(plc_pred,
                              &enh_buf[ENH_BUFL - blockl - plc_blockl + lag],
                              (plc_blockl - lag));
      }
    } else {
      int pos;
      pos = plc_blockl;
      while (lag < pos) {
        WEBRTC_SPL_MEMCPY_W16(&plc_pred[pos - lag], in, lag);
        pos = pos - lag;
      }
      WEBRTC_SPL_MEMCPY_W16(plc_pred, &in[lag - pos], pos);
    }

    if (d->prev_enh_pl == 1) {
      max = WebRtcSpl_MaxAbsValueW16(
          &enh_buf[ENH_BUFL - blockl - plc_blockl], plc_blockl);
      max16 = WebRtcSpl_MaxAbsValueW16(plc_pred, plc_blockl);
      max = WEBRTC_SPL_MAX(max, max16);
      scale1 = (int16_t)(22 - (int16_t)WebRtcSpl_NormW32(max));
      scale1 = WEBRTC_SPL_MAX(scale1, 0);

      tmp2 = WebRtcSpl_DotProductWithScale(
          &enh_buf[ENH_BUFL - blockl - plc_blockl],
          &enh_buf[ENH_BUFL - blockl - plc_blockl], plc_blockl, scale1);
      tmp1 = WebRtcSpl_DotProductWithScale(plc_pred, plc_pred, plc_blockl,
                                           scale1);

      if ((tmp1 > 0) && ((tmp1 >> 2) > tmp2)) {
        int16_t sc1 = (int16_t)WebRtcSpl_NormW32(tmp1);
        tmp1 = WEBRTC_SPL_SHIFT_W32(tmp1, (sc1 - 16));
        tmp2 = WEBRTC_SPL_SHIFT_W32(tmp2, sc1);
        EnChange = (int16_t)WebRtcSpl_DivW32W16(tmp2, (int16_t)tmp1);

        SqrtEnChange = (int16_t)WebRtcSpl_SqrtFloor(
            WEBRTC_SPL_LSHIFT_W32((int32_t)EnChange, 14));

        WebRtcSpl_ScaleVector(plc_pred, plc_pred, SqrtEnChange,
                              (int16_t)(plc_blockl - 16), 14);

        inc = (int16_t)(2048 - (SqrtEnChange >> 3));
        win = 0;
        tmpW16ptr = &plc_pred[plc_blockl - 16];
        for (i = 16; i > 0; i--) {
          (*tmpW16ptr) = (int16_t)WEBRTC_SPL_MUL_16_16_RSFT(
              (*tmpW16ptr), (SqrtEnChange + (win >> 1)), 14);
          win = (int16_t)(win + inc);
          tmpW16ptr++;
        }
      }

      if (plc_blockl == 40) {
        inc = 400;
      } else {
        inc = 202;
      }
      win = 0;
      enh_bufPtr1 = &enh_buf[ENH_BUFL - 1 - blockl];
      for (i = 0; i < plc_blockl; i++) {
        win = (int16_t)(win + inc);
        *enh_bufPtr1 = (int16_t)WEBRTC_SPL_MUL_16_16_RSFT((*enh_bufPtr1), win,
                                                          14);
        *enh_bufPtr1 +=
            (int16_t)WEBRTC_SPL_MUL_16_16_RSFT((16384 - win),
                                               plc_pred[plc_blockl - 1 - i], 14);
        enh_bufPtr1--;
      }
    } else {
      int16_t *synt = &downsampled[LPC_FILTERORDER];

      enh_bufPtr1 = &enh_buf[ENH_BUFL - blockl - plc_blockl];
      WEBRTC_SPL_MEMCPY_W16(enh_bufPtr1, plc_pred, plc_blockl);

      WebRtcSpl_MemSetW16(d->syntMem, 0, LPC_FILTERORDER);
      WebRtcSpl_MemSetW16(d->hpimemy, 0, 4);
      WebRtcSpl_MemSetW16(d->hpimemx, 0, 2);

      WEBRTC_SPL_MEMCPY_W16(&synt[-LPC_FILTERORDER], d->syntMem,
                            LPC_FILTERORDER);
      WebRtcSpl_FilterARFastQ12(
          enh_bufPtr1, synt,
          &d->old_syntdenum[(d->nsub - 1) * (LPC_FILTERORDER + 1)],
          LPC_FILTERORDER + 1, (int16_t)lag);

      WEBRTC_SPL_MEMCPY_W16(&synt[-LPC_FILTERORDER],
                            &synt[lag - LPC_FILTERORDER], LPC_FILTERORDER);
      WebRtcIlbcfix_HpOutput(synt, (int16_t *)WebRtcIlbcfix_kHpOutCoefs,
                             d->hpimemy, d->hpimemx, (int16_t)lag);
      WebRtcSpl_FilterARFastQ12(
          enh_bufPtr1, synt,
          &d->old_syntdenum[(d->nsub - 1) * (LPC_FILTERORDER + 1)],
          LPC_FILTERORDER + 1, (int16_t)lag);

      WEBRTC_SPL_MEMCPY_W16(d->syntMem, &synt[lag - LPC_FILTERORDER],
                            LPC_FILTERORDER);
      WebRtcIlbcfix_HpOutput(synt, (int16_t *)WebRtcIlbcfix_kHpOutCoefs,
                             d->hpimemy, d->hpimemx, (int16_t)lag);
    }
  }

  for (iblock = 0; iblock < new_blocks; iblock++) {
    WebRtcIlbcfix_Enhancer(
        out + WEBRTC_SPL_MUL_16_16(iblock, ENH_BLOCKL), enh_buf, ENH_BUFL,
        (int16_t)(WEBRTC_SPL_MUL_16_16(iblock, ENH_BLOCKL) + startPos),
        enh_period, (int16_t *)WebRtcIlbcfix_kEnhPlocs, ENH_NBLOCKS_TOT);
  }

  return lag;
}

/*----------------------------------------------------------------*
 *  synthesis filtering of the delayed window
 *---------------------------------------------------------------*/

static void ContSynthesize(iLBC_Dec_Inst_t *d, int32_t T, int16_t blockl,
                           const int16_t *enhanced, int16_t *decoded) {
  int s;
  int32_t base = T - CONT_DELAY;
  int nsub = blockl / SUBL;
  int16_t work[LPC_FILTERORDER + SUBL];
  int16_t lpc[LPC_FILTERORDER + 1];

  for (s = 0; s < nsub; s++) {
    int32_t pos = base + s * SUBL;
    int32_t sf = WebRtcIlbcfix_ContinuousSubframeOf(pos);

    WebRtcIlbcfix_ContinuousLpcGet(d, sf, lpc);
    ContTrace(d, ILBC_TRACE_LPC, sf * SUBL, sf, LPC_FILTERORDER + 1, lpc);

    WEBRTC_SPL_MEMCPY_W16(work, d->cont_synth_mem, LPC_FILTERORDER);
    WebRtcSpl_FilterARFastQ12(&enhanced[s * SUBL], &work[LPC_FILTERORDER], lpc,
                              LPC_FILTERORDER + 1, SUBL);
    WEBRTC_SPL_MEMCPY_W16(&decoded[s * SUBL], &work[LPC_FILTERORDER], SUBL);
    WEBRTC_SPL_MEMCPY_W16(d->cont_synth_mem,
                          &work[LPC_FILTERORDER + SUBL - LPC_FILTERORDER],
                          LPC_FILTERORDER);
  }

  WebRtcIlbcfix_HpOutput(decoded, (int16_t *)WebRtcIlbcfix_kHpOutCoefs,
                         d->hpimemy, d->hpimemx, blockl);
}

/*----------------------------------------------------------------*
 *  main continuous decoder function
 *---------------------------------------------------------------*/

int16_t WebRtcIlbcfix_DecodeContinuousImpl(iLBC_Dec_Inst_t *d,
                                           const int16_t *encoded,
                                           int16_t len, int16_t mode,
                                           int16_t lost, int16_t *decoded,
                                           int16_t *speechType) {
  int i;
  int32_t T;
  int16_t blockl, nsub;
  int16_t good;
  int16_t decresidual[BLOCKL_MAX];
  int16_t PLCresidual[BLOCKL_MAX + LPC_FILTERORDER];
  int16_t syntdenum[NSUB_MAX * (LPC_FILTERORDER + 1)];
  int16_t PLClpc[LPC_FILTERORDER + 1];
  int16_t hist[CONT_HIST_LEN];
  int16_t enhanced[BLOCKL_MAX];
  int16_t enh_in[BLOCKL_MAX + 2 * CONT_DELAY];
  iLBC_bits bits;
  (void)len;

  ContSetMode(d, mode);
  blockl = d->blockl;
  nsub = d->nsub;
  T = d->cont_total;
  good = (int16_t)!lost;

  if (good) {
    /* Unpack the bit stream. */
#ifndef WEBRTC_ARCH_BIG_ENDIAN
    uint16_t swapped[NO_OF_WORDS_30MS];
    int16_t last_bit;
    WebRtcIlbcfix_SwapBytes((const uint16_t *)encoded, d->no_of_words,
                            swapped);
    last_bit = WebRtcIlbcfix_UnpackBits(swapped, &bits, d->mode);
#else
    int16_t last_bit;
    last_bit = WebRtcIlbcfix_UnpackBits((const uint16_t *)encoded, &bits,
                                        d->mode);
#endif

    WebRtcIlbcfix_IndexConvDec(bits.cb_index);

    /* Bit errors are concealed like lost packets. */
    if ((bits.startIdx < 1) || (last_bit == 1) ||
        ((d->mode == 20) && (bits.startIdx > 3)) ||
        ((d->mode == 30) && (bits.startIdx > 5)) ||
        (bits.startIdx > d->nsub)) {
      good = 0;
    }
  }

  if (good) {
    int16_t lsfdeq[LPC_FILTERORDER * LPC_N_MAX];
    int16_t weightdenum[(LPC_FILTERORDER + 1) * NSUB_MAX];
    int16_t saved_enh[ENH_BUFL + ENH_BUFL_FILTEROVERHEAD];

    WebRtcIlbcfix_SimpleLsfDeQ(lsfdeq, bits.lsf, d->lpc_n);
    WebRtcIlbcfix_LsfCheck(lsfdeq, LPC_FILTERORDER, d->lpc_n);
    WebRtcIlbcfix_DecoderInterpolateLsp(syntdenum, weightdenum, lsfdeq,
                                        LPC_FILTERORDER, d);

    /* DecodeResidual() borrows the enhancer buffer and prevResidual as
       scratch space.  The continuous path needs its enhancer history for the
       80 sample delayed window, so it is saved and restored; prevResidual is
       not used by the continuous path (its PLC keeps its own ring buffer),
       so DecodeResidual() may use it freely. */
    WEBRTC_SPL_MEMCPY_W16(saved_enh, d->enh_buf,
                          ENH_BUFL + ENH_BUFL_FILTEROVERHEAD);
    WebRtcIlbcfix_DecodeResidual(d, &bits, decresidual, syntdenum);
    WEBRTC_SPL_MEMCPY_W16(d->enh_buf, saved_enh,
                          ENH_BUFL + ENH_BUFL_FILTEROVERHEAD);

    /* Remember the filter of each absolute subframe of this frame. */
    for (i = 0; i < nsub; i++) {
      WebRtcIlbcfix_ContinuousLpcPut(
          d, WebRtcIlbcfix_ContinuousSubframeOf(T) + i,
          syntdenum + i * (LPC_FILTERORDER + 1));
    }

    /* Prepare the PLC state for a possible future loss. */
    d->cont_loss_total = 0;
    d->prevPLI = 0;
    d->consPLICount = 0;
    WEBRTC_SPL_MEMCPY_W16(d->cont_prev_lpc,
                          syntdenum + (nsub - 1) * (LPC_FILTERORDER + 1),
                          LPC_FILTERORDER + 1);
  } else {
    /* Conceal this frame from the recent reconstructed residual, including
       residual produced by earlier concealment. */
    for (i = 0; i < CONT_HIST_LEN; i++) {
      hist[i] = ContResidualAt(d, T - CONT_HIST_LEN + i);
    }
    d->cont_loss_total += blockl;
    ContPlc(PLCresidual, PLClpc, 1, (int16_t)d->last_lag, d->cont_loss_total,
            blockl, hist, d);
    WEBRTC_SPL_MEMCPY_W16(decresidual, PLCresidual, blockl);

    for (i = 0; i < nsub; i++) {
      WEBRTC_SPL_MEMCPY_W16(syntdenum + i * (LPC_FILTERORDER + 1), PLClpc,
                            LPC_FILTERORDER + 1);
      WebRtcIlbcfix_ContinuousLpcPut(
          d, WebRtcIlbcfix_ContinuousSubframeOf(T) + i,
          syntdenum + i * (LPC_FILTERORDER + 1));
    }
  }

  ContTrace(d, ILBC_TRACE_RESIDUAL, T, 0, blockl, decresidual);

  /* Advance the residual history (good or concealed).
     T is the position of the first sample of this frame. */
  ContPushResidual(d, decresidual, blockl);

  /* The enhancer's backward-PLC branch samples up to blockl+CORR - DELAY
     samples of the residual on the frame-size independent window; for a
     20 ms frame that runs past the blockl residual, so the residual is
     supplied zero padded. */
  WebRtcSpl_MemSetW16(enh_in, 0, BLOCKL_MAX + 2 * CONT_DELAY);
  WEBRTC_SPL_MEMCPY_W16(enh_in, decresidual, blockl);
  d->last_lag = WebRtcIlbcfix_EnhancerInterfaceContinuous(enhanced, enh_in,
                                                         d, blockl);
  ContSynthesize(d, T, blockl, enhanced, decoded);

  WEBRTC_SPL_MEMCPY_W16(d->old_syntdenum, syntdenum,
                        nsub * (LPC_FILTERORDER + 1));
  d->prev_enh_pl = good ? 0 : 1;

  *speechType = 1;
  return blockl;
}

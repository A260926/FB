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

 WebRtcIlbcfix_DecodeContinuous.c

 The continuous decoder keeps every piece of state on one absolute
 "source axis": position 0 is the first residual sample of the stream and
 T (cont_samples) is the number of samples already returned.  A frame of n
 samples advances the axis from T to T+n.  The enhancer runs on the real
 residual time line and the synthesis filter of every 40-sample block uses
 the LPC that sits at the same absolute position.  The caller-visible
 output is delayed by CONT_DELAY samples: the block returned by a call is
 the source axis interval [T-CONT_DELAY, T+n-CONT_DELAY).  Axis positions
 before zero are synthesized with a zero residual and the unit LPC.

******************************************************************/

#include "defines.h"
#include "constants.h"
#include "simple_lsf_dequant.h"
#include "decoder_interpolate_lsf.h"
#include "index_conv_dec.h"
#include "do_plc.h"
#include "enhancer_interface.h"
#include "lsf_check.h"
#include "decode_residual.h"
#include "unpack_bits.h"
#include "hp_output.h"
#ifndef WEBRTC_ARCH_BIG_ENDIAN
#include "swap_bytes.h"
#endif

/*----------------------------------------------------------------*
 *  Parse the bitstream of one frame.  Returns 1 when the frame is usable
 *  and 0 when it carries bit errors (the caller then runs PLC).
 *---------------------------------------------------------------*/

static int ContParse(const int16_t *encoded, int16_t mode, iLBC_bits *bits) {
  int16_t last_bit;
#ifndef WEBRTC_ARCH_BIG_ENDIAN
  uint16_t swapped[NO_OF_WORDS_30MS];
  WebRtcIlbcfix_SwapBytes((const uint16_t*)encoded,
                          mode == 30 ? NO_OF_WORDS_30MS : NO_OF_WORDS_20MS,
                          swapped);
  last_bit = WebRtcIlbcfix_UnpackBits(swapped, bits, mode);
#else
  last_bit = WebRtcIlbcfix_UnpackBits((const uint16_t*)encoded, bits, mode);
#endif
  if (bits->startIdx < 1) {
    return 0;
  }
  if (mode == 20 && bits->startIdx > 3) {
    return 0;
  }
  if (mode == 30 && bits->startIdx > 5) {
    return 0;
  }
  if (last_bit == 1) {
    return 0;
  }
  return 1;
}

/*----------------------------------------------------------------*
 *  Reconstruct the residual and the per-40-sample synthesis filters of
 *  one frame.  |lsfdeqold| is the LSF history on the source axis; the new
 *  LSF is written to |new_lsf|.  The instance fields that
 *  WebRtcIlbcfix_DecodeResidualBuffer derives the frame geometry from are
 *  saved and restored, so the instance itself is not modified here.
 *---------------------------------------------------------------*/

static void ContResidual(iLBC_Dec_Inst_t *inst, iLBC_bits *bits,
                         int16_t mode, int16_t blockl, int16_t nsub,
                         int16_t lpc_n, int16_t state_short_len,
                         const int16_t *lsfdeqold, int16_t *resid,
                         int16_t *synt, int16_t *new_lsf) {
  int16_t lsfdeq[LPC_FILTERORDER*LPC_N_MAX];
  int16_t weightdenum[(LPC_FILTERORDER + 1)*NSUB_MAX];
  /* The codebook construction writes CB_HALFFILTERLEN zero samples past
     memVec+CB_MEML, so leave that much headroom at both ends. */
  int16_t memVec[CB_HALFFILTERLEN + CB_MEML + CB_HALFFILTERLEN];
  int16_t reverse[SUBL*NSUB_MAX];
  int16_t save_state_short_len = inst->state_short_len;
  int16_t save_nsub = inst->nsub;

  WebRtcIlbcfix_IndexConvDec(bits->cb_index);

  WebRtcIlbcfix_SimpleLsfDeQ(lsfdeq, (int16_t*)(bits->lsf), lpc_n);
  WebRtcIlbcfix_LsfCheck(lsfdeq, LPC_FILTERORDER, lpc_n);
  WebRtcIlbcfix_DecoderInterpolateLspWithOld(synt, weightdenum, lsfdeq,
                                             LPC_FILTERORDER, mode,
                                             lsfdeqold, nsub);

  WEBRTC_SPL_MEMCPY_W16(new_lsf, lsfdeq, LPC_FILTERORDER*LPC_N_MAX);

  WebRtcSpl_MemSetW16(memVec, 0,
                      CB_HALFFILTERLEN + CB_MEML + CB_HALFFILTERLEN);
  WebRtcSpl_MemSetW16(resid, 0, blockl);
  WebRtcSpl_MemSetW16(reverse, 0, SUBL*NSUB_MAX);

  inst->state_short_len = state_short_len;
  inst->nsub = nsub;
  WebRtcIlbcfix_DecodeResidualBuffer(inst, bits, resid, synt, memVec,
                                     reverse);
  inst->state_short_len = save_state_short_len;
  inst->nsub = save_nsub;

}

/*----------------------------------------------------------------*
 *  Append the last |blockl| residual samples to the source-axis queue.
 *  The queue is the most recent CONT_RES_HIST samples ending at the
 *  current axis position; older samples are dropped.
 *---------------------------------------------------------------*/

static void ContPushResidual(iLBC_Dec_Inst_t *inst,
                             const int16_t *resid, int16_t blockl) {
  int shift = blockl;
  if (shift > CONT_RES_HIST) {
    shift = CONT_RES_HIST;
  }
  if (CONT_RES_HIST > shift) {
    memmove(inst->cont_res_hist, &inst->cont_res_hist[shift],
            (CONT_RES_HIST - shift) * sizeof(int16_t));
  }
  WEBRTC_SPL_MEMCPY_W16(&inst->cont_res_hist[CONT_RES_HIST-shift],
                        &resid[blockl-shift], shift);
  if (inst->cont_res_len < CONT_RES_HIST) {
    inst->cont_res_len += blockl;
    if (inst->cont_res_len > CONT_RES_HIST) {
      inst->cont_res_len = CONT_RES_HIST;
    }
  }
}

/*----------------------------------------------------------------*
 *  Record the LPC of every 40-sample block of a frame that starts at
 *  |frame_start| on the source axis.  Only the newest CONT_LPC_SLOTS
 *  blocks are retained.
 *---------------------------------------------------------------*/

static void ContPushLpc(iLBC_Dec_Inst_t *inst, int frame_start,
                        const int16_t *synt, int16_t nsub) {
  int needed = inst->cont_lpc_count + nsub;
  int drop = 0;
  int k, sub;

  if (needed > CONT_LPC_SLOTS) {
    drop = needed - CONT_LPC_SLOTS;
    for (k = drop; k < inst->cont_lpc_count; k++) {
      inst->cont_lpc_axis[k-drop] = inst->cont_lpc_axis[k];
      WEBRTC_SPL_MEMCPY_W16(inst->cont_lpc_hist[k-drop],
                            inst->cont_lpc_hist[k],
                            LPC_FILTERORDER+1);
    }
    inst->cont_lpc_count -= drop;
  }
  for (sub = 0; sub < nsub; sub++) {
    int slot = inst->cont_lpc_count + sub;
    inst->cont_lpc_axis[slot] = frame_start + sub*SUBL;
    WEBRTC_SPL_MEMCPY_W16(inst->cont_lpc_hist[slot],
                          &synt[sub*(LPC_FILTERORDER+1)],
                          LPC_FILTERORDER+1);
  }
  inst->cont_lpc_count += nsub;
}

/*----------------------------------------------------------------*
 *  Look up the LPC of the 40-sample block that starts at |axis|.  Positions
 *  without a recorded block (negative or before the first frame) use the
 *  unit filter, which pairs with the zero residual there.
 *---------------------------------------------------------------*/

static void ContLookupLpc(const iLBC_Dec_Inst_t *inst, int axis,
                          int16_t *lpc) {
  int j;
  WebRtcSpl_MemSetW16(lpc, 0, LPC_FILTERORDER+1);
  lpc[0] = 4096;
  for (j = inst->cont_lpc_count - 1; j >= 0; j--) {
    if (inst->cont_lpc_axis[j] == axis) {
      WEBRTC_SPL_MEMCPY_W16(lpc, inst->cont_lpc_hist[j],
                            LPC_FILTERORDER+1);
      return;
    }
  }
}

/*----------------------------------------------------------------*
 *  Q15 base gain of the PLC for an accumulated lost-sample count that
 *  includes the current frame.
 *---------------------------------------------------------------*/

static int16_t ContPlcGain(int loss_samples) {
  if (loss_samples > 1280) {
    return 0;
  } else if (loss_samples > 960) {
    return 16384;
  } else if (loss_samples > 640) {
    return 22938;
  } else if (loss_samples > 320) {
    return 29491;
  }
  return 32767;
}

/*----------------------------------------------------------------*
 *  Run PLC for one frame of |blockl| samples.  The prediction and the
 *  sample picks use the continuous residual queue ending at the current
 *  axis position (zero padded at the front while the stream is younger
 *  than CONT_RES_HIST), which is exactly the recent real reconstruction
 *  including earlier PLC residual.  Returns the Q15 base gain.
 *---------------------------------------------------------------*/

static int16_t ContRunPlc(iLBC_Dec_Inst_t *inst, int16_t blockl,
                          int16_t *resid, int16_t *lpc) {
  int16_t hist[CONT_RES_HIST];
  int loss_samples;

  /* cont_res_hist is already the 240-slot queue ending at the current axis
     position, zero padded at the front while the stream is younger than
     CONT_RES_HIST. */
  WEBRTC_SPL_MEMCPY_W16(hist, inst->cont_res_hist, CONT_RES_HIST);

  loss_samples = inst->cont_lost_samples + blockl;
  inst->cont_lost_samples = loss_samples;

  WebRtcIlbcfix_DoThePlcBuffer(resid, lpc, 1, NULL, NULL,
                               (int16_t)inst->last_lag, blockl,
                               hist, CONT_RES_HIST, loss_samples, 0, inst);
  return ContPlcGain(loss_samples);
}

/*----------------------------------------------------------------*
 *  One continuous frame.  The caller has already validated the arguments.
 *---------------------------------------------------------------*/

static void ContStep(iLBC_Dec_Inst_t *inst, const int16_t *encoded,
                     int16_t mode, int16_t lost, int16_t *out) {
  int16_t blockl = (mode == 30) ? BLOCKL_30MS : BLOCKL_20MS;
  int16_t nsub = (mode == 30) ? NSUB_30MS : NSUB_20MS;
  int16_t lpc_n = (mode == 30) ? LPC_N_30MS : LPC_N_20MS;
  int16_t state_short_len =
      (mode == 30) ? STATE_SHORT_LEN_30MS : STATE_SHORT_LEN_20MS;
  int16_t no_of_bytes = (mode == 30) ? NO_OF_BYTES_30MS : NO_OF_BYTES_20MS;
  int16_t no_of_words = (mode == 30) ? NO_OF_WORDS_30MS : NO_OF_WORDS_20MS;
  int16_t plc_blockl = (blockl == BLOCKL_30MS) ? ENH_BLOCKL : SUBL;
  int axis_before = inst->cont_samples;
  int output_start = axis_before - CONT_DELAY;
  int16_t resid[BLOCKL_MAX];
  int16_t synt[(LPC_FILTERORDER+1)*NSUB_MAX];
  int16_t plc_lpc[LPC_FILTERORDER+1];
  int16_t last_lpc[LPC_FILTERORDER+1];
  int16_t new_lsf[LPC_FILTERORDER*LPC_N_MAX];
  int16_t enh_copy[BLOCKL_MAX];
  int16_t pcm[LPC_FILTERORDER + BLOCKL_MAX];
  iLBC_bits bits;
  int good = 0;
  int16_t gain = -1;
  int enh_start;
  int sub;

  if (!lost) {
    good = ContParse(encoded, mode, &bits);
  }

  if (good) {
    ContResidual(inst, &bits, mode, blockl, nsub, lpc_n, state_short_len,
                 inst->lsfdeqold, resid, synt, new_lsf);
    /* The last LSF of this frame feeds the next frame's interpolation, no
       matter how long that frame is. */
    WEBRTC_SPL_MEMCPY_W16(inst->lsfdeqold,
                          new_lsf + (lpc_n > 1 ? LPC_FILTERORDER : 0),
                          LPC_FILTERORDER);
    inst->cont_lost_samples = 0;
  } else {
    gain = ContRunPlc(inst, blockl, resid, plc_lpc);
    for (sub = 0; sub < nsub; sub++) {
      WEBRTC_SPL_MEMCPY_W16(&synt[sub*(LPC_FILTERORDER+1)], plc_lpc,
                            LPC_FILTERORDER+1);
    }
  }

  /* The residual of this frame occupies [axis_before, axis_before+blockl). */
  ContPushLpc(inst, axis_before, synt, nsub);
  ContPushResidual(inst, resid, blockl);

  /* Last 40-sample filter of the previous frame on the axis; used by the
     enhancer's backward PLC.  For the first frame it is the unit filter. */
  ContLookupLpc(inst, axis_before - SUBL, last_lpc);

  if (good) {
    /* Preserve the PLC bookkeeping that the legacy decoder performs on a
       good frame (previous LPC, residual window, loss counter, random
       state untouched). */
    WebRtcIlbcfix_DoThePlcBuffer(enh_copy, plc_lpc, 0, resid,
                                 &synt[(nsub-1)*(LPC_FILTERORDER+1)],
                                 (int16_t)inst->last_lag, blockl,
                                 inst->cont_res_hist, CONT_RES_HIST, 0, 0,
                                 inst);
  }

  /* The enhancer buffer is the residual record on the same source axis; roll
     it by this frame and append the residual that actually enters the
     enhancer (including the PLC residual of a lost frame). */
  memmove(inst->enh_buf, &inst->enh_buf[blockl],
          (ENH_BUFL - blockl) * sizeof(int16_t));
  WEBRTC_SPL_MEMCPY_W16(&inst->enh_buf[ENH_BUFL-blockl], resid, blockl);

  /* Enhance the interval [T-CONT_DELAY, T+n-CONT_DELAY).  The current frame
     ends at the end of the enhancer buffer, so the window starts CONT_DELAY
     samples before it. */
  enh_start = ENH_BUFL - blockl - CONT_DELAY;
  inst->last_lag = WebRtcIlbcfix_EnhancerInterfaceCore(
      out, resid, inst, blockl, (int16_t)enh_start,
      (int16_t)(blockl / ENH_BLOCKL), plc_blockl, last_lpc);
  WEBRTC_SPL_MEMCPY_W16(enh_copy, out, blockl);

  /* Synthesis filtering.  The output block returned by this call covers
     output axes [output_start, output_start+blockl); each 40-sample
     sub-block uses the LPC recorded at its own source-axis position. */
  WEBRTC_SPL_MEMCPY_W16(pcm, inst->syntMem, LPC_FILTERORDER);
  WEBRTC_SPL_MEMCPY_W16(&pcm[LPC_FILTERORDER], out, blockl);
  for (sub = 0; sub < blockl / SUBL; sub++) {
    int16_t lpc[LPC_FILTERORDER+1];
    int16_t *base = &pcm[LPC_FILTERORDER + sub*SUBL];
    ContLookupLpc(inst, output_start + sub*SUBL, lpc);
    WebRtcSpl_FilterARFastQ12(base, base, lpc, LPC_FILTERORDER+1, SUBL);
  }

  /* Filter state for the next call, before the output high pass. */
  WEBRTC_SPL_MEMCPY_W16(inst->syntMem,
                        &pcm[LPC_FILTERORDER + blockl - LPC_FILTERORDER],
                        LPC_FILTERORDER);
  WebRtcIlbcfix_HpOutput(&pcm[LPC_FILTERORDER],
                         (int16_t*)WebRtcIlbcfix_kHpOutCoefs,
                         inst->hpimemy, inst->hpimemx, blockl);
  WEBRTC_SPL_MEMCPY_W16(out, &pcm[LPC_FILTERORDER], blockl);

  /* Keep the fixed-mode parameter view coherent; the legacy entry points
     refuse a continuously initialized instance. */
  inst->mode = mode;
  inst->blockl = blockl;
  inst->nsub = nsub;
  inst->nasub = (mode == 30) ? NASUB_30MS : NASUB_20MS;
  inst->lpc_n = lpc_n;
  inst->no_of_bytes = no_of_bytes;
  inst->no_of_words = no_of_words;
  inst->state_short_len = state_short_len;
  inst->use_enhancer = 1;
  inst->prev_enh_pl = good ? 0 : 1;

  inst->cont_samples = axis_before + blockl;

#ifdef ILBC_CONTINUOUS_TEST
  {
    iLBC_cont_trace_t *tr = &inst->cont_trace;
    int k;
    tr->res_len = blockl;
    for (k = 0; k < blockl; k++) {
      tr->residual[k] = resid[k];
    }
    tr->res_axis_end = axis_before + blockl;
    tr->enh_len = blockl;
    for (k = 0; k < blockl; k++) {
      tr->enhanced[k] = enh_copy[k];
    }
    tr->enh_axis_start = output_start;
    tr->lpc_count = blockl / SUBL;
    for (k = 0; k < tr->lpc_count; k++) {
      int axis = output_start + k*SUBL;
      tr->lpc_axis_start[k] = axis;
      ContLookupLpc(inst, axis, tr->lpc[k]);
    }
    tr->plc_gain = (int)gain;
  }
#endif
}

int16_t WebRtcIlbcfix_DecoderInitContinuous(iLBC_decinst_t *iLBCdec_inst,
                                            int16_t mode) {
  iLBC_Dec_Inst_t *inst = (iLBC_Dec_Inst_t*)iLBCdec_inst;
  int i;

  if (inst == NULL || (mode != 20 && mode != 30)) {
    return -1;
  }
  WebRtcIlbcfix_InitDecode(inst, mode, 1);
  inst->cont_active = 1;
  inst->cont_samples = 0;
  inst->cont_lost_samples = 0;
  inst->cont_res_len = 0;
  WebRtcSpl_MemSetW16(inst->cont_res_hist, 0, CONT_RES_HIST);
  inst->cont_lpc_count = 0;
  for (i = 0; i < CONT_LPC_SLOTS; i++) {
    inst->cont_lpc_axis[i] = 0;
  }
  WebRtcSpl_MemSetW16(&inst->cont_lpc_hist[0][0], 0,
                      CONT_LPC_SLOTS*(LPC_FILTERORDER+1));
  return 0;
}

int16_t WebRtcIlbcfix_DecodeContinuous(iLBC_decinst_t *iLBCdec_inst,
                                       const int16_t *encoded,
                                       int16_t len,
                                       int16_t mode,
                                       int16_t lost,
                                       int16_t *decoded,
                                       int16_t *speechType) {
  iLBC_Dec_Inst_t *inst = (iLBC_Dec_Inst_t*)iLBCdec_inst;
  int16_t blockl;

  if (inst == NULL || decoded == NULL || speechType == NULL ||
      inst->cont_active != 1) {
    return -1;
  }
  if (mode != 20 && mode != 30) {
    return -1;
  }
  blockl = (mode == 30) ? BLOCKL_30MS : BLOCKL_20MS;
  if (lost == 1) {
    if (encoded != NULL || len != 0) {
      return -1;
    }
  } else if (lost == 0) {
    if (encoded == NULL ||
        len != ((mode == 30) ? NO_OF_BYTES_30MS : NO_OF_BYTES_20MS)) {
      return -1;
    }
  } else {
    return -1;
  }

  ContStep(inst, encoded, mode, lost, decoded);
  *speechType = 1;
  return blockl;
}

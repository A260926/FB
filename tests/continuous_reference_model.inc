/*
 * Independent reference model for the continuous decoder tests.  Included
 * from tests/continuous_decode.c; do not compile on its own (it relies on
 * the helpers of that translation unit and stays static to it).
 */

#define REF_PREFIX 240
#define REF_MAX_AXIS 8192

#include "ilbc/comp_corr.h"

typedef struct {
  int16_t residual[REF_PREFIX + REF_MAX_AXIS];
  int16_t lpc[REF_PREFIX + REF_MAX_AXIS][LPC_FILTERORDER + 1];
  int16_t lsfdeqold[LPC_FILTERORDER];
  int16_t synt_mem[LPC_FILTERORDER];
  int16_t hp_y[4];
  int16_t hp_x[2];
  int16_t enh_buf[ENH_BUFL + ENH_BUFL_FILTEROVERHEAD];
  int16_t enh_period[ENH_NBLOCKS_TOT];
  int16_t queue[CONT_RES_HIST];
  int16_t prev_lpc[LPC_FILTERORDER + 1];
  int16_t prev_scale;
  int16_t per_square;
  int16_t prev_lag;
  int16_t seed;
  int prev_pli;
  int lost_samples;
  int last_lag;
  int T;
  int last_len;
  int gain;
  int16_t last_enh[BLOCKL_MAX];
  int16_t last_out[BLOCKL_MAX];
  int16_t scratch[BLOCKL_MAX];
  /* The primitives take an instance argument; the reference only uses it as
   * scratch space for its own enhancer state and never exposes it to the
   * decoder under test. */
  iLBC_Dec_Inst_t frozen;
} cont_ref_t;

/* == reference model == */

static void ref_fill_prefix(cont_ref_t *r) {
  int a, k;
  for (a = 0; a < REF_PREFIX; a++) {
    for (k = 0; k <= LPC_FILTERORDER; k++) {
      r->lpc[a][k] = 0;
    }
    r->lpc[a][0] = 4096;
  }
}

static cont_ref_t *cont_ref_create(int initial_mode) {
  cont_ref_t *r = (cont_ref_t*)calloc(1, sizeof(cont_ref_t));
  int i;
  if (r == NULL) {
    return NULL;
  }
  /* The reference only borrows the fixed-mode helpers from a scratch
     decoder; its own state lives in the arrays above. */
  WebRtcIlbcfix_InitDecode(&r->frozen, initial_mode, 1);
  memcpy(r->lsfdeqold, WebRtcIlbcfix_kLsfMean, sizeof(r->lsfdeqold));
  ref_fill_prefix(r);
  r->prev_lpc[0] = 4096;
  r->prev_scale = 0;
  r->per_square = 0;
  r->prev_lag = 120;
  r->seed = 777;
  r->prev_pli = 0;
  r->lost_samples = 0;
  r->last_lag = 20;
  r->T = 0;
  r->gain = -1;
  for (i = 0; i < ENH_NBLOCKS_TOT; i++) {
    r->enh_period[i] = 160;
  }
  return r;
}

static int ref_parse(const int16_t *p, int mode, iLBC_bits *bits) {
  int16_t last;
#ifndef WEBRTC_ARCH_BIG_ENDIAN
  uint16_t swapped[NO_OF_WORDS_30MS];
  WebRtcIlbcfix_SwapBytes((const uint16_t*)p,
                          mode == 30 ? NO_OF_WORDS_30MS : NO_OF_WORDS_20MS,
                          swapped);
  last = WebRtcIlbcfix_UnpackBits(swapped, bits, mode);
#else
  last = WebRtcIlbcfix_UnpackBits((const uint16_t*)p, bits, mode);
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
  if (last == 1) {
    return 0;
  }
  return 1;
}

/* The PLC used by the reference.  It mirrors the primitive's contract but
 * keeps every piece of state in the reference, so the test does not depend
 * on the instance under test for its reference audio.  It returns the Q15
 * base gain that the contract assigns to |loss_samples|. */
static int16_t ref_plc(cont_ref_t *r, int16_t blockl, int16_t *resid,
                       int16_t *lpc) {
  int16_t hist[CONT_RES_HIST];
  int16_t randvec[BLOCKL_MAX];
  int16_t lag, use_lag, randlag, pick;
  int16_t use_gain, tot_gain, max_per, pitchfact;
  int32_t cross, ener, energy;
  int16_t scale3, corrLen, shiftMax, crossSquareMax;
  int16_t j, shift1, shift2, shift3, tmp1, tmp2;
  int32_t measure, maxMeasure;
  int32_t tmpW32, tmp2W32;
  int16_t maxAbs, scale1, scale2, totscale, denom;
  int32_t nom;
  int ind;
  int i, histBase;
  int loss_samples;

  memcpy(hist, r->queue, sizeof(hist));
  loss_samples = r->lost_samples + blockl;
  r->lost_samples = loss_samples;

  if (loss_samples > 1280) use_gain = 0;
  else if (loss_samples > 960) use_gain = 16384;
  else if (loss_samples > 640) use_gain = 22938;
  else if (loss_samples > 320) use_gain = 29491;
  else use_gain = 32767;

  histBase = CONT_RES_HIST - blockl;

  if (r->prev_pli != 1) {
    maxAbs = WebRtcSpl_MaxAbsValueW16(&hist[histBase], blockl);
    scale3 = (WebRtcSpl_GetSizeInBits(maxAbs) << 1) - 25;
    if (scale3 < 0) scale3 = 0;
    r->prev_scale = scale3;

    lag = r->last_lag - 3;
    if (blockl - (r->last_lag + 3) < 1) {
      corrLen = 1;
    } else {
      corrLen = WEBRTC_SPL_MIN(60, blockl - (r->last_lag + 3));
    }

    WebRtcIlbcfix_CompCorr(&cross, &ener, &hist[histBase], lag, blockl,
                           corrLen, scale3);
    shiftMax = WebRtcSpl_GetSizeInBits(WEBRTC_SPL_ABS_W32(cross)) - 15;
    crossSquareMax = (int16_t)WEBRTC_SPL_MUL_16_16_RSFT(
        WEBRTC_SPL_SHIFT_W32(cross, -shiftMax),
        WEBRTC_SPL_SHIFT_W32(cross, -shiftMax), 15);

    for (j = r->last_lag - 2; j <= r->last_lag + 3; j++) {
      int32_t cross_comp, ener_comp = 0;
      WebRtcIlbcfix_CompCorr(&cross_comp, &ener_comp, &hist[histBase], j,
                             blockl, corrLen, scale3);
      shift1 = WebRtcSpl_GetSizeInBits(WEBRTC_SPL_ABS_W32(cross_comp)) - 15;
      {
        int16_t crossSquare = (int16_t)WEBRTC_SPL_MUL_16_16_RSFT(
            WEBRTC_SPL_SHIFT_W32(cross_comp, -shift1),
            WEBRTC_SPL_SHIFT_W32(cross_comp, -shift1), 15);
        shift2 = WebRtcSpl_GetSizeInBits(ener) - 15;
        measure = WEBRTC_SPL_MUL_16_16(WEBRTC_SPL_SHIFT_W32(ener, -shift2),
                                       crossSquare);
        shift3 = WebRtcSpl_GetSizeInBits(ener_comp) - 15;
        maxMeasure = WEBRTC_SPL_MUL_16_16(
            WEBRTC_SPL_SHIFT_W32(ener_comp, -shift3), crossSquareMax);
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
    }

    tmp2W32 = WebRtcSpl_DotProductWithScale(&hist[histBase + blockl - corrLen],
                                            &hist[histBase + blockl - corrLen],
                                            corrLen, scale3);
    if (tmp2W32 > 0 && ener > 0) {
      scale1 = (int16_t)WebRtcSpl_NormW32(tmp2W32) - 16;
      tmp1 = (int16_t)WEBRTC_SPL_SHIFT_W32(tmp2W32, scale1);
      scale2 = (int16_t)WebRtcSpl_NormW32(ener) - 16;
      tmp2 = (int16_t)WEBRTC_SPL_SHIFT_W32(ener, scale2);
      denom = (int16_t)WEBRTC_SPL_MUL_16_16_RSFT(tmp1, tmp2, 16);
      totscale = scale1 + scale2 - 1;
      tmp1 = (int16_t)WEBRTC_SPL_SHIFT_W32(cross, (totscale >> 1));
      tmp2 = (int16_t)WEBRTC_SPL_SHIFT_W32(cross, totscale - (totscale >> 1));
      nom = WEBRTC_SPL_MUL_16_16(tmp1, tmp2);
      max_per = (int16_t)WebRtcSpl_DivW32W16(nom, denom);
    } else {
      max_per = 0;
    }
  } else {
    lag = r->prev_lag;
    max_per = r->per_square;
  }

  if (max_per > 7868) {
    pitchfact = 32767;
  } else if (max_per > 839) {
    ind = 5;
    while ((max_per < WebRtcIlbcfix_kPlcPerSqr[ind]) && (ind > 0)) {
      ind--;
    }
    tmpW32 = (int32_t)WebRtcIlbcfix_kPlcPitchFact[ind] +
        WEBRTC_SPL_MUL_16_16_RSFT(WebRtcIlbcfix_kPlcPfSlope[ind],
                                  (max_per - WebRtcIlbcfix_kPlcPerSqr[ind]),
                                  11);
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
    r->seed = (int16_t)(WEBRTC_SPL_MUL_16_16(r->seed, 31821) + 13849);
    randlag = 53 + (int16_t)(r->seed & 63);
    pick = i - randlag;
    if (pick < 0) {
      randvec[i] = hist[CONT_RES_HIST + pick];
    } else {
      /* Within the previous frame's window on the source axis. */
      randvec[i] = hist[CONT_RES_HIST - blockl + pick];
    }

    pick = i - use_lag;
    if (pick < 0) {
      resid[i] = hist[CONT_RES_HIST + pick];
    } else {
      resid[i] = resid[pick];
    }

    if (i < 80) tot_gain = use_gain;
    else if (i < 160) tot_gain = (int16_t)WEBRTC_SPL_MUL_16_16_RSFT(31130, use_gain, 15);
    else tot_gain = (int16_t)WEBRTC_SPL_MUL_16_16_RSFT(29491, use_gain, 15);

    resid[i] = (int16_t)WEBRTC_SPL_MUL_16_16_RSFT(
        tot_gain,
        (pitchfact * resid[i] + (32767 - pitchfact) * randvec[i] + 16384) >> 15,
        15);
    energy += WEBRTC_SPL_MUL_16_16_RSFT(resid[i], resid[i],
                                        r->prev_scale + 1);
  }
  if (energy < WEBRTC_SPL_SHIFT_W32((int32_t)blockl * 900,
                                    -(r->prev_scale + 1))) {
    for (i = 0; i < blockl; i++) {
      resid[i] = randvec[i];
    }
  }
  memcpy(lpc, r->prev_lpc, sizeof(r->prev_lpc));

  r->prev_lag = lag;
  r->per_square = max_per;
  r->prev_pli = 1;
  memcpy(r->prev_lpc, lpc, sizeof(r->prev_lpc));
  return (int16_t)use_gain;
}

static void cont_ref_step(cont_ref_t *ref, const int16_t *packet, int mode,
                          int lost) {
  int blockl = mode == 30 ? BLOCKL_30MS : BLOCKL_20MS;
  int nsub = mode == 30 ? NSUB_30MS : NSUB_20MS;
  int lpc_n = mode == 30 ? LPC_N_30MS : LPC_N_20MS;
  int ssl = mode == 30 ? STATE_SHORT_LEN_30MS : STATE_SHORT_LEN_20MS;
  int plc_blockl = mode == 30 ? ENH_BLOCKL : SUBL;
  int T = ref->T;
  int16_t resid[BLOCKL_MAX];
  int16_t synt[(LPC_FILTERORDER + 1) * NSUB_MAX];
  int16_t plc_lpc[LPC_FILTERORDER + 1];
  int16_t last_lpc[LPC_FILTERORDER + 1];
  int16_t enh[BLOCKL_MAX];
  int16_t pcm[LPC_FILTERORDER + BLOCKL_MAX];
  int good = 0;
  int i, sub;

  ref->gain = -1;
  if (!lost) {
    iLBC_bits bits;
    good = ref_parse(packet, mode, &bits);
    if (good) {
      int16_t lsfdeq[LPC_FILTERORDER * LPC_N_MAX];
      int16_t weight[(LPC_FILTERORDER + 1) * NSUB_MAX];
      int16_t memVec[CB_HALFFILTERLEN + CB_MEML + CB_HALFFILTERLEN];
      int16_t reverse[SUBL * NSUB_MAX];
      WebRtcIlbcfix_IndexConvDec(bits.cb_index);
      WebRtcIlbcfix_SimpleLsfDeQ(lsfdeq, bits.lsf, lpc_n);
      WebRtcIlbcfix_LsfCheck(lsfdeq, LPC_FILTERORDER, lpc_n);
      WebRtcIlbcfix_DecoderInterpolateLspWithOld(synt, weight, lsfdeq,
                                                 LPC_FILTERORDER, mode,
                                                 ref->lsfdeqold, nsub);
      memcpy(ref->lsfdeqold, lsfdeq + (lpc_n > 1 ? LPC_FILTERORDER : 0),
             sizeof(ref->lsfdeqold));
      memset(memVec, 0, sizeof(memVec));
      memset(resid, 0, sizeof(resid));
      memset(reverse, 0, sizeof(reverse));
      ref->frozen.state_short_len = ssl;
      ref->frozen.nsub = nsub;
      WebRtcIlbcfix_DecodeResidualBuffer(&ref->frozen, &bits, resid, synt,
                                         memVec, reverse);
      for (sub = 0; sub < nsub; sub++) {
        int a = T + sub * SUBL;
        for (i = 0; i <= LPC_FILTERORDER; i++) {
          ref->lpc[REF_PREFIX + a][i] = synt[sub * (LPC_FILTERORDER + 1) + i];
        }
      }
      ref->lost_samples = 0;
      ref->prev_pli = 0;
    }
  }

  if (!good) {
    ref->gain = ref_plc(ref, blockl, resid, plc_lpc);
    for (sub = 0; sub < nsub; sub++) {
      memcpy(&synt[sub * (LPC_FILTERORDER + 1)], plc_lpc, sizeof(plc_lpc));
      for (i = 0; i <= LPC_FILTERORDER; i++) {
        ref->lpc[REF_PREFIX + T + sub * SUBL][i] = plc_lpc[i];
      }
    }
    memcpy(&ref->scratch[0], resid, blockl * sizeof(int16_t));
  }

  memcpy(&ref->residual[REF_PREFIX + T], resid, blockl * sizeof(int16_t));

  /* Queue of recent real reconstruction, including PLC residual. */
  memmove(ref->queue, ref->queue + blockl,
          (CONT_RES_HIST - blockl) * sizeof(int16_t));
  memcpy(&ref->queue[CONT_RES_HIST - blockl], resid,
         blockl * sizeof(int16_t));

  /* Filter used by the enhancer's backward PLC. */
  if (T >= SUBL) {
    memcpy(last_lpc, ref->lpc[REF_PREFIX + T - SUBL], sizeof(last_lpc));
  } else {
    memset(last_lpc, 0, sizeof(last_lpc));
    last_lpc[0] = 4096;
  }

  /* Bookkeeping that the legacy decoder performs on a good frame. */
  if (good) {
    memcpy(ref->prev_lpc, &synt[(nsub - 1) * (LPC_FILTERORDER + 1)],
           sizeof(ref->prev_lpc));
    ref->prev_scale = 0;
    ref->prev_lag = ref->last_lag;
    ref->prev_pli = 0;
  }

  /* Enhancer over the private rolling buffer. */
  memmove(ref->enh_buf, ref->enh_buf + blockl,
          (ENH_BUFL - blockl) * sizeof(int16_t));
  memcpy(&ref->enh_buf[ENH_BUFL - blockl], resid,
         blockl * sizeof(int16_t));
  ref->frozen.cont_active = 1;
  memcpy(ref->frozen.enh_buf, ref->enh_buf, sizeof(ref->enh_buf));
  memcpy(ref->frozen.enh_period, ref->enh_period, sizeof(ref->enh_period));
  memcpy(ref->frozen.hpimemy, ref->hp_y, sizeof(ref->hp_y));
  memcpy(ref->frozen.hpimemx, ref->hp_x, sizeof(ref->hp_x));
  memcpy(ref->frozen.syntMem, ref->synt_mem, sizeof(ref->synt_mem));
  ref->last_lag = WebRtcIlbcfix_EnhancerInterfaceCore(
      enh, resid, &ref->frozen, blockl,
      (int16_t)(ENH_BUFL - blockl - CONT_DELAY),
      (int16_t)(blockl / ENH_BLOCKL), (int16_t)plc_blockl, last_lpc);
  memcpy(ref->enh_buf, ref->frozen.enh_buf, sizeof(ref->enh_buf));
  memcpy(ref->enh_period, ref->frozen.enh_period, sizeof(ref->enh_period));
  memcpy(ref->synt_mem, ref->frozen.syntMem, sizeof(ref->synt_mem));
  memcpy(ref->last_enh, enh, blockl * sizeof(int16_t));

  /* Synthesis on the output axis [T-80, T+n-80). */
  memcpy(pcm, ref->synt_mem, LPC_FILTERORDER * sizeof(int16_t));
  memcpy(&pcm[LPC_FILTERORDER], enh, blockl * sizeof(int16_t));
  for (sub = 0; sub < blockl / SUBL; sub++) {
    int a = T - CONT_DELAY + sub * SUBL;
    int16_t L[LPC_FILTERORDER + 1];
    if (a < 0) {
      memset(L, 0, sizeof(L));
      L[0] = 4096;
    } else {
      memcpy(L, ref->lpc[REF_PREFIX + a], sizeof(L));
    }
    WebRtcSpl_FilterARFastQ12(&pcm[LPC_FILTERORDER + sub * SUBL],
                              &pcm[LPC_FILTERORDER + sub * SUBL],
                              L, LPC_FILTERORDER + 1, SUBL);
  }
  memcpy(ref->synt_mem, &pcm[LPC_FILTERORDER + blockl - LPC_FILTERORDER],
         LPC_FILTERORDER * sizeof(int16_t));

  {
    /* Output high pass, implemented here so the reference has its own
       filter state and does not borrow the instance under test. */
    static const int16_t ba[5] = {3849, -7699, 3849, 7918, -3833};
    int16_t *y = ref->hp_y;
    int16_t *x = ref->hp_x;
    for (i = 0; i < blockl; i++) {
      int32_t t1 = ba[3] * y[1] + ba[4] * y[3];
      int32_t t2, out;
      t1 >>= 15;
      t1 += ba[3] * y[0] + ba[4] * y[2];
      t1 <<= 1;
      t1 += ba[0] * pcm[LPC_FILTERORDER + i] + ba[1] * x[0] +
          ba[2] * x[1];
      x[1] = x[0];
      x[0] = pcm[LPC_FILTERORDER + i];
      t2 = t1 + 1024;
      if (t2 > 67108863) t2 = 67108863;
      else if (t2 < -67108864) t2 = -67108864;
      out = t2 >> 11;
      pcm[LPC_FILTERORDER + i] = (int16_t)out;
      y[2] = y[0];
      y[3] = y[1];
      if (t1 > 268435455) t1 = 2147483647;
      else if (t1 < -268435456) t1 = -2147483648;
      else t1 <<= 3;
      y[0] = (int16_t)(t1 >> 16);
      y[1] = (int16_t)((t1 - ((int32_t)y[0] << 16)) >> 1);
    }
  }

  memcpy(ref->last_out, &pcm[LPC_FILTERORDER], blockl * sizeof(int16_t));
  ref->frozen.prev_enh_pl = good ? 0 : 1;
  ref->last_len = blockl;
  ref->T += blockl;
}

static int cont_ref_axis(const cont_ref_t *ref) { return ref->T; }
static int cont_ref_last_len(const cont_ref_t *ref) { return ref->last_len; }
static int cont_ref_gain(const cont_ref_t *ref) { return ref->gain; }
static int16_t cont_ref_residual_at(const cont_ref_t *ref, int axis) {
  if (axis < 0) return 0;
  return ref->residual[REF_PREFIX + axis];
}
static const int16_t *cont_ref_lpc_at(const cont_ref_t *ref, int axis) {
  if (axis < 0) return ref->lpc[0];
  return ref->lpc[REF_PREFIX + axis];
}
static const int16_t *cont_ref_last_enh(const cont_ref_t *ref) {
  return ref->last_enh;
}
static const int16_t *cont_ref_last_out(const cont_ref_t *ref) {
  return ref->last_out;
}

static void cont_ref_destroy(cont_ref_t *ref) {
  free(ref);
}

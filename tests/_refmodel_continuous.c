static void RefPlc(int16_t *PLCresidual, int16_t *PLClpc, int16_t PLI,
                    int16_t inlag, int total_loss, int16_t blockl,
                    const int16_t *hist, Reference *r, int16_t *gain_out) {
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
  if (r->prev_pli != 1) {
    max = WebRtcSpl_MaxAbsValueW16(buf, bLen);
    scale3 = (int16_t)((WebRtcSpl_GetSizeInBits(max) << 1) - 25);
    if (scale3 < 0) scale3 = 0;
    r->prev_scale = scale3;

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
    lag = r->prev_lag;
    max_perSquare = r->prev_perSquare;
  }

  /* Attenuate according to the number of samples lost in this run,
     including the current frame. */
  use_gain = RefGainForLoss(total_loss);
  *gain_out = use_gain;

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
    r->seed = (int16_t)(WEBRTC_SPL_MUL_16_16(r->seed, 31821) + 13849);
    randlag = 53 + (int16_t)(r->seed & 63);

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
                                        (r->prev_scale + 1));
  }

  /* Less than 30 dB: use only noise. */
  if (energy < (WEBRTC_SPL_SHIFT_W32(((int32_t)blockl * 900),
                                     -(r->prev_scale + 1)))) {
    energy = 0;
    for (i = 0; i < blockl; i++) {
      PLCresidual[i] = randvec[i];
    }
  }

  WEBRTC_SPL_MEMCPY_W16(PLClpc, r->prev_lpc, LPC_FILTERORDER + 1);
  r->prev_lag = lag;
  r->prev_perSquare = max_perSquare;
  r->prev_pli = 1;
  r->dummy_cons += 1;
}

static int RefEnhancer(int16_t *out, int16_t *in,
                                              Reference *r,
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
  enh_buf = r->enh_buf;
  enh_period = r->enh_period;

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

    if (r->prev_enh_pl == 1) {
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

  if ((r->prev_enh_pl == 1) || (r->prev_enh_pl == 2)) {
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

    if (r->prev_enh_pl == 1) {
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

    if (r->prev_enh_pl == 1) {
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

      WebRtcSpl_MemSetW16(r->synth_mem, 0, LPC_FILTERORDER);
      WebRtcSpl_MemSetW16(r->hp_y, 0, 4);
      WebRtcSpl_MemSetW16(r->hp_x, 0, 2);

      WEBRTC_SPL_MEMCPY_W16(&synt[-LPC_FILTERORDER], r->synth_mem,
                            LPC_FILTERORDER);
      WebRtcSpl_FilterARFastQ12(
          enh_bufPtr1, synt,
          &r->old_syntdenum[(r->nsub - 1) * (LPC_FILTERORDER + 1)],
          LPC_FILTERORDER + 1, (int16_t)lag);

      WEBRTC_SPL_MEMCPY_W16(&synt[-LPC_FILTERORDER],
                            &synt[lag - LPC_FILTERORDER], LPC_FILTERORDER);
      WebRtcIlbcfix_HpOutput(synt, (int16_t *)WebRtcIlbcfix_kHpOutCoefs,
                             r->hp_y, r->hp_x, (int16_t)lag);
      WebRtcSpl_FilterARFastQ12(
          enh_bufPtr1, synt,
          &r->old_syntdenum[(r->nsub - 1) * (LPC_FILTERORDER + 1)],
          LPC_FILTERORDER + 1, (int16_t)lag);

      WEBRTC_SPL_MEMCPY_W16(r->synth_mem, &synt[lag - LPC_FILTERORDER],
                            LPC_FILTERORDER);
      WebRtcIlbcfix_HpOutput(synt, (int16_t *)WebRtcIlbcfix_kHpOutCoefs,
                             r->hp_y, r->hp_x, (int16_t)lag);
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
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
 * ilbc.h
 *
 * This header file contains all of the API's for iLBC.
 *
 */

#ifndef WEBRTC_MODULES_AUDIO_CODING_CODECS_ILBC_MAIN_INTERFACE_ILBC_H_
#define WEBRTC_MODULES_AUDIO_CODING_CODECS_ILBC_MAIN_INTERFACE_ILBC_H_

/*
 * Define the fixpoint numeric formats
 */

#include <stdint.h>

/*
 * Solution to support multiple instances
 * Customer has to cast instance to proper type
 */

typedef struct iLBC_encinst_t_ iLBC_encinst_t;

typedef struct iLBC_decinst_t_ iLBC_decinst_t;

/*
 * Comfort noise constants
 */

#define ILBC_SPEECH 1
#define ILBC_CNG  2

#ifdef __cplusplus
extern "C" {
#endif

  /****************************************************************************
   * WebRtcIlbcfix_XxxAssign(...)
   *
   * These functions assigns the encoder/decoder instance to the specified
   * memory location
   *
   * Input:
   *      - XXX_xxxinst       : Pointer to created instance that should be
   *                            assigned
   *      - ILBCXXX_inst_Addr : Pointer to the desired memory space
   *      - size              : The size that this structure occupies (in Word16)
   *
   * Return value             :  0 - Ok
   *                            -1 - Error
   */

  int16_t WebRtcIlbcfix_EncoderAssign(iLBC_encinst_t **iLBC_encinst,
                                      int16_t *ILBCENC_inst_Addr,
                                      int16_t *size);
  int16_t WebRtcIlbcfix_DecoderAssign(iLBC_decinst_t **iLBC_decinst,
                                      int16_t *ILBCDEC_inst_Addr,
                                      int16_t *size);


  /****************************************************************************
   * WebRtcIlbcfix_XxxAssign(...)
   *
   * These functions create a instance to the specified structure
   *
   * Input:
   *      - XXX_inst          : Pointer to created instance that should be created
   *
   * Return value             :  0 - Ok
   *                            -1 - Error
   */

  int16_t WebRtcIlbcfix_EncoderCreate(iLBC_encinst_t **iLBC_encinst);
  int16_t WebRtcIlbcfix_DecoderCreate(iLBC_decinst_t **iLBC_decinst);

  /****************************************************************************
   * WebRtcIlbcfix_XxxFree(...)
   *
   * These functions frees the dynamic memory of a specified instance
   *
   * Input:
   *      - XXX_inst          : Pointer to created instance that should be freed
   *
   * Return value             :  0 - Ok
   *                            -1 - Error
   */

  int16_t WebRtcIlbcfix_EncoderFree(iLBC_encinst_t *iLBC_encinst);
  int16_t WebRtcIlbcfix_DecoderFree(iLBC_decinst_t *iLBC_decinst);


  /****************************************************************************
   * WebRtcIlbcfix_EncoderInit(...)
   *
   * This function initializes a iLBC instance
   *
   * Input:
   *      - iLBCenc_inst      : iLBC instance, i.e. the user that should receive
   *                            be initialized
   *      - frameLen          : The frame length of the codec 20/30 (ms)
   *
   * Return value             :  0 - Ok
   *                            -1 - Error
   */

  int16_t WebRtcIlbcfix_EncoderInit(iLBC_encinst_t *iLBCenc_inst,
                                    int16_t frameLen);

  /****************************************************************************
   * WebRtcIlbcfix_Encode(...)
   *
   * This function encodes one iLBC frame. Input speech length has be a
   * multiple of the frame length.
   *
   * Input:
   *      - iLBCenc_inst      : iLBC instance, i.e. the user that should encode
   *                            a package
   *      - speechIn          : Input speech vector
   *      - len               : Samples in speechIn (160, 240, 320 or 480)
   *
   * Output:
   *  - encoded               : The encoded data vector
   *
   * Return value             : >0 - Length (in bytes) of coded data
   *                            -1 - Error
   */

  int16_t WebRtcIlbcfix_Encode(iLBC_encinst_t *iLBCenc_inst,
                               const int16_t *speechIn,
                               int16_t len,
                               int16_t *encoded);

  /****************************************************************************
   * WebRtcIlbcfix_DecoderInit(...)
   *
   * This function initializes a iLBC instance with either 20 or 30 ms frames
   * Alternatively the WebRtcIlbcfix_DecoderInit_XXms can be used. Then it's
   * not needed to specify the frame length with a variable.
   *
   * Input:
   *      - iLBC_decinst_t    : iLBC instance, i.e. the user that should receive
   *                            be initialized
   *      - frameLen          : The frame length of the codec 20/30 (ms)
   *
   * Return value             :  0 - Ok
   *                            -1 - Error
   */

  int16_t WebRtcIlbcfix_DecoderInit(iLBC_decinst_t *iLBCdec_inst,
                                    int16_t frameLen);
  int16_t WebRtcIlbcfix_DecoderInit20Ms(iLBC_decinst_t *iLBCdec_inst);
  int16_t WebRtcIlbcfix_Decoderinit30Ms(iLBC_decinst_t *iLBCdec_inst);

  /*
   * Continuous decoding path, usage and time axis
   * --------------------------------------------
   * Initialize once with WebRtcIlbcfix_DecoderInitContinuous(), then call
   * WebRtcIlbcfix_DecodeContinuous() once per received or lost frame, always
   * stating the frame duration in mode.  A 20 ms frame carries 38 bytes and a
   * lost frame passes encoded = NULL and len = 0.  Each call returns exactly
   * 160 or 240 samples and always writes the same number of samples the
   * caller asked for through mode, so an 8 kHz playback stream can run
   * without restarting synthesis when the frame size changes.
   *
   * The path has a constant playback delay of CONT_DELAY = 80 samples.  Let T
   * be the number of samples already produced by this instance; a call of
   * frame length n produces the playback samples of source interval
   * [T - 80, T + n - 80).  At the very beginning of a stream the negative
   * coordinates are filled with a zero residual and a unit LPC filter.  This
   * is the same convention the encoder/decoder timeline uses: the sample
   * produced after decoding a total of T input samples is the source sample
   * T - 80.  Switching 20 <-> 30 ms keeps LSF interpolation, synthesis/high
   * pass memory, pitch, enhancer residual and pitch history, and the PLC
   * seed; it never calls the legacy cold initialization.
   */

  /****************************************************************************
   * WebRtcIlbcfix_DecoderInitContinuous(...)
   *
   * Initializes a decoder for the continuous (mode-switching) path.  The
   * initial mode selects the frame size of the first decoded frame; every
   * subsequent call to WebRtcIlbcfix_DecodeContinuous() states the length of
   * the frame it carries.  An instance is either on the legacy or on the
   * continuous entry points; calling an entry point of the other kind is
   * rejected.  Re-initializing switches entry points.
   *
   * Input:
   *      - iLBCdec_inst     : iLBC instance to initialize
   *      - mode             : initial frame length, 20 or 30 (ms)
   *
   * Return value            :  0 - Ok
   *                           -1 - Error
   */

  int16_t WebRtcIlbcfix_DecoderInitContinuous(iLBC_decinst_t *iLBCdec_inst,
                                              int16_t mode);

  /****************************************************************************
   * WebRtcIlbcfix_DecodeContinuous(...)
   *
   * Decodes exactly one frame on the continuous path.  Every call advances the
   * decoder by the frame length given in mode and produces exactly that many
   * samples (160 or 240); the caller must provide room for 240 samples.  The
   * playback delay of the path is 80 samples: the samples returned are those
   * of the source time axis [T-80, T+n-80), where T is the number of samples
   * decoded on this instance before the call.
   *
   * Input:
   *      - iLBCdec_inst     : iLBC instance
   *      - encoded          : Encoded iLBC frame, or NULL when lost is 1
   *      - len              : Bytes in encoded (38 for 20 ms, 50 for 30 ms);
   *                           must be 0 when lost is 1
   *      - mode             : Frame length of this frame, 20 or 30 (ms)
   *      - lost             : 0 - good frame, 1 - lost frame
   *
   * Output:
   *      - decoded          : The decoded vector (room for 240 samples)
   *      - speechType       : 1 normal
   *
   * Return value            : 160/240 - Samples produced
   *                           -1      - Bad parameters (state unchanged)
   */

  int16_t WebRtcIlbcfix_DecodeContinuous(iLBC_decinst_t *iLBCdec_inst,
                                         const int16_t *encoded,
                                         int16_t len,
                                         int16_t mode,
                                         int16_t lost,
                                         int16_t *decoded,
                                         int16_t *speechType);

  /****************************************************************************
   * WebRtcIlbcfix_Decode(...)
   *
   * This function decodes a packet with iLBC frame(s). Output speech length
   * will be a multiple of 160 or 240 samples ((160 or 240)*frames/packet).
   *
   * Input:
   *      - iLBCdec_inst      : iLBC instance, i.e. the user that should decode
   *                            a packet
   *      - encoded           : Encoded iLBC frame(s)
   *      - len               : Bytes in encoded vector
   *
   * Output:
   *      - decoded           : The decoded vector
   *      - speechType        : 1 normal, 2 CNG
   *
   * Return value             : >0 - Samples in decoded vector
   *                            -1 - Error
   */

  int16_t WebRtcIlbcfix_Decode(iLBC_decinst_t *iLBCdec_inst,
                               const int16_t* encoded,
                               int16_t len,
                               int16_t *decoded,
                               int16_t *speechType);
  int16_t WebRtcIlbcfix_Decode20Ms(iLBC_decinst_t *iLBCdec_inst,
                                   const int16_t *encoded,
                                   int16_t len,
                                   int16_t *decoded,
                                   int16_t *speechType);
  int16_t WebRtcIlbcfix_Decode30Ms(iLBC_decinst_t *iLBCdec_inst,
                                   const int16_t *encoded,
                                   int16_t len,
                                   int16_t *decoded,
                                   int16_t *speechType);

  /****************************************************************************
   * WebRtcIlbcfix_DecodePlc(...)
   *
   * This function conducts PLC for iLBC frame(s). Output speech length
   * will be a multiple of 160 or 240 samples.
   *
   * Input:
   *      - iLBCdec_inst      : iLBC instance, i.e. the user that should perform
   *                            a PLC
   *      - noOfLostFrames    : Number of PLC frames to produce
   *
   * Output:
   *      - decoded           : The "decoded" vector
   *
   * Return value             : >0 - Samples in decoded PLC vector
   *                            -1 - Error
   */

  int16_t WebRtcIlbcfix_DecodePlc(iLBC_decinst_t *iLBCdec_inst,
                                  int16_t *decoded,
                                  int16_t noOfLostFrames);

  /****************************************************************************
   * WebRtcIlbcfix_NetEqPlc(...)
   *
   * This function updates the decoder when a packet loss has occured, but it
   * does not produce any PLC data. Function can be used if another PLC method
   * is used (i.e NetEq).
   *
   * Input:
   *      - iLBCdec_inst      : iLBC instance that should be updated
   *      - noOfLostFrames    : Number of lost frames
   *
   * Output:
   *      - decoded           : The "decoded" vector (nothing in this case)
   *
   * Return value             : >0 - Samples in decoded PLC vector
   *                            -1 - Error
   */

  int16_t WebRtcIlbcfix_NetEqPlc(iLBC_decinst_t *iLBCdec_inst,
                                 int16_t *decoded,
                                 int16_t noOfLostFrames);

  /****************************************************************************
   * WebRtcIlbcfix_version(...)
   *
   * This function returns the version number of iLBC
   *
   * Output:
   *      - version           : Version number of iLBC (maximum 20 char)
   */

  void WebRtcIlbcfix_version(char *version);


  /****************************************************************************
   * Compatibility with the library code from RFC3951.
   *
   */

  /* general codec settings */

#define FS       8000
#define BLOCKL_20MS     160
#define BLOCKL_30MS     240
#define BLOCKL_MAX     240
#define NSUB_20MS     4
#define NSUB_30MS     6
#define NSUB_MAX     6
#define NASUB_20MS     2
#define NASUB_30MS     4
#define NASUB_MAX     4
#define SUBL      40
#define STATE_LEN     80
#define STATE_SHORT_LEN_30MS  58
#define STATE_SHORT_LEN_20MS  57

  /* LPC settings */

#define LPC_FILTERORDER    10
#define LPC_LOOKBACK    60
#define LPC_N_20MS     1
#define LPC_N_30MS     2
#define LPC_N_MAX     2
#define LPC_ASYMDIFF    20
#define LSF_NSPLIT     3
#define LSF_NUMBER_OF_STEPS   4
#define LPC_HALFORDER    5
#define COS_GRID_POINTS 60

  /* enhancer */

#define ENH_BLOCKL     80  /* block length */
#define ENH_BLOCKL_HALF    (ENH_BLOCKL/2)
#define ENH_HL      3  /* 2*ENH_HL+1 is number blocks
			  in said second sequence */
#define ENH_SLOP     2  /* max difference estimated and
			   correct pitch period */
#define ENH_PLOCSL     8  /* pitch-estimates and
			     pitch-locations buffer length */
#define ENH_OVERHANG    2
#define ENH_UPS0     4  /* upsampling rate */
#define ENH_FL0      3  /* 2*FLO+1 is the length of each filter */
#define ENH_FLO_MULT2_PLUS1   7
#define ENH_VECTL     (ENH_BLOCKL+2*ENH_FL0)
#define ENH_CORRDIM     (2*ENH_SLOP+1)
#define ENH_NBLOCKS     (BLOCKL/ENH_BLOCKL)
#define ENH_NBLOCKS_EXTRA   5
#define ENH_NBLOCKS_TOT    8 /* ENH_NBLOCKS+ENH_NBLOCKS_EXTRA */
#define ENH_BUFL     (ENH_NBLOCKS_TOT)*ENH_BLOCKL
#define ENH_BUFL_FILTEROVERHEAD  3
#define ENH_A0      819   /* Q14 */
#define ENH_A0_MINUS_A0A0DIV4  848256041 /* Q34 */
#define ENH_A0DIV2     26843546 /* Q30 */

  /* continuous decoding path */

#define CONT_DELAY     80  /* playback delay of the continuous path, samples */
#define CONT_HIST_LEN  240 /* residual history used by PLC, samples */
#define CONT_HIST_RING 512 /* power of two >= CONT_HIST_LEN */
#define CONT_LPC_SLOTS 16  /* subframe keyed synthesis filter history */

  /* kinds passed to the ILBC_CONTINUOUS_TEST observation hook */
#define ILBC_TRACE_RESIDUAL 0
#define ILBC_TRACE_LPC      1
#define ILBC_TRACE_PLC_GAIN 2

  /* type definition encoder instance */
  typedef struct iLBC_Enc_Inst_t_ {

    /* flag for frame size mode */
    int16_t mode;

    /* basic parameters for different frame sizes */
    int16_t blockl;
    int16_t nsub;
    int16_t nasub;
    int16_t no_of_bytes, no_of_words;
    int16_t lpc_n;
    int16_t state_short_len;

    /* analysis filter state */
    int16_t anaMem[LPC_FILTERORDER];

    /* Fix-point old lsf parameters for interpolation */
    int16_t lsfold[LPC_FILTERORDER];
    int16_t lsfdeqold[LPC_FILTERORDER];

    /* signal buffer for LP analysis */
    int16_t lpc_buffer[LPC_LOOKBACK + BLOCKL_MAX];

    /* state of input HP filter */
    int16_t hpimemx[2];
    int16_t hpimemy[4];

#ifdef SPLIT_10MS
    int16_t weightdenumbuf[66];
    int16_t past_samples[160];
    uint16_t bytes[25];
    int16_t section;
    int16_t Nfor_flag;
    int16_t Nback_flag;
    int16_t start_pos;
    int16_t diff;
#endif

  } iLBC_Enc_Inst_t;

  /* type definition decoder instance */
  typedef struct iLBC_Dec_Inst_t_ {

    /* flag for frame size mode */
    int16_t mode;

    /* basic parameters for different frame sizes */
    int16_t blockl;
    int16_t nsub;
    int16_t nasub;
    int16_t no_of_bytes, no_of_words;
    int16_t lpc_n;
    int16_t state_short_len;

    /* synthesis filter state */
    int16_t syntMem[LPC_FILTERORDER];

    /* old LSF for interpolation */
    int16_t lsfdeqold[LPC_FILTERORDER];

    /* pitch lag estimated in enhancer and used in PLC */
    int last_lag;

    /* PLC state information */
    int consPLICount, prev_enh_pl;
    int16_t perSquare;

    int16_t prevScale, prevPLI;
    int16_t prevLag, prevLpc[LPC_FILTERORDER+1];
    int16_t prevResidual[NSUB_MAX*SUBL];
    int16_t seed;

    /* previous synthesis filter parameters */

    int16_t old_syntdenum[(LPC_FILTERORDER + 1)*NSUB_MAX];

    /* state of output HP filter */
    int16_t hpimemx[2];
    int16_t hpimemy[4];

    /* enhancer state information */
    int use_enhancer;
    int16_t enh_buf[ENH_BUFL+ENH_BUFL_FILTEROVERHEAD];
    int16_t enh_period[ENH_NBLOCKS_TOT];

    /*
     * Continuous decode path state.  entry_continuous tells which set of
     * entry points an instance belongs to; re-initializing switches it.
     *
     * cont_res_hist is a ring buffer of the reconstructed residual keyed by
     * absolute source sample coordinate (slot = coordinate & (CONT_HIST_RING
     * - 1)).  The most recent CONT_HIST_LEN samples are valid; samples before
     * the start of the stream are read as zero.  The buffer includes the
     * residual produced by PLC.
     *
     * cont_lpc stores the synthesis filter of every 40 sample subframe keyed
     * by its absolute subframe index (sample coordinate / SUBL), so that a
     * frame may use the coefficients of source positions that were decoded
     * during an earlier, possibly differently sized, frame.
     */
    int entry_continuous;
    int cont_loss_total;      /* samples lost since the last good frame */
    int32_t cont_total;       /* samples decoded so far, source time T */
    int16_t cont_res_hist[CONT_HIST_RING];
    int16_t cont_res_valid;
    int16_t cont_synth_mem[LPC_FILTERORDER];
    int16_t cont_zero[LPC_FILTERORDER+1];
    int32_t cont_lpc_index[CONT_LPC_SLOTS];
    int16_t cont_lpc[CONT_LPC_SLOTS][LPC_FILTERORDER+1];
    int16_t cont_prev_lpc[LPC_FILTERORDER+1];
    int32_t cont_prev_lag;
    int16_t cont_prev_perSquare;
    int16_t cont_prev_scale;
    int32_t cont_seed;

#ifdef ILBC_CONTINUOUS_TEST
    /*
     * Read-only observation hook, only present in test builds.  kind is one of
     * ILBC_TRACE_RESIDUAL / ILBC_TRACE_LPC / ILBC_TRACE_PLC_GAIN.  pos is the
     * absolute source sample coordinate, aux is a secondary value (subframe
     * index for LPC, Q15 gain for PLC), count the number of valid samples.
     */
    void (*cont_trace_callback)(void *user, int kind, int32_t pos,
                                int32_t aux, int16_t count,
                                const int16_t *samples);
    void *cont_trace_user;
#endif

  } iLBC_Dec_Inst_t;

#define initDecode WebRtcIlbcfix_InitDecode
#define initEncode WebRtcIlbcfix_InitEncode
#define iLBC_decode WebRtcIlbcfix_DecodeImpl
#define iLBC_encode WebRtcIlbcfix_EncodeImpl
  int16_t WebRtcIlbcfix_InitDecode(iLBC_Dec_Inst_t *iLBCdec_inst,
					 int16_t mode,
					 int use_enhancer);
  int16_t WebRtcIlbcfix_InitEncode(iLBC_Enc_Inst_t *iLBCenc_inst,
					 int16_t mode);
  void WebRtcIlbcfix_DecodeImpl(int16_t *decblock,
				const uint16_t *bytes,
				iLBC_Dec_Inst_t *iLBCdec_inst,
				int16_t mode);
  void WebRtcIlbcfix_EncodeImpl(uint16_t *bytes,
				const int16_t *block,
				iLBC_Enc_Inst_t *iLBCenc_inst);

#ifdef __cplusplus
}
#endif

#endif

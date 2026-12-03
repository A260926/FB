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

 decode_continuous.h

 Internal helpers of the continuous (mode switching) decode path.

******************************************************************/

#ifndef WEBRTC_MODULES_AUDIO_CODING_CODECS_ILBC_MAIN_SOURCE_DECODE_CONTINUOUS_H_
#define WEBRTC_MODULES_AUDIO_CODING_CODECS_ILBC_MAIN_SOURCE_DECODE_CONTINUOUS_H_

#include "defines.h"

/* Reset all state belonging to the continuous path (cold start). */
void WebRtcIlbcfix_InitContinuousState(iLBC_Dec_Inst_t *iLBCdec_inst,
                                       int16_t mode);

/*
 * Decode exactly one frame on the continuous path.  Parameters are already
 * validated by the caller.
 */
int16_t WebRtcIlbcfix_DecodeContinuousImpl(iLBC_Dec_Inst_t *iLBCdec_inst,
                                           const int16_t *encoded,
                                           int16_t len,
                                           int16_t mode,
                                           int16_t lost,
                                           int16_t *decoded,
                                           int16_t *speechType);

/*
 * Enhancer interface used by the continuous path.  The playback window is
 * [T - CONT_DELAY, T + blockl - CONT_DELAY), i.e. the delay does not depend on
 * the frame size.  State (residual buffer, pitch periods, synthesis memory)
 * lives in iLBCdec_inst and must already hold the history of previous frames.
 */
int WebRtcIlbcfix_EnhancerInterfaceContinuous(int16_t *out, int16_t *in,
                                              iLBC_Dec_Inst_t *iLBCdec_inst,
                                              int16_t blockl);

/* Absolute-subframe keyed synthesis filter storage. */
void WebRtcIlbcfix_ContinuousLpcPut(iLBC_Dec_Inst_t *iLBCdec_inst,
                                    int32_t subframe, const int16_t *lpc);
void WebRtcIlbcfix_ContinuousLpcGet(const iLBC_Dec_Inst_t *iLBCdec_inst,
                                    int32_t subframe, int16_t *lpc);
int32_t WebRtcIlbcfix_ContinuousSubframeOf(int32_t sample);

#ifdef ILBC_CONTINUOUS_TEST
/* Test-only observation hook setter (compiled only for test builds). */
void WebRtcIlbcfix_ContinuousSetTrace(iLBC_Dec_Inst_t *iLBCdec_inst,
                                      void (*cb)(void *user, int kind,
                                                 int32_t pos, int32_t aux,
                                                 int16_t count,
                                                 const int16_t *samples),
                                      void *user);
#endif

#endif

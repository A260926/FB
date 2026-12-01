/*
 * aac960_ref.h - independent double-precision reference for the 960 path.
 *
 * This is the test oracle.  It deliberately does NOT reuse the production
 * fixed-point transform or window code: it evaluates the DCT-IV with a
 * direct O(N^2) cosine sum and builds the sine/KBD windows from the
 * formulas, then runs the same four AAC window-sequence overlap-add
 * topologies (long / start / short / stop) in double precision with
 * per-channel cross-frame history.  The contract compares the real
 * AACDecode() 16-bit output against the rounded reference with a maximum
 * absolute difference of 8 samples for unclipped frames.
 */
#ifndef AAC960_REF_H
#define AAC960_REF_H

#include "aac960_gen.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Render a mono sequence (frames[0..nFrames-1], nChans field must be 1).
 * pcm must hold nFrames*960 shorts; filled with the expected interleaved
 * (mono) PCM after the reference rounding/saturation. */
int aac960RefRenderMono(const Aac960GenFrame *frames, int nFrames, short *pcm);

/* Render a stereo sequence (every frame nChans==2, common window).
 * interleaved must hold nFrames*2*960 shorts in L,R,L,R order matching
 * the decoder outbuf layout. */
int aac960RefRenderStereo(const Aac960GenFrame *frames, int nFrames, short *interleaved);

/* Max absolute difference between a decoded interleaved buffer and the
 * reference for nFrames frames of nChans channels. */
int aac960RefMaxDiff(const short *got, const short *ref, int nFrames, int nChans);

#ifdef __cplusplus
}
#endif

#endif /* AAC960_REF_H */

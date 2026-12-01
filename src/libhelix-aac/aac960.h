/* ***** BEGIN LICENSE BLOCK *****
 *
 * aac960.h - optional 960-sample raw AAC-LC frame geometry for the
 *            Helix fixed-point decoder.
 *
 * The stock Helix decoder is hard-wired to the ISO 1024/128 geometry
 * (long window = 1024 spectral lines, eight short windows of 128).
 * This module adds the parallel 960/120 geometry used by the
 * AACSetRawBlockParamsEx(..., frameSamples=960) entry point:
 *
 *   frameSamples = 960
 *     long window  : 960 spectral lines, 960 output samples
 *     short window : 8 window groups x 120 spectral lines = 960
 *
 * Only raw AAC-LC streams at 22.05 / 32 / 44.1 / 48 kHz and one or two
 * channels are supported in this mode.  ADTS/ADIF decoding always keeps
 * the original 1024 geometry and never inherits the raw-960 selection.
 *
 * The transform and the window/overlap synthesis in aac960_mdct.c are
 * fixed-point and use a decomposed mixed-radix FFT (radix 2/3/5), never
 * a quadratic direct cosine sum.
 *
 * ***** END LICENSE BLOCK ***** */

#ifndef _AAC960_H
#define _AAC960_H

#include "aacdec.h"

#ifdef __cplusplus
extern "C" {
#endif

#define AAC960_FRAME_SAMPLES    960     /* samples per channel per frame   */
#define AAC960_SHORT_SAMPLES    120     /* samples per short window        */
#define AAC960_NUM_SHORT_WIN    8       /* short windows per short frame   */
#define AAC960_MAX_NCHANS       2

/* Frame length selectors accepted by AACSetRawBlockParamsEx */
#define AAC960_FRAME_1024       1024
#define AAC960_FRAME_960        960

/* Geometry descriptor for one sample-rate index (see sampRateTab). */
typedef struct _Aac960Geom {
    int frameN;                 /* long transform/output size (960)          */
    int shortN;                 /* short transform size per window (120)     */
    int numShort;               /* number of short windows (8)              */
    int sampRateIdx;            /* index into sampRateTab                    */
    int sampRate;               /* sample rate in Hz                         */
    const int *sfbLong;         /* long SFB boundaries, sfbLong[0..nLong]    */
    int nSfbLong;               /* number of long scalefactor bands          */
    const int *sfbShort;        /* short SFB boundaries, sfbShort[0..nShort] */
    int nSfbShort;              /* number of short scalefactor bands         */
    int tnsMaxLong;             /* max TNS bands for a long window           */
    int tnsMaxShort;            /* max TNS bands for one short window        */
} Aac960Geom;

/* Returns the 960 geometry for a sampRateTab index, or 0 if the rate is
 * not one of {22050,32000,44100,48000} (indices 7,5,4,3). */
const Aac960Geom *AAC960GeomForIdx(int sampRateIdx);

/* Returns 1 iff sampRate (Hz) is one of the four supported 960 rates. */
int AAC960RateSupported(int sampRate);

/* Full configuration validation for the Ex API.
 * Returns 1 when (nChans, sampRate, profile, frameSamples) is legal for
 * the 960 raw mode, 0 otherwise.  frameSamples == 1024 is always legal
 * (the legacy geometry). */
int AAC960ConfigValid(int nChans, int sampRate, int profile, int frameSamples);

/* One-time init of the fixed-point twiddle/window tables (idempotent). */
void AAC960TablesInit(void);

/* Fixed-point fast DCT-IV for the 960 geometry.
 *   isShort == 0 : N = 960, coef[0..959]  in/out
 *   isShort != 0 : N = 120, coef[0..119] in/out
 * The input is the dequantized spectrum in the same integer domain as the
 * stock decoder; gb is the guard-bit count reported by Dequantize (used to
 * keep the fast transform scaled safely).  Output is the DCT-IV in the
 * folded order expected by the geometry-generic window/overlap stage. */
void AAC960DCT4(int isShort, int *coef, int gb);

/* Geometry-generic synthesis for one channel of a 960 raw frame:
 * runs the already-parsed spectrum through the fast inverse transform
 * (if needed), applies the sine/KBD synthesis window for the current
 * window sequence, overlaps with the per-channel history kept in
 * psi->overlap[chOut], and writes exactly frameN interleaved 16-bit PCM
 * samples into outbuf at stride aacDecInfo->nChans.
 * Returns 0 on success, negative on error. */
struct _AACDecInfo;
int AAC960Synthesize(struct _AACDecInfo *aacDecInfo, int ch, int chOut,
                     short *outbuf);

#ifdef __cplusplus
}
#endif

#endif /* _AAC960_H */

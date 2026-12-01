/* ***** BEGIN LICENSE BLOCK *****
 *
 * aac960_geom.c - geometry tables and configuration validation for the
 *                 960-sample raw AAC-LC mode.
 *
 * The scalefactor band boundaries below are the 960/120-line counterparts
 * of the ISO 14496-3 tables used by the stock 1024/128 path: the standard
 * boundaries for 22.05/32/44.1/48 kHz are scaled by 960/1024 (=120/128
 * = 15/16) and quantized to multiples of four (every Huffman band width
 * stays a multiple of four so the quad/pair unpackers keep their
 * alignment assumptions).  Long tables end at 960, short tables at 120;
 * the generator in tests/aac960_gen.c emits AU fields against exactly
 * these tables, so every field has a documented source.
 *
 * ***** END LICENSE BLOCK ***** */

#include "coder.h"
#include "aac960.h"

/* Long SFB boundaries for 48 kHz (sampRateIdx 3) and 44.1 kHz (idx 4):
 * derived from the stock 44.1/48 kHz long table (sfBandTabLong offset 90). */
static const int aac960SfbLong4448[] = {
     0,   4,   8,  12,  16,  20,  24,  28,  32,  36,  40,  44,  52,  60,
    68,  76,  84,  88, 100, 112, 124, 136, 152, 164, 184, 204, 224, 248,
   272, 300, 328, 360, 392, 420, 448, 480, 512, 540, 568, 600, 632, 660,
   688, 720, 752, 780, 808, 840, 872, 960
};

/* Long SFB boundaries for 32 kHz (sampRateIdx 5):
 * derived from the stock 32 kHz long table (offset 140). */
static const int aac960SfbLong32[] = {
     0,   4,   8,  12,  16,  20,  24,  28,  32,  36,  40,  44,  52,  60,
    68,  76,  84,  88, 100, 112, 124, 136, 152, 164, 184, 204, 224, 248,
   272, 300, 328, 360, 392, 420, 448, 480, 512, 540, 568, 600, 632, 660,
   688, 720, 752, 780, 808, 840, 872, 900, 928, 960
};

/* Long SFB boundaries for 22.05 kHz (sampRateIdx 7):
 * derived from the stock 22.05/24 kHz long table (offset 192). */
static const int aac960SfbLong22[] = {
     0,   4,   8,  12,  16,  20,  24,  28,  32,  36,  40,  44,  48,  56,
    64,  72,  80,  88,  92, 100, 108, 116, 128, 140, 152, 160, 176, 192,
   208, 224, 244, 268, 288, 316, 340, 372, 404, 440, 476, 516, 564, 612,
   660, 720, 780, 840, 900, 960
};

/* Short SFB boundaries for 32/44.1/48 kHz (idx 3,4,5):
 * derived from the stock 32/44.1/48 short table (sfBandTabShort offset 13). */
static const int aac960SfbShort324448[] = {
     0,   4,   8,  12,  16,  20,  28,  32,  40,  52,  64,  76,  88, 104,
   120
};

/* Short SFB boundaries for 22.05 kHz (idx 7):
 * derived from the stock 22.05/24 kHz short table (offset 28). */
static const int aac960SfbShort22[] = {
     0,   4,   8,  12,  16,  20,  24,  28,  32,  40,  48,  60,  72,  88,
   100, 120
};

static const Aac960Geom aac960GeomTab[NUM_SAMPLE_RATES] = {
    /* idx 0  96000  - unsupported */
    { AAC960_FRAME_SAMPLES, AAC960_SHORT_SAMPLES, AAC960_NUM_SHORT_WIN, 0, 96000, 0, 0, 0, 0, 0, 0 },
    /* idx 1  88200  - unsupported */
    { AAC960_FRAME_SAMPLES, AAC960_SHORT_SAMPLES, AAC960_NUM_SHORT_WIN, 1, 88200, 0, 0, 0, 0, 0, 0 },
    /* idx 2  64000  - unsupported */
    { AAC960_FRAME_SAMPLES, AAC960_SHORT_SAMPLES, AAC960_NUM_SHORT_WIN, 2, 64000, 0, 0, 0, 0, 0, 0 },
    /* idx 3  48000 */
    { AAC960_FRAME_SAMPLES, AAC960_SHORT_SAMPLES, AAC960_NUM_SHORT_WIN, 3, 48000,
      aac960SfbLong4448, (int)(sizeof(aac960SfbLong4448)/sizeof(int)) - 1,
      aac960SfbShort324448, (int)(sizeof(aac960SfbShort324448)/sizeof(int)) - 1,
      40, 14 },
    /* idx 4  44100 */
    { AAC960_FRAME_SAMPLES, AAC960_SHORT_SAMPLES, AAC960_NUM_SHORT_WIN, 4, 44100,
      aac960SfbLong4448, (int)(sizeof(aac960SfbLong4448)/sizeof(int)) - 1,
      aac960SfbShort324448, (int)(sizeof(aac960SfbShort324448)/sizeof(int)) - 1,
      42, 14 },
    /* idx 5  32000 */
    { AAC960_FRAME_SAMPLES, AAC960_SHORT_SAMPLES, AAC960_NUM_SHORT_WIN, 5, 32000,
      aac960SfbLong32, (int)(sizeof(aac960SfbLong32)/sizeof(int)) - 1,
      aac960SfbShort324448, (int)(sizeof(aac960SfbShort324448)/sizeof(int)) - 1,
      44, 14 },
    /* idx 6  24000  - unsupported */
    { AAC960_FRAME_SAMPLES, AAC960_SHORT_SAMPLES, AAC960_NUM_SHORT_WIN, 6, 24000, 0, 0, 0, 0, 0, 0 },
    /* idx 7  22050 */
    { AAC960_FRAME_SAMPLES, AAC960_SHORT_SAMPLES, AAC960_NUM_SHORT_WIN, 7, 22050,
      aac960SfbLong22, (int)(sizeof(aac960SfbLong22)/sizeof(int)) - 1,
      aac960SfbShort22, (int)(sizeof(aac960SfbShort22)/sizeof(int)) - 1,
      40, 15 },
    /* idx 8  16000  - unsupported */
    { AAC960_FRAME_SAMPLES, AAC960_SHORT_SAMPLES, AAC960_NUM_SHORT_WIN, 8, 16000, 0, 0, 0, 0, 0, 0 },
    /* idx 9  12000  - unsupported */
    { AAC960_FRAME_SAMPLES, AAC960_SHORT_SAMPLES, AAC960_NUM_SHORT_WIN, 9, 12000, 0, 0, 0, 0, 0, 0 },
    /* idx 10 11025  - unsupported */
    { AAC960_FRAME_SAMPLES, AAC960_SHORT_SAMPLES, AAC960_NUM_SHORT_WIN, 10, 11025, 0, 0, 0, 0, 0, 0 },
    /* idx 11 8000   - unsupported */
    { AAC960_FRAME_SAMPLES, AAC960_SHORT_SAMPLES, AAC960_NUM_SHORT_WIN, 11, 8000, 0, 0, 0, 0, 0, 0 }
};

const Aac960Geom *AAC960GeomForIdx(int sampRateIdx)
{
    if (sampRateIdx < 0 || sampRateIdx >= NUM_SAMPLE_RATES)
        return 0;
    if (!aac960GeomTab[sampRateIdx].sfbLong)
        return 0;
    return &aac960GeomTab[sampRateIdx];
}

int AAC960RateSupported(int sampRate)
{
    return (sampRate == 22050 || sampRate == 32000 ||
            sampRate == 44100 || sampRate == 48000);
}

int AAC960ConfigValid(int nChans, int sampRate, int profile, int frameSamples)
{
    if (frameSamples == AAC960_FRAME_1024)
        return 1;   /* legacy geometry is always accepted */
    if (frameSamples != AAC960_FRAME_960)
        return 0;
    if (nChans != 1 && nChans != 2)
        return 0;
    if (!AAC960RateSupported(sampRate))
        return 0;
    if (profile != AAC_PROFILE_LC)
        return 0;
    return 1;
}

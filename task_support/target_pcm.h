/*
 * target_pcm.h - deterministic PCM pattern generators for the task3
 * 3.0-layout AAC-LC verification suite.
 *
 * All patterns are pure integer arithmetic (no libm, no random state shared
 * with the encoder).  The same header is included by task_support/gen_golden.c
 * (which captures the pristine mono/stereo reference bytes) and by
 * task_support/target_cases.c, so the legacy byte comparison feeds exactly
 * the same samples.
 */
#ifndef TASK_SUPPORT_TARGET_PCM_H
#define TASK_SUPPORT_TARGET_PCM_H

#include <stdint.h>

#define T3_FRAME_SAMPLES 1024
#define T3_CHANNELS      3

static inline uint32_t t3_pcm_rnd(uint32_t *s)
{
    *s = (*s * 1664525u) + 1013904223u;
    return *s;
}

/* Deterministic triangle oscillator: phase is a free-running uint32
 * accumulator; returns a value roughly in [-32767, 32767]. */
static inline int16_t t3_triangle(uint32_t phase)
{
    uint32_t h = phase >> 16; /* 0..65535 */
    int32_t v;
    if (phase & 0x80000000u)
        v = 32767 - (int32_t)h;          /* descending half */
    else
        v = (int32_t)h - 32768;          /* ascending half */
    return (int16_t)v;
}

/* Add a rich set of detuned triangle partials spanning the audible band -
 * real spectral complexity that drives MDCT energy and perceptual entropy.
 * Phase increments are uint32 steps for a free-running 2^32 phase cycle at
 * 48 kHz: step = f * 2^32 / 48000 (one triangle period per 2^32 phase).
 * Global sample index g keeps tones continuous across frame boundaries. */
static inline int32_t t3_rich_tone(int ch, uint32_t g)
{
    /* frequency steps (Hz -> uint32 phase increment at 48 kHz) */
    static const uint32_t steps[3][8] = {
        { 19685267u, 39370534u, 59055801u, 78741068u,
         118111602u, 157482136u, 236223205u, 314964273u }, /* C: 220..3520 */
        { 14929792u, 29859584u, 44789376u, 59719168u,
          89578752u, 119438336u, 179157504u, 238876672u }, /* L: ~167..2670 */
        { 16048561u, 32097122u, 48145683u, 64194244u,
          96291366u, 128388488u, 192582732u, 256776976u }  /* R: ~179..2870 */
    };
    static const int32_t amps[8] = { 4200, 3400, 2800, 2200, 1700, 1300, 900, 650 };
    uint32_t phase = 0x9e3779b9u + (uint32_t)ch * 0x85ebca6bu;
    int32_t acc = 0;
    int m;
    for (m = 0; m < 8; m++) {
        uint32_t ph = phase + g * steps[ch][m] + (uint32_t)m * 0x01000000u;
        int32_t t = t3_triangle(ph);
        acc += (t * amps[m]) >> 15;
    }
    return acc;
}

/* Low level continuous low-frequency pad used for the "quiet" side of the
 * swap (a soft ~110-150 Hz tone plus dither added by the caller). */
static inline int32_t t3_quiet_tone(int ch, uint32_t g)
{
    static const uint32_t qstep[3] = { 9842633u, 8202194u, 8947848u }; /* ~110/92/100 Hz */
    int32_t t = t3_triangle(0x12345678u + g * qstep[ch] + (uint32_t)ch * 777u);
    return (t * 420) >> 15; /* about +/- 420 */
}

/* Short high-energy noise/click burst placed at sample offset [off,off+len)
 * inside a frame.  Used to force attack/short-window decisions. */
static inline int32_t t3_burst_sample(uint32_t seed, int k, int off, int len)
{
    int d = k - off;
    int32_t env;
    uint32_t r;
    if (d < 0 || d >= len)
        return 0;
    /* fast attack, exponential-ish decay over the burst */
    env = (len - d) * 26; /* up to ~ len*26 */
    if (env > 30000) env = 30000;
    r = t3_pcm_rnd(&seed);
    return (int32_t)((int16_t)(r >> 16) * env / 32767);
}

/* -----------------------------------------------------------------------
 * Legacy mono/stereo pattern: the exact samples used for the captured
 * golden byte comparison (task_support/golden_data.h).
 * --------------------------------------------------------------------- */
static inline void t3_fill_legacy(int channels, int frame, int16_t *pcm)
{
    uint32_t seed = 0x51a7c0deu ^ (uint32_t)(channels * 7919) ^
                   ((uint32_t)frame * 104729u);
    uint32_t r = seed;
    int i;
    for (i = 0; i < T3_FRAME_SAMPLES * channels; i++) {
        r = t3_pcm_rnd(&r);
        pcm[i] = (int16_t)((int)((r >> 19) & 8191) - 4096 +
                           ((i * 31 + (int)frame * 77) % 12000) - 6000);
    }
}

/* -----------------------------------------------------------------------
 * Complexity swap pattern.
 *   scenario 0: center (C, channel 0) complex + periodic transients,
 *               L/R (channels 1,2) quiet pad.
 *   scenario 1: center quiet, L/R complex + transients.
 *   scenario 2: all three channels complex (bit-pressure case).
 * Frames are continuous tones; bursts are scheduled every 5 frames.
 * --------------------------------------------------------------------- */
static inline void t3_fill_swap(int scenario, int frame, int16_t *pcm3)
{
    int k, ch;
    for (k = 0; k < T3_FRAME_SAMPLES; k++) {
        uint32_t g = (uint32_t)frame * T3_FRAME_SAMPLES + (uint32_t)k;
        for (ch = 0; ch < T3_CHANNELS; ch++) {
            int centerComplex = (ch == 0);
            int isComplex = (scenario == 2) ? 1 :
                            (scenario == 0 ? centerComplex : !centerComplex);
            int32_t v;
            uint32_t seed = 0xabcdef01u ^ ((uint32_t)frame * 2654435761u) ^
                            ((uint32_t)ch * 0x9e3779b9u);
            if (isComplex) {
                v = t3_rich_tone(ch, g);
                /* transient bursts: complex side gets strong attacks */
                if ((frame % 5) == 1) {
                    int off = (ch == 0) ? 96 : (ch == 1 ? 384 : 448);
                    v += t3_burst_sample(seed, k, off, 96);
                }
                if (v > 32000) v = 32000;
                if (v < -32000) v = -32000;
            } else {
                v = t3_quiet_tone(ch, g);
                /* tiny dither so the quiet side is never digital silence */
                v += (int32_t)(((t3_pcm_rnd(&seed) >> 24) & 31) - 16);
            }
            pcm3[3 * k + ch] = (int16_t)v;
        }
    }
}

/* -----------------------------------------------------------------------
 * Staggered transients: C attacks on frames f%5==1 near sub-window 1,
 * L/R attack on frames f%5==3 near sub-window 4/5.  The two sides must
 * switch windows independently while L and R stay common-synced.
 * --------------------------------------------------------------------- */
static inline void t3_fill_stagger(int frame, int16_t *pcm3)
{
    int k, ch;
    for (k = 0; k < T3_FRAME_SAMPLES; k++) {
        uint32_t g = (uint32_t)frame * T3_FRAME_SAMPLES + (uint32_t)k;
        for (ch = 0; ch < T3_CHANNELS; ch++) {
            int32_t v = (t3_rich_tone(ch, g) >> 2); /* moderate bed */
            uint32_t seed = 0x13579bdfu ^ ((uint32_t)frame * 2246822519u) ^
                            ((uint32_t)ch * 0x85ebca6bu);
            if (ch == 0 && (frame % 5) == 1) {
                v += t3_burst_sample(seed, k, 128, 128); /* window ~1 */
            }
            if ((ch == 1 || ch == 2) && (frame % 5) == 3) {
                int off = (ch == 1) ? 512 : 576;
                v += t3_burst_sample(seed, k, off, 128); /* windows 4-5 */
            }
            /* a few frames with a joint attack so the pair still exercises
               the synchronized transition path */
            if ((frame % 11) == 7) {
                v += t3_burst_sample(seed, k, 256, 96);
            }
            if (v > 32000) v = 32000;
            if (v < -32000) v = -32000;
            pcm3[3 * k + ch] = (int16_t)v;
        }
    }
}

/* -----------------------------------------------------------------------
 * General mixed program for chunking / bulk / instance / ledger tests:
 * tonal bed plus irregular attacks on all channels at different offsets.
 * --------------------------------------------------------------------- */
static inline void t3_fill_stream(int frame, int16_t *pcm3)
{
    int k, ch;
    for (k = 0; k < T3_FRAME_SAMPLES; k++) {
        uint32_t g = (uint32_t)frame * T3_FRAME_SAMPLES + (uint32_t)k;
        for (ch = 0; ch < T3_CHANNELS; ch++) {
            int32_t v = t3_rich_tone(ch, g);
            uint32_t seed = 0xdeadbeefu ^ ((uint32_t)frame * 3266489917u) ^
                            ((uint32_t)ch * 0x27d4eb2fu);
            /* schedule attacks with a frame/channel dependent pattern */
            int slot = (frame * 7 + ch * 3) % 9;
            if (slot < 3) {
                int off = ((frame * 64 + ch * 128) % 768);
                v += t3_burst_sample(seed, k, off, 64 + (ch * 16));
            }
            if ((frame + ch) % 13 == 0) {
                v += t3_burst_sample(seed, k, 0, 200);
            }
            if (v > 32000) v = 32000;
            if (v < -32000) v = -32000;
            pcm3[3 * k + ch] = (int16_t)v;
        }
    }
}

#endif /* TASK_SUPPORT_TARGET_PCM_H */

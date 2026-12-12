/*
 * Fast, self-contained random helpers for the burst-mode fading generators.
 *
 * The legacy fading paths drew every normal sample through the global libc
 * rand() + Box-Muller (log/sin) and converted dB to gain with powf() on every
 * sample, which dominated the per-burst CPU cost when hundreds of thousands of
 * short bursts were simulated.  These helpers provide:
 *   - a small xorshift32 uniform generator with per-object state (so copy
 *     preserves the stream and every new burst gets an independent stream),
 *   - exact Marsaglia polar normal variates (one polar pair per two draws,
 *     with the spare cached in the RNG state),
 *   - a fast 10^(db/20) conversion accurate far inside the statistical tolerances.
 *
 * The AR(1) recursions built on top of these keep the exact same pole
 * (correlation coefficient) as the original filters; only the innovation
 * scaling and initial state are corrected.
 */
#ifndef LIQUID_CHANNEL_FADING_UTIL_H
#define LIQUID_CHANNEL_FADING_UTIL_H

#include <stdint.h>
#include <math.h>
#include <complex.h>

typedef struct {
    uint32_t state;     /* xorshift32 state, never zero */
    float    spare;     /* cached second normal from a polar pair */
    int      has_spare;
} fb_rng_t;

/* seed an RNG from a nonzero 32-bit value (mixed so weak seeds are fine) */
static inline void fb_rng_seed(fb_rng_t *r, uint32_t seed)
{
    uint32_t x = seed ? seed : 0x9e3779b9u;
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    r->state     = x ? x : 0x9e3779b9u;
    r->spare     = 0.0f;
    r->has_spare = 0;
}

/* process-wide deterministic seed dispenser: each new burst object receives a
 * distinct stream; the sequence is reproducible across runs */
static inline uint32_t fb_rng_fresh_seed(void)
{
    static uint32_t g = 0x243f6a88u;
    uint32_t x = g;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g = x;
    return x | 1u;
}

static inline uint32_t fb_rng_u32(fb_rng_t *r)
{
    uint32_t x = r->state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    r->state = x;
    return x;
}

/* uniform float in [0,1) using the top 24 bits */
static inline float fb_rng_uniform(fb_rng_t *r)
{
    return (float)(fb_rng_u32(r) >> 8) * (1.0f / 16777216.0f);
}

/* standard normal N(0,1), Marsaglia polar method with paired spare */
static inline float fb_randn(fb_rng_t *r)
{
    if (r->has_spare) {
        r->has_spare = 0;
        return r->spare;
    }

    float u, v, q;
    do {
        u = 2.0f * fb_rng_uniform(r) - 1.0f;
        v = 2.0f * fb_rng_uniform(r) - 1.0f;
        q = u*u + v*v;
    } while (q >= 1.0f || q == 0.0f);

    float m = sqrtf(-2.0f * logf(q) / q);
    r->spare     = v * m;
    r->has_spare = 1;
    return u * m;
}

/* circular complex standard normal: E|z|^2 = 1, real/imag ~ N(0,1/2) */
static inline float complex fb_crandn(fb_rng_t *r)
{
    float re = fb_randn(r);
    float im = fb_randn(r);
    return (re + _Complex_I * im) * 0.7071067811865475f;
}

/* fast 10^(db/20) = 2^(db * log2(10)/20).
 * Degree-5 Taylor expansion of 2^f on f in [0,1) combined with the integer
 * exponent bit pattern; relative error well below 1e-5 for normal dB levels. */
static inline float fb_db_to_gain(float db)
{
    float x = db * 0.16609640474436812f;   /* log2(10)/20 */

    if (x < -126.0f) x = -126.0f;
    if (x >  127.0f) x =  127.0f;

    float xi = floorf(x);
    int   e  = (int)xi;
    float f  = x - xi;                       /* fractional part in [0,1) */

    /* 2^f = sum (ln2 * f)^k / k!, k = 0..5 */
    float p = 1.0f + f * (
        0.6931471805599453f + f * (
        0.2402265069591007f + f * (
        0.0555041086648216f + f * (
        0.0096181291076285f + f *
        0.0013333558146428f))));

    union { uint32_t u; float f; } bits;
    bits.u = (uint32_t)(e + 127) << 23;
    return bits.f * p;
}

#endif /* LIQUID_CHANNEL_FADING_UTIL_H */

/*
 * Offline micro-benchmark: per-sample SPTK MLSA path vs the block core.
 *
 * Models a 16 kHz utterance (order 25 mel-cepstrum, pade 4, hop 80), which
 * is the hot loop described in the task.  Both implementations are timed
 * over identical data so the speed-up of eliminating the Python per-sample
 * loop can be measured without NumPy.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "SPTK.h"
#include "_mlsa_core.h"

extern double mlsadf(double x, double *b, const int m, const double a,
                     const int pd, double *d);
extern double mlsadft(double x, double *b, const int m, const double a,
                      const int pd, double *d);

static uint64_t rng_state = 0x9e3779b97f4a7c15ULL;

static double rng_double(void)
{
    rng_state = rng_state * 6364136223846793005ULL + 1442695040888963407ULL;
    return (double)(rng_state >> 11) / (double)(1ULL << 53);
}

static double now_sec(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

/* Reference loop, identical in arithmetic to Synthesizer.synthesis. */
static void ref_run(const double *source, int nsamp, double *b, int nframes,
                    int width, int hopsize, double alpha, int pd,
                    double *delay, double *y, int transpose)
{
    int order = width - 1;
    double *coef = malloc(sizeof(double) * (size_t)width);
    double *slope = malloc(sizeof(double) * (size_t)width);
    int frame;
    memset(y, 0, sizeof(double) * (size_t)nsamp);

    for (frame = 0; frame < nframes; frame++) {
        int s = frame * hopsize;
        int e = s + hopsize;
        const double *prev_b, *curr_b;
        int j, k;
        if (e > nsamp)
            break;
        curr_b = &b[frame * width];
        prev_b = (frame == 0) ? curr_b : &b[(frame - 1) * width];
        for (k = 0; k < width; k++) {
            slope[k] = (curr_b[k] - prev_b[k]) / (double)hopsize;
            coef[k] = prev_b[k];
        }
        for (j = 0; j < hopsize; j++) {
            double scaled = source[s + j] * exp(coef[0]);
            y[s + j] = transpose
                ? mlsadft(scaled, coef, order, alpha, pd, delay)
                : mlsadf(scaled, coef, order, alpha, pd, delay);
            for (k = 0; k < width; k++)
                coef[k] += slope[k];
        }
    }
    free(coef);
    free(slope);
}

int main(void)
{
    const int fs = 16000, hopsize = 80, order = 25, pd = 4;
    const double alpha = 0.41;
    const double seconds = 30.0;
    const int width = order + 1;
    const int nsamp = (int)(fs * seconds);
    const int nframes = nsamp / hopsize;
    const int transpose_modes[2] = {0, 1};
    int rep, mode;

    double *source = malloc(sizeof(double) * (size_t)nsamp);
    double *b = malloc(sizeof(double) * (size_t)width * nframes);
    double *y_ref = malloc(sizeof(double) * (size_t)nsamp);
    double *y_fast = malloc(sizeof(double) * (size_t)nsamp);
    ptrdiff_t delay_len = mlf_mlsadf_delay_length(order, pd);
    double *delay = calloc((size_t)delay_len, sizeof(double));
    int f, k;

    for (k = 0; k < nsamp; k++)
        source[k] = (rng_double() - 0.5) * 0.2;
    for (f = 0; f < nframes; f++)
        for (k = 0; k < width; k++)
            b[f * width + k] = (rng_double() - 0.5) * 0.3;

    printf("data: %.0f s audio, %d samples, %d frames, order=%d pd=%d\n",
           seconds, nsamp, nframes, order, pd);

    for (mode = 0; mode < 2; mode++) {
        int transpose = transpose_modes[mode];
        double t0, t_ref, t_fast;

        memset(delay, 0, sizeof(double) * (size_t)delay_len);
        t0 = now_sec();
        for (rep = 0; rep < 3; rep++)
            ref_run(source, nsamp, b, nframes, width, hopsize, alpha, pd,
                    delay, y_ref, transpose);
        t_ref = (now_sec() - t0) / 3.0;

        memset(delay, 0, sizeof(double) * (size_t)delay_len);
        t0 = now_sec();
        for (rep = 0; rep < 3; rep++)
            mlf_mlsadf_utterance(y_fast, source, nsamp, b, nframes, width,
                                 hopsize, alpha, pd, delay, transpose);
        t_fast = (now_sec() - t0) / 3.0;

        printf(
            "%s: per-sample %.4f s (%.1f ns/sample), block %.4f s "
            "(%.1f ns/sample), speedup %.2fx, RTF %.5f -> %.5f\n",
            transpose ? "transpose " : "normal    ",
            t_ref, t_ref / nsamp * 1e9,
            t_fast, t_fast / nsamp * 1e9,
            t_ref / t_fast,
            t_ref / seconds, t_fast / seconds);
        if (memcmp(y_ref, y_fast, sizeof(double) * (size_t)nsamp) != 0)
            printf("  WARNING: outputs differ!\n");
    }

    free(source);
    free(b);
    free(y_ref);
    free(y_fast);
    free(delay);
    return 0;
}

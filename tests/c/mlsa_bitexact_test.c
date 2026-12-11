/*
 * Offline bit-exactness harness: compares the fast MLSA core against the
 * unmodified SPTK C sources (mc2b, excite, mlsadf/mlsadft) using the exact
 * per-sample interpolation loop that Synthesizer.synthesis_one_frame runs.
 *
 * No Python/NumPy is needed to build and run this.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "SPTK.h"
#include "_mlsa_core.h"

/* SPTK reference entry points. */
extern void mc2b(double *mc, double *b, int m, const double a);
extern double mlsadf(double x, double *b, const int m, const double a,
                     const int pd, double *d);
extern double mlsadft(double x, double *b, const int m, const double a,
                      const int pd, double *d);
extern void excite(double *pitch, int n, double *out, int fprd, int iprd,
                   Boolean gauss, int seed_i);

static uint64_t rng_state = 0x123456789abcdefULL;

static double rng_double(void)
{
    rng_state = rng_state * 6364136223846793005ULL + 1442695040888963407ULL;
    return (double)(rng_state >> 11) / (double)(1ULL << 53);
}

/* Roughly normal-ish noise without extra dependencies. */
static double rng_normalish(void)
{
    return (rng_double() + rng_double() + rng_double() + rng_double()
            - 2.0) * 1.5;
}

static int failures = 0;

static void check(int cond, const char *msg)
{
    if (!cond) {
        printf("FAIL: %s\n", msg);
        failures++;
    }
}

static void fill_pitch(double *pitch, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        double r = rng_double();
        if (r < 0.3)
            pitch[i] = 0.0;                 /* unvoiced */
        else
            pitch[i] = 40.0 + 80.0 * rng_double();
    }
}

/* Reference per-sample synthesis, mirroring pysptk Synthesizer. */
static void ref_synthesis(const double *source, int nsamp,
                          const double *b, int nframes, int width,
                          int hopsize, double alpha, int pd, double *delay,
                          int transpose, double *y)
{
    int order = width - 1;
    int frame;
    memset(y, 0, sizeof(double) * (size_t)nsamp);

    for (frame = 0; frame < nframes; frame++) {
        int s = frame * hopsize;
        int e = s + hopsize;
        const double *prev_b, *curr_b;
        double slope[64], coef[64];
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
}

/* Fast block synthesis, same frame bookkeeping as Synthesizer.synthesis. */
static void fast_synthesis(const double *source, int nsamp,
                           const double *b, int nframes, int width,
                           int hopsize, double alpha, int pd, double *delay,
                           int transpose, double *y)
{
    double *coef = malloc(sizeof(double) * (size_t)width);
    double *slope = malloc(sizeof(double) * (size_t)width);
    int frame;
    memset(y, 0, sizeof(double) * (size_t)nsamp);

    for (frame = 0; frame < nframes; frame++) {
        int s = frame * hopsize;
        int e = s + hopsize;
        const double *prev_b, *curr_b;
        if (e > nsamp)
            break;
        curr_b = &b[frame * width];
        prev_b = (frame == 0) ? curr_b : &b[(frame - 1) * width];
        mlf_mlsadf_frame(&y[s], &source[s], hopsize, prev_b, curr_b,
                         width - 1, alpha, pd, delay, transpose, coef,
                         slope);
    }
    free(coef);
    free(slope);
}

static void test_mc2b(int order, double alpha)
{
    int width = order + 1;
    double *mc = malloc(sizeof(double) * (size_t)width);
    double *ref_b = malloc(sizeof(double) * (size_t)width);
    double *fast_b = malloc(sizeof(double) * (size_t)width);
    int k;

    for (k = 0; k < width; k++)
        mc[k] = rng_normalish() * 0.3;

    mc2b(mc, ref_b, order, alpha);
    memcpy(fast_b, mc, sizeof(double) * (size_t)width);
    mlf_mc2b_inplace(fast_b, width, 1, alpha);

    check(memcmp(ref_b, fast_b, sizeof(double) * (size_t)width) == 0,
          "mc2b bit-exact mismatch");

    free(mc);
    free(ref_b);
    free(fast_b);
}

static void test_excite(int gauss, int seed)
{
    int nframes = 37, hopsize = 80, nsamp = hopsize * (nframes - 1);
    double *pitch = malloc(sizeof(double) * (size_t)nframes);
    double *ref_out = malloc(sizeof(double) * (size_t)nsamp);
    double *fast_out = malloc(sizeof(double) * (size_t)nsamp);
    pid_t pid_ref, pid_fast;
    int status_ref = 0, status_fast = 0;
    const char *tmpdir = getenv("TMPDIR");
    char path_ref[256], path_fast[256];
    int fd_ref, fd_fast;
    FILE *fp;

    if (tmpdir == NULL)
        tmpdir = "/tmp/";
    snprintf(path_ref, sizeof(path_ref), "%s/mlsa_excite_ref_XXXXXX",
             tmpdir);
    snprintf(path_fast, sizeof(path_fast), "%s/mlsa_excite_fast_XXXXXX",
             tmpdir);

    /*
     * Create the temp files in the parent so both processes agree on the
     * final paths (mkstemp rewrites the XXXXXX part in place).
     */
    fd_ref = mkstemp(path_ref);
    fd_fast = mkstemp(path_fast);
    check(fd_ref >= 0 && fd_fast >= 0, "could not create excite temp files");
    if (fd_ref < 0 || fd_fast < 0) {
        free(pitch);
        free(ref_out);
        free(fast_out);
        return;
    }
    close(fd_ref);
    close(fd_fast);

    fill_pitch(pitch, nframes);

    /*
     * mseq()/nrandom() keep process-global static state, exactly as in the
     * real library.  Fork so the SPTK reference and the fast implementation
     * each start from the same RNG state and run in isolated address spaces.
     */
    pid_ref = fork();
    if (pid_ref == 0) {
        excite(pitch, nframes, ref_out, hopsize, 1, gauss ? TR : FA, seed);
        fp = fopen(path_ref, "wb");
        if (fp == NULL)
            _exit(2);
        fwrite(ref_out, sizeof(double), (size_t)nsamp, fp);
        fclose(fp);
        _exit(0);
    }
    while (waitpid(pid_ref, &status_ref, 0) < 0) {
        /* retry on EINTR */
    }

    pid_fast = fork();
    if (pid_fast == 0) {
        mlf_excite_block(pitch, nframes, fast_out, hopsize, 1, gauss, seed);
        fp = fopen(path_fast, "wb");
        if (fp == NULL)
            _exit(2);
        fwrite(fast_out, sizeof(double), (size_t)nsamp, fp);
        fclose(fp);
        _exit(0);
    }
    while (waitpid(pid_fast, &status_fast, 0) < 0) {
        /* retry on EINTR */
    }

    check(WIFEXITED(status_ref) && WEXITSTATUS(status_ref) == 0,
          "reference excite child failed");
    check(WIFEXITED(status_fast) && WEXITSTATUS(status_fast) == 0,
          "fast excite child failed");

    fp = fopen(path_ref, "rb");
    if (fp != NULL) {
        if (fread(ref_out, sizeof(double), (size_t)nsamp, fp)
            != (size_t)nsamp)
            check(0, "could not read reference excite output");
        fclose(fp);
    } else {
        check(0, "could not open reference excite output");
    }
    fp = fopen(path_fast, "rb");
    if (fp != NULL) {
        if (fread(fast_out, sizeof(double), (size_t)nsamp, fp)
            != (size_t)nsamp)
            check(0, "could not read fast excite output");
        fclose(fp);
    } else {
        check(0, "could not open fast excite output");
    }

    check(memcmp(ref_out, fast_out, sizeof(double) * (size_t)nsamp) == 0,
          "excite bit-exact mismatch");

    remove(path_ref);
    remove(path_fast);
    free(pitch);
    free(ref_out);
    free(fast_out);
}

static void test_filter(int order, int pd, double alpha, int transpose)
{
    int width = order + 1;
    int hopsize = 80;
    int nframes = 30;
    int nsamp = hopsize * nframes;
    double *mc = malloc(sizeof(double) * (size_t)width * nframes);
    double *b = malloc(sizeof(double) * (size_t)width * nframes);
    double *pitch = malloc(sizeof(double) * (size_t)(nframes + 1));
    double *source = malloc(sizeof(double) * (size_t)nsamp);
    double *ref_y = malloc(sizeof(double) * (size_t)nsamp);
    double *fast_y = malloc(sizeof(double) * (size_t)nsamp);
    ptrdiff_t delay_len = mlf_mlsadf_delay_length(order, pd);
    double *ref_delay = calloc((size_t)delay_len, sizeof(double));
    double *fast_delay = calloc((size_t)delay_len, sizeof(double));
    int f, k;

    for (f = 0; f < nframes; f++)
        for (k = 0; k < width; k++)
            mc[f * width + k] = rng_normalish() * 0.3;

    /* Reference mc2b frame by frame, exactly like pysptk.mc2b. */
    for (f = 0; f < nframes; f++)
        mc2b(&mc[f * width], &b[f * width], order, alpha);

    fill_pitch(pitch, nframes + 1);
    excite(pitch, nframes + 1, source, hopsize, 1, FA, 1);

    ref_synthesis(source, nsamp, b, nframes, width, hopsize, alpha, pd,
                  ref_delay, transpose, ref_y);
    fast_synthesis(source, nsamp, b, nframes, width, hopsize, alpha, pd,
                   fast_delay, transpose, fast_y);

    check(memcmp(ref_y, fast_y, sizeof(double) * (size_t)nsamp) == 0,
          "mlsa output bit-exact mismatch");
    check(memcmp(ref_delay, fast_delay,
                 sizeof(double) * (size_t)delay_len) == 0,
          "mlsa delay state bit-exact mismatch");

    /* The one-call utterance entry point must match the frame loop. */
    {
        double *utt_y = malloc(sizeof(double) * (size_t)nsamp);
        double *utt_delay = calloc((size_t)delay_len, sizeof(double));
        memset(utt_y, 0x55, sizeof(double) * (size_t)nsamp);
        mlf_mlsadf_utterance(utt_y, source, nsamp, b, nframes, width,
                             hopsize, alpha, pd, utt_delay, transpose);
        check(memcmp(ref_y, utt_y,
                     sizeof(double) * (size_t)nsamp) == 0,
              "mlsa utterance output mismatch");
        check(memcmp(ref_delay, utt_delay,
                     sizeof(double) * (size_t)delay_len) == 0,
              "mlsa utterance delay mismatch");
        free(utt_y);
        free(utt_delay);
    }

    /* State continuation: filter the same stream in two segments. */
    {
        int split = 11;
        double *ref_y2 = malloc(sizeof(double) * (size_t)nsamp);
        double *fast_y2 = malloc(sizeof(double) * (size_t)nsamp);
        double *rd = calloc((size_t)delay_len, sizeof(double));
        double *fd = calloc((size_t)delay_len, sizeof(double));
        memset(ref_y2, 0, sizeof(double) * (size_t)nsamp);
        memset(fast_y2, 0, sizeof(double) * (size_t)nsamp);

        ref_synthesis(source, split * hopsize, b, split, width, hopsize,
                      alpha, pd, rd, transpose, ref_y2);
        fast_synthesis(source, split * hopsize, b, split, width, hopsize,
                       alpha, pd, fd, transpose, fast_y2);

        /* Second segment keeps using the same filter object/state. */
        ref_synthesis(source + split * hopsize,
                      nsamp - split * hopsize,
                      b + split * width, nframes - split, width, hopsize,
                      alpha, pd, rd, transpose,
                      ref_y2 + split * hopsize);
        fast_synthesis(source + split * hopsize,
                       nsamp - split * hopsize,
                       b + split * width, nframes - split, width, hopsize,
                       alpha, pd, fd, transpose,
                       fast_y2 + split * hopsize);

        check(memcmp(ref_y2, fast_y2,
                     sizeof(double) * (size_t)nsamp) == 0,
              "mlsa segmented output mismatch");
        check(memcmp(rd, fd, sizeof(double) * (size_t)delay_len) == 0,
              "mlsa segmented delay mismatch");

        free(ref_y2);
        free(fast_y2);
        free(rd);
        free(fd);
    }

    free(mc);
    free(b);
    free(pitch);
    free(source);
    free(ref_y);
    free(fast_y);
    free(ref_delay);
    free(fast_delay);
}

int main(void)
{
    int order, pd, transpose, gauss, seed;
    double alphas[] = {0.0, 0.35, 0.41, 0.5};
    size_t ai;

    for (order = 5; order <= 30; order += 5)
        for (ai = 0; ai < sizeof(alphas) / sizeof(alphas[0]); ai++)
            test_mc2b(order, alphas[ai]);

    for (gauss = 0; gauss <= 1; gauss++)
        for (seed = 1; seed <= 3; seed++)
            test_excite(gauss, seed);

    for (order = 5; order <= 30; order += 5)
        for (pd = 4; pd <= 7; pd++)
            for (transpose = 0; transpose <= 1; transpose++)
                test_filter(order, pd, 0.41, transpose);

    if (failures == 0)
        printf("ALL BIT-EXACT CHECKS PASSED\n");
    else
        printf("%d CHECK(S) FAILED\n", failures);
    return failures ? 1 : 0;
}

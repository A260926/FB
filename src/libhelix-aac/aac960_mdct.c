/* ***** BEGIN LICENSE BLOCK *****
 *
 * aac960_mdct.c - fixed-point fast inverse transform and window/overlap
 *                 synthesis for the 960-sample raw AAC-LC geometry.
 *
 * Transform
 * ---------
 * The 960/120-point DCT-IV is evaluated with a decomposed mixed-radix
 * (2/3/5) complex FFT of length 2N, using the standard DCT-IV -> FFT
 * mapping (pre-twiddle, zero-padded 2N FFT, half-bin gather, post-
 * twiddle).  All butterfly/twiddle arithmetic is integer (Q31 roots
 * generated once with double at init and then quantized); no quadratic
 * direct cosine summation exists in this production path.  The test
 * reference (tests/aac960_ref.c) intentionally uses a direct O(N^2)
 * double cosine sum instead.
 *
 * Synthesis
 * ---------
 * The four window-sequence overlap-add topologies are geometry-
 * parameterized versions of the proven Helix sbrimdct.c/imdct.c
 * routines (long-long, long-start, eight-short, long-stop), scaled from
 * the 1024/128 grid to 960/120 (split K=(N-S)/2 = 420, short half
 * S/2 = 60, short-block stride S = 120).  Per-channel overlap history
 * lives in psi->overlap[chOut] and the previous window shape in
 * psi->prevWinShape[chOut], exactly like the stock path, so the
 * long->start->short->stop->long tail hand-off is preserved per channel.
 *
 * ***** END LICENSE BLOCK ***** */

#include "coder.h"
#include "assembly.h"
#include "aac960.h"

#include <stdlib.h>
#include <math.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define AAC960_Q31_ONE      2147483648.0
#define AAC960_OUT_SHIFT    3       /* final rounding shift to 16-bit PCM */

/* ----------------------------- window tables ---------------------------- */

static int aac960WinSinLong[AAC960_FRAME_SAMPLES];
static int aac960WinKbdLong[AAC960_FRAME_SAMPLES];
static int aac960WinSinShort[AAC960_SHORT_SAMPLES];
static int aac960WinKbdShort[AAC960_SHORT_SAMPLES];
static int aac960TablesReady;

static int aac960Q31(double x)
{
    long long v = (long long)llround(x * AAC960_Q31_ONE);
    if (v > 0x7fffffff) v = 0x7fffffff;
    if (v < -0x80000000LL) v = -0x80000000LL;
    return (int)v;
}

/* modified Bessel I0, same series as the Helix trigtabs generator */
static double aac960I0(double x)
{
    double x2 = x / 2.0, i0 = 0.0, iLast, xPow = 1.0, kFact = 1.0;
    int k = 0;
    do {
        iLast = i0;
        double iTmp = xPow / kFact;
        i0 += iTmp * iTmp;
        ++k;
        kFact *= k;
        xPow *= x2;
    } while (fabs(i0 - iLast) > 1e-12);
    return i0;
}

static double aac960KbdWeight(int nRef, int n, double alpha)
{
    double i0Base = aac960I0(M_PI * alpha);
    double nTemp = (n - nRef / 4.0) / (nRef / 4.0);
    double i0Curr = aac960I0(M_PI * alpha * sqrt(1.0 - nTemp * nTemp));
    return i0Curr / i0Base;
}

/* Fill the pair-ordered Q31 window table used by the overlap loops.
 * Pair i holds (left ascending weight, mirrored near-center weight),
 * matching the access order of the Helix window routines:
 *   w[2i]   = W((i+0.5) * pi / (2N))
 *   w[2i+1] = W((N-1-i+0.5) * pi / (2N))
 */
static void aac960BuildSinPairs(int *w, int N)
{
    int i;
    for (i = 0; i < N / 2; i++) {
        double a0 = (i + 0.5) * M_PI / (2.0 * N);
        double a1 = (N - 1 - i + 0.5) * M_PI / (2.0 * N);
        w[2 * i]     = aac960Q31(sin(a0));
        w[2 * i + 1] = aac960Q31(sin(a1));
    }
}

static void aac960BuildKbdPairs(int *w, int N, double alpha)
{
    int nRef = 2 * N, n, i;
    double wBase = 0.0, wCurr = 0.0;
    double *ref = (double *)malloc((size_t)(N) * sizeof(double));
    if (!ref) return;
    for (n = 0; n <= nRef / 2; n++)
        wBase += aac960KbdWeight(nRef, n, alpha);
    for (n = 0; n < nRef / 2; n++) {
        wCurr += aac960KbdWeight(nRef, n, alpha);
        ref[n] = sqrt(wCurr / wBase);
    }
    for (i = 0; i < N / 2; i++) {
        w[2 * i]     = aac960Q31(ref[i]);
        w[2 * i + 1] = aac960Q31(ref[N - 1 - i]);
    }
    free(ref);
}

void AAC960TablesInit(void)
{
    if (aac960TablesReady)
        return;
    aac960BuildSinPairs(aac960WinSinLong, AAC960_FRAME_SAMPLES);
    aac960BuildKbdPairs(aac960WinKbdLong, AAC960_FRAME_SAMPLES, 4.0);
    aac960BuildSinPairs(aac960WinSinShort, AAC960_SHORT_SAMPLES);
    /* Helix uses alpha=6 for the 128-point short KBD window; the 120-line
     * 960 geometry keeps the same short-window convention. */
    aac960BuildKbdPairs(aac960WinKbdShort, AAC960_SHORT_SAMPLES, 6.0);
    aac960TablesReady = 1;
}

/* ----------------------- mixed-radix fixed-point FFT --------------------- */

typedef struct { int64_t re, im; } Cx64;

/* Q31 twiddle root cache (only the handful of composite lengths used) */
#define AAC960_ROOT_CACHE 16
static struct { int n; int *re; int *im; } aac960RootCache[AAC960_ROOT_CACHE];

static const int *aac960RootRe(int n)
{
    int i, slot = -1;
    for (i = 0; i < AAC960_ROOT_CACHE; i++) {
        if (aac960RootCache[i].n == n) return aac960RootCache[i].re;
        if (aac960RootCache[i].n == 0 && slot < 0) slot = i;
    }
    if (slot < 0) slot = 0;
    if (!aac960RootCache[slot].re) {
        aac960RootCache[slot].re = (int *)malloc((size_t)n * sizeof(int));
        aac960RootCache[slot].im = (int *)malloc((size_t)n * sizeof(int));
    }
    aac960RootCache[slot].n = n;
    for (i = 0; i < n; i++) {
        double ang = -2.0 * M_PI * i / n;   /* forward FFT: W_n^i = e^{-i2pi i/n} */
        aac960RootCache[slot].re[i] = aac960Q31(cos(ang));
        aac960RootCache[slot].im[i] = aac960Q31(sin(ang));
    }
    return aac960RootCache[slot].re;
}

static const int *aac960RootIm(int n)
{
    int i;
    for (i = 0; i < AAC960_ROOT_CACHE; i++)
        if (aac960RootCache[i].n == n) return aac960RootCache[i].im;
    return 0;
}

/* Multiply a plain-domain integer sample by a Q31 root, keep Q-domain. */
static int64_t aac960QMul(int64_t x, int wq)
{
    return (int64_t)(((__int128)x * (__int128)wq + ((__int128)1 << 30)) >> 31);
}

/* Recursive Cooley-Tukey mixed-radix FFT (radix 2/3/5), forward sign.
 * a has n contiguous complex samples in the plain integer domain. */
static void aac960FftRec(Cx64 *a, int n)
{
    int rad, m, r, kb, ka, i;
    const int *wr, *wi;
    Cx64 *out;

    if (n == 1)
        return;
    if (n % 2 == 0) rad = 2;
    else if (n % 3 == 0) rad = 3;
    else if (n % 5 == 0) rad = 5;
    else {
        /* all geometry lengths factor into 2/3/5; never reached */
        return;
    }
    m = n / rad;

    /* transform each residue class a[r + j*rad], j = 0..m-1 */
    for (r = 0; r < rad; r++) {
        Cx64 *sub = (Cx64 *)malloc((size_t)m * sizeof(Cx64));
        if (!sub) return;
        for (i = 0; i < m; i++) sub[i] = a[r + i * rad];
        aac960FftRec(sub, m);
        for (i = 0; i < m; i++) a[r + i * rad] = sub[i];
        free(sub);
    }

    wr = aac960RootRe(n);
    wi = aac960RootIm(n);
    out = (Cx64 *)malloc((size_t)n * sizeof(Cx64));
    if (!out) return;

    /* X[kb + m*ka] = sum_r Y_r[kb] * W_n^(r*kb + m*r*ka) */
    for (kb = 0; kb < m; kb++) {
        for (ka = 0; ka < rad; ka++) {
            int64_t re = 0, im = 0;
            for (r = 0; r < rad; r++) {
                Cx64 y = a[r + kb * rad];
                int jidx = (r * kb + m * r * ka) % n;
                int twr = wr[jidx], twi = wi[jidx];
                int64_t tr = aac960QMul(y.re, twr) - aac960QMul(y.im, twi);
                int64_t ti = aac960QMul(y.re, twi) + aac960QMul(y.im, twr);
                re += tr;
                im += ti;
            }
            out[kb + m * ka].re = re;
            out[kb + m * ka].im = im;
        }
    }
    memcpy(a, out, (size_t)n * sizeof(Cx64));
    free(out);
}

/* Fast DCT-IV of length N (N = 960 long or 120 short), in place on coef.
 * Output z[k] = round( DCTIV(c)[k] / N ), i.e. the normalized DCT-IV in
 * the same integer domain as the dequantized input c. */
void AAC960DCT4(int isShort, int *coef, int gb)
{
    int N = isShort ? AAC960_SHORT_SAMPLES : AAC960_FRAME_SAMPLES;
    int M = 2 * N, k, n;
    Cx64 *f;
    int pRe, pIm, qRe, qIm;
    (void)gb;

    AAC960TablesInit();
    f = (Cx64 *)calloc((size_t)M, sizeof(Cx64));
    if (!f)
        return;

    /* Pre-twiddle p_n = exp(+i*pi*n/(2N)); the DCT-IV angle expands as
     *   pi(2n+1)(2k+1)/(4N) = pi*n*k/N + pi*n/(2N)
     *                        + pi*k/(2N) + pi/(4N)
     * The coupling is supplied by the 2N FFT gather, the n-dependent
     * factor by this pre-twiddle, and the k-dependent factor plus the
     * constant pi/(4N) by the post-twiddle below (the constant must be
     * counted exactly once).  Zero-pad to length 2N for the half-bin
     * gather. */
    for (n = 0; n < N; n++) {
        double th = M_PI * (double)n / (2.0 * N);
        pRe = aac960Q31(cos(th));
        pIm = aac960Q31(sin(th));
        f[n].re = aac960QMul((int64_t)coef[n], pRe);
        f[n].im = aac960QMul((int64_t)coef[n], pIm);
    }

    aac960FftRec(f, M);

    /* gather S[k] = F[(-k) mod 2N] and apply post-twiddle
     * q_k = exp(+i*pi*(2k+1)/(4N)); Re(q_k * S[k]) = DCTIV(c)[k]. */
    for (k = 0; k < N; k++) {
        int ridx = (k == 0) ? 0 : (M - k);
        double ph = M_PI * (2.0 * k + 1.0) / (4.0 * N);
        int64_t sr = f[ridx].re, si = f[ridx].im;
        int64_t yr, yi;
        int64_t y;
        int32_t z;
        qRe = aac960Q31(cos(ph));
        qIm = aac960Q31(sin(ph));
        yr = aac960QMul(sr, qRe) - aac960QMul(si, qIm);
        yi = aac960QMul(sr, qIm) + aac960QMul(si, qRe);
        (void)yi;
        /* normalize by N with rounding */
        y = yr;
        if (y >= 0)
            z = (int32_t)((y + N / 2) / N);
        else
            z = (int32_t)((y - N / 2) / N);
        if (z > 0x7fffffff) z = 0x7fffffff;
        if (z < -0x80000000LL) z = (int32_t)-0x80000000LL;
        coef[k] = z;
    }
    free(f);
}

/* ----------------------- window / overlap synthesis ---------------------- */

static inline int aac960ClipPcm(int s)
{
    int v = (s + (1 << (AAC960_OUT_SHIFT - 1))) >> AAC960_OUT_SHIFT;
    return CLIPTOSHORT(v);
}

/* Q31 window weight times a plain-domain sample (full-scale product) */
static inline int aac960W(int wq, int x)
{
    return (int)(((__int128)wq * (__int128)x + ((__int128)1 << 30)) >> 31);
}

static const int *aac960LongWin(int shape)
{
    return shape == 1 ? aac960WinKbdLong : aac960WinSinLong;
}
static const int *aac960ShortWin(int shape)
{
    return shape == 1 ? aac960WinKbdShort : aac960WinSinShort;
}

/* winSequence 0 (ONLY_LONG): long-long overlap-add, N=960.
 * Pointer arithmetic follows DecWindowOverlapNoClip (sbrimdct.c). */
static void aac960WinLongLong(int *buf0, int *over0, int *out0,
                              int winTypeCurr, int winTypePrev)
{
    const int *wndPrev = aac960LongWin(winTypePrev);
    const int *wndCurr = aac960LongWin(winTypeCurr);
    int N = AAC960_FRAME_SAMPLES;
    int *buf1, *out1, *over1;
    int j;

    buf0 += (N >> 1);
    buf1  = buf0 - 1;
    out1  = out0 + N - 1;
    over1 = over0 + N - 1;

    if (winTypeCurr == winTypePrev) {
        for (j = 0; over0 < over1; j++) {
            int w0 = wndPrev[2 * j], w1 = wndPrev[2 * j + 1];
            int in = *buf0++;
            int f0 = aac960W(w0, in), f1 = aac960W(w1, in);
            *out0++ = *over0 - f0;
            *out1-- = *over1 + f1;
            in = *buf1--;
            *over1-- = aac960W(w0, in);
            *over0++ = aac960W(w1, in);
        }
    } else {
        for (j = 0; over0 < over1; j++) {
            int w0 = wndPrev[2 * j], w1 = wndPrev[2 * j + 1];
            int c0 = wndCurr[2 * j], c1 = wndCurr[2 * j + 1];
            int in = *buf0++;
            int f0 = aac960W(w0, in), f1 = aac960W(w1, in);
            *out0++ = *over0 - f0;
            *out1-- = *over1 + f1;
            in = *buf1--;
            *over1-- = aac960W(c0, in);
            *over0++ = aac960W(c1, in);
        }
    }
}

/* winSequence 1 (LONG_START): long transform with short-shaped tail.
 * K=(N-S)/2=420 full-long pairs, then S/2=60 hybrid pairs. */
static void aac960WinLongStart(int *buf0, int *over0, int *out0,
                              int winTypeCurr, int winTypePrev)
{
    const int *wndPrev = aac960LongWin(winTypePrev);
    const int *wndCurr = aac960ShortWin(winTypeCurr);
    int N = AAC960_FRAME_SAMPLES, S = AAC960_SHORT_SAMPLES;
    int K = (N - S) / 2, Hs = S / 2;
    int *buf1, *out1, *over1;
    int i, j;

    buf0 += (N >> 1);
    buf1  = buf0 - 1;
    out1  = out0 + N - 1;
    over1 = over0 + N - 1;

    /* first K loops: long previous window outputs, unit-weight saves */
    for (i = 0; i < K; i++) {
        int w0 = wndPrev[2 * i], w1 = wndPrev[2 * i + 1];
        int in = *buf0++;
        int f0 = aac960W(w0, in), f1 = aac960W(w1, in);
        *out0++ = *over0 - f0;
        *out1-- = *over1 + f1;
        in = *buf1--;
        *over1-- = 0;
        *over0++ = in;          /* unit window weight (Q31 * 1 ~= in) */
    }

    /* remaining Hs loops: finish long outputs, save short-window tails */
    for (j = 0; over0 < over1; j++) {
        int pi = K + j;
        int w0 = wndPrev[2 * pi], w1 = wndPrev[2 * pi + 1];
        int c0 = wndCurr[2 * j], c1 = wndCurr[2 * j + 1];
        int in = *buf0++;
        int f0 = aac960W(w0, in), f1 = aac960W(w1, in);
        *out0++ = *over0 - f0;
        *out1-- = *over1 + f1;
        in = *buf1--;
        *over1-- = aac960W(c0, in);
        *over0++ = aac960W(c1, in);
    }
    (void)Hs;
}

/* winSequence 3 (LONG_STOP): short-history tail into a long block. */
static void aac960WinLongStop(int *buf0, int *over0, int *out0,
                              int winTypeCurr, int winTypePrev)
{
    const int *wndPrev = aac960ShortWin(winTypePrev);
    const int *wndCurr = aac960LongWin(winTypeCurr);
    int N = AAC960_FRAME_SAMPLES, S = AAC960_SHORT_SAMPLES;
    int K = (N - S) / 2;
    int *buf1, *out1, *over1;
    int i, j;

    buf0 += (N >> 1);
    buf1  = buf0 - 1;
    out1  = out0 + N - 1;
    over1 = over0 + N - 1;

    /* first K loops: zero-weight low outputs, unit long contribution high,
     * save with the current long window */
    for (i = 0; i < K; i++) {
        int w0 = wndCurr[2 * i], w1 = wndCurr[2 * i + 1];
        int in = *buf0++;
        int f1 = in;            /* unit current-long window weight */
        *out0++ = *over0;
        *out1-- = *over1 + f1;
        in = *buf1--;
        *over1-- = aac960W(w0, in);
        *over0++ = aac960W(w1, in);
    }

    /* remaining S/2 loops: short previous window outputs, long saves */
    for (j = 0; over0 < over1; j++) {
        int w0 = wndPrev[2 * j], w1 = wndPrev[2 * j + 1];
        int pi = K + j;
        int c0 = wndCurr[2 * pi], c1 = wndCurr[2 * pi + 1];
        int in = *buf0++;
        int f0 = aac960W(w0, in), f1 = aac960W(w1, in);
        *out0++ = *over0 - f0;
        *out1-- = *over1 + f1;
        in = *buf1--;
        *over1-- = aac960W(c0, in);
        *over0++ = aac960W(c1, in);
    }
}

/* winSequence 2 (EIGHT_SHORT): all 8 x 120 short blocks.
 * Direct parameterization of DecWindowOverlapShortNoClip. */
static void aac960WinShort(int *buf0, int *over0, int *out0,
                           int winTypeCurr, int winTypePrev)
{
    const int *wndPrev = aac960ShortWin(winTypePrev);
    const int *wndCurr = aac960ShortWin(winTypeCurr);
    int N = AAC960_FRAME_SAMPLES, S = AAC960_SHORT_SAMPLES;
    int Hs = S / 2, K = (N - S) / 2;
    int i, j;

    /* out[0..K-1] = carried overlap[0..K-1] */
    i = K;
    do {
        *out0++ = *over0++;
        *out0++ = *over0++;
        i -= 2;
    } while (i > 0);

    /* block 0 vs previous long/start history: output region [K, K+S) */
    {
        int *out1 = out0 + S - 1;
        int *over1 = over0 + S - 1;
        int *buf1;
        buf0 += Hs;
        buf1 = buf0 - 1;
        for (j = 0; j < Hs; j++) {
            int w0 = wndPrev[2 * j], w1 = wndPrev[2 * j + 1];
            int c0 = wndCurr[2 * j], c1 = wndCurr[2 * j + 1];
            int in = *buf0++;
            int f0 = aac960W(w0, in), f1 = aac960W(w1, in);
            *out0++ = *over0 - f0;
            *out1-- = *over1 + f1;
            in = *buf1--;
            *over1-- = aac960W(c0, in);
            *over0++ = aac960W(c1, in);
        }
    }

    /* blocks 1..3: chain with the previous short block tails */
    for (i = 0; i < 3; i++) {
        int *out1, *over1, *buf1;
        out0 += Hs;
        out1 = out0 + S - 1;
        over0 += Hs;
        over1 = over0 + S - 1;
        buf0 += Hs;
        buf1 = buf0 - 1;
        for (j = 0; j < Hs; j++) {
            int w0 = wndCurr[2 * j], w1 = wndCurr[2 * j + 1];
            int in = *buf0++;
            int f0 = aac960W(w0, in), f1 = aac960W(w1, in);
            in  = *(over0 - S);
            in += *(over0 + 0);
            *out0++ = in - f0;
            in  = *(over1 - S);
            in += *(over1 + 0);
            *out1-- = in + f1;
            in = *buf1--;
            *over1-- = aac960W(w0, in);
            *over0++ = aac960W(w1, in);
        }
    }

    /* block 4 upper half: finish outputs [N-S/2 .. N) and seed next long */
    {
        int *over1;
        int *buf1;
        out0 += Hs;
        over0 -= (7 * S - Hs);     /* &over[S/2] */
        over1 = over0 + S - 1;
        buf0 += Hs;
        buf1 = buf0 - 1;           /* descending read of block4 upper half */
        for (j = 0; over0 < over1; j++) {
            int w0 = wndCurr[2 * j], w1 = wndCurr[2 * j + 1];
            int in = *buf0++;
            int f0 = aac960W(w0, in), f1 = aac960W(w1, in);
            int inLow  = *(over0 + 6 * S);
            int inHigh = *(over0 + 7 * S);
            *out0++ = (inLow + inHigh) - f0;
            inLow  = *(over1 + 6 * S);
            *(over1 - S) = inLow + f1;
            in = *buf1--;
            *over1-- = aac960W(w0, in);
            *over0++ = aac960W(w1, in);
        }
    }

    /* blocks 5..7: build the short-tail overlap for the next stop/long */
    for (i = 0; i < 3; i++) {
        int *out1, *over1, *buf1;
        (void)out1;
        over0 += Hs;
        over1 = over0 + S - 1;
        buf0 += Hs;
        buf1 = buf0 - 1;
        for (j = 0; j < Hs; j++) {
            int w0 = wndCurr[2 * j], w1 = wndCurr[2 * j + 1];
            int in = *buf0++;
            int f0 = aac960W(w0, in), f1 = aac960W(w1, in);
            *(over0 - S) -= f0;
            *(over1 - S) += f1;
            in = *buf1--;
            *over1-- = aac960W(w0, in);
            *over0++ = aac960W(w1, in);
        }
    }

    /* zero the remaining overlap tail [9S/2 .. N) */
    i = K;
    over0 += Hs;
    do {
        *over0++ = 0; *over0++ = 0; *over0++ = 0; *over0++ = 0;
        i -= 4;
    } while (i > 0);
}

int AAC960Synthesize(AACDecInfo *aacDecInfo, int ch, int chOut,
                     short *outbuf)
{
    PSInfoBase *psi;
    ICSInfo *icsInfo;
    const Aac960Geom *geom;
    int seq, i;
    int frame[AAC960_FRAME_SAMPLES];

    if (!aacDecInfo || !aacDecInfo->psInfoBase || !outbuf)
        return -1;
    psi = (PSInfoBase *)aacDecInfo->psInfoBase;
    geom = AAC960GeomForIdx(psi->sampRateIdx);
    if (!geom)
        return -1;

    icsInfo = (ch == 1 && psi->commonWin == 1) ? &(psi->icsInfo[0])
                                               : &(psi->icsInfo[ch]);
    seq = icsInfo->winSequence;
    AAC960TablesInit();

    /* fast inverse transforms into psi->coef[ch] (in place) */
    if (seq == 2) {
        for (i = 0; i < AAC960_NUM_SHORT_WIN; i++)
            AAC960DCT4(1, psi->coef[ch] + i * AAC960_SHORT_SAMPLES,
                       psi->gbCurrent[ch]);
    } else {
        AAC960DCT4(0, psi->coef[ch], psi->gbCurrent[ch]);
    }

    outbuf += chOut;

    /* run the topology into a contiguous per-channel frame, then convert
     * with the same rounding/saturation as the stock IMDCT output stage */
    if (seq == 0)
        aac960WinLongLong(psi->coef[ch], psi->overlap[chOut], frame,
                           icsInfo->winShape, psi->prevWinShape[chOut]);
    else if (seq == 1)
        aac960WinLongStart(psi->coef[ch], psi->overlap[chOut], frame,
                           icsInfo->winShape, psi->prevWinShape[chOut]);
    else if (seq == 2)
        aac960WinShort(psi->coef[ch], psi->overlap[chOut], frame,
                       icsInfo->winShape, psi->prevWinShape[chOut]);
    else
        aac960WinLongStop(psi->coef[ch], psi->overlap[chOut], frame,
                          icsInfo->winShape, psi->prevWinShape[chOut]);

    for (i = 0; i < AAC960_FRAME_SAMPLES; i++)
        outbuf[i * aacDecInfo->nChans] = (short)aac960ClipPcm(frame[i]);

    psi->prevWinShape[chOut] = icsInfo->winShape;

    /* this path never runs SBR */
    aacDecInfo->rawSampleBuf[ch] = 0;
    aacDecInfo->rawSampleBytes = 0;
    aacDecInfo->rawSampleFBits = 0;

    return 0;
}

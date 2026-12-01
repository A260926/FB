/*
 * aac960_ref.c - double-precision direct-MDCT reference implementation.
 * See aac960_ref.h.  The topology is the canonical AAC window/overlap
 * structure (same slot layout as the parameterized Helix routines in
 * aac960_mdct.c), but every transform and window value is evaluated in
 * double precision with direct cosine sums.
 */
#include "aac960_ref.h"
#include "aac960.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define REF_N   AAC960_FRAME_SAMPLES   /* 960 */
#define REF_S   AAC960_SHORT_SAMPLES   /* 120 */

static double wSinL[REF_N], wKbdL[REF_N];
static double wSinS[REF_S], wKbdS[REF_S];
static int refWinReady;

static double refI0(double x)
{
    double x2 = x / 2.0, i0 = 0.0, last, xPow = 1.0, kFact = 1.0;
    int k = 0;
    do {
        last = i0;
        double t = xPow / kFact;
        i0 += t * t;
        ++k;
        kFact *= k;
        xPow *= x2;
    } while (fabs(i0 - last) > 1e-12);
    return i0;
}

static double refKbd(int nRef, int n, double alpha)
{
    double base = refI0(M_PI * alpha);
    double nt = (n - nRef / 4.0) / (nRef / 4.0);
    return refI0(M_PI * alpha * sqrt(1.0 - nt * nt)) / base;
}

static void refBuildWindows(void)
{
    int i;
    if (refWinReady)
        return;
    for (i = 0; i < REF_N / 2; i++) {
        wSinL[2 * i]     = sin((i + 0.5) * M_PI / (2.0 * REF_N));
        wSinL[2 * i + 1] = sin((REF_N - 1 - i + 0.5) * M_PI / (2.0 * REF_N));
    }
    for (i = 0; i < REF_S / 2; i++) {
        wSinS[2 * i]     = sin((i + 0.5) * M_PI / (2.0 * REF_S));
        wSinS[2 * i + 1] = sin((REF_S - 1 - i + 0.5) * M_PI / (2.0 * REF_S));
    }
    {
        int nRef = 2 * REF_N, n;
        double wBase = 0, wCurr = 0;
        double *r = (double *)malloc((size_t)REF_N * sizeof(double));
        if (r) {
            for (n = 0; n <= nRef / 2; n++) wBase += refKbd(nRef, n, 4.0);
            for (n = 0; n < nRef / 2; n++) {
                wCurr += refKbd(nRef, n, 4.0);
                r[n] = sqrt(wCurr / wBase);
            }
            for (i = 0; i < REF_N / 2; i++) {
                wKbdL[2 * i]     = r[i];
                wKbdL[2 * i + 1] = r[REF_N - 1 - i];
            }
            free(r);
        }
    }
    {
        int nRef = 2 * REF_S, n;
        double wBase = 0, wCurr = 0;
        double *r = (double *)malloc((size_t)REF_S * sizeof(double));
        if (r) {
            for (n = 0; n <= nRef / 2; n++) wBase += refKbd(nRef, n, 6.0);
            for (n = 0; n < nRef / 2; n++) {
                wCurr += refKbd(nRef, n, 6.0);
                r[n] = sqrt(wCurr / wBase);
            }
            for (i = 0; i < REF_S / 2; i++) {
                wKbdS[2 * i]     = r[i];
                wKbdS[2 * i + 1] = r[REF_S - 1 - i];
            }
            free(r);
        }
    }
    refWinReady = 1;
}

/* Direct DCT-IV normalized by N (matches the production z scale). */
static void refDct4(const double *c, int N, double *z)
{
    int m, k;
    for (m = 0; m < N; m++) {
        double s = 0.0;
        for (k = 0; k < N; k++)
            s += c[k] * cos(M_PI * (2.0 * k + 1.0) * (2.0 * m + 1.0) / (4.0 * N));
        z[m] = s / N;
    }
}

static const double *refLongWin(int shape) { return shape == 1 ? wKbdL : wSinL; }
static const double *refShortWin(int shape) { return shape == 1 ? wKbdS : wSinS; }

/* ---- double ports of the four production topology functions ---- */

static void refLongLong(double *buf0, double *over0, double *out0,
                        int currShape, int prevShape)
{
    const double *wp = refLongWin(prevShape);
    const double *wc = refLongWin(currShape);
    int N = REF_N;
    double *buf1, *out1, *over1;
    int j = 0;
    buf0 += (N >> 1); buf1 = buf0 - 1;
    out1 = out0 + N - 1; over1 = over0 + N - 1;
    if (currShape == prevShape) {
        while (over0 < over1) {
            double w0 = wp[2*j], w1 = wp[2*j+1], in = *buf0++;
            double f0 = w0 * in, f1 = w1 * in;
            *out0++ = *over0 - f0;
            *out1-- = *over1 + f1;
            in = *buf1--;
            *over1-- = w0 * in;
            *over0++ = w1 * in;
            j++;
        }
    } else {
        while (over0 < over1) {
            double w0 = wp[2*j], w1 = wp[2*j+1];
            double c0 = wc[2*j], c1 = wc[2*j+1], in = *buf0++;
            double f0 = w0 * in, f1 = w1 * in;
            *out0++ = *over0 - f0;
            *out1-- = *over1 + f1;
            in = *buf1--;
            *over1-- = c0 * in;
            *over0++ = c1 * in;
            j++;
        }
    }
}

static void refLongStart(double *buf0, double *over0, double *out0,
                         int currShape, int prevShape)
{
    const double *wp = refLongWin(prevShape);
    const double *wc = refShortWin(currShape);
    int N = REF_N, S = REF_S, K = (N - S) / 2;
    double *buf1, *out1, *over1;
    int i, j = 0;
    buf0 += (N >> 1); buf1 = buf0 - 1;
    out1 = out0 + N - 1; over1 = over0 + N - 1;
    for (i = 0; i < K; i++) {
        double w0 = wp[2*i], w1 = wp[2*i+1], in = *buf0++;
        double f0 = w0 * in, f1 = w1 * in;
        *out0++ = *over0 - f0;
        *out1-- = *over1 + f1;
        in = *buf1--;
        *over1-- = 0.0;
        *over0++ = in;
    }
    while (over0 < over1) {
        int pi = K + j;
        double w0 = wp[2*pi], w1 = wp[2*pi+1];
        double c0 = wc[2*j], c1 = wc[2*j+1], in = *buf0++;
        double f0 = w0 * in, f1 = w1 * in;
        *out0++ = *over0 - f0;
        *out1-- = *over1 + f1;
        in = *buf1--;
        *over1-- = c0 * in;
        *over0++ = c1 * in;
        j++;
    }
}

static void refLongStop(double *buf0, double *over0, double *out0,
                        int currShape, int prevShape)
{
    const double *wp = refShortWin(prevShape);
    const double *wc = refLongWin(currShape);
    int N = REF_N, S = REF_S, K = (N - S) / 2;
    double *buf1, *out1, *over1;
    int i, j = 0;
    buf0 += (N >> 1); buf1 = buf0 - 1;
    out1 = out0 + N - 1; over1 = over0 + N - 1;
    for (i = 0; i < K; i++) {
        double w0 = wc[2*i], w1 = wc[2*i+1], in = *buf0++;
        double f1 = in;
        *out0++ = *over0;
        *out1-- = *over1 + f1;
        in = *buf1--;
        *over1-- = w0 * in;
        *over0++ = w1 * in;
    }
    while (over0 < over1) {
        double w0 = wp[2*j], w1 = wp[2*j+1];
        int pi = K + j;
        double c0 = wc[2*pi], c1 = wc[2*pi+1], in = *buf0++;
        double f0 = w0 * in, f1 = w1 * in;
        *out0++ = *over0 - f0;
        *out1-- = *over1 + f1;
        in = *buf1--;
        *over1-- = c0 * in;
        *over0++ = c1 * in;
        j++;
    }
}

static void refShort(double *buf0, double *over0, double *out0,
                     int currShape, int prevShape)
{
    const double *wp = refShortWin(prevShape);
    const double *wc = refShortWin(currShape);
    int N = REF_N, S = REF_S, Hs = S / 2, K = (N - S) / 2;
    int i, j;
    (void)N;
    i = K;
    do {
        *out0++ = *over0++;
        *out0++ = *over0++;
        i -= 2;
    } while (i > 0);
    {
        double *out1 = out0 + S - 1;
        double *over1 = over0 + S - 1;
        double *buf1;
        buf0 += Hs; buf1 = buf0 - 1;
        for (j = 0; j < Hs; j++) {
            double w0 = wp[2*j], w1 = wp[2*j+1];
            double c0 = wc[2*j], c1 = wc[2*j+1];
            double in = *buf0++;
            double f0 = w0 * in, f1 = w1 * in;
            *out0++ = *over0 - f0;
            *out1-- = *over1 + f1;
            in = *buf1--;
            *over1-- = c0 * in;
            *over0++ = c1 * in;
        }
    }
    for (i = 0; i < 3; i++) {
        double *out1, *over1, *buf1;
        out0 += Hs;
        out1 = out0 + S - 1;
        over0 += Hs;
        over1 = over0 + S - 1;
        buf0 += Hs; buf1 = buf0 - 1;
        for (j = 0; j < Hs; j++) {
            double w0 = wc[2*j], w1 = wc[2*j+1];
            double in = *buf0++;
            double f0 = w0 * in, f1 = w1 * in;
            double v = *(over0 - S) + *(over0 + 0);
            *out0++ = v - f0;
            v = *(over1 - S) + *(over1 + 0);
            *out1-- = v + f1;
            in = *buf1--;
            *over1-- = w0 * in;
            *over0++ = w1 * in;
        }
    }
    {
        double *over1, *buf1;
        out0 += Hs;
        over0 -= (7 * S - Hs);
        over1 = over0 + S - 1;
        buf0 += Hs; buf1 = buf0 - 1;
        for (j = 0; over0 < over1; j++) {
            double w0 = wc[2*j], w1 = wc[2*j+1];
            double in = *buf0++;
            double f0 = w0 * in, f1 = w1 * in;
            double low = *(over0 + 6*S) + *(over0 + 7*S);
            *out0++ = low - f0;
            double high = *(over1 + 6*S);
            *(over1 - S) = high + f1;
            in = *buf1--;
            *over1-- = w0 * in;
            *over0++ = w1 * in;
        }
    }
    for (i = 0; i < 3; i++) {
        double *over1, *buf1;
        over0 += Hs;
        over1 = over0 + S - 1;
        buf0 += Hs; buf1 = buf0 - 1;
        for (j = 0; j < Hs; j++) {
            double w0 = wc[2*j], w1 = wc[2*j+1];
            double in = *buf0++;
            double f0 = w0 * in, f1 = w1 * in;
            *(over0 - S) -= f0;
            *(over1 - S) += f1;
            in = *buf1--;
            *over1-- = w0 * in;
            *over0++ = w1 * in;
        }
    }
    i = K;
    over0 += Hs;
    do {
        *over0++ = 0; *over0++ = 0; *over0++ = 0; *over0++ = 0;
        i -= 4;
    } while (i > 0);
}

static short refClip(double s)
{
    int v = (int)floor((s + 4.0) / 8.0);
    if (v > 32767) v = 32767;
    if (v < -32768) v = -32768;
    return (short)v;
}

/* Render one channel across the sequence with its own history. */
static void renderChannel(const Aac960GenFrame *frames, int nFrames, int ch,
                          short *outInterleaved, int nChans)
{
    double over[REF_N];
    int prevShape = 0, f;
    memset(over, 0, sizeof(over));
    refBuildWindows();
    for (f = 0; f < nFrames; f++) {
        const Aac960GenFrame *fr = &frames[f];
        const signed char *q = (ch == 1 && fr->qR) ? fr->qR : fr->qL;
        const Aac960Geom *G = AAC960GeomForIdx(aac960GenRateIdx(fr->rate));
        double scale = pow(2.0, ((double)fr->globalGain - 100.0) / 4.0) * 32.0;
        /* Only bands [0, maxSFB) are transmitted; the decoder zero-fills the
         * rest of the spectrum, so the oracle must mask to the coded extent
         * (sfbTab[maxSFB]) exactly like the bitstream generator. */
        int codedLong = G ? G->sfbLong[fr->maxSFB] : REF_N;
        int codedShort = G ? G->sfbShort[fr->maxSFB] : REF_S;
        double c[REF_N], z[REF_N], frame[REF_N];
        int i;
        memset(z, 0, sizeof(z));
        memset(frame, 0, sizeof(frame));
        if (fr->winSeq == 2) {
            int w;
            for (w = 0; w < 8; w++) {
                double cw[REF_S], zw[REF_S];
                int k;
                for (k = 0; k < REF_S; k++)
                    cw[k] = (k < codedShort && q) ? q[w * REF_S + k] * scale : 0.0;
                refDct4(cw, REF_S, zw);
                memcpy(z + w * REF_S, zw, sizeof(zw));
            }
            refShort(z, over, frame, fr->winShape, prevShape);
        } else {
            int k;
            for (k = 0; k < REF_N; k++)
                c[k] = (k < codedLong && q) ? q[k] * scale : 0.0;
            refDct4(c, REF_N, z);
            if (fr->winSeq == 0)
                refLongLong(z, over, frame, fr->winShape, prevShape);
            else if (fr->winSeq == 1)
                refLongStart(z, over, frame, fr->winShape, prevShape);
            else
                refLongStop(z, over, frame, fr->winShape, prevShape);
        }
        for (i = 0; i < REF_N; i++)
            outInterleaved[(size_t)f * nChans * REF_N + (size_t)i * nChans + ch] =
                refClip(frame[i]);
        prevShape = fr->winShape;
    }
}

int aac960RefRenderMono(const Aac960GenFrame *frames, int nFrames, short *pcm)
{
    if (!frames || nFrames <= 0 || !pcm)
        return -1;
    renderChannel(frames, nFrames, 0, pcm, 1);
    return 0;
}

int aac960RefRenderStereo(const Aac960GenFrame *frames, int nFrames, short *interleaved)
{
    if (!frames || nFrames <= 0 || !interleaved)
        return -1;
    renderChannel(frames, nFrames, 0, interleaved, 2);
    renderChannel(frames, nFrames, 1, interleaved, 2);
    return 0;
}

int aac960RefMaxDiff(const short *got, const short *ref, int nFrames, int nChans)
{
    int total = nFrames * nChans * REF_N;
    int i, maxd = 0;
    for (i = 0; i < total; i++) {
        int d = abs((int)got[i] - (int)ref[i]);
        if (d > maxd) maxd = d;
    }
    return maxd;
}

/*
** cce_harness.c - decoder driving and output capture helpers for the CCE
** tests.  #included by tests/cce_decode.c.  Uses only the public
** NeAACDec* API plus libm.
*/

#ifndef CCE_HARNESS_C
#define CCE_HARNESS_C

#include "neaacdec.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#define CCE_H_MAX_FR 64
#define CCE_H_MAX_CH 8

typedef struct
{
    NeAACDecHandle h;
    unsigned char fmt;
    unsigned char asc_ch; /* channels reported by Init2 */
    unsigned long rate;
    float *f[CCE_H_MAX_FR];     /* FAAD_FMT_FLOAT captures, interleaved */
    int16_t *s16[CCE_H_MAX_FR]; /* FAAD_FMT_16BIT captures, interleaved */
    unsigned char fch[CCE_H_MAX_FR];
    NeAACDecFrameInfo info[CCE_H_MAX_FR];
    int n;
} cce_dec;

static int cce_dec_open(cce_dec *d, const unsigned char *asc, size_t asc_n,
                        unsigned char fmt)
{
    unsigned long rate = 0;
    unsigned char ch = 0;
    char rc;

    memset(d, 0, sizeof(*d));
    d->fmt = fmt;
    d->h = NeAACDecOpen();
    if (d->h == NULL)
        return -1;

    NeAACDecConfigurationPtr cfg = NeAACDecGetCurrentConfiguration(d->h);
    cfg->outputFormat = fmt;
    if (!NeAACDecSetConfiguration(d->h, cfg))
        return -2;

    rc = NeAACDecInit2(d->h, (unsigned char *)asc, (unsigned long)asc_n,
                       &rate, &ch);
    if (rc != 0)
        return (int)rc - 10;

    d->rate = rate;
    d->asc_ch = ch;
    return 0;
}

/* Feed one AU through NeAACDecDecode and capture the PCM.  Returns the
 * frame error code (0 on success).  On success the captured buffer holds
 * info.channels*1024 samples even for the suppressed first frame. */
static int cce_dec_feed(cce_dec *d, const unsigned char *au, size_t len)
{
    NeAACDecFrameInfo info;
    void *p;
    int idx = d->n;

    if (idx >= CCE_H_MAX_FR)
        return -99;

    p = NeAACDecDecode(d->h, &info, (unsigned char *)au, (unsigned long)len);
    d->info[idx] = info;
    d->fch[idx] = info.channels;
    d->n++;

    if (info.error != 0)
        return (int)info.error;
    if (p == NULL)
        return -100;

    {
        size_t count = (size_t)info.channels * 1024u;
        if (d->fmt == FAAD_FMT_FLOAT)
        {
            d->f[idx] = (float *)malloc(count * sizeof(float));
            if (d->f[idx] == NULL)
                return -101;
            memcpy(d->f[idx], p, count * sizeof(float));
        }
        else if (d->fmt == FAAD_FMT_16BIT)
        {
            d->s16[idx] = (int16_t *)malloc(count * sizeof(int16_t));
            if (d->s16[idx] == NULL)
                return -102;
            memcpy(d->s16[idx], p, count * sizeof(int16_t));
        }
    }
    return 0;
}

/* Feed one AU through NeAACDecDecode2 with a caller-provided float buffer.
 * Returns the frame error code. */
static int cce_dec_feed2_float(cce_dec *d, const unsigned char *au, size_t len,
                               float *ext, size_t ext_floats,
                               NeAACDecFrameInfo *out_info)
{
    NeAACDecFrameInfo info;
    void *buf = ext;
    void *p;

    p = NeAACDecDecode2(d->h, &info, (unsigned char *)au, (unsigned long)len,
                        &buf, (unsigned long)(ext_floats * sizeof(float)));
    if (out_info != NULL)
        *out_info = info;
    if (info.error != 0)
        return (int)info.error;
    if (p == NULL)
        return -100;
    return 0;
}

static void cce_dec_close(cce_dec *d)
{
    int i;
    if (d == NULL)
        return;
    for (i = 0; i < d->n; i++)
    {
        free(d->f[i]);
        free(d->s16[i]);
    }
    if (d->h != NULL)
        NeAACDecClose(d->h);
    memset(d, 0, sizeof(*d));
}

/* Reinitialise an existing handle with a new ASC (clears CCE history via
 * the library's Init2 hook). */
static int cce_dec_reinit(cce_dec *d, const unsigned char *asc, size_t asc_n)
{
    unsigned long rate = 0;
    unsigned char ch = 0;
    char rc = NeAACDecInit2(d->h, (unsigned char *)asc, (unsigned long)asc_n,
                            &rate, &ch);
    if (rc != 0)
        return (int)rc - 10;
    d->rate = rate;
    d->asc_ch = ch;
    return 0;
}

/* Replicate the library float->16-bit conversion for a float-domain
 * expected sample (the float output is internal_time / 32768). */
static int16_t cce_ref_pcm16(double expected_float)
{
    float v = (float)(expected_float * 32768.0);
    if (v >= 32767.0f)
        v = 32767.0f;
    if (v <= -32768.0f)
        v = -32768.0f;
    return (int16_t)lrintf(v);
}

/* Interleaved sample accessors. */
static float cce_fsample(const cce_dec *d, int fr, int ch, int i)
{
    return d->f[fr][(size_t)i * d->fch[fr] + ch];
}

static int16_t cce_s16sample(const cce_dec *d, int fr, int ch, int i)
{
    return d->s16[fr][(size_t)i * d->fch[fr] + ch];
}

#endif /* CCE_HARNESS_C */

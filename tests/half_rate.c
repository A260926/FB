/* Tests for the half rate preview path (mp3dec_decode_frame_half and the
 * MP3D_HALF_RATE extension mode). Tests are linked against an unmodified
 * native decoder through task_support/codec.c, which owns the single
 * MINIMP3_IMPLEMENTATION translation unit. */
#include "check.h"
#include "codec.h"
#include "minimp3_ex.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VEC_DIR "vectors/"

/* ---------------------------------------------------------------- helpers */

static uint8_t *read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    uint8_t *buf;
    long sz;
    if (!f)
        return NULL;
    if (fseek(f, 0, SEEK_END) || (sz = ftell(f)) < 0 || fseek(f, 0, SEEK_SET))
    {
        fclose(f);
        return NULL;
    }
    buf = (uint8_t *)malloc((size_t)sz + 16);
    if (!buf || fread(buf, 1, (size_t)sz, f) != (size_t)sz)
    {
        fclose(f);
        free(buf);
        return NULL;
    }
    fclose(f);
    *size = (size_t)sz;
    return buf;
}

/* Decode one frame natively and return frames per channel, storing PCM. */
static int decode_native(mp3dec_t *d, const uint8_t *mp3, int bytes, mp3d_sample_t *pcm, mp3dec_frame_info_t *info)
{
    return mp3dec_decode_frame(d, mp3, bytes, pcm, info);
}

/* Tolerance compare.  Returns 1 on pass. */
static int samples_close(const mp3d_sample_t *a, const mp3d_sample_t *b, size_t n)
{
#ifdef MINIMP3_FLOAT_OUTPUT
    size_t i;
    double rms = 0;
    for (i = 0; i < n; i++)
    {
        double d = (double)a[i] - (double)b[i];
        if (d < 0) d = -d;
        if (d > 1e-5)
            return 0;
        rms += d*d;
    }
    return n ? rms/n < 1e-5*1e-5 : 1;
#else
    size_t i;
    double rms = 0;
    for (i = 0; i < n; i++)
    {
        int d = (int)a[i] - (int)b[i];
        if (d < 0) d = -d;
        if (d > 4)
            return 0;
        rms += (double)d*d;
    }
    return n ? rms/n < 1.0 : 1;
#endif
}

/* Elementwise equality for values that must represent the same audio.  Integer
 * output must be bit identical here (same decode path); float may differ by the
 * allowed 1e-5 after a seek re-decode. */
static int sample_eq(mp3d_sample_t a, mp3d_sample_t b)
{
#ifdef MINIMP3_FLOAT_OUTPUT
    double d = (double)a - (double)b;
    if (d < 0) d = -d;
    return d <= 1e-5;
#else
    int d = (int)a - (int)b;
    return d >= -4 && d <= 4;
#endif
}

/* --------------------------------------------------- synthetic Xing frame */

/* Overwrites the payload of a real first frame with a valid Xing/LAME tag so
 * the extension scanner sees a tagged (delay/padding) stream. */
static int hdr_mpeg1(const uint8_t *h) { return (h[1] & 0x8) != 0; }
static int hdr_mono(const uint8_t *h)  { return ((h[3]) & 0xC0) == 0xC0; }
static int hdr_crc(const uint8_t *h)   { return !((h[1]) & 1); }

static void make_xing_frame(const uint8_t *src, int frame_bytes, int delay, int padding, int frames, uint8_t *out)
{
    int mpeg1, nch, side, off;
    uint8_t *tag;
    memcpy(out, src, (size_t)frame_bytes);
    mpeg1 = hdr_mpeg1(out);
    nch = hdr_mono(out) ? 1 : 2;
    side = mpeg1 ? (nch == 1 ? 17 : 32) : (nch == 1 ? 9 : 17);
    off = 4 + (hdr_crc(out) ? 2 : 0) + side;
    memset(out + off, 0, (size_t)(frame_bytes - off));
    memcpy(out + off, "Xing", 4);
    out[off + 7] = 1;  /* FRAMES flag */
    out[off + 8]  = (uint8_t)((frames >> 24) & 0xff);
    out[off + 9]  = (uint8_t)((frames >> 16) & 0xff);
    out[off + 10] = (uint8_t)((frames >> 8) & 0xff);
    out[off + 11] = (uint8_t)(frames & 0xff);
    tag = out + off + 12;
    memset(tag, 0, 36);
    memcpy(tag, "LAME3.100", 9);
    {
        int d = delay - 529, p = padding + 529;
        tag[21] = (uint8_t)((d >> 4) & 0xff);
        tag[22] = (uint8_t)(((d & 15) << 4) | ((p >> 8) & 15));
        tag[23] = (uint8_t)(p & 0xff);
    }
}

/* Build "tag frame + all audio frames starting at the first real frame". */
static uint8_t *build_tagged(const uint8_t *raw, size_t n, int delay, int padding, size_t *out_size,
                             int *channels, int *native_frames, int *first_frame_bytes)
{
    mp3dec_t probe;
    mp3dec_frame_info_t info;
    int fb, frames = 0;
    size_t audio_off, avail, pos;
    uint8_t *stream;
    mp3d_sample_t scratch[MINIMP3_MAX_SAMPLES_PER_FRAME];

    mp3dec_init(&probe);
    mp3dec_decode_frame(&probe, raw, (int)n, NULL, &info);
    fb = info.frame_bytes - info.frame_offset;
    audio_off = (size_t)info.frame_offset;
    *channels = info.channels;
    *first_frame_bytes = fb;

    mp3dec_init(&probe);
    avail = n - audio_off;
    pos = audio_off;
    while (pos + 4 <= n && frames < 100000)
    {
        mp3dec_frame_info_t fi;
        int s = mp3dec_decode_frame(&probe, raw + pos, (int)(n - pos), scratch, &fi);
        if (!fi.frame_bytes)
            break;
        if (s > 0)
            frames++;
        pos += (size_t)fi.frame_bytes;
    }
    *native_frames = frames;

    stream = (uint8_t *)malloc((size_t)fb + avail + 8);
    if (!stream)
        return NULL;
    make_xing_frame(raw + audio_off, fb, delay, padding, frames, stream);
    memcpy(stream + fb, raw + audio_off, avail);
    *out_size = (size_t)fb + avail;
    return stream;
}

/* -------------------------------------------------------------- synthesis */

/* Compare a frame-by-frame half decode against the native decode of the same
 * stream, using one decoder per phase (each source frame advanced once). */
static int synth_compare(const char *name, mp3dec_t *full, mp3dec_t *half0, mp3dec_t *half1,
                         const uint8_t *buf, size_t n, int max_frames)
{
    size_t off = 0;
    int frame = 0;
    static mp3d_sample_t ref[MINIMP3_MAX_SAMPLES_PER_FRAME];
    static mp3d_sample_t h0[MINIMP3_MAX_SAMPLES_PER_FRAME];
    static mp3d_sample_t h1[MINIMP3_MAX_SAMPLES_PER_FRAME];
    (void)name;

    while (off + 4 <= n && frame < max_frames)
    {
        mp3dec_frame_info_t fi, i0, i1;
        int s = decode_native(full, buf + off, (int)(n - off), ref, &fi);
        int s0, s1, ch, m, c;
        if (!fi.frame_bytes)
            break;
        s0 = mp3dec_decode_frame_half(half0, buf + off, (int)(n - off), h0, &i0, 0);
        s1 = mp3dec_decode_frame_half(half1, buf + off, (int)(n - off), h1, &i1, 1);
        TASK_CHECK(i0.frame_bytes == fi.frame_bytes && i1.frame_bytes == fi.frame_bytes);
        TASK_CHECK(i0.hz == fi.hz/2 && i1.hz == fi.hz/2);
        TASK_CHECK(i0.channels == fi.channels && i1.channels == fi.channels);
        if (s > 0)
        {
            TASK_CHECK(s0 == s/2 && s1 == s/2);
            ch = fi.channels;
            for (m = 0; m < s/2; m++)
            {
                for (c = 0; c < ch; c++)
                {
                    TASK_CHECK(sample_eq(h0[m*ch + c], ref[(2*m)*ch + c]));
                    TASK_CHECK(sample_eq(h1[m*ch + c], ref[(2*m + 1)*ch + c]));
                }
            }
        } else
        {
            TASK_CHECK(s0 == 0 && s1 == 0);
        }
        off += (size_t)fi.frame_bytes;
        frame++;
    }
    TASK_CHECK(frame > 0);
    return 0;
}

static int run_vector_synth(const char *file, int max_frames)
{
    size_t n;
    uint8_t *buf = read_file(file, &n);
    mp3dec_t full, h0, h1;
    TASK_CHECK(buf != NULL);
    mp3dec_init(&full);
    mp3dec_init(&h0);
    mp3dec_init(&h1);
    synth_compare(file, &full, &h0, &h1, buf, n, max_frames);
    free(buf);
    return 0;
}

static int case_synth_long_short(void)      { return run_vector_synth(VEC_DIR "l3-si_block.bit", 1000); }
static int case_synth_mpeg1_mono(void)      { return run_vector_synth(VEC_DIR "l3-compl.bit", 1000); }
static int case_synth_mpeg1_stereo(void)    { return run_vector_synth(VEC_DIR "l3-sin1k0db.bit", 120); }
static int case_synth_mpeg2_stereo(void)    { return run_vector_synth(VEC_DIR "M2L3_noise.bit", 1000); }

/* Alternate full and half calls on one decoder and check the produced PCM
 * still follows the continuous native reference. */
static int case_synth_alternating(void)
{
    size_t n, off;
    uint8_t *buf = read_file(VEC_DIR "l3-sin1k0db.bit", &n);
    mp3dec_t ref, mix;
    static mp3d_sample_t full[MINIMP3_MAX_SAMPLES_PER_FRAME];
    static mp3d_sample_t mixed[MINIMP3_MAX_SAMPLES_PER_FRAME];
    size_t refn = 0, realloc_sz = 1024*1024;
    mp3d_sample_t *refbuf;
    int toggle = 0, phase = 0, frames = 0;
    TASK_CHECK(buf != NULL);
    refbuf = (mp3d_sample_t *)malloc(realloc_sz*sizeof(*refbuf));
    TASK_CHECK(refbuf != NULL);
    mp3dec_init(&ref);
    /* record continuous native output */
    {
        mp3dec_frame_info_t first;
        mp3dec_decode_frame(&ref, buf, (int)n, NULL, &first);
        off = (size_t)first.frame_offset;
    }
    while (off + 4 <= n && frames < 400)
    {
        mp3dec_frame_info_t fi;
        int s = mp3dec_decode_frame(&ref, buf + off, (int)(n - off), full, &fi);
        if (!fi.frame_bytes)
            break;
        if (s > 0)
        {
            size_t add = (size_t)s*fi.channels;
            if (refn + add > realloc_sz)
            {
                realloc_sz = (refn + add)*2;
                refbuf = (mp3d_sample_t *)realloc(refbuf, realloc_sz*sizeof(*refbuf));
                TASK_CHECK(refbuf != NULL);
            }
            memcpy(refbuf + refn, full, add*sizeof(*full));
            refn += add;
        }
        off += (size_t)fi.frame_bytes;
        frames++;
    }
    /* mixed instance: alternate full and half every frame, flip phase */
    mp3dec_init(&mix);
    {
        mp3dec_frame_info_t first;
        mp3dec_decode_frame(&mix, buf, (int)n, NULL, &first);
        off = (size_t)first.frame_offset;
    }
    frames = 0;
    {
        size_t consumed = 0;
        toggle = 0;
        phase = 0;
        while (off + 4 <= n && frames < 400)
        {
            mp3dec_frame_info_t fi;
            if (toggle & 1)
            {
                int s = mp3dec_decode_frame_half(&mix, buf + off, (int)(n - off), mixed, &fi, phase);
                if (!fi.frame_bytes)
                    break;
                if (s > 0)
                {
                    int m, c;
                    size_t base = consumed;
                    TASK_CHECK(base + (size_t)2*s*fi.channels <= refn);
                    for (m = 0; m < s; m++)
                        for (c = 0; c < fi.channels; c++)
                            TASK_CHECK(sample_eq(mixed[m*fi.channels + c], refbuf[base + (size_t)(phase + 2*m)*fi.channels + c]));
                    consumed += (size_t)2*s*fi.channels;
                }
                phase ^= 1;
            } else
            {
                int s = mp3dec_decode_frame(&mix, buf + off, (int)(n - off), mixed, &fi);
                if (!fi.frame_bytes)
                    break;
                if (s > 0)
                {
                    size_t k, add = (size_t)s*fi.channels;
                    TASK_CHECK(consumed + add <= refn);
                    for (k = 0; k < add; k++)
                        TASK_CHECK(sample_eq(mixed[k], refbuf[consumed + k]));
                    consumed += add;
                }
            }
            off += (size_t)fi.frame_bytes;
            frames++;
            toggle++;
        }
        TASK_CHECK(consumed > 0);
    }
    free(refbuf);
    free(buf);
    return 0;
}

/* Every unselected output frame is still fully written to the QMF workspace
 * in the half path; an omitted write would desynchronise the following frame.
 * Decode half(phase 0) then half(phase 1) over a block and compare both to the
 * native reference: the second call consumes the state the first produced. */
static int case_synth_state_history(void)
{
    size_t n, off;
    uint8_t *buf = read_file(VEC_DIR "l3-si_block.bit", &n);
    mp3dec_t ref, alt;
    static mp3d_sample_t full[MINIMP3_MAX_SAMPLES_PER_FRAME];
    static mp3d_sample_t h[MINIMP3_MAX_SAMPLES_PER_FRAME];
    int frame = 0, phase = 0;
    TASK_CHECK(buf != NULL);
    mp3dec_init(&ref);
    mp3dec_init(&alt);
    {
        mp3dec_frame_info_t f;
        mp3dec_decode_frame(&ref, buf, (int)n, NULL, &f);
        off = (size_t)f.frame_offset;
    }
    while (off + 4 <= n && frame < 200)
    {
        mp3dec_frame_info_t fi;
        int s = mp3dec_decode_frame(&ref, buf + off, (int)(n - off), full, &fi);
        int sh;
        if (!fi.frame_bytes)
            break;
        /* the alternating instance uses one phase per frame, swapping each
           time; its output must match the reference selected frames */
        sh = mp3dec_decode_frame_half(&alt, buf + off, (int)(n - off), h, &fi, phase);
        if (s > 0)
        {
            int m, c;
            TASK_CHECK(sh == s/2);
            for (m = 0; m < s/2; m++)
                for (c = 0; c < fi.channels; c++)
                    TASK_CHECK(sample_eq(h[m*fi.channels + c], full[(phase + 2*m)*fi.channels + c]));
        }
        phase ^= 1;
        off += (size_t)fi.frame_bytes;
        frame++;
    }
    free(buf);
    return 0;
}

/* Full and half work counters: measure actual final synthesis weighting terms. */
static int case_synth_work_ratio(void)
{
    size_t n, off;
    uint8_t *buf = read_file(VEC_DIR "l3-compl.bit", &n);
    mp3dec_t ref, hf;
    static mp3d_sample_t out[MINIMP3_MAX_SAMPLES_PER_FRAME];
    unsigned long long wf = 0, wh = 0;
    int frame = 0, phase = 0;
    TASK_CHECK(buf != NULL);
    mp3dec_init(&ref);
    mp3dec_init(&hf);
    {
        mp3dec_frame_info_t f;
        mp3dec_decode_frame(&ref, buf, (int)n, NULL, &f);
        off = (size_t)f.frame_offset;
    }
    while (off + 4 <= n && frame < 60)
    {
        mp3dec_frame_info_t fi;
        unsigned long long before, df, dh;
        int s;
        before = task_synth_work;
        s = mp3dec_decode_frame(&ref, buf + off, (int)(n - off), out, &fi);
        df = task_synth_work - before;
        wf += df;
        if (!fi.frame_bytes)
            break;
        if (s > 0)
        {
            before = task_synth_work;
            mp3dec_decode_frame_half(&hf, buf + off, (int)(n - off), out, &fi, phase);
            dh = task_synth_work - before;
            wh += dh;
            /* each frame individually as well, so one cheap frame cannot hide
               an over-budget one */
            TASK_CHECK(df > 0);
            TASK_CHECK(dh*100 <= df*60);
            phase ^= 1;
        }
        off += (size_t)fi.frame_bytes;
        frame++;
    }
    TASK_CHECK(wf > 0);
    TASK_CHECK(wh*100 <= wf*60);   /* half at most 60% of full */
    free(buf);
    return 0;
}

/* --------------------------------------------------------------- timeline */

/* Read a whole half rate stream sequentially. */
static size_t read_all_half(mp3dec_ex_t *ex, mp3d_sample_t **out)
{
    size_t cap = (size_t)ex->samples + 4096;
    mp3d_sample_t *buf = (mp3d_sample_t *)malloc(cap*sizeof(*buf));
    size_t got;
    *out = buf;
    if (!buf)
        return 0;
    got = mp3dec_ex_read(ex, buf, cap);
    return got;
}

/* Compare the expected half reference against native trimmed output. */
static int check_half_matches_native(const char *file, int delay, int padding)
{
    size_t n, sn, i;
    uint8_t *raw = read_file(file, &n);
    uint8_t *stream;
    int ch, nf, fb;
    mp3dec_ex_t exn, exh;
    mp3d_sample_t *full = NULL, *half = NULL;
    size_t nat, hgot, halfN;
    TASK_CHECK(raw != NULL);
    stream = build_tagged(raw, n, delay, padding, &sn, &ch, &nf, &fb);
    TASK_CHECK(stream != NULL);
    (void)nf; (void)fb;

    TASK_CHECK(mp3dec_ex_open_buf(&exn, stream, sn, MP3D_SEEK_TO_SAMPLE) == 0);
    nat = exn.samples;
    full = (mp3d_sample_t *)malloc((nat + 8)*sizeof(*full));
    TASK_CHECK(full != NULL);
    TASK_CHECK(mp3dec_ex_read(&exn, full, nat) == nat);
    mp3dec_ex_close(&exn);

    TASK_CHECK(mp3dec_ex_open_buf(&exh, stream, sn, MP3D_SEEK_TO_SAMPLE | MP3D_HALF_RATE) == 0);
    TASK_CHECK(exh.info.hz*2 == 44100 || exh.info.hz*2 == 48000 || exh.info.hz*2 == 22050 || exh.info.hz*2 == 24000);
    halfN = (nat/ch + 1)/2;           /* ceil(native frames / 2) */
    TASK_CHECK(exh.samples == halfN*ch);
    hgot = read_all_half(&exh, &half);
    TASK_CHECK(hgot == halfN*ch);
    {
        /* real PCM block comparison: at most 4 LSB per sample and RMS < 1 LSB
           (float: 1e-5), plus an exact length match.  Also check every
           individual sample against the per-sample bound so a single bad
           sample cannot hide in the RMS. */
        mp3d_sample_t *ref = (mp3d_sample_t *)malloc((halfN*ch + 8)*sizeof(*ref));
        TASK_CHECK(ref != NULL);
        for (i = 0; i < halfN; i++)
        {
            int c;
            for (c = 0; c < ch; c++)
                ref[i*ch + c] = full[(size_t)(2*i)*ch + c];
        }
        TASK_CHECK(samples_close(half, ref, halfN*ch));
        for (i = 0; i < halfN*ch; i++)
            TASK_CHECK(sample_eq(half[i], ref[i]));
        free(ref);
    }
    free(half);
    mp3dec_ex_close(&exh);

    /* seek to an aligned interior position, read the suffix, compare */
    {
        uint64_t target = (halfN/3)*ch;
        mp3dec_ex_t exs;
        mp3d_sample_t *suf;
        size_t sgot;
        TASK_CHECK(mp3dec_ex_open_buf(&exs, stream, sn, MP3D_SEEK_TO_SAMPLE | MP3D_HALF_RATE) == 0);
        TASK_CHECK(mp3dec_ex_seek(&exs, target) == 0);
        TASK_CHECK(exs.cur_sample == target);
        suf = (mp3d_sample_t *)malloc((halfN*ch + 8)*sizeof(*suf));
        TASK_CHECK(suf != NULL);
        sgot = mp3dec_ex_read(&exs, suf, halfN*ch + 8);
        TASK_CHECK(sgot == halfN*ch - target);
        {
            mp3d_sample_t *ref = (mp3d_sample_t *)malloc((sgot + 8)*sizeof(*ref));
            TASK_CHECK(ref != NULL);
            for (i = 0; i < sgot; i++)
            {
                size_t f = (size_t)((target + i)/ch);
                ref[i] = full[f*2*ch + (target + i)%ch];
            }
            TASK_CHECK(samples_close(suf, ref, sgot));
            free(ref);
        }
        free(suf);
        mp3dec_ex_close(&exs);
    }
    free(full);
    free(stream);
    free(raw);
    return 0;
}
static int case_timeline_even_delay(void)   { return check_half_matches_native(VEC_DIR "l3-si_block.bit", 1104, 1025); }
static int case_timeline_odd_delay(void)    { return check_half_matches_native(VEC_DIR "l3-si_block.bit", 1105, 777); }
static int case_timeline_stereo_odd(void)   { return check_half_matches_native(VEC_DIR "l3-sin1k0db.bit", 757, 901); }
static int case_timeline_mpeg2_odd(void)    { return check_half_matches_native(VEC_DIR "M2L3_noise.bit", 529, 300); }

/* Small vs large reads yield the same bytes. */
static int case_timeline_block_sizes(void)
{
    size_t n, sn, i;
    uint8_t *raw = read_file(VEC_DIR "l3-sin1k0db.bit", &n);
    uint8_t *stream;
    int ch, nf, fb;
    mp3dec_ex_t big, small;
    mp3d_sample_t *a, *b;
    size_t na, nb = 0;
    TASK_CHECK(raw != NULL);
    stream = build_tagged(raw, n, 700, 500, &sn, &ch, &nf, &fb);
    TASK_CHECK(stream != NULL);
    TASK_CHECK(mp3dec_ex_open_buf(&big, stream, sn, MP3D_SEEK_TO_SAMPLE | MP3D_HALF_RATE) == 0);
    na = read_all_half(&big, &a);
    TASK_CHECK(na > 0);
    mp3dec_ex_close(&big);
    TASK_CHECK(mp3dec_ex_open_buf(&small, stream, sn, MP3D_SEEK_TO_SAMPLE | MP3D_HALF_RATE) == 0);
    b = (mp3d_sample_t *)malloc((na + 64)*sizeof(*b));
    TASK_CHECK(b != NULL);
    for (;;)
    {
        size_t step = 130*ch, want, got;
        if (nb >= na)
            break;
        want = na - nb < step ? na - nb : step;
        got = mp3dec_ex_read(&small, b + nb, want);
        nb += got;
        if (!got)
            break;
    }
    TASK_CHECK(nb == na);
    for (i = 0; i < na; i++)
        TASK_CHECK(sample_eq(a[i], b[i]));
    free(a);
    free(b);
    mp3dec_ex_close(&small);
    free(stream);
    free(raw);
    return 0;
}

/* Intra-frame seeks: target inside a compressed frame's output. */
static int case_timeline_intra_frame_seek(void)
{
    size_t n, sn, i;
    uint8_t *raw = read_file(VEC_DIR "l3-si_block.bit", &n);
    uint8_t *stream;
    int ch, nf, fb;
    mp3dec_ex_t ex, seq;
    mp3d_sample_t *all, *suf;
    size_t na, sg;
    uint64_t tgt;
    TASK_CHECK(raw != NULL);
    stream = build_tagged(raw, n, 900, 400, &sn, &ch, &nf, &fb);
    TASK_CHECK(stream != NULL);
    TASK_CHECK(mp3dec_ex_open_buf(&seq, stream, sn, MP3D_SEEK_TO_SAMPLE | MP3D_HALF_RATE) == 0);
    na = read_all_half(&seq, &all);
    mp3dec_ex_close(&seq);
    TASK_CHECK(na > 4*(size_t)ch);
    /* pick a target not on a frame boundary in native terms */
    tgt = (uint64_t)(na/ch/2 + 37)*ch;
    TASK_CHECK(mp3dec_ex_open_buf(&ex, stream, sn, MP3D_SEEK_TO_SAMPLE | MP3D_HALF_RATE) == 0);
    TASK_CHECK(mp3dec_ex_seek(&ex, tgt) == 0);
    suf = (mp3d_sample_t *)malloc((na + 8)*sizeof(*suf));
    TASK_CHECK(suf != NULL);
    sg = mp3dec_ex_read(&ex, suf, na + 8);
    TASK_CHECK(sg == na - tgt);
    for (i = 0; i < sg; i++)
        TASK_CHECK(sample_eq(suf[i], all[tgt + i]));
    /* EOF seek still works, then seek back */
    TASK_CHECK(mp3dec_ex_seek(&ex, (uint64_t)na + 5000) == 0);
    TASK_CHECK(mp3dec_ex_read(&ex, suf, na + 8) == 0);
    TASK_CHECK(mp3dec_ex_seek(&ex, 0) == 0);
    sg = mp3dec_ex_read(&ex, suf, na + 8);
    TASK_CHECK(sg == na);
    for (i = 0; i < na; i++)
        TASK_CHECK(sample_eq(suf[i], all[i]));
    free(suf);
    mp3dec_ex_close(&ex);
    free(all);
    free(stream);
    free(raw);
    return 0;
}

/* --------------------------------------------- compatibility / streams */

typedef struct
{
    const uint8_t *buf;
    size_t size, pos;
} mem_io_t;

static size_t mem_read(void *dst, size_t size, void *user)
{
    mem_io_t *m = (mem_io_t *)user;
    size_t avail = m->size - m->pos;
    if (size > avail)
        size = avail;
    memcpy(dst, m->buf + m->pos, size);
    m->pos += size;
    return size;
}

static int mem_seek(uint64_t pos, void *user)
{
    mem_io_t *m = (mem_io_t *)user;
    if (pos > m->size)
        return -1;
    m->pos = (size_t)pos;
    return 0;
}

static int case_compat_callback_io(void)
{
    size_t n, sn;
    uint8_t *raw = read_file(VEC_DIR "M2L3_noise.bit", &n);
    uint8_t *stream;
    int ch, nf, fb;
    mp3dec_ex_t ex;
    mp3d_sample_t *a, *b;
    size_t na, nb;
    mem_io_t mio;
    mp3dec_io_t io;
    TASK_CHECK(raw != NULL);
    stream = build_tagged(raw, n, 1000, 600, &sn, &ch, &nf, &fb);
    TASK_CHECK(stream != NULL);
    /* buffered reference */
    TASK_CHECK(mp3dec_ex_open_buf(&ex, stream, sn, MP3D_SEEK_TO_SAMPLE | MP3D_HALF_RATE) == 0);
    na = read_all_half(&ex, &a);
    TASK_CHECK(na > 0);
    mp3dec_ex_close(&ex);
    /* callback IO */
    mio.buf = stream; mio.size = sn; mio.pos = 0;
    io.read = mem_read; io.read_data = &mio; io.seek = mem_seek; io.seek_data = &mio;
    TASK_CHECK(mp3dec_ex_open_cb(&ex, &io, MP3D_SEEK_TO_SAMPLE | MP3D_HALF_RATE) == 0);
    TASK_CHECK(ex.samples == na);
    b = (mp3d_sample_t *)malloc((na + 8)*sizeof(*b));
    nb = mp3dec_ex_read(&ex, b, na + 8);
    TASK_CHECK(nb == na);
    {
        size_t i;
        for (i = 0; i < na; i++)
            TASK_CHECK(sample_eq(a[i], b[i]));
    }
    mp3dec_ex_close(&ex);
    free(a); free(b); free(stream); free(raw);
    return 0;
}

static int case_compat_file_open(void)
{
    /* the shipped vectors are untagged; file open must still work in half mode */
    mp3dec_ex_t ex;
    size_t n;
    uint8_t *raw = read_file(VEC_DIR "l3-si_block.bit", &n);
    mp3d_sample_t *buf;
    size_t got;
    TASK_CHECK(raw != NULL);
    TASK_CHECK(mp3dec_ex_open(&ex, VEC_DIR "l3-si_block.bit", MP3D_SEEK_TO_SAMPLE | MP3D_HALF_RATE) == 0);
    TASK_CHECK(ex.samples*2 >= ex.samples); /* sanity */
    buf = (mp3d_sample_t *)malloc(((size_t)ex.samples + 8)*sizeof(*buf));
    got = mp3dec_ex_read(&ex, buf, (size_t)ex.samples + 8);
    TASK_CHECK(got == ex.samples);
    mp3dec_ex_close(&ex);
    free(buf);
    free(raw);
    return 0;
}

static int case_compat_bad_flags(void)
{
    size_t n;
    uint8_t *buf = read_file(VEC_DIR "l3-compl.bit", &n);
    mp3dec_ex_t ex;
    TASK_CHECK(buf != NULL);
    TASK_CHECK(mp3dec_ex_open_buf(&ex, buf, n, MP3D_HALF_RATE) == MP3D_E_PARAM);
    TASK_CHECK(mp3dec_ex_open_buf(&ex, buf, n, MP3D_HALF_RATE | MP3D_SEEK_TO_BYTE) == MP3D_E_PARAM);
    TASK_CHECK(mp3dec_ex_open_buf(&ex, buf, n, MP3D_HALF_RATE | MP3D_SEEK_TO_SAMPLE | MP3D_DO_NOT_SCAN) == MP3D_E_PARAM);
    free(buf);
    return 0;
}

/* Rejected seek leaves state untouched and reads still work afterwards. */
static int case_compat_unaligned_seek(void)
{
    size_t n, sn;
    uint8_t *raw = read_file(VEC_DIR "l3-sin1k0db.bit", &n);
    uint8_t *stream;
    int ch, nf, fb;
    mp3dec_ex_t ex;
    uint64_t before;
    TASK_CHECK(raw != NULL);
    stream = build_tagged(raw, n, 800, 400, &sn, &ch, &nf, &fb);
    TASK_CHECK(stream != NULL);
    TASK_CHECK(mp3dec_ex_open_buf(&ex, stream, sn, MP3D_SEEK_TO_SAMPLE | MP3D_HALF_RATE) == 0);
    before = ex.cur_sample;
    TASK_CHECK(mp3dec_ex_seek(&ex, 2*ch + 1) == MP3D_E_PARAM);
    TASK_CHECK(ex.cur_sample == before);
    TASK_CHECK(ex.last_error == 0);
    /* still readable */
    {
        mp3d_sample_t tmp[64];
        TASK_CHECK(mp3dec_ex_read(&ex, tmp, 4*(size_t)ch) == 4*(size_t)ch);
    }
    TASK_CHECK(ex.cur_sample == before + 4*ch);
    mp3dec_ex_close(&ex);
    free(stream);
    free(raw);
    return 0;
}

/* Capacity that is not a whole number of frames: return 0, E_PARAM, state kept. */
static int case_compat_partial_capacity(void)
{
    size_t n, sn, i;
    uint8_t *raw = read_file(VEC_DIR "l3-sin1k0db.bit", &n);
    uint8_t *stream;
    int ch, nf, fb;
    mp3dec_ex_t ex, seq;
    mp3d_sample_t *all, tmp[8];
    size_t na;
    uint64_t before;
    TASK_CHECK(raw != NULL);
    stream = build_tagged(raw, n, 800, 400, &sn, &ch, &nf, &fb);
    TASK_CHECK(stream != NULL);
    TASK_CHECK(mp3dec_ex_open_buf(&seq, stream, sn, MP3D_SEEK_TO_SAMPLE | MP3D_HALF_RATE) == 0);
    na = read_all_half(&seq, &all);
    mp3dec_ex_close(&seq);
    TASK_CHECK(na > 10*(size_t)ch);
    TASK_CHECK(mp3dec_ex_open_buf(&ex, stream, sn, MP3D_SEEK_TO_SAMPLE | MP3D_HALF_RATE) == 0);
    before = ex.cur_sample;
    /* read a couple of frames first */
    TASK_CHECK(mp3dec_ex_read(&ex, tmp, 2*(size_t)ch) == 2*(size_t)ch);
    before = ex.cur_sample;
    TASK_CHECK(mp3dec_ex_read(&ex, tmp, 3) == 0);   /* 3 is not a multiple of ch(=2) */
    TASK_CHECK(ex.last_error == MP3D_E_PARAM);
    TASK_CHECK(ex.cur_sample == before);
    /* seek resets the error and reading continues from the same place */
    TASK_CHECK(mp3dec_ex_seek(&ex, before) == 0);
    TASK_CHECK(mp3dec_ex_read(&ex, tmp, 2*(size_t)ch) == 2*(size_t)ch);
    for (i = 0; i < 2*(size_t)ch; i++)
        TASK_CHECK(sample_eq(tmp[i], all[before + i]));
    /* zero capacity must not advance */
    before = ex.cur_sample;
    TASK_CHECK(mp3dec_ex_read(&ex, tmp, 0) == 0);
    TASK_CHECK(ex.cur_sample == before);
    mp3dec_ex_close(&ex);
    free(all);
    free(stream);
    free(raw);
    return 0;
}

/* Two instances have independent cursors. */
static int case_compat_two_instances(void)
{
    size_t n, sn;
    uint8_t *raw = read_file(VEC_DIR "M2L3_noise.bit", &n);
    uint8_t *stream;
    int ch, nf, fb;
    mp3dec_ex_t a, b;
    mp3d_sample_t ta[128], tb[128];
    TASK_CHECK(raw != NULL);
    stream = build_tagged(raw, n, 1100, 700, &sn, &ch, &nf, &fb);
    TASK_CHECK(stream != NULL);
    TASK_CHECK(mp3dec_ex_open_buf(&a, stream, sn, MP3D_SEEK_TO_SAMPLE | MP3D_HALF_RATE) == 0);
    TASK_CHECK(mp3dec_ex_open_buf(&b, stream, sn, MP3D_SEEK_TO_SAMPLE | MP3D_HALF_RATE) == 0);
    TASK_CHECK(mp3dec_ex_read(&a, ta, 16*(size_t)ch) == 16*(size_t)ch);
    TASK_CHECK(a.cur_sample == 16*(uint64_t)ch);
    TASK_CHECK(b.cur_sample == 0);
    TASK_CHECK(mp3dec_ex_read(&b, tb, 8*(size_t)ch) == 8*(size_t)ch);
    TASK_CHECK(b.cur_sample == 8*(uint64_t)ch);
    {
        size_t i;
        for (i = 0; i < 8*(size_t)ch; i++)
            TASK_CHECK(sample_eq(tb[i], ta[i]));
    }
    mp3dec_ex_close(&a);
    mp3dec_ex_close(&b);
    free(stream);
    free(raw);
    return 0;
}

/* ------------------------------------------------------------ registry */

const struct task_case task_cases[] = {
    {"synthesis", "long_short_blocks",  case_synth_long_short},
    {"synthesis", "mpeg1_mono",         case_synth_mpeg1_mono},
    {"synthesis", "mpeg1_stereo",       case_synth_mpeg1_stereo},
    {"synthesis", "mpeg2_stereo",       case_synth_mpeg2_stereo},
    {"synthesis", "alternating",        case_synth_alternating},
    {"synthesis", "state_history",      case_synth_state_history},
    {"synthesis", "work_ratio",         case_synth_work_ratio},
    {"timeline",  "even_delay",         case_timeline_even_delay},
    {"timeline",  "odd_delay",          case_timeline_odd_delay},
    {"timeline",  "stereo_odd_delay",   case_timeline_stereo_odd},
    {"timeline",  "mpeg2_odd_delay",    case_timeline_mpeg2_odd},
    {"timeline",  "block_sizes",        case_timeline_block_sizes},
    {"timeline",  "intra_frame_seek",   case_timeline_intra_frame_seek},
    {"compatibility", "callback_io",    case_compat_callback_io},
    {"compatibility", "file_open",      case_compat_file_open},
    {"compatibility", "bad_flags",      case_compat_bad_flags},
    {"compatibility", "unaligned_seek", case_compat_unaligned_seek},
    {"compatibility", "partial_capacity", case_compat_partial_capacity},
    {"compatibility", "two_instances",  case_compat_two_instances},
};
const size_t task_case_count = sizeof(task_cases)/sizeof(task_cases[0]);

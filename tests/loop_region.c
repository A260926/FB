/*
 * Finite loop region tests for SDL_sound.
 *
 * The WAV fixtures are synthesized here in C. Every looped decode is
 * compared against an independent expansion: the source WAV is decoded once
 * without any loop, its native PCM frames are rearranged in the contract's
 * logical order ([0,end), repeats of [start,end), [end,N)), and the
 * expansion is converted through a fresh SDL_AudioStream of the same
 * configuration. No main() is provided; task_support/driver.c drives the
 * registered cases.
 */

#include <SDL3_sound/SDL_sound.h>
#include "task_support/check.h"
#include "task_support/wave_fixture.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

/* ---------- small dynamic byte buffer ---------------------------------- */

/* The shared driver does not initialize SDL, so each case lazily does. */
static int ensure_sound(void)
{
    static int inited;
    if (!inited)
    {
        if (!SDL_Init(0) || !Sound_Init())
            return 0;
        inited = 1;
    }
    return 1;
}

typedef struct
{
    unsigned char *data;
    size_t len, cap;
} blob;

static int blob_put(blob *b, const void *p, size_t n)
{
    if (b->len + n > b->cap)
    {
        size_t cap = b->cap ? b->cap * 2 : 1024;
        unsigned char *data;
        while (cap < b->len + n)
            cap *= 2;
        data = (unsigned char *) realloc(b->data, cap);
        if (!data)
            return 0;
        b->data = data;
        b->cap = cap;
    }
    memcpy(b->data + b->len, p, n);
    b->len += n;
    return 1;
}

/* ---------- synthesized fixtures --------------------------------------- */

static unsigned char pcm_wav[60000];
static unsigned char adpcm_wav[60000];
static unsigned char mono_pcm_wav[40000];
static unsigned char mono_adpcm_wav[40000];
static unsigned char u8_wav[30000];

/* A second, differently-shaped PCM fixture for resampling checks. */
static size_t make_pcm(unsigned frames, unsigned rate)
{
    return wave_pcm(pcm_wav, frames, rate);
}

static size_t make_adpcm(unsigned blocks, unsigned rate)
{
    return wave_adpcm(adpcm_wav, blocks, rate);
}

/* Hand-built mono 16-bit PCM WAV; asymmetric enough to expose channel bugs. */
static size_t make_mono_pcm(unsigned frames, unsigned rate)
{
    const size_t z = 44 + (size_t) frames * 2;
    unsigned i;

    memset(mono_pcm_wav, 0, z);
    memcpy(mono_pcm_wav, "RIFF", 4);
    wf32(mono_pcm_wav + 4, (unsigned) (z - 8));
    memcpy(mono_pcm_wav + 8, "WAVEfmt ", 8);
    wf32(mono_pcm_wav + 16, 16);
    wf16(mono_pcm_wav + 20, 1);
    wf16(mono_pcm_wav + 22, 1);
    wf32(mono_pcm_wav + 24, rate);
    wf32(mono_pcm_wav + 28, rate * 2);
    wf16(mono_pcm_wav + 32, 2);
    wf16(mono_pcm_wav + 34, 16);
    memcpy(mono_pcm_wav + 36, "data", 4);
    wf32(mono_pcm_wav + 40, frames * 2);
    for (i = 0; i < frames; i++)
        wf16(mono_pcm_wav + 44 + i * 2,
             (unsigned) (int16_t) ((i * 521 + 17) % 26000 - 13000));
    return z;
}

/* Hand-built mono Microsoft ADPCM WAV: 20 frames per 16-byte block. */
static size_t make_mono_adpcm(unsigned blocks, unsigned rate)
{
    static const int coef[7][2] = {
        { 256, 0 }, { 512, -256 }, { 0, 0 }, { 192, 64 },
        { 240, 0 }, { 460, -208 }, { 392, -232 }
    };
    const size_t z = 90 + (size_t) blocks * 16;
    unsigned k, i;

    memset(mono_adpcm_wav, 0, z);
    memcpy(mono_adpcm_wav, "RIFF", 4);
    wf32(mono_adpcm_wav + 4, (unsigned) (z - 8));
    memcpy(mono_adpcm_wav + 8, "WAVEfmt ", 8);
    wf32(mono_adpcm_wav + 16, 50);
    wf16(mono_adpcm_wav + 20, 2);
    wf16(mono_adpcm_wav + 22, 1);
    wf32(mono_adpcm_wav + 24, rate);
    wf32(mono_adpcm_wav + 28, rate * 16 / 20);
    wf16(mono_adpcm_wav + 32, 16);
    wf16(mono_adpcm_wav + 34, 4);
    wf16(mono_adpcm_wav + 36, 16);
    wf16(mono_adpcm_wav + 38, 20);
    wf16(mono_adpcm_wav + 40, 7);
    for (i = 0; i < 7; i++)
    {
        wf16(mono_adpcm_wav + 42 + i * 4, coef[i][0]);
        wf16(mono_adpcm_wav + 44 + i * 4, coef[i][1]);
    }
    memcpy(mono_adpcm_wav + 70, "fact", 4);
    wf32(mono_adpcm_wav + 74, 4);
    wf32(mono_adpcm_wav + 78, blocks * 20);
    memcpy(mono_adpcm_wav + 82, "data", 4);
    wf32(mono_adpcm_wav + 86, blocks * 16);
    for (k = 0; k < blocks; k++)
    {
        unsigned char *v = mono_adpcm_wav + 90 + k * 16;
        v[0] = 0;
        wf16(v + 1, 50 + k);
        wf16(v + 3, 70 + k);
        wf16(v + 5, 900 + k * 23);
        for (i = 7; i < 16; i++)
            v[i] = (unsigned char) ((i * 13 + k * 7) & 0xFF);
    }
    return z;
}

/* Hand-built 8-bit unsigned PCM WAV: a valid WAV the loop layer rejects. */
static size_t make_u8_pcm(unsigned frames, unsigned rate)
{
    const size_t z = 44 + (size_t) frames * 2;
    unsigned i;

    memset(u8_wav, 0, z);
    memcpy(u8_wav, "RIFF", 4);
    wf32(u8_wav + 4, (unsigned) (z - 8));
    memcpy(u8_wav + 8, "WAVEfmt ", 8);
    wf32(u8_wav + 16, 16);
    wf16(u8_wav + 20, 1);
    wf16(u8_wav + 22, 2);
    wf32(u8_wav + 24, rate);
    wf32(u8_wav + 28, rate * 2);
    wf16(u8_wav + 32, 2);
    wf16(u8_wav + 34, 8);
    memcpy(u8_wav + 36, "data", 4);
    wf32(u8_wav + 40, frames * 2);
    for (i = 0; i < frames * 2; i++)
        u8_wav[44 + i] = (unsigned char) ((i * 37 + 11) & 0xFF);
    return z;
}

/* Wrap raw interleaved S16 frames back into a fresh RIFF/WAVE blob. */
static size_t wrap_pcm_wav(blob *b, const short *pcm, unsigned frames,
                           unsigned channels, unsigned rate)
{
    unsigned char hdr[44];
    const size_t data_bytes = (size_t) frames * channels * 2;
    const size_t total = 44 + data_bytes;

    memset(hdr, 0, sizeof hdr);
    memcpy(hdr, "RIFF", 4);
    wf32(hdr + 4, (unsigned) (total - 8));
    memcpy(hdr + 8, "WAVEfmt ", 8);
    wf32(hdr + 16, 16);
    wf16(hdr + 20, 1);
    wf16(hdr + 22, (unsigned) channels);
    wf32(hdr + 24, rate);
    wf32(hdr + 28, rate * channels * 2);
    wf16(hdr + 32, (unsigned) (channels * 2));
    wf16(hdr + 34, 16);
    memcpy(hdr + 36, "data", 4);
    wf32(hdr + 40, (unsigned) data_bytes);

    b->len = 0;
    if (!blob_put(b, hdr, sizeof hdr))
        return 0;
    if (!blob_put(b, pcm, data_bytes))
        return 0;
    return b->len;
}

/* ---------- independent reference expansion ---------------------------- */

/* Decode a WAV blob with no conversion; returns S16 interleaved frames. */
static short *decode_native(const unsigned char *wav, size_t wav_len,
                            unsigned *out_frames, unsigned *out_channels)
{
    Sound_Sample *s;
    blob b = { 0 };
    unsigned frames;

    s = Sound_NewSample(SDL_IOFromConstMem(wav, wav_len), "WAV", NULL, 4096);
    if (s == NULL || s->actual.format != SDL_AUDIO_S16)
    {
        Sound_FreeSample(s);
        return NULL;
    }
    *out_channels = s->actual.channels;

    while (!(s->flags & SOUND_SAMPLEFLAG_EOF))
    {
        unsigned n = Sound_Decode(s);
        if ((s->flags & SOUND_SAMPLEFLAG_ERROR) ||
            (n > 0 && !blob_put(&b, s->buffer, n)))
        {
            Sound_FreeSample(s);
            free(b.data);
            return NULL;
        }
        if (n == 0)
            break;
    }
    Sound_FreeSample(s);

    frames = (unsigned) (b.len / (sizeof (short) * *out_channels));
    *out_frames = frames;
    return (short *) b.data;
}

/* Logical expansion of native S16 frames: [0,end), r*[start,end), [end,N). */
static short *expand_native(const short *src, unsigned n, unsigned channels,
                            unsigned start, unsigned end, unsigned reps,
                            unsigned *out_frames)
{
    const unsigned logical = n + reps * (end - start);
    short *out = (short *) malloc((size_t) logical * channels * sizeof (short));
    unsigned q = 0, k, r;
    if (out == NULL)
        return NULL;

    for (k = 0; k < end; k++, q++)
        memcpy(out + (size_t) q * channels, src + (size_t) k * channels,
               channels * sizeof (short));
    for (r = 0; r < reps; r++)
        for (k = start; k < end; k++, q++)
            memcpy(out + (size_t) q * channels, src + (size_t) k * channels,
                   channels * sizeof (short));
    for (k = end; k < n; k++, q++)
        memcpy(out + (size_t) q * channels, src + (size_t) k * channels,
               channels * sizeof (short));

    if (q != logical)
    {
        free(out);
        return NULL;
    }
    *out_frames = logical;
    return out;
}

/* Convert an S16 expansion through a fresh stream; returns f32 interleaved. */
static float *convert_to_f32(const short *pcm, unsigned frames,
                             unsigned channels, unsigned rate,
                             unsigned out_rate, unsigned *out_frames)
{
    blob wav = { 0 }, out = { 0 };
    Sound_Sample *s;
    SDL_AudioSpec want;
    size_t wav_len;

    wav_len = wrap_pcm_wav(&wav, pcm, frames, channels, rate);
    if (wav_len == 0)
        return NULL;

    memset(&want, 0, sizeof want);
    want.format = SDL_AUDIO_F32;
    want.channels = 2;
    want.freq = (int) out_rate;

    s = Sound_NewSample(SDL_IOFromConstMem(wav.data, wav.len), "WAV", &want, 8192);
    if (s == NULL)
    {
        free(wav.data);
        return NULL;
    }
    while (!(s->flags & SOUND_SAMPLEFLAG_EOF))
    {
        unsigned n = Sound_Decode(s);
        if ((s->flags & SOUND_SAMPLEFLAG_ERROR) ||
            (n > 0 && !blob_put(&out, s->buffer, n)))
        {
            Sound_FreeSample(s);
            free(wav.data);
            free(out.data);
            return NULL;
        }
        if (n == 0)
            break;
    }
    Sound_FreeSample(s);
    free(wav.data);

    *out_frames = (unsigned) (out.len / (2 * sizeof (float)));
    return (float *) out.data;
}
/* Pull every remaining byte out of a (looped) sample. */
static int drain(Sound_Sample *s, blob *out)
{
    while (!(s->flags & SOUND_SAMPLEFLAG_EOF))
    {
        unsigned n = Sound_Decode(s);
        if (s->flags & SOUND_SAMPLEFLAG_ERROR)
            return 0;
        if (n == 0)
            break;
        if (!blob_put(out, s->buffer, n))
            return 0;
    }
    return 1;
}

/* ---------- helpers ----------------------------------------------------- */

static Sound_Sample *open_looped(const unsigned char *wav, size_t wav_len,
                                 const SDL_AudioSpec *want, unsigned bufbytes,
                                 Uint64 start, Uint64 end, Uint32 reps)
{
    Sound_Sample *s = Sound_NewSample(
        SDL_IOFromConstMem(wav, wav_len), "WAV", want, bufbytes);
    if (s == NULL || !Sound_SetLoop(s, start, end, reps))
        return NULL;
    return s;
}

static SDL_AudioSpec *native_want(void)
{
    static SDL_AudioSpec want;
    static int inited;
    if (!inited)
    {
        memset(&want, 0, sizeof want);
        want.format = SDL_AUDIO_S16;
        want.channels = 2;
        want.freq = 32000;
        inited = 1;
    }
    return &want;
}

static SDL_AudioSpec mono_want_native(unsigned rate)
{
    SDL_AudioSpec want;
    memset(&want, 0, sizeof want);
    want.format = SDL_AUDIO_S16;
    want.channels = 1;
    want.freq = (int) rate;
    return want;
}

static int exact_s16(const short *got, const short *ref, size_t frames,
                     unsigned channels)
{
    size_t i;
    for (i = 0; i < frames * channels; i++)
        TASK_CHECK(got[i] == ref[i]);
    return 1;
}

static int close_f32(const float *got, const float *ref, size_t frames)
{
    size_t i;
    for (i = 0; i < frames * 2; i++)
        TASK_CHECK(fabs((double) got[i] - (double) ref[i]) <= 3e-5);
    return 1;
}

/* Contract mapping, re-derived independently of the library. */
static Uint64 map_source(Uint64 q, Uint64 start, Uint64 end, Uint32 reps,
                         Uint64 n)
{
    Uint64 len = end - start;
    if (q < end)
        return q;
    if (q < end + (Uint64) reps * len)
        return start + (q - end) % len;
    (void) n;
    return q - (Uint64) reps * len;
}

static Uint32 map_remaining(Uint64 q, Uint64 start, Uint64 end, Uint32 reps)
{
    Uint64 len = end - start;
    (void) start;
    if (q < end)
        return reps;
    if (q < end + (Uint64) reps * len)
        return reps - (Uint32) ((q - end) / len);
    return 0;
}

/* ======================================================================= */
/* native group: no conversion, exact S16 equality                         */
/* ======================================================================= */

static int run_pcm_inner_region(void)
{
    if (!ensure_sound()) return 1;
    size_t wav_len = make_pcm(120, 32000);
    unsigned n, ch, logical, rframes;
    short *src = decode_native(pcm_wav, (unsigned) wav_len, &n, &ch);
    TASK_CHECK(src != NULL);
    short *ref = expand_native(src, n, ch, 17, 73, 3, &logical);
    TASK_CHECK(ref != NULL);
    /* Read sizes 1, 7, 113 frames, rotating through them. */
    const unsigned read_frames[3] = { 1, 7, 113 };
    Sound_Sample *s = open_looped(pcm_wav, wav_len, native_want(), 4, 17, 73, 3);
    blob out = { 0 };
    unsigned idx = 0, delivered = 0;
    Sound_LoopPosition pos;

    TASK_CHECK(s != NULL);
    TASK_CHECK(Sound_GetLoopPosition(s, &pos));
    TASK_CHECK(pos.logical_frame == 0 && pos.output_frame == 0 &&
               pos.remaining_repeats == 3 && pos.source_frame == 0);

    while (!(s->flags & SOUND_SAMPLEFLAG_EOF))
    {
        unsigned k = read_frames[idx++ % 3];
        TASK_CHECK(Sound_SetBufferSize(s, k * 4));
        {
            unsigned z = Sound_Decode(s);
            TASK_CHECK(!(s->flags & SOUND_SAMPLEFLAG_ERROR));
            if (z == 0)
                break;
            TASK_CHECK(blob_put(&out, s->buffer, z));
            delivered += z / 4;
            TASK_CHECK(Sound_GetLoopPosition(s, &pos));
            TASK_CHECK(pos.output_frame == delivered);
            TASK_CHECK(pos.logical_frame == (Uint64) delivered);
            TASK_CHECK(pos.source_frame ==
                       map_source(delivered, 17, 73, 3, n));
            TASK_CHECK(pos.remaining_repeats ==
                       map_remaining(delivered, 17, 73, 3));
        }
    }

    rframes = (unsigned) (out.len / (2 * ch));
    TASK_CHECK(rframes == logical);
    TASK_CHECK(exact_s16((short *) out.data, ref, logical, ch));
    Sound_FreeSample(s);
    free(out.data);
    free(ref);
    free(src);
    return 0;
}

static int run_pcm_one_frame_region(void)
{
    if (!ensure_sound()) return 1;
    size_t wav_len = make_pcm(90, 32000);
    unsigned n, ch, logical, rframes;
    short *src = decode_native(pcm_wav, (unsigned) wav_len, &n, &ch);
    TASK_CHECK(src != NULL);
    short *ref = expand_native(src, n, ch, 40, 41, 4, &logical);
    TASK_CHECK(ref != NULL);
    Sound_Sample *s = open_looped(pcm_wav, wav_len, native_want(), 28, 40, 41, 4);
    blob out = { 0 };

    TASK_CHECK(s != NULL);
    TASK_CHECK(drain(s, &out));
    rframes = (unsigned) (out.len / (2 * ch));
    TASK_CHECK(rframes == logical);
    TASK_CHECK(exact_s16((short *) out.data, ref, logical, ch));
    Sound_FreeSample(s);
    free(out.data);
    free(ref);
    free(src);
    return 0;
}

static int run_pcm_whole_and_edges(void)
{
    if (!ensure_sound()) return 1;
    size_t wav_len = make_pcm(80, 32000);
    unsigned n, ch, logical, rframes;
    /* Region covering the whole material, and one ending one frame early. */
    short *src = decode_native(pcm_wav, (unsigned) wav_len, &n, &ch);
    TASK_CHECK(src != NULL);
    short *ref = expand_native(src, n, ch, 0, n, 2, &logical);
    TASK_CHECK(ref != NULL);
    Sound_Sample *s = open_looped(pcm_wav, wav_len, native_want(), 64, 0, n, 2);
    blob out = { 0 };
    Sound_LoopPosition pos;

    TASK_CHECK(s != NULL);
    TASK_CHECK(drain(s, &out));
    rframes = (unsigned) (out.len / (2 * ch));
    TASK_CHECK(rframes == logical);
    TASK_CHECK(exact_s16((short *) out.data, ref, logical, ch));
    TASK_CHECK(Sound_GetLoopPosition(s, &pos));
    TASK_CHECK(pos.logical_frame == logical && pos.remaining_repeats == 0);
    Sound_FreeSample(s);
    free(out.data);
    free(ref);

    free(src);
    src = decode_native(pcm_wav, (unsigned) wav_len, &n, &ch);
    TASK_CHECK(src != NULL);
    ref = expand_native(src, n, ch, 0, n - 1, 1, &logical);
    TASK_CHECK(ref != NULL);
    s = open_looped(pcm_wav, wav_len, native_want(), 64, 0, n - 1, 1);
    memset(&out, 0, sizeof out);
    TASK_CHECK(s != NULL);
    TASK_CHECK(drain(s, &out));
    rframes = (unsigned) (out.len / (2 * ch));
    TASK_CHECK(rframes == logical);
    TASK_CHECK(exact_s16((short *) out.data, ref, logical, ch));
    Sound_FreeSample(s);
    free(out.data);
    free(ref);
    free(src);
    return 0;
}

static int run_pcm_zero_repeats(void)
{
    if (!ensure_sound()) return 1;
    size_t wav_len = make_pcm(100, 32000);
    unsigned n, ch, logical, rframes;
    short *src = decode_native(pcm_wav, (unsigned) wav_len, &n, &ch);
    TASK_CHECK(src != NULL);
    short *ref = expand_native(src, n, ch, 20, 60, 0, &logical);
    TASK_CHECK(ref != NULL);
    Sound_Sample *s = open_looped(pcm_wav, wav_len, native_want(), 40, 20, 60, 0);
    blob out = { 0 };
    Sound_LoopPosition pos;

    TASK_CHECK(s != NULL);
    TASK_CHECK(logical == n);
    TASK_CHECK(drain(s, &out));
    rframes = (unsigned) (out.len / (2 * ch));
    TASK_CHECK(rframes == n);
    TASK_CHECK(exact_s16((short *) out.data, ref, n, ch));
    TASK_CHECK(Sound_GetLoopPosition(s, &pos));
    TASK_CHECK(pos.logical_frame == n && pos.remaining_repeats == 0);
    Sound_FreeSample(s);
    free(out.data);
    free(ref);
    free(src);
    return 0;
}

static int run_pcm_resize_no_loss(void)
{
    if (!ensure_sound()) return 1;
    size_t wav_len = make_pcm(130, 32000);
    unsigned n, ch, logical, rframes;
    short *src = decode_native(pcm_wav, (unsigned) wav_len, &n, &ch);
    TASK_CHECK(src != NULL);
    short *ref = expand_native(src, n, ch, 11, 97, 2, &logical);
    TASK_CHECK(ref != NULL);
    Sound_Sample *s = open_looped(pcm_wav, wav_len, native_want(), 16, 11, 97, 2);
    blob out = { 0 };
    Sound_LoopPosition pos;
    const unsigned sizes[4] = { 4, 12, 100, 28 };
    unsigned iter = 0, before_remaining = 2;

    TASK_CHECK(s != NULL);
    while (!(s->flags & SOUND_SAMPLEFLAG_EOF))
    {
        TASK_CHECK(Sound_SetBufferSize(s, sizes[iter++ % 4]));
        {
            unsigned z = Sound_Decode(s);
            TASK_CHECK(!(s->flags & SOUND_SAMPLEFLAG_ERROR));
            if (z == 0)
                break;
            TASK_CHECK(blob_put(&out, s->buffer, z));
        }
        TASK_CHECK(Sound_GetLoopPosition(s, &pos));
        TASK_CHECK(pos.remaining_repeats <= before_remaining);
        before_remaining = (unsigned) pos.remaining_repeats;
    }
    rframes = (unsigned) (out.len / (2 * ch));
    TASK_CHECK(rframes == logical);
    TASK_CHECK(exact_s16((short *) out.data, ref, logical, ch));
    Sound_FreeSample(s);
    free(out.data);
    free(ref);
    free(src);
    return 0;
}

static int run_adpcm_inner_region(void)
{
    if (!ensure_sound()) return 1;
    size_t wav_len = make_adpcm(10, 32000);  /* 200 frames, stereo */
    unsigned n, ch, logical, rframes;
    short *src = decode_native(adpcm_wav, (unsigned) wav_len, &n, &ch);
    TASK_CHECK(src != NULL);
    /* Both endpoints deliberately land inside blocks. */
    short *ref = expand_native(src, n, ch, 7, 173, 2, &logical);
    TASK_CHECK(ref != NULL);
    Sound_Sample *s = open_looped(adpcm_wav, wav_len, native_want(), 52, 7, 173, 2);
    blob out = { 0 };

    TASK_CHECK(s != NULL);
    TASK_CHECK(drain(s, &out));
    rframes = (unsigned) (out.len / (2 * ch));
    TASK_CHECK(rframes == logical);
    TASK_CHECK(exact_s16((short *) out.data, ref, logical, ch));
    Sound_FreeSample(s);
    free(out.data);
    free(ref);
    free(src);
    return 0;
}

static int run_adpcm_tiny_regions(void)
{
    if (!ensure_sound()) return 1;
    size_t wav_len = make_adpcm(8, 32000);  /* 160 frames */
    unsigned n, ch, logical, rframes;
    short *src = decode_native(adpcm_wav, (unsigned) wav_len, &n, &ch);
    TASK_CHECK(src != NULL);
    /* One-frame region fully inside a block. */
    short *ref = expand_native(src, n, ch, 33, 34, 3, &logical);
    TASK_CHECK(ref != NULL);
    Sound_Sample *s = open_looped(adpcm_wav, wav_len, native_want(), 24, 33, 34, 3);
    blob out = { 0 };
    TASK_CHECK(s != NULL);
    TASK_CHECK(drain(s, &out));
    rframes = (unsigned) (out.len / (2 * ch));
    TASK_CHECK(rframes == logical);
    TASK_CHECK(exact_s16((short *) out.data, ref, logical, ch));
    Sound_FreeSample(s);
    free(out.data);
    free(ref);

    /* First frame of the material as a region. */
    out.data = NULL; out.len = out.cap = 0;
    ref = expand_native(src, n, ch, 0, 1, 2, &logical);
    TASK_CHECK(ref != NULL);
    s = open_looped(adpcm_wav, wav_len, native_want(), 24, 0, 1, 2);
    TASK_CHECK(s != NULL);
    TASK_CHECK(drain(s, &out));
    rframes = (unsigned) (out.len / (2 * ch));
    TASK_CHECK(rframes == logical);
    TASK_CHECK(exact_s16((short *) out.data, ref, logical, ch));
    Sound_FreeSample(s);
    free(out.data);
    free(ref);
    free(src);
    return 0;
}

static int run_adpcm_block_edges_and_tail(void)
{
    if (!ensure_sound()) return 1;
    size_t wav_len = make_adpcm(10, 32000);  /* 200 frames, block = 20 */
    unsigned n, ch, logical, rframes;
    short *src = decode_native(adpcm_wav, (unsigned) wav_len, &n, &ch);
    TASK_CHECK(src != NULL);
    /* Block-aligned endpoints. */
    short *ref = expand_native(src, n, ch, 20, 180, 2, &logical);
    TASK_CHECK(ref != NULL);
    Sound_Sample *s = open_looped(adpcm_wav, wav_len, native_want(), 80, 20, 180, 2);
    blob out = { 0 };
    TASK_CHECK(s != NULL);
    TASK_CHECK(drain(s, &out));
    rframes = (unsigned) (out.len / (2 * ch));
    TASK_CHECK(rframes == logical);
    TASK_CHECK(exact_s16((short *) out.data, ref, logical, ch));
    Sound_FreeSample(s);
    free(out.data);
    free(ref);

    /* Short region with a real tail. */
    out.data = NULL; out.len = out.cap = 0;
    ref = expand_native(src, n, ch, 5, 30, 2, &logical);
    TASK_CHECK(ref != NULL);
    s = open_looped(adpcm_wav, wav_len, native_want(), 36, 5, 30, 2);
    TASK_CHECK(s != NULL);
    TASK_CHECK(drain(s, &out));
    rframes = (unsigned) (out.len / (2 * ch));
    TASK_CHECK(rframes == logical);
    TASK_CHECK(exact_s16((short *) out.data, ref, logical, ch));
    Sound_FreeSample(s);
    free(out.data);
    free(ref);
    free(src);
    return 0;
}

static int run_decode_all(void)
{
    if (!ensure_sound()) return 1;
    size_t wav_len = make_pcm(110, 32000);
    unsigned n, ch, logical, rframes;
    short *src = decode_native(pcm_wav, (unsigned) wav_len, &n, &ch);
    TASK_CHECK(src != NULL);
    short *ref = expand_native(src, n, ch, 13, 88, 3, &logical);
    TASK_CHECK(ref != NULL);
    Sound_Sample *s = open_looped(pcm_wav, wav_len, native_want(), 32, 13, 88, 3);
    unsigned total;

    TASK_CHECK(s != NULL);
    total = Sound_DecodeAll(s);
    TASK_CHECK((s->flags & SOUND_SAMPLEFLAG_EOF) != 0);
    TASK_CHECK(!(s->flags & SOUND_SAMPLEFLAG_ERROR));
    rframes = total / (2 * ch);
    TASK_CHECK(rframes == logical);
    TASK_CHECK(exact_s16((short *) s->buffer, ref, logical, ch));
    Sound_FreeSample(s);
    free(ref);
    free(src);
    return 0;
}

static int run_mono_pcm_region(void)
{
    if (!ensure_sound()) return 1;
    size_t wav_len = make_mono_pcm(96, 32000);
    SDL_AudioSpec want = mono_want_native(32000);
    unsigned n, ch, logical, rframes;
    short *src = decode_native(mono_pcm_wav, (unsigned) wav_len, &n, &ch);
    TASK_CHECK(src != NULL);
    short *ref;
    Sound_Sample *s;
    blob out = { 0 };

    TASK_CHECK(ch == 1);
    ref = expand_native(src, n, ch, 6, 71, 2, &logical);
    TASK_CHECK(ref != NULL);
    s = open_looped(mono_pcm_wav, wav_len, &want, 14, 6, 71, 2);
    TASK_CHECK(s != NULL);
    TASK_CHECK(drain(s, &out));
    rframes = (unsigned) (out.len / (sizeof (short) * ch));
    TASK_CHECK(rframes == logical);
    TASK_CHECK(exact_s16((short *) out.data, ref, logical, ch));
    Sound_FreeSample(s);
    free(out.data);
    free(ref);
    free(src);
    return 0;
}

static int run_mono_adpcm_region(void)
{
    if (!ensure_sound()) return 1;
    size_t wav_len = make_mono_adpcm(9, 32000);  /* 180 frames, block = 20 */
    SDL_AudioSpec want = mono_want_native(32000);
    unsigned n, ch, logical, rframes;
    short *src = decode_native(mono_adpcm_wav, (unsigned) wav_len, &n, &ch);
    TASK_CHECK(src != NULL);
    short *ref;
    Sound_Sample *s;
    blob out = { 0 };

    TASK_CHECK(ch == 1);
    /* Endpoints inside blocks on both sides of a block boundary. */
    ref = expand_native(src, n, ch, 13, 87, 3, &logical);
    TASK_CHECK(ref != NULL);
    s = open_looped(mono_adpcm_wav, wav_len, &want, 26, 13, 87, 3);
    TASK_CHECK(s != NULL);
    TASK_CHECK(drain(s, &out));
    rframes = (unsigned) (out.len / (sizeof (short) * ch));
    TASK_CHECK(rframes == logical);
    TASK_CHECK(exact_s16((short *) out.data, ref, logical, ch));
    Sound_FreeSample(s);
    free(out.data);
    free(ref);
    free(src);
    return 0;
}

static int run_unsupported_format_rejected(void)
{
    if (!ensure_sound()) return 1;
    size_t wav_len = make_u8_pcm(80, 32000);
    Sound_Sample *s = Sound_NewSample(
        SDL_IOFromConstMem(u8_wav, wav_len), "WAV", native_want(), 40);
    Sound_LoopPosition pos;

    TASK_CHECK(s != NULL);
    TASK_CHECK(!Sound_SetLoop(s, 5, 50, 1));
    TASK_CHECK(Sound_GetError() != NULL);

    /* Rejection leaves no scene behind. */
    TASK_CHECK(!Sound_GetLoopPosition(s, &pos));
    TASK_CHECK(!Sound_SeekLoopFrame(s, 0));

    /* Plain decoding of the rejected sample still follows the old path. */
    {
        blob out = { 0 };
        TASK_CHECK(drain(s, &out));
        TASK_CHECK(out.len == (size_t) 80 * 2 * 2);  /* u8 upmixed to s16 */
        free(out.data);
    }
    Sound_FreeSample(s);
    return 0;
}

/* ======================================================================= */
/* converted group: SDL_AudioStream resampling, f32 tolerance 3e-5         */
/* ======================================================================= */

static SDL_AudioSpec make_want(int rate)
{
    SDL_AudioSpec want;
    memset(&want, 0, sizeof want);
    want.format = SDL_AUDIO_F32;
    want.channels = 2;
    want.freq = rate;
    return want;
}

/* Full converted comparison against a one-shot expanded reference. */
static int converted_case(const unsigned char *wav, size_t wav_len,
                          unsigned in_rate, unsigned out_rate,
                          unsigned start, unsigned end, unsigned reps,
                          unsigned bufbytes)
{
    unsigned n, ch, logical, ref_frames, got_frames;
    short *src = decode_native(wav, (unsigned) wav_len, &n, &ch);
    TASK_CHECK(src != NULL);
    short *expanded = expand_native(src, n, ch, start, end, reps, &logical);
    TASK_CHECK(expanded != NULL);
    float *ref = convert_to_f32(expanded, logical, ch, in_rate, out_rate,
                                &ref_frames);
    TASK_CHECK(ref != NULL);
    SDL_AudioSpec want = make_want((int) out_rate);
    Sound_Sample *s = open_looped(wav, wav_len, &want, bufbytes,
                                  start, end, reps);
    blob out = { 0 };

    TASK_CHECK(s != NULL);
    TASK_CHECK(drain(s, &out));
    got_frames = (unsigned) (out.len / (2 * sizeof (float)));
    TASK_CHECK(got_frames == ref_frames);
    TASK_CHECK(close_f32((float *) out.data, ref, ref_frames));
    Sound_FreeSample(s);
    free(out.data);
    free(ref);
    free(expanded);
    free(src);
    return 0;
}

static int run_pcm_441_to_48(void)
{
    if (!ensure_sound()) return 1;
    size_t wav_len = make_pcm(200, 44100);
    return converted_case(pcm_wav, wav_len, 44100, 48000, 13, 151, 2, 512);
}

static int run_pcm_320_to_48_odd_reads(void)
{
    if (!ensure_sound()) return 1;
    size_t wav_len = make_pcm(160, 32000);
    /* Desired frame is 8 bytes (stereo f32): 1, 7 and 113 frame reads. */
    const unsigned buf_frames[3] = { 1, 7, 113 };
    unsigned n, ch, logical, ref_frames, got_frames, idx = 0;
    short *src = decode_native(pcm_wav, (unsigned) wav_len, &n, &ch);
    TASK_CHECK(src != NULL);
    short *expanded = expand_native(src, n, ch, 9, 99, 3, &logical);
    TASK_CHECK(expanded != NULL);
    float *ref = convert_to_f32(expanded, logical, ch, 32000, 48000,
                                &ref_frames);
    TASK_CHECK(ref != NULL);
    SDL_AudioSpec want = make_want(48000);
    Sound_Sample *s = open_looped(pcm_wav, wav_len, &want, 8, 9, 99, 3);
    blob out = { 0 };

    TASK_CHECK(s != NULL);
    while (!(s->flags & SOUND_SAMPLEFLAG_EOF))
    {
        unsigned k = buf_frames[idx++ % 3];
        TASK_CHECK(Sound_SetBufferSize(s, k * 8));
        {
            unsigned z = Sound_Decode(s);
            TASK_CHECK(!(s->flags & SOUND_SAMPLEFLAG_ERROR));
            if (z == 0)
                break;
            TASK_CHECK(blob_put(&out, s->buffer, z));
        }
    }
    got_frames = (unsigned) (out.len / (2 * sizeof (float)));
    TASK_CHECK(got_frames == ref_frames);
    TASK_CHECK(close_f32((float *) out.data, ref, ref_frames));
    Sound_FreeSample(s);
    free(out.data);
    free(ref);
    free(expanded);
    free(src);
    return 0;
}

static int run_adpcm_441_to_48(void)
{
    if (!ensure_sound()) return 1;
    size_t wav_len = make_adpcm(12, 44100);  /* 240 frames */
    return converted_case(adpcm_wav, wav_len, 44100, 48000, 3, 201, 2, 256);
}

static int run_adpcm_320_to_48(void)
{
    if (!ensure_sound()) return 1;
    size_t wav_len = make_adpcm(8, 32000);  /* 160 frames */
    return converted_case(adpcm_wav, wav_len, 32000, 48000, 11, 140, 3, 192);
}

static int run_converted_clock_and_resize(void)
{
    if (!ensure_sound()) return 1;
    size_t wav_len = make_pcm(140, 32000);
    const unsigned start = 7, end = 101, reps = 2;
    unsigned n, ch, logical, ref_frames, got_frames;
    short *src = decode_native(pcm_wav, (unsigned) wav_len, &n, &ch);
    TASK_CHECK(src != NULL);
    short *expanded = expand_native(src, n, ch, start, end, reps, &logical);
    TASK_CHECK(expanded != NULL);
    float *ref = convert_to_f32(expanded, logical, ch, 32000, 48000,
                                &ref_frames);
    TASK_CHECK(ref != NULL);
    SDL_AudioSpec want = make_want(48000);
    Sound_Sample *s = open_looped(pcm_wav, wav_len, &want, 64,
                                  start, end, reps);
    blob out = { 0 };
    Sound_LoopPosition pos;
    Uint64 delivered = 0;
    Uint64 rem = 0, expect_q;
    const unsigned sizes[3] = { 24, 128, 40 };
    unsigned iter = 0;

    TASK_CHECK(s != NULL);
    while (!(s->flags & SOUND_SAMPLEFLAG_EOF))
    {
        TASK_CHECK(Sound_SetBufferSize(s, sizes[iter++ % 3]));
        {
            unsigned z = Sound_Decode(s);
            TASK_CHECK(!(s->flags & SOUND_SAMPLEFLAG_ERROR));
            if (z == 0)
                break;
            TASK_CHECK(blob_put(&out, s->buffer, z));
            delivered += z / 8;
        }
        TASK_CHECK(Sound_GetLoopPosition(s, &pos));
        TASK_CHECK(pos.output_frame == delivered);
        /* Exact integer clock: floor(delivered * 32000 / 48000). */
        expect_q = (delivered * 2) / 3;
        if (expect_q > logical)
            expect_q = logical;
        TASK_CHECK(pos.logical_frame == expect_q);
        TASK_CHECK(pos.source_frame ==
                   map_source(expect_q, start, end, reps, n));
        TASK_CHECK(pos.remaining_repeats ==
                   map_remaining(expect_q, start, end, reps));
        rem = pos.logical_frame;
    }
    TASK_CHECK(rem == logical);
    got_frames = (unsigned) (out.len / (2 * sizeof (float)));
    TASK_CHECK(got_frames == ref_frames);
    TASK_CHECK(close_f32((float *) out.data, ref, ref_frames));
    Sound_FreeSample(s);
    free(out.data);
    free(ref);
    free(expanded);
    free(src);
    return 0;
}

/* ======================================================================= */
/* seek group                                                              */
/* ======================================================================= */

static int run_seek_native_suffix(void)
{
    if (!ensure_sound()) return 1;
    size_t wav_len = make_pcm(120, 32000);
    const unsigned start = 17, end = 73, reps = 3;
    unsigned n, ch, logical;
    short *src = decode_native(pcm_wav, (unsigned) wav_len, &n, &ch);
    TASK_CHECK(src != NULL);
    short *expanded = expand_native(src, n, ch, start, end, reps, &logical);
    TASK_CHECK(expanded != NULL);
    Sound_Sample *s = open_looped(pcm_wav, wav_len, native_want(), 32,
                                  start, end, reps);
    blob out = { 0 };
    Sound_LoopPosition pos;
    const Uint64 target = 95;
    unsigned got;

    TASK_CHECK(s != NULL);
    TASK_CHECK(blob_put(&out, s->buffer, Sound_Decode(s)));  /* warm up */
    TASK_CHECK(Sound_SeekLoopFrame(s, target));
    TASK_CHECK(Sound_GetLoopPosition(s, &pos));
    TASK_CHECK(pos.logical_frame == target);
    TASK_CHECK(pos.output_frame == 0);
    TASK_CHECK(pos.source_frame == map_source(target, start, end, reps, n));
    TASK_CHECK(pos.remaining_repeats ==
               map_remaining(target, start, end, reps));

    out.len = 0;  /* discard pre-seek audio */
    TASK_CHECK(drain(s, &out));
    got = (unsigned) (out.len / (2 * ch));
    TASK_CHECK(got == logical - target);
    TASK_CHECK(exact_s16((short *) out.data,
                         expanded + target * ch, got, ch));
    Sound_FreeSample(s);
    free(out.data);
    free(expanded);
    free(src);
    return 0;
}

static int run_seek_with_readahead(void)
{
    if (!ensure_sound()) return 1;
    /* Converted stream keeps readahead; seeking must drop it and restart
       with zero filter history. */
    size_t wav_len = make_pcm(150, 32000);
    const unsigned start = 9, end = 110, reps = 2;
    unsigned n, ch, logical, suffix_frames, got_frames, ref_frames;
    short *src = decode_native(pcm_wav, (unsigned) wav_len, &n, &ch);
    TASK_CHECK(src != NULL);
    short *expanded = expand_native(src, n, ch, start, end, reps, &logical);
    TASK_CHECK(expanded != NULL);
    SDL_AudioSpec want = make_want(48000);
    Sound_Sample *s = open_looped(pcm_wav, wav_len, &want, 256,
                                  start, end, reps);
    const Uint64 target = 60;
    short *suffix_native;
    float *suffix_ref;
    blob out = { 0 };
    Sound_LoopPosition pos;

    TASK_CHECK(s != NULL);
    (void) Sound_Decode(s);  /* queue converted data inside the stream */
    TASK_CHECK(Sound_SeekLoopFrame(s, target));
    TASK_CHECK(Sound_GetLoopPosition(s, &pos));
    TASK_CHECK(pos.logical_frame == target && pos.output_frame == 0);

    TASK_CHECK(drain(s, &out));
    got_frames = (unsigned) (out.len / (2 * sizeof (float)));

    suffix_frames = logical - (unsigned) target;
    suffix_native = (short *) malloc((size_t) suffix_frames * ch * sizeof (short));
    TASK_CHECK(suffix_native != NULL);
    memcpy(suffix_native, expanded + target * ch,
           (size_t) suffix_frames * ch * sizeof (short));
    suffix_ref = convert_to_f32(suffix_native, suffix_frames, ch,
                                32000, 48000, &ref_frames);
    TASK_CHECK(suffix_ref != NULL);
    TASK_CHECK(got_frames == ref_frames);
    TASK_CHECK(close_f32((float *) out.data, suffix_ref, ref_frames));
    Sound_FreeSample(s);
    free(suffix_ref);
    free(suffix_native);
    free(out.data);
    free(expanded);
    free(src);
    return 0;
}

static int run_seek_after_eof_and_endpoint(void)
{
    if (!ensure_sound()) return 1;
    size_t wav_len = make_adpcm(8, 32000);  /* 160 frames */
    const unsigned start = 5, end = 130, reps = 2;
    unsigned n, ch, logical;
    short *src = decode_native(adpcm_wav, (unsigned) wav_len, &n, &ch);
    TASK_CHECK(src != NULL);
    short *expanded = expand_native(src, n, ch, start, end, reps, &logical);
    TASK_CHECK(expanded != NULL);
    Sound_Sample *s = open_looped(adpcm_wav, wav_len, native_want(), 48,
                                  start, end, reps);
    blob out = { 0 };
    Sound_LoopPosition pos;
    unsigned got;

    TASK_CHECK(s != NULL);
    TASK_CHECK(drain(s, &out));
    TASK_CHECK((s->flags & SOUND_SAMPLEFLAG_EOF) != 0);

    /* Seek back to zero after EOF. */
    TASK_CHECK(Sound_SeekLoopFrame(s, 0));
    TASK_CHECK(Sound_GetLoopPosition(s, &pos));
    TASK_CHECK(pos.logical_frame == 0 && pos.output_frame == 0 &&
               pos.remaining_repeats == reps);
    out.len = 0;
    TASK_CHECK(drain(s, &out));
    got = (unsigned) (out.len / (2 * ch));
    TASK_CHECK(got == logical);
    TASK_CHECK(exact_s16((short *) out.data, expanded, logical, ch));

    /* Seek to the logical endpoint: legal, immediately EOF. */
    TASK_CHECK(Sound_SeekLoopFrame(s, logical));
    TASK_CHECK(Sound_GetLoopPosition(s, &pos));
    TASK_CHECK(pos.logical_frame == logical);
    TASK_CHECK(Sound_Decode(s) == 0);
    TASK_CHECK((s->flags & SOUND_SAMPLEFLAG_EOF) != 0);
    Sound_FreeSample(s);
    free(out.data);
    free(expanded);
    free(src);
    return 0;
}

static int run_seek_out_of_range_keeps_scene(void)
{
    if (!ensure_sound()) return 1;
    size_t wav_len = make_pcm(100, 32000);
    const unsigned start = 10, end = 80, reps = 2;
    unsigned n, ch, logical;
    short *src = decode_native(pcm_wav, (unsigned) wav_len, &n, &ch);
    TASK_CHECK(src != NULL);
    short *expanded = expand_native(src, n, ch, start, end, reps, &logical);
    TASK_CHECK(expanded != NULL);
    Sound_Sample *s = open_looped(pcm_wav, wav_len, native_want(), 24,
                                  start, end, reps);
    Sound_LoopPosition before, after;
    blob out = { 0 };
    unsigned got;

    TASK_CHECK(s != NULL);
    (void) Sound_Decode(s);
    TASK_CHECK(Sound_GetLoopPosition(s, &before));

    TASK_CHECK(!Sound_SeekLoopFrame(s, logical + 1));
    TASK_CHECK(Sound_GetError() != NULL);
    TASK_CHECK(Sound_GetLoopPosition(s, &after));
    TASK_CHECK(after.logical_frame == before.logical_frame);
    TASK_CHECK(after.output_frame == before.output_frame);
    TASK_CHECK(after.remaining_repeats == before.remaining_repeats);

    /* Scene still plays correctly from where it was. */
    TASK_CHECK(drain(s, &out));
    got = (unsigned) (out.len / (2 * ch));
    TASK_CHECK(got == logical - (unsigned) before.logical_frame);
    TASK_CHECK(exact_s16((short *) out.data,
                         expanded + before.logical_frame * ch, got, ch));
    Sound_FreeSample(s);
    free(out.data);
    free(expanded);
    free(src);
    return 0;
}

/* --- injectable SDL_IOStream so a backend seek can be failed ------------ */

typedef struct
{
    const unsigned char *data;
    size_t size, pos;
    int fail_seeks;
} fail_io;

static Sint64 SDLCALL fail_size(void *userdata)
{
    return (Sint64) ((fail_io *) userdata)->size;
}

static Sint64 SDLCALL fail_seek(void *userdata, Sint64 offset, SDL_IOWhence whence)
{
    fail_io *f = (fail_io *) userdata;
    Sint64 base = 0;
    if (whence == SDL_IO_SEEK_CUR)
        base = (Sint64) f->pos;
    else if (whence == SDL_IO_SEEK_END)
        base = (Sint64) f->size;
    if (f->fail_seeks)
        return -1;
    if (offset < 0 || (Uint64) (base + offset) > f->size)
        return -1;
    f->pos = (size_t) (base + offset);
    return (Sint64) f->pos;
}

static size_t SDLCALL fail_read(void *userdata, void *ptr, size_t size,
                                SDL_IOStatus *status)
{
    fail_io *f = (fail_io *) userdata;
    size_t avail = f->size - f->pos;
    (void) status;
    if (size > avail)
        size = avail;
    memcpy(ptr, f->data + f->pos, size);
    f->pos += size;
    return size;
}

static bool SDLCALL fail_close(void *userdata)
{
    (void) userdata;
    return true;
}

static int run_backend_failure_recovery(void)
{
    if (!ensure_sound()) return 1;
    size_t wav_len = make_pcm(110, 32000);
    const unsigned start = 14, end = 90, reps = 2;
    unsigned n, ch, logical;
    short *src = decode_native(pcm_wav, (unsigned) wav_len, &n, &ch);
    TASK_CHECK(src != NULL);
    short *expanded = expand_native(src, n, ch, start, end, reps, &logical);
    TASK_CHECK(expanded != NULL);
    SDL_IOStreamInterface iface;
    fail_io fio;
    Sound_Sample *s;
    blob out = { 0 };
    unsigned got;

    SDL_INIT_INTERFACE(&iface);
    iface.size = fail_size;
    iface.seek = fail_seek;
    iface.read = fail_read;
    iface.close = fail_close;
    fio.data = pcm_wav;
    fio.size = wav_len;
    fio.pos = 0;
    fio.fail_seeks = 0;

    s = Sound_NewSample(SDL_OpenIO(&iface, &fio), "WAV", native_want(), 32);
    TASK_CHECK(s != NULL);
    TASK_CHECK(Sound_SetLoop(s, start, end, reps));
    (void) Sound_Decode(s);

    /* Force the underlying seek to fail during an explicit seek. */
    fio.fail_seeks = 1;
    TASK_CHECK(!Sound_SeekLoopFrame(s, 40));
    TASK_CHECK((s->flags & SOUND_SAMPLEFLAG_ERROR) != 0);
    TASK_CHECK(Sound_Decode(s) == 0);  /* old audio must not be delivered */

    /* A later successful seek recovers the scene. */
    fio.fail_seeks = 0;
    TASK_CHECK(Sound_SeekLoopFrame(s, 40));
    TASK_CHECK(!(s->flags & SOUND_SAMPLEFLAG_ERROR));
    TASK_CHECK(drain(s, &out));
    got = (unsigned) (out.len / (2 * ch));
    TASK_CHECK(got == logical - 40);
    TASK_CHECK(exact_s16((short *) out.data,
                         expanded + 40 * ch, got, ch));
    Sound_FreeSample(s);
    free(out.data);
    free(expanded);
    free(src);
    return 0;
}

static int run_two_instances(void)
{
    if (!ensure_sound()) return 1;
    size_t wav_len = make_pcm(130, 32000);
    unsigned n, ch, logical_a, logical_b, got_a, got_b;
    short *src = decode_native(pcm_wav, (unsigned) wav_len, &n, &ch);
    TASK_CHECK(src != NULL);
    short *ref_a = expand_native(src, n, ch, 10, 60, 2, &logical_a);
    TASK_CHECK(ref_a != NULL);
    short *ref_b = expand_native(src, n, ch, 40, 120, 1, &logical_b);
    TASK_CHECK(ref_b != NULL);
    Sound_Sample *a = open_looped(pcm_wav, wav_len, native_want(), 20, 10, 60, 2);
    Sound_Sample *b = open_looped(pcm_wav, wav_len, native_want(), 28, 40, 120, 1);
    blob oa = { 0 }, ob = { 0 };

    TASK_CHECK(a != NULL && b != NULL);
    /* Interleave the two decoders, including a seek on only one. */
    TASK_CHECK(blob_put(&oa, a->buffer, Sound_Decode(a)));
    TASK_CHECK(blob_put(&ob, b->buffer, Sound_Decode(b)));
    TASK_CHECK(Sound_SeekLoopFrame(a, 25));
    oa.len = 0;
    TASK_CHECK(blob_put(&ob, b->buffer, Sound_Decode(b)));
    TASK_CHECK(drain(a, &oa));
    TASK_CHECK(drain(b, &ob));

    got_a = (unsigned) (oa.len / (2 * ch));
    got_b = (unsigned) (ob.len / (2 * ch));
    TASK_CHECK(got_a == logical_a - 25);
    TASK_CHECK(got_b == logical_b);
    TASK_CHECK(exact_s16((short *) oa.data, ref_a + 25 * ch, got_a, ch));
    TASK_CHECK(exact_s16((short *) ob.data, ref_b, logical_b, ch));
    Sound_FreeSample(a);
    Sound_FreeSample(b);
    free(oa.data);
    free(ob.data);
    free(ref_a);
    free(ref_b);
    free(src);
    return 0;
}

static int run_config_rules(void)
{
    if (!ensure_sound()) return 1;
    size_t wav_len = make_pcm(100, 32000);
    Sound_Sample *s = Sound_NewSample(
        SDL_IOFromConstMem(pcm_wav, wav_len), "WAV", native_want(), 40);
    Sound_LoopPosition pos;

    TASK_CHECK(s != NULL);

    /* Illegal regions are rejected before anything moves. */
    TASK_CHECK(!Sound_SetLoop(s, 50, 50, 1));
    TASK_CHECK(!Sound_SetLoop(s, 60, 50, 1));
    TASK_CHECK(!Sound_SetLoop(s, 0, 101, 1));
    TASK_CHECK(Sound_GetError() != NULL);

    /* The largest representable repeat count still fits Uint64 given a
       RIFF-sized source and is accepted with the count preserved. */
    TASK_CHECK(Sound_SetLoop(s, 0, 50, UINT32_MAX));
    TASK_CHECK(Sound_GetLoopPosition(s, &pos));
    TASK_CHECK(pos.remaining_repeats == UINT32_MAX);
    TASK_CHECK(Sound_Rewind(s));

    TASK_CHECK(Sound_SetLoop(s, 10, 40, 2));
    TASK_CHECK(Sound_GetLoopPosition(s, &pos));
    TASK_CHECK(pos.remaining_repeats == 2);

    /* A rejected replacement leaves the old configuration in place. */
    TASK_CHECK(!Sound_SetLoop(s, 5, 5, 1));
    TASK_CHECK(!Sound_SetLoop(s, 0, 101, 1));
    {
        blob keep = { 0 };
        TASK_CHECK(drain(s, &keep));
        /* Old config: 100 + 2 * 30 = 160 stereo frames. */
        TASK_CHECK(keep.len == (size_t) 160 * 2 * sizeof (short));
        free(keep.data);
    }
    TASK_CHECK(Sound_Rewind(s));
    TASK_CHECK(Sound_SetLoop(s, 10, 40, 2));

    /* Once playback started, reconfiguration is refused; old config kept. */
    (void) Sound_Decode(s);
    TASK_CHECK(!Sound_SetLoop(s, 11, 41, 3));
    TASK_CHECK(Sound_GetLoopPosition(s, &pos));
    TASK_CHECK(pos.remaining_repeats <= 2);

    /* The millisecond API refuses while a loop is installed. */
    TASK_CHECK(!Sound_Seek(s, 10));

    /* Rewind unlocks replacement, which then takes effect. */
    TASK_CHECK(Sound_Rewind(s));
    TASK_CHECK(Sound_SetLoop(s, 20, 80, 1));
    TASK_CHECK(Sound_GetLoopPosition(s, &pos));
    TASK_CHECK(pos.logical_frame == 0 && pos.remaining_repeats == 1);

    /* Queries/seeks without a configuration are rejected on a fresh sample. */
    Sound_FreeSample(s);
    s = Sound_NewSample(SDL_IOFromConstMem(pcm_wav, wav_len), "WAV",
                        native_want(), 40);
    TASK_CHECK(s != NULL);
    TASK_CHECK(!Sound_GetLoopPosition(s, &pos));
    TASK_CHECK(!Sound_SeekLoopFrame(s, 0));

    /* Plain decode, then rewind unlocks loop configuration. */
    (void) Sound_Decode(s);
    TASK_CHECK(!Sound_SetLoop(s, 10, 40, 1));
    TASK_CHECK(Sound_Rewind(s));
    TASK_CHECK(Sound_SetLoop(s, 10, 40, 1));
    TASK_CHECK(Sound_GetLoopPosition(s, &pos));
    TASK_CHECK(pos.logical_frame == 0 && pos.remaining_repeats == 1);
    Sound_FreeSample(s);
    return 0;
}

/* ---------- registration ------------------------------------------------ */

const struct task_case task_cases[] = {
    { "native", "pcm_inner_region_1_7_113", run_pcm_inner_region },
    { "native", "pcm_one_frame_region", run_pcm_one_frame_region },
    { "native", "pcm_whole_region_and_edges", run_pcm_whole_and_edges },
    { "native", "pcm_zero_repeats", run_pcm_zero_repeats },
    { "native", "pcm_resize_no_loss", run_pcm_resize_no_loss },
    { "native", "adpcm_inner_block_endpoints", run_adpcm_inner_region },
    { "native", "adpcm_tiny_regions", run_adpcm_tiny_regions },
    { "native", "adpcm_block_edges_and_tail", run_adpcm_block_edges_and_tail },
    { "native", "decode_all_whole_expansion", run_decode_all },
    { "native", "mono_pcm_inner_region", run_mono_pcm_region },
    { "native", "mono_adpcm_inner_block_endpoints", run_mono_adpcm_region },
    { "native", "unsupported_u8_format_rejected", run_unsupported_format_rejected },

    { "converted", "pcm_44100_to_48000", run_pcm_441_to_48 },
    { "converted", "pcm_32000_to_48000_odd_reads", run_pcm_320_to_48_odd_reads },
    { "converted", "adpcm_44100_to_48000", run_adpcm_441_to_48 },
    { "converted", "adpcm_32000_to_48000", run_adpcm_320_to_48 },
    { "converted", "clock_and_buffer_resize", run_converted_clock_and_resize },

    { "seek", "native_suffix_match", run_seek_native_suffix },
    { "seek", "seek_drops_converter_readahead", run_seek_with_readahead },
    { "seek", "seek_after_eof_and_endpoint", run_seek_after_eof_and_endpoint },
    { "seek", "out_of_range_keeps_scene", run_seek_out_of_range_keeps_scene },
    { "seek", "backend_failure_then_recovery", run_backend_failure_recovery },
    { "seek", "two_independent_instances", run_two_instances },
    { "seek", "configuration_rules", run_config_rules },
};

const size_t task_case_count = sizeof(task_cases) / sizeof(task_cases[0]);

/* end of tests/loop_region.c ... */

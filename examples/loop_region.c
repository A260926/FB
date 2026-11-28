/*
 * Finite loop region example for SDL_sound.
 *
 * Synthesizes a stereo WAV in memory, loops a middle region a few times,
 * decodes it through a resampling SDL_AudioStream (32 kHz S16 -> 48 kHz
 * f32), performs an explicit frame-accurate seek mid-playback, and writes
 * the delivered interleaved f32 frames to .task-build/loop-region.f32.
 *
 * Everything is generated here; no seed material is copied into the file.
 */

#include <SDL3_sound/SDL_sound.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OUT_PATH ".task-build/loop-region.f32"
#define SOURCE_FRAMES 256u
#define LOOP_START 32u
#define LOOP_END 160u
#define LOOP_REPEATS 3u
#define SEEK_TARGET 210u

static void put16(unsigned char *p, unsigned x)
{
    p[0] = (unsigned char) x;
    p[1] = (unsigned char) (x >> 8);
}

static void put32(unsigned char *p, unsigned x)
{
    put16(p, x);
    put16(p + 2, x >> 16);
}

/* Distinct left/right waveforms so channel handling is audible/visible. */
static short sample_at(unsigned frame, int channel)
{
    if (channel == 0)
        return (short) (((frame * 367) % 24000) - 12000);
    return (short) (((frame * 719 + 500) % 20000) - 10000);
}

static size_t build_wav(unsigned char *buf, unsigned frames, unsigned rate)
{
    const size_t data_bytes = (size_t) frames * 4;
    const size_t total = 44 + data_bytes;
    unsigned i;

    memset(buf, 0, total);
    memcpy(buf, "RIFF", 4);
    put32(buf + 4, (unsigned) (total - 8));
    memcpy(buf + 8, "WAVEfmt ", 8);
    put32(buf + 16, 16);
    put16(buf + 20, 1);                 /* PCM */
    put16(buf + 22, 2);                 /* stereo */
    put32(buf + 24, rate);
    put32(buf + 28, rate * 4);
    put16(buf + 32, 4);                 /* block align */
    put16(buf + 34, 16);                /* bits per sample */
    memcpy(buf + 36, "data", 4);
    put32(buf + 40, (unsigned) data_bytes);
    for (i = 0; i < frames; i++)
    {
        put16(buf + 44 + i * 4,     (unsigned) sample_at(i, 0));
        put16(buf + 44 + i * 4 + 2, (unsigned) sample_at(i, 1));
    }
    return total;
}

int main(void)
{
    static unsigned char wav[4096];
    static float out[8192];
    const size_t wav_len = build_wav(wav, SOURCE_FRAMES, 32000);
    const Uint64 logical_total =
        SOURCE_FRAMES + (Uint64) LOOP_REPEATS * (LOOP_END - LOOP_START);
    SDL_AudioSpec want;
    Sound_Sample *s;
    Sound_LoopPosition pos;
    FILE *f;
    size_t frames = 0;
    int i;

    if (!SDL_Init(0) || !Sound_Init())
    {
        fprintf(stderr, "init failed: %s\n", Sound_GetError());
        return 1;
    }

    memset(&want, 0, sizeof want);
    want.format = SDL_AUDIO_F32;
    want.channels = 2;
    want.freq = 48000;

    s = Sound_NewSample(SDL_IOFromConstMem(wav, wav_len), "WAV", &want, 512);
    if (s == NULL)
    {
        fprintf(stderr, "open failed: %s\n", Sound_GetError());
        return 2;
    }

    if (!Sound_SetLoop(s, LOOP_START, LOOP_END, LOOP_REPEATS))
    {
        fprintf(stderr, "setloop failed: %s\n", Sound_GetError());
        return 3;
    }

    if (!Sound_GetLoopPosition(s, &pos) || pos.logical_frame != 0 ||
        pos.remaining_repeats != LOOP_REPEATS)
    {
        fprintf(stderr, "unexpected initial loop position\n");
        return 4;
    }

    /* First playback generation: deliver a prefix, using small reads. */
    for (i = 0; i < 8; i++)
    {
        unsigned z = Sound_Decode(s);
        if (s->flags & SOUND_SAMPLEFLAG_ERROR)
        {
            fprintf(stderr, "decode error: %s\n", Sound_GetError());
            return 5;
        }
        if (z == 0)
            break;
        if ((frames + z / sizeof (float) / 2) * 2 >
            sizeof (out) / sizeof (out[0]))
        {
            fprintf(stderr, "output buffer too small\n");
            return 6;
        }
        memcpy(out + frames * 2, s->buffer, z);
        frames += z / (2 * sizeof (float));
    }

    /* Explicit seek starts a new, zero-history generation at this frame. */
    if (!Sound_SeekLoopFrame(s, SEEK_TARGET))
    {
        fprintf(stderr, "seek failed: %s\n", Sound_GetError());
        return 7;
    }
    if (!Sound_GetLoopPosition(s, &pos) ||
        pos.logical_frame != SEEK_TARGET || pos.output_frame != 0)
    {
        fprintf(stderr, "post-seek position wrong\n");
        return 8;
    }

    /* Drain the suffix of the logical input. */
    while (!(s->flags & SOUND_SAMPLEFLAG_EOF))
    {
        unsigned z = Sound_Decode(s);
        if (s->flags & SOUND_SAMPLEFLAG_ERROR)
        {
            fprintf(stderr, "suffix decode error: %s\n", Sound_GetError());
            return 9;
        }
        if (z == 0)
            break;
        if ((frames + z / sizeof (float) / 2) * 2 >
            sizeof (out) / sizeof (out[0]))
        {
            fprintf(stderr, "output buffer too small\n");
            return 10;
        }
        memcpy(out + frames * 2, s->buffer, z);
        frames += z / (2 * sizeof (float));
    }

    if (!Sound_GetLoopPosition(s, &pos) || pos.logical_frame != logical_total)
    {
        fprintf(stderr, "final position wrong\n");
        return 11;
    }

    Sound_FreeSample(s);

    /* Always start the artifact fresh for this run. */
    remove(OUT_PATH);
    f = fopen(OUT_PATH, "wb");
    if (f == NULL)
    {
        fprintf(stderr, "cannot open %s\n", OUT_PATH);
        return 12;
    }
    if (fwrite(out, sizeof (float), frames * 2, f) != frames * 2)
    {
        fprintf(stderr, "short write\n");
        fclose(f);
        return 13;
    }
    fclose(f);

    printf("LOOP_EXAMPLE wrote %s frames=%zu logical_total=%llu seek=%u\n",
           OUT_PATH, frames, (unsigned long long) logical_total, SEEK_TARGET);

    Sound_Quit();
    SDL_Quit();
    return 0;
}

/* end of examples/loop_region.c ... */

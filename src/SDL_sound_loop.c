/**
 * SDL_sound; An abstract sound format decoding API.
 *
 * Please see the file LICENSE.txt in the source's root directory.
 *
 * Finite region looping for seekable WAV samples.
 *
 * The logical input is the source material [0,N), the region [start,end)
 *  repeated additional_repeats times, followed by the tail [end,N). Only
 *  the region and the repeat count are stored; neither the whole effect nor
 *  the expanded repeats are materialized. Natural backjumps re-seek the
 *  decoder underneath Sound_Decode(), so every repeat and the tail keep
 *  flowing through the same SDL_AudioStream: it is never flushed, cleared
 *  or recreated, keeping the resampler's history continuous. An explicit
 *  Sound_SeekLoopFrame() is different: it starts a new playback generation
 *  with zero converter history.
 */

#define __SDL_SOUND_INTERNAL__
#include "SDL_sound_internal.h"
#include "SDL_sound_loop.h"

struct Sound_LoopState
{
    Uint64 start;       /* first frame of the loop region, in source time */
    Uint64 end;         /* one past the last frame of the loop region */
    Uint64 source_n;    /* N: total frame count of the source material */
    Uint64 total;       /* logical total: N + repeats * (end - start) */
    Uint32 repeats;     /* configured additional repeats */
    Uint32 remaining;   /* extra repeats still ahead of the playhead */

    Uint64 source;      /* next native frame the decoder will emit */

    Uint64 q0;          /* logical frame the current generation started at */
    Uint64 delivered;   /* desired-format frames delivered this generation */
    Uint64 clock_frames;/* floor(delivered * actual.freq / desired.freq) */
    Uint32 rate_num;    /* reduced actual.freq / desired.freq numerator */
    Uint32 rate_den;    /* reduced denominator */
    Uint32 clock_rem;   /* remainder of the integer rate division */

    Uint32 frame_size;  /* bytes per native sample frame */
    void *staging;      /* decoder output lands here before concatenation */
    Uint32 staging_size;
};

/* Map a logical frame back to a frame in the source material. */
static Uint64 logical_to_source(const Sound_LoopState *ls, Uint64 q)
{
    const Uint64 len = ls->end - ls->start;
    if (q < ls->end)
        return q;
    if (q < ls->end + (Uint64) ls->repeats * len)
        return ls->start + (q - ls->end) % len;
    return q - (Uint64) ls->repeats * len;
}

/* Repeat counts still ahead when playing from logical frame q. */
static Uint32 repeats_left(const Sound_LoopState *ls, Uint64 q)
{
    const Uint64 len = ls->end - ls->start;
    if (q < ls->end)
        return ls->repeats;
    if (q < ls->end + (Uint64) ls->repeats * len)
        return ls->repeats - (Uint32) ((q - ls->end) / len);
    return 0;
}

void __Sound_LoopDestroy(Sound_Sample *sample)
{
    Sound_SampleInternal *internal;
    Sound_LoopState *ls;

    if (sample == NULL)
        return;

    internal = (Sound_SampleInternal *) sample->opaque;
    if (internal == NULL)
        return;

    ls = (Sound_LoopState *) internal->loop;
    if (ls == NULL)
        return;

    __Sound_SIMDFree(ls->staging);
    SDL_free(ls);
    internal->loop = NULL;
} /* __Sound_LoopDestroy */


int __Sound_LoopActive(const Sound_Sample *sample)
{
    if (sample == NULL)
        return 0;
    return ((Sound_SampleInternal *) sample->opaque)->loop != NULL;
} /* __Sound_LoopActive */


void __Sound_LoopClockDelivered(Sound_Sample *sample, Uint32 desired_frames)
{
    Sound_SampleInternal *internal;
    Sound_LoopState *ls;
    Uint64 acc;

    if (sample == NULL || desired_frames == 0)
        return;

    internal = (Sound_SampleInternal *) sample->opaque;
    ls = (Sound_LoopState *) internal->loop;
    if (ls == NULL)
        return;

    ls->delivered += desired_frames;

    /* Integer quotient/remainder: no per-block rounding, no overflow. */
    acc = (Uint64) ls->clock_rem + (Uint64) desired_frames * ls->rate_num;
    ls->clock_frames += acc / ls->rate_den;
    ls->clock_rem = (Uint32) (acc % ls->rate_den);
} /* __Sound_LoopClockDelivered */


int __Sound_LoopGetPosition(Sound_Sample *sample, Sound_LoopPosition *pos)
{
    Sound_SampleInternal *internal;
    Sound_LoopState *ls;
    Uint64 q;

    BAIL_IF_MACRO(sample == NULL || pos == NULL, ERR_INVALID_ARGUMENT, 0);
    internal = (Sound_SampleInternal *) sample->opaque;
    ls = (Sound_LoopState *) internal->loop;
    BAIL_IF_MACRO(ls == NULL, "Loop: not configured", 0);

    q = ls->q0 + ls->clock_frames;
    if (q > ls->total)
        q = ls->total;

    pos->logical_frame = q;
    pos->source_frame = logical_to_source(ls, q);
    pos->output_frame = ls->delivered;
    pos->remaining_repeats = repeats_left(ls, q);
    return 1;
} /* __Sound_LoopGetPosition */


#if SOUND_SUPPORTS_WAV

extern const Sound_DecoderFunctions __Sound_DecoderFunctions_WAV;

static Uint64 gcd64(Uint64 a, Uint64 b)
{
    while (b) { const Uint64 t = a % b; a = b; b = t; }
    return a;
}

/*
 * Engine backjump counter. The public repeat count includes the repeat
 *  region the playhead is currently inside; the engine only backjumps for
 *  the regions still fully ahead, so a playhead inside a repeat region
 *  (q >= end) owes one fewer jump than the query reports.
 */
static Uint32 backjumps_left(const Sound_LoopState *ls, Uint64 q)
{
    const Uint32 query = repeats_left(ls, q);
    const Uint64 len = ls->end - ls->start;
    if (query != 0 && q >= ls->end &&
        q < ls->end + (Uint64) ls->repeats * len)
        return query - 1;
    return query;
}

/*
 * Start a fresh playback generation at logical frame q. Out-of-range values
 *  are rejected by the caller before anything down here moves. On backend
 *  failure the sample is put into ERROR state and no previously queued audio
 *  is delivered; a later successful call recovers the scene.
 */
static int start_generation(Sound_Sample *sample, Uint64 q)
{
    Sound_SampleInternal *internal = (Sound_SampleInternal *) sample->opaque;
    Sound_LoopState *ls = (Sound_LoopState *) internal->loop;
    const Uint64 source_frame = logical_to_source(ls, q);

    /* Drop queued PCM, pending EOF/error and all converter history. */
    if (internal->stream != NULL)
        SDL_ClearAudioStream(internal->stream);
    internal->pending_eof = false;
    internal->pending_error = false;

    if (!__Sound_WAV_SeekFrame(sample, source_frame))
    {
        sample->flags |= SOUND_SAMPLEFLAG_ERROR;
        return 0;
    } /* if */

    ls->source = source_frame;
    ls->remaining = backjumps_left(ls, q);
    ls->q0 = q;
    ls->delivered = 0;
    ls->clock_frames = 0;
    ls->clock_rem = 0;

    sample->flags &= ~(SOUND_SAMPLEFLAG_EAGAIN | SOUND_SAMPLEFLAG_ERROR |
                       SOUND_SAMPLEFLAG_EOF);
    return 1;
} /* start_generation */


int __Sound_LoopConfigure(Sound_Sample *sample, Uint64 start, Uint64 end,
                          Uint32 additional_repeats)
{
    Sound_SampleInternal *internal;
    Sound_LoopState *ls, *old;
    Uint64 total_frames = 0;
    int loop_capable = 0;
    Uint64 logical_total, len, g;
    Uint32 frame_size;

    BAIL_IF_MACRO(sample == NULL, ERR_INVALID_ARGUMENT, 0);
    internal = (Sound_SampleInternal *) sample->opaque;

    if (internal->funcs != &__Sound_DecoderFunctions_WAV)
        BAIL_MACRO("Loop: only RIFF/WAVE sources support looping", 0);
    if (!(sample->flags & SOUND_SAMPLEFLAG_CANSEEK))
        BAIL_MACRO(ERR_CANNOT_SEEK, 0);
    if (internal->decode_started)
        BAIL_MACRO("Loop: configure before first decode, or after rewind", 0);

    if (!__Sound_WAV_LoopInfo(sample, &total_frames, &loop_capable) || !loop_capable)
        BAIL_MACRO("Loop: unsupported WAVE format", 0);

    /* Validate everything before touching the existing configuration. */
    if (!(start < end) || (end > total_frames))
        BAIL_MACRO("Loop: invalid region", 0);

    len = end - start;
    if (additional_repeats != 0 &&
        len > (UINT64_MAX - total_frames) / additional_repeats)
        BAIL_MACRO("Loop: logical length overflow", 0);
    logical_total = total_frames + (Uint64) additional_repeats * len;

    frame_size = (Uint32) SDL_AUDIO_FRAMESIZE(sample->actual);
    BAIL_IF_MACRO(frame_size == 0, ERR_INVALID_ARGUMENT, 0);

    ls = (Sound_LoopState *) SDL_calloc(1, sizeof (Sound_LoopState));
    BAIL_IF_MACRO(ls == NULL, ERR_OUT_OF_MEMORY, 0);

    ls->staging = __Sound_SIMDAlloc(sample->buffer_size);
    if (ls->staging == NULL)
    {
        SDL_free(ls);
        BAIL_MACRO(ERR_OUT_OF_MEMORY, 0);
    } /* if */
    ls->staging_size = sample->buffer_size;

    ls->start = start;
    ls->end = end;
    ls->source_n = total_frames;
    ls->total = logical_total;
    ls->repeats = additional_repeats;
    ls->remaining = additional_repeats;
    ls->source = 0;
    ls->q0 = 0;
    ls->frame_size = frame_size;

    g = gcd64((Uint64) sample->actual.freq, (Uint64) sample->desired.freq);
    ls->rate_num = (Uint32) ((Uint64) sample->actual.freq / g);
    ls->rate_den = (Uint32) ((Uint64) sample->desired.freq / g);

    /* A successful configuration always starts a generation at logical 0.
       Move the backend and the converter before swapping states, so a
       failure here leaves the previous configuration fully intact. */
    if (!internal->funcs->rewind(sample))
    {
        __Sound_SIMDFree(ls->staging);
        SDL_free(ls);
        sample->flags |= SOUND_SAMPLEFLAG_ERROR;
        return 0;
    } /* if */

    if (internal->stream != NULL)
        SDL_ClearAudioStream(internal->stream);
    internal->pending_eof = false;
    internal->pending_error = false;

    /* Replace any previous configuration; Rewind() made this legal. */
    old = (Sound_LoopState *) internal->loop;
    internal->loop = ls;
    if (old != NULL)
    {
        __Sound_SIMDFree(old->staging);
        SDL_free(old);
    } /* if */

    sample->flags &= ~(SOUND_SAMPLEFLAG_EAGAIN | SOUND_SAMPLEFLAG_ERROR |
                       SOUND_SAMPLEFLAG_EOF);
    return 1;
} /* __Sound_LoopConfigure */


int __Sound_LoopSeek(Sound_Sample *sample, Uint64 logical_frame)
{
    Sound_SampleInternal *internal;
    Sound_LoopState *ls;

    BAIL_IF_MACRO(sample == NULL, ERR_INVALID_ARGUMENT, 0);
    internal = (Sound_SampleInternal *) sample->opaque;
    ls = (Sound_LoopState *) internal->loop;
    BAIL_IF_MACRO(ls == NULL, "Loop: not configured", 0);

    /* Reject out-of-range targets before the backend is touched. */
    if (logical_frame > ls->total)
        BAIL_MACRO(ERR_PAST_EOF, 0);

    return start_generation(sample, logical_frame);
} /* __Sound_LoopSeek */


int __Sound_LoopRewind(Sound_Sample *sample)
{
    Sound_SampleInternal *internal;

    BAIL_IF_MACRO(sample == NULL, ERR_INVALID_ARGUMENT, 0);
    internal = (Sound_SampleInternal *) sample->opaque;
    BAIL_IF_MACRO(internal->loop == NULL, "Loop: not configured", 0);

    internal->decode_started = false;
    return start_generation(sample, 0);
} /* __Sound_LoopRewind */


/*
 * Keep the decoder staging buffer in step with Sound_SetBufferSize() so that
 *  no audio is lost and the repeat counters are untouched.
 */
int __Sound_LoopResizeStaging(Sound_Sample *sample, Uint32 new_size)
{
    Sound_SampleInternal *internal = (Sound_SampleInternal *) sample->opaque;
    Sound_LoopState *ls = (Sound_LoopState *) internal->loop;
    void *ptr;

    if (ls == NULL)
        return 1;

    ptr = __Sound_SIMDRealloc(ls->staging, new_size);
    BAIL_IF_MACRO(ptr == NULL, ERR_OUT_OF_MEMORY, 0);
    ls->staging = ptr;
    ls->staging_size = new_size;
    return 1;
} /* __Sound_LoopResizeStaging */


Uint32 __Sound_LoopRead(Sound_Sample *sample)
{
    Sound_SampleInternal *internal = (Sound_SampleInternal *) sample->opaque;
    Sound_LoopState *ls = (Sound_LoopState *) internal->loop;
    void * const public_buffer = internal->buffer;
    const Uint32 public_buffer_size = internal->buffer_size;
    Uint32 produced = 0;

    SDL_assert(ls != NULL);

    while (produced < public_buffer_size)
    {
        Uint64 boundary;
        Uint64 avail_frames;
        Uint32 cap, br;

        /*
         * Sitting on the loop point while repeats are owed: backjump. This
         *  is checked before the EOF test, since the loop point may be the
         *  physical end of the source.
         */
        if (ls->source == ls->end && ls->remaining > 0)
        {
            ls->remaining--;
            if (!__Sound_WAV_SeekFrame(sample, ls->start))
            {
                sample->flags |= SOUND_SAMPLEFLAG_ERROR;
                break;
            } /* if */
            ls->source = ls->start;
            /* The decoder may have reported physical EOF while emitting the
               final segment frames; the backjump makes that stale. */
            sample->flags &= ~(SOUND_SAMPLEFLAG_EOF | SOUND_SAMPLEFLAG_EAGAIN);
            continue;
        } /* if */

        if (ls->source >= ls->source_n)
        {
            sample->flags |= SOUND_SAMPLEFLAG_EOF;
            break;
        } /* if */

        /*
         * Prefix and repeat segments run up to the loop point; the tail (or
         *  a repeat-free playback) runs to the physical end.
         */
        boundary = (ls->source < ls->end) ? ls->end : ls->source_n;

        avail_frames = boundary - ls->source;
        cap = ls->staging_size;
        if ((Uint64) cap > avail_frames * ls->frame_size)
            cap = (Uint32) (avail_frames * ls->frame_size);
        /* Never overflow the public buffer being assembled. */
        if (cap > public_buffer_size - produced)
            cap = public_buffer_size - produced;
        cap -= cap % ls->frame_size;
        SDL_assert(cap > 0);

        /* Decode into the private staging area, then concatenate. */
        internal->buffer = ls->staging;
        internal->buffer_size = cap;
        br = internal->funcs->read(sample);
        internal->buffer = public_buffer;
        internal->buffer_size = public_buffer_size;

        if (br == 0)
        {
            /* EOF/ERROR flags stay visible to Sound_Decode(); EAGAIN just
             *  hands back the frames already assembled. */
            break;
        } /* if */

        SDL_memcpy((Uint8 *) public_buffer + produced, ls->staging, br);
        produced += br;
        ls->source += br / ls->frame_size;

        /* The decoder signals physical EOF with the last source bytes. If a
           repeat is still owed, backjump inside this same call so the EOF
           flag never escapes between logical segments. */
        if ((sample->flags & SOUND_SAMPLEFLAG_EOF) &&
            ls->source == ls->end && ls->remaining > 0)
        {
            ls->remaining--;
            if (!__Sound_WAV_SeekFrame(sample, ls->start))
            {
                sample->flags |= SOUND_SAMPLEFLAG_ERROR;
                break;
            } /* if */
            ls->source = ls->start;
            sample->flags &= ~(SOUND_SAMPLEFLAG_EOF | SOUND_SAMPLEFLAG_EAGAIN);
        } /* if */
    } /* while */

    return produced;
} /* __Sound_LoopRead */

#else

/* Without the WAV decoder the loop scene can never be installed, but the
 *  public symbols still have to exist and report a clean failure. */

int __Sound_LoopConfigure(Sound_Sample *sample, Uint64 start, Uint64 end,
                          Uint32 additional_repeats)
{
    (void) start; (void) end; (void) additional_repeats;
    BAIL_IF_MACRO(sample == NULL, ERR_INVALID_ARGUMENT, 0);
    BAIL_MACRO("Loop: only RIFF/WAVE sources support looping", 0);
} /* __Sound_LoopConfigure */

int __Sound_LoopSeek(Sound_Sample *sample, Uint64 logical_frame)
{
    (void) logical_frame;
    BAIL_IF_MACRO(sample == NULL, ERR_INVALID_ARGUMENT, 0);
    BAIL_MACRO("Loop: not configured", 0);
} /* __Sound_LoopSeek */

int __Sound_LoopRewind(Sound_Sample *sample)
{
    BAIL_IF_MACRO(sample == NULL, ERR_INVALID_ARGUMENT, 0);
    BAIL_MACRO("Loop: not configured", 0);
} /* __Sound_LoopRewind */

int __Sound_LoopResizeStaging(Sound_Sample *sample, Uint32 new_size)
{
    (void) new_size;
    BAIL_IF_MACRO(sample == NULL, ERR_INVALID_ARGUMENT, 0);
    return 1;
} /* __Sound_LoopResizeStaging */

Uint32 __Sound_LoopRead(Sound_Sample *sample)
{
    BAIL_IF_MACRO(sample == NULL, ERR_INVALID_ARGUMENT, 0);
    return 0;
} /* __Sound_LoopRead */

#endif /* SOUND_SUPPORTS_WAV */

/* end of SDL_sound_loop.c ... */

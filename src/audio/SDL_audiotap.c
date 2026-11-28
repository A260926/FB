/*
  Simple DirectMedia Layer
  Copyright (C) 1997-2026 Sam Lantinga <slouken@libsdl.org>

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this product,
     an acknowledgment in the product documentation would be appreciated but
     is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.
*/
#include "SDL_internal.h"

#include "SDL_sysaudio.h"
#include "SDL_audioqueue.h"
#include "SDL_audioresample.h"

// Audio stream taps fan a single producer stream out to several independent consumers.
//
// The design keeps a single backing copy of every Put buffer in a shared SDL_AudioTapBuffer
// list owned by the tap context. The producer's own SDL_AudioQueue keeps tracks that reference
// the same memory, and each tap keeps lightweight byte-offset cursors into the shared buffers.
// Per-tap state is limited to cursors, resampler history and a bounded conversion work buffer.

#ifndef SDL_INT_MAX
#define SDL_INT_MAX ((int)(~0u >> 1))
#endif

typedef struct SDL_AudioTapContext SDL_AudioTapContext;
typedef struct SDL_AudioTapBuffer SDL_AudioTapBuffer;
typedef struct SDL_AudioTapCursor SDL_AudioTapCursor;
typedef struct SDL_AudioTap SDL_AudioTap;

struct SDL_AudioTapContext
{
    SDL_Mutex *lock; // shared by every tap stream; the producer takes it nested under its own lock

    SDL_AudioTapBuffer *head; // oldest shared buffer
    SDL_AudioTapBuffer *tail; // newest shared buffer (new Puts append here)

    SDL_AtomicInt refcount; // 1 for the producer, plus 1 per live tap
};

struct SDL_AudioTapBuffer
{
    SDL_AudioSpec spec;
    int *chmap; // NULL means the default channel map, otherwise points at chmap_storage
    int chmap_storage[SDL_MAX_CHANNELMAP_CHANNELS];

    Uint8 *data;
    size_t len;
    bool owns_data; // true if this tap engine allocated (and must free) data

    SDL_AudioStreamDataCompleteCallback callback; // app-provided NoCopy completion callback
    void *userdata;
    bool callback_fired;

    bool flushed; // producer flushed this buffer
    bool producer_ref_dropped; // the producer's queue no longer holds a reference

    SDL_AtomicInt refcount; // producer reference + one reference per tap cursor
    SDL_AudioTapContext *ctx;
    SDL_AudioTapBuffer *next;
};

struct SDL_AudioTapCursor
{
    SDL_AudioTapBuffer *buffer;
    size_t head; // bytes already consumed within buffer
    SDL_AudioTapCursor *next;
};

struct SDL_AudioTap
{
    SDL_AudioStream *stream;
    SDL_AudioStream *producer;
    SDL_AudioTapContext *ctx;
    SDL_AudioTap *next;

    SDL_AudioTapCursor *cursor_head;
    SDL_AudioTapCursor *cursor_tail;

    // Per-tap conversion state, mirroring the private fields of a regular stream.
    SDL_AudioSpec input_spec;
    int *input_chmap;
    int input_chmap_storage[SDL_MAX_CHANNELMAP_CHANNELS];
    Sint64 resample_offset;

    Uint8 *history_buffer;
    size_t history_length;
    size_t history_capacity;

    Uint8 *work_buffer;
    size_t work_buffer_allocation;
};

// === shared buffer lifetime ==================================================

static void FireTapBufferCallback(SDL_AudioTapBuffer *tb)
{
    if (!tb->callback_fired) {
        tb->callback_fired = true;
        if (tb->callback) {
            tb->callback(tb->userdata, tb->data, (int)tb->len);
        }
    }
}

static void FreeTapBuffer(SDL_AudioTapBuffer *tb)
{
    FireTapBufferCallback(tb);
    if (tb->owns_data) {
        SDL_aligned_free(tb->data);
    }
    SDL_free(tb);
}

// A buffer whose submission was rolled back was never visible to any consumer; an app-owned
// NoCopy buffer stays owned by the app, so its completion callback must not fire.
static void DiscardUncommittedTapBuffer(SDL_AudioTapBuffer *tb)
{
    if (tb->owns_data) {
        SDL_aligned_free(tb->data);
    }
    SDL_free(tb);
}

// Caller holds ctx->lock.
static void PruneTapBuffers(SDL_AudioTapContext *ctx)
{
    while (ctx->head && (SDL_GetAtomicInt(&ctx->head->refcount) == 0)) {
        SDL_AudioTapBuffer *tb = ctx->head;
        ctx->head = tb->next;
        if (!ctx->head) {
            ctx->tail = NULL;
        }
        tb->next = NULL;
        FreeTapBuffer(tb);
    }
}

// Caller holds ctx->lock.
static void ReleaseTapBufferRef(SDL_AudioTapContext *ctx, SDL_AudioTapBuffer *tb)
{
    SDL_AtomicDecRef(&tb->refcount);
    PruneTapBuffers(ctx);
}

// SDL_AudioTrack release callback used for producer-side tracks.
static void SDLCALL TapProducerTrackReleased(void *userdata, const void *buf, int len)
{
    (void)buf;
    (void)len;
    SDL_AudioTapBuffer *tb = (SDL_AudioTapBuffer *)userdata;

    if (tb->producer_ref_dropped) {
        return; // the producer is being torn down and already surrendered this reference
    }
    tb->producer_ref_dropped = true;

    // Cache the context first: releasing the last reference frees `tb` inside PruneTapBuffers().
    SDL_AudioTapContext *ctx = tb->ctx;
    if (ctx) {
        SDL_LockMutex(ctx->lock);
        ReleaseTapBufferRef(ctx, tb);
        SDL_UnlockMutex(ctx->lock);
    } else {
        // The context disbanded (all taps gone while the producer kept queuing); the buffer owns itself now.
        FreeTapBuffer(tb);
    }
}

// === per-tap cursors =========================================================

// Allocate a detached cursor over `tb` (one reference taken). Caller links or frees it.
static SDL_AudioTapCursor *TapNewCursor(SDL_AudioTapBuffer *tb)
{
    SDL_AudioTapCursor *cursor = (SDL_AudioTapCursor *)SDL_calloc(1, sizeof(*cursor));
    if (!cursor) {
        return NULL;
    }
    cursor->buffer = tb;
    cursor->head = 0;
    SDL_AtomicIncRef(&tb->refcount);
    return cursor;
}

// Caller holds ctx->lock. cursor must be the tap's head cursor.
static void TapPopCursor(SDL_AudioTap *tap, SDL_AudioTapCursor *cursor)
{
    SDL_AudioTapBuffer *tb = cursor->buffer;

    SDL_assert(tap->cursor_head == cursor);
    tap->cursor_head = cursor->next;
    if (!tap->cursor_head) {
        tap->cursor_tail = NULL;
    }

    SDL_free(cursor);
    ReleaseTapBufferRef(tap->ctx, tb);
}

// Caller holds ctx->lock.
static void TapDropAllCursors(SDL_AudioTap *tap)
{
    SDL_AudioTapCursor *cursor = tap->cursor_head;
    tap->cursor_head = NULL;
    tap->cursor_tail = NULL;

    while (cursor) {
        SDL_AudioTapCursor *next = cursor->next;
        SDL_AudioTapBuffer *tb = cursor->buffer;
        SDL_free(cursor);
        ReleaseTapBufferRef(tap->ctx, tb);
        cursor = next;
    }

    tap->history_length = 0;
    tap->resample_offset = 0;
    SDL_zero(tap->input_spec);
    tap->input_chmap = NULL;
}

// === context lifecycle =======================================================

static SDL_AudioTapContext *CreateTapContext(void)
{
    SDL_AudioTapContext *ctx = (SDL_AudioTapContext *)SDL_calloc(1, sizeof(*ctx));
    if (!ctx) {
        return NULL;
    }

    ctx->lock = SDL_CreateMutex();
    if (!ctx->lock) {
        SDL_free(ctx);
        return NULL;
    }

    SDL_SetAtomicInt(&ctx->refcount, 1); // the producer
    return ctx;
}

// Caller holds ctx->lock. Removes the shared buffer list from the producer and turns the
// still-queued buffers into self-owned allocations. The context itself stays attached to the
// producer so it is released when the producer is destroyed.
static void DisbandTapContext(SDL_AudioStream *producer)
{
    SDL_AudioTapContext *ctx = producer->tap_ctx;
    if (!ctx) {
        return;
    }

    for (SDL_AudioTapBuffer *tb = ctx->head; tb; tb = tb->next) {
        tb->ctx = NULL;
    }
    ctx->head = NULL;
    ctx->tail = NULL;

    producer->taps = NULL;
}

static void UnrefTapContext(SDL_AudioTapContext *ctx)
{
    if (!ctx) {
        return;
    }
    // SDL_AtomicDecRef returns true when the count reached zero, i.e. this was the last reference.
    if (!SDL_AtomicDecRef(&ctx->refcount)) {
        return;
    }
    SDL_assert(!ctx->head);
    SDL_Mutex *lock = ctx->lock;
    SDL_free(ctx);
    SDL_DestroyMutex(lock);
}

// === tap creation ============================================================

bool SDL_AudioTapCreate(SDL_AudioStream *producer, const SDL_AudioSpec *dst_spec, SDL_AudioStream **out_tap)
{
    // caller holds producer->lock
    SDL_assert(producer != NULL);
    SDL_assert(dst_spec != NULL);
    SDL_assert(out_tap != NULL);

    if (producer->is_tap) {
        return SDL_SetError("Cannot create a tap from another audio stream tap");
    }

    if (!SDL_IsSupportedAudioFormat(dst_spec->format)) {
        return SDL_InvalidParamError("dst_spec->format");
    }
    if (!SDL_IsSupportedChannelCount(dst_spec->channels)) {
        return SDL_InvalidParamError("dst_spec->channels");
    }
    if (dst_spec->freq <= 0) {
        return SDL_InvalidParamError("dst_spec->freq");
    }

    SDL_AudioTapContext *ctx = producer->tap_ctx;
    if (!ctx) {
        ctx = CreateTapContext();
        if (!ctx) {
            return false;
        }
        producer->tap_ctx = ctx;
    }

    SDL_AudioStream *tstream = (SDL_AudioStream *)SDL_calloc(1, sizeof(*tstream));
    SDL_AudioTap *tap = (SDL_AudioTap *)SDL_calloc(1, sizeof(*tap));
    if (!tstream || !tap) {
        SDL_free(tstream);
        SDL_free(tap);
        if (!producer->taps) {
            producer->tap_ctx = NULL;
            UnrefTapContext(ctx);
        }
        return false;
    }

    tstream->lock = ctx->lock;
    tstream->gain = 1.0f;
    tstream->freq_ratio = 1.0f;
    SDL_copyp(&tstream->src_spec, &producer->src_spec);
    tstream->src_chmap = SDL_ChannelMapDup(producer->src_chmap, producer->src_spec.channels);
    SDL_copyp(&tstream->dst_spec, dst_spec);
    tstream->is_tap = tap;

    tap->stream = tstream;
    tap->producer = producer;
    tap->ctx = ctx;
    tap->next = producer->taps;
    producer->taps = tap;

    SDL_AtomicIncRef(&ctx->refcount);

    OnAudioStreamCreated(tstream);
    *out_tap = tstream;
    return true;
}

// === producer write/flush/clear hooks ========================================

bool SDL_AudioTapWrite(SDL_AudioStream *producer, const SDL_AudioSpec *spec, const int *chmap,
                       const Uint8 *data, size_t len,
                       SDL_AudioStreamDataCompleteCallback callback, void *userdata)
{
    // caller holds producer->lock
    SDL_AudioTapContext *ctx = producer->tap_ctx;
    if (!ctx || !producer->taps) {
        return true; // nobody is listening; the producer queue handles this Put on its own
    }

    SDL_LockMutex(ctx->lock);

    int ntaps = 0;
    for (SDL_AudioTap *t = producer->taps; t; t = t->next) {
        ++ntaps;
    }

    // Phase 1: build every allocation while nothing is linked, so a failure leaves all state untouched.
    SDL_AudioTapBuffer *tb = (SDL_AudioTapBuffer *)SDL_calloc(1, sizeof(*tb));
    SDL_AudioTapCursor **cursors = ntaps ? (SDL_AudioTapCursor **)SDL_malloc(sizeof(*cursors) * ntaps) : NULL;
    if (!tb || !cursors) {
        SDL_free(tb);
        SDL_free(cursors);
        SDL_UnlockMutex(ctx->lock);
        return false;
    }

    SDL_copyp(&tb->spec, spec);
    if (chmap) {
        SDL_assert(SDL_arraysize(tb->chmap_storage) >= spec->channels);
        SDL_memcpy(tb->chmap_storage, chmap, sizeof(*chmap) * spec->channels);
        tb->chmap = tb->chmap_storage;
    }
    tb->callback = callback;
    tb->userdata = userdata;
    tb->flushed = false;
    tb->ctx = ctx;
    SDL_SetAtomicInt(&tb->refcount, 1); // producer reference

    if (callback) {
        // NoCopy (or internally owned) buffer: everyone borrows the caller's allocation.
        tb->data = (Uint8 *)data;
        tb->len = len;
        tb->owns_data = false;
    } else {
        // Regular Put: make the single shared copy here, before anything is committed.
        tb->data = (Uint8 *)SDL_aligned_alloc(SDL_GetSIMDAlignment(), len);
        if (!tb->data) {
            SDL_free(cursors);
            SDL_free(tb);
            SDL_UnlockMutex(ctx->lock);
            return false;
        }
        SDL_memcpy(tb->data, data, len);
        tb->len = len;
        tb->owns_data = true;
    }

    bool ok = true;
    int built = 0;
    for (SDL_AudioTap *t = producer->taps; t; t = t->next, built++) {
        cursors[built] = TapNewCursor(tb);
        if (!cursors[built]) {
            ok = false;
            break;
        }
    }

    // The producer's regular queue gets a track over the same shared memory (allocated, not yet linked).
    SDL_AudioTrack *track = ok ? SDL_CreateAudioTrack(producer->queue, spec, chmap,
                                                      tb->data, len, len,
                                                      TapProducerTrackReleased, tb)
                               : NULL;
    if (!track) {
        ok = false;
    }

    if (!ok) {
        // Nothing was ever linked: drop the detached cursor refs, the unlinked track, and the buffer
        // without firing any completion callback, so no other route sees a partial commit.
        for (int i = 0; i < built; ++i) {
            SDL_AtomicDecRef(&tb->refcount);
            SDL_free(cursors[i]);
        }
        SDL_free(cursors);
        if (track) {
            SDL_ReleaseUnlinkedAudioTrack(producer->queue, track);
        }
        DiscardUncommittedTapBuffer(tb);
        SDL_UnlockMutex(ctx->lock);
        return false;
    }

    // Phase 2: commit. Every step below is a non-failing pointer update under ctx->lock.
    if (ctx->tail) {
        // A format change ends the previous buffer, exactly as SDL_WriteToAudioQueue()
        // flushes its tail track when the input spec changes.
        if (!SDL_AudioSpecsEqual(&ctx->tail->spec, spec, ctx->tail->chmap, tb->chmap)) {
            ctx->tail->flushed = true;
        }
        ctx->tail->next = tb;
    } else {
        ctx->head = tb;
    }
    ctx->tail = tb;

    built = 0;
    for (SDL_AudioTap *t = producer->taps; t; t = t->next, built++) {
        SDL_AudioTapCursor *cursor = cursors[built];
        if (t->cursor_tail) {
            t->cursor_tail->next = cursor;
        } else {
            t->cursor_head = cursor;
        }
        t->cursor_tail = cursor;
        // Keep the public source format of the tap stream in sync with the producer.
        SDL_copyp(&t->stream->src_spec, spec);
    }
    SDL_free(cursors); // the cursors themselves are now owned by the tap lists

    SDL_AddTrackToAudioQueue(producer->queue, track);

    SDL_UnlockMutex(ctx->lock);
    return true;
}

void SDL_AudioTapFlush(SDL_AudioStream *producer)
{
    SDL_AudioTapContext *ctx = producer->tap_ctx;
    if (!ctx || !producer->taps) {
        return;
    }

    SDL_LockMutex(ctx->lock);
    if (ctx->tail) {
        ctx->tail->flushed = true;
    }
    SDL_UnlockMutex(ctx->lock);
}

void SDL_AudioTapProducerClear(SDL_AudioStream *producer)
{
    SDL_AudioTapContext *ctx = producer->tap_ctx;
    if (!ctx || !producer->taps) {
        return;
    }

    SDL_LockMutex(ctx->lock);
    for (SDL_AudioTap *tap = producer->taps; tap; tap = tap->next) {
        TapDropAllCursors(tap);
    }
    PruneTapBuffers(ctx);
    SDL_UnlockMutex(ctx->lock);
}

void SDL_AudioTapProducerDestroy(SDL_AudioStream *producer)
{
    SDL_AudioTapContext *ctx = producer->tap_ctx;
    if (!ctx) {
        return;
    }

    SDL_LockMutex(ctx->lock);

    // Every still-queued buffer loses its producer reference; track destruction during
    // SDL_DestroyAudioQueue() below is then a neutralized no-op. Buffers the producer already
    // consumed had their reference released through TapProducerTrackReleased(), so skip them.
    for (SDL_AudioTapBuffer *tb = ctx->head; tb; tb = tb->next) {
        if (!tb->producer_ref_dropped) {
            tb->producer_ref_dropped = true;
            SDL_AtomicDecRef(&tb->refcount);
        }
    }

    for (SDL_AudioTap *tap = producer->taps; tap; tap = tap->next) {
        tap->producer = NULL;
    }
    producer->taps = NULL;
    producer->tap_ctx = NULL;

    PruneTapBuffers(ctx);
    SDL_UnlockMutex(ctx->lock);

    UnrefTapContext(ctx);
}

// === per-tap conversion ======================================================

static Uint8 *EnsureTapWorkBufferSize(SDL_AudioTap *tap, size_t newlen)
{
    if (tap->work_buffer_allocation >= newlen) {
        return tap->work_buffer;
    }

    Uint8 *ptr = (Uint8 *)SDL_aligned_alloc(SDL_GetSIMDAlignment(), newlen);
    if (!ptr) {
        return NULL;
    }

    SDL_aligned_free(tap->work_buffer);
    tap->work_buffer = ptr;
    tap->work_buffer_allocation = newlen;
    return ptr;
}

static int CalculateTapMaxFrameSize(SDL_AudioFormat src_format, int src_channels, SDL_AudioFormat dst_format, int dst_channels)
{
    const int src_format_size = SDL_AUDIO_BYTESIZE(src_format);
    const int dst_format_size = SDL_AUDIO_BYTESIZE(dst_format);
    const int max_app_format_size = SDL_max(src_format_size, dst_format_size);
    const int max_format_size = SDL_max(max_app_format_size, (int)sizeof(float));
    const int max_channels = SDL_max(src_channels, dst_channels);
    return max_format_size * max_channels;
}

static Sint64 GetTapResampleRate(SDL_AudioTap *tap, int src_freq, Sint64 resample_offset)
{
    src_freq = (int)((float)src_freq * tap->stream->freq_ratio);

    Sint64 resample_rate = SDL_GetResampleRate(src_freq, tap->stream->dst_spec.freq);

    if ((resample_rate == 0x100000000) && (resample_offset == 0)) {
        resample_rate = 0;
    }
    return resample_rate;
}

static bool UpdateTapInputSpec(SDL_AudioTap *tap, const SDL_AudioSpec *spec, const int *chmap)
{
    if (SDL_AudioSpecsEqual(&tap->input_spec, spec, tap->input_chmap, chmap)) {
        return true;
    }

    // Reset the per-tap resampler history to silence for the new input format.
    const size_t length = (size_t)SDL_GetResamplerHistoryFrames() * SDL_AUDIO_FRAMESIZE(*spec);
    if (tap->history_capacity < length) {
        Uint8 *buffer = (Uint8 *)SDL_aligned_alloc(SDL_GetSIMDAlignment(), length);
        if (!buffer) {
            return false;
        }
        SDL_aligned_free(tap->history_buffer);
        tap->history_buffer = buffer;
        tap->history_capacity = length;
    }
    tap->history_length = length;
    SDL_memset(tap->history_buffer, SDL_GetSilenceValueForFormat(spec->format), length);

    if (!chmap) {
        tap->input_chmap = NULL;
    } else {
        tap->input_chmap = tap->input_chmap_storage;
        SDL_memcpy(tap->input_chmap, chmap, sizeof(*chmap) * spec->channels);
    }

    SDL_copyp(&tap->input_spec, spec);
    return true;
}

// --- reads over the cursor list, modeled on SDL_audioqueue.c -----------------

static void UpdateTapHistory(SDL_AudioTap *tap, const Uint8 *data, size_t len)
{
    if (!tap->history_length) {
        return;
    }
    Uint8 *history = tap->history_buffer;
    size_t history_bytes = tap->history_length;

    if (len >= history_bytes) {
        SDL_memcpy(history, &data[len - history_bytes], history_bytes);
    } else {
        size_t preserve = history_bytes - len;
        SDL_memmove(history, &history[len], preserve);
        SDL_memcpy(&history[preserve], data, len);
    }
}

static const Uint8 *PeekTapPast(SDL_AudioTap *tap, SDL_AudioTapCursor *cursor, Uint8 *data, size_t len)
{
    SDL_AudioTapBuffer *tb = cursor->buffer;

    if (cursor->head >= len) {
        return &tb->data[cursor->head - len];
    }

    size_t past = len - cursor->head;
    if (past > tap->history_length) {
        return NULL;
    }

    SDL_memcpy(data, &tap->history_buffer[tap->history_length - past], past);
    SDL_memcpy(&data[past], tb->data, cursor->head);
    return data;
}

// Read present bytes, advancing cursors and capturing resampler history on buffer boundaries.
static const Uint8 *ReadTapPresent(SDL_AudioTap *tap, Uint8 *data, size_t len)
{
    size_t total = 0;

    while (total < len) {
        SDL_AudioTapCursor *cursor = tap->cursor_head;
        SDL_AudioTapBuffer *tb = cursor->buffer;
        size_t avail = tb->len - cursor->head;
        size_t want = len - total;

        if (avail >= want) {
            SDL_memcpy(&data[total], &tb->data[cursor->head], want);
            cursor->head += want;
            break;
        }

        SDL_memcpy(&data[total], &tb->data[cursor->head], avail);
        total += avail;
        cursor->head = tb->len;

        UpdateTapHistory(tap, tb->data, tb->len);
        TapPopCursor(tap, cursor);
    }

    return data;
}

// Peek future bytes without advancing; flushed buffers pad with silence, like the regular queue.
static const Uint8 *PeekTapFuture(SDL_AudioTap *tap, Uint8 *data, size_t len)
{
    SDL_AudioTapCursor *cursor = tap->cursor_head;
    size_t total = 0;

    while (total < len) {
        SDL_AudioTapBuffer *tb = cursor->buffer;
        size_t avail = tb->len - cursor->head;
        size_t want = len - total;

        if (avail >= want) {
            SDL_memcpy(&data[total], &tb->data[cursor->head], want);
            break;
        }

        SDL_memcpy(&data[total], &tb->data[cursor->head], avail);
        total += avail;

        if (tb->flushed) {
            SDL_memset(&data[total], SDL_GetSilenceValueForFormat(tb->spec.format), len - total);
            break;
        }

        cursor = cursor->next;
        SDL_assert(cursor != NULL);
    }

    return data;
}

static const Uint8 *TapRead(SDL_AudioTap *tap,
                            Uint8 *dst, SDL_AudioFormat dst_format, int dst_channels, const int *dst_map,
                            int past_frames, int present_frames, int future_frames,
                            Uint8 *scratch, float gain)
{
    SDL_AudioTapCursor *cursor = tap->cursor_head;
    SDL_AudioTapBuffer *tb = cursor->buffer;

    SDL_AudioFormat src_format = tb->spec.format;
    int src_channels = tb->spec.channels;
    const int *src_map = tb->chmap;

    size_t src_frame_size = SDL_AUDIO_BYTESIZE(src_format) * src_channels;
    size_t dst_frame_size = SDL_AUDIO_BYTESIZE(dst_format) * dst_channels;

    size_t src_past_bytes = past_frames * src_frame_size;
    size_t src_present_bytes = present_frames * src_frame_size;
    size_t src_future_bytes = future_frames * src_frame_size;

    size_t dst_past_bytes = past_frames * dst_frame_size;
    size_t dst_present_bytes = present_frames * dst_frame_size;

    const bool convert = (src_format != dst_format) || (src_channels != dst_channels) || (gain != 1.0f);

    if (convert && !dst) {
        dst = scratch;
    }

    // Fast path: the whole window lives in the current buffer.
    if ((cursor->head >= src_past_bytes) && ((tb->len - cursor->head) >= (src_present_bytes + src_future_bytes))) {
        const Uint8 *ptr = &tb->data[cursor->head - src_past_bytes];
        cursor->head += src_present_bytes;

        if (dst) {
            ConvertAudio(past_frames + present_frames + future_frames, ptr,
                         src_format, src_channels, src_map, dst, dst_format, dst_channels, dst_map, scratch, gain);
            ptr = dst;
        }
        return ptr;
    }

    if (!dst) {
        dst = scratch;
    } else if (!convert) {
        scratch = dst;
    }

    Uint8 *ptr = dst;

    if (src_past_bytes) {
        ConvertAudio(past_frames, PeekTapPast(tap, cursor, scratch, src_past_bytes), src_format, src_channels, src_map, dst, dst_format, dst_channels, dst_map, scratch, gain);
        dst += dst_past_bytes;
        scratch += dst_past_bytes;
    }

    if (src_present_bytes) {
        ConvertAudio(present_frames, ReadTapPresent(tap, scratch, src_present_bytes), src_format, src_channels, src_map, dst, dst_format, dst_channels, dst_map, scratch, gain);
        dst += dst_present_bytes;
        scratch += dst_present_bytes;
    }

    if (src_future_bytes) {
        ConvertAudio(future_frames, PeekTapFuture(tap, scratch, src_future_bytes), src_format, src_channels, src_map, dst, dst_format, dst_channels, dst_map, scratch, gain);
    }

    return ptr;
}

// Number of converted output frames currently available across the cursor list.
// Mirrors GetAudioStreamAvailableFrames(): accumulate whole tracks, stop at the
// first flushed buffer, and carry the resampler position between buffers.
static Sint64 TapAvailableFrames(SDL_AudioTap *tap, Sint64 *out_resample_offset)
{
    Sint64 resample_offset = tap->resample_offset;
    Sint64 output_frames = 0;

    for (SDL_AudioTapCursor *cursor = tap->cursor_head; cursor; cursor = cursor->next) {
        SDL_AudioTapBuffer *tb = cursor->buffer;
        Sint64 frames = (Sint64)((tb->len - cursor->head) / SDL_AUDIO_FRAMESIZE(tb->spec));
        Sint64 rate = GetTapResampleRate(tap, tb->spec.freq, resample_offset);

        if (rate) {
            if (!tb->flushed) {
                frames -= SDL_GetResamplerPaddingFrames(rate);
            }
            if (frames < 0) {
                frames = 0;
            }
            frames = SDL_GetResamplerOutputFrames(frames, rate, &resample_offset);
        }

        output_frames += frames;

        if (output_frames >= SDL_INT_MAX) {
            output_frames = SDL_INT_MAX;
            break;
        }

        if (tb->flushed) {
            break;
        }
    }

    if (out_resample_offset) {
        *out_resample_offset = resample_offset;
    }
    return output_frames;
}

// Mirrors GetAudioStreamDataInternal() in SDL_audiocvt.c, reading from shared buffers.
static bool TapGetInternal(SDL_AudioTap *tap, void *buf, int output_frames, float gain)
{
    const SDL_AudioSpec *src_spec = &tap->input_spec;
    const SDL_AudioSpec *dst_spec = &tap->stream->dst_spec;

    const SDL_AudioFormat src_format = src_spec->format;
    const int src_channels = src_spec->channels;

    const SDL_AudioFormat dst_format = dst_spec->format;
    const int dst_channels = dst_spec->channels;
    const int *dst_map = tap->stream->dst_chmap;

    const int max_frame_size = CalculateTapMaxFrameSize(src_format, src_channels, dst_format, dst_channels);
    const Sint64 resample_rate = GetTapResampleRate(tap, src_spec->freq, tap->resample_offset);

    SDL_assert(output_frames > 0);

    if (resample_rate == 0) {
        Uint8 *work_buffer = NULL;
        if ((src_format != dst_format) || (src_channels != dst_channels) || (gain != 1.0f)) {
            work_buffer = EnsureTapWorkBufferSize(tap, (size_t)output_frames * max_frame_size);
            if (!work_buffer) {
                return false;
            }
        }

        if (TapRead(tap, (Uint8 *)buf, dst_format, dst_channels, dst_map, 0, output_frames, 0, work_buffer, gain) != buf) {
            return SDL_SetError("Not enough data in tap");
        }
        return true;
    }

    const int input_frames = (int)SDL_GetResamplerInputFrames(output_frames, resample_rate, tap->resample_offset);
    const int padding_frames = SDL_GetResamplerPaddingFrames(resample_rate);

    const SDL_AudioFormat resample_format = SDL_AUDIO_F32;
    const int resample_channels = SDL_min(src_channels, dst_channels);
    const int resample_frame_size = SDL_AUDIO_BYTESIZE(resample_format) * resample_channels;

    const int work_buffer_frames = input_frames + (padding_frames * 2);
    int work_buffer_capacity = work_buffer_frames * max_frame_size;
    int resample_buffer_offset = -1;

    if ((dst_format != resample_format) || (dst_channels != resample_channels)) {
        int resample_convert_bytes = output_frames * max_frame_size;
        work_buffer_capacity = SDL_max(work_buffer_capacity, resample_convert_bytes);

        int simd_alignment = (int)SDL_GetSIMDAlignment();
        work_buffer_capacity += simd_alignment - 1;
        work_buffer_capacity -= work_buffer_capacity % simd_alignment;

        int resample_bytes = output_frames * resample_frame_size;
        resample_buffer_offset = work_buffer_capacity;
        work_buffer_capacity += resample_bytes;
    }

    Uint8 *work_buffer = EnsureTapWorkBufferSize(tap, (size_t)work_buffer_capacity);
    if (!work_buffer) {
        return false;
    }

    const float preresample_gain = (input_frames > output_frames) ? 1.0f : gain;
    const float postresample_gain = (input_frames > output_frames) ? gain : 1.0f;

    const Uint8 *input_buffer = TapRead(tap,
                                        NULL, resample_format, resample_channels, NULL,
                                        padding_frames, input_frames, padding_frames, work_buffer, preresample_gain);
    if (!input_buffer) {
        return SDL_SetError("Not enough data in tap (resample)");
    }

    input_buffer += padding_frames * resample_frame_size;

    void *resample_buffer = (resample_buffer_offset != -1) ? (work_buffer + resample_buffer_offset) : buf;

    SDL_ResampleAudio(resample_channels,
                      (const float *)input_buffer, input_frames,
                      (float *)resample_buffer, output_frames,
                      resample_rate, &tap->resample_offset);

    ConvertAudio(output_frames, resample_buffer, resample_format, resample_channels, NULL, buf, dst_format, dst_channels, dst_map, work_buffer, postresample_gain);

    return true;
}

// === public tap stream operations ============================================

int SDL_AudioTapGetData(SDL_AudioStream *tstream, void *voidbuf, int len)
{
    SDL_AudioTap *tap = tstream->is_tap;
    Uint8 *buf = (Uint8 *)voidbuf;

    SDL_LockMutex(tstream->lock);

    if (tap->stream->dst_spec.format == SDL_AUDIO_UNKNOWN) {
        SDL_UnlockMutex(tstream->lock);
        return -1;
    }

    const float gain = tap->stream->gain;
    const int dst_frame_size = SDL_AUDIO_FRAMESIZE(tap->stream->dst_spec);
    len -= len % dst_frame_size;

    if (len == 0) {
        SDL_UnlockMutex(tstream->lock);
        return 0;
    }

    const int chunk_size = 4096;
    int total = 0;

    while (total < len) {
        SDL_AudioTapCursor *cursor = tap->cursor_head;
        if (!cursor) {
            break;
        }

        SDL_AudioTapBuffer *tb = cursor->buffer;

        // An exhausted head gives way to the next buffer.
        if (cursor->head >= tb->len) {
            if (tb->flushed) {
                // A flushed boundary matches SDL_PopAudioQueueHead(): the resampler position and
                // history reset, so the next segment starts independent of the previous one.
                TapPopCursor(tap, cursor);
                tap->history_length = 0;
                tap->resample_offset = 0;
                SDL_zero(tap->input_spec);
                tap->input_chmap = NULL;
            } else {
                // Unflushed buffers are one continuous track, like coalesced queue tracks.
                UpdateTapHistory(tap, tb->data, tb->len);
                TapPopCursor(tap, cursor);
            }
            continue;
        }

        const Sint64 available_frames = TapAvailableFrames(tap, NULL);

        if (available_frames == 0) {
            if (tb->flushed) {
                // Match SDL_PopAudioQueueHead(): the resampler history and position reset at a flush.
                TapPopCursor(tap, cursor);
                tap->history_length = 0;
                SDL_zero(tap->input_spec);
                tap->input_chmap = NULL;
                tap->resample_offset = 0;
                continue;
            }
            // The head buffer is not flushed yet, so more data may arrive later.
            break;
        }

        if (!UpdateTapInputSpec(tap, &tb->spec, tb->chmap)) {
            total = total ? total : -1;
            break;
        }

        int output_frames = (len - total) / dst_frame_size;
        output_frames = SDL_min(output_frames, chunk_size);
        output_frames = (int)SDL_min(output_frames, available_frames);

        if (!TapGetInternal(tap, &buf[total], output_frames, gain)) {
            total = total ? total : -1;
            break;
        }

        total += output_frames * dst_frame_size;
    }

    SDL_UnlockMutex(tstream->lock);
    return total;
}

int SDL_AudioTapGetAvailable(SDL_AudioStream *tstream)
{
    SDL_AudioTap *tap = tstream->is_tap;

    SDL_LockMutex(tstream->lock);

    Sint64 count = TapAvailableFrames(tap, NULL);
    count *= SDL_AUDIO_FRAMESIZE(tap->stream->dst_spec);

    SDL_UnlockMutex(tstream->lock);

    return (int)SDL_min(count, SDL_INT_MAX);
}

int SDL_AudioTapGetQueued(SDL_AudioStream *tstream)
{
    SDL_AudioTap *tap = tstream->is_tap;

    SDL_LockMutex(tstream->lock);

    size_t total = 0;
    for (SDL_AudioTapCursor *cursor = tap->cursor_head; cursor; cursor = cursor->next) {
        total += cursor->buffer->len - cursor->head;
    }

    SDL_UnlockMutex(tstream->lock);
    return (int)SDL_min(total, (size_t)SDL_INT_MAX);
}

bool SDL_AudioTapClear(SDL_AudioStream *tstream)
{
    SDL_AudioTap *tap = tstream->is_tap;

    SDL_LockMutex(tstream->lock);
    TapDropAllCursors(tap);
    PruneTapBuffers(tap->ctx);
    SDL_UnlockMutex(tstream->lock);
    return true;
}

void SDL_AudioTapDestroy(SDL_AudioStream *tstream)
{
    SDL_AudioTap *tap = tstream->is_tap;
    SDL_AudioTapContext *ctx = tap->ctx;

    SDL_DestroyProperties(tstream->props);
    OnAudioStreamDestroy(tstream);

    SDL_LockMutex(ctx->lock);

    if (tap->producer) {
        SDL_AudioTap **link = &tap->producer->taps;
        while (*link != tap) {
            link = &(*link)->next;
        }
        *link = tap->next;

        if (!tap->producer->taps) {
            // Last consumer gone: the producer keeps its queue, but the tap context disbands.
            DisbandTapContext(tap->producer);
        }
    }

    TapDropAllCursors(tap);
    PruneTapBuffers(ctx);

    SDL_aligned_free(tap->work_buffer);
    SDL_aligned_free(tap->history_buffer);
    SDL_free(tstream->src_chmap);
    SDL_free(tstream->dst_chmap);
    SDL_free(tap);
    SDL_free(tstream);

    SDL_UnlockMutex(ctx->lock);
    UnrefTapContext(ctx);
}

void SDL_AudioTapProducerInputSpecChanged(SDL_AudioStream *producer, const SDL_AudioSpec *spec)
{
    // caller holds producer->lock; the tap context lock nests inside it, matching Put ordering
    SDL_AudioTapContext *ctx = producer->tap_ctx;
    if (!ctx) {
        return;
    }
    SDL_LockMutex(ctx->lock);
    for (SDL_AudioTap *tap = producer->taps; tap; tap = tap->next) {
        SDL_copyp(&tap->stream->src_spec, spec);
        // A channel-count change drops the producer's input map; keep each tap's public copy in step.
        int *dupmap = SDL_ChannelMapDup(producer->src_chmap, producer->src_spec.channels);
        if (producer->src_chmap && !dupmap) {
            continue;
        }
        SDL_free(tap->stream->src_chmap);
        tap->stream->src_chmap = dupmap;
    }
    SDL_UnlockMutex(ctx->lock);
}

void SDL_AudioTapProducerInputChannelMapChanged(SDL_AudioStream *producer, const int *chmap, int channels)
{
    // caller holds producer->lock; mirror the producer's input map onto every tap's public src map
    SDL_AudioTapContext *ctx = producer->tap_ctx;
    if (!ctx) {
        return;
    }
    SDL_LockMutex(ctx->lock);
    for (SDL_AudioTap *tap = producer->taps; tap; tap = tap->next) {
        int *dupmap = SDL_ChannelMapDup(chmap, channels);
        if (chmap && !dupmap) {
            continue;
        }
        SDL_free(tap->stream->src_chmap);
        tap->stream->src_chmap = dupmap;
    }
    SDL_UnlockMutex(ctx->lock);
}

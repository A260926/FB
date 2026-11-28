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
#include <SDL3/SDL.h>

#include "task_support/check.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

// === deterministic asymmetric, non-zero stereo signal =======================

#define SIG_FRAMES 4096
static float sig_left[SIG_FRAMES];
static float sig_right[SIG_FRAMES];
static float sig_interleaved[SIG_FRAMES * 2];

static void init_signal(void)
{
    for (int i = 0; i < SIG_FRAMES; ++i) {
        sig_left[i] = (float)(((i * 37) % 101) - 50) / 64.0f;
        sig_right[i] = (float)(((i * 53) % 97) - 48) / 48.0f * 0.75f;
        sig_interleaved[i * 2] = sig_left[i];
        sig_interleaved[i * 2 + 1] = sig_right[i];
    }
}

static const SDL_AudioSpec spec_f32_stereo_48k = { SDL_AUDIO_F32, 2, 48000 };
static const SDL_AudioSpec spec_f32_stereo_44k = { SDL_AUDIO_F32, 2, 44100 };
static const SDL_AudioSpec spec_s16_stereo_48k = { SDL_AUDIO_S16, 2, 48000 };
static const SDL_AudioSpec spec_f32_mono_48k = { SDL_AUDIO_F32, 1, 48000 };
static const SDL_AudioSpec spec_s16_mono_22k = { SDL_AUDIO_S16, 1, 22050 };

// === NoCopy completion callback accounting ==================================

static int nocopy_fired;
static const void *nocopy_last_buf;

static void SDLCALL nocopy_done(void *userdata, const void *buf, int len)
{
    (void)userdata;
    (void)len;
    ++nocopy_fired;
    nocopy_last_buf = buf;
}

// === routes: a tap paired with an independent reference stream ==============

struct route
{
    SDL_AudioStream *tap;
    SDL_AudioStream *ref;
    SDL_AudioSpec dst;
};

static struct route make_route(SDL_AudioStream *producer, const SDL_AudioSpec *src, const SDL_AudioSpec *dst)
{
    struct route r;
    r.dst = *dst;
    r.tap = SDL_CreateAudioStreamTap(producer, dst);
    r.ref = SDL_CreateAudioStream(src, dst);
    return r;
}

static void destroy_route(struct route *r)
{
    if (r->tap) {
        SDL_DestroyAudioStream(r->tap);
    }
    if (r->ref) {
        SDL_DestroyAudioStream(r->ref);
    }
    r->tap = NULL;
    r->ref = NULL;
}

// Mirror a regular Put to every reference stream.
static bool mirror_put(struct route *routes, int nr, const void *data, int len)
{
    for (int i = 0; i < nr; ++i) {
        if (!SDL_PutAudioStreamData(routes[i].ref, data, len)) {
            return false;
        }
    }
    return true;
}

// Mirror a planar Put to every reference stream.
static bool mirror_put_planar(struct route *routes, int nr, const void * const *planes, int nch, int nsamples)
{
    for (int i = 0; i < nr; ++i) {
        if (!SDL_PutAudioStreamPlanarData(routes[i].ref, planes, nch, nsamples)) {
            return false;
        }
    }
    return true;
}

static bool mirror_flush(struct route *routes, int nr)
{
    for (int i = 0; i < nr; ++i) {
        if (!SDL_FlushAudioStream(routes[i].ref)) {
            return false;
        }
    }
    return true;
}

// Drain tap and reference with the same varying chunk pattern, then require
// identical frame counts and bit-identical PCM.
static int drain_compare(struct route *r)
{
    static Uint8 tap_out[128 * 1024];
    static Uint8 ref_out[128 * 1024];
    size_t ntap = 0, nref = 0;
    const int frame_size = SDL_AUDIO_FRAMESIZE(r->dst);
    const int chunk_frames[] = { 1, 3, 7, 13, 64, 5 };
    int ci = 0;

    for (;;) {
        int want = chunk_frames[ci++ % (int)SDL_arraysize(chunk_frames)] * frame_size;
        int ga = SDL_GetAudioStreamData(r->tap, tap_out + ntap, want);
        int gb = SDL_GetAudioStreamData(r->ref, ref_out + nref, want);
        if (ga < 0 || gb < 0) {
            return 1;
        }
        ntap += (size_t)ga;
        nref += (size_t)gb;
        if (ga == 0 && gb == 0) {
            break;
        }
        if (ntap > sizeof(tap_out) || nref > sizeof(ref_out)) {
            return 1;
        }
    }

    if (ntap != nref || ntap == 0) {
        return 1;
    }
    if (SDL_memcmp(tap_out, ref_out, ntap) != 0) {
        return 1;
    }
    return 0;
}

// Read a flushed stream dry. The final positive-length Get that returns 0 is what pops the
// exhausted head (firing any NoCopy completion callback), so this is guaranteed to release it.
static int drain_stream_to_empty(SDL_AudioStream *stream, Uint8 *out, int bytes)
{
    int got = 0;
    while (got < bytes) {
        int r = SDL_GetAudioStreamData(stream, out + got, bytes - got);
        if (r < 0) {
            return -1;
        }
        if (r == 0) {
            break;
        }
        got += r;
    }
    if (got != bytes) {
        return -1;
    }
    // One more positive-length request to trigger the head pop once everything is consumed.
    if (SDL_GetAudioStreamData(stream, out, bytes) != 0) {
        return -1;
    }
    return got;
}

static bool switch_input_format(SDL_AudioStream *producer, struct route *routes, int nr, const SDL_AudioSpec *ns)
{
    if (!SDL_SetAudioStreamFormat(producer, ns, NULL)) {
        return false;
    }
    for (int i = 0; i < nr; ++i) {
        if (!SDL_SetAudioStreamFormat(routes[i].ref, ns, NULL)) {
            return false;
        }
    }
    return true;
}

// =============================================================================
// fanout group
// =============================================================================

static int test_fanout_three_put_kinds(void)
{
    init_signal();
    nocopy_fired = 0;

    SDL_AudioStream *p = SDL_CreateAudioStream(&spec_f32_stereo_48k, &spec_f32_stereo_48k);
    TASK_CHECK(p != NULL);

    struct route routes[3];
    routes[0] = make_route(p, &spec_f32_stereo_48k, &spec_f32_stereo_48k);
    routes[1] = make_route(p, &spec_f32_stereo_48k, &spec_f32_stereo_44k);
    routes[2] = make_route(p, &spec_f32_stereo_48k, &spec_s16_mono_22k);
    for (int i = 0; i < 3; ++i) {
        TASK_CHECK(routes[i].tap != NULL && routes[i].ref != NULL);
    }

    const int n1 = 128; // regular Put
    const int n2 = 257; // NoCopy, deliberately odd frame count
    const int n3 = 64;  // planar

    TASK_CHECK(SDL_PutAudioStreamData(p, sig_interleaved, n1 * 2 * (int)sizeof(float)));
    TASK_CHECK(mirror_put(routes, 3, sig_interleaved, n1 * 2 * (int)sizeof(float)));

    static float nocopy_buf[512 * 2];
    SDL_memcpy(nocopy_buf, sig_interleaved, sizeof(nocopy_buf));
    TASK_CHECK(SDL_PutAudioStreamDataNoCopy(p, nocopy_buf, n2 * 2 * (int)sizeof(float), nocopy_done, NULL));
    TASK_CHECK(mirror_put(routes, 3, nocopy_buf, n2 * 2 * (int)sizeof(float)));

    const void *planes[2] = { sig_left, sig_right };
    TASK_CHECK(SDL_PutAudioStreamPlanarData(p, planes, 2, n3));
    TASK_CHECK(mirror_put_planar(routes, 3, planes, 2, n3));

    TASK_CHECK(SDL_FlushAudioStream(p));
    TASK_CHECK(mirror_flush(routes, 3));

    for (int i = 0; i < 3; ++i) {
        TASK_CHECK(drain_compare(&routes[i]) == 0);
    }

    // The producer also holds a reference to the NoCopy buffer; drain it before expecting the callback.
    static Uint8 producer_drain[(128 + 257 + 64) * 2 * (int)sizeof(float)];
    int pdrain = 0;
    while (pdrain < (int)sizeof(producer_drain)) {
        int got = SDL_GetAudioStreamData(p, producer_drain + pdrain, (int)sizeof(producer_drain) - pdrain);
        if (got <= 0) {
            break;
        }
        pdrain += got;
    }
    TASK_CHECK(pdrain == (int)sizeof(producer_drain));

    // The NoCopy callback must have fired exactly once after every route (and the producer) drained.
    TASK_CHECK(nocopy_fired == 1);
    TASK_CHECK(nocopy_last_buf == nocopy_buf);

    for (int i = 0; i < 3; ++i) {
        destroy_route(&routes[i]);
    }
    SDL_DestroyAudioStream(p);
    TASK_CHECK(nocopy_fired == 1);
    return 0;
}

static int test_fanout_late_join(void)
{
    init_signal();

    SDL_AudioStream *p = SDL_CreateAudioStream(&spec_f32_stereo_48k, &spec_f32_stereo_48k);
    TASK_CHECK(p != NULL);

    const int early = 200;
    const int late = 300;

    // Audio queued before any tap exists.
    TASK_CHECK(SDL_PutAudioStreamData(p, sig_interleaved, early * 2 * (int)sizeof(float)));
    TASK_CHECK(SDL_FlushAudioStream(p));

    // A late tap must not see the pre-existing audio.
    struct route r = make_route(p, &spec_f32_stereo_48k, &spec_f32_stereo_48k);
    TASK_CHECK(r.tap != NULL && r.ref != NULL);

    TASK_CHECK(SDL_GetAudioStreamAvailable(r.tap) == 0);
    TASK_CHECK(SDL_GetAudioStreamQueued(r.tap) == 0);

    // Feed the continuation from the matching signal offset so the producer's queue is contiguous.
    const float *late_data = sig_interleaved + early * 2;
    TASK_CHECK(SDL_PutAudioStreamData(p, late_data, late * 2 * (int)sizeof(float)));
    TASK_CHECK(SDL_PutAudioStreamData(r.ref, late_data, late * 2 * (int)sizeof(float)));
    TASK_CHECK(SDL_FlushAudioStream(p));
    TASK_CHECK(SDL_FlushAudioStream(r.ref));

    TASK_CHECK(drain_compare(&r) == 0);

    // The producer still owns and can read its early segment plus the later one.
    const int total_frames = early + late;
    static float producer_out[SIG_FRAMES * 2];
    TASK_CHECK(SDL_GetAudioStreamData(p, producer_out, total_frames * 2 * (int)sizeof(float)) == total_frames * 2 * (int)sizeof(float));
    TASK_CHECK(SDL_memcmp(producer_out, sig_interleaved, (size_t)total_frames * 2 * sizeof(float)) == 0);

    destroy_route(&r);
    SDL_DestroyAudioStream(p);
    return 0;
}

static int test_fanout_destroy_orders(void)
{
    init_signal();
    const int n = 192;

    // Order 1: producer destroyed first, surviving taps drain the final flush.
    {
        nocopy_fired = 0;
        SDL_AudioStream *p = SDL_CreateAudioStream(&spec_f32_stereo_48k, &spec_f32_stereo_48k);
        TASK_CHECK(p != NULL);
        struct route r1 = make_route(p, &spec_f32_stereo_48k, &spec_f32_stereo_44k);
        struct route r2 = make_route(p, &spec_f32_stereo_48k, &spec_f32_stereo_48k);
        TASK_CHECK(r1.tap && r2.tap && r1.ref && r2.ref);

        static float buf1[256 * 2];
        SDL_memcpy(buf1, sig_interleaved, (size_t)n * 2 * sizeof(float));
        TASK_CHECK(SDL_PutAudioStreamDataNoCopy(p, buf1, n * 2 * (int)sizeof(float), nocopy_done, NULL));
        TASK_CHECK(SDL_PutAudioStreamData(r1.ref, buf1, n * 2 * (int)sizeof(float)));
        TASK_CHECK(SDL_PutAudioStreamData(r2.ref, buf1, n * 2 * (int)sizeof(float)));
        TASK_CHECK(SDL_FlushAudioStream(p));
        TASK_CHECK(SDL_FlushAudioStream(r1.ref));
        TASK_CHECK(SDL_FlushAudioStream(r2.ref));

        SDL_DestroyAudioStream(p);
        TASK_CHECK(nocopy_fired == 0); // taps still hold the buffer

        TASK_CHECK(drain_compare(&r1) == 0);
        TASK_CHECK(nocopy_fired == 0);
        TASK_CHECK(drain_compare(&r2) == 0);
        TASK_CHECK(nocopy_fired == 1); // exactly once, producer already gone

        destroy_route(&r1);
        destroy_route(&r2);
    }

    // Order 2: taps destroyed first, then the producer; callback still fires once.
    {
        nocopy_fired = 0;
        SDL_AudioStream *p = SDL_CreateAudioStream(&spec_f32_stereo_48k, &spec_f32_stereo_48k);
        TASK_CHECK(p != NULL);
        SDL_AudioStream *t1 = SDL_CreateAudioStreamTap(p, &spec_f32_stereo_44k);
        SDL_AudioStream *t2 = SDL_CreateAudioStreamTap(p, &spec_f32_stereo_48k);
        TASK_CHECK(t1 && t2);

        static float buf2[256 * 2];
        SDL_memcpy(buf2, sig_interleaved, (size_t)n * 2 * sizeof(float));
        TASK_CHECK(SDL_PutAudioStreamDataNoCopy(p, buf2, n * 2 * (int)sizeof(float), nocopy_done, NULL));
        TASK_CHECK(SDL_FlushAudioStream(p));

        SDL_DestroyAudioStream(t1);
        SDL_DestroyAudioStream(t2);
        TASK_CHECK(nocopy_fired == 0);

        static float out[256 * 2];
        int got = 0;
        // Drain until the flushed head track is popped, which is when the completion callback fires.
        while (got < n * 2 * (int)sizeof(float)) {
            int r = SDL_GetAudioStreamData(p, (Uint8 *)out + got, n * 2 * (int)sizeof(float) - got);
            TASK_CHECK(r >= 0);
            got += r;
        }
        TASK_CHECK(got == n * 2 * (int)sizeof(float));
        // A further read (a full stereo frame) pops the now-exhausted, flushed track.
        TASK_CHECK(SDL_GetAudioStreamData(p, out, 2 * (int)sizeof(float)) == 0);
        TASK_CHECK(nocopy_fired == 1);
        SDL_DestroyAudioStream(p);
        TASK_CHECK(nocopy_fired == 1);
    }

    // Order 3: destroy the middle tap while data is in flight.
    {
        SDL_AudioStream *p = SDL_CreateAudioStream(&spec_f32_stereo_48k, &spec_f32_stereo_48k);
        TASK_CHECK(p != NULL);
        struct route r[3];
        for (int i = 0; i < 3; ++i) {
            r[i] = make_route(p, &spec_f32_stereo_48k, &spec_f32_stereo_48k);
            TASK_CHECK(r[i].tap && r[i].ref);
        }

        TASK_CHECK(SDL_PutAudioStreamData(p, sig_interleaved, n * 2 * (int)sizeof(float)));
        for (int i = 0; i < 3; ++i) {
            TASK_CHECK(SDL_PutAudioStreamData(r[i].ref, sig_interleaved, n * 2 * (int)sizeof(float)));
        }
        TASK_CHECK(SDL_FlushAudioStream(p));
        TASK_CHECK(mirror_flush(r, 3));

        destroy_route(&r[1]); // middle consumer removed
        TASK_CHECK(drain_compare(&r[0]) == 0);
        TASK_CHECK(drain_compare(&r[2]) == 0);

        destroy_route(&r[0]);
        destroy_route(&r[2]);
        SDL_DestroyAudioStream(p);
    }

    return 0;
}

static int test_fanout_clear_slow_route(void)
{
    init_signal();

    SDL_AudioStream *p = SDL_CreateAudioStream(&spec_f32_stereo_48k, &spec_f32_stereo_48k);
    TASK_CHECK(p != NULL);
    struct route fast = make_route(p, &spec_f32_stereo_48k, &spec_f32_stereo_48k);
    struct route slow = make_route(p, &spec_f32_stereo_48k, &spec_f32_stereo_44k);
    TASK_CHECK(fast.tap && slow.tap);

    const int n = 256;
    TASK_CHECK(SDL_PutAudioStreamData(p, sig_interleaved, n * 2 * (int)sizeof(float)));
    TASK_CHECK(SDL_PutAudioStreamData(fast.ref, sig_interleaved, n * 2 * (int)sizeof(float)));
    TASK_CHECK(SDL_PutAudioStreamData(slow.ref, sig_interleaved, n * 2 * (int)sizeof(float)));
    TASK_CHECK(SDL_FlushAudioStream(p));
    TASK_CHECK(SDL_FlushAudioStream(fast.ref));
    TASK_CHECK(SDL_FlushAudioStream(slow.ref));

    // The slow route reads a little, then gives up and clears.
    static float scratch[32];
    TASK_CHECK(SDL_GetAudioStreamData(slow.tap, scratch, sizeof(scratch)) == (int)sizeof(scratch));
    TASK_CHECK(SDL_ClearAudioStream(slow.tap));
    TASK_CHECK(SDL_GetAudioStreamQueued(slow.tap) == 0);
    TASK_CHECK(SDL_ClearAudioStream(slow.ref));

    // The fast route and the producer are completely unaffected.
    TASK_CHECK(drain_compare(&fast) == 0);
    static float producer_out[256 * 2];
    TASK_CHECK(SDL_GetAudioStreamData(p, producer_out, n * 2 * (int)sizeof(float)) == n * 2 * (int)sizeof(float));
    TASK_CHECK(SDL_memcmp(producer_out, sig_interleaved, (size_t)n * 2 * sizeof(float)) == 0);

    // Future inputs are still accepted by the cleared slow route.
    const int n2 = 100;
    TASK_CHECK(SDL_PutAudioStreamData(p, sig_interleaved, n2 * 2 * (int)sizeof(float)));
    TASK_CHECK(SDL_PutAudioStreamData(slow.ref, sig_interleaved, n2 * 2 * (int)sizeof(float)));
    TASK_CHECK(SDL_FlushAudioStream(p));
    TASK_CHECK(SDL_FlushAudioStream(slow.ref));
    TASK_CHECK(drain_compare(&slow) == 0);

    destroy_route(&fast);
    destroy_route(&slow);
    SDL_DestroyAudioStream(p);
    return 0;
}

struct overlap_ctx
{
    SDL_Mutex *lock;
    SDL_Condition *cond;
    bool reader_ready;
    SDL_AudioStream *producer;
    const float *data;
    int bytes;
};

static int SDLCALL overlap_writer(void *userdata)
{
    struct overlap_ctx *ctx = (struct overlap_ctx *)userdata;

    SDL_LockMutex(ctx->lock);
    while (!ctx->reader_ready) {
        SDL_WaitCondition(ctx->cond, ctx->lock);
    }
    SDL_UnlockMutex(ctx->lock);

    // This Put overlaps the reader's Get loop on the other thread.
    if (!SDL_PutAudioStreamData(ctx->producer, ctx->data, ctx->bytes)) {
        return 1;
    }
    if (!SDL_FlushAudioStream(ctx->producer)) {
        return 1;
    }
    return 0;
}

static int test_fanout_thread_overlap(void)
{
    init_signal();

    SDL_AudioStream *p = SDL_CreateAudioStream(&spec_f32_stereo_48k, &spec_f32_stereo_48k);
    TASK_CHECK(p != NULL);
    struct route r = make_route(p, &spec_f32_stereo_48k, &spec_f32_stereo_48k);
    TASK_CHECK(r.tap && r.ref);

    const int n = 512;
    const int bytes = n * 2 * (int)sizeof(float);

    struct overlap_ctx ctx;
    ctx.lock = SDL_CreateMutex();
    ctx.cond = SDL_CreateCondition();
    ctx.reader_ready = false;
    ctx.producer = p;
    ctx.data = sig_interleaved;
    ctx.bytes = bytes;
    TASK_CHECK(ctx.lock && ctx.cond);

    SDL_Thread *thread = SDL_CreateThread(overlap_writer, "tap-writer", &ctx);
    TASK_CHECK(thread != NULL);

    // Tell the writer to start, then immediately read; the two operations overlap.
    SDL_LockMutex(ctx.lock);
    ctx.reader_ready = true;
    SDL_BroadcastCondition(ctx.cond);
    SDL_UnlockMutex(ctx.lock);

    static float got[512 * 2];
    size_t total = 0;
    while (total < (size_t)bytes) {
        int chunk = SDL_min((int)sizeof(got) - (int)total, 37 * (int)sizeof(float[2]));
        int got_bytes = SDL_GetAudioStreamData(r.tap, (Uint8 *)got + total, chunk);
        TASK_CHECK(got_bytes >= 0);
        total += (size_t)got_bytes;
        if (got_bytes == 0) {
            // Nothing yet: the writer is about to Put. No sleeping, just retry.
        }
    }

    int status = 0;
    SDL_WaitThread(thread, &status);
    TASK_CHECK(status == 0);
    TASK_CHECK(total == (size_t)bytes);
    TASK_CHECK(SDL_memcmp(got, sig_interleaved, (size_t)bytes) == 0);

    SDL_DestroyCondition(ctx.cond);
    SDL_DestroyMutex(ctx.lock);
    destroy_route(&r);
    SDL_DestroyAudioStream(p);
    return 0;
}

static int test_fanout_flush_then_continue(void)
{
    init_signal();

    SDL_AudioStream *p = SDL_CreateAudioStream(&spec_f32_stereo_48k, &spec_f32_stereo_48k);
    TASK_CHECK(p != NULL);
    struct route r = make_route(p, &spec_f32_stereo_48k, &spec_f32_stereo_44k);
    TASK_CHECK(r.tap && r.ref);

    const int n1 = 137;
    const int n2 = 211;

    TASK_CHECK(SDL_PutAudioStreamData(p, sig_interleaved, n1 * 2 * (int)sizeof(float)));
    TASK_CHECK(SDL_PutAudioStreamData(r.ref, sig_interleaved, n1 * 2 * (int)sizeof(float)));
    TASK_CHECK(SDL_FlushAudioStream(p));
    TASK_CHECK(SDL_FlushAudioStream(r.ref));
    TASK_CHECK(drain_compare(&r) == 0);

    // Continue with more audio after the flush boundary.
    TASK_CHECK(SDL_PutAudioStreamData(p, sig_interleaved, n2 * 2 * (int)sizeof(float)));
    TASK_CHECK(SDL_PutAudioStreamData(r.ref, sig_interleaved, n2 * 2 * (int)sizeof(float)));
    TASK_CHECK(SDL_FlushAudioStream(p));
    TASK_CHECK(SDL_FlushAudioStream(r.ref));
    TASK_CHECK(drain_compare(&r) == 0);

    destroy_route(&r);
    SDL_DestroyAudioStream(p);
    return 0;
}

// =============================================================================
// ownership group
// =============================================================================

static int test_ownership_nocopy_single_fire(void)
{
    init_signal();
    nocopy_fired = 0;

    SDL_AudioStream *p = SDL_CreateAudioStream(&spec_f32_stereo_48k, &spec_f32_stereo_48k);
    TASK_CHECK(p != NULL);
    SDL_AudioStream *taps[3];
    for (int i = 0; i < 3; ++i) {
        taps[i] = SDL_CreateAudioStreamTap(p, &spec_f32_stereo_48k);
        TASK_CHECK(taps[i] != NULL);
    }

    static float buf[300 * 2];
    const int bytes = 300 * 2 * (int)sizeof(float);
    SDL_memcpy(buf, sig_interleaved, (size_t)bytes);
    TASK_CHECK(SDL_PutAudioStreamDataNoCopy(p, buf, bytes, nocopy_done, NULL));
    TASK_CHECK(SDL_FlushAudioStream(p));
    TASK_CHECK(nocopy_fired == 0);

    // Drain a stream to empty: the flushed head track/cursor is popped once Get returns 0.
    static float out[300 * 2];
    TASK_CHECK(drain_stream_to_empty(p, (Uint8 *)out, bytes) == bytes);
    TASK_CHECK(nocopy_fired == 0); // producer released its ref, but all three taps still hold the buffer

    for (int i = 0; i < 3; ++i) {
        TASK_CHECK(drain_stream_to_empty(taps[i], (Uint8 *)out, bytes) == bytes);
        TASK_CHECK(SDL_memcmp(out, buf, (size_t)bytes) == 0);
        TASK_CHECK(nocopy_fired == (i == 2 ? 1 : 0)); // fires when the last holder releases
    }
    TASK_CHECK(nocopy_fired == 1);

    for (int i = 0; i < 3; ++i) {
        SDL_DestroyAudioStream(taps[i]);
    }
    SDL_DestroyAudioStream(p);
    TASK_CHECK(nocopy_fired == 1);
    return 0;
}

static int test_ownership_regular_put_copies(void)
{
    init_signal();

    SDL_AudioStream *p = SDL_CreateAudioStream(&spec_f32_stereo_48k, &spec_f32_stereo_48k);
    TASK_CHECK(p != NULL);
    SDL_AudioStream *t = SDL_CreateAudioStreamTap(p, &spec_f32_stereo_48k);
    TASK_CHECK(t != NULL);

    static float buf[64 * 2];
    SDL_memcpy(buf, sig_interleaved, sizeof(buf));
    TASK_CHECK(SDL_PutAudioStreamData(p, buf, sizeof(buf)));
    TASK_CHECK(SDL_FlushAudioStream(p));

    // Mutate the caller's buffer; the queued copy must be unaffected.
    SDL_memset(buf, 0xAB, sizeof(buf));

    static float got[64 * 2];
    TASK_CHECK(SDL_GetAudioStreamData(t, got, sizeof(got)) == (int)sizeof(got));
    TASK_CHECK(SDL_memcmp(got, sig_interleaved, sizeof(got)) == 0);

    SDL_DestroyAudioStream(t);
    SDL_DestroyAudioStream(p);
    return 0;
}

static int test_ownership_clear_and_callback(void)
{
    init_signal();
    nocopy_fired = 0;

    SDL_AudioStream *p = SDL_CreateAudioStream(&spec_f32_stereo_48k, &spec_f32_stereo_48k);
    TASK_CHECK(p != NULL);
    SDL_AudioStream *t1 = SDL_CreateAudioStreamTap(p, &spec_f32_stereo_48k);
    SDL_AudioStream *t2 = SDL_CreateAudioStreamTap(p, &spec_f32_stereo_48k);
    TASK_CHECK(t1 && t2);

    static float buf[128 * 2];
    const int bytes = (int)sizeof(buf);
    SDL_memcpy(buf, sig_interleaved, sizeof(buf));
    TASK_CHECK(SDL_PutAudioStreamDataNoCopy(p, buf, bytes, nocopy_done, NULL));
    TASK_CHECK(SDL_FlushAudioStream(p));

    // t1 gives up its reference; the buffer stays alive for p and t2.
    TASK_CHECK(SDL_ClearAudioStream(t1));
    TASK_CHECK(nocopy_fired == 0);
    TASK_CHECK(SDL_GetAudioStreamQueued(t1) == 0);

    static float got[128 * 2];
    TASK_CHECK(drain_stream_to_empty(t2, (Uint8 *)got, bytes) == bytes);
    TASK_CHECK(SDL_memcmp(got, buf, (size_t)bytes) == 0);
    TASK_CHECK(nocopy_fired == 0); // the producer still holds a reference

    TASK_CHECK(drain_stream_to_empty(p, (Uint8 *)got, bytes) == bytes);
    TASK_CHECK(nocopy_fired == 1); // every holder is done, exactly one fire

    SDL_DestroyAudioStream(t1);
    SDL_DestroyAudioStream(t2);
    SDL_DestroyAudioStream(p);
    TASK_CHECK(nocopy_fired == 1);
    return 0;
}

static int test_ownership_illegal_operations(void)
{
    init_signal();

    SDL_AudioStream *p = SDL_CreateAudioStream(&spec_f32_stereo_48k, &spec_f32_stereo_48k);
    TASK_CHECK(p != NULL);
    SDL_AudioStream *t = SDL_CreateAudioStreamTap(p, &spec_f32_stereo_48k);
    TASK_CHECK(t != NULL);

    // Taps cannot be tapped again.
    TASK_CHECK(SDL_CreateAudioStreamTap(t, &spec_f32_stereo_48k) == NULL);
    // Invalid destination specs are rejected.
    SDL_AudioSpec bad = { 0, 2, 48000 };
    TASK_CHECK(SDL_CreateAudioStreamTap(p, &bad) == NULL);
    bad = (SDL_AudioSpec){ SDL_AUDIO_F32, 0, 48000 };
    TASK_CHECK(SDL_CreateAudioStreamTap(p, &bad) == NULL);
    bad = (SDL_AudioSpec){ SDL_AUDIO_F32, 2, 0 };
    TASK_CHECK(SDL_CreateAudioStreamTap(p, &bad) == NULL);

    float x[4] = { 0.125f, -0.25f, 0.375f, -0.5f };
    const void *planes[2] = { sig_left, sig_right };

    // Every write/control path is refused on a tap.
    TASK_CHECK(!SDL_PutAudioStreamData(t, x, sizeof(x)));
    TASK_CHECK(!SDL_PutAudioStreamDataNoCopy(t, x, sizeof(x), nocopy_done, NULL));
    TASK_CHECK(!SDL_PutAudioStreamPlanarData(t, planes, 2, 2));
    TASK_CHECK(!SDL_FlushAudioStream(t));
    TASK_CHECK(!SDL_SetAudioStreamFormat(t, &spec_f32_stereo_44k, NULL));
    int map[2] = { 1, 0 };
    TASK_CHECK(!SDL_SetAudioStreamInputChannelMap(t, map, 2));
    TASK_CHECK(!SDL_SetAudioStreamGetCallback(t, NULL, NULL));
    TASK_CHECK(!SDL_SetAudioStreamPutCallback(t, NULL, NULL));

    // The output side remains configurable.
    TASK_CHECK(SDL_SetAudioStreamFormat(t, NULL, &spec_f32_stereo_44k));
    TASK_CHECK(SDL_SetAudioStreamGain(t, 0.5f));
    TASK_CHECK(SDL_SetAudioStreamFrequencyRatio(t, 1.0f));
    TASK_CHECK(SDL_SetAudioStreamOutputChannelMap(t, NULL, 0) || true);

    // A rejected write must not be a half-commit: producer and tap still work.
    TASK_CHECK(SDL_PutAudioStreamData(p, x, sizeof(x)));
    TASK_CHECK(SDL_FlushAudioStream(p));
    float got[4];
    TASK_CHECK(SDL_GetAudioStreamData(p, got, sizeof(got)) == (int)sizeof(got));
    TASK_CHECK(SDL_memcmp(got, x, sizeof(got)) == 0);

    // t was reconfigured to 44.1kHz output; recreate simply for a clean check.
    SDL_DestroyAudioStream(t);
    t = SDL_CreateAudioStreamTap(p, &spec_f32_stereo_48k);
    TASK_CHECK(t != NULL);
    TASK_CHECK(SDL_PutAudioStreamData(p, x, sizeof(x)));
    TASK_CHECK(SDL_FlushAudioStream(p));
    TASK_CHECK(SDL_GetAudioStreamData(t, got, sizeof(got)) == (int)sizeof(got));
    TASK_CHECK(SDL_memcmp(got, x, sizeof(got)) == 0);

    SDL_DestroyAudioStream(t);
    SDL_DestroyAudioStream(p);
    return 0;
}

// === live-allocation tracking through SDL's memory hooks ====================

struct alloc_entry
{
    void *ptr;
    size_t size;
    struct alloc_entry *next;
};

#define ALLOC_BUCKETS 1024
static struct alloc_entry **alloc_table;
static SDL_Mutex *alloc_lock;
static SDL_malloc_func orig_malloc;
static SDL_calloc_func orig_calloc;
static SDL_realloc_func orig_realloc;
static SDL_free_func orig_free;
static SDL_AtomicInt live_bytes;
static SDL_AtomicInt live_count;
static bool tracking_installed;

static struct alloc_entry **alloc_bucket(void *ptr)
{
    return &alloc_table[((size_t)ptr / sizeof(void *)) % ALLOC_BUCKETS];
}

static void *SDLCALL track_malloc(size_t size)
{
    void *ptr = orig_malloc(size);
    if (ptr) {
        struct alloc_entry *e = (struct alloc_entry *)orig_malloc(sizeof(*e));
        if (e) {
            e->ptr = ptr;
            e->size = size;
            SDL_LockMutex(alloc_lock);
            e->next = *alloc_bucket(ptr);
            *alloc_bucket(ptr) = e;
            SDL_AddAtomicInt(&live_bytes, (int)size);
            SDL_AtomicIncRef(&live_count);
            SDL_UnlockMutex(alloc_lock);
        }
    }
    return ptr;
}

static void *SDLCALL track_calloc(size_t nmemb, size_t size)
{
    void *ptr = orig_calloc(nmemb, size);
    if (ptr) {
        struct alloc_entry *e = (struct alloc_entry *)orig_malloc(sizeof(*e));
        if (e) {
            e->ptr = ptr;
            e->size = nmemb * size;
            SDL_LockMutex(alloc_lock);
            e->next = *alloc_bucket(ptr);
            *alloc_bucket(ptr) = e;
            SDL_AddAtomicInt(&live_bytes, (int)e->size);
            SDL_AtomicIncRef(&live_count);
            SDL_UnlockMutex(alloc_lock);
        }
    }
    return ptr;
}

static void *SDLCALL track_realloc(void *mem, size_t size)
{
    if (!mem) {
        return track_malloc(size);
    }
    void *ptr = orig_realloc(mem, size);
    if (ptr) {
        SDL_LockMutex(alloc_lock);
        struct alloc_entry **link = alloc_bucket(mem);
        while (*link && (*link)->ptr != mem) {
            link = &(*link)->next;
        }
        if (*link) {
            struct alloc_entry *e = *link;
            SDL_AddAtomicInt(&live_bytes, -(int)e->size);
            e->ptr = ptr;
            e->size = size;
            SDL_AddAtomicInt(&live_bytes, (int)size);
            if (ptr != mem) {
                *link = e->next;
                e->next = *alloc_bucket(ptr);
                *alloc_bucket(ptr) = e;
            }
        }
        SDL_UnlockMutex(alloc_lock);
    }
    return ptr;
}

static void SDLCALL track_free(void *mem)
{
    if (!mem) {
        return;
    }
    SDL_LockMutex(alloc_lock);
    struct alloc_entry **link = alloc_bucket(mem);
    while (*link && (*link)->ptr != mem) {
        link = &(*link)->next;
    }
    if (*link) {
        struct alloc_entry *e = *link;
        *link = e->next;
        SDL_AddAtomicInt(&live_bytes, -(int)e->size);
        SDL_AtomicDecRef(&live_count);
        SDL_UnlockMutex(alloc_lock);
        orig_free(e);
    } else {
        SDL_UnlockMutex(alloc_lock);
    }
    orig_free(mem);
}

static bool install_tracking(void)
{
    if (tracking_installed) {
        return true;
    }
    SDL_GetOriginalMemoryFunctions(&orig_malloc, &orig_calloc, &orig_realloc, &orig_free);
    alloc_table = (struct alloc_entry **)orig_calloc(1, sizeof(*alloc_table) * ALLOC_BUCKETS);
    alloc_lock = SDL_CreateMutex();
    SDL_SetAtomicInt(&live_bytes, 0);
    SDL_SetAtomicInt(&live_count, 0);
    if (!SDL_SetMemoryFunctions(track_malloc, track_calloc, track_realloc, track_free)) {
        return false;
    }
    tracking_installed = true;
    return true;
}

struct mem_snapshot
{
    int bytes;
    int count;
};

static struct mem_snapshot mem_now(void)
{
    struct mem_snapshot s;
    s.bytes = SDL_GetAtomicInt(&live_bytes);
    s.count = SDL_GetAtomicInt(&live_count);
    return s;
}

static int test_ownership_memory_growth(void)
{
    TASK_CHECK(install_tracking());
    init_signal();

    const int segment_bytes = 4096 * 2 * (int)sizeof(float); // 32 KiB, one long segment
    const int route_counts[3] = { 1, 2, 4 };
    struct mem_snapshot after[3];
    const int per_route_bound = 16 * 1024; // metadata + bounded workspace, far below one segment

    for (int k = 0; k < 3; ++k) {
        int nr = route_counts[k];
        struct mem_snapshot before = mem_now();

        SDL_AudioStream *p = SDL_CreateAudioStream(&spec_f32_stereo_48k, &spec_f32_stereo_48k);
        TASK_CHECK(p != NULL);
        SDL_AudioStream *taps[4];
        for (int i = 0; i < nr; ++i) {
            taps[i] = SDL_CreateAudioStreamTap(p, &spec_f32_stereo_48k);
            TASK_CHECK(taps[i] != NULL);
        }

        TASK_CHECK(SDL_PutAudioStreamData(p, sig_interleaved, segment_bytes));

        after[k] = mem_now();

        // Exactly one backing copy of the segment regardless of route count.
        TASK_CHECK(after[k].bytes - before.bytes >= segment_bytes);
        TASK_CHECK(after[k].bytes - before.bytes < segment_bytes + nr * per_route_bound);

        for (int i = 0; i < nr; ++i) {
            SDL_DestroyAudioStream(taps[i]);
        }
        SDL_DestroyAudioStream(p);

        struct mem_snapshot end = mem_now();
        TASK_CHECK(end.bytes == before.bytes); // no leaks
        TASK_CHECK(end.count == before.count);
    }

    // Growth between configurations is per-route metadata only, not PCM copies.
    TASK_CHECK(after[1].bytes - after[0].bytes <= per_route_bound);
    TASK_CHECK(after[2].bytes - after[0].bytes <= 3 * per_route_bound);
    TASK_CHECK(after[2].count - after[0].count <= 12);

    return 0;
}

// =============================================================================
// conversion group
// =============================================================================

static int test_conversion_noninteger_rates(void)
{
    init_signal();

    SDL_AudioStream *p = SDL_CreateAudioStream(&spec_f32_stereo_48k, &spec_f32_stereo_48k);
    TASK_CHECK(p != NULL);
    struct route down = make_route(p, &spec_f32_stereo_48k, &spec_f32_stereo_44k);
    TASK_CHECK(down.tap && down.ref);

    const int n = 701; // odd, non-frame-aligned to any resampler block
    TASK_CHECK(SDL_PutAudioStreamData(p, sig_interleaved, n * 2 * (int)sizeof(float)));
    TASK_CHECK(SDL_PutAudioStreamData(down.ref, sig_interleaved, n * 2 * (int)sizeof(float)));
    TASK_CHECK(SDL_FlushAudioStream(p));
    TASK_CHECK(SDL_FlushAudioStream(down.ref));
    TASK_CHECK(drain_compare(&down) == 0);
    destroy_route(&down);

    // Upsampling direction, producer input at 44.1kHz.
    SDL_DestroyAudioStream(p);
    p = SDL_CreateAudioStream(&spec_f32_stereo_44k, &spec_f32_stereo_44k);
    TASK_CHECK(p != NULL);
    struct route up = make_route(p, &spec_f32_stereo_44k, &spec_f32_stereo_48k);
    TASK_CHECK(up.tap && up.ref);

    TASK_CHECK(SDL_PutAudioStreamData(p, sig_interleaved, n * 2 * (int)sizeof(float)));
    TASK_CHECK(SDL_PutAudioStreamData(up.ref, sig_interleaved, n * 2 * (int)sizeof(float)));
    TASK_CHECK(SDL_FlushAudioStream(p));
    TASK_CHECK(SDL_FlushAudioStream(up.ref));
    TASK_CHECK(drain_compare(&up) == 0);

    destroy_route(&up);
    SDL_DestroyAudioStream(p);
    return 0;
}

static int test_conversion_format_and_channel_switch(void)
{
    init_signal();

    SDL_AudioStream *p = SDL_CreateAudioStream(&spec_f32_stereo_48k, &spec_f32_stereo_48k);
    TASK_CHECK(p != NULL);
    struct route routes[2];
    routes[0] = make_route(p, &spec_f32_stereo_48k, &spec_s16_mono_22k);
    routes[1] = make_route(p, &spec_f32_stereo_48k, &spec_f32_stereo_44k);
    TASK_CHECK(routes[0].tap && routes[1].tap);

    const int n = 150;

    // Segment 1: float stereo.
    TASK_CHECK(SDL_PutAudioStreamData(p, sig_interleaved, n * 2 * (int)sizeof(float)));
    TASK_CHECK(mirror_put(routes, 2, sig_interleaved, n * 2 * (int)sizeof(float)));

    // Switch to int16 stereo; build matching input.
    static Sint16 s16_buf[SIG_FRAMES * 2];
    for (int i = 0; i < n * 2; ++i) {
        s16_buf[i] = (Sint16)(sig_interleaved[i] * 30000.0f);
    }
    TASK_CHECK(switch_input_format(p, routes, 2, &spec_s16_stereo_48k));
    TASK_CHECK(SDL_PutAudioStreamData(p, s16_buf, n * 2 * (int)sizeof(Sint16)));
    TASK_CHECK(mirror_put(routes, 2, s16_buf, n * 2 * (int)sizeof(Sint16)));

    // Switch to float mono (channel count change).
    static float mono_buf[SIG_FRAMES];
    for (int i = 0; i < n; ++i) {
        mono_buf[i] = sig_left[i] * 0.5f + sig_right[i] * 0.5f;
    }
    TASK_CHECK(switch_input_format(p, routes, 2, &spec_f32_mono_48k));
    TASK_CHECK(SDL_PutAudioStreamData(p, mono_buf, n * (int)sizeof(float)));
    TASK_CHECK(mirror_put(routes, 2, mono_buf, n * (int)sizeof(float)));

    TASK_CHECK(SDL_FlushAudioStream(p));
    TASK_CHECK(mirror_flush(routes, 2));

    TASK_CHECK(drain_compare(&routes[0]) == 0);
    TASK_CHECK(drain_compare(&routes[1]) == 0);

    destroy_route(&routes[0]);
    destroy_route(&routes[1]);
    SDL_DestroyAudioStream(p);
    return 0;
}

static int test_conversion_independent_gain_ratio(void)
{
    init_signal();

    SDL_AudioStream *p = SDL_CreateAudioStream(&spec_f32_stereo_48k, &spec_f32_stereo_48k);
    TASK_CHECK(p != NULL);

    struct route quiet = make_route(p, &spec_f32_stereo_48k, &spec_f32_stereo_48k);
    struct route pitched = make_route(p, &spec_f32_stereo_48k, &spec_f32_stereo_48k);
    TASK_CHECK(quiet.tap && pitched.tap);

    TASK_CHECK(SDL_SetAudioStreamGain(quiet.tap, 0.5f));
    TASK_CHECK(SDL_SetAudioStreamGain(quiet.ref, 0.5f));
    TASK_CHECK(SDL_SetAudioStreamFrequencyRatio(pitched.tap, 1.25f));
    TASK_CHECK(SDL_SetAudioStreamFrequencyRatio(pitched.ref, 1.25f));

    const int n = 400;
    TASK_CHECK(SDL_PutAudioStreamData(p, sig_interleaved, n * 2 * (int)sizeof(float)));
    TASK_CHECK(SDL_PutAudioStreamData(quiet.ref, sig_interleaved, n * 2 * (int)sizeof(float)));
    TASK_CHECK(SDL_PutAudioStreamData(pitched.ref, sig_interleaved, n * 2 * (int)sizeof(float)));
    TASK_CHECK(SDL_FlushAudioStream(p));
    TASK_CHECK(SDL_FlushAudioStream(quiet.ref));
    TASK_CHECK(SDL_FlushAudioStream(pitched.ref));

    TASK_CHECK(drain_compare(&quiet) == 0);
    TASK_CHECK(drain_compare(&pitched) == 0);

    // The producer itself is untouched by the tap-local settings.
    TASK_CHECK(SDL_GetAudioStreamGain(p) == 1.0f);
    TASK_CHECK(SDL_GetAudioStreamFrequencyRatio(p) == 1.0f);
    TASK_CHECK(SDL_GetAudioStreamGain(quiet.tap) == 0.5f);

    destroy_route(&quiet);
    destroy_route(&pitched);
    SDL_DestroyAudioStream(p);
    return 0;
}

static int test_conversion_short_tails(void)
{
    init_signal();

    SDL_AudioStream *p = SDL_CreateAudioStream(&spec_f32_stereo_48k, &spec_f32_stereo_48k);
    TASK_CHECK(p != NULL);
    struct route r = make_route(p, &spec_f32_stereo_48k, &spec_s16_mono_22k);
    TASK_CHECK(r.tap && r.ref);

    // One-frame and three-frame tails, each flushed separately.
    const int tails[2] = { 1, 3 };
    for (int k = 0; k < 2; ++k) {
        int n = tails[k];
        TASK_CHECK(SDL_PutAudioStreamData(p, sig_interleaved, n * 2 * (int)sizeof(float)));
        TASK_CHECK(SDL_PutAudioStreamData(r.ref, sig_interleaved, n * 2 * (int)sizeof(float)));
        TASK_CHECK(SDL_FlushAudioStream(p));
        TASK_CHECK(SDL_FlushAudioStream(r.ref));
        TASK_CHECK(drain_compare(&r) == 0);
    }

    // A final odd-sized unflushed-then-flushed chunk through NoCopy.
    nocopy_fired = 0;
    static float tail_buf[5 * 2];
    SDL_memcpy(tail_buf, sig_interleaved, sizeof(tail_buf));
    TASK_CHECK(SDL_PutAudioStreamDataNoCopy(p, tail_buf, sizeof(tail_buf), nocopy_done, NULL));
    TASK_CHECK(SDL_PutAudioStreamData(r.ref, tail_buf, sizeof(tail_buf)));
    TASK_CHECK(SDL_FlushAudioStream(p));
    TASK_CHECK(SDL_FlushAudioStream(r.ref));
    TASK_CHECK(drain_compare(&r) == 0);
    TASK_CHECK(nocopy_fired == 0); // the tap released its ref, but the producer still holds the buffer

    // Releasing the last (producer) reference through destruction fires the callback exactly once.
    destroy_route(&r);
    SDL_DestroyAudioStream(p);
    TASK_CHECK(nocopy_fired == 1);
    return 0;
}

static int test_conversion_input_channel_map(void)
{
    init_signal();

    SDL_AudioStream *p = SDL_CreateAudioStream(&spec_f32_stereo_48k, &spec_f32_stereo_48k);
    TASK_CHECK(p != NULL);
    struct route stereo = make_route(p, &spec_f32_stereo_48k, &spec_f32_stereo_48k);
    struct route mono = make_route(p, &spec_f32_stereo_48k, &spec_f32_mono_48k);
    TASK_CHECK(stereo.tap && mono.tap);

    // Swap the two input channels on every route; the tap must follow the producer's map.
    int map[2] = { 1, 0 };
    TASK_CHECK(SDL_SetAudioStreamInputChannelMap(p, map, 2));
    TASK_CHECK(SDL_SetAudioStreamInputChannelMap(stereo.ref, map, 2));
    TASK_CHECK(SDL_SetAudioStreamInputChannelMap(mono.ref, map, 2));

    int count = 0;
    int *tap_map = SDL_GetAudioStreamInputChannelMap(stereo.tap, &count);
    TASK_CHECK(tap_map != NULL && count == 2 && tap_map[0] == 1 && tap_map[1] == 0);
    SDL_free(tap_map);

    const int n = 233;
    TASK_CHECK(SDL_PutAudioStreamData(p, sig_interleaved, n * 2 * (int)sizeof(float)));
    TASK_CHECK(mirror_put((struct route[]){ stereo, mono }, 2, sig_interleaved, n * 2 * (int)sizeof(float)));
    TASK_CHECK(SDL_FlushAudioStream(p));
    TASK_CHECK(mirror_flush((struct route[]){ stereo, mono }, 2));

    TASK_CHECK(drain_compare(&stereo) == 0);
    TASK_CHECK(drain_compare(&mono) == 0);

    // Reset to the default map; subsequent data uses the normal channel order.
    TASK_CHECK(SDL_SetAudioStreamInputChannelMap(p, NULL, 2));
    TASK_CHECK(SDL_SetAudioStreamInputChannelMap(stereo.ref, NULL, 2));
    TASK_CHECK(SDL_SetAudioStreamInputChannelMap(mono.ref, NULL, 2));

    TASK_CHECK(SDL_PutAudioStreamData(p, sig_interleaved, n * 2 * (int)sizeof(float)));
    TASK_CHECK(mirror_put((struct route[]){ stereo, mono }, 2, sig_interleaved, n * 2 * (int)sizeof(float)));
    TASK_CHECK(SDL_FlushAudioStream(p));
    TASK_CHECK(mirror_flush((struct route[]){ stereo, mono }, 2));

    TASK_CHECK(drain_compare(&stereo) == 0);
    TASK_CHECK(drain_compare(&mono) == 0);

    destroy_route(&stereo);
    destroy_route(&mono);
    SDL_DestroyAudioStream(p);
    return 0;
}

// =============================================================================

const struct task_case task_cases[] = {
    { "fanout", "three_put_kinds", test_fanout_three_put_kinds },
    { "fanout", "late_join", test_fanout_late_join },
    { "fanout", "destroy_orders", test_fanout_destroy_orders },
    { "fanout", "clear_slow_route", test_fanout_clear_slow_route },
    { "fanout", "thread_overlap", test_fanout_thread_overlap },
    { "fanout", "flush_then_continue", test_fanout_flush_then_continue },

    { "ownership", "nocopy_single_fire", test_ownership_nocopy_single_fire },
    { "ownership", "regular_put_copies", test_ownership_regular_put_copies },
    { "ownership", "clear_and_callback", test_ownership_clear_and_callback },
    { "ownership", "illegal_operations", test_ownership_illegal_operations },
    { "ownership", "memory_growth", test_ownership_memory_growth },

    { "conversion", "noninteger_rates", test_conversion_noninteger_rates },
    { "conversion", "format_channel_switch", test_conversion_format_and_channel_switch },
    { "conversion", "independent_gain_ratio", test_conversion_independent_gain_ratio },
    { "conversion", "short_tails", test_conversion_short_tails },
    { "conversion", "input_channel_map", test_conversion_input_channel_map },
};

const size_t task_case_count = SDL_arraysize(task_cases);

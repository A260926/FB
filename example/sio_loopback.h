/*
 * Copyright (c) 2026 libsoundio contributors
 *
 * This file is part of libsoundio, which is MIT licensed.
 * See http://opensource.org/licenses/MIT
 *
 * Drift-compensating record->playback loopback engine used by the
 * sio_microphone example and exercised by test/drift_loopback.c against the
 * deterministic backend.
 *
 * The engine sits between the input and output SoundIo streams:
 *
 *   input callback  ->  fixed-capacity interleaved float ring (SPSC)
 *   output callback ->  shared-phase linear interpolator + drift controller
 *
 * All channels share one fractional source position and one resampling step,
 * so channel mapping and phase stay aligned. Every frame is accounted from
 * the actual frame_count returned by each begin/end segment; a callback that
 * is split into several segments never counts a frame twice.
 *
 * The ring and all controller state are allocated once at creation. Callbacks
 * never allocate, block, lock or do I/O.
 */

#ifndef SIO_LOOPBACK_H
#define SIO_LOOPBACK_H

#include <soundio/soundio.h>

#ifdef __cplusplus
extern "C" {
#endif

struct SioLoopbackConfig {
    /* Nominal shared sample rate (both devices advertise 48000 etc.). */
    int sample_rate;
    /* Number of channels shared by input and output (same layout). */
    int channel_count;
    /* Format of both streams; the engine converts to float internally. */
    enum SoundIoFormat format;

    /* Ring depth the controller regulates around, in frames. */
    int target_depth_frames;
    /* Fixed ring capacity in frames. 0 -> a safe default (2 seconds). */
    int ring_capacity_frames;
    /* Silence frames seeded into the ring at creation/reset (startup
     * prefill). 0 -> target_depth_frames. */
    int prefill_frames;

    /* Hard clamp on the commanded resampling correction, in ppm of the
     * nominal rate (the resampling step is 1 + correction_ppm/1e6). */
    int max_ppm;
    /* Maximum rate at which the correction may change, in ppm per second of
     * audio. <= 0 disables the slew limiter (instant changes). */
    double slew_ppm_per_second;
};

struct SioLoopbackStats {
    /* Frames really handed to the engine by input begin/end segments
     * (including silence inserted for backend holes). */
    long device_input_frames;
    /* Frames really rendered through output begin/end segments. */
    long output_frames;
    /* Output frames rendered as silence because the source ring had no
     * sample at the shared phase (output underflow remainder). */
    long zero_frames;
    /* Times a push would have exceeded the fixed ring capacity. */
    long overflow_events;
    /* Number of reset_round() calls (pause/resume new rounds). */
    long reset_count;
    /* Current pending ring depth in frames (live FIFO fill). */
    int depth_frames;
    /* Depth last observed by the drift controller at a callback entry; this
     * is the regulated quantity driven toward target_depth_frames. */
    int depth_control_frames;
    /* Current commanded correction in ppm (clamped and slew limited). */
    int correction_ppm;
    /* Current resampling step (input frames per output frame). */
    double step;
};

struct SioLoopback;

/* Allocate the engine and seed the startup prefill silence. Returns NULL on
 * invalid configuration or out of memory. */
struct SioLoopback *sio_loopback_create(const struct SioLoopbackConfig *config);

void sio_loopback_destroy(struct SioLoopback *lb);

/* Discard all buffered PCM, re-seed the prefill silence and reset the
 * phase, controller estimate and round counters. Call only while the stream
 * callbacks are not running (e.g. after pausing both devices and before
 * resuming a new round). */
void sio_loopback_reset_round(struct SioLoopback *lb);

void sio_loopback_stats(const struct SioLoopback *lb,
        struct SioLoopbackStats *stats);

/* SoundIo callbacks. Assign them to instream->read_callback /
 * outstream->write_callback and set the stream's userdata to the engine. */
void sio_loopback_read_callback(struct SoundIoInStream *instream,
        int frame_count_min, int frame_count_max);
void sio_loopback_write_callback(struct SoundIoOutStream *outstream,
        int frame_count_min, int frame_count_max);
void sio_loopback_underflow_callback(struct SoundIoOutStream *outstream);

/* ----------------------------------------------------------------------- */
/* Core frame path (interleaved float). The SoundIo callbacks use these via */
/* the area-based render helper below; tests may drive the core directly.   */

/* Push `frames` interleaved float samples. Returns the number accepted. */
int sio_loopback_push_float(struct SioLoopback *lb, const float *interleaved,
        int frames);
/* Push `frames` silence frames (startup prefill / backend holes). */
int sio_loopback_push_silence(struct SioLoopback *lb, int frames);

/* Run one control update for an output callback covering `callback_frames`
 * audio frames. Sets the shared step used by subsequent render calls. */
void sio_loopback_control_update(struct SioLoopback *lb, int callback_frames);

/* Render `frames` interleaved float samples into `out` using the current
 * shared phase/step; source starvation is replaced by zeros. Returns
 * `frames`. */
int sio_loopback_render_float(struct SioLoopback *lb, float *out, int frames);

/* Render `frames` directly into SoundIo channel areas using the stream
 * format, sharing one phase advance across all channels. */
void sio_loopback_render_areas(struct SioLoopback *lb,
        struct SoundIoChannelArea *areas, int frames,
        enum SoundIoFormat format, int channel_count,
        int bytes_per_sample);

/* Decode an input segment's channel areas into the ring. */
void sio_loopback_push_areas(struct SioLoopback *lb,
        struct SoundIoChannelArea *areas, int frames,
        enum SoundIoFormat format, int channel_count,
        int bytes_per_sample);

#ifdef __cplusplus
}
#endif

#endif

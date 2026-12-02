/*
 * Copyright (c) 2026 libsoundio contributors
 *
 * This file is part of libsoundio, which is MIT licensed.
 * See http://opensource.org/licenses/MIT
 *
 * Deterministic, sound-card-free backend used by the drift compensation
 * tests. Unlike the dummy backend it never spawns threads and never reads the
 * wall clock: the test harness advances both virtual device clocks with
 * integer/rational period steps by calling the soundio_deterministic_tick_*
 * functions below. All audio I/O (and therefore the real example callbacks)
 * runs synchronously on the caller's thread.
 */

#ifndef SOUNDIO_DETERMINISTIC_H
#define SOUNDIO_DETERMINISTIC_H

#include "soundio_internal.h"
#include "os.h"
#include "atomics.h"

struct SoundIoPrivate;

int soundio_deterministic_init(struct SoundIoPrivate *si);

/* Called per generated input frame. `interleaved` has channel_count floats
 * (the backend always works in float32 internally for the synthetic source).
 * `frame_index` is the absolute index on the input virtual clock. */
typedef void (*SoundIoDeterministicFrameGen)(void *userdata, long frame_index,
        int channel_count, float *interleaved);

/* Configuration copied into the backend after soundio_connect_backend() and
 * before streams are opened. The test harness fills this in. */
struct SoundIoDeterministicConfig {
    int sample_rate;            /* nominal rate advertised to the streams */
    int in_drift_ppm;           /* input virtual clock drift, signed ppm */
    int out_drift_ppm;          /* output virtual clock drift, signed ppm */
    int period_frames;          /* nominal frames per virtual period (integer) */
    int in_segment_max;         /* max frames per begin_read segment; 0 = unlimited */
    int out_segment_max;        /* max frames per begin_write segment; 0 = unlimited */
    int in_ring_frames;         /* backend input ring capacity in frames */
    int out_ring_frames;        /* backend output ring capacity in frames */

    /* Synthetic input source. NULL means silence (like the dummy backend). */
    SoundIoDeterministicFrameGen generate;
    void *generate_userdata;

    /* Every frame the output virtual clock consumes is decoded to interleaved
     * float and appended here, up to capture_capacity_frames frames. The
     * buffer must hold capture_capacity_frames * output_channel_count floats. */
    float *capture;
    int capture_capacity_frames;

    /* Diagnostics (updated by the ticks). */
    long in_clock_frames;       /* total input clock frames advanced */
    long out_clock_frames;      /* total output clock frames advanced */
    long captured_frames;       /* frames recorded into capture */
    long output_underruns;      /* output periods where the ring was short */
    long input_overflows;       /* input periods where the ring was full */
    long read_segments;          /* number of begin/end read segments served */
    long write_segments;         /* number of begin/end write segments served */
    long read_frames;            /* sum of frames handed out via end_read */
    long write_frames;           /* sum of frames accepted via end_write */
};

struct SoundIoDeterministic {
    struct SoundIoOsMutex *mutex;
    struct SoundIoOsCond *cond;
    bool devices_emitted;
    struct SoundIoDeterministicConfig config;
};

/* Rational virtual clock: advancing one nominal period of `period_frames`
 * emits an integer number of actual frames using exact fixed-point
 * accumulation, so the long-run rate is exactly
 * sample_rate * (1 + drift_ppm / 1e6). */
struct SoundIoDetClock {
    int nominal_rate;
    int drift_ppm;
    int period_frames;
    long long accumulator;
    long long total_frames;
};

struct SoundIoDetRing {
    char *storage;
    int capacity_bytes;
    unsigned long write_offset;
    unsigned long read_offset;
};

struct SoundIoOutStreamDeterministic {
    struct SoundIoDeterministic *det;
    struct SoundIoAtomicBool pause_requested;
    struct SoundIoDetClock clock;
    struct SoundIoDetRing ring;
    int frames_left;
    int write_frame_count;
    bool primed;
    struct SoundIoChannelArea areas[SOUNDIO_MAX_CHANNELS];
};

struct SoundIoInStreamDeterministic {
    struct SoundIoDeterministic *det;
    struct SoundIoAtomicBool pause_requested;
    struct SoundIoDetClock clock;
    struct SoundIoDetRing ring;
    int frames_left;
    int read_frame_count;
    struct SoundIoChannelArea areas[SOUNDIO_MAX_CHANNELS];
};

/* Advance the input virtual clock one period, synthesize the frames into the
 * input device ring and invoke the stream's read_callback (with segmented
 * begin/end reads). Returns the number of frames the clock emitted. */
int soundio_deterministic_tick_input(struct SoundIoInStream *instream);

/* Advance the output virtual clock one period, consume the due frames from
 * the output ring (recording them to the capture buffer, zero-padding and
 * firing underflow_callback on shortage), then invoke the write_callback to
 * refill the ring's free space. Returns the number of frames the clock
 * emitted. */
int soundio_deterministic_tick_output(struct SoundIoOutStream *outstream);

/* Invoke the output write callback once to pre-fill the output device ring
 * (mirrors the dummy backend's initial fill before its playback loop). */
int soundio_deterministic_prime_output(struct SoundIoOutStream *outstream);

/* Discard a stream's device ring and reset its rational clock remainder.
 * Used by the pause/resume test before starting a new round. */
void soundio_deterministic_reset_input(struct SoundIoInStream *instream);
void soundio_deterministic_reset_output(struct SoundIoOutStream *outstream);

#endif

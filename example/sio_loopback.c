/*
 * Copyright (c) 2026 libsoundio contributors
 *
 * This file is part of libsoundio, which is MIT licensed.
 * See http://opensource.org/licenses/MIT
 */

#include "sio_loopback.h"

#include "atomics.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>

#define SIO_LOOPBACK_DEFAULT_TARGET_FRAMES 4800  /* 100 ms at 48 kHz */
#define SIO_LOOPBACK_MAX_PPM_LIMIT 1000000

__attribute__((cold))
__attribute__((noreturn))
__attribute__((format(printf, 1, 2)))
static void loopback_panic(const char *format, ...) {
    va_list ap;
    va_start(ap, format);
    vfprintf(stderr, format, ap);
    fprintf(stderr, "\n");
    va_end(ap);
    abort();
}

static long loopback_lround(double x) {
    return (long)(x >= 0.0 ? x + 0.5 : x - 0.5);
}

/* ------------------------------------------------------------------------- */
/* Sample codec (mirrors src/deterministic.c; the example must not depend on  */
/* internal library headers beyond the public API).                          */

static double lb_clamp_double(double v, double lo, double hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static int32_t lb_read_le24(const unsigned char *p) {
    int32_t v = (int32_t)(p[0] | (p[1] << 8) | (p[2] << 16));
    if (v & 0x800000) v |= (int32_t)0xff000000;
    return v;
}

static int32_t lb_read_be24(const unsigned char *p) {
    int32_t v = (int32_t)((p[0] << 16) | (p[1] << 8) | p[2]);
    if (v & 0x800000) v |= (int32_t)0xff000000;
    return v;
}

static void lb_write_le24(unsigned char *p, int32_t v) {
    p[0] = (unsigned char)(v & 0xff);
    p[1] = (unsigned char)((v >> 8) & 0xff);
    p[2] = (unsigned char)((v >> 16) & 0xff);
}

static void lb_write_be24(unsigned char *p, int32_t v) {
    p[0] = (unsigned char)((v >> 16) & 0xff);
    p[1] = (unsigned char)((v >> 8) & 0xff);
    p[2] = (unsigned char)(v & 0xff);
}

static double lb_decode_sample(const char *ptr, enum SoundIoFormat format) {
    const unsigned char *p = (const unsigned char *)ptr;
    switch (format) {
    case SoundIoFormatS8:      return (double)(int8_t)p[0] / 128.0;
    case SoundIoFormatU8:      return ((double)p[0] - 128.0) / 128.0;
    case SoundIoFormatS16LE:    return (double)(int16_t)(p[0] | (p[1] << 8)) / 32768.0;
    case SoundIoFormatS16BE:    return (double)(int16_t)((p[0] << 8) | p[1]) / 32768.0;
    case SoundIoFormatU16LE:    return ((double)(uint16_t)(p[0] | (p[1] << 8)) - 32768.0) / 32768.0;
    case SoundIoFormatU16BE:    return ((double)(uint16_t)((p[0] << 8) | p[1]) - 32768.0) / 32768.0;
    case SoundIoFormatS24LE:    return (double)lb_read_le24(p) / 8388608.0;
    case SoundIoFormatS24BE:    return (double)lb_read_be24(p + 1) / 8388608.0;
    case SoundIoFormatU24LE:    return ((double)(p[0] | (p[1] << 8) | (p[2] << 16)) - 8388608.0) / 8388608.0;
    case SoundIoFormatU24BE:    return ((double)((p[0] << 16) | (p[1] << 8) | p[2]) - 8388608.0) / 8388608.0;
    case SoundIoFormatS32LE:    return (double)(int32_t)(p[0] | (p[1] << 8) | (p[2] << 16) | (p[3] << 24)) / 2147483648.0;
    case SoundIoFormatS32BE:    return (double)(int32_t)((p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]) / 2147483648.0;
    case SoundIoFormatU32LE:    return ((double)(uint32_t)(p[0] | (p[1] << 8) | (p[2] << 16) | (p[3] << 24)) - 2147483648.0) / 2147483648.0;
    case SoundIoFormatU32BE:    return ((double)(uint32_t)((p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]) - 2147483648.0) / 2147483648.0;
    case SoundIoFormatFloat32LE: {
        float f;
        uint32_t u = (uint32_t)(p[0] | (p[1] << 8) | (p[2] << 16) | (p[3] << 24));
        memcpy(&f, &u, sizeof(f));
        return (double)f;
    }
    case SoundIoFormatFloat32BE: {
        float f;
        uint32_t u = (uint32_t)((p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]);
        memcpy(&f, &u, sizeof(f));
        return (double)f;
    }
    case SoundIoFormatFloat64LE: {
        double d;
        uint64_t u = 0;
        for (int i = 0; i < 8; i += 1) u |= (uint64_t)p[i] << (8 * i);
        memcpy(&d, &u, sizeof(d));
        return d;
    }
    case SoundIoFormatFloat64BE: {
        double d;
        uint64_t u = 0;
        for (int i = 0; i < 8; i += 1) u = (u << 8) | p[i];
        memcpy(&d, &u, sizeof(d));
        return d;
    }
    case SoundIoFormatInvalid:
    default:
        return 0.0;
    }
}

static void lb_encode_sample(char *ptr, enum SoundIoFormat format, double value) {
    unsigned char *p = (unsigned char *)ptr;
    value = lb_clamp_double(value, -1.0, 1.0);
    switch (format) {
    case SoundIoFormatS8:
        p[0] = (unsigned char)((int)loopback_lround(value * 127.0));
        break;
    case SoundIoFormatU8:
        p[0] = (unsigned char)((int)loopback_lround(value * 127.0 + 128.0));
        break;
    case SoundIoFormatS16LE: {
        int16_t v = (int16_t)loopback_lround(value * 32767.0);
        p[0] = (unsigned char)(v & 0xff); p[1] = (unsigned char)((v >> 8) & 0xff);
        break;
    }
    case SoundIoFormatS16BE: {
        int16_t v = (int16_t)loopback_lround(value * 32767.0);
        p[0] = (unsigned char)((v >> 8) & 0xff); p[1] = (unsigned char)(v & 0xff);
        break;
    }
    case SoundIoFormatU16LE: {
        uint16_t v = (uint16_t)loopback_lround(value * 32767.0 + 32768.0);
        p[0] = (unsigned char)(v & 0xff); p[1] = (unsigned char)((v >> 8) & 0xff);
        break;
    }
    case SoundIoFormatU16BE: {
        uint16_t v = (uint16_t)loopback_lround(value * 32767.0 + 32768.0);
        p[0] = (unsigned char)((v >> 8) & 0xff); p[1] = (unsigned char)(v & 0xff);
        break;
    }
    case SoundIoFormatS24LE:
        lb_write_le24(p, (int32_t)loopback_lround(value * 8388607.0));
        p[3] = 0;
        break;
    case SoundIoFormatS24BE:
        lb_write_be24(p + 1, (int32_t)loopback_lround(value * 8388607.0));
        p[0] = 0;
        break;
    case SoundIoFormatU24LE: {
        int32_t v = (int32_t)loopback_lround(value * 8388607.0 + 8388608.0);
        lb_write_le24(p, v); p[3] = 0;
        break;
    }
    case SoundIoFormatU24BE: {
        int32_t v = (int32_t)loopback_lround(value * 8388607.0 + 8388608.0);
        lb_write_be24(p + 1, v); p[0] = 0;
        break;
    }
    case SoundIoFormatS32LE: {
        int32_t v = (int32_t)loopback_lround(value * 2147483647.0);
        p[0] = (unsigned char)(v & 0xff); p[1] = (unsigned char)((v >> 8) & 0xff);
        p[2] = (unsigned char)((v >> 16) & 0xff); p[3] = (unsigned char)((v >> 24) & 0xff);
        break;
    }
    case SoundIoFormatS32BE: {
        int32_t v = (int32_t)loopback_lround(value * 2147483647.0);
        p[0] = (unsigned char)((v >> 24) & 0xff); p[1] = (unsigned char)((v >> 16) & 0xff);
        p[2] = (unsigned char)((v >> 8) & 0xff); p[3] = (unsigned char)(v & 0xff);
        break;
    }
    case SoundIoFormatU32LE: {
        uint32_t v = (uint32_t)loopback_lround(value * 2147483647.0 + 2147483648.0);
        p[0] = (unsigned char)(v & 0xff); p[1] = (unsigned char)((v >> 8) & 0xff);
        p[2] = (unsigned char)((v >> 16) & 0xff); p[3] = (unsigned char)((v >> 24) & 0xff);
        break;
    }
    case SoundIoFormatU32BE: {
        uint32_t v = (uint32_t)loopback_lround(value * 2147483647.0 + 2147483648.0);
        p[0] = (unsigned char)((v >> 24) & 0xff); p[1] = (unsigned char)((v >> 16) & 0xff);
        p[2] = (unsigned char)((v >> 8) & 0xff); p[3] = (unsigned char)(v & 0xff);
        break;
    }
    case SoundIoFormatFloat32LE:
    case SoundIoFormatFloat32BE: {
        float f = (float)value;
        uint32_t u;
        memcpy(&u, &f, sizeof(u));
        if (format == SoundIoFormatFloat32LE) {
            p[0] = (unsigned char)(u & 0xff); p[1] = (unsigned char)((u >> 8) & 0xff);
            p[2] = (unsigned char)((u >> 16) & 0xff); p[3] = (unsigned char)((u >> 24) & 0xff);
        } else {
            p[0] = (unsigned char)((u >> 24) & 0xff); p[1] = (unsigned char)((u >> 16) & 0xff);
            p[2] = (unsigned char)((u >> 8) & 0xff); p[3] = (unsigned char)(u & 0xff);
        }
        break;
    }
    case SoundIoFormatFloat64LE:
    case SoundIoFormatFloat64BE: {
        double d = value;
        uint64_t u;
        memcpy(&u, &d, sizeof(u));
        if (format == SoundIoFormatFloat64LE) {
            for (int i = 0; i < 8; i += 1) p[i] = (unsigned char)((u >> (8 * i)) & 0xff);
        } else {
            for (int i = 0; i < 8; i += 1) p[i] = (unsigned char)((u >> (8 * (7 - i))) & 0xff);
        }
        break;
    }
    case SoundIoFormatInvalid:
    default:
        break;
    }
}

/* ------------------------------------------------------------------------- */
/* Engine                                                                    */

struct SioLoopback {
    struct SioLoopbackConfig cfg;
    int channels;
    int capacity;                 /* frames */
    int prefill;                  /* frames */
    float *ring;                  /* capacity * channels interleaved float */

    /* Monotonic frame coordinates. write_coord is published by the producer
     * (input callback); read_coord by the consumer (output callback). The
     * ring storage is indexed modulo capacity. */
    struct SoundIoAtomicULong write_coord;
    struct SoundIoAtomicLong read_coord;

    /* Consumer-side resampler state (only the output callback touches). */
    long rc;                      /* integer lower source coordinate */
    double frac;                  /* fractional position in [0,1) */
    double step;                  /* input frames per output frame */
    double correction;            /* current commanded correction in ppm */

    /* Counters. Round counters are reset by reset_round(); totals are
     * cumulative for stats. */
    struct SoundIoAtomicLong round_input;
    long round_output;
    struct SoundIoAtomicLong total_input;
    long total_output;
    long zero_frames;
    long overflow_events;
    long backend_underflows;
    long reset_count;
    int depth_last;

    /* Count-based feed-forward baseline (windowed ratio since round start). */
    int ff_valid;
    long long ff_input_base;
    long long ff_output_base;
};

struct SioLoopback *sio_loopback_create(const struct SioLoopbackConfig *config) {
    if (!config)
        return NULL;
    if (config->sample_rate <= 0 || config->channel_count <= 0 ||
        config->channel_count > SOUNDIO_MAX_CHANNELS)
        return NULL;
    if (config->format == SoundIoFormatInvalid)
        return NULL;

    struct SioLoopback *lb = (struct SioLoopback *)calloc(1, sizeof(*lb));
    if (!lb)
        return NULL;
    lb->cfg = *config;
    lb->channels = config->channel_count;

    int target = config->target_depth_frames > 0 ?
        config->target_depth_frames : SIO_LOOPBACK_DEFAULT_TARGET_FRAMES;
    int prefill = config->prefill_frames > 0 ? config->prefill_frames : target;
    int capacity = config->ring_capacity_frames > 0 ?
        config->ring_capacity_frames : config->sample_rate * 2;
    if (capacity < prefill + 1024)
        capacity = prefill + 1024;
    if (target > capacity)
        target = capacity / 2;
    if (lb->cfg.max_ppm < 0)
        lb->cfg.max_ppm = 0;
    if (lb->cfg.max_ppm > SIO_LOOPBACK_MAX_PPM_LIMIT)
        lb->cfg.max_ppm = SIO_LOOPBACK_MAX_PPM_LIMIT;
    lb->cfg.target_depth_frames = target;
    lb->prefill = prefill;
    lb->capacity = capacity;

    lb->ring = (float *)calloc((size_t)capacity * (size_t)lb->channels, sizeof(float));
    if (!lb->ring) {
        free(lb);
        return NULL;
    }

    SOUNDIO_ATOMIC_STORE(lb->write_coord, (unsigned long)prefill);
    SOUNDIO_ATOMIC_STORE(lb->read_coord, 0);
    SOUNDIO_ATOMIC_STORE(lb->round_input, 0);
    SOUNDIO_ATOMIC_STORE(lb->total_input, 0);
    lb->rc = 0;
    lb->frac = 0.0;
    lb->step = 1.0;
    lb->correction = 0.0;
    lb->depth_last = prefill;
    return lb;
}

void sio_loopback_destroy(struct SioLoopback *lb) {
    if (!lb)
        return;
    free(lb->ring);
    free(lb);
}

void sio_loopback_reset_round(struct SioLoopback *lb) {
    if (!lb)
        return;
    memset(lb->ring, 0, (size_t)lb->capacity * (size_t)lb->channels * sizeof(float));
    SOUNDIO_ATOMIC_STORE(lb->write_coord, (unsigned long)lb->prefill);
    SOUNDIO_ATOMIC_STORE(lb->read_coord, 0);
    SOUNDIO_ATOMIC_STORE(lb->round_input, 0);
    lb->round_output = 0;
    lb->rc = 0;
    lb->frac = 0.0;
    lb->step = 1.0;
    lb->correction = 0.0;
    lb->ff_valid = 0;
    lb->ff_input_base = 0;
    lb->ff_output_base = 0;
    lb->depth_last = lb->prefill;
    lb->reset_count += 1;
}

void sio_loopback_stats(const struct SioLoopback *lb,
        struct SioLoopbackStats *stats) {
    if (!lb || !stats)
        return;
    long W = (long)SOUNDIO_ATOMIC_LOAD(lb->write_coord);
    long R = (long)SOUNDIO_ATOMIC_LOAD(lb->read_coord);
    int depth = (int)(W - R);
    if (depth < 0)
        depth = 0;
    stats->device_input_frames = SOUNDIO_ATOMIC_LOAD(lb->total_input);
    stats->output_frames = lb->total_output;
    stats->zero_frames = lb->zero_frames;
    stats->overflow_events = lb->overflow_events;
    stats->reset_count = lb->reset_count;
    stats->depth_frames = depth;
    stats->depth_control_frames = lb->depth_last;
    stats->correction_ppm = (int)loopback_lround(lb->correction);
    stats->step = lb->step;
    (void)lb->backend_underflows;
}

/* ------------------------------------------------------------------------- */
/* Producer side                                                            */

static void publish_input(struct SioLoopback *lb, int frames) {
    SOUNDIO_ATOMIC_FETCH_ADD(lb->write_coord, (unsigned long)frames);
    SOUNDIO_ATOMIC_FETCH_ADD(lb->round_input, (long)frames);
    SOUNDIO_ATOMIC_FETCH_ADD(lb->total_input, (long)frames);
}

int sio_loopback_push_float(struct SioLoopback *lb, const float *interleaved,
        int frames) {
    if (!lb || !interleaved || frames <= 0)
        return 0;
    long W = (long)SOUNDIO_ATOMIC_LOAD(lb->write_coord);
    long R = (long)SOUNDIO_ATOMIC_LOAD(lb->read_coord);
    int depth = (int)(W - R);
    if (depth < 0)
        depth = 0;
    int free_frames = lb->capacity - depth;
    int n = frames < free_frames ? frames : free_frames;
    if (n < frames)
        lb->overflow_events += (long)(frames - n);
    for (int i = 0; i < n; i += 1) {
        long coord = W + i;
        int slot = (int)(coord % (long)lb->capacity);
        memcpy(&lb->ring[(size_t)slot * lb->channels],
                &interleaved[(size_t)i * lb->channels],
                (size_t)lb->channels * sizeof(float));
    }
    publish_input(lb, n);
    return n;
}

int sio_loopback_push_silence(struct SioLoopback *lb, int frames) {
    if (!lb || frames <= 0)
        return 0;
    long W = (long)SOUNDIO_ATOMIC_LOAD(lb->write_coord);
    long R = (long)SOUNDIO_ATOMIC_LOAD(lb->read_coord);
    int depth = (int)(W - R);
    if (depth < 0)
        depth = 0;
    int free_frames = lb->capacity - depth;
    int n = frames < free_frames ? frames : free_frames;
    if (n < frames)
        lb->overflow_events += (long)(frames - n);
    for (int i = 0; i < n; i += 1) {
        long coord = W + i;
        int slot = (int)(coord % (long)lb->capacity);
        memset(&lb->ring[(size_t)slot * lb->channels], 0,
                (size_t)lb->channels * sizeof(float));
    }
    publish_input(lb, n);
    return n;
}

void sio_loopback_push_areas(struct SioLoopback *lb,
        struct SoundIoChannelArea *areas, int frames,
        enum SoundIoFormat format, int channel_count, int bytes_per_sample) {
    if (!lb || !areas || frames <= 0)
        return;
    (void)bytes_per_sample; /* area step already accounts for the sample width */
    long W = (long)SOUNDIO_ATOMIC_LOAD(lb->write_coord);
    for (int f = 0; f < frames; f += 1) {
        int slot = (int)((W + f) % (long)lb->capacity);
        float *dst = &lb->ring[(size_t)slot * channel_count];
        for (int ch = 0; ch < channel_count; ch += 1) {
            const char *src = areas[ch].ptr + (size_t)f * (size_t)areas[ch].step;
            dst[ch] = (float)lb_decode_sample(src, format);
        }
    }
    publish_input(lb, frames);
}

/* ------------------------------------------------------------------------- */
/* Controller + consumer side                                               */

void sio_loopback_control_update(struct SioLoopback *lb, int callback_frames) {
    if (!lb || callback_frames <= 0 || lb->cfg.sample_rate <= 0)
        return;

    double dt = (double)callback_frames / (double)lb->cfg.sample_rate;
    long round_in = (long)SOUNDIO_ATOMIC_LOAD(lb->round_input);
    long round_out = lb->round_output;
    long W = (long)SOUNDIO_ATOMIC_LOAD(lb->write_coord);
    long R = (long)SOUNDIO_ATOMIC_LOAD(lb->read_coord);
    int depth = (int)(W - R);
    if (depth < 0)
        depth = 0;
    lb->depth_last = depth;

    /* Feed-forward estimate from the REAL submitted frame counts. Baseline
     * the window once the pipeline has warmed up so the startup prefill and
     * the backend's initial fill do not bias the ratio. */
    double target_ppm = 0.0;
    int warm = lb->cfg.target_depth_frames;
    if (!lb->ff_valid && round_out >= warm && round_in >= warm) {
        lb->ff_input_base = round_in;
        lb->ff_output_base = round_out;
        lb->ff_valid = 1;
    }
    if (lb->ff_valid) {
        long d_in = round_in - lb->ff_input_base;
        long d_out = round_out - lb->ff_output_base;
        if (d_out > 0) {
            double ratio = (double)d_in / (double)d_out;
            target_ppm += (ratio - 1.0) * 1000000.0;
        }
    }

    /* Depth trim: correct the residual depth error with a proportional
     * term whose gain targets a ~0.5 s correction time constant. */
    double error = (double)depth - (double)lb->cfg.target_depth_frames;
    double depth_gain = 1000000.0 /
        ((double)lb->cfg.sample_rate * 0.5); /* ppm per frame of depth error */
    target_ppm += error * depth_gain;

    double limit = (double)lb->cfg.max_ppm;
    if (target_ppm > limit) target_ppm = limit;
    if (target_ppm < -limit) target_ppm = -limit;

    /* Slew limit: the correction may move at most slew_ppm_per_second * dt. */
    double slew = lb->cfg.slew_ppm_per_second;
    double current = lb->correction;
    if (slew > 0.0) {
        double max_change = slew * dt;
        double delta = target_ppm - current;
        if (delta > max_change) delta = max_change;
        if (delta < -max_change) delta = -max_change;
        current += delta;
    } else {
        current = target_ppm;
    }
    lb->correction = current;
    lb->step = 1.0 + current / 1000000.0;
}

/* Interpolate one output frame at the shared phase for every channel and
 * advance the phase by the shared step exactly once when source data is
 * available. If the lower source sample is missing (output underflow), the
 * frame is rendered as silence and the phase is NOT advanced: the next
 * callback retries the same source position, so newly arriving PCM is played
 * instead of being skipped or an old frame repeated. Returns 1 when the
 * frame was zero-filled. */
static int render_frame(struct SioLoopback *lb, double *values, int ch_count) {
    long rc = lb->rc;
    double frac = lb->frac;
    long W = (long)SOUNDIO_ATOMIC_LOAD(lb->write_coord);

    int have_lower = W > rc;
    if (!have_lower) {
        for (int ch = 0; ch < ch_count; ch += 1)
            values[ch] = 0.0;
        lb->zero_frames += 1;
        /* Keep rc/frac unchanged; publish the unchanged read position. */
        SOUNDIO_ATOMIC_STORE(lb->read_coord, (long)lb->rc);
        return 1;
    }

    int have_upper = frac > 0.0 && W > rc + 1;
    for (int ch = 0; ch < ch_count; ch += 1) {
        float a = lb->ring[(size_t)(rc % (long)lb->capacity) * ch_count + ch];
        if (have_upper) {
            float b = lb->ring[(size_t)((rc + 1) % (long)lb->capacity) * ch_count + ch];
            values[ch] = (double)a + ((double)b - (double)a) * frac;
        } else {
            values[ch] = (double)a;
        }
    }

    /* All channels share this one phase/speed advance. */
    lb->frac += lb->step;
    while (lb->frac >= 1.0) {
        lb->frac -= 1.0;
        lb->rc += 1;
    }
    SOUNDIO_ATOMIC_STORE(lb->read_coord, (long)lb->rc);
    return 0;
}

int sio_loopback_render_float(struct SioLoopback *lb, float *out, int frames) {
    if (!lb || !out || frames <= 0)
        return 0;
    double values[SOUNDIO_MAX_CHANNELS];
    for (int f = 0; f < frames; f += 1) {
        render_frame(lb, values, lb->channels);
        for (int ch = 0; ch < lb->channels; ch += 1)
            out[(size_t)f * lb->channels + ch] = (float)values[ch];
    }
    lb->round_output += frames;
    lb->total_output += frames;
    return frames;
}

void sio_loopback_render_areas(struct SioLoopback *lb,
        struct SoundIoChannelArea *areas, int frames,
        enum SoundIoFormat format, int channel_count, int bytes_per_sample) {
    if (!lb || !areas || frames <= 0)
        return;
    (void)bytes_per_sample;
    double values[SOUNDIO_MAX_CHANNELS];
    for (int f = 0; f < frames; f += 1) {
        render_frame(lb, values, channel_count);
        for (int ch = 0; ch < channel_count; ch += 1) {
            char *dst = areas[ch].ptr + (size_t)f * (size_t)areas[ch].step;
            lb_encode_sample(dst, format, values[ch]);
        }
    }
    lb->round_output += frames;
    lb->total_output += frames;
}

/* ------------------------------------------------------------------------- */
/* SoundIo callbacks                                                         */

void sio_loopback_read_callback(struct SoundIoInStream *instream,
        int frame_count_min, int frame_count_max) {
    struct SioLoopback *lb = (struct SioLoopback *)instream->userdata;
    if (!lb)
        loopback_panic("loopback read callback: engine not attached");

    long W = (long)SOUNDIO_ATOMIC_LOAD(lb->write_coord);
    long R = (long)SOUNDIO_ATOMIC_LOAD(lb->read_coord);
    int depth = (int)(W - R);
    if (depth < 0)
        depth = 0;
    int free_frames = lb->capacity - depth;

    if (frame_count_min > free_frames)
        loopback_panic("loopback ring buffer overflow");

    int write_frames = frame_count_max < free_frames ? frame_count_max : free_frames;
    int frames_left = write_frames;

    for (;;) {
        int frame_count = frames_left;
        struct SoundIoChannelArea *areas = NULL;
        int err = soundio_instream_begin_read(instream, &areas, &frame_count);
        if (err)
            loopback_panic("begin read error: %s", soundio_strerror(err));
        if (!frame_count)
            break;

        if (!areas) {
            /* Backend internal overflow hole: replace with silence so the
             * loop keeps a continuous frame count. */
            sio_loopback_push_silence(lb, frame_count);
            fprintf(stderr, "Dropped %d frames due to internal overflow\n", frame_count);
        } else {
            sio_loopback_push_areas(lb, areas, frame_count, instream->format,
                    instream->layout.channel_count, instream->bytes_per_sample);
        }

        if ((err = soundio_instream_end_read(instream)))
            loopback_panic("end read error: %s", soundio_strerror(err));

        frames_left -= frame_count;
        if (frames_left <= 0)
            break;
    }
}

void sio_loopback_write_callback(struct SoundIoOutStream *outstream,
        int frame_count_min, int frame_count_max) {
    struct SioLoopback *lb = (struct SioLoopback *)outstream->userdata;
    if (!lb)
        loopback_panic("loopback write callback: engine not attached");

    (void)frame_count_min;
    /* One control update per outer callback; the step is shared by every
     * segment and every channel rendered below. */
    sio_loopback_control_update(lb, frame_count_max);

    int frames_left = frame_count_max;
    for (;;) {
        int frame_count = frames_left;
        struct SoundIoChannelArea *areas = NULL;
        int err = soundio_outstream_begin_write(outstream, &areas, &frame_count);
        if (err)
            loopback_panic("begin write error: %s", soundio_strerror(err));
        if (frame_count <= 0)
            return;

        sio_loopback_render_areas(lb, areas, frame_count, outstream->format,
                outstream->layout.channel_count, outstream->bytes_per_sample);

        if ((err = soundio_outstream_end_write(outstream)))
            loopback_panic("end write error: %s", soundio_strerror(err));

        frames_left -= frame_count;
        if (frames_left <= 0)
            break;
    }
}

void sio_loopback_underflow_callback(struct SoundIoOutStream *outstream) {
    struct SioLoopback *lb = (struct SioLoopback *)outstream->userdata;
    if (lb)
        lb->backend_underflows += 1;
    fprintf(stderr, "loopback output underflow\n");
}
